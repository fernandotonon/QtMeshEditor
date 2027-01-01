#include "MpfbBody.h"
#include "HairTint.h"
#include <QBuffer>
#include <QColor>
#include <QImage>

#include "CharacterAssets.h"

#include <QDir>
#include <QMap>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>
#include <array>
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

// ---- eyebrows painted into the skin ------------------------------------------------------------------------------------------------
// A brow card floating over the face reads as a decal. Instead the card is PROJECTED onto the body (closest surface point of every
// card vertex -> the body's UV) and its texture is rasterised into the skin texture there, like a painted brow.

struct BodyTri { float p[3][3]; float uv[3][2]; };

void closestOnTriangle(const float* P, const float a[3], const float b[3], const float c[3], float& wa, float& wb, float& wc)
{
    // Ericson, Real-Time Collision Detection 5.1.5, returning barycentric weights
    auto sub = [](const float* x, const float* y, float* o) { for (int i = 0; i < 3; ++i) o[i] = x[i] - y[i]; };
    auto dot = [](const float* x, const float* y) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
    float ab[3], ac[3], ap[3];
    sub(b, a, ab); sub(c, a, ac); sub(P, a, ap);
    const float d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) { wa = 1; wb = 0; wc = 0; return; }
    float bp[3]; sub(P, b, bp);
    const float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) { wa = 0; wb = 1; wc = 0; return; }
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) { const float v = d1 / (d1 - d3); wa = 1 - v; wb = v; wc = 0; return; }
    float cp[3]; sub(P, c, cp);
    const float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) { wa = 0; wb = 0; wc = 1; return; }
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) { const float w = d2 / (d2 - d6); wa = 1 - w; wb = 0; wc = w; return; }
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) { const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6)); wa = 0; wb = 1 - w; wc = w; return; }
    const float den = 1.0f / (va + vb + vc);
    wb = vb * den; wc = vc * den; wa = 1 - wb - wc;
}

