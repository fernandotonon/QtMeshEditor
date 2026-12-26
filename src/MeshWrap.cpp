#include "MeshWrap.h"
#include "FaceRig/NonRigidICP.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>
#include <cstdint>
#include <unordered_map>

namespace MeshWrap {

namespace {

struct Weld {
    std::vector<int> toUnique;       // source vertex -> unique id
    std::vector<float> uniqueV;      // unique positions
};

// Quantise to 1e-5 of the bbox diagonal: duplicates written by exporters are bit-identical or
// differ in the last ulp, so this joins them without merging genuinely distinct vertices.
Weld weldByPosition(const std::vector<float>& v)
{
    Weld w;
    const size_t n = v.size() / 3;
    w.toUnique.resize(n);
    if (n == 0) return w;
    float mn[3] = {v[0], v[1], v[2]}, mx[3] = {v[0], v[1], v[2]};
    for (size_t i = 0; i < n; ++i)
        for (int a = 0; a < 3; ++a) { mn[a] = std::min(mn[a], v[i*3+a]); mx[a] = std::max(mx[a], v[i*3+a]); }
    const double dx = mx[0]-mn[0], dy = mx[1]-mn[1], dz = mx[2]-mn[2];
    const double diag = std::sqrt(dx*dx + dy*dy + dz*dz);
    const double q = diag > 0 ? diag * 1e-5 : 1e-9;

    struct Key { int64_t x, y, z; bool operator==(const Key& o) const { return x==o.x && y==o.y && z==o.z; } };
    struct KeyHash { size_t operator()(const Key& k) const {
        return size_t(k.x * 73856093LL) ^ size_t(k.y * 19349663LL) ^ size_t(k.z * 83492791LL); } };
    std::unordered_map<Key, int, KeyHash> map;
    map.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        const Key k{int64_t(std::llround(v[i*3]/q)), int64_t(std::llround(v[i*3+1]/q)), int64_t(std::llround(v[i*3+2]/q))};
        auto it = map.find(k);
        if (it == map.end()) {
            it = map.emplace(k, int(w.uniqueV.size() / 3)).first;
            w.uniqueV.insert(w.uniqueV.end(), {v[i*3], v[i*3+1], v[i*3+2]});
        }
        w.toUnique[i] = it->second;
    }
    return w;
}

bool validMesh(const std::vector<float>& v, const std::vector<int>& f, const char* what, std::string& err)
{
    if (v.size() < 9 || v.size() % 3 != 0) { err = std::string(what) + " mesh has no vertices"; return false; }
    if (f.size() < 3 || f.size() % 3 != 0) { err = std::string(what) + " mesh has no triangles"; return false; }
    const int n = int(v.size() / 3);
    for (int idx : f) if (idx < 0 || idx >= n) { err = std::string(what) + " mesh has an out-of-range triangle index"; return false; }
    for (float x : v) if (!std::isfinite(x)) { err = std::string(what) + " mesh has non-finite vertices"; return false; }
    return true;
}

}  // namespace

