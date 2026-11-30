#include "EnvelopeWeights.h"

#include <QJsonArray>
#include <QJsonObject>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace EnvelopeWeights {
namespace {

struct Vec3 {
    double x = 0, y = 0, z = 0;
    Vec3 operator-(const Vec3& o) const { return { x - o.x, y - o.y, z - o.z }; }
    double dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    double lengthSq() const { return x * x + y * y + z * z; }
    double length() const { return std::sqrt(lengthSq()); }
};

double clamp01(double v)
{
    if (v < 0.0) return 0.0;
    if (v > 1.0) return 1.0;
    return v;
}

double applyFalloff(double u, Falloff falloff)
{
    u = clamp01(u);
    switch (falloff) {
    case Falloff::Linear:
        return u;
    case Falloff::Smooth:
        return u * u * (3.0 - 2.0 * u);
    case Falloff::Bezier: {
        // Cubic Bezier from (0,0) to (1,1) with controls (0.4, 0) and (0.6, 1):
        // solve x(t) = u (monotonic, bisection), then return y(t).
        const double x1 = 0.4, x2 = 0.6, y1 = 0.0, y2 = 1.0;
        const auto bez = [](double a, double b, double t) {
            const double omt = 1.0 - t;
            return 3.0 * omt * omt * t * a + 3.0 * omt * t * t * b + t * t * t;
        };
        double lo = 0.0, hi = 1.0;
        for (int i = 0; i < 40; ++i) {
            const double mid = 0.5 * (lo + hi);
            if (bez(x1, x2, mid) < u) lo = mid; else hi = mid;
        }
        return bez(y1, y2, 0.5 * (lo + hi));
    }
    }
    return u;
}

void pushTopK(VertexWeights& vw, int maxK, int boneIdx, double weight)
{
    if (vw.count < maxK) {
        int i = vw.count;
        while (i > 0 && vw.weights[i - 1] < weight) {
            vw.weights[i] = vw.weights[i - 1];
            vw.boneIndices[i] = vw.boneIndices[i - 1];
            --i;
        }
        vw.weights[i] = weight;
        vw.boneIndices[i] = boneIdx;
        ++vw.count;
        return;
    }
    if (weight <= vw.weights[maxK - 1]) return;
    int i = maxK - 1;
    while (i > 0 && vw.weights[i - 1] < weight) {
        vw.weights[i] = vw.weights[i - 1];
        vw.boneIndices[i] = vw.boneIndices[i - 1];
        --i;
    }
    vw.weights[i] = weight;
    vw.boneIndices[i] = boneIdx;
}

double percentile(std::vector<double>& values, double p)
{
    if (values.empty()) return 0.0;
    std::sort(values.begin(), values.end());
    const double idx = clamp01(p) * static_cast<double>(values.size() - 1);
    const size_t lo = static_cast<size_t>(std::floor(idx));
    const size_t hi = static_cast<size_t>(std::ceil(idx));
    if (lo == hi) return values[lo];
    const double t = idx - static_cast<double>(lo);
    return values[lo] * (1.0 - t) + values[hi] * t;
}

} // namespace

QString falloffId(Falloff f)
{
    switch (f) {
    case Falloff::Linear: return QStringLiteral("linear");
    case Falloff::Smooth: return QStringLiteral("smooth");
    case Falloff::Bezier: return QStringLiteral("bezier");
    }
    return QStringLiteral("smooth");
}

bool falloffFromId(const QString& id, Falloff* out)
{
    if (!out) return false;
    if (id == QLatin1String("linear")) { *out = Falloff::Linear; return true; }
    if (id == QLatin1String("smooth")) { *out = Falloff::Smooth; return true; }
    if (id == QLatin1String("bezier")) { *out = Falloff::Bezier; return true; }
    return false;
}

QStringList falloffIds()
{
    return { QStringLiteral("linear"), QStringLiteral("smooth"), QStringLiteral("bezier") };
}

BoneEnvelope boneOrDefault(const Document& doc, const QString& bone)
{
    return doc.bones.value(bone);
}