QByteArray paintBrowsIntoSkin(const QByteArray& skinPng, const QByteArray& browPng, const std::vector<float>& card, const Mhclo::ObjMesh& obj, const Dna::Mesh& body)
{
    QImage skin, brow;
    if (!skin.loadFromData(skinPng) || !brow.loadFromData(browPng) || card.empty() || body.uvs.empty()) return skinPng;
    skin = skin.convertToFormat(QImage::Format_RGBA8888);
    brow = brow.convertToFormat(QImage::Format_RGBA8888);
    if (skin.width() < 2048) skin = skin.scaled(2048, 2048, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);   // brow strands are finer than 1024 texels
    const int W = skin.width(), H = skin.height();

    // body triangles near the card
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    for (size_t i = 0; i + 2 < card.size(); i += 3)
        for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], card[i + size_t(k)]); hi[k] = std::max(hi[k], card[i + size_t(k)]); }
    constexpr float kMargin = 0.03f;
    std::vector<BodyTri> tris;
    for (const auto& f : body.faces)
        for (size_t k = 1; k + 1 < f.size(); ++k) {
            const uint32_t ix[3] = {f[0], f[k], f[k + 1]};
            BodyTri t;
            bool near = false;
            for (int c = 0; c < 3; ++c) {
                const auto& L = body.layouts[ix[c]];
                for (int i = 0; i < 3; ++i) t.p[c][i] = body.positions[size_t(L.position) * 3 + size_t(i)];
                t.uv[c][0] = body.uvs[size_t(L.uv) * 2]; t.uv[c][1] = body.uvs[size_t(L.uv) * 2 + 1];
                bool in = true;
                for (int i = 0; i < 3; ++i) in = in && t.p[c][i] > lo[i] - kMargin && t.p[c][i] < hi[i] + kMargin;
                near = near || in;
            }
            if (near) tris.push_back(t);
        }
    if (tris.empty()) return skinPng;

    // card vertex -> body uv
    const size_t NV = card.size() / 3;
    std::vector<std::array<float, 2>> su(NV, {0.0f, 0.0f});
    for (size_t v = 0; v < NV; ++v) {
        float best = 1e30f;
        for (const BodyTri& t : tris) {
            float wa, wb, wc;
            closestOnTriangle(&card[v * 3], t.p[0], t.p[1], t.p[2], wa, wb, wc);
            float q[3], d = 0;
            for (int i = 0; i < 3; ++i) { q[i] = wa * t.p[0][i] + wb * t.p[1][i] + wc * t.p[2][i] - card[v * 3 + size_t(i)]; d += q[i] * q[i]; }
            if (d < best) { best = d; su[v] = {wa * t.uv[0][0] + wb * t.uv[1][0] + wc * t.uv[2][0], wa * t.uv[0][1] + wb * t.uv[1][1] + wc * t.uv[2][1]}; }
        }
    }

    // rasterise the card's texture at the projected uvs into a coverage layer (the max alpha wins: front and back cards overlap)
    std::vector<float> layer(size_t(W) * size_t(H) * 4, 0.0f);
    auto sample = [&](float u, float v, float out[4]) {
        const float fx = u * float(brow.width()) - 0.5f, fy = (1.0f - v) * float(brow.height()) - 0.5f;
        const int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
        const float tx = fx - float(x0), ty = fy - float(y0);
        for (int c = 0; c < 4; ++c) out[c] = 0;
        for (int j = 0; j < 2; ++j)
            for (int i = 0; i < 2; ++i) {
                const int x = std::clamp(x0 + i, 0, brow.width() - 1), y = std::clamp(y0 + j, 0, brow.height() - 1);
                const float w = (i ? tx : 1 - tx) * (j ? ty : 1 - ty);
                const uchar* px = brow.constScanLine(y) + x * 4;
                for (int c = 0; c < 4; ++c) out[c] += w * float(px[c]);
            }
    };
    size_t cc = 0;
    for (int fs : obj.faceSize) {
        const size_t base = cc;
        cc += size_t(fs);
        for (int k = 1; k + 1 < fs; ++k) {
            const size_t c3[3] = {base, base + size_t(k), base + size_t(k) + 1};
            float sx[3], sy[3], cu[3][2];
            bool ok = true;
            for (int c = 0; c < 3; ++c) {
                const int vi = obj.faceVertex[c3[c]], ui = obj.faceUv[c3[c]];
                if (vi < 0 || size_t(vi) >= NV || ui < 0) { ok = false; break; }
                sx[c] = su[size_t(vi)][0] * float(W);
                sy[c] = (1.0f - su[size_t(vi)][1]) * float(H);
                cu[c][0] = obj.texcoords[size_t(ui) * 2]; cu[c][1] = obj.texcoords[size_t(ui) * 2 + 1];
            }
            if (!ok) continue;
            const float den = (sy[1] - sy[2]) * (sx[0] - sx[2]) + (sx[2] - sx[1]) * (sy[0] - sy[2]);
            if (std::fabs(den) < 1e-6f) continue;
            const int x0 = std::max(0, int(std::floor(std::min({sx[0], sx[1], sx[2]})))), x1 = std::min(W - 1, int(std::ceil(std::max({sx[0], sx[1], sx[2]}))));
            const int y0 = std::max(0, int(std::floor(std::min({sy[0], sy[1], sy[2]})))), y1 = std::min(H - 1, int(std::ceil(std::max({sy[0], sy[1], sy[2]}))));
            if (x1 - x0 > W / 4 || y1 - y0 > H / 4) continue;   // a triangle stretched across a uv seam
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x) {
                    const float px = float(x) + 0.5f, py = float(y) + 0.5f;
                    const float l0 = ((sy[1] - sy[2]) * (px - sx[2]) + (sx[2] - sx[1]) * (py - sy[2])) / den;
                    const float l1 = ((sy[2] - sy[0]) * (px - sx[2]) + (sx[0] - sx[2]) * (py - sy[2])) / den;
                    const float l2 = 1 - l0 - l1;
                    if (l0 < -0.01f || l1 < -0.01f || l2 < -0.01f) continue;
                    float rgba[4];
                    sample(l0 * cu[0][0] + l1 * cu[1][0] + l2 * cu[2][0], l0 * cu[0][1] + l1 * cu[1][1] + l2 * cu[2][1], rgba);
                    float* dst = &layer[(size_t(y) * size_t(W) + size_t(x)) * 4];
                    if (rgba[3] > dst[3]) for (int c = 0; c < 4; ++c) dst[c] = rgba[c];
                }
        }
    }
    for (int y = 0; y < H; ++y) {
        uchar* row = skin.scanLine(y);
        for (int x = 0; x < W; ++x) {
            const float* l = &layer[(size_t(y) * size_t(W) + size_t(x)) * 4];
            const float a = std::min(1.0f, l[3] / 255.0f * 1.8f);
            if (a <= 0) continue;
            for (int c = 0; c < 3; ++c) row[x * 4 + c] = uchar(std::clamp(float(row[x * 4 + c]) * (1 - a) + l[c] * a, 0.0f, 255.0f));
        }
    }
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    return skin.save(&buf, "PNG") ? out : skinPng;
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
    const float sum = race[0] + race[1] + race[2];
    if (sum <= 1e-4f) race = {1.0f / 3.0f, 1.0f / 3.0f, 1.0f / 3.0f};
    else for (float& r : race) r /= sum;   // weights are relative: 1,1,1 means the equal mix, not three times the deformation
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
    for (size_t i = 0; i < out.groupStart.size(); ++i)
        if (out.groupStart[i] < 0 || (i && out.groupStart[i] < out.groupStart[i - 1])) { fail(error, QStringLiteral("Bad MPFB bundle: vertex group offsets.")); return false; }
    for (size_t i = 0; i + 1 < out.groupRanges.size(); i += 2)
        if (out.groupRanges[i] < 0 || out.groupRanges[i + 1] < out.groupRanges[i] || out.groupRanges[i + 1] >= nv) { fail(error, QStringLiteral("Bad MPFB bundle: a vertex group range is out of bounds.")); return false; }
    out.targetNames = QString::fromUtf8(b.readBytes(QStringLiteral("targets.names"), &e)).split(QLatin1Char('\n'));
    out.targetStart = b.readInt(QStringLiteral("targets.start"), &e);
    out.targetIndex = b.readInt(QStringLiteral("targets.index"), &e);
    out.targetDelta = b.readFloat(QStringLiteral("targets.delta"), &e);
    if (out.targetStart.size() != size_t(out.targetNames.size()) + 1 || size_t(out.targetStart.back()) != out.targetIndex.size()
        || out.targetDelta.size() != out.targetIndex.size() * 3) {
        fail(error, QStringLiteral("Bad MPFB bundle: targets.")); return false;
    }
    for (size_t i = 0; i < out.targetStart.size(); ++i)
        if (out.targetStart[i] < 0 || (i && out.targetStart[i] < out.targetStart[i - 1])) { fail(error, QStringLiteral("Bad MPFB bundle: target offsets.")); return false; }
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