Result wrap(const std::vector<float>& srcV, const std::vector<int>& srcF,
            const std::vector<float>& tgtV, const std::vector<int>& tgtF, const Options& opts)
{
    Result r;
    if (!validMesh(srcV, srcF, "source", r.error) || !validMesh(tgtV, tgtF, "target", r.error)) return r;

    const Weld w = weldByPosition(srcV);
    std::vector<int> uf;
    uf.reserve(srcF.size());
    for (size_t t = 0; t + 2 < srcF.size(); t += 3) {
        const int a = w.toUnique[size_t(srcF[t])], b = w.toUnique[size_t(srcF[t+1])], c = w.toUnique[size_t(srcF[t+2])];
        if (a == b || b == c || a == c) continue;   // collapsed by the weld
        uf.insert(uf.end(), {a, b, c});
    }
    if (uf.empty()) { r.error = "source mesh has no usable triangles after welding"; return r; }
    r.weldedVertices = int(w.uniqueV.size() / 3);

    // Rigid pre-align by bounding box (centre + diagonal scale). NRICP's own pre-align matches vertex
    // CENTROIDS, which differ between the welded source and the unwelded target even for identical
    // meshes (different vertex multiplicity), starting the fit visibly off.
    std::vector<float> start = w.uniqueV;
    if (opts.rigidAlign) {
        auto bbox = [](const std::vector<float>& v, double mn[3], double mx[3]) {
            for (int a = 0; a < 3; ++a) { mn[a] = 1e30; mx[a] = -1e30; }
            for (size_t i = 0; i + 2 < v.size(); i += 3)
                for (int a = 0; a < 3; ++a) { mn[a] = std::min(mn[a], double(v[i+a])); mx[a] = std::max(mx[a], double(v[i+a])); }
        };
        double smn[3], smx[3], tmn[3], tmx[3];
        bbox(start, smn, smx); bbox(tgtV, tmn, tmx);
        auto diag = [](const double* a, const double* b) {
            return std::sqrt((b[0]-a[0])*(b[0]-a[0]) + (b[1]-a[1])*(b[1]-a[1]) + (b[2]-a[2])*(b[2]-a[2]));
        };
        const double sd = diag(smn, smx), td = diag(tmn, tmx);
        const double sc = sd > 1e-12 ? td / sd : 1.0;
        for (size_t i = 0; i + 2 < start.size(); i += 3)
            for (int a = 0; a < 3; ++a)
                start[i+a] = float((start[i+a] - 0.5*(smn[a]+smx[a])) * sc + 0.5*(tmn[a]+tmx[a]));
    }

    FaceRig::NricpOptions no;
    const int steps = std::max(1, opts.stiffnessSteps);
    no.stiffness.clear();
    for (int i = 0; i < steps; ++i) {
        const double t = steps == 1 ? 0.0 : double(i) / (steps - 1);
        no.stiffness.push_back(opts.startStiffness * std::pow(opts.endStiffness / opts.startStiffness, t));
    }
    no.itersPerLevel = std::max(1, opts.itersPerLevel);
    no.candidates = 24;
    no.exactWarmStart = true;
    no.skipPrealign = true;   // aligned above
    no.landmarkWeight = opts.landmarkWeight;
    for (const auto& lm : opts.landmarks) {
        if (lm.sourceVertex < 0 || size_t(lm.sourceVertex) >= w.toUnique.size()) {
            r.error = "landmark source vertex " + std::to_string(lm.sourceVertex) + " is out of range";
            return r;
        }
        FaceRig::NricpLandmark l;
        l.tmplVertex = w.toUnique[size_t(lm.sourceVertex)];
        l.target = lm.target;
        no.landmarks.push_back(l);
    }

    FaceRig::NricpProgressFn prog;
    if (opts.progress) prog = [&](int a, int b) { return opts.progress(a, b); };
    const FaceRig::NricpResult fr = FaceRig::fit(start, uf, tgtV, tgtF, no, prog);
    if (!fr.ok) { r.error = "non-rigid fit did not converge (cancelled or degenerate meshes)"; return r; }

    // Vertices whose affine solve diverged come back non-finite. Fill them from their good
    // neighbours (repeated averaging over the triangle graph) so a few bad vertices never punch holes.
    std::vector<float> fitted = fr.fitted;
    {
        const size_t nu = fitted.size() / 3;
        std::vector<char> bad(nu, 0);
        for (size_t i = 0; i < nu; ++i)
            bad[i] = !(std::isfinite(fitted[i*3]) && std::isfinite(fitted[i*3+1]) && std::isfinite(fitted[i*3+2]));
        for (size_t i = 0; i < nu; ++i) r.divergedVertices += bad[i];
        for (int pass = 0; pass < 60 && r.divergedVertices > 0; ++pass) {
            std::vector<double> acc(nu * 3, 0.0);
            std::vector<int> cnt(nu, 0);
            for (size_t t = 0; t + 2 < uf.size(); t += 3)
                for (int a = 0; a < 3; ++a) {
                    const size_t va = size_t(uf[t + a]);
                    if (!bad[va]) continue;
                    for (int b = 0; b < 3; ++b) {
                        const size_t vb = size_t(uf[t + b]);
                        if (a == b || bad[vb]) continue;
                        for (int k = 0; k < 3; ++k) acc[va*3+k] += fitted[vb*3+k];
                        ++cnt[va];
                    }
                }
            bool any = false;
            for (size_t i = 0; i < nu; ++i)
                if (bad[i] && cnt[i] > 0) {
                    for (int k = 0; k < 3; ++k) fitted[i*3+k] = float(acc[i*3+k] / cnt[i]);
                    bad[i] = 0; any = true;
                }
            if (!any) break;
        }
        for (size_t i = 0; i < nu; ++i)   // isolated leftovers: keep the source position
            if (bad[i]) for (int k = 0; k < 3; ++k) fitted[i*3+k] = start[i*3+k];
    }

    r.positions.resize(srcV.size());
    for (size_t i = 0; i < w.toUnique.size(); ++i) {
        const size_t u = size_t(w.toUnique[i]) * 3;
        r.positions[i*3] = fitted[u]; r.positions[i*3+1] = fitted[u+1]; r.positions[i*3+2] = fitted[u+2];
    }
    if (fr.diag > 0) {
        r.meanResidualPct = 100.0 * fr.meanResidual / fr.diag;
        r.maxResidualPct = 100.0 * fr.maxResidual / fr.diag;
    }
    r.ok = true;
    return r;
}

bool parseLandmarksJson(const std::string& json, std::vector<Landmark>& out, std::string& error)
{
    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(json), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isArray()) { error = "landmarks must be a JSON array"; return false; }
    out.clear();
    for (const QJsonValue& v : doc.array()) {
        const QJsonObject o = v.toObject();
        const QJsonArray t = o.value("target").toArray();
        if (!o.value("source").isDouble() || t.size() != 3 || !t[0].isDouble() || !t[1].isDouble() || !t[2].isDouble()) {
            error = "each landmark needs {\"source\": <int>, \"target\": [x,y,z]}";
            return false;
        }
        Landmark l;
        l.sourceVertex = o.value("source").toInt(-1);
        l.target = {float(t[0].toDouble()), float(t[1].toDouble()), float(t[2].toDouble())};
        out.push_back(l);
    }
    return true;
}

}  // namespace MeshWrap