double distSqToSegment(double px, double py, double pz,
                       const BoneSegment& seg, double* tOut)
{
    const Vec3 a { seg.headX, seg.headY, seg.headZ };
    const Vec3 b { seg.tailX, seg.tailY, seg.tailZ };
    const Vec3 p { px, py, pz };
    const Vec3 ab = b - a;
    const double abLenSq = ab.lengthSq();
    double t = 0.0;
    if (abLenSq >= 1e-18) {
        const Vec3 ap = p - a;
        t = clamp01(ap.dot(ab) / abLenSq);
    }
    if (tOut) *tOut = t;
    const Vec3 closest { a.x + t * ab.x, a.y + t * ab.y, a.z + t * ab.z };
    return (p - closest).lengthSq();
}

double innerRadiusAt(const BoneEnvelope& env, double t)
{
    t = clamp01(t);
    return env.headRadius * (1.0 - t) + env.tailRadius * t;
}

double weightFromDistance(double distance, double innerRadius,
                          double outerRadius, Falloff falloff)
{
    const double inner = std::max(0.0, innerRadius);
    double outer = std::max(outerRadius, inner);
    if (distance <= inner) return 1.0;
    if (distance >= outer) return 0.0;
    const double span = outer - inner;
    if (span < 1e-12) return 0.0;
    const double u = (distance - inner) / span;
    return 1.0 - applyFalloff(u, falloff);
}

bool computeWeights(const float* vertexPositions, int vertexCount,
                    const std::vector<BoneSegment>& bones,
                    const std::vector<BoneEnvelope>& envelopes,
                    Falloff falloff, int maxInfluences,
                    std::vector<VertexWeights>& outWeights,
                    const std::uint8_t* paintedMask)
{
    outWeights.clear();
    if (!vertexPositions || vertexCount < 1 || bones.empty()) return false;
    if (envelopes.size() != bones.size()) return false;
    const int maxK = std::clamp(maxInfluences, 1, 8);
    outWeights.resize(static_cast<size_t>(vertexCount));

    for (int v = 0; v < vertexCount; ++v) {
        if (paintedMask && paintedMask[v]) continue;
        const float* p = vertexPositions + 3 * v;
        VertexWeights& vw = outWeights[static_cast<size_t>(v)];
        for (size_t b = 0; b < bones.size(); ++b) {
            double t = 0.0;
            const double distSq = distSqToSegment(p[0], p[1], p[2], bones[b], &t);
            const double dist = std::sqrt(distSq);
            const BoneEnvelope& env = envelopes[b];
            const double inner = innerRadiusAt(env, t);
            const double w = weightFromDistance(dist, inner, env.outerRadius, falloff);
            if (w <= 1e-8) continue;
            pushTopK(vw, maxK, static_cast<int>(b), w);
        }
        double sum = 0.0;
        for (int i = 0; i < vw.count; ++i) sum += vw.weights[i];
        if (sum > 0.0) {
            for (int i = 0; i < vw.count; ++i) vw.weights[i] /= sum;
        } else if (!bones.empty()) {
            vw.boneIndices[0] = 0;
            vw.weights[0] = 1.0;
            vw.count = 1;
        }
    }
    return true;
}

bool autoFitBone(const float* vertexPositions, int vertexCount,
                 const BoneSegment& seg, BoneEnvelope* out,
                 double nearMultiplier)
{
    if (!vertexPositions || vertexCount < 1 || !out) return false;
    const Vec3 a { seg.headX, seg.headY, seg.headZ };
    const Vec3 b { seg.tailX, seg.tailY, seg.tailZ };
    const double boneLen = (b - a).length();
    // Search radius: bone length × multiplier, floored at a fraction of the
    // mesh size so a leaf bone (zero/tiny length) still finds its surface.
    double mn[3] = {1e30, 1e30, 1e30}, mx[3] = {-1e30, -1e30, -1e30};
    for (int v = 0; v < vertexCount; ++v)
        for (int k = 0; k < 3; ++k) {
            mn[k] = std::min<double>(mn[k], vertexPositions[3 * v + k]);
            mx[k] = std::max<double>(mx[k], vertexPositions[3 * v + k]);
        }
    const double meshDiag = std::sqrt((mx[0]-mn[0])*(mx[0]-mn[0]) + (mx[1]-mn[1])*(mx[1]-mn[1])
                                    + (mx[2]-mn[2])*(mx[2]-mn[2]));
    const double search = std::max(std::max(boneLen, 1e-3), meshDiag * 0.08)
                          * std::max(0.5, nearMultiplier);
    const double searchSq = search * search;

    std::vector<double> nearHead;
    std::vector<double> nearTail;
    std::vector<double> allNear;
    nearHead.reserve(64);
    nearTail.reserve(64);
    allNear.reserve(128);

    for (int v = 0; v < vertexCount; ++v) {
        const float* p = vertexPositions + 3 * v;
        double t = 0.0;
        const double distSq = distSqToSegment(p[0], p[1], p[2], seg, &t);
        if (distSq > searchSq) continue;
        const double d = std::sqrt(distSq);
        allNear.push_back(d);
        if (t <= 0.5) nearHead.push_back(d);
        else nearTail.push_back(d);
    }
    if (allNear.size() < 3) return false;

    const double head = percentile(nearHead.empty() ? allNear : nearHead, 0.25);
    const double tail = percentile(nearTail.empty() ? allNear : nearTail, 0.25);
    const double outer = percentile(allNear, 0.90) * 1.15;
    out->headRadius = std::max(1e-4, head);
    out->tailRadius = std::max(1e-4, tail);
    out->outerRadius = std::max(out->headRadius, std::max(out->tailRadius, outer));
    return true;
}