namespace {

/// The eye texture has a fully transparent patch that the cornea shell in front of the iris samples. Exporters do not carry an alpha
/// test, so the shell would render as an opaque black cap: drop the faces whose texels are transparent instead.
void dropTransparentFaces(Dna::Mesh& m, const QByteArray& png)
{
    QImage img;
    if (m.layouts.empty() || !img.loadFromData(png)) return;
    img = img.convertToFormat(QImage::Format_RGBA8888);
    std::vector<std::vector<uint32_t>> kept;
    for (const auto& face : m.faces) {
        double u = 0, v = 0;
        for (uint32_t c : face) {
            const uint32_t t = m.layouts[c].uv;
            u += m.uvs[size_t(t) * 2];
            v += m.uvs[size_t(t) * 2 + 1];
        }
        u /= double(face.size());
        v /= double(face.size());
        const int x = std::clamp(int(u * img.width()), 0, img.width() - 1), y = std::clamp(int((1.0 - v) * img.height()), 0, img.height() - 1);
        if (qAlpha(img.pixel(x, y)) >= 128) kept.push_back(face);
    }
    if (!kept.empty()) m.faces = std::move(kept);
}

/// Scale the skin texture's channels so its mean colour (over the opaque texels) becomes `target`; detail is kept.
QByteArray tintSkinPng(const QByteArray& png, const std::array<float, 3>& target)
{
    QImage img;
    if (!img.loadFromData(png)) return png;
    img = img.convertToFormat(QImage::Format_RGBA8888);
    double sum[3] = {0, 0, 0};
    qint64 n = 0;
    for (int y = 0; y < img.height(); ++y) {
        const uchar* row = img.constScanLine(y);
        for (int x = 0; x < img.width(); ++x) {
            if (row[x * 4 + 3] < 128) continue;
            for (int c = 0; c < 3; ++c) sum[c] += row[x * 4 + c];
            ++n;
        }
    }
    if (n == 0) return png;
    float gain[3];
    for (int c = 0; c < 3; ++c) gain[c] = std::clamp(float(target[size_t(c)] * 255.0 / std::max(1.0, sum[c] / double(n))), 0.2f, 4.0f);
    for (int y = 0; y < img.height(); ++y) {
        uchar* row = img.scanLine(y);
        for (int x = 0; x < img.width(); ++x)
            for (int c = 0; c < 3; ++c) row[x * 4 + c] = uchar(std::min(255.0f, row[x * 4 + c] * gain[c]));
    }
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return out;
}

}  // namespace

