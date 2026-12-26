#include "CharacterModel.h"
#include "MouthFit.h"
#include "Proportions.h"
#include "EyeTexture.h"
#include "Clothing.h"
#include "Eyelashes.h"
#include "LidClose.h"
#include "MouthMorphRepair.h"
#include "HairTint.h"
#include <QImage>
#include <QBuffer>
#include "HairLibrary.h"

#include "../AppStorage.h"
#include "../BodyFromPhoto/SamBodyRetarget.h"

#include <QColor>
#include <QElapsedTimer>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <QHash>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <limits>
#include <map>
#include <random>
#include <set>
#include <unordered_map>

namespace CharacterGen {

namespace {

constexpr int kIctChinVertex = 966;   // ICT-FaceKit Multi-PIE landmark 8
constexpr float kCmToM = 0.01f;

bool fail(QString* e, const QString& msg)
{
    if (e) *e = msg;
    return false;
}

struct Quat {
    float x, y, z, w;
};
Quat mul(const Quat& a, const Quat& b)
{
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
std::array<float, 3> rotate(const Quat& q, const std::array<float, 3>& v)
{
    const float tx = 2 * (q.y * v[2] - q.z * v[1]), ty = 2 * (q.z * v[0] - q.x * v[2]), tz = 2 * (q.x * v[1] - q.y * v[0]);
    return {v[0] + q.w * tx + (q.y * tz - q.z * ty), v[1] + q.w * ty + (q.z * tx - q.x * tz), v[2] + q.w * tz + (q.x * ty - q.y * tx)};
}

float smoothstep(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

/// Per-position normals (area weighted) from the faces of a mesh whose layouts have normal == position.
std::vector<float> positionNormals(const std::vector<float>& pos, const std::vector<std::vector<uint32_t>>& faces,
                                   const std::vector<Dna::Mesh::Layout>& layouts)
{
    std::vector<float> n(pos.size(), 0.0f);
    for (const auto& f : faces) {
        for (size_t k = 1; k + 1 < f.size(); ++k) {
            const uint32_t a = layouts[f[0]].position, b = layouts[f[k]].position, c = layouts[f[k + 1]].position;
            const float e1[3] = {pos[b * 3] - pos[a * 3], pos[b * 3 + 1] - pos[a * 3 + 1], pos[b * 3 + 2] - pos[a * 3 + 2]};
            const float e2[3] = {pos[c * 3] - pos[a * 3], pos[c * 3 + 1] - pos[a * 3 + 1], pos[c * 3 + 2] - pos[a * 3 + 2]};
            const float cr[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
            for (uint32_t v : {a, b, c})
                for (int i = 0; i < 3; ++i) n[v * 3 + i] += cr[i];
        }
    }
    for (size_t v = 0; v + 2 < n.size(); v += 3) {
        const float l = std::sqrt(n[v] * n[v] + n[v + 1] * n[v + 1] + n[v + 2] * n[v + 2]);
        if (l > 1e-20f) { n[v] /= l; n[v + 1] /= l; n[v + 2] /= l; }
        else { n[v] = 0; n[v + 1] = 1; n[v + 2] = 0; }
    }
    return n;
}


using EdgeKey = uint64_t;
EdgeKey edgeKey(uint32_t a, uint32_t b) { return a < b ? (uint64_t(a) << 32) | b : (uint64_t(b) << 32) | a; }

/// Chain undirected edges (each vertex normally has two) into closed loops of vertex ids. Open chains are dropped.
std::vector<std::vector<uint32_t>> chainLoops(const std::vector<std::pair<uint32_t, uint32_t>>& edges)
{
    std::unordered_map<uint32_t, std::vector<uint32_t>> adj;
    for (const auto& e : edges) { adj[e.first].push_back(e.second); adj[e.second].push_back(e.first); }
    std::unordered_map<EdgeKey, bool> used;
    std::vector<std::vector<uint32_t>> loops;
    for (const auto& e : edges) {
        if (used[edgeKey(e.first, e.second)]) continue;
        std::vector<uint32_t> loop{e.first};
        uint32_t prev = e.first, cur = e.second;
        used[edgeKey(e.first, e.second)] = true;
        bool closed = false;
        for (size_t guard = 0; guard <= edges.size(); ++guard) {
            if (cur == loop.front()) { closed = true; break; }
            loop.push_back(cur);
            uint32_t next = UINT32_MAX;
            for (uint32_t n : adj[cur])
                if (n != prev && !used[edgeKey(cur, n)]) { next = n; break; }
            if (next == UINT32_MAX) {   // maybe the way back to the start
                for (uint32_t n : adj[cur]) if (n == loop.front() && !used[edgeKey(cur, n)]) { next = n; break; }
            }
            if (next == UINT32_MAX) break;
            used[edgeKey(cur, next)] = true;
            prev = cur;
            cur = next;
        }
        if (closed && loop.size() >= 3) loops.push_back(std::move(loop));
    }
    return loops;
}


/// A closed ring seen from an axis: radius as a function of angle (piecewise linear, wraps around).
struct PolarRing {
    std::vector<std::pair<float, float>> pts;   // (angle, radius) sorted by angle
    bool valid() const { return pts.size() >= 3; }
    float at(float th) const
    {
        const size_t n = pts.size();
        if (n == 0) return 0.0f;
        size_t hi = 0;
        while (hi < n && pts[hi].first < th) ++hi;
        const size_t lo = (hi + n - 1) % n;
        hi %= n;
        float a0 = pts[lo].first, a1 = pts[hi].first, t = th;
        const float tp = 6.2831853f;
        if (a1 < a0) a1 += tp;
        if (t < a0) t += tp;
        const float u = a1 > a0 ? std::min(1.0f, std::max(0.0f, (t - a0) / (a1 - a0))) : 0.0f;
        return pts[lo].second + u * (pts[hi].second - pts[lo].second);
    }
    /// Build from scattered (x,z) points around the axis (cx,cz): the outermost point per angular bin; empty bins borrow a neighbour.
    static PolarRing fromScatter(const std::vector<std::array<float, 2>>& xz, float cx, float cz, int bins = 48)
    {
        std::vector<float> r(size_t(bins), -1.0f);
        for (const auto& q : xz) {
            const float dx = q[0] - cx, dz = q[1] - cz;
            int b = int((std::atan2(dz, dx) + 3.14159265f) / 6.2831853f * float(bins));
            b = std::min(bins - 1, std::max(0, b));
            r[size_t(b)] = std::max(r[size_t(b)], std::sqrt(dx * dx + dz * dz));
        }
        PolarRing out;
        for (int pass = 0; pass < bins; ++pass)
            for (int b = 0; b < bins; ++b)
                if (r[size_t(b)] < 0) {
                    const float l = r[size_t((b + bins - 1) % bins)], h = r[size_t((b + 1) % bins)];
                    if (l >= 0 && h >= 0) r[size_t(b)] = 0.5f * (l + h); else if (l >= 0) r[size_t(b)] = l; else if (h >= 0) r[size_t(b)] = h;
                }
        for (int b = 0; b < bins; ++b)
            if (r[size_t(b)] >= 0) out.pts.push_back({(float(b) + 0.5f) / float(bins) * 6.2831853f - 3.14159265f, r[size_t(b)]});
        return out;
    }
};

bool pointInPolygon(float x, float z, const std::vector<std::array<float, 2>>& poly)
{
    bool in = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
        if (((poly[i][1] > z) != (poly[j][1] > z)) && (x < (poly[j][0] - poly[i][0]) * (z - poly[i][1]) / (poly[j][1] - poly[i][1]) + poly[i][0]))
            in = !in;
    return in;
}

/// The closed outline where the mesh crosses the horizontal plane y = planeY, as (x,z); the loop enclosing (cx,cz) with the smallest
/// area (the neck, not the shoulders or an arm). Empty when none encloses it.
std::vector<std::array<float, 2>> sliceLoopAround(const std::vector<float>& posM, const std::vector<int>& faces, float planeY, float cx, float cz)
{
    std::unordered_map<EdgeKey, uint32_t> id;
    std::vector<std::array<float, 2>> pt;
    std::vector<std::pair<uint32_t, uint32_t>> segs;
    auto crossing = [&](int a, int b) -> uint32_t {
        auto it = id.find(edgeKey(uint32_t(a), uint32_t(b)));
        if (it != id.end()) return it->second;
        const float ya = posM[size_t(a) * 3 + 1], yb = posM[size_t(b) * 3 + 1];
        const float t = (planeY - ya) / (yb - ya);
        pt.push_back({posM[size_t(a) * 3] + t * (posM[size_t(b) * 3] - posM[size_t(a) * 3]),
                      posM[size_t(a) * 3 + 2] + t * (posM[size_t(b) * 3 + 2] - posM[size_t(a) * 3 + 2])});
        const uint32_t n = uint32_t(pt.size() - 1);
        id.emplace(edgeKey(uint32_t(a), uint32_t(b)), n);
        return n;
    };
    for (size_t f = 0; f + 2 < faces.size(); f += 3) {
        uint32_t c[2] = {0, 0};
        int nc = 0;
        for (int k = 0; k < 3; ++k) {
            const int a = faces[f + size_t(k)], b = faces[f + size_t((k + 1) % 3)];
            const float da = posM[size_t(a) * 3 + 1] - planeY, db = posM[size_t(b) * 3 + 1] - planeY;
            if ((da < 0) != (db < 0) && da != db) { if (nc < 2) { c[nc] = crossing(a, b); } ++nc; }
        }
        if (nc == 2 && c[0] != c[1]) segs.push_back({c[0], c[1]});
    }
    std::vector<std::array<float, 2>> best;
    double bestArea = 1e30;
    for (const auto& loop : chainLoops(segs)) {
        std::vector<std::array<float, 2>> poly;
        double a = 0;
        for (size_t i = 0; i < loop.size(); ++i) {
            poly.push_back(pt[loop[i]]);
            const auto& u = pt[loop[i]]; const auto& v = pt[loop[(i + 1) % loop.size()]];
            a += double(u[0]) * v[1] - double(v[0]) * u[1];
        }
        a = std::fabs(0.5 * a);
        if (pointInPolygon(cx, cz, poly) && a < bestArea) { bestArea = a; best = std::move(poly); }
    }
    return best;
}

/// Signed area of a loop in the x/z plane (positive = counter-clockwise seen from +Y... sign only matters for comparing two loops).
float loopArea(const std::vector<uint32_t>& loop, const std::vector<float>& pos)
{
    double a = 0;
    for (size_t i = 0; i < loop.size(); ++i) {
        const size_t j = (i + 1) % loop.size();
        a += double(pos[size_t(loop[i]) * 3]) * pos[size_t(loop[j]) * 3 + 2] - double(pos[size_t(loop[j]) * 3]) * pos[size_t(loop[i]) * 3 + 2];
    }
    return float(0.5 * a);
}

/// Bridge two closed loops with a triangle strip (greedy shortest diagonal). Returns triangles as (index into A, index into B) pairs:
/// each triangle is {a0,a1,b0}+flag, expressed through the callback so the caller maps ids. Both loops must wind the same way.
struct StripTri { int ia0, ia1, ib0, ib1; bool aEdge; };   // aEdge: triangle (A[ia0], A[ia1], B[ib0]); else (A[ia0], B[ib1], B[ib0])
std::vector<StripTri> zipLoops(const std::vector<std::array<float, 3>>& A, const std::vector<std::array<float, 3>>& B)
{
    auto d2 = [](const std::array<float, 3>& x, const std::array<float, 3>& y) {
        return (x[0] - y[0]) * (x[0] - y[0]) + (x[1] - y[1]) * (x[1] - y[1]) + (x[2] - y[2]) * (x[2] - y[2]);
    };
    const int nA = int(A.size()), nB = int(B.size());
    // start B at the vertex nearest A[0]
    if (nA == 0 || nB == 0) return {};
    int b0 = 0;
    float best = 1e30f;
    for (int i = 0; i < nB; ++i) { const float d = d2(A[0], B[size_t(i)]); if (d < best) { best = d; b0 = i; } }
    std::vector<StripTri> out;
    int ia = 0, ib = 0;   // steps taken along A and B
    while (ia < nA || ib < nB) {
        const int a = ia % nA, a1 = (ia + 1) % nA, b = (b0 + ib) % nB, b1 = (b0 + ib + 1) % nB;
        bool advanceA;
        if (ia >= nA) advanceA = false;
        else if (ib >= nB) advanceA = true;
        else advanceA = d2(A[size_t(a1)], B[size_t(b)]) <= d2(A[size_t(a)], B[size_t(b1)]);
        if (advanceA) { out.push_back({a, a1, b, b, true}); ++ia; }
        else { out.push_back({a, a, b, b1, false}); ++ib; }
    }
    return out;
}

QStringList jsonStrings(const QJsonValue& v)
{
    QStringList out;
    for (const auto& s : v.toArray()) out << s.toString();
    return out;
}

}  // namespace

const IctPart* Assets::part(const QString& name) const
{
    for (const auto& p : parts)
        if (p.name == name) return &p;
    return nullptr;
}

bool loadAssets(const QmcBundle& mhr, const QmcBundle& ict, Assets& a, QString* error)
{
    a = Assets();
    QString e;
    auto needF = [&](const QmcBundle& b, const char* n, std::vector<float>& out) {
        out = b.readFloat(QString::fromLatin1(n), &e);
        return !out.empty();
    };
    auto needI = [&](const QmcBundle& b, const char* n, std::vector<int32_t>& out) {
        out = b.readInt(QString::fromLatin1(n), &e);
        return !out.empty();
    };
    if (!needF(mhr, "base", a.mhrBase) || !needF(mhr, "shape_vectors", a.mhrShapeVectors) || !needI(mhr, "faces", a.mhrFaces)
        || !needI(mhr, "texcoord_faces", a.mhrTexFaces) || !needF(mhr, "texcoords", a.mhrTexcoords)
        || !needI(mhr, "parents", a.jointParents) || !needF(mhr, "joint_offsets", a.jointOffsets)
        || !needF(mhr, "joint_prerot", a.jointPrerot) || !needI(mhr, "skin_count", a.skinCount)
        || !needI(mhr, "skin_joint", a.skinJoint) || !needF(mhr, "skin_weight", a.skinWeight))
        return fail(error, QStringLiteral("MHR bundle: %1").arg(e));
    a.mhrVertices = int(a.mhrBase.size() / 3);
    const auto sv = mhr.shapeOf(QStringLiteral("shape_vectors"));
    a.mhrShapes = sv.size() == 3 ? int(sv[0]) : 0;
    const int J = int(a.jointParents.size());
    if (a.mhrVertices <= 0 || a.mhrShapes <= 0 || a.mhrShapeVectors.size() != size_t(a.mhrShapes) * a.mhrBase.size()
        || a.mhrFaces.size() != a.mhrTexFaces.size() || a.mhrFaces.size() % 3 != 0
        || a.jointOffsets.size() != size_t(J) * 3 || a.jointPrerot.size() != size_t(J) * 4
        || a.skinCount.size() != size_t(a.mhrVertices) || a.skinJoint.size() != a.skinWeight.size())
        return fail(error, QStringLiteral("MHR bundle: inconsistent array sizes"));
    const QJsonObject mmeta = QJsonDocument::fromJson(mhr.readBytes(QStringLiteral("meta"))).object();
    a.jointNames = jsonStrings(mmeta.value(QStringLiteral("joint_names")));
    if (a.jointNames.size() != J) return fail(error, QStringLiteral("MHR bundle: %1 joint names for %2 joints").arg(a.jointNames.size()).arg(J));
    for (int j = 0; j < J; ++j)
        if (a.jointParents[size_t(j)] >= j) return fail(error, QStringLiteral("MHR bundle: joint %1 is not after its parent").arg(j));
    a.skinStart.assign(size_t(a.mhrVertices) + 1, 0);
    for (int v = 0; v < a.mhrVertices; ++v) {
        if (a.skinCount[size_t(v)] < 0) return fail(error, QStringLiteral("MHR bundle: negative skin count"));
        a.skinStart[size_t(v) + 1] = a.skinStart[size_t(v)] + uint32_t(a.skinCount[size_t(v)]);
    }
    if (a.skinStart.back() != a.skinJoint.size()) return fail(error, QStringLiteral("MHR bundle: skin counts do not add up"));
    for (int32_t j : a.skinJoint)
        if (j < 0 || j >= J) return fail(error, QStringLiteral("MHR bundle: skin joint out of range"));
    for (int32_t f : a.mhrFaces)
        if (f < 0 || f >= a.mhrVertices) return fail(error, QStringLiteral("MHR bundle: face index out of range"));
    for (int32_t f : a.mhrTexFaces)
        if (f < 0 || size_t(f) * 2 + 1 >= a.mhrTexcoords.size()) return fail(error, QStringLiteral("MHR bundle: texcoord index out of range"));

    if (!mhr.shapeOf(QStringLiteral("arkit_delta")).empty()) {
        QString e2;
        a.mhrArkit = mhr.readFloat(QStringLiteral("arkit_delta"), &e2);
        if (a.mhrArkit.empty()) return fail(error, QStringLiteral("MHR bundle: arkit_delta: %1").arg(e2));
    }
    if (!mhr.shapeOf(QStringLiteral("eye_drop")).empty()) {
        const QByteArray eb = mhr.readBytes(QStringLiteral("eye_drop"), nullptr);
        a.mhrEyeDrop.assign(eb.begin(), eb.end());
    }
    for (auto [name, dst] : {std::pair<const char*, std::vector<int32_t>*>{"landmark_eye_l", &a.landmarkEyeL}, {"landmark_eye_r", &a.landmarkEyeR},
                              {"landmark_lip", &a.landmarkLip}})
        if (!mhr.shapeOf(QString::fromLatin1(name)).empty()) {
            std::vector<int32_t> v;
            if (needI(mhr, name, v)) *dst = std::move(v);
        }
    if (!mhr.shapeOf(QStringLiteral("eye_open")).empty()) a.mhrEyeOpen = mhr.readFloat(QStringLiteral("eye_open"), nullptr);
    if (!needF(ict, "neutral", a.ictNeutral) || !needF(ict, "texcoords", a.ictTexcoords) || !needI(ict, "poly_size", a.polySize)
        || !needI(ict, "poly_vertex", a.polyVertex) || !needI(ict, "poly_texcoord", a.polyTexcoord)
        || !needF(ict, "identity", a.ictIdentity) || !needF(ict, "expression", a.ictExpression))
        return fail(error, QStringLiteral("ICT bundle: %1").arg(e));
    a.ictVertices = int(a.ictNeutral.size() / 3);
    const auto iv = ict.shapeOf(QStringLiteral("identity")), ev = ict.shapeOf(QStringLiteral("expression"));
    a.ictIdentities = iv.size() == 3 ? int(iv[0]) : 0;
    a.ictExpressions = ev.size() == 3 ? int(ev[0]) : 0;
    if (a.ictVertices <= 0 || a.ictIdentity.size() != size_t(a.ictIdentities) * a.ictNeutral.size()
        || a.ictExpression.size() != size_t(a.ictExpressions) * a.ictNeutral.size() || a.polyVertex.size() != a.polyTexcoord.size())
        return fail(error, QStringLiteral("ICT bundle: inconsistent array sizes"));
    a.polyStart.assign(a.polySize.size() + 1, 0);
    for (size_t p = 0; p < a.polySize.size(); ++p) {
        if (a.polySize[p] < 3) return fail(error, QStringLiteral("ICT bundle: degenerate polygon"));
        a.polyStart[p + 1] = a.polyStart[p] + uint32_t(a.polySize[p]);
    }
    if (a.polyStart.back() != a.polyVertex.size()) return fail(error, QStringLiteral("ICT bundle: polygon sizes do not add up"));
    for (int32_t v : a.polyVertex)
        if (v < 0 || v >= a.ictVertices) return fail(error, QStringLiteral("ICT bundle: polygon vertex out of range"));
    for (int32_t t : a.polyTexcoord)
        if (t < 0 || size_t(t) * 2 + 1 >= a.ictTexcoords.size()) return fail(error, QStringLiteral("ICT bundle: polygon texcoord out of range"));
    const QJsonObject imeta = QJsonDocument::fromJson(ict.readBytes(QStringLiteral("meta"))).object();
    a.expressionNames = jsonStrings(imeta.value(QStringLiteral("expression_names")));
    if (a.expressionNames.size() != a.ictExpressions)
        return fail(error, QStringLiteral("ICT bundle: %1 expression names for %2 shapes").arg(a.expressionNames.size()).arg(a.ictExpressions));
    for (const auto& pv : imeta.value(QStringLiteral("parts")).toArray()) {
        const QJsonObject po = pv.toObject();
        IctPart p;
        p.name = po.value(QStringLiteral("name")).toString();
        p.v0 = po.value(QStringLiteral("v0")).toInt();
        p.v1 = po.value(QStringLiteral("v1")).toInt();
        p.p0 = po.value(QStringLiteral("p0")).toInt();
        p.p1 = po.value(QStringLiteral("p1")).toInt();
        if (p.v0 < 0 || p.v1 >= a.ictVertices || p.p0 < 0 || p.p1 >= int(a.polySize.size()))
            return fail(error, QStringLiteral("ICT bundle: part '%1' is out of range").arg(p.name));
        a.parts.push_back(p);
    }
    if (a.parts.empty() || kIctChinVertex >= a.ictVertices) return fail(error, QStringLiteral("ICT bundle: no parts"));
    return true;
}

const HairStyle* Assets::hairStyle(const QString& name) const
{
    for (const HairStyle& s : hairStyles)
        if (s.name == name) return &s;
    return nullptr;
}

QStringList Assets::hairStyleNames() const
{
    QStringList names;
    for (const HairStyle& s : hairStyles) names << s.name;
    return names;
}

bool loadHairBundle(const QmcBundle& hair, Assets& a, QString* error)
{
    a.hairStyles.clear();
    QString e;
    const QJsonObject meta = QJsonDocument::fromJson(hair.readBytes(QStringLiteral("meta"))).object();
    const QJsonArray styles = meta.value(QStringLiteral("styles")).toArray();
    for (const QJsonValue& sv : styles) {
        HairStyle s;
        s.name = sv.toObject().value(QStringLiteral("name")).toString();
        const QString p = QStringLiteral("hair.") + s.name + QLatin1Char('.');
        s.tri = hair.readInt(p + QStringLiteral("tri"), &e);
        s.bary = hair.readFloat(p + QStringLiteral("bary"), &e);
        s.offset = hair.readFloat(p + QStringLiteral("off"), &e);
        s.uv = hair.readFloat(p + QStringLiteral("uv"), &e);
        s.polySize = hair.readInt(p + QStringLiteral("poly_size"), &e);
        s.polyVertex = hair.readInt(p + QStringLiteral("poly_vertex"), &e);
        s.polyUv = hair.readInt(p + QStringLiteral("poly_uv"), &e);
        s.texturePng = hair.readBytes(p + QStringLiteral("texture"), &e);
        const size_t n = s.tri.size() / 3;
        bool ok = !s.name.isEmpty() && n > 0 && s.tri.size() == n * 3 && s.bary.size() == n * 3 && s.offset.size() == n * 3
                  && !s.polySize.empty() && s.polyVertex.size() == s.polyUv.size() && !s.texturePng.isEmpty();
        for (int32_t t : s.tri) ok = ok && t >= 0 && t < a.mhrVertices;
        size_t corners = 0;
        for (int32_t sz : s.polySize) { ok = ok && sz >= 3; corners += size_t(std::max(sz, 0)); }
        ok = ok && corners == s.polyVertex.size();
        for (int32_t v : s.polyVertex) ok = ok && v >= 0 && size_t(v) < n;
        for (int32_t u : s.polyUv) ok = ok && u >= 0 && size_t(u) * 2 < s.uv.size();
        if (!ok) return fail(error, QStringLiteral("Hair bundle: style '%1' is inconsistent").arg(s.name));
        a.hairStyles.push_back(std::move(s));
    }
    return true;
}

bool loadAssetsFromDir(const QString& dir, Assets& out, QString* error)
{
    QmcBundle mhr, ict;
    QString e;
    if (!mhr.open(dir + QStringLiteral("/mhr_character.qmcb"), &e)) return fail(error, e);
    if (!ict.open(dir + QStringLiteral("/ict_character.qmcb"), &e)) return fail(error, e);
    if (!loadAssets(mhr, ict, out, error)) return false;
    // the hair bundle is optional (hosted separately); a file that is there but broken is reported, one that is missing is not
    const QString hairPath = dir + QStringLiteral("/hair_character.qmcb");
    if (QFileInfo::exists(hairPath)) {
        QmcBundle hair;
        if (!hair.open(hairPath, &e) || !loadHairBundle(hair, out, &e)) {
            out.hairStyles.clear();
            if (error) *error = e;   // not fatal: the caller may ignore it, the body assets are fine
        }
    }
    return true;
}

std::vector<float> randomCoefficients(uint32_t seed, int count, float sigma, int modes)
{
    std::vector<float> c(size_t(std::max(0, count)), 0.0f);
    // A small deterministic generator (splitmix64 + Box-Muller): the same seed gives the same character on every platform, which
    // std::normal_distribution does not promise. Not for security purposes: it only picks a random-looking body shape.
    uint64_t state = uint64_t(seed) * 0x9E3779B97F4A7C15ull + 0x1234567ull;
    auto next01 = [&state]() {
        state += 0x9E3779B97F4A7C15ull;
        uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        return (double(z >> 11) + 0.5) / 9007199254740992.0;   // (0,1)
    };
    for (int i = 0; i < count; ++i) {
        const double u1 = next01(), u2 = next01();
        const float g = std::clamp(float(std::sqrt(-2.0 * std::log(u1)) * std::cos(6.283185307179586 * u2)), -3.0f, 3.0f);
        if (i < modes) c[size_t(i)] = g * sigma;
    }
    return c;
}

bool parseCoefficients(const QString& text, std::vector<float>& out, int limit, QString* error)
{
    for (const QString& item : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const QStringList kv = item.split(QLatin1Char('='));
        bool ok1 = false, ok2 = false;
        const int idx = kv.size() == 2 ? kv[0].trimmed().toInt(&ok1) : -1;
        const float v = kv.size() == 2 ? kv[1].trimmed().toFloat(&ok2) : 0.0f;
        if (!ok1 || !ok2 || idx < 0 || idx >= limit || !std::isfinite(v)) {
            if (error) *error = QStringLiteral("bad coefficient '%1' (want index=value, index 0..%2)").arg(item).arg(limit - 1);
            return false;
        }
        if (out.size() < size_t(limit)) out.resize(size_t(limit), 0.0f);
        out[size_t(idx)] = v;
    }
    return true;
}

namespace {
const QHash<QString, QString>& colourTable(ColourKind kind)
{
    static const QHash<QString, QString> skin = {{"pale", "#f1cdb3"}, {"light", "#e0ac8c"}, {"tan", "#c68c63"}, {"brown", "#8d5a3b"}, {"dark", "#4f3224"}};
    static const QHash<QString, QString> eye = {{"blue", "#3f6fa8"}, {"green", "#4c8a5a"}, {"brown", "#5a3a22"}, {"hazel", "#8a6a2e"}, {"grey", "#7d8a94"}, {"dark", "#2b1a12"}};
    return kind == ColourKind::Skin ? skin : eye;
}
}  // namespace

bool parseColour(const QString& text, ColourKind kind, Rgb* out)
{
    const QString named = colourTable(kind).value(text.trimmed().toLower());
    QColor c(named.isEmpty() ? text.trimmed() : named);
    if (!c.isValid()) return false;
    if (out) *out = {float(c.redF()), float(c.greenF()), float(c.blueF())};
    return true;
}

QStringList colourNames(ColourKind kind)
{
    QStringList n = colourTable(kind).keys();
    n.sort();
    return n;
}

// The ICT mouth interior is a little large for the MHR head: at jawOpen 1 the back of the lower gums and teeth came out through the
// underside of the jaw (~190 vertices on every seed measured). Scaled by 0.85 in height and depth (its motion too) about its own
// centre and 5 mm forward, nothing comes out and the teeth sit closer behind the lips (6 mm put its front rim through the closed
// lips). The width keeps ICT's size: narrowed too, the lining's sides stood inside the lip corners.
constexpr std::array<float, 3> kMouthScale{1.0f, 0.85f, 0.85f};
constexpr float kMouthForward = 0.005f;   // metres, towards the face
constexpr float kMouthUp = 0.003f;        // metres: the teeth sat a little low behind the lips
constexpr float kMouthJawFollow = 1.4f;   // MHR jaw travel / ICT jaw travel (see the mouth interior's morph targets)

QString characterEyeDir()
{
    const QString env = QString::fromLocal8Bit(qgetenv("QTMESH_CHARACTER_EYE_DIR"));
    return env.isEmpty() ? QDir(AppStorage::persistentRoot()).filePath(QStringLiteral("character_eye")) : env;
}

namespace {
// Optional textured eyeball: an OBJ named by QTMESH_CHARACTER_EYE_OBJ (its iris pole on -Y), normalised to unit radius around its
// centroid. Not shipped: the asset's licence has to be cleared before it can be bundled, so this is an opt-in for local use.
struct EyeMesh {
    std::vector<float> positions;
    std::vector<float> uvs;
    std::vector<std::pair<uint32_t, uint32_t>> corners;   // (position, uv) per layout
    std::vector<std::vector<uint32_t>> faces;             // layout indices
};

using CornerKey = std::pair<uint32_t, uint32_t>;

// One OBJ index: 1-based, or negative = relative to the elements read so far. Returns -1 when it is out of range.
int resolveObjIndex(int value, int count)
{
    const int index = value < 0 ? value + count + 1 : value;
    return (index < 1 || index > count) ? -1 : index - 1;
}

// One "f" line. False when any of its indices is out of range (the whole file is then refused).
bool addObjFace(EyeMesh& m, std::map<CornerKey, uint32_t>& seen, const QList<QByteArray>& tokens)
{
    const int nv = int(m.positions.size() / 3);
    const int nt = int(m.uvs.size() / 2);
    std::vector<uint32_t> face;
    for (int k = 1; k < tokens.size(); ++k) {
        const QList<QByteArray> c = tokens[k].split('/');
        const bool hasUv = c.size() > 1 && !c[1].isEmpty();
        const int pi = resolveObjIndex(c[0].toInt(), nv);
        const int ti = hasUv ? resolveObjIndex(c[1].toInt(), nt) : 0;
        if (pi < 0 || ti < 0 || nt == 0) return false;
        const CornerKey key{uint32_t(pi), uint32_t(ti)};
        const auto inserted = seen.try_emplace(key, uint32_t(m.corners.size()));
        if (inserted.second) m.corners.push_back(key);
        face.push_back(inserted.first->second);
    }
    m.faces.push_back(std::move(face));
    return true;
}

void normaliseToUnitRadius(std::vector<float>& positions)
{
    const size_t n = positions.size() / 3;
    std::array<double, 3> centre{};
    for (size_t i = 0; i < n; ++i)
        for (size_t k = 0; k < 3; ++k) centre[k] += positions[i * 3 + k];
    for (double& c : centre) c /= double(n);
    double radius = 0;
    for (size_t i = 0; i < n; ++i) {
        double d2 = 0;
        for (size_t k = 0; k < 3; ++k) d2 += (positions[i * 3 + k] - centre[k]) * (positions[i * 3 + k] - centre[k]);
        radius += std::sqrt(d2);
    }
    radius /= double(n);
    for (size_t i = 0; i < n; ++i)
        for (size_t k = 0; k < 3; ++k) positions[i * 3 + k] = float((positions[i * 3 + k] - centre[k]) / radius);
}

bool readEyeObj(const QString& path, EyeMesh& m)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    std::map<CornerKey, uint32_t> seen;
    while (!f.atEnd()) {
        const QList<QByteArray> t = f.readLine().simplified().split(' ');
        if (t.isEmpty()) continue;
        if (t[0] == "v" && t.size() >= 4) {
            for (int k = 1; k <= 3; ++k) m.positions.push_back(t[k].toFloat());
        } else if (t[0] == "vt" && t.size() >= 3) {
            m.uvs.push_back(t[1].toFloat());
            m.uvs.push_back(t[2].toFloat());
        } else if (t[0] == "f" && t.size() >= 4 && !addObjFace(m, seen, t)) {
            return false;
        }
    }
    if (m.positions.empty() || m.faces.empty() || m.uvs.empty()) return false;
    normaliseToUnitRadius(m.positions);
    return true;
}

// A user-supplied eye (opt-in: QTMESH_CHARACTER_EYE_OBJ or QTMESH_CHARACTER_EYE_DIR must be set; nothing is picked up implicitly,
// since such an asset's licence is the user's business). Its iris pole is -Y.
const EyeMesh* customEyeMesh()
{
    static const EyeMesh* cached = []() -> const EyeMesh* {
        QString path = QString::fromLocal8Bit(qgetenv("QTMESH_CHARACTER_EYE_OBJ"));
        if (path.isEmpty() && !qEnvironmentVariableIsEmpty("QTMESH_CHARACTER_EYE_DIR")) path = QDir(characterEyeDir()).filePath(QStringLiteral("eye.obj"));
        if (path.isEmpty()) return nullptr;
        static EyeMesh mesh;
        if (!QFileInfo::exists(path) || !readEyeObj(path, mesh)) return nullptr;
        return &mesh;
    }();
    return cached;
}

// The procedural eye (EyeTexture.h): a unit sphere with a polar UV map, iris pole on -Y like the OBJ convention above.
const EyeMesh* proceduralEyeMesh()
{
    static const EyeMesh mesh = [] {
        const EyeSphere sphere = makeEyeSphere();
        EyeMesh m;
        m.positions = sphere.positions;
        m.uvs = sphere.uvs;
        const uint32_t n = uint32_t(sphere.positions.size() / 3);
        for (uint32_t i = 0; i < n; ++i) m.corners.push_back({i, i});
        for (size_t i = 0; i + 2 < sphere.indices.size(); i += 3) m.faces.push_back({sphere.indices[i], sphere.indices[i + 1], sphere.indices[i + 2]});
        return m;
    }();
    return &mesh;
}

// Where an eyeball ended up: its centre and mean radius.
struct EyeSeat {
    std::array<float, 3> centre{};
    float radius = 0.0f;
    bool seated = false;
};

EyeSeat measureEye(const std::vector<float>& headPos, int v0, int v1)
{
    EyeSeat seat;
    const int count = v1 - v0 + 1;
    if (count <= 0) return seat;
    std::array<double, 3> sum{};
    for (int v = v0; v <= v1; ++v)
        for (size_t k = 0; k < 3; ++k) sum[k] += headPos[size_t(v) * 3 + k];
    for (size_t k = 0; k < 3; ++k) seat.centre[k] = float(sum[k] / count);
    double radius = 0;
    for (int v = v0; v <= v1; ++v) {
        double d2 = 0;
        for (size_t k = 0; k < 3; ++k) {
            const double d = headPos[size_t(v) * 3 + k] - seat.centre[k];
            d2 += d * d;
        }
        radius += std::sqrt(d2);
    }
    seat.radius = float(radius / count);
    seat.seated = true;
    return seat;
}

// How far the eyeball sits behind the seat measured on ICT's eyeball (fraction of its radius): ICT's eyeball is meant to be
// seen through a translucent shell, while ours is the only surface, so at the measured seat it bulged out of the MHR lids.
constexpr float kEyeSetBack = 0.20f;
// Full travel of the eyeLook* shapes (degrees): in, out, up, down (ARKit's eyes move about 30 degrees horizontally).
constexpr float kEyeLookIn = 30.0f, kEyeLookOut = 30.0f, kEyeLookUp = 25.0f, kEyeLookDown = 30.0f;

// The textured eyeball of both eyes as one mesh: the file's iris looks down -Y, which is turned to +Z (the way the face looks) and
// scaled to the seated eyeball. Rigidly skinned to the head joint. The eyeLook{In,Out,Up,Down}{Left,Right} channels of `channels`
// (the ARKit names; the character's own sides) turn each eyeball about its centre as morph targets, so the iris looks around.
// `pupilChannelBase` >= 0 (the procedural eye only): the index of the "pupilDilate" channel; "pupilConstrict" follows it. They move
// the vertices around the pupil (the iris texture follows, keeping its UVs): the pupil edge goes from its rest angle to kPupilDilated
// / kPupilConstricted.
constexpr float kPupilDilated = 0.34f, kPupilConstricted = 0.10f;   // radians from the iris pole (rest: 0.20)

Dna::Mesh buildEyeMesh(const EyeMesh& eye, const std::array<EyeSeat, 2>& seats, uint16_t headJoint, const QStringList& channels, int pupilChannelBase = -1)
{
    Dna::Mesh m;
    m.name = QStringLiteral("head_eye");
    struct Placed { int side; uint32_t first; uint32_t count; std::array<float, 3> centre; };
    std::vector<Placed> placed;
    for (int side = 0; side < 2; ++side) {
        const EyeSeat& seat = seats[size_t(side)];
        if (!seat.seated) continue;
        const std::array<float, 3> centre{seat.centre[0], seat.centre[1], seat.centre[2] - kEyeSetBack * seat.radius};
        const uint32_t p0 = uint32_t(m.positions.size() / 3);
        const uint32_t t0 = uint32_t(m.uvs.size() / 2);
        for (size_t i = 0; i + 2 < eye.positions.size(); i += 3) {
            m.positions.push_back(centre[0] + eye.positions[i] * seat.radius);
            m.positions.push_back(centre[1] + eye.positions[i + 2] * seat.radius);
            m.positions.push_back(centre[2] - eye.positions[i + 1] * seat.radius);
            m.skin.push_back({{headJoint, 1.0f}});
        }
        placed.push_back({side, p0, uint32_t(eye.positions.size() / 3), centre});
        m.uvs.insert(m.uvs.end(), eye.uvs.begin(), eye.uvs.end());
        const uint32_t l0 = uint32_t(m.layouts.size());
        for (const auto& c : eye.corners) m.layouts.push_back({p0 + c.first, t0 + c.second, p0 + c.first});
        for (const auto& f : eye.faces) {
            std::vector<uint32_t> face;
            for (uint32_t li : f) face.push_back(l0 + li);
            m.faces.push_back(std::move(face));
        }
    }
    m.normals = positionNormals(m.positions, m.faces, m.layouts);

    if (pupilChannelBase >= 0) {
        const float angles[2] = {kPupilDilated, kPupilConstricted};
        for (int k = 0; k < 2; ++k) {
            Dna::BlendShapeTarget bt;
            bt.channel = pupilChannelBase + k;
            for (size_t si = 0; si < placed.size(); ++si) {
                const Placed& pl = placed[si];
                const float r = seats[size_t(pl.side)].radius;
                for (uint32_t i = 0; i < pl.count; ++i) {
                    const std::array<float, 3> e0{eye.positions[size_t(i) * 3], eye.positions[size_t(i) * 3 + 1], eye.positions[size_t(i) * 3 + 2]};
                    const std::array<float, 3> e1 = dilateEyePoint(e0, angles[k]);
                    const float d[3] = {e1[0] - e0[0], e1[1] - e0[1], e1[2] - e0[2]};
                    if (std::fabs(d[0]) + std::fabs(d[1]) + std::fabs(d[2]) < 1e-7f) continue;
                    bt.vertexIndices.push_back(pl.first + i);
                    bt.deltas.push_back(d[0] * r);    // the same map as the positions: (x, y, z) -> (x, z, -y) * radius
                    bt.deltas.push_back(d[2] * r);
                    bt.deltas.push_back(-d[1] * r);
                }
            }
            if (!bt.vertexIndices.empty()) m.blendShapeTargets.push_back(std::move(bt));
        }
    }

    // eye look: the character's left eye is +X (the face looks +Z, up is +Y). Out = towards the cheek, In = towards the nose.
    struct Look { const char* name; int side; float yaw; float pitch; };   // degrees; yaw about +Y (+ = towards +X), pitch about +X (+ = down)
    const Look looks[] = {
        {"eyeLookInLeft", 0, -kEyeLookIn, 0}, {"eyeLookOutLeft", 0, kEyeLookOut, 0}, {"eyeLookUpLeft", 0, 0, -kEyeLookUp}, {"eyeLookDownLeft", 0, 0, kEyeLookDown},
        {"eyeLookInRight", 1, kEyeLookIn, 0}, {"eyeLookOutRight", 1, -kEyeLookOut, 0}, {"eyeLookUpRight", 1, 0, -kEyeLookUp}, {"eyeLookDownRight", 1, 0, kEyeLookDown}};
    constexpr double kDeg = 3.14159265358979323846 / 180.0;
    for (const Look& lk : looks) {
        const int channel = channels.indexOf(QLatin1String(lk.name));
        if (channel < 0) continue;
        const double cy = std::cos(double(lk.yaw) * kDeg), sy = std::sin(double(lk.yaw) * kDeg);
        const double cp = std::cos(double(lk.pitch) * kDeg), sp = std::sin(double(lk.pitch) * kDeg);
        Dna::BlendShapeTarget bt;
        bt.channel = channel;
        for (const Placed& pl : placed) {
            if (pl.side != lk.side) continue;
            for (uint32_t i = 0; i < pl.count; ++i) {
                const uint32_t v = pl.first + i;
                const double x = double(m.positions[size_t(v) * 3]) - pl.centre[0];
                const double y = double(m.positions[size_t(v) * 3 + 1]) - pl.centre[1];
                const double z = double(m.positions[size_t(v) * 3 + 2]) - pl.centre[2];
                // pitch about X, then yaw about Y
                const double y1 = y * cp - z * sp, z1 = y * sp + z * cp;
                const double x2 = x * cy + z1 * sy, z2 = -x * sy + z1 * cy;
                bt.vertexIndices.push_back(v);
                bt.deltas.push_back(float(x2 - x));
                bt.deltas.push_back(float(y1 - y));
                bt.deltas.push_back(float(z2 - z));
            }
        }
        if (!bt.vertexIndices.empty()) m.blendShapeTargets.push_back(std::move(bt));
    }
    return m;
}

// The relaxed lids moved body vertices after the normals were built: recompute them from the forward faces (the reversed duplicates of
// the neck seam strip must not count: they would cancel the forward ones) and re-negate the flipped seam layouts' normals.
void recomputeBodyNormals(Dna::Mesh& body, size_t seamFaceCount, int positionCount)
{
    const size_t forward = body.faces.size() >= seamFaceCount ? body.faces.size() - seamFaceCount : body.faces.size();
    const std::vector<std::vector<uint32_t>> faces(body.faces.begin(), body.faces.begin() + std::ptrdiff_t(forward));
    const std::vector<float> fresh = positionNormals(body.positions, faces, body.layouts);
    std::copy(fresh.begin(), fresh.end(), body.normals.begin());
    for (const Dna::Mesh::Layout& l : body.layouts) {
        if (l.normal < uint32_t(positionCount)) continue;   // an appended (flipped) normal
        for (size_t k = 0; k < 3; ++k) body.normals[size_t(l.normal) * 3 + k] = -body.normals[size_t(l.position) * 3 + k];
    }
}

std::array<LashEye, 2> lashEyesOf(const std::array<EyeSeat, 2>& seats)
{
    std::array<LashEye, 2> eyes;
    for (size_t i = 0; i < 2; ++i) {
        eyes[i].seated = seats[i].seated;
        eyes[i].centre = seats[i].centre;
    }
    return eyes;
}

// The eyelash strips as a rig mesh: skinned like the body vertices they are rooted on.
Dna::Mesh lashDnaMesh(const LashMesh& lm, const Dna::Mesh& body)
{
    Dna::Mesh m;
    m.name = QStringLiteral("head_lashes");
    m.positions = lm.positions;
    m.normals = lm.normals;
    m.uvs = lm.uvs;
    const uint32_t nv = uint32_t(lm.positions.size() / 3);
    for (uint32_t i = 0; i < nv; ++i) {
        m.layouts.push_back({i, i, i});
        m.skin.push_back(lm.sourceVertex[i] < body.skin.size() ? body.skin[lm.sourceVertex[i]] : std::vector<Dna::SkinInfluence>{});
    }
    for (size_t i = 0; i + 2 < lm.indices.size(); i += 3) m.faces.push_back({lm.indices[i], lm.indices[i + 1], lm.indices[i + 2]});
    return m;
}

// A blink TURNS the lid about the eyeball's horizontal axis, so the tip of a lash (the odd vertices) turns with its root by the same
// angle instead of just translating with it, or it would stick out of the closed lid. `rootDelta` is the root's delta (metres).
std::array<float, 3> turnedTipDelta(const LashMesh& lm, uint32_t tip, const std::array<float, 3>& rootDelta, const std::array<float, 3>& centre)
{
    const size_t r = size_t(tip - 1) * 3;
    const size_t t = size_t(tip) * 3;
    const double ry = double(lm.positions[r + 1]) - double(centre[1]);
    const double rz = double(lm.positions[r + 2]) - double(centre[2]);
    const double turn = std::atan2(ry + double(rootDelta[1]), rz + double(rootDelta[2])) - std::atan2(ry, rz);
    const double ty = double(lm.positions[t + 1]) - double(centre[1]);
    const double tz = double(lm.positions[t + 2]) - double(centre[2]);
    const double rho = std::sqrt(ty * ty + tz * tz);
    const double phi = std::atan2(ty, tz) + turn;
    return {0.0f, float(rho * std::sin(phi) - ty), float(rho * std::cos(phi) - tz)};
}

// Every strip vertex is rooted on a lid-margin body vertex: it takes that vertex's delta in every ARKit shape, so the lashes follow
// the blink, squint, brow and cheek shapes exactly as the lid does (tips of the blink channels turn, see turnedTipDelta).
void addLashTargets(Dna::Mesh& m, const LashMesh& lm, const std::vector<float>& arkit, int expressions, int vertexCount,
                    const std::array<EyeSeat, 2>& seats, const std::array<int, 2>& blinkChannels, float deltaScale = 1.0f)
{
    const uint32_t nv = uint32_t(lm.positions.size() / 3);
    for (int e = 0; e < expressions; ++e) {
        const float* d = arkit.data() + size_t(e) * size_t(vertexCount) * 3;
        Dna::BlendShapeTarget bt;
        bt.channel = e;
        for (uint32_t i = 0; i < nv; ++i) {
            const float* dv = d + size_t(lm.sourceVertex[i]) * 3;
            if (dv[0] == 0.0f && dv[1] == 0.0f && dv[2] == 0.0f) continue;
            std::array<float, 3> delta{dv[0] * kCmToM * deltaScale, dv[1] * kCmToM * deltaScale, dv[2] * kCmToM * deltaScale};
            const size_t side = lm.positions[size_t(i) * 3] > 0.0f ? 0 : 1;
            const bool tipOfBlink = (i & 1u) != 0 && e == blinkChannels[side] && seats[side].seated;
            if (tipOfBlink) delta = turnedTipDelta(lm, i, delta, seats[side].centre);
            bt.vertexIndices.push_back(i);
            bt.deltas.insert(bt.deltas.end(), delta.begin(), delta.end());
        }
        if (!bt.vertexIndices.empty()) m.blendShapeTargets.push_back(std::move(bt));
    }
}

// The procedural garments (Clothing.h), cut from the finished body and added as their own meshes.
void addClothes(const Params& p, const Dna::Mesh& body, Dna::Rig& rig, BuildReport& rep)
{
    TopKind top = TopKind::None;
    BottomKind bottom = BottomKind::None;
    parseTopStyle(p.topStyle, &top);
    parseBottomStyle(p.bottomStyle, &bottom);
    if (top == TopKind::None && bottom == BottomKind::None) return;
    if (!p.standardSkeleton || !p.identityBones) {
        rep.warnings << QStringLiteral("Clothes need the standard skeleton (identity bone orientations): none were added.");
        return;
    }
    const JointPositions joints = jointWorldPositions(rig);
    for (Dna::Mesh& m : std::array<Dna::Mesh, 2>{buildTop(top, body, joints), buildBottom(bottom, body, joints)}) {
        if (m.faces.empty()) continue;
        rep.meshNames << m.name;
        rig.meshes.push_back(std::move(m));
    }
}

// A hairstyle on the SHAPED body: each vertex = the bound triangle's barycentric point + the stored offset in that triangle's current
// frame (so the style follows the head shape); skin weights are blended from the bound vertices (top 4).
Dna::Mesh buildHairMesh(const HairStyle& style, const Dna::Mesh& body)
{
    Dna::Mesh m;
    m.name = QStringLiteral("head_hair");
    const size_t n = style.tri.size() / 3;
    auto point = [&](int32_t v) { return std::array<float, 3>{body.positions[size_t(v) * 3], body.positions[size_t(v) * 3 + 1], body.positions[size_t(v) * 3 + 2]}; };
    auto sub3 = [](const std::array<float, 3>& a, const std::array<float, 3>& b) { return std::array<float, 3>{a[0] - b[0], a[1] - b[1], a[2] - b[2]}; };
    auto cross3 = [](const std::array<float, 3>& a, const std::array<float, 3>& b) {
        return std::array<float, 3>{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    };
    auto unit3 = [](std::array<float, 3> a) {
        const float l = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
        if (l > 1e-12f) for (float& x : a) x /= l;
        return a;
    };
    m.positions.reserve(n * 3);
    m.skin.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const std::array<std::array<float, 3>, 3> p = {point(style.tri[i * 3]), point(style.tri[i * 3 + 1]), point(style.tri[i * 3 + 2])};
        const auto t1 = unit3(sub3(p[1], p[0]));
        const auto nrm = unit3(cross3(sub3(p[1], p[0]), sub3(p[2], p[0])));
        const auto t2 = cross3(nrm, t1);
        for (size_t k = 0; k < 3; ++k) {
            float v = 0.0f;
            for (size_t j = 0; j < 3; ++j) v += style.bary[i * 3 + j] * p[j][k];
            v += kCmToM * (style.offset[i * 3] * t1[k] + style.offset[i * 3 + 1] * t2[k] + style.offset[i * 3 + 2] * nrm[k]);
            m.positions.push_back(v);
        }
        std::vector<Dna::SkinInfluence> inf;
        for (size_t j = 0; j < 3; ++j) {
            const size_t bv = size_t(style.tri[i * 3 + j]);
            if (bv >= body.skin.size()) continue;
            for (const Dna::SkinInfluence& si : body.skin[bv]) {
                auto it = std::find_if(inf.begin(), inf.end(), [&](const Dna::SkinInfluence& x) { return x.joint == si.joint; });
                if (it == inf.end()) inf.push_back({si.joint, style.bary[i * 3 + j] * si.weight});
                else it->weight += style.bary[i * 3 + j] * si.weight;
            }
        }
        std::sort(inf.begin(), inf.end(), [](const Dna::SkinInfluence& x, const Dna::SkinInfluence& y) { return x.weight > y.weight; });
        if (inf.size() > 4) inf.resize(4);
        float total = 0.0f;
        for (const auto& x : inf) total += x.weight;
        if (total > 1e-6f) for (auto& x : inf) x.weight /= total;
        m.skin[i] = std::move(inf);
    }
    m.uvs = style.uv;
    std::map<std::pair<int32_t, int32_t>, uint32_t> layoutOf;
    size_t corner = 0;
    for (int32_t size : style.polySize) {
        std::vector<uint32_t> face;
        for (int32_t k = 0; k < size; ++k, ++corner) {
            const std::pair<int32_t, int32_t> key{style.polyVertex[corner], style.polyUv[corner]};
            auto it = layoutOf.find(key);
            if (it == layoutOf.end()) {
                it = layoutOf.emplace(key, uint32_t(m.layouts.size())).first;
                m.layouts.push_back({uint32_t(key.first), uint32_t(key.second), uint32_t(key.first)});
            }
            face.push_back(it->second);
        }
        m.faces.push_back(std::move(face));
    }
    m.normals = positionNormals(m.positions, m.faces, m.layouts);
    return m;
}

// ---- Hair Studio (ProceduralHair.h / HairFitting.h): hair built on the SHAPED body, so it follows every head shape ----------------

// Vertices driven mostly by the head joint(s).
std::vector<uint8_t> headMaskOf(const Dna::Mesh& body, const Dna::Rig& rig)
{
    std::vector<bool> isHead(rig.joints.size(), false);
    for (size_t j = 0; j < rig.joints.size(); ++j) isHead[j] = rig.joints[j].name.toLower().contains(QLatin1String("head"));
    std::vector<uint8_t> mask(body.positions.size() / 3, 0);
    for (size_t v = 0; v < mask.size() && v < body.skin.size(); ++v) {
        float w = 0.0f;
        for (const Dna::SkinInfluence& si : body.skin[v])
            if (size_t(si.joint) < isHead.size() && isHead[size_t(si.joint)]) w += si.weight;
        mask[v] = w >= 0.5f ? 1 : 0;
    }
    return mask;
}

std::vector<std::array<uint32_t, 3>> positionTriangles(const Dna::Mesh& m)
{
    std::vector<std::array<uint32_t, 3>> tris;
    for (const std::vector<uint32_t>& f : m.faces)
        for (size_t k = 2; k < f.size(); ++k) {
            if (f[0] >= m.layouts.size() || f[k - 1] >= m.layouts.size() || f[k] >= m.layouts.size()) continue;
            tris.push_back({m.layouts[f[0]].position, m.layouts[f[k - 1]].position, m.layouts[f[k]].position});
        }
    return tris;
}

QString safeStem(const QString& s)
{
    QString out = s;
    for (QChar& c : out) if (!c.isLetterOrNumber()) c = QLatin1Char('_');
    return out;
}

// "proc:<id>" / "lib:<id>": returns true when the style was handled (successfully or with a warning).
bool addHairStudioHair(const Params& p, const Dna::Mesh& body, Dna::Rig& rig, BuildReport& rep)
{
    const bool proc = p.hairStyle.startsWith(QLatin1String("proc:"));
    const bool lib = p.hairStyle.startsWith(QLatin1String("lib:"));
    if (!proc && !lib) return false;
    const std::vector<uint8_t> mask = headMaskOf(body, rig);
    const std::vector<std::array<uint32_t, 3>> tris = positionTriangles(body);
    Hair::BodyCollider collider;
    collider.build(body.positions, tris);
    Hair::addEarColliders(&collider, body.positions, mask);   // thin ears: hair must not poke through them
    Dna::Mesh m;
    QByteArray texture = Hair::bakeCardTexturePng();
    if (proc) {
        Hair::Params hp = p.hairProcedural;
        const Hair::Scalp scalp = Hair::extractScalp(body.positions, tris, mask, Hair::effectiveHairlineOffset(hp) + 0.03f);   // the liner starts where the first ring of roots does
        const Hair::Result r = Hair::generate(hp, scalp, collider);
        rep.warnings << r.warnings;
        if (r.mesh.triangles() == 0) return true;
        m = Hair::toDnaMesh(r.mesh, collider, body.skin);
        rep.hairStyle = QStringLiteral("proc_") + safeStem(p.hairStyle.mid(5));
    } else {
        Hair::ImportedHair hair;
        Hair::Library::Meta meta;
        if (!Hair::Library::load(p.hairStyle.mid(4), &hair, &meta)) {
            rep.warnings << QStringLiteral("Hairstyle '%1' is not in the hair library.").arg(p.hairStyle.mid(4));
            return true;
        }
        const Hair::HeadFrame head = Hair::estimateHeadFrame(body.positions, mask);
        std::vector<Hair::V3> pos, nrm;
        Hair::FitReport fit;
        // the fit of a library entry (its saved correction, e.g. a flipped front) applies unless the caller gave one: the GUI hands it in, but
        // the CLI and MCP only name the entry
        Hair::FitAdjust fitAdjust = p.hairFit;
        if (Hair::toJson(p.hairFit) == Hair::toJson(Hair::FitAdjust()) && !meta.fit.isEmpty()) fitAdjust = Hair::fitAdjustFromJson(meta.fit);
        Hair::fitToHead(hair, head, collider, fitAdjust, &pos, &nrm, &fit);
        rep.warnings << fit.warnings;
        m = Hair::importedToDnaMesh(hair, pos, nrm, collider, body.skin);
        if (!hair.texturePng.isEmpty()) {
            texture = hair.texturePng;
        } else {   // an untextured source: a flat, fully opaque shading map, so the hair colour fills it (the card atlas would be sampled at UV 0)
            QImage flat(8, 8, QImage::Format_RGBA8888);
            flat.fill(QColor(128, 128, 128, 255));
            QBuffer buf(&texture);
            texture.clear();
            buf.open(QIODevice::WriteOnly);
            flat.save(&buf, "PNG");
        }
        rep.hairStyle = QStringLiteral("lib_") + safeStem(hair.id);
    }
    rep.headVertices += int(m.positions.size() / 3);
    rep.headTriangles += int(m.faces.size());
    rep.meshNames << m.name;
    rep.hairTexturePng = tintHairTexturePng(texture, p.hairColour);
    if (rep.hairTexturePng.isEmpty()) rep.hairTexturePng = texture;
    rig.meshes.push_back(std::move(m));
    return true;
}

// The mouth corners of the MHR head (see MouthMorphRepair.h). The lip-seam landmarks cover the middle ~70 % of the mouth, so the
// corners lie ~1.4x their half width from the centre; 1.8x keeps the whole corner patch and stays clear of the nose and the chin.
static bool mouthRegionOf(const Assets& a, const std::vector<float>& positions, int V, std::array<double, 3>* centre, double* radius)
{
    std::array<double, 3> c{0.0, 0.0, 0.0};
    if (a.landmarkLip.empty()) return false;
    for (int32_t v : a.landmarkLip) {
        if (v < 0 || v >= V) return false;
        for (size_t k = 0; k < 3; ++k) c[k] += positions[size_t(v) * 3 + k];
    }
    for (double& x : c) x /= double(a.landmarkLip.size());
    double half = 0.0;
    for (int32_t v : a.landmarkLip) half = std::max(half, std::fabs(double(positions[size_t(v) * 3]) - c[0]));
    if (half <= 0.0) return false;
    *centre = c;
    *radius = half * 1.8;
    return true;
}

// Append a reversed copy of each listed face. The copies get their own layouts with the normals negated, so they shade like a
// surface facing the other way instead of going dark. Exactly one of the pair faces the camera, so they never fight.
static void appendBackFaces(Dna::Mesh& body, const std::vector<size_t>& faceIndices)
{
    std::unordered_map<uint32_t, uint32_t> flipped;   // original layout -> flipped layout
    for (size_t fi : faceIndices) {
        std::vector<uint32_t> rev(body.faces[fi].rbegin(), body.faces[fi].rend());
        for (uint32_t& li : rev) {
            auto it = flipped.find(li);
            if (it == flipped.end()) {
                Dna::Mesh::Layout l = body.layouts[li];
                const uint32_t ni = uint32_t(body.normals.size() / 3);
                for (int k = 0; k < 3; ++k) body.normals.push_back(-body.normals[size_t(l.normal) * 3 + size_t(k)]);
                l.normal = ni;
                body.layouts.push_back(l);
                it = flipped.emplace(li, uint32_t(body.layouts.size() - 1)).first;
            }
            li = it->second;
        }
        body.faces.push_back(std::move(rev));
    }
}

// The inside of the head, seen through the open mouth. The MHR head is a single skin with no cavity, and ICT's cavity walls (which
// the mouth interior brings) are narrower than the MHR cheeks: looking into the mouth past them showed the culled back of the skin
// (the cheeks, the back of the head, the neck), i.e. the background. Reversed copies of the head and neck skin give it an inner
// surface; every copy samples one texel of the lips, so it reads as the inside of the mouth. From outside the copies always face away
// (they are the back of a closed surface), so they are culled or hidden behind the skin. The skin around an open eye is left out: the
// gap between the lids and the eyeball must not show lip colour.
static void appendMouthLining(Dna::Mesh& body, size_t forwardFaces, const std::array<double, 3>& centre, uint32_t liningUv,
                              const std::vector<size_t>& skip, const std::vector<std::array<float, 3>>& openEyes)
{
    constexpr double kReach = 0.25;     // m from the mouth centre: the whole head and the neck
    constexpr double kEyeClear = 0.0165; // m around an open eye's centre: the eyeball (~1.4 cm) and the lid opening around it
    const std::set<size_t> skipped(skip.begin(), skip.end());
    std::vector<size_t> lining;
    for (size_t fi = 0; fi < forwardFaces; ++fi) {
        if (skipped.count(fi)) continue;
        double c[3] = {0.0, 0.0, 0.0};
        for (uint32_t li : body.faces[fi])
            for (size_t k = 0; k < 3; ++k) c[k] += body.positions[size_t(body.layouts[li].position) * 3 + k];
        for (double& x : c) x /= double(body.faces[fi].size());
        const auto near = [&c](const std::array<double, 3>& p, double r) {
            const double dx = c[0] - p[0], dy = c[1] - p[1], dz = c[2] - p[2];
            return dx * dx + dy * dy + dz * dz <= r * r;
        };
        if (!near(centre, kReach)) continue;
        if (std::any_of(openEyes.begin(), openEyes.end(),
                        [&near](const std::array<float, 3>& e) { return near({double(e[0]), double(e[1]), double(e[2])}, kEyeClear); }))
            continue;
        lining.push_back(fi);
    }
    const size_t first = body.faces.size();
    appendBackFaces(body, lining);
    std::set<uint32_t> relaid;
    for (size_t fi = first; fi < body.faces.size(); ++fi)
        for (uint32_t li : body.faces[fi])
            if (relaid.insert(li).second) body.layouts[li].uv = liningUv;
}

// The MHR lips end at a thin edge and ICT's mouth lining (the socket walls brought with the mouth interior) starts a little behind
// it: with the jaw open the gap between them showed the head lining. A strip joins the lips' inner edge to the lining's front rim.
// Its lip side is made of COPIES of the lip-edge vertices inside the mouth mesh, with their skin weights and expression deltas, so
// the strip stays attached to the lips in every pose; its other side is the lining's own rim. Returns the strip's triangle count.
static int bridgeMouthToLips(Dna::Mesh& m, const Dna::Mesh& body, const std::vector<int32_t>& mouthFaces, int V,
                             const std::vector<float>& arkit, int channels, int jawOpen)
{
    // the lips' inner edge: the longest body boundary loop around the mouth (the opening, one loop since its slits are capped)
    const std::vector<std::vector<int32_t>> lipLoops = boundaryLoops(mouthFaces, V);
    // the lining's rims, by position
    std::vector<int32_t> mf;
    for (const auto& f : m.faces)
        for (size_t k = 1; k + 1 < f.size(); ++k)
            for (uint32_t li : {f[0], f[k], f[k + 1]}) mf.push_back(int32_t(m.layouts[li].position));
    const int mv = int(m.positions.size() / 3);
    const std::vector<std::vector<int32_t>> rims = boundaryLoops(mf, mv);
    const auto centroid = [](const std::vector<int32_t>& l, const std::vector<float>& pos) {
        std::array<double, 3> c{0.0, 0.0, 0.0};
        for (int32_t v : l)
            for (size_t k = 0; k < 3; ++k) c[k] += pos[size_t(v) * 3 + k] / double(l.size());
        return c;
    };
    const auto dist = [](const std::array<double, 3>& x, const std::array<double, 3>& y) {
        return std::sqrt((x[0] - y[0]) * (x[0] - y[0]) + (x[1] - y[1]) * (x[1] - y[1]) + (x[2] - y[2]) * (x[2] - y[2]));
    };
    // the rim the lips belong to: the lining loop nearest the centre of some long body loop (the mouth opening)
    const std::vector<int32_t>* lip = nullptr;
    const std::vector<int32_t>* rim = nullptr;
    double best = 0.015;   // m: further apart than this, the two are not the mouth's
    for (const auto& r : rims) {
        if (r.size() < 12) continue;
        const auto rc = centroid(r, m.positions);
        for (const auto& l : lipLoops) {
            if (l.size() < 12 || l.size() > 200) continue;
            const double d = dist(centroid(l, body.positions), rc);
            if (d < best) { best = d; lip = &l; rim = &r; }
        }
    }
    if (!lip || !rim) return 0;
    std::vector<std::array<float, 3>> A, B;
    for (int32_t v : *lip) A.push_back({body.positions[size_t(v) * 3], body.positions[size_t(v) * 3 + 1], body.positions[size_t(v) * 3 + 2]});
    for (int32_t v : *rim) B.push_back({m.positions[size_t(v) * 3], m.positions[size_t(v) * 3 + 1], m.positions[size_t(v) * 3 + 2]});
    // Closed, the lips' edge is a flat slit (its upper and lower halves on top of each other): the two loops are matched in the
    // jaw-open pose, where both are wide open and their halves cannot be confused.
    std::vector<std::array<float, 3>> openA = A, openB = B;
    if (jawOpen >= 0 && jawOpen < channels) {
        const float* d = arkit.data() + size_t(jawOpen) * size_t(V) * 3;
        for (size_t i = 0; i < A.size(); ++i)
            for (size_t k = 0; k < 3; ++k) openA[i][k] += d[size_t((*lip)[i]) * 3 + k] * kCmToM;
        for (const auto& bt : m.blendShapeTargets) {
            if (bt.channel != jawOpen) continue;
            std::unordered_map<uint32_t, size_t> at;
            for (size_t i = 0; i < bt.vertexIndices.size(); ++i) at.emplace(bt.vertexIndices[i], i);
            for (size_t j = 0; j < B.size(); ++j) {
                const auto it = at.find(uint32_t((*rim)[j]));
                if (it != at.end())
                    for (size_t k = 0; k < 3; ++k) openB[j][k] += bt.deltas[it->second * 3 + k];
            }
        }
    }
    std::array<double, 3> lc{0.0, 0.0, 0.0};
    for (const auto& q : openA)
        for (size_t k = 0; k < 3; ++k) lc[k] += q[k] / double(openA.size());
    const std::vector<std::array<int32_t, 3>> tris = bridgeLoops(openA, openB, lc);
    if (tris.empty()) return 0;
    // a layout (texture coordinate) of each rim vertex; the copies take the one of the rim vertex nearest them
    std::vector<uint32_t> rimUv(rim->size(), 0);
    {
        std::unordered_map<uint32_t, uint32_t> uvOf;
        for (const auto& l : m.layouts) uvOf.emplace(l.position, l.uv);
        for (size_t i = 0; i < rim->size(); ++i) rimUv[i] = uvOf[uint32_t((*rim)[i])];
    }
    const size_t first = size_t(mv);
    std::vector<uint32_t> layoutOf(A.size() + B.size());
    for (size_t i = 0; i < A.size(); ++i) {
        const int32_t v = (*lip)[i];
        m.positions.insert(m.positions.end(), A[i].begin(), A[i].end());
        m.skin.push_back(size_t(v) < body.skin.size() ? body.skin[size_t(v)] : std::vector<Dna::SkinInfluence>{});
        size_t nearest = 0;
        float bd = 1e30f;
        for (size_t j = 0; j < B.size(); ++j) {
            const float d = (B[j][0] - A[i][0]) * (B[j][0] - A[i][0]) + (B[j][1] - A[i][1]) * (B[j][1] - A[i][1]) + (B[j][2] - A[i][2]) * (B[j][2] - A[i][2]);
            if (d < bd) { bd = d; nearest = j; }
        }
        const uint32_t pi = uint32_t(first + i);
        layoutOf[i] = uint32_t(m.layouts.size());
        m.layouts.push_back({pi, rimUv[nearest], pi});
    }
    for (size_t j = 0; j < B.size(); ++j) {
        const uint32_t pi = uint32_t((*rim)[j]);
        layoutOf[A.size() + j] = uint32_t(m.layouts.size());
        m.layouts.push_back({pi, rimUv[j], pi});
    }
    for (const auto& t : tris) m.faces.push_back({layoutOf[size_t(t[0])], layoutOf[size_t(t[1])], layoutOf[size_t(t[2])]});
    // the copies move with the lips in every expression
    for (int e = 0; e < channels; ++e) {
        Dna::BlendShapeTarget* bt = nullptr;
        for (auto& x : m.blendShapeTargets)
            if (x.channel == e) bt = &x;
        const float* d = arkit.data() + size_t(e) * size_t(V) * 3;
        for (size_t i = 0; i < A.size(); ++i) {
            const float* dv = d + size_t((*lip)[i]) * 3;
            if (std::fabs(dv[0]) + std::fabs(dv[1]) + std::fabs(dv[2]) < 2e-3f) continue;   // the body's own threshold (cm)
            if (!bt) {
                m.blendShapeTargets.push_back({});
                bt = &m.blendShapeTargets.back();
                bt->channel = e;
            }
            bt->vertexIndices.push_back(uint32_t(first + i));
            for (int k = 0; k < 3; ++k) bt->deltas.push_back(dv[k] * kCmToM);
        }
    }
    // Normals: the lining keeps its own (the band's faces are crumpled at rest and would bend them), and each copy takes the lining
    // normal at the nearest point of the rim, found in the jaw-open pose. The band then shades as more of the lining.
    std::vector<float> normals = m.normals;
    normals.resize(size_t(first) * 3, 0.0f);
    for (size_t i = 0; i < A.size(); ++i) {
        size_t seg = 0;
        double segT = 0.0, bd = 1e30;
        for (size_t j = 0; j < B.size(); ++j) {
            const auto& p = openB[j];
            const auto& q = openB[(j + 1) % B.size()];
            double e[3], w[3], ee = 0.0, we = 0.0;
            for (size_t k = 0; k < 3; ++k) { e[k] = q[k] - p[k]; w[k] = openA[i][k] - p[k]; ee += e[k] * e[k]; we += w[k] * e[k]; }
            const double t = ee > 0.0 ? std::clamp(we / ee, 0.0, 1.0) : 0.0;
            double d = 0.0;
            for (size_t k = 0; k < 3; ++k) d += std::pow(w[k] - t * e[k], 2.0);
            if (d < bd) { bd = d; seg = j; segT = t; }
        }
        const size_t r0 = size_t((*rim)[seg]), r1 = size_t((*rim)[(seg + 1) % B.size()]);
        double n[3], l = 0.0;
        for (size_t k = 0; k < 3; ++k) { n[k] = (1.0 - segT) * normals[r0 * 3 + k] + segT * normals[r1 * 3 + k]; l += n[k] * n[k]; }
        l = std::sqrt(l);
        for (size_t k = 0; k < 3; ++k) normals.push_back(l > 0.0 ? float(n[k] / l) : 0.0f);
    }
    m.normals = std::move(normals);
    return int(tris.size());
}

// The body faces (indices into body.faces, forward faces only) that the expression shapes turn over at the mouth corners.
static std::vector<size_t> mouthBackFaceCandidates(const std::vector<int32_t>& faces, int channels, const Dna::Mesh& body,
                                                   size_t forwardFaces, int V, const std::array<double, 3>& centre, double radius,
                                                   const std::vector<float>& arkit)
{
    std::set<std::array<uint32_t, 3>> turned;
    for (int32_t f : mouthFacesTurnedOver(body.positions, V, faces, centre, radius, arkit, channels)) {
        std::array<uint32_t, 3> k{uint32_t(faces[size_t(f) * 3]), uint32_t(faces[size_t(f) * 3 + 1]), uint32_t(faces[size_t(f) * 3 + 2])};
        std::sort(k.begin(), k.end());
        turned.insert(k);
    }
    std::vector<size_t> out;
    for (size_t fi = 0; fi < forwardFaces && !turned.empty(); ++fi) {
        const auto& face = body.faces[fi];
        if (face.size() != 3) continue;
        std::array<uint32_t, 3> k{body.layouts[face[0]].position, body.layouts[face[1]].position, body.layouts[face[2]].position};
        std::sort(k.begin(), k.end());
        if (turned.count(k)) out.push_back(fi);
    }
    return out;
}

// The lips of the built body: the lip-seam landmarks give the centre and the width of the mouth (the seam covers the middle ~70 % of
// it). Expressed in the final coordinates, i.e. after the 180 degree turn about Y that faces the character towards -Z.
LipFrame lipFrameOf(const Assets& a, const Dna::Mesh& body, bool facePlusZ)
{
    LipFrame lips;
    if (a.landmarkLip.empty()) return lips;
    std::array<double, 3> sum{};
    float minX = 1e9f;
    float maxX = -1e9f;
    for (int32_t v : a.landmarkLip) {
        if (v < 0 || size_t(v) * 3 + 2 >= body.positions.size()) return LipFrame();
        for (size_t k = 0; k < 3; ++k) sum[k] += body.positions[size_t(v) * 3 + k];
        minX = std::min(minX, body.positions[size_t(v) * 3]);
        maxX = std::max(maxX, body.positions[size_t(v) * 3]);
    }
    const double n = double(a.landmarkLip.size());
    const float turn = facePlusZ ? 1.0f : -1.0f;   // x and z change sign under the turn
    lips.centre = {float(sum[0] / n) * turn, float(sum[1] / n), float(sum[2] / n) * turn};
    lips.halfWidth = 0.5f * (maxX - minX) * 1.38f;
    lips.forward = turn;
    lips.valid = lips.halfWidth > 1e-4f;
    return lips;
}

// Per body vertex: the skin-weighted body-hair density of the joints that drive it.
std::vector<float> bodyHairMapOf(const Dna::Rig& rig)
{
    std::vector<float> map;
    if (rig.meshes.empty()) return map;
    const Dna::Mesh& body = rig.meshes.front();
    std::vector<float> perJoint(rig.joints.size(), 0.0f);
    for (size_t j = 0; j < rig.joints.size(); ++j) perJoint[j] = bodyHairDensityOfJoint(rig.joints[j].name);
    map.assign(body.positions.size() / 3, 0.0f);
    for (size_t v = 0; v < map.size() && v < body.skin.size(); ++v) {
        float density = 0.0f;
        float total = 0.0f;
        for (const Dna::SkinInfluence& inf : body.skin[v]) {
            if (inf.joint >= perJoint.size()) continue;
            density += inf.weight * perJoint[inf.joint];
            total += inf.weight;
        }
        map[v] = total > 1e-6f ? density / total : 0.0f;
    }
    return map;
}

// The nipples: on the mean body a nipple sits ~10 cm either side of the midline at ~72 % of the body height, on the front of the
// chest. The few mean-body vertices nearest to that point are the landmark: their positions on the SHAPED body (same vertex ids)
// give the centre, so it follows the body shape. Same coordinates as lipFrameOf.
NippleFrame nippleFrameOf(const Assets& a, const Dna::Mesh& body, bool facePlusZ)
{
    NippleFrame nipples;
    const size_t count = a.mhrBase.size() / 3;
    if (count == 0 || body.positions.size() < count * 3) return nipples;
    constexpr float kHalfSpacing = 11.6f;   // cm, on the mean body
    constexpr float kHeightRatio = 0.742f;
    float top = 0.0f;
    for (size_t v = 0; v < count; ++v) top = std::max(top, a.mhrBase[v * 3 + 1]);
    const float turn = facePlusZ ? 1.0f : -1.0f;
    std::array<float, 2> meanX{};
    for (size_t side = 0; side < 2; ++side) {
        const float sx = side == 0 ? 1.0f : -1.0f;   // +x is the character's left on the unturned body
        std::vector<std::pair<float, size_t>> near;
        for (size_t v = 0; v < count; ++v) {
            if (a.mhrBase[v * 3 + 2] < 8.0f) continue;   // the front of the chest only
            const float dx = a.mhrBase[v * 3] - sx * kHalfSpacing;
            const float dy = a.mhrBase[v * 3 + 1] - kHeightRatio * top;
            near.push_back({dx * dx + dy * dy, v});
        }
        if (near.size() < 6) return NippleFrame();
        std::partial_sort(near.begin(), near.begin() + 6, near.end());
        std::array<double, 3> sum{};
        for (size_t i = 0; i < 6; ++i)
            for (size_t k = 0; k < 3; ++k) sum[k] += body.positions[near[i].second * 3 + k];
        // final coordinates: the 180 degree turn negates x and z; the list order stays "character's left first"
        nipples.centre[side] = {float(sum[0] / 6.0) * turn, float(sum[1] / 6.0), float(sum[2] / 6.0) * turn};
        meanX[side] = float(sum[0] / 6.0);
    }
    const float spacing = std::fabs(meanX[0] - meanX[1]);
    nipples.scale = spacing / (2.0f * kHalfSpacing * 0.01f);   // metres of the shaped body vs the mean body's 20 cm
    nipples.forward = turn;
    nipples.valid = spacing > 1e-4f;
    return nipples;
}

// The eyes of the built body (the eyelid-layer landmarks), for the eyebrows; same coordinates as lipFrameOf.
BrowFrame browFrameOf(const Assets& a, const Dna::Mesh& body, bool facePlusZ)
{
    BrowFrame brows;
    const std::array<const std::vector<int32_t>*, 2> lists = {&a.landmarkEyeL, &a.landmarkEyeR};
    const float turn = facePlusZ ? 1.0f : -1.0f;
    float width = 0.0f;
    for (size_t side = 0; side < 2; ++side) {
        const std::vector<int32_t>& list = *lists[side];
        if (list.empty()) return BrowFrame();
        std::array<double, 3> sum{};
        float minX = 1e9f;
        float maxX = -1e9f;
        for (int32_t v : list) {
            if (v < 0 || size_t(v) * 3 + 2 >= body.positions.size()) return BrowFrame();
            for (size_t k = 0; k < 3; ++k) sum[k] += body.positions[size_t(v) * 3 + k];
            minX = std::min(minX, body.positions[size_t(v) * 3]);
            maxX = std::max(maxX, body.positions[size_t(v) * 3]);
        }
        const double n = double(list.size());
        brows.eye[side] = {float(sum[0] / n) * turn, float(sum[1] / n), float(sum[2] / n) * turn};
        width += 0.5f * (maxX - minX);
    }
    brows.halfWidth = width * 0.5f;
    brows.forward = turn;
    brows.valid = brows.halfWidth > 1e-4f;
    return brows;
}

// MHR's spine is an S-curve and its clavicle roots sit behind the arm joints, so the bone-to-child directions of the standard
// skeleton lean 13-25 degrees front/back and the clavicles point 30 degrees off the shoulder line. Retargeting aims every bone
// at the source's direction, so a vertical source straightens those leans bone by bone: Spine2 turned by 30-40 degrees and
// dragged the shoulders (its children) down, and the clavicles swung the arms. The pivots of the spine chain are lined up on
// one vertical (depth only) and each clavicle root is brought to the depth of its arm joint, like a Mixamo rig's. The mesh
// does not change (skinning at rest only depends on the joint positions it is bound to).
void straightenStandardSkeleton(std::vector<std::array<float, 3>>& gt, const Assets& a)
{
    std::unordered_map<std::string, int> byName;
    for (int j = 0; j < int(gt.size()); ++j) byName.try_emplace(SamBody::mhrAlias(a.jointNames[j].toStdString()), j);
    auto at = [&](const std::string& n) {
        const auto it = byName.find(n);
        return it == byName.end() ? -1 : it->second;
    };
    const std::array<int, 6> chain = {at("Hips"), at("Spine"), at("Spine1"), at("Spine2"), at("Neck"), at("Head")};
    if (std::all_of(chain.begin(), chain.end(), [](int c) { return c >= 0; })) {
        float z = 0;
        for (size_t i = 1; i <= 4; ++i) z += gt[size_t(chain[i])][2];
        z /= 4.0f;
        for (int c : chain) gt[size_t(c)][2] = z;
    }
    for (const std::string side : {"Left", "Right"}) {
        const int shoulder = at(side + "Shoulder");
        const int arm = at(side + "Arm");
        if (shoulder >= 0 && arm >= 0) gt[size_t(shoulder)][2] = gt[size_t(arm)][2];
    }
}
}  // namespace

Dna::Mesh hairMeshOnBody(const HairStyle& style, const Dna::Mesh& body) { return buildHairMesh(style, body); }
float bodyHairDensityOfJoint(const QString& jointName)
{
    struct Rule {
        const char* part;
        float density;
    };
    // most specific first; the first part found in the name wins
    static const std::array<Rule, 14> rules = {{
        {"ForeArm", 0.75f}, {"Hand", 0.22f}, {"Shoulder", 0.10f}, {"Arm", 0.38f},
        {"UpLeg", 0.60f}, {"Toe", 0.10f}, {"Foot", 0.20f}, {"Leg", 0.90f},
        {"Spine2", 0.55f}, {"Spine1", 0.48f}, {"Spine", 0.42f}, {"Hips", 0.30f}, {"Neck", 0.15f}, {"Head", 0.0f}}};
    for (const Rule& r : rules)
        if (jointName.contains(QLatin1String(r.part))) return r.density;
    return 0.0f;
}

bool surfaceForMesh(const QString& meshName, Surface* out)
{
    static const std::pair<const char*, Surface> table[] = {
        {"body", Surface::Skin}, {"head_skin", Surface::Skin}, {"head_mouth", Surface::Mouth}, {"head_teeth", Surface::Teeth},
        {"head_sclera", Surface::Sclera}, {"head_iris", Surface::Iris}, {"head_lashes", Surface::Lashes}, {"head_eye", Surface::Eye}, {"head_hair", Surface::Hair},
        {"cloth_top", Surface::ClothTop}, {"cloth_bottom", Surface::ClothBottom}};
    for (const auto& t : table)
        if (meshName == QLatin1String(t.first)) {
            if (out) *out = t.second;
            return true;
        }
    return false;
}

Dna::Rig buildRig(const Assets& a, const Params& p, BuildReport* report, QString* error)
{
    BuildReport localReport;
    BuildReport& rep = report ? *report : localReport;
    rep = BuildReport();
    Dna::Rig rig;
    rig.nameTag.clear();   // a generated character is not a DNA import: no "_dna" in its scene names
    const int J = int(a.jointParents.size());
    const int cNeck = a.joint(QStringLiteral("c_neck")), cHead = a.joint(QStringLiteral("c_head"));
    if (J == 0 || cNeck < 0 || cHead < 0) {
        fail(error, QStringLiteral("The MHR skeleton has no neck/head joint."));
        return rig;
    }

    // ---- body: shaped positions (computed first: the proportions warp them together with the skeleton) ------------------------------------------------------------------------------------
    const int V = a.mhrVertices;
    std::vector<float> shaped(a.mhrBase);
    for (int s = 0; s < a.mhrShapes && s < int(p.bodyShape.size()); ++s) {
        const float c = p.bodyShape[size_t(s)];
        if (c == 0.0f) continue;
        const float* vec = a.mhrShapeVectors.data() + size_t(s) * V * 3;
        for (size_t i = 0; i < shaped.size(); ++i) shaped[i] += c * vec[i];
    }

    // ---- skeleton (the zero pose: parent-relative offsets + prerotations) -------------------------------------------
    rig.descriptor.name = QStringLiteral("Character");
    rig.descriptor.translationUnit = QStringLiteral("m");
    rig.descriptor.coordinateSystem = QStringLiteral("x=left y=up z=front");
    rig.flipV = true;
    std::vector<std::array<float, 3>> gt(static_cast<size_t>(J));
    std::vector<Quat> gq(static_cast<size_t>(J));
    for (int j = 0; j < J; ++j) {
        const std::array<float, 3> lt = {a.jointOffsets[size_t(j) * 3], a.jointOffsets[size_t(j) * 3 + 1], a.jointOffsets[size_t(j) * 3 + 2]};
        const Quat lq = {a.jointPrerot[size_t(j) * 4], a.jointPrerot[size_t(j) * 4 + 1], a.jointPrerot[size_t(j) * 4 + 2], a.jointPrerot[size_t(j) * 4 + 3]};
        const int par = a.jointParents[size_t(j)];
        if (par < 0) { gt[size_t(j)] = lt; gq[size_t(j)] = lq; }
        else {
            const auto r = rotate(gq[size_t(par)], lt);
            const auto& pt = gt[size_t(par)];
            gt[size_t(j)] = {pt[0] + r[0], pt[1] + r[1], pt[2] + r[2]};
            gq[size_t(j)] = mul(gq[size_t(par)], lq);
        }
    }
    if (p.standardSkeleton) straightenStandardSkeleton(gt, a);
    // Proportions: scale the joint hierarchy and bring the vertices along (the world-aligned skeleton only: MHR's own bones carry
    // prerotations the scaled offsets would not follow).
    float bodyArkitScale = 1.0f;
    if (!p.proportions.isDefault()) {
        if (p.identityBones || p.standardSkeleton) {
            const ProportionFrame frame = applyProportions(a, p.proportions, gt, shaped);
            if (frame.active) bodyArkitScale = std::clamp(p.proportions.height, 0.6f, 1.6f) * std::clamp(p.proportions.head, 0.6f, 1.6f);
        } else rep.warnings << QStringLiteral("The proportions need the world-aligned skeleton; they were ignored.");
    }
    // Which joints are kept. MHR carries ~127 joints: the standard body (spine, limbs, fingers: the ones with a standard name),
    // plus procedural helpers (twist joints driven by its runtime), sub-joints (wrist twist, ankle sub-joints, metacarpals) and the
    // face joints. Animation tools drive plain rotations of a Mixamo-style skeleton and know nothing about the extras: left in, they
    // sit undriven between driven bones and the skin around them collapses into blades on forearms, hands and feet. So the default
    // keeps only the standard-named joints; everything else is FOLDED: its skin weights go to the nearest kept ancestor (exactly what
    // it does when undriven) and its children are re-parented to that ancestor, keeping their world positions.
    std::vector<char> keep(static_cast<size_t>(J), 1);
    for (int j = 0; j < J; ++j) {
        const QString& n = a.jointNames[j];
        if (p.standardSkeleton)
            keep[size_t(j)] = QString::fromStdString(SamBody::mhrAlias(n.toStdString())) != n;
        else if (p.foldHelperJoints)
            keep[size_t(j)] = !(n.contains(QLatin1String("_proc")) || n.endsWith(QLatin1String("_null")));
    }
    std::vector<int> foldTo(static_cast<size_t>(J), -1), newIndex(static_cast<size_t>(J), -1);   // kept ancestor-or-self; index in the rig
    int kept = 0;
    for (int j = 0; j < J; ++j) {
        const int par = a.jointParents[size_t(j)];
        foldTo[size_t(j)] = keep[size_t(j)] ? j : (par >= 0 ? foldTo[size_t(par)] : -1);
        if (keep[size_t(j)]) newIndex[size_t(j)] = kept++;
    }
    for (int j = 0; j < J; ++j) {
        if (!keep[size_t(j)]) continue;
        Dna::Joint dj;
        // standard (Mixamo-style) names for the main bones, so text-to-motion, retargeting and capture recognise the rig
        dj.name = (p.standardNames || p.standardSkeleton) ? QString::fromStdString(SamBody::mhrAlias(a.jointNames[j].toStdString())) : a.jointNames[j];
        const int par = a.jointParents[size_t(j)];
        const int keptParent = par >= 0 ? foldTo[size_t(par)] : -1;
        dj.parent = keptParent >= 0 ? newIndex[size_t(keptParent)] : -1;
        if (p.identityBones || p.standardSkeleton) {
            // World-aligned bones: every rest rotation is the identity and the offset is the world-space difference of the joint
            // positions (to the KEPT parent). Skinning at rest only depends on the positions, so the mesh is unchanged, but the rig
            // follows the convention the animation tools assume (a Mixamo rig's bones are identity at rest). MHR's own bones carry
            // per-bone prerotations that those tools do not account for.
            const std::array<float, 3> pp = keptParent < 0 ? std::array<float, 3>{0, 0, 0} : gt[size_t(keptParent)];
            dj.translation = {double(gt[size_t(j)][0] - pp[0]) * kCmToM, double(gt[size_t(j)][1] - pp[1]) * kCmToM,
                              double(gt[size_t(j)][2] - pp[2]) * kCmToM};
            dj.orientation = {1.0, 0.0, 0.0, 0.0};
        } else {
            const std::array<float, 3> lt = {a.jointOffsets[size_t(j) * 3], a.jointOffsets[size_t(j) * 3 + 1], a.jointOffsets[size_t(j) * 3 + 2]};
            dj.translation = {double(lt[0]) * kCmToM, double(lt[1]) * kCmToM, double(lt[2]) * kCmToM};
            dj.orientation = {a.jointPrerot[size_t(j) * 4 + 3], a.jointPrerot[size_t(j) * 4], a.jointPrerot[size_t(j) * 4 + 1], a.jointPrerot[size_t(j) * 4 + 2]};
        }
        rig.lodJointIndices.push_back(int(rig.joints.size()));
        rig.joints.push_back(dj);
    }
    rep.joints = int(rig.joints.size());
    if (newIndex[size_t(cHead)] < 0) {
        fail(error, QStringLiteral("The head joint is not part of the kept skeleton."));
        return rig;
    }

    // ---- head alignment: chin + top of the head, uniform scale -----------------------------------------------------
    // MHR chin = the lowest vertex of the front of the head (dominant joint is a head-ish one); ICT chin = Multi-PIE landmark 8.
    std::vector<char> headish(size_t(J), 0), neckish(size_t(J), 0);
    for (int j = 0; j < J; ++j) {
        const QString n = a.jointNames[j];
        headish[size_t(j)] = n.contains(QLatin1String("head")) || n.contains(QLatin1String("jaw")) || n.contains(QLatin1String("eye"))
                             || n.contains(QLatin1String("tongue")) || n.contains(QLatin1String("teeth"));
        neckish[size_t(j)] = n.contains(QLatin1String("neck"));
    }
    std::vector<int> dominant(size_t(V), -1);
    int chinVertex = -1;
    float topY = -1e9f;
    const float frontZ = gt[size_t(cHead)][2] + 4.0f;   // cm
    for (int v = 0; v < V; ++v) {
        topY = std::max(topY, shaped[size_t(v) * 3 + 1]);
        float best = 0;
        for (uint32_t k = a.skinStart[size_t(v)]; k < a.skinStart[size_t(v) + 1]; ++k)
            if (a.skinWeight[k] > best) { best = a.skinWeight[k]; dominant[size_t(v)] = a.skinJoint[k]; }
        const int dom = dominant[size_t(v)];
        if (dom < 0 || !headish[size_t(dom)] || a.mhrBase[size_t(v) * 3 + 2] < frontZ) continue;
        if (chinVertex < 0 || a.mhrBase[size_t(v) * 3 + 1] < a.mhrBase[size_t(chinVertex) * 3 + 1]) chinVertex = v;
    }
    if (chinVertex < 0) {
        fail(error, QStringLiteral("Could not find the chin of the MHR head."));
        return rig;
    }
    const float chinMy = shaped[size_t(chinVertex) * 3 + 1], chinMz = shaped[size_t(chinVertex) * 3 + 2];
    const float* nI = a.ictNeutral.data();
    const float chinIx = nI[size_t(kIctChinVertex) * 3], chinIy = nI[size_t(kIctChinVertex) * 3 + 1], chinIz = nI[size_t(kIctChinVertex) * 3 + 2];
    float topIy = -1e9f;
    for (int v = 0; v < a.ictVertices; ++v) topIy = std::max(topIy, nI[size_t(v) * 3 + 1]);
    const float s = (topY - chinMy) / (topIy - chinIy);
    rep.headScale = s;
    if (!(s > 0.3f && s < 3.0f)) {
        fail(error, QStringLiteral("The head alignment scale %1 is implausible.").arg(s));
        return rig;
    }
    (void)chinIx;
    // world (cm, MHR frame) of an ICT-space point
    auto toWorldCm = [&](float x, float y, float z) {
        return std::array<float, 3>{x * s, (y - chinIy) * s + chinMy, (z - chinIz) * s + chinMz};   // x: both models are symmetric about x = 0
    };
    const float neckCutY = (chinMy + (p.neckRimIct - chinIy) * s) * kCmToM;   // world y (m) of the neck cut (may move up, see below)
    rep.neckCutY = neckCutY;

    // ---- head: identity-shaped positions for every ICT vertex (world metres) ----------------------------------------
    std::vector<float> headPos(size_t(a.ictVertices) * 3);
    {
        std::vector<float> id(a.ictNeutral);
        for (int k = 0; k < a.ictIdentities && k < int(p.faceIdentity.size()) && !p.nativeHead; ++k) {   // (the MHR head is the face in native mode)
            const float c = p.faceIdentity[size_t(k)];
            if (c == 0.0f) continue;
            const float* vec = a.ictIdentity.data() + size_t(k) * a.ictNeutral.size();
            for (size_t i = 0; i < id.size(); ++i) id[i] += c * vec[i];
        }
        for (int v = 0; v < a.ictVertices; ++v) {
            const auto w = toWorldCm(id[size_t(v) * 3], id[size_t(v) * 3 + 1], id[size_t(v) * 3 + 2]);
            for (int i = 0; i < 3; ++i) headPos[size_t(v) * 3 + i] = w[i] * kCmToM;
        }
    }
    const float trimY = neckCutY - p.neckOverlap;
    // the polygons of the head's skin group that survive the neck trim (also the source of the rim loop for the seam)
    std::vector<int> skinPolys;
    for (const char* pn : {"face", "head_neck", "mouth_socket", "eye_socket_l", "eye_socket_r"}) {
        const IctPart* part = a.part(QString::fromLatin1(pn));
        if (!part) continue;
        for (int pi = part->p0; pi <= part->p1; ++pi) {
            const uint32_t b0 = a.polyStart[size_t(pi)], n = uint32_t(a.polySize[size_t(pi)]);
            bool below = false;
            for (uint32_t k = 0; k < n; ++k)
                if (headPos[size_t(a.polyVertex[b0 + k]) * 3 + 1] < trimY) { below = true; break; }
            if (!below) skinPolys.push_back(pi);
        }
    }

    // ---- neck seam + body ---------------------------------------------------------------------------------------------
    // The head's neck is a short funnel (ICT) and the body's neck is longer and set differently (MHR), so there is no clean ring
    // to weld. Instead: the body loses everything skinned to the head, plus the neck column — the vertices above the rim that
    // fall inside the head's neck footprint (an ellipse measured from the head's own rim band). The head's neck rows below the
    // chin are then snapped onto the nearest vertices of the body's cut edge, fading out towards the chin, so the two surfaces
    // meet on the same ring and nothing is left to see through. (MHR skins its neck mostly to the SPINE joint, which is why the
    // column is found geometrically and not by joint.)
    const float chinWy = chinMy * kCmToM;
    struct Ring { float cx = 0, cz = 0, rx = 0, rz = 0; int n = 0; };
    auto measure = [](const std::vector<std::array<float, 2>>& pts) {
        Ring r;
        if (pts.empty()) return r;
        float mnx = 1e9f, mxx = -1e9f, mnz = 1e9f, mxz = -1e9f;
        for (const auto& q : pts) { mnx = std::min(mnx, q[0]); mxx = std::max(mxx, q[0]); mnz = std::min(mnz, q[1]); mxz = std::max(mxz, q[1]); }
        r.cx = 0.5f * (mnx + mxx); r.cz = 0.5f * (mnz + mxz); r.rx = 0.5f * (mxx - mnx); r.rz = 0.5f * (mxz - mnz); r.n = int(pts.size());
        return r;
    };
    std::vector<std::array<float, 2>> headRing;
    for (const char* pn : {"face", "head_neck"})
        if (const IctPart* part = a.part(QString::fromLatin1(pn)))
            for (int v = part->v0; v <= part->v1; ++v) {
                const float y = headPos[size_t(v) * 3 + 1];
                if (y >= trimY && y <= trimY + 0.015f) headRing.push_back({headPos[size_t(v) * 3], headPos[size_t(v) * 3 + 2]});
            }
    const Ring rh = measure(headRing);
    const bool haveRing = !p.nativeHead && rh.n >= 6 && rh.rx > 1e-4f && rh.rz > 1e-4f;
    if (!haveRing && !p.nativeHead)
        rep.warnings << QStringLiteral("The head's neck ring could not be measured (%1 vertices); the seam is not matched.").arg(rh.n);

    // ---- the straight horizontal cut ------------------------------------------------------------------------------------
    // Cut the body on the plane of the head's neck rim (y = neckCutY). The outline where the body crosses that plane is its real
    // neck/shoulder cross-section; everything above the plane inside that outline goes (the MHR head and neck). The head's neck
    // rows below the chin are warped radially so the head's rim lands on that same outline - the neck flares along the body's own
    // slope into the shoulders - and the two rings are then joined vertex to vertex.
    std::vector<std::array<float, 2>> cutPoly;
    PolarRing bodyRing;
    if (haveRing) {
        std::vector<float> bodyM(shaped.size());
        for (size_t i = 0; i < shaped.size(); ++i) bodyM[i] = shaped[i] * kCmToM;
        cutPoly = sliceLoopAround(bodyM, a.mhrFaces, neckCutY, rh.cx, rh.cz);
        const PolarRing headRingPolar = PolarRing::fromScatter(headRing, rh.cx, rh.cz, 72);
        if (cutPoly.size() >= 8 && headRingPolar.valid()) {
            bodyRing = PolarRing::fromScatter(cutPoly, rh.cx, rh.cz, 72);
            if (bodyRing.valid()) {
                const float top = chinWy - 0.005f, bottom = neckCutY;
                for (int v = 0; v < a.ictVertices; ++v) {
                    float* hp = &headPos[size_t(v) * 3];
                    if (hp[1] >= top) continue;
                    float w = std::min(1.0f, std::max(0.0f, (top - hp[1]) / std::max(0.01f, top - bottom)));
                    w = w * w;   // flat at the chin end, steepest at the rim so the flare carries on into the body's own slope
                    const float dx = hp[0] - rh.cx, dz = hp[2] - rh.cz;
                    const float th = std::atan2(dz, dx);
                    const float ratio = std::min(6.0f, std::max(0.5f, bodyRing.at(th) / std::max(1e-4f, headRingPolar.at(th))));
                    const float k = 1.0f + w * (ratio - 1.0f);
                    hp[0] = rh.cx + dx * k;
                    hp[2] = rh.cz + dz * k;
                }
            }
        }
        if (!bodyRing.valid()) cutPoly.clear();
    }
    Dna::Mesh body;
    body.name = QStringLiteral("body");
    body.positions.resize(shaped.size());
    for (size_t i = 0; i < shaped.size(); ++i) body.positions[i] = shaped[i] * kCmToM;
    body.uvs = a.mhrTexcoords;
    if (p.nativeHead && p.openEyes && a.mhrEyeOpen.size() == body.positions.size())
        for (size_t i = 0; i < body.positions.size(); ++i) body.positions[i] += a.mhrEyeOpen[i] * kCmToM;

    std::vector<char> gone(size_t(V), 0);
    for (int v = 0; v < V; ++v) {
        const int dom = dominant[size_t(v)];
        if (p.nativeHead) continue;
        if (body.positions[size_t(v) * 3 + 1] <= neckCutY) continue;   // below the plane nothing is removed (no stray pockets)
        if (!cutPoly.empty()) {
            // inside the outline, or within a margin of it: the collar bones / trapezius rise above the plane just outside the neck's
            // own outline and would otherwise stand around the head's neck like a wall
            const float rx = body.positions[size_t(v) * 3] - rh.cx, rz = body.positions[size_t(v) * 3 + 2] - rh.cz;
            if (pointInPolygon(body.positions[size_t(v) * 3], body.positions[size_t(v) * 3 + 2], cutPoly)
                || std::sqrt(rx * rx + rz * rz) < p.neckRadiusRatio * 1.3f * bodyRing.at(std::atan2(rz, rx)) + 0.015f)
                gone[size_t(v)] = 1;
            else if (dom >= 0 && headish[size_t(dom)] && body.positions[size_t(v) * 3 + 1] > chinWy) gone[size_t(v)] = 1;
            continue;
        }
        if (dom >= 0 && headish[size_t(dom)]) { gone[size_t(v)] = 1; continue; }
        if (!haveRing) continue;
        const float dx = (body.positions[size_t(v) * 3] - rh.cx) / (p.neckRadiusRatio * rh.rx),
                    dz = (body.positions[size_t(v) * 3 + 2] - rh.cz) / (p.neckRadiusRatio * rh.rz);
        if (dx * dx + dz * dz < 1.0f) gone[size_t(v)] = 1;
    }
    if (!cutPoly.empty()) {
        // the surface just outside the hole is higher than the cut plane (the neck/shoulder slope): left alone it stands as a
        // ledge around the joint. Let it fall smoothly to the plane over a short band so the junction sits low and flush.
        const float band = 0.05f;
        for (int v = 0; v < V; ++v) {
            float& y = body.positions[size_t(v) * 3 + 1];
            if (gone[size_t(v)] || y <= neckCutY) continue;
            const float rx = body.positions[size_t(v) * 3] - rh.cx, rz = body.positions[size_t(v) * 3 + 2] - rh.cz;
            const float d = std::sqrt(rx * rx + rz * rz) - (p.neckRadiusRatio * 1.3f * bodyRing.at(std::atan2(rz, rx)) + 0.015f);
            if (d >= band) continue;
            float t = std::max(0.0f, d) / band;
            t = t * t * (3.0f - 2.0f * t);
            y = neckCutY + (y - neckCutY) * t;
        }
    }
    body.skin.resize(size_t(V));
    for (int v = 0; v < V; ++v) {
        std::vector<Dna::SkinInfluence> inf;
        for (uint32_t k = a.skinStart[size_t(v)]; k < a.skinStart[size_t(v) + 1]; ++k) {
            const int keptJ = foldTo[size_t(a.skinJoint[k])];
            if (keptJ < 0) continue;
            const uint16_t j = uint16_t(newIndex[size_t(keptJ)]);
            bool merged = false;
            for (auto& e : inf) if (e.joint == j) { e.weight += a.skinWeight[k]; merged = true; break; }
            if (!merged) inf.push_back({j, a.skinWeight[k]});
        }
        std::sort(inf.begin(), inf.end(), [](const auto& x, const auto& y) { return x.weight > y.weight; });
        if (inf.size() > 4) inf.resize(4);
        float sum = 0;
        for (auto& i : inf) sum += i.weight;
        if (sum > 0) for (auto& i : inf) i.weight /= sum;
        body.skin[size_t(v)] = std::move(inf);
    }
    std::vector<uint32_t> uvOfPosition(size_t(V), 0);
    {
        std::vector<char> have(size_t(V), 0);
        for (size_t i = 0; i < a.mhrFaces.size(); ++i)
            if (!have[size_t(a.mhrFaces[i])]) { have[size_t(a.mhrFaces[i])] = 1; uvOfPosition[size_t(a.mhrFaces[i])] = uint32_t(a.mhrTexFaces[i]); }
    }
    std::unordered_map<uint64_t, uint32_t> seenLayouts;
    std::vector<uint32_t> bridgeUv;
    std::vector<size_t> seamFaces;
    {
        auto& seen = seenLayouts;
        for (size_t f = 0; f + 2 < a.mhrFaces.size(); f += 3) {
            int removed = 0;
            for (int k = 0; k < 3; ++k) removed += gone[size_t(a.mhrFaces[f + k])] ? 1 : 0;
            if (removed >= 2) continue;
            if (p.nativeHead && p.openEyes && f / 3 < a.mhrEyeDrop.size() && a.mhrEyeDrop[f / 3]) continue;
            if (p.bustDepth > 0.0f) {
                float cy = 0;
                for (int k = 0; k < 3; ++k) cy += body.positions[size_t(a.mhrFaces[f + k]) * 3 + 1];
                if (cy / 3.0f < neckCutY - p.bustDepth) continue;
            }
            std::vector<uint32_t> face;
            for (int k = 0; k < 3; ++k) {
                const uint32_t pi = uint32_t(a.mhrFaces[f + k]), ti = uint32_t(a.mhrTexFaces[f + k]);
                const uint64_t key = (uint64_t(pi) << 32) | ti;
                auto it = seen.find(key);
                if (it == seen.end()) {
                    it = seen.emplace(key, uint32_t(body.layouts.size())).first;
                    body.layouts.push_back({pi, ti, pi});
                }
                face.push_back(it->second);
            }
            body.faces.push_back(std::move(face));
        }
    }
    // The few-vertex slits beside the mouth corners open into holes with the jaw: close them (see mouthHoleCaps). The caps join the
    // faces the mouth repair works on, so the corner opens as one surface.
    std::vector<int32_t> mouthFaces = a.mhrFaces;
    if (p.nativeHead) {
        std::array<double, 3> centre{};
        double radius = 0.0;
        if (mouthRegionOf(a, body.positions, V, &centre, &radius)) {
            const std::vector<int32_t> caps = mouthHoleCaps(body.positions, V, a.mhrFaces, centre, radius);
            for (size_t i = 0; i + 2 < caps.size(); i += 3) {
                std::vector<uint32_t> face;
                for (size_t k = 0; k < 3; ++k) {
                    const uint32_t pi = uint32_t(caps[i + k]), ti = uvOfPosition[pi];
                    const uint64_t key = (uint64_t(pi) << 32) | ti;
                    auto it = seenLayouts.find(key);
                    if (it == seenLayouts.end()) {
                        it = seenLayouts.emplace(key, uint32_t(body.layouts.size())).first;
                        body.layouts.push_back({pi, ti, pi});
                    }
                    face.push_back(it->second);
                }
                body.faces.push_back(std::move(face));
            }
            mouthFaces.insert(mouthFaces.end(), caps.begin(), caps.end());
            rep.mouthHolesCapped = int(caps.size() / 3);
        }
    }
    // Soften the crease below the joint: relax the body rows just under the hole (the hole's own edge stays put, the strip is
    // stitched to it) so the body's slope eases into the head's flare instead of meeting it at an angle.
    if (!cutPoly.empty()) {
        std::vector<std::vector<int>> adj(static_cast<size_t>(V));
        std::vector<char> nearHole(static_cast<size_t>(V), 0);
        for (size_t f = 0; f + 2 < a.mhrFaces.size(); f += 3) {
            const int t[3] = {a.mhrFaces[f], a.mhrFaces[f + 1], a.mhrFaces[f + 2]};
            bool anyGone = false;
            for (int k = 0; k < 3; ++k) anyGone = anyGone || gone[size_t(t[k])];
            for (int k = 0; k < 3; ++k) {
                if (gone[size_t(t[k])]) continue;
                if (anyGone) nearHole[size_t(t[k])] = 1;
                for (int j = 0; j < 3; ++j)
                    if (j != k && !gone[size_t(t[j])]) adj[size_t(t[k])].push_back(t[j]);
            }
        }
        std::vector<int> band;
        for (int v = 0; v < V; ++v) {
            const float y = body.positions[size_t(v) * 3 + 1];
            if (!gone[size_t(v)] && !nearHole[size_t(v)] && y > neckCutY - 0.07f && y < neckCutY + 0.02f && !adj[size_t(v)].empty()) band.push_back(v);
        }
        for (int it = 0; it < 14; ++it) {
            std::vector<float> next(band.size() * 3);
            for (size_t i = 0; i < band.size(); ++i) {
                const int v = band[i];
                float avg[3] = {0, 0, 0};
                for (int n : adj[size_t(v)]) for (int c = 0; c < 3; ++c) avg[c] += body.positions[size_t(n) * 3 + size_t(c)];
                const float inv = 1.0f / float(adj[size_t(v)].size());
                for (int c = 0; c < 3; ++c) {
                    const float cur = body.positions[size_t(v) * 3 + size_t(c)];
                    next[i * 3 + size_t(c)] = cur + 0.5f * (avg[c] * inv - cur);
                }
            }
            for (size_t i = 0; i < band.size(); ++i)
                for (int c = 0; c < 3; ++c) body.positions[size_t(band[i]) * 3 + size_t(c)] = next[i * 3 + size_t(c)];
        }
    }
    // ---- stitch the seam: a triangle strip between the body's neck hole and the head's neck rim ---------------------------
    // The strip belongs to the body mesh; it ends on COPIES of the head's rim vertices (same positions), so the two meshes meet
    // exactly and nothing is left to see through. The copies take the weights of the nearest body vertex on the hole's edge.
    if (haveRing) {
        std::unordered_map<EdgeKey, std::array<int, 2>> edgeUse;   // [kept faces, removed faces]
        for (size_t f = 0; f + 2 < a.mhrFaces.size(); f += 3) {
            int removed = 0;
            for (int k = 0; k < 3; ++k) removed += gone[size_t(a.mhrFaces[f + k])] ? 1 : 0;
            const bool faceKept = removed < 2;
            for (int k = 0; k < 3; ++k) {
                auto& use = edgeUse[edgeKey(uint32_t(a.mhrFaces[f + k]), uint32_t(a.mhrFaces[f + (k + 1) % 3]))];
                use[faceKept ? 0 : 1]++;
            }
        }
        std::vector<std::pair<uint32_t, uint32_t>> holeEdges;
        for (const auto& kv : edgeUse)
            if (kv.second[0] == 1 && kv.second[1] >= 1) holeEdges.push_back({uint32_t(kv.first >> 32), uint32_t(kv.first & 0xFFFFFFFFu)});
        auto holeLoops = chainLoops(holeEdges);
        // the head's rim: the lowest boundary loop of the kept skin polygons
        std::unordered_map<EdgeKey, int> ictEdge;
        for (int pi : skinPolys) {
            const uint32_t b0 = a.polyStart[size_t(pi)], n = uint32_t(a.polySize[size_t(pi)]);
            for (uint32_t k = 0; k < n; ++k) ictEdge[edgeKey(uint32_t(a.polyVertex[b0 + k]), uint32_t(a.polyVertex[b0 + (k + 1) % n]))]++;
        }
        std::vector<std::pair<uint32_t, uint32_t>> rimEdges;
        for (const auto& kv : ictEdge)
            if (kv.second == 1) rimEdges.push_back({uint32_t(kv.first >> 32), uint32_t(kv.first & 0xFFFFFFFFu)});
        auto rimLoops = chainLoops(rimEdges);
        auto lowest = [](const std::vector<std::vector<uint32_t>>& loops, const std::vector<float>& pos) -> const std::vector<uint32_t>* {
            const std::vector<uint32_t>* best = nullptr;
            float bestY = 1e30f;
            for (const auto& l : loops) {
                float y = 0;
                for (uint32_t v : l) y += pos[size_t(v) * 3 + 1];
                y /= float(l.size());
                if (y < bestY) { bestY = y; best = &l; }
            }
            return best;
        };
        // the hole loop: the body loop nearest the head rim (not a wrist or the bust cut)
        const std::vector<uint32_t>* hole = nullptr;
        const std::vector<uint32_t>* rim = lowest(rimLoops, headPos);
        if (rim) {
            float cy = 0;
            for (uint32_t v : *rim) cy += headPos[size_t(v) * 3 + 1];
            cy /= float(rim->size());
            float bestDy = 1e30f;
            for (const auto& l : holeLoops) {
                float y = 0, x = 0;
                for (uint32_t v : l) { y += body.positions[size_t(v) * 3 + 1]; x += std::fabs(body.positions[size_t(v) * 3]); }
                y /= float(l.size()); x /= float(l.size());
                if (x > 0.12f) continue;   // not around the neck
                const float dy = std::fabs(y - cy);
                if (dy < bestDy) { bestDy = dy; hole = &l; }
            }
        }
        if (hole && rim && hole->size() >= 3 && rim->size() >= 3) {
            std::vector<uint32_t> A = *hole, B = *rim;
            if ((loopArea(A, body.positions) < 0) != (loopArea(B, headPos) < 0)) std::reverse(B.begin(), B.end());
            // The hole's edge follows the mesh's vertex rows, so it zig-zags by a vertex spacing: left as is, the strip inherits a
            // sawtooth. Relax the loop along itself (tangential smoothing) so the seam is one clean curve.
            for (int it = 0; it < 14; ++it) {
                std::vector<float> next(A.size() * 3);
                for (size_t i = 0; i < A.size(); ++i) {
                    const size_t pv = (i + A.size() - 1) % A.size(), nx = (i + 1) % A.size();
                    for (int c = 0; c < 3; ++c) {
                        const float cur = body.positions[size_t(A[i]) * 3 + size_t(c)];
                        const float avg = 0.5f * (body.positions[size_t(A[pv]) * 3 + size_t(c)] + body.positions[size_t(A[nx]) * 3 + size_t(c)]);
                        next[i * 3 + size_t(c)] = cur + 0.5f * (avg - cur);
                    }
                }
                for (size_t i = 0; i < A.size(); ++i)
                    for (int c = 0; c < 3; ++c) body.positions[size_t(A[i]) * 3 + size_t(c)] = next[i * 3 + size_t(c)];
            }
            if (bodyRing.valid()) {
                // straight horizontal ring on both sides: the body's hole edge and the head's rim share the cut plane and outline
                for (uint32_t v : B) {
                    float* hp = &headPos[size_t(v) * 3];
                    const float dx = hp[0] - rh.cx, dz = hp[2] - rh.cz;
                    const float th = std::atan2(dz, dx), r = bodyRing.at(th);
                    hp[0] = rh.cx + r * std::cos(th);
                    hp[2] = rh.cz + r * std::sin(th);
                    hp[1] = neckCutY;
                }
            }
            std::vector<std::array<float, 3>> pa, pb;
            for (uint32_t v : A) pa.push_back({body.positions[size_t(v) * 3], body.positions[size_t(v) * 3 + 1], body.positions[size_t(v) * 3 + 2]});
            for (uint32_t v : B) pb.push_back({headPos[size_t(v) * 3], headPos[size_t(v) * 3 + 1], headPos[size_t(v) * 3 + 2]});
            // copies of the rim vertices inside the body mesh, weighted like the nearest hole-edge vertex
            std::vector<uint32_t> copyOf(B.size());
            for (size_t i = 0; i < B.size(); ++i) {
                copyOf[i] = uint32_t(body.positions.size() / 3);
                body.positions.insert(body.positions.end(), pb[i].begin(), pb[i].end());
                size_t nearest = 0;
                float bestD = 1e30f;
                for (size_t j = 0; j < A.size(); ++j) {
                    const float dx = pa[j][0] - pb[i][0], dy = pa[j][1] - pb[i][1], dz = pa[j][2] - pb[i][2];
                    const float d = dx * dx + dy * dy + dz * dz;
                    if (d < bestD) { bestD = d; nearest = j; }
                }
                body.skin.push_back(body.skin[A[nearest]]);
                bridgeUv.push_back(uvOfPosition[A[nearest]]);
            }
            const auto strip = zipLoops(pa, pb);
            // each strip triangle is oriented OUTWARD on its own (away from the neck axis, a little upward): where the head's rim
            // crosses the body's edge the band folds over, and one global orientation would leave those facets dark
            const float ccx = rh.cx, ccz = rh.cz;
            auto vtx = [&](bool isA, int i) { return isA ? A[size_t(i)] : copyOf[size_t(i)]; };
            auto posOf = [&](uint32_t v) { return std::array<float, 3>{body.positions[size_t(v) * 3], body.positions[size_t(v) * 3 + 1], body.positions[size_t(v) * 3 + 2]}; };
            std::vector<std::array<uint32_t, 3>> tris;
            for (const auto& t : strip) {
                std::array<uint32_t, 3> tri = t.aEdge ? std::array<uint32_t, 3>{vtx(true, t.ia0), vtx(true, t.ia1), vtx(false, t.ib0)}
                                                       : std::array<uint32_t, 3>{vtx(true, t.ia0), vtx(false, t.ib1), vtx(false, t.ib0)};
                if (tri[0] == tri[1] || tri[1] == tri[2] || tri[0] == tri[2]) continue;
                const auto p0 = posOf(tri[0]), p1 = posOf(tri[1]), p2 = posOf(tri[2]);
                const float e1[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]}, e2[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
                const float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
                const float mx = (p0[0] + p1[0] + p2[0]) / 3 - ccx, mz = (p0[2] + p1[2] + p2[2]) / 3 - ccz;
                const float outward = n[0] * mx + n[2] * mz + 0.3f * std::sqrt(mx * mx + mz * mz) * n[1];
                if (outward < 0) std::swap(tri[1], tri[2]);
                tris.push_back(tri);
            }
            for (const auto& tri : tris) {
                std::vector<uint32_t> face;
                for (uint32_t v : tri) {
                    const uint64_t key = (uint64_t(v) << 32) | (v < uint32_t(V) ? uvOfPosition[v] : bridgeUv[v - uint32_t(V)]);
                    auto it = seenLayouts.find(key);
                    if (it == seenLayouts.end()) {
                        it = seenLayouts.emplace(key, uint32_t(body.layouts.size())).first;
                        body.layouts.push_back({v, uint32_t(key & 0xFFFFFFFFu), v});
                    }
                    face.push_back(it->second);
                }
                body.faces.push_back(std::move(face));
                seamFaces.push_back(body.faces.size() - 1);
            }
            rep.seamTriangles = int(tris.size());
        } else {
            rep.warnings << QStringLiteral("The neck seam could not be stitched (%1 hole loops, %2 rim loops); the head is left open.")
                                .arg(holeLoops.size()).arg(rimLoops.size());
        }
    }
    body.normals = positionNormals(body.positions, body.faces, body.layouts);
    // Faces appended after this point are reversed copies (the seam's back, the mouth corners, the head lining). The garments are
    // cut from the outward skin only: a reversed copy cancels its face's normal and would be cut into the garment as well.
    const size_t outwardFaces = body.faces.size();
    // both sides of the stitching strip render: the back faces get their own layouts with the normals negated, so they shade
    // like a surface facing the other way instead of going dark
    appendBackFaces(body, seamFaces);
    rep.bodyVertices = int(body.positions.size() / 3);
    rep.bodyTriangles = int(body.faces.size());


    struct Group { const char* mesh; std::vector<const char*> parts; bool neck; };
    const std::vector<Group> groups = {
        {"head_skin", {"face", "head_neck", "mouth_socket", "eye_socket_l", "eye_socket_r"}, true},
        {"head_mouth", {"gums_tongue"}, false}, {"head_teeth", {"teeth"}, false},
        {"head_sclera", {"sclera_l", "sclera_r"}, false}, {"head_iris", {"iris_l", "iris_r"}, false},
        {"head_lashes", {"lashes_l", "lashes_r"}, false}};

    // body vertices near the neck cut, for the seam weights
    std::vector<int> seamBody;
    for (int v = 0; v < V; ++v) {
        const float y = body.positions[size_t(v) * 3 + 1];
        if (y < neckCutY + 0.03f && y > neckCutY - 0.08f) seamBody.push_back(v);
    }

    std::array<EyeSeat, 2> eyeSeat;   // left, right
    if (p.nativeHead) {
        // Seat each ICT eyeball in the MHR face: the identity shapes move the lids forwards or back by up to a centimetre, so
        // the eyeball is pushed along z until its front sits just ahead of the (opened) lid margin of THIS face.
        for (const char* side : {"l", "r"}) {
            const IctPart* scl = a.part(QStringLiteral("sclera_") + QLatin1String(side));
            const IctPart* iris = a.part(QStringLiteral("iris_") + QLatin1String(side));
            if (!scl || !iris) continue;
            float cx = 0, cy = 0, eyeFrontZ = -1e9f;
            int n = 0;
            for (int v = iris->v0; v <= iris->v1; ++v) { cx += headPos[size_t(v) * 3]; cy += headPos[size_t(v) * 3 + 1]; ++n; }
            if (n == 0) continue;
            cx /= float(n); cy /= float(n);
            const auto& lmEye = cx > 0 ? a.landmarkEyeL : a.landmarkEyeR;
            if (!lmEye.empty() && !a.landmarkLip.empty()) {
                // Seat the eyeball relative to the eyelid layer of THIS face: its centre sits at a fixed offset from the centroid of the
                // layer's vertices (the offset was fitted by hand on one character, so it holds for every head shape).
                float cz0 = 0;
                for (int v = iris->v0; v <= iris->v1; ++v) cz0 += headPos[size_t(v) * 3 + 2];
                cz0 /= float(n);
                double L[3] = {0, 0, 0};
                for (int32_t v : lmEye) for (int k = 0; k < 3; ++k) L[k] += body.positions[size_t(v) * 3 + size_t(k)];
                for (int k = 0; k < 3; ++k) L[k] /= double(lmEye.size());
                const float tx = float(L[0]), ty = float(L[1]) + 0.000931f, tz = float(L[2]) - 0.005805f;   // offset: 0.9 mm up, 5.8 mm behind the layer
                const float shrink = 0.90f;   // a little smaller than ICT's (the MHR socket is narrower)
                for (const IctPart* q : {scl, iris})
                    for (int v = q->v0; v <= q->v1; ++v) {
                        float* h = &headPos[size_t(v) * 3];
                        h[0] = tx + (h[0] - cx) * shrink;
                        h[1] = ty + (h[1] - cy) * shrink;
                        h[2] = tz + (h[2] - cz0) * shrink;
                    }
                eyeSeat[cx > 0 ? 0 : 1] = measureEye(headPos, scl->v0, scl->v1);   // for an alternative eyeball mesh
                continue;
            }
            const float dyLift = 0.0072f + 0.00505f;   // + the hand-fitted offset (up 5.05 mm)   // the MHR lid groove sits about 6.5 mm above the ICT eyeball centre (the lids are opened there)
            for (const IctPart* q : {scl, iris})
                for (int v = q->v0; v <= q->v1; ++v) headPos[size_t(v) * 3 + 1] += dyLift;
            cy += dyLift;
            for (const IctPart* q : {scl, iris})
                for (int v = q->v0; v <= q->v1; ++v) eyeFrontZ = std::max(eyeFrontZ, headPos[size_t(v) * 3 + 2]);
            double zs = 0;
            int zn = 0;
            for (int v = 0; v < V; ++v) {
                const float dx = (body.positions[size_t(v) * 3] - cx) / 0.016f, dy = (body.positions[size_t(v) * 3 + 1] - cy) / 0.011f;
                if (dx * dx + dy * dy < 1.0f && body.positions[size_t(v) * 3 + 2] > eyeFrontZ - 0.03f) { zs += body.positions[size_t(v) * 3 + 2]; ++zn; }
            }
            if (zn < 8) continue;
            const float dz = float(zs / zn) + 0.0010f - eyeFrontZ + 0.004693f;   // + the hand-fitted offset (forward ~4.7 mm after the shrink pivot)
            // a little smaller than ICT's (the MHR socket is narrower) and drawn slightly towards the nose
            const float shrink = 0.90f, medial = (cx > 0 ? -1.0f : 1.0f) * 0.0018f;
            float cz = 0;
            for (int v = iris->v0; v <= iris->v1; ++v) cz += headPos[size_t(v) * 3 + 2];
            cz = cz / float(n) + dz;
            for (const IctPart* q : {scl, iris})
                for (int v = q->v0; v <= q->v1; ++v) {
                    float* h = &headPos[size_t(v) * 3];
                    h[2] += dz;
                    h[0] = cx + (h[0] - cx) * shrink + medial;
                    h[1] = cy + (h[1] - cy) * shrink;
                    h[2] = cz + (h[2] - cz) * shrink;
                }
        }
    }
    // The mouth interior (ICT gums, tongue, teeth) follows the lips of this face: its centre sits at a fixed offset from the centroid
    // of the lip sheet's vertices (fitted by hand on one character).
    float mouthShift[3] = {0.0f, 0.008065f + 0.004f, 0.0436f};   // fallback for bundles without landmarks: ICT's own placement + a fixed offset
    float mouthCentre[3] = {0.0f, 0.0f, 0.0f};   // the interior is scaled about this point (after the shift)
    std::array<float, 3> mouthScale{1.0f, 1.0f, 1.0f};
    if (p.nativeHead && !a.landmarkLip.empty()) {
        double M[3] = {0, 0, 0}, C[3] = {0, 0, 0};
        for (int32_t v : a.landmarkLip) for (int k = 0; k < 3; ++k) M[k] += body.positions[size_t(v) * 3 + size_t(k)];
        int cn = 0;
        for (const char* pn : {"gums_tongue", "teeth"})
            if (const IctPart* q = a.part(QString::fromLatin1(pn)))
                for (int v = q->v0; v <= q->v1; ++v) { for (int k = 0; k < 3; ++k) { C[k] += headPos[size_t(v) * 3 + size_t(k)]; } ++cn; }
        if (cn > 0) {
            const double om[3] = {0.0, -0.008544 + 0.004, -0.031834};   // offset from the lip landmark: 0.5 mm below (a tooth length, 8 mm, higher than the first fit: with the jaw open the upper teeth showed and the lower ones did not), 31.8 mm behind
            for (int k = 0; k < 3; ++k) {
                mouthShift[k] = float(M[k] / double(a.landmarkLip.size()) + om[k] - C[k] / double(cn));
                mouthCentre[k] = float(C[k] / double(cn)) + mouthShift[k];
            }
            mouthShift[1] += kMouthUp;
            mouthCentre[1] += kMouthUp;
            mouthShift[2] += kMouthForward;
            mouthCentre[2] += kMouthForward;
            mouthScale = kMouthScale;
        }
    }
    // The fixed offset fits the head it was measured on; a more protruding / recessed / taller mouth leaves the front of the teeth and gums
    // outside the lips. Test the interior against this face's skin and move it in until it is contained (MouthFit, a few ms).
    if (p.nativeHead && qEnvironmentVariableIsEmpty("QTMESH_NO_MOUTH_CLEARANCE")) {
        std::vector<float> interior;
        for (const char* pn : {"gums_tongue", "teeth"})
            if (const IctPart* q = a.part(QString::fromLatin1(pn)))
                for (int v = q->v0; v <= q->v1; ++v)
                    for (int k = 0; k < 3; ++k) interior.push_back(headPos[size_t(v) * 3 + size_t(k)] + mouthShift[k]);
        int before = 0, after = 0;
        QElapsedTimer mouthTimer; mouthTimer.start();
        const std::array<float, 3> extra = MouthFit::clearanceShift(body, interior, 0.0015f, 0.025f, 12, 4, &before, &after);
        for (int k = 0; k < 3; ++k) mouthShift[k] += extra[size_t(k)];
        if (qEnvironmentVariableIsSet("QTMESH_MOUTH_DEBUG"))
            fprintf(stderr, "mouth clearance (%lld ms): outside %d -> %d, shift %.1f %.1f %.1f mm\n", mouthTimer.elapsed(), before, after, double(extra[0]) * 1000.0, double(extra[1]) * 1000.0, double(extra[2]) * 1000.0);
    }
    bool pupilChannels = false;
    const bool wantEyes = p.nativeHead && p.openEyes && (eyeSeat[0].seated || eyeSeat[1].seated);
    // ---- relaxed lids: a lower rest pose and a blink that really closes (see Params::relaxedLids, LidClose.h) ----
    // The ARKit channels the body (and the lashes) are built from. A copy only when the lid channels are re-based.
    std::vector<float> arkitTuned;
    const std::vector<float>* arkit = &a.mhrArkit;
    LidChannels lidChannels;   // the blink channels also drive the lash tips (set when the lids are re-based)
    if (wantEyes && p.relaxedLids && !a.mhrArkit.empty() && a.mhrArkit.size() == size_t(a.ictExpressions) * size_t(V) * 3 &&
        a.mhrEyeDrop.size() * 3 == a.mhrFaces.size()) {
        LidChannels found;
        found.blink = {int(a.expressionNames.indexOf(QStringLiteral("eyeBlinkLeft"))), int(a.expressionNames.indexOf(QStringLiteral("eyeBlinkRight")))};
        found.wide = {int(a.expressionNames.indexOf(QStringLiteral("eyeWideLeft"))), int(a.expressionNames.indexOf(QStringLiteral("eyeWideRight")))};
        if (found.blink[0] >= 0 && found.blink[1] >= 0) {
            std::array<bool, 2> rebased{};
            arkitTuned = relaxLids(body.positions, V, a.mhrFaces, a.mhrEyeDrop, lashEyesOf(eyeSeat), found, a.mhrArkit, &rebased);
            arkit = &arkitTuned;
            for (size_t i = 0; i < 2; ++i) lidChannels.blink[i] = rebased[i] ? found.blink[i] : -1;   // the lash tips only turn with a lid that turned
            if (rebased[0] || rebased[1]) recomputeBodyNormals(body, seamFaces.size(), V);
        }
    }
    // ---- mouth corners: the shipped deltas tear the crumpled corner patch into dark shards (jawOpen, mouthClose, ...) ----
    if (p.nativeHead && !a.landmarkLip.empty() && arkit->size() == size_t(a.ictExpressions) * size_t(V) * 3) {
        if (arkit != &arkitTuned) {
            arkitTuned = *arkit;
            arkit = &arkitTuned;
        }
        std::array<double, 3> centre{};
        double radius = 0.0;
        if (mouthRegionOf(a, body.positions, V, &centre, &radius)) {
            rep.mouthDeltasRepaired = repairMouthMorphs(body.positions, V, mouthFaces, centre, radius, arkitTuned, a.ictExpressions);
            // what is still turned over is the fold of the lip corner itself: render it from both sides (see mouthFacesTurnedOver)
            // the corner fold (the faces the shapes turn over, and the slit caps) blends its normals from the upper lip to the lower lip
            {
                std::set<int32_t> foldVertices;
                for (int32_t f : mouthFacesTurnedOver(body.positions, V, mouthFaces, centre, radius, arkitTuned, a.ictExpressions))
                    for (size_t k = 0; k < 3; ++k) foldVertices.insert(mouthFaces[size_t(f) * 3 + k]);
                for (size_t i = a.mhrFaces.size(); i < mouthFaces.size(); ++i) foldVertices.insert(mouthFaces[i]);
                blendCornerNormals(V, mouthFaces, std::vector<int32_t>(foldVertices.begin(), foldVertices.end()), body.normals);
            }
            const size_t forward = body.faces.size() - seamFaces.size();
            const std::vector<size_t> corner = mouthBackFaceCandidates(mouthFaces, a.ictExpressions, body, forward, V, centre, radius, arkitTuned);
            appendBackFaces(body, corner);
            // the lining samples the lips at a lip-seam vertex (the inner edge of the lip)
            const uint32_t lipVertex = uint32_t(a.landmarkLip.front());
            const auto lipLayout = std::find_if(body.layouts.begin(), body.layouts.end(),
                                                [lipVertex](const Dna::Mesh::Layout& l) { return l.position == lipVertex; });
            std::vector<std::array<float, 3>> openEyes;
            for (const EyeSeat& e : eyeSeat)
                if (p.openEyes && e.seated) openEyes.push_back(e.centre);
            if (lipLayout != body.layouts.end()) appendMouthLining(body, forward, centre, lipLayout->uv, corner, openEyes);
            rep.bodyTriangles = int(body.faces.size());
        }
    }
    const EyeMesh* custom = wantEyes ? customEyeMesh() : nullptr;
    const EyeMesh* eyeObj = !wantEyes ? nullptr : (custom ? custom : proceduralEyeMesh());
    if (eyeObj && !custom) rep.eyeTexturePng = bakeEyeTexturePng(p.eye);
    // The jaw travel of the mouth interior relative to ICT's own deltas depends on the face (a short chin lets a 1.4x lower jaw
    // hang below the skin, a long one wants more): pick the factor that keeps most of the interior inside at jawOpen.
    float jawFollow = kMouthJawFollow;
    if (p.nativeHead && qEnvironmentVariableIsEmpty("QTMESH_NO_MOUTH_CLEARANCE") && !a.mhrArkit.empty() && a.mhrArkit.size() == size_t(a.ictExpressions) * size_t(V) * 3) {
        const int jaw = int(a.expressionNames.indexOf(QStringLiteral("jawOpen")));
        if (jaw >= 0) {
            std::vector<float> rest, ictDelta, skinDelta(body.positions.size(), 0.0f);
            for (const char* pn : {"gums_tongue", "teeth"})
                if (const IctPart* q = a.part(QString::fromLatin1(pn)))
                    for (int v = q->v0; v <= q->v1; ++v)
                        for (int k = 0; k < 3; ++k) {
                            rest.push_back(headPos[size_t(v) * 3 + size_t(k)] + mouthShift[k]);
                            ictDelta.push_back(a.ictExpression[size_t(jaw) * a.ictNeutral.size() + size_t(v) * 3 + size_t(k)] * s * kCmToM);
                        }
            const float* d = arkit->data() + size_t(jaw) * size_t(V) * 3;
            for (size_t i = 0; i < skinDelta.size(); ++i) skinDelta[i] = d[i] * kCmToM;
            std::vector<int> counts;
            QElapsedTimer followTimer; followTimer.start();
            jawFollow = MouthFit::chooseJawFollow(body, skinDelta, rest, ictDelta, {kMouthJawFollow, 1.0f, 1.2f, 1.7f, 2.0f, 2.5f}, kMouthJawFollow, &counts);
            if (qEnvironmentVariableIsSet("QTMESH_MOUTH_DEBUG")) {
                QStringList c;
                for (int n : counts) c << QString::number(n);
                fprintf(stderr, "mouth jaw follow (%lld ms): %.1f (outside per candidate 1.4/1.0/1.2/1.7/2.0/2.5: %s)\n", followTimer.elapsed(), double(jawFollow), qPrintable(c.join(QLatin1Char(' '))));
            }
        }
    }
    for (const Group& g : groups) {
        // the MHR head is the skin. Its eyes are closed lids with no socket behind them, so ICT's eyeballs would only poke through
        // them: only the mouth interior (gums, tongue, teeth) comes from ICT
        if (p.nativeHead && (g.neck || std::strcmp(g.mesh, "head_lashes") == 0)) continue;
        if (eyeObj && (std::strcmp(g.mesh, "head_sclera") == 0 || std::strcmp(g.mesh, "head_iris") == 0)) continue;
        if (p.nativeHead && !p.openEyes && (std::strcmp(g.mesh, "head_sclera") == 0 || std::strcmp(g.mesh, "head_iris") == 0)) continue;   // hidden behind shut lids
        Dna::Mesh m;
        m.name = QString::fromLatin1(g.mesh);
        std::vector<int> local(size_t(a.ictVertices), -1);
        std::vector<int> globalOf;
        std::unordered_map<uint64_t, uint32_t> seen;
        m.uvs = a.ictTexcoords;
        // The MHR head has no mouth cavity (its lip sheet is cut open, see scripts/build-character-assets.py), and ICT's cavity walls
        // belong to the face mesh it replaces: without them the open mouth showed the inside of the head (and through it, the
        // background) between the gums and the lip corners. They join the interior, placed and moved with it.
        std::vector<const char*> parts = g.parts;
        if (p.nativeHead && std::strcmp(g.mesh, "head_mouth") == 0) parts.push_back("mouth_socket");
        for (const char* pn : parts) {
            const IctPart* part = a.part(QString::fromLatin1(pn));
            if (!part) { rep.warnings << QStringLiteral("ICT part '%1' is missing").arg(QString::fromLatin1(pn)); continue; }
            // ICT's sclera is a full shell in FRONT of the iris (meant to be translucent over it). With flat colours it would hide
            // the iris, so the front cap of each sclera is cut open (the iris dome shows through, a little wider than the cap).
            float capZ = 1e30f;
            if (part->name.startsWith(QLatin1String("sclera_"))) {
                const IctPart* iris = a.part(QStringLiteral("iris_") + part->name.mid(7));
                double cz = 0;
                int cnt = 0;
                for (const IctPart* q : {part, iris})
                    if (q)
                        for (int v = q->v0; v <= q->v1; ++v) { cz += a.ictNeutral[size_t(v) * 3 + 2]; ++cnt; }
                if (cnt > 0) capZ = float(cz / cnt) + 0.85f;   // cm, ICT space
            }
            for (int pi = part->p0; pi <= part->p1; ++pi) {
                const uint32_t b = a.polyStart[size_t(pi)], n = uint32_t(a.polySize[size_t(pi)]);
                if (capZ < 1e29f) {
                    float z = 0;
                    for (uint32_t k = 0; k < n; ++k) z += a.ictNeutral[size_t(a.polyVertex[b + k]) * 3 + 2];
                    if (z / float(n) > capZ) continue;
                }
                if (g.neck) {
                    bool below = false;
                    for (uint32_t k = 0; k < n; ++k)
                        if (headPos[size_t(a.polyVertex[b + k]) * 3 + 1] < trimY) { below = true; break; }
                    if (below) continue;
                }
                std::vector<uint32_t> face;
                for (uint32_t k = 0; k < n; ++k) {
                    const int gv = a.polyVertex[b + k];
                    if (local[size_t(gv)] < 0) {
                        local[size_t(gv)] = int(globalOf.size());
                        globalOf.push_back(gv);
                        for (int i = 0; i < 3; ++i) m.positions.push_back(headPos[size_t(gv) * 3 + i]);
                        if (p.nativeHead && (std::strcmp(g.mesh, "head_mouth") == 0 || std::strcmp(g.mesh, "head_teeth") == 0)) {
                            float* q = &m.positions[m.positions.size() - 3];
                            for (size_t axis = 0; axis < 3; ++axis) q[axis] = mouthCentre[axis] + mouthScale[axis] * (q[axis] + mouthShift[axis] - mouthCentre[axis]);
                        }
                    }
                    const uint32_t li = uint32_t(local[size_t(gv)]), ti = uint32_t(a.polyTexcoord[b + k]);
                    const uint64_t key = (uint64_t(li) << 32) | ti;
                    auto it = seen.find(key);
                    if (it == seen.end()) {
                        it = seen.emplace(key, uint32_t(m.layouts.size())).first;
                        m.layouts.push_back({li, ti, li});
                    }
                    face.push_back(it->second);
                }
                m.faces.push_back(std::move(face));
            }
        }
        if (m.faces.empty()) continue;
        m.normals = positionNormals(m.positions, m.faces, m.layouts);

        // skin: rigid to the head joint; the neck rows blend to the nearest body vertex's weights so the seam follows the body
        const size_t pc = globalOf.size();
        m.skin.assign(pc, {});
        for (size_t i = 0; i < pc; ++i) {
            float t = 0.0f;
            const float y = m.positions[i * 3 + 1];
            if (g.neck) t = smoothstep((chinWy - 0.01f - y) / std::max(0.01f, chinWy - 0.01f - trimY));
            std::vector<Dna::SkinInfluence> inf;
            if (t > 0.0f && !seamBody.empty()) {
                int nearest = seamBody[0];
                float bestD = 1e9f;
                for (int bv : seamBody) {
                    const float dx = body.positions[size_t(bv) * 3] - m.positions[i * 3], dy = body.positions[size_t(bv) * 3 + 1] - y,
                                dz = body.positions[size_t(bv) * 3 + 2] - m.positions[i * 3 + 2];
                    const float d = dx * dx + dy * dy + dz * dz;
                    if (d < bestD) { bestD = d; nearest = bv; }
                }
                for (const auto& bi : body.skin[size_t(nearest)]) inf.push_back({bi.joint, bi.weight * t});
            }
            bool merged = false;
            for (auto& x : inf)
                if (x.joint == uint16_t(newIndex[size_t(cHead)])) { x.weight += 1.0f - t; merged = true; }
            if (!merged && t < 1.0f) inf.push_back({uint16_t(newIndex[size_t(cHead)]), 1.0f - t});
            m.skin[i] = std::move(inf);
        }

        // expression shapes -> sparse morph targets (ICT cm -> world m, scaled with the head). The mouth interior follows the jaw
        // shapes of the MHR head, whose jaw drops ~1.4x as far as ICT's (measured on jawOpen: lower lip 2.94 cm, lower teeth 2.11 cm):
        // unscaled, the lower teeth stayed behind the lower lip and only the upper teeth showed.
        const bool mouthInterior = p.nativeHead && (std::strcmp(g.mesh, "head_teeth") == 0 || std::strcmp(g.mesh, "head_mouth") == 0);
        for (int e = 0; e < a.ictExpressions; ++e) {
            const QString& shapeName = e < a.expressionNames.size() ? a.expressionNames[e] : QString();
            const bool jawShape = shapeName.startsWith(QLatin1String("jaw"));
            const float follow = (mouthInterior && jawShape) ? jawFollow : 1.0f;
            // the interior is scaled as a whole (see kMouthScale), its motion included
            Dna::BlendShapeTarget bt;
            bt.channel = e;
            const float* d = a.ictExpression.data() + size_t(e) * a.ictNeutral.size();
            for (size_t i = 0; i < pc; ++i) {
                const float* dv = d + size_t(globalOf[i]) * 3;
                if (std::fabs(dv[0]) + std::fabs(dv[1]) + std::fabs(dv[2]) < 1e-3f) continue;   // < 10 micrometres
                bt.vertexIndices.push_back(uint32_t(i));
                for (int k = 0; k < 3; ++k) bt.deltas.push_back(dv[k] * s * kCmToM * follow * (mouthInterior ? mouthScale[size_t(k)] : 1.0f));
            }
            if (!bt.vertexIndices.empty()) m.blendShapeTargets.push_back(std::move(bt));
        }
        if (p.nativeHead && std::strcmp(g.mesh, "head_mouth") == 0 && arkit->size() == size_t(a.ictExpressions) * size_t(V) * 3)
            rep.mouthBridgeTriangles = bridgeMouthToLips(m, body, mouthFaces, V, *arkit, a.ictExpressions,
                                                         int(a.expressionNames.indexOf(QStringLiteral("jawOpen"))));
        rep.headVertices += int(pc);
        rep.headTriangles += int(m.faces.size());
        rep.meshNames << m.name;
        rig.meshes.push_back(std::move(m));
    }
    if (eyeObj) {
        Dna::Mesh m = buildEyeMesh(*eyeObj, eyeSeat, uint16_t(newIndex[size_t(cHead)]), a.expressionNames, custom ? -1 : int(a.expressionNames.size()));
        if (!custom) pupilChannels = true;
        rep.headVertices += int(m.positions.size() / 3);
        rep.headTriangles += int(m.faces.size());
        rep.meshNames << m.name;
        rig.meshes.push_back(std::move(m));
    }
    if (wantEyes && p.eyelashes && a.mhrEyeDrop.size() * 3 == a.mhrFaces.size()) {
        const LashMesh lm = buildLashes(body.positions, a.mhrFaces, a.mhrEyeDrop, lashEyesOf(eyeSeat));
        if (!lm.indices.empty()) {
            Dna::Mesh m = lashDnaMesh(lm, body);
            if (arkit->size() == size_t(a.ictExpressions) * size_t(V) * 3) addLashTargets(m, lm, *arkit, a.ictExpressions, V, eyeSeat, lidChannels.blink, bodyArkitScale);
            rep.headVertices += int(m.positions.size() / 3);
            rep.headTriangles += int(m.faces.size());
            rep.meshNames << m.name;
            rep.lashTexturePng = bakeLashTexturePng(p.lash);
            rig.meshes.push_back(std::move(m));
        }
    }
    // Garments and hair are fitted to the outward skin only: the reversed copies (the seam's back, the mouth corners, the head
    // lining) cancel the normals they are summed with, so clothes cut wrongly and hair roots / collisions point straight up.
    Dna::Mesh outward = body;
    outward.faces.resize(std::min(outward.faces.size(), outwardFaces));
    addClothes(p, outward, rig, rep);
    if (!p.nativeHead && !p.hairStyle.isEmpty())
        rep.warnings << QStringLiteral("Hairstyle '%1' ignored: hair needs the native head.").arg(p.hairStyle);
    if (p.nativeHead && !p.hairStyle.isEmpty())   // the scalp is painted into the skin wherever the hair grows
        rep.scalp = Hair::scalpWeights(outward.positions, headMaskOf(outward, rig), p.hairStyle.startsWith(QLatin1String("proc:")) ? Hair::effectiveHairlineOffset(p.hairProcedural) : 0.0f);
    if (p.nativeHead && !p.hairStyle.isEmpty() && addHairStudioHair(p, outward, rig, rep)) {
        // handled by the Hair Studio (procedural / library)
    } else if (p.nativeHead && !p.hairStyle.isEmpty()) {
        if (const HairStyle* hair = a.hairStyle(p.hairStyle)) {
            Dna::Mesh m = buildHairMesh(*hair, outward);
            rep.headVertices += int(m.positions.size() / 3);
            rep.headTriangles += int(m.faces.size());
            rep.meshNames << m.name;
            rep.hairStyle = hair->name;
            rep.hairTexturePng = tintHairTexturePng(hair->texturePng, p.hairColour);
            if (rep.hairTexturePng.isEmpty()) rep.hairTexturePng = hair->texturePng;
            rig.meshes.push_back(std::move(m));
        } else {
            rep.warnings << QStringLiteral("Unknown hairstyle '%1'").arg(p.hairStyle);
        }
    }
    if (rep.hairStyle.isEmpty()) rep.scalp.clear();   // no hair mesh was added (a missing or damaged style): do not paint roots on a bald head
    if (p.nativeHead && !a.mhrArkit.empty() && a.mhrArkit.size() == size_t(a.ictExpressions) * size_t(V) * 3) {
        for (int e = 0; e < a.ictExpressions; ++e) {
            Dna::BlendShapeTarget bt;
            bt.channel = e;
            const float* d = arkit->data() + size_t(e) * size_t(V) * 3;
            for (int v = 0; v < V; ++v) {
                const float* dv = d + size_t(v) * 3;
                if (std::fabs(dv[0]) + std::fabs(dv[1]) + std::fabs(dv[2]) < 2e-3f) continue;
                bt.vertexIndices.push_back(uint32_t(v));
                for (int k = 0; k < 3; ++k) bt.deltas.push_back(dv[k] * kCmToM * bodyArkitScale);
            }
            if (!bt.vertexIndices.empty()) body.blendShapeTargets.push_back(std::move(bt));
        }
    } else if (p.nativeHead) {
        rep.warnings << QStringLiteral("This asset bundle has no MHR expression data (arkit_delta); rebuild the bundles with scripts/build-character-assets.py.");
    }
    rep.meshNames.prepend(body.name);
    rig.meshes.insert(rig.meshes.begin(), std::move(body));
    rig.blendShapeChannels = a.expressionNames;
    if (pupilChannels) rig.blendShapeChannels << QStringLiteral("pupilDilate") << QStringLiteral("pupilConstrict");
    // Every part carries every channel. glTF puts all the parts of a node into ONE mesh whose primitives must share the same morph
    // targets in the same order (and takes the target names from the first primitive, which is the body): a part that skipped a
    // channel it does not deform would scramble the targets or lose the names on export. A channel a part does not move gets a
    // single zero delta.
    for (auto& m : rig.meshes) {
        std::vector<char> has(size_t(std::max(0, int(rig.blendShapeChannels.size()))), 0);
        for (const auto& bt : m.blendShapeTargets)
            if (bt.channel >= 0 && size_t(bt.channel) < has.size()) has[size_t(bt.channel)] = 1;
        for (size_t e = 0; e < has.size(); ++e) {
            if (has[e]) continue;
            Dna::BlendShapeTarget bt;
            bt.channel = int(e);
            bt.vertexIndices = {m.layouts.empty() ? 0u : m.layouts.front().position};   // a position the mesh really uses
            bt.deltas = {0.0f, 0.0f, 0.0f};
            m.blendShapeTargets.push_back(std::move(bt));
        }
        std::sort(m.blendShapeTargets.begin(), m.blendShapeTargets.end(),
                  [](const auto& x, const auto& y) { return x.channel < y.channel; });
    }
    rep.morphTargets = a.ictExpressions;
    if (rig.meshes.size() < 2) rep.warnings << QStringLiteral("The head produced no geometry.");

    rep.lips = lipFrameOf(a, rig.meshes.front(), p.facePlusZ);
    rep.brows = browFrameOf(a, rig.meshes.front(), p.facePlusZ);
    rep.nipples = nippleFrameOf(a, rig.meshes.front(), p.facePlusZ);
    if (p.bodyHair > 0.0f) rep.bodyHair = bodyHairMapOf(rig);
    if (!p.facePlusZ) Dna::yawRig(rig, 3.14159265358979323846);
    return rig;
}

}  // namespace CharacterGen