bool autoFitDocument(const float* vertexPositions, int vertexCount,
                     const std::vector<BoneSegment>& bones,
                     const QStringList& boneNames, Document* doc)
{
    if (!doc || bones.size() != static_cast<size_t>(boneNames.size())) return false;
    bool any = false;
    for (size_t i = 0; i < bones.size(); ++i) {
        BoneEnvelope env = boneOrDefault(*doc, boneNames.at(static_cast<int>(i)));
        if (autoFitBone(vertexPositions, vertexCount, bones[i], &env)) {
            doc->bones.insert(boneNames.at(static_cast<int>(i)), env);
            any = true;
        }
    }
    return any;
}

QJsonObject toJson(const Document& doc)
{
    QJsonObject root;
    root.insert(QStringLiteral("schema"), QLatin1String(kSchema));
    root.insert(QStringLiteral("falloff"), falloffId(doc.falloff));
    root.insert(QStringLiteral("maxInfluences"), doc.maxInfluences);
    QJsonObject bones;
    QStringList names = doc.bones.keys();
    names.sort();
    for (const QString& name : names) {
        const BoneEnvelope env = doc.bones.value(name);
        bones.insert(name, QJsonObject{
            { QStringLiteral("headRadius"), env.headRadius },
            { QStringLiteral("tailRadius"), env.tailRadius },
            { QStringLiteral("outerRadius"), env.outerRadius },
        });
    }
    root.insert(QStringLiteral("bones"), bones);
    return root;
}

bool fromJson(const QJsonObject& obj, Document* out, QString* error)
{
    if (!out) return false;
    if (obj.value(QStringLiteral("schema")).toString() != QLatin1String(kSchema)) {
        if (error) *error = QStringLiteral("envelope schema mismatch");
        return false;
    }
    Document doc;
    Falloff falloff = Falloff::Smooth;
    if (obj.contains(QStringLiteral("falloff"))
        && !falloffFromId(obj.value(QStringLiteral("falloff")).toString(), &falloff)) {
        if (error) *error = QStringLiteral("unknown falloff");
        return false;
    }
    doc.falloff = falloff;
    doc.maxInfluences = std::clamp(obj.value(QStringLiteral("maxInfluences")).toInt(4), 1, 8);
    const QJsonObject bones = obj.value(QStringLiteral("bones")).toObject();
    for (auto it = bones.begin(); it != bones.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        BoneEnvelope env;
        env.headRadius = o.value(QStringLiteral("headRadius")).toDouble(0.05);
        env.tailRadius = o.value(QStringLiteral("tailRadius")).toDouble(0.05);
        env.outerRadius = o.value(QStringLiteral("outerRadius")).toDouble(0.15);
        if (!std::isfinite(env.headRadius) || !std::isfinite(env.tailRadius)
            || !std::isfinite(env.outerRadius)
            || env.headRadius < 0 || env.tailRadius < 0 || env.outerRadius < 0) {
            if (error) *error = QStringLiteral("invalid envelope radii for %1").arg(it.key());
            return false;
        }
        doc.bones.insert(it.key(), env);
    }
    *out = doc;
    return true;
}

} // namespace EnvelopeWeights