Dna::Rig buildRig(const Data& d, const Params& p, BuildReport* report, QString* error, const AssetPack* pack)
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

    // ---- skin weights of EVERY base vertex (assets are bound to helper vertices too): the strongest four, renormalised ---------
    const size_t NV = d.basePositions.size() / 3;
    std::vector<std::vector<Dna::SkinInfluence>> skinAll(NV);
    for (const QString& bn : d.weights.keys()) {
        const auto bi = index.find(bn);
        if (bi == index.end()) continue;
        for (const QJsonValue& e : d.weights.value(bn).toArray()) {
            const QJsonArray pr = e.toArray();
            const int v = pr.at(0).toInt(-1);
            if (v < 0 || size_t(v) >= NV || pr.at(1).toDouble() <= 0.0) continue;
            skinAll[size_t(v)].push_back({uint16_t(bi->second), float(pr.at(1).toDouble())});
        }
    }
    auto normalise = [](std::vector<Dna::SkinInfluence>& row) {
        std::sort(row.begin(), row.end(), [](const Dna::SkinInfluence& a, const Dna::SkinInfluence& b) { return a.weight > b.weight; });
        if (row.size() > 4) row.resize(4);
        float sum = 0.0f;
        for (const auto& s : row) sum += s.weight;
        if (sum <= 0.0f) { row = {{0, 1.0f}}; return; }
        for (auto& s : row) s.weight /= sum;
    };
    int unweighted = 0;
    for (size_t v = 0; v < size_t(d.bodyVertices); ++v) if (skinAll[v].empty()) ++unweighted;
    for (auto& row : skinAll) { if (row.empty()) row.push_back({0, 1.0f}); normalise(row); }
    if (unweighted) rep.warnings << QStringLiteral("%1 body vertices have no skin weights (bound to the root).").arg(unweighted);

    // ---- ARKit face units: per-base-vertex displacement fields (decimetres) ------------------------------------------------------
    std::vector<QString> channels;
    std::vector<std::vector<float>> fields;   // [channel][NV*3]
    if (p.expressions) {
        for (int t = 0; t < d.targetNames.size(); ++t) {
            if (!d.targetNames[t].startsWith(QLatin1String("faceunits/"))) continue;
            std::vector<float> f(NV * 3, 0.0f);
            for (int k = d.targetStart[size_t(t)]; k < d.targetStart[size_t(t) + 1]; ++k)
                for (size_t i = 0; i < 3; ++i) f[size_t(d.targetIndex[size_t(k)]) * 3 + i] = d.targetDelta[size_t(k) * 3 + i];
            channels.push_back(d.targetNames[t].mid(10));
            fields.push_back(std::move(f));
        }
        for (const QString& c : channels) rig.blendShapeChannels << c;
        rep.morphTargets = int(channels.size());
    }
    auto addTargets = [&](Dna::Mesh& m, const std::vector<std::vector<float>>& perChannelDeltaDm, const std::vector<uint32_t>& positionOfEntry) {
        for (size_t c = 0; c < perChannelDeltaDm.size(); ++c) {
            Dna::BlendShapeTarget bt;
            bt.channel = int(c);
            const std::vector<float>& dd = perChannelDeltaDm[c];
            for (size_t e = 0; e < positionOfEntry.size(); ++e) {
                const float x = dd[e * 3], y = dd[e * 3 + 1], z = dd[e * 3 + 2];
                if (std::fabs(x) + std::fabs(y) + std::fabs(z) < 1e-6f) continue;
                bt.vertexIndices.push_back(positionOfEntry[e]);
                bt.deltas.push_back(x * kDmToM); bt.deltas.push_back(y * kDmToM); bt.deltas.push_back(z * kDmToM);
            }
            if (bt.vertexIndices.empty()) { bt.vertexIndices = {positionOfEntry.empty() ? 0u : positionOfEntry.front()}; bt.deltas = {0.0f, 0.0f, 0.0f}; }
            m.blendShapeTargets.push_back(std::move(bt));
        }
    };

    // ---- body mesh -----------------------------------------------------------------------------------------------------------
    std::vector<int32_t> deleted;
    std::vector<std::pair<Mhclo::Asset, Mhclo::ObjMesh>> loaded;   // fitted assets, in build order
    std::vector<QString> loadedNames, loadedKinds;
    auto loadAsset = [&](const QString& kind, const QString& name, const QString& meshName) {
        if (!pack || name.isEmpty() || name == QLatin1String("none")) return;
        if (!pack->index.value(kind).toObject().contains(name)) { rep.warnings << QStringLiteral("There is no %1 '%2' in the asset pack.").arg(kind, name); return; }
        Mhclo::Asset a; Mhclo::ObjMesh o; QString e;
        const QString mh = pack->fileWithSuffix(kind, name, QStringLiteral(".mhclo")), ob = pack->fileWithSuffix(kind, name, QStringLiteral(".obj"));
        if (!Mhclo::parse(pack->file(kind, name, mh), a, &e) || !Mhclo::parseObj(pack->file(kind, name, ob), o, &e)
            || o.positions.size() / 3 != a.verts.size()) {
            rep.warnings << QStringLiteral("The %1 '%2' is unusable: %3").arg(kind, name, e.isEmpty() ? QStringLiteral("vertex counts differ") : e);
            return;
        }
        deleted.insert(deleted.end(), a.deleteVerts.begin(), a.deleteVerts.end());
        loaded.emplace_back(std::move(a), std::move(o));
        loadedNames.push_back(meshName);
        loadedKinds.push_back(kind);
    };
    if (pack) {
        loadAsset(QStringLiteral("eyes"), QStringLiteral("high-poly"), QStringLiteral("eyes"));
        loadAsset(QStringLiteral("teeth"), p.teeth, QStringLiteral("teeth"));
        loadAsset(QStringLiteral("tongue"), p.tongue, QStringLiteral("tongue"));
        loadAsset(QStringLiteral("eyelashes"), p.eyelashes, QStringLiteral("eyelashes"));
        loadAsset(QStringLiteral("eyebrows"), p.eyebrows, QStringLiteral("eyebrows"));
        loadAsset(QStringLiteral("hair"), p.hair, QStringLiteral("hair"));
        for (const QString& c : p.clothes) loadAsset(QStringLiteral("clothes"), c, QStringLiteral("cloth_") + c);
    }
    std::vector<char> isDeleted(NV, 0);
    for (int32_t v : deleted) if (v >= 0 && size_t(v) < NV) isDeleted[size_t(v)] = 1;

    Dna::Mesh m;
    m.name = QStringLiteral("body");
    const int V = d.bodyVertices;
    m.positions.resize(size_t(V) * 3);
    for (size_t i = 0; i < m.positions.size(); ++i) m.positions[i] = shaped[i] * kDmToM;
    m.uvs = d.texcoords;
    std::map<std::pair<int, int>, uint32_t> layoutOf;
    size_t c = 0;
    for (int s : d.faceSize) {
        bool hidden = false;
        for (int k = 0; k < s; ++k) if (isDeleted[size_t(d.faceVertex[c + size_t(k)])]) hidden = true;
        if (hidden) { c += size_t(s); continue; }   // under clothing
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
    m.skin.assign(skinAll.begin(), skinAll.begin() + V);
    {
        std::vector<std::vector<float>> bodyFields;
        std::vector<uint32_t> pos(static_cast<size_t>(V));
        for (int v = 0; v < V; ++v) pos[size_t(v)] = uint32_t(v);
        for (const auto& f : fields) bodyFields.emplace_back(f.begin(), f.begin() + long(V) * 3);
        addTargets(m, bodyFields, pos);
    }
    rep.bodyVertices = V;
    float lo = 1e9f, hi = -1e9f;
    for (size_t i = 1; i < m.positions.size(); i += 3) { lo = std::min(lo, m.positions[i]); hi = std::max(hi, m.positions[i]); }
    rep.heightMetres = hi - lo;
    rep.meshNames << m.name;
    rig.meshes.push_back(std::move(m));

    // body skin texture
    if (pack) {
        QString skin = p.skinName == QLatin1String("auto") ? autoSkinName(p.macros) : p.skinName;
        if (!skin.isEmpty() && skin != QLatin1String("none")) {
            const QByteArray png = pack->file(QStringLiteral("skins"), skin, QStringLiteral("diffuse.png"));
            if (png.isEmpty()) rep.warnings << QStringLiteral("There is no skin '%1' in the asset pack.").arg(skin);
            else rep.parts[QStringLiteral("body")] = {p.tintSkin ? tintSkinPng(png, p.skin) : png, false, QStringLiteral("skin")};
        }
    }

    std::vector<float> browCard;
    const Mhclo::ObjMesh* browObj = nullptr;
    // ---- fitted assets ------------------------------------------------------------------------------------------------------------
    for (size_t a = 0; a < loaded.size(); ++a) {
        const Mhclo::Asset& asset = loaded[a].first;
        const Mhclo::ObjMesh& obj = loaded[a].second;
        const QString& kind = loadedKinds[a];
        const std::vector<float> fitted = Mhclo::fit(asset, shaped);
        if (fitted.empty()) { rep.warnings << QStringLiteral("The %1 does not fit the base mesh.").arg(loadedNames[a]); continue; }
        Dna::Mesh am;
        am.name = loadedNames[a];
        am.positions.resize(fitted.size());
        for (size_t i = 0; i < fitted.size(); ++i) am.positions[i] = fitted[i] * kDmToM;
        if (kind == QLatin1String("eyebrows")) {
            // painted into the skin after the loop (a floating card looked like a decal); the card is raised first: MakeHuman's
            // brows sit right on the lids, a natural brow is higher
            constexpr float kBrowRaise = 0.006f;   // metres
            browCard.resize(fitted.size());
            for (size_t i = 0; i < fitted.size(); ++i) browCard[i] = fitted[i] * kDmToM + ((i % 3 == 1) ? kBrowRaise : 0.0f);
            browObj = &obj;
            continue;
        }
        am.uvs = obj.texcoords;
        std::map<std::pair<int, int>, uint32_t> lay;
        size_t cc = 0;
        for (int s : obj.faceSize) {
            std::vector<uint32_t> face;
            for (int k = 0; k < s; ++k, ++cc) {
                const std::pair<int, int> key{obj.faceVertex[cc], obj.faceUv[cc] < 0 ? 0 : obj.faceUv[cc]};
                auto it = lay.find(key);
                if (it == lay.end()) {
                    it = lay.emplace(key, uint32_t(am.layouts.size())).first;
                    am.layouts.push_back({uint32_t(key.first), uint32_t(key.second), uint32_t(key.first)});
                }
                face.push_back(it->second);
            }
            am.faces.push_back(std::move(face));
        }
        if (am.uvs.empty()) am.uvs = {0.0f, 0.0f};
        am.normals = positionNormals(am.positions, am.faces, am.layouts);
        am.skin.resize(asset.verts.size());
        for (size_t k = 0; k < asset.verts.size(); ++k) {
            std::map<uint16_t, float> acc;
            for (int cidx = 0; cidx < asset.verts[k].count; ++cidx)
                for (const auto& si : skinAll[size_t(asset.verts[k].v[size_t(cidx)])]) acc[si.joint] += si.weight * asset.verts[k].w[size_t(cidx)];
            std::vector<Dna::SkinInfluence> row;
            for (const auto& kv : acc) row.push_back({kv.first, kv.second});
            if (row.empty()) row.push_back({0, 1.0f});
            normalise(row);
            am.skin[k] = std::move(row);
        }
        std::vector<std::vector<float>> deltas;
        for (const auto& f : fields) deltas.push_back(Mhclo::fitDelta(asset, f));
        std::vector<uint32_t> pos(asset.verts.size());
        for (size_t v = 0; v < pos.size(); ++v) pos[v] = uint32_t(v);
        addTargets(am, deltas, pos);
        // the texture: iris / diffuse of the asset
        PartInfo info;
        info.kind = kind == QLatin1String("eyes") ? QStringLiteral("eye") : kind == QLatin1String("eyebrows") ? QStringLiteral("eyebrow")
                  : kind == QLatin1String("eyelashes") ? QStringLiteral("eyelash") : kind == QLatin1String("clothes") ? QStringLiteral("cloth") : kind;
        // the eye texture has a fully transparent patch: the cornea shell in front of the iris must not be drawn
        info.alphaTested = kind == QLatin1String("eyes") || kind == QLatin1String("hair") || kind == QLatin1String("eyebrows") || kind == QLatin1String("eyelashes");
        const QString assetName = kind == QLatin1String("eyes") ? QStringLiteral("high-poly") : kind == QLatin1String("teeth") ? p.teeth : kind == QLatin1String("tongue") ? p.tongue
                                : kind == QLatin1String("eyelashes") ? p.eyelashes : kind == QLatin1String("eyebrows") ? p.eyebrows : kind == QLatin1String("hair") ? p.hair
                                : loadedNames[a].mid(6);
        if (kind == QLatin1String("eyes")) info.png = pack->file(kind, assetName, QStringLiteral("materials/%1_eye.png").arg(p.eyeColour));
        else info.png = pack->file(kind, assetName, pack->fileWithSuffix(kind, assetName, QStringLiteral(".png")));
        if (p.tintHair && !info.png.isEmpty() && (kind == QLatin1String("hair") || kind == QLatin1String("eyelashes"))) {
            const float k = kind == QLatin1String("hair") ? 1.0f : 0.5f;   // lashes: a darker shade of the hair colour
            const QByteArray tinted = tintHairTexturePng(info.png, {p.hairColour[0] * k, p.hairColour[1] * k, p.hairColour[2] * k});
            if (!tinted.isEmpty()) info.png = tinted;
        }
        if (kind == QLatin1String("eyes")) dropTransparentFaces(am, info.png);
        rep.parts[am.name] = info;
        rep.meshNames << am.name;
        rig.meshes.push_back(std::move(am));
    }
    if (browObj && pack && rep.parts.contains(QStringLiteral("body"))) {
        QByteArray brow = pack->file(QStringLiteral("eyebrows"), p.eyebrows, pack->fileWithSuffix(QStringLiteral("eyebrows"), p.eyebrows, QStringLiteral(".png")));
        if (p.tintHair && !brow.isEmpty()) {
            const QByteArray tinted = tintHairTexturePng(brow, {p.hairColour[0] * 0.75f, p.hairColour[1] * 0.75f, p.hairColour[2] * 0.75f});
            if (!tinted.isEmpty()) brow = tinted;
        }
        if (!brow.isEmpty()) rep.parts[QStringLiteral("body")].png = paintBrowsIntoSkin(rep.parts[QStringLiteral("body")].png, brow, browCard, *browObj, rig.meshes.front());
    }
    if (!p.facePlusZ) Dna::yawRig(rig, 3.14159265358979323846);
    return rig;
}

