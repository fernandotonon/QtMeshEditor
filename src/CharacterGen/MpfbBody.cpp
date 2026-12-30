#include "MpfbBody.h"

#include "CharacterAssets.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>
#include <cmath>
#include <map>

namespace CharacterGen {
namespace Mpfb {

namespace {

constexpr float kDmToM = 0.1f;

void fail(QString* error, const QString& msg) { if (error) *error = msg; }

QJsonObject jsonFromBlob(const QmcBundle& b, const QString& name, QString* error)
{
    const QByteArray raw = b.readBytes(name, error);
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &pe);
    if (!doc.isObject()) { fail(error, QStringLiteral("%1: %2").arg(name, pe.errorString())); return {}; }
    return doc.object();
}

struct Component { QString name; float weight; };

std::vector<Component> interpolate(const QJsonObject& macro, const QString& axis, float value)
{
    std::vector<Component> out;
    const QJsonArray parts = macro.value(axis).toObject().value(QStringLiteral("parts")).toArray();
    for (const QJsonValue& pv : parts) {
        const QJsonObject p = pv.toObject();
        const double lo = p.value(QStringLiteral("lowest")).toDouble(), hi = p.value(QStringLiteral("highest")).toDouble();
        if (!(value > lo && value < hi) || hi <= lo) continue;
        const double t = (value - lo) / (hi - lo);
        const QString low = p.value(QStringLiteral("low")).toString(), high = p.value(QStringLiteral("high")).toString();
        if (!low.isEmpty()) out.push_back({low, float(std::round((1.0 - t) * 10000.0) / 10000.0)});
        if (!high.isEmpty()) out.push_back({high, float(std::round(t * 10000.0) / 10000.0)});
    }
    return out;
}

std::vector<float> positionNormals(const std::vector<float>& pos, const std::vector<std::vector<uint32_t>>& faces,
                                   const std::vector<Dna::Mesh::Layout>& layouts)
{
    std::vector<float> n(pos.size(), 0.0f);
    for (const auto& f : faces)
        for (size_t k = 1; k + 1 < f.size(); ++k) {
            const uint32_t a = layouts[f[0]].position, b = layouts[f[k]].position, c = layouts[f[k + 1]].position;
            const float e1[3] = {pos[b * 3] - pos[a * 3], pos[b * 3 + 1] - pos[a * 3 + 1], pos[b * 3 + 2] - pos[a * 3 + 2]};
            const float e2[3] = {pos[c * 3] - pos[a * 3], pos[c * 3 + 1] - pos[a * 3 + 1], pos[c * 3 + 2] - pos[a * 3 + 2]};
            const float cr[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
            for (uint32_t v : {a, b, c})
                for (int i = 0; i < 3; ++i) n[v * 3 + i] += cr[i];
        }
    for (size_t v = 0; v + 2 < n.size(); v += 3) {
        const float l = std::sqrt(n[v] * n[v] + n[v + 1] * n[v + 1] + n[v + 2] * n[v + 2]);
        if (l > 1e-20f) { n[v] /= l; n[v + 1] /= l; n[v + 2] /= l; }
        else { n[v] = 0; n[v + 1] = 1; n[v + 2] = 0; }
    }
    return n;
}

/// The point a bone end sits at, from the shaped mesh: the mean of a helper cube group (CUBE) or of listed vertices (MEAN/VERTEX).
bool endPoint(const Data& d, const std::vector<float>& pos, const QJsonObject& spec, std::array<float, 3>& out)
{
    const QString strategy = spec.value(QStringLiteral("strategy")).toString();
    double sum[3] = {0, 0, 0};
    long count = 0;
    auto add = [&](long v) {
        if (v < 0 || size_t(v) * 3 + 2 >= pos.size()) return;
        for (int i = 0; i < 3; ++i) sum[i] += double(pos[size_t(v) * 3 + size_t(i)]);
        ++count;
    };
    if (strategy == QLatin1String("CUBE")) {
        const int g = d.groupNames.indexOf(spec.value(QStringLiteral("cube_name")).toString());
        if (g < 0) return false;
        for (int r = d.groupStart[size_t(g)]; r < d.groupStart[size_t(g) + 1]; ++r)
            for (int v = d.groupRanges[size_t(r) * 2]; v <= d.groupRanges[size_t(r) * 2 + 1]; ++v) add(v);
    } else if (strategy == QLatin1String("MEAN") || strategy == QLatin1String("VERTEX")) {
        const QJsonArray idx = spec.value(QStringLiteral("vertex_indices")).toArray();
        for (const QJsonValue& v : idx) { add(v.toInt(-1)); if (strategy == QLatin1String("VERTEX")) break; }
    } else {
        const QJsonArray p = spec.value(QStringLiteral("default_position")).toArray();
        if (p.size() != 3) return false;
        for (int i = 0; i < 3; ++i) out[size_t(i)] = float(p[i].toDouble());
        return true;
    }
    if (count == 0) return false;
    for (int i = 0; i < 3; ++i) out[size_t(i)] = float(sum[i] / double(count));
    return true;
}

}  // namespace

void Macros::clamp()
{
    for (float* v : {&gender, &age, &muscle, &weight, &height, &proportions}) *v = std::clamp(*v, 0.0f, 1.0f);
    for (float& r : race) r = std::clamp(r, 0.0f, 1.0f);
    if (race[0] + race[1] + race[2] <= 1e-4f) race = {1.0f / 3.0f, 1.0f / 3.0f, 1.0f / 3.0f};
}

int Data::targetIndexOf(const QString& name) const { return targetNames.indexOf(name); }

bool loadData(const QmcBundle& b, Data& out, QString* error)
{
    out = Data();
    QString e;
    out.basePositions = b.readFloat(QStringLiteral("base.positions"), &e);
    if (out.basePositions.empty() || out.basePositions.size() % 3) { fail(error, QStringLiteral("Bad MPFB bundle: base.positions. %1").arg(e)); return false; }
    out.texcoords = b.readFloat(QStringLiteral("base.texcoords"), &e);
    out.faceSize = b.readInt(QStringLiteral("body.face_size"), &e);
    out.faceVertex = b.readInt(QStringLiteral("body.face_vertex"), &e);
    out.faceUv = b.readInt(QStringLiteral("body.face_uv"), &e);
    size_t corners = 0;
    for (int s : out.faceSize) { if (s < 3) { fail(error, QStringLiteral("Bad MPFB bundle: a face has %1 corners.").arg(s)); return false; } corners += size_t(s); }
    if (out.faceSize.empty() || corners != out.faceVertex.size() || corners != out.faceUv.size()) { fail(error, QStringLiteral("Bad MPFB bundle: face arrays do not match.")); return false; }
    const int nv = int(out.basePositions.size() / 3), nt = int(out.texcoords.size() / 2);
    for (int v : out.faceVertex) if (v < 0 || v >= nv) { fail(error, QStringLiteral("Bad MPFB bundle: a face vertex is out of range.")); return false; }
    for (int t : out.faceUv) if (t < 0 || t >= nt) { fail(error, QStringLiteral("Bad MPFB bundle: a face uv is out of range.")); return false; }
    out.groupNames = QString::fromUtf8(b.readBytes(QStringLiteral("groups.names"), &e)).split(QLatin1Char('\n'));
    out.groupStart = b.readInt(QStringLiteral("groups.start"), &e);
    out.groupRanges = b.readInt(QStringLiteral("groups.ranges"), &e);
    if (out.groupStart.size() != size_t(out.groupNames.size()) + 1 || (out.groupStart.empty() ? 0 : size_t(out.groupStart.back()) * 2) != out.groupRanges.size()) {
        fail(error, QStringLiteral("Bad MPFB bundle: vertex groups.")); return false;
    }
    out.targetNames = QString::fromUtf8(b.readBytes(QStringLiteral("targets.names"), &e)).split(QLatin1Char('\n'));
    out.targetStart = b.readInt(QStringLiteral("targets.start"), &e);
    out.targetIndex = b.readInt(QStringLiteral("targets.index"), &e);
    out.targetDelta = b.readFloat(QStringLiteral("targets.delta"), &e);
    if (out.targetStart.size() != size_t(out.targetNames.size()) + 1 || size_t(out.targetStart.back()) != out.targetIndex.size()
        || out.targetDelta.size() != out.targetIndex.size() * 3) {
        fail(error, QStringLiteral("Bad MPFB bundle: targets.")); return false;
    }
    for (int i : out.targetIndex) if (i < 0 || i >= nv) { fail(error, QStringLiteral("Bad MPFB bundle: a target moves vertex %1 (the mesh has %2).").arg(i).arg(nv)); return false; }
    QString je;
    out.macro = jsonFromBlob(b, QStringLiteral("macro"), &je);
    if (out.macro.contains(QStringLiteral("macrotargets"))) out.macro = out.macro.value(QStringLiteral("macrotargets")).toObject();   // macro.json wraps the axes
    out.rig = jsonFromBlob(b, QStringLiteral("rig"), &je);
    out.weights = jsonFromBlob(b, QStringLiteral("weights"), &je);
    if (out.macro.isEmpty() || out.rig.isEmpty() || out.weights.isEmpty()) { fail(error, QStringLiteral("Bad MPFB bundle: JSON blobs. %1").arg(je)); return false; }
    const QJsonObject meta = jsonFromBlob(b, QStringLiteral("meta"), nullptr);
    out.bodyVertices = meta.value(QStringLiteral("bodyVertices")).toInt(13380);
    out.rigName = meta.value(QStringLiteral("rig")).toString();
    if (out.bodyVertices <= 0 || out.bodyVertices > nv) { fail(error, QStringLiteral("Bad MPFB bundle: body vertex count.")); return false; }
    for (int v : out.faceVertex) if (v >= out.bodyVertices) { fail(error, QStringLiteral("Bad MPFB bundle: a body face uses a helper vertex.")); return false; }
    return true;
}

bool loadDataFromFile(const QString& path, Data& out, QString* error)
{
    QmcBundle b;
    QString e;
    if (!b.open(path, &e)) { fail(error, e); return false; }
    return loadData(b, out, error);
}

QString bundlePath()
{
    const QString env = qEnvironmentVariable("QTMESH_MPFB_BUNDLE");
    if (!env.isEmpty()) return env;
    return QDir(CharacterAssets::dir()).filePath(QStringLiteral("mpfb_body.qmcb"));
}

std::vector<MacroTarget> macroTargets(const QJsonObject& macro, const Macros& mIn, float cutoff)
{
    Macros m = mIn;
    m.clamp();
    const std::vector<Component> gender = interpolate(macro, QStringLiteral("gender"), m.gender),
        age = interpolate(macro, QStringLiteral("age"), m.age), muscle = interpolate(macro, QStringLiteral("muscle"), m.muscle),
        weight = interpolate(macro, QStringLiteral("weight"), m.weight), height = interpolate(macro, QStringLiteral("height"), m.height),
        proportions = interpolate(macro, QStringLiteral("proportions"), m.proportions);
    std::vector<MacroTarget> out;
    auto push = [&](const QString& name, float w) { if (w > cutoff) out.push_back({name, w}); };
    static const char* kRaces[3] = {"asian", "caucasian", "african"};
    for (int r = 0; r < 3; ++r)
        if (m.race[size_t(r)] > 1e-4f)
            for (const Component& a : age)
                for (const Component& g : gender)
                    push(QStringLiteral("macrodetails/%1-%2-%3").arg(QLatin1String(kRaces[r]), g.name, a.name), m.race[size_t(r)] * g.weight * a.weight);
    for (const Component& g : gender)
        for (const Component& a : age)
            for (const Component& mu : muscle)
                for (const Component& we : weight) {
                    const float base = g.weight * a.weight * mu.weight * we.weight;
                    const QString stem = QStringLiteral("%1-%2-%3-%4").arg(g.name, a.name, mu.name, we.name);
                    push(QStringLiteral("macrodetails/universal-") + stem, base);
                    for (const Component& h : height) push(QStringLiteral("macrodetails/height/%1-%2").arg(stem, h.name), base * h.weight);
                    if (a.name != QLatin1String("baby"))   // the pack has no baby proportions targets
                        for (const Component& p : proportions) push(QStringLiteral("macrodetails/proportions/%1-%2").arg(stem, p.name), base * p.weight);
                }
    return out;
}

std::vector<float> shapedPositions(const Data& d, const Params& p, QStringList* missing)
{
    std::vector<float> pos = d.basePositions;
    auto apply = [&](const QString& name, float w) {
        const int t = d.targetIndexOf(name);
        if (t < 0) { if (missing) missing->push_back(name); return; }
        for (int k = d.targetStart[size_t(t)]; k < d.targetStart[size_t(t) + 1]; ++k) {
            const size_t v = size_t(d.targetIndex[size_t(k)]) * 3;
            for (size_t i = 0; i < 3; ++i) pos[v + i] += d.targetDelta[size_t(k) * 3 + i] * w;
        }
    };
    for (const MacroTarget& t : macroTargets(d.macro, p.macros)) apply(t.name, t.weight);
    for (const auto& kv : p.details) apply(kv.first, kv.second);
    return pos;
}

Dna::Rig buildRig(const Data& d, const Params& p, BuildReport* report, QString* error)
{
    BuildReport local;
    BuildReport& rep = report ? *report : local;
    rep = BuildReport();
    Dna::Rig rig;
    rig.nameTag.clear();
    rig.descriptor.name = QStringLiteral("Character");
    rig.descriptor.translationUnit = QStringLiteral("m");
    rig.descriptor.coordinateSystem = QStringLiteral("x=left y=up z=front");
    rig.flipV = true;   // MakeHuman UVs have a bottom-left origin
    if (!d.valid()) { fail(error, QStringLiteral("The MPFB data is not loaded.")); return rig; }

    QStringList missing;
    const std::vector<float> shaped = shapedPositions(d, p, &missing);
    rep.targetsApplied = int(macroTargets(d.macro, p.macros).size() + p.details.size()) - int(missing.size());
    for (const QString& m : missing) rep.warnings << QStringLiteral("Target '%1' is not in the data.").arg(m);

    // ---- skeleton: parents first, identity orientations, joint positions from the shaped helper cubes -------------------------
    const QStringList bones = d.rig.keys();
    std::vector<QString> order;
    std::map<QString, int> index;
    std::vector<QString> pending(bones.begin(), bones.end());
    // roots first, then children whose parent is placed (a simple stable topological pass)
    for (size_t guard = 0; !pending.empty() && guard <= bones.size(); ++guard) {
        std::vector<QString> next;
        for (const QString& n : pending) {
            const QString par = d.rig.value(n).toObject().value(QStringLiteral("parent")).toString();
            if (par.isEmpty() || index.count(par)) { index[n] = int(order.size()); order.push_back(n); }
            else next.push_back(n);
        }
        if (next.size() == pending.size()) break;
        pending = std::move(next);
    }
    if (!pending.empty() || order.empty()) { fail(error, QStringLiteral("The MPFB rig has a bone with an unknown parent.")); return rig; }
    std::vector<std::array<float, 3>> head(order.size());
    for (size_t i = 0; i < order.size(); ++i)
        if (!endPoint(d, shaped, d.rig.value(order[i]).toObject().value(QStringLiteral("head")).toObject(), head[i])) {
            fail(error, QStringLiteral("Cannot place the bone '%1' on the shaped body.").arg(order[i]));
            return rig;
        }
    for (size_t i = 0; i < order.size(); ++i) {
        Dna::Joint j;
        j.name = order[i];
        const QString par = d.rig.value(order[i]).toObject().value(QStringLiteral("parent")).toString();
        j.parent = par.isEmpty() ? -1 : index[par];
        for (size_t k = 0; k < 3; ++k)
            j.translation[k] = double(head[i][k] - (j.parent >= 0 ? head[size_t(j.parent)][k] : 0.0f)) * double(kDmToM);
        rig.joints.push_back(j);
        rig.lodJointIndices.push_back(int(i));
    }
    rep.joints = int(rig.joints.size());

    // ---- body mesh -----------------------------------------------------------------------------------------------------------
    Dna::Mesh m;
    m.name = QStringLiteral("body");
    const int V = d.bodyVertices;
    m.positions.resize(size_t(V) * 3);
    for (size_t i = 0; i < m.positions.size(); ++i) m.positions[i] = shaped[i] * kDmToM;
    m.uvs = d.texcoords;
    std::map<std::pair<int, int>, uint32_t> layoutOf;
    size_t c = 0;
    for (int s : d.faceSize) {
        std::vector<uint32_t> face;
        for (int k = 0; k < s; ++k, ++c) {
            const std::pair<int, int> key{d.faceVertex[c], d.faceUv[c]};
            auto it = layoutOf.find(key);
            if (it == layoutOf.end()) {
                it = layoutOf.emplace(key, uint32_t(m.layouts.size())).first;
                m.layouts.push_back({uint32_t(key.first), uint32_t(key.second), uint32_t(key.first)});
            }
            face.push_back(it->second);
        }
        rep.bodyTriangles += s - 2;
        m.faces.push_back(std::move(face));
    }
    m.normals = positionNormals(m.positions, m.faces, m.layouts);
    // skin: the strongest four influences per vertex, renormalised; a vertex without weights follows the root
    m.skin.assign(size_t(V), {});
    for (const QString& bn : d.weights.keys()) {
        const auto bi = index.find(bn);
        if (bi == index.end()) continue;
        for (const QJsonValue& e : d.weights.value(bn).toArray()) {
            const QJsonArray pr = e.toArray();
            const int v = pr.at(0).toInt(-1);
            if (v < 0 || v >= V || pr.at(1).toDouble() <= 0.0) continue;
            m.skin[size_t(v)].push_back({uint16_t(bi->second), float(pr.at(1).toDouble())});
        }
    }
    int unweighted = 0;
    for (auto& row : m.skin) {
        if (row.empty()) { row.push_back({0, 1.0f}); ++unweighted; continue; }
        std::sort(row.begin(), row.end(), [](const Dna::SkinInfluence& a, const Dna::SkinInfluence& b) { return a.weight > b.weight; });
        if (row.size() > 4) row.resize(4);
        float sum = 0.0f;
        for (const auto& s : row) sum += s.weight;
        for (auto& s : row) s.weight /= sum;
    }
    if (unweighted) rep.warnings << QStringLiteral("%1 body vertices have no skin weights (bound to the root).").arg(unweighted);
    rep.bodyVertices = V;
    float lo = 1e9f, hi = -1e9f;
    for (size_t i = 1; i < m.positions.size(); i += 3) { lo = std::min(lo, m.positions[i]); hi = std::max(hi, m.positions[i]); }
    rep.heightMetres = hi - lo;
    rep.meshNames << m.name;
    rig.meshes.push_back(std::move(m));
    if (!p.facePlusZ) Dna::yawRig(rig, 3.14159265358979323846);
    return rig;
}

}  // namespace Mpfb
}  // namespace CharacterGen