QByteArray AssetPack::file(const QString& kind, const QString& name, const QString& fileName) const
{
    return files.value(QStringLiteral("f/%1/%2/%3").arg(kind, name, fileName));
}

QString AssetPack::fileWithSuffix(const QString& kind, const QString& name, const QString& suffix) const
{
    const QJsonArray list = index.value(kind).toObject().value(name).toArray();
    for (const QJsonValue& v : list) if (v.toString().endsWith(suffix, Qt::CaseInsensitive) && !v.toString().contains(QLatin1Char('/'))) return v.toString();
    return QString();
}

bool loadAssetPack(const QmcBundle& b, AssetPack& out, QString* error)
{
    out = AssetPack();
    QString e;
    const QByteArray idx = b.readBytes(QStringLiteral("index"), &e);
    const QJsonDocument doc = QJsonDocument::fromJson(idx);
    if (!doc.isObject()) { fail(error, QStringLiteral("Bad MPFB asset bundle: index. %1").arg(e)); return false; }
    out.index = doc.object();
    for (const QString& kind : out.index.keys()) {
        const QJsonObject names = out.index.value(kind).toObject();
        for (const QString& name : names.keys())
            for (const QJsonValue& f : names.value(name).toArray()) {
                const QString key = QStringLiteral("f/%1/%2/%3").arg(kind, name, f.toString());
                const QByteArray bytes = b.readBytes(key, &e);
                if (bytes.isEmpty()) { fail(error, QStringLiteral("Bad MPFB asset bundle: %1 is missing.").arg(key)); out = AssetPack(); return false; }
                out.files.insert(key, bytes);
            }
    }
    return true;
}

bool loadAssetPackFromFile(const QString& path, AssetPack& out, QString* error)
{
    QmcBundle b;
    QString e;
    if (!b.open(path, &e)) { fail(error, e); return false; }
    return loadAssetPack(b, out, error);
}

QString assetPackPath()
{
    const QString env = qEnvironmentVariable("QTMESH_MPFB_ASSETS");
    if (!env.isEmpty()) return env;
    return QDir(CharacterAssets::dir()).filePath(QStringLiteral("mpfb_assets.qmcb"));
}

QString autoSkinName(const Macros& m)
{
    const QString age = m.age < 0.62f ? QStringLiteral("young") : m.age < 0.88f ? QStringLiteral("middleage") : QStringLiteral("old");
    static const char* kRace[3] = {"asian", "caucasian", "african"};
    const size_t r = size_t(std::max_element(m.race.begin(), m.race.end()) - m.race.begin());
    return QStringLiteral("%1_%2_%3").arg(age, QLatin1String(kRace[r]), m.gender < 0.5f ? QStringLiteral("female") : QStringLiteral("male"));
}


bool parseSkinColour(const QString& text, std::array<float, 3>& rgb)
{
    static const QMap<QString, QString> names = {{"pale", "#f0d2c0"}, {"light", "#e0b494"}, {"tan", "#c68863"}, {"brown", "#8d5a3b"}, {"dark", "#5a3a28"}};
    const QColor c(names.value(text.toLower(), text));
    if (!c.isValid()) return false;
    rgb = {float(c.redF()), float(c.greenF()), float(c.blueF())};
    return true;
}

}  // namespace Mpfb
}  // namespace CharacterGen
