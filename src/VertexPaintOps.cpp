/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "VertexPaintOps.h"

#include "VertexShading.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
#include <random>
#include <tuple>
#include <unordered_map>

namespace VertexPaint {

namespace {

constexpr float kEps = 1e-6f;

void writeChannels(EditableVertex& v, const Ogre::ColourValue& c, uint8_t mask)
{
    if (!v.hasColor) {
        v.hasColor = true;
        v.color = Ogre::ColourValue::White;
    }
    if (mask & ChR) v.color.r = c.r;
    if (mask & ChG) v.color.g = c.g;
    if (mask & ChB) v.color.b = c.b;
    if (mask & ChA) v.color.a = c.a;
}

float channelOf(const Ogre::ColourValue& c, int bit)
{
    switch (bit) {
    case ChR: return c.r;
    case ChG: return c.g;
    case ChB: return c.b;
    default: return c.a;
    }
}

void setChannel(Ogre::ColourValue& c, int bit, float v)
{
    switch (bit) {
    case ChR: c.r = v; break;
    case ChG: c.g = v; break;
    case ChB: c.b = v; break;
    default: c.a = v; break;
    }
}

/// Blend `target` into `src` by `a` on the masked channels; true when it moved.
bool blendInto(EditableVertex& v, const Ogre::ColourValue& target, float a, uint8_t mask)
{
    const Ogre::ColourValue src = v.hasColor ? v.color : Ogre::ColourValue::White;
    Ogre::ColourValue dst = src;
    for (int bit : {ChR, ChG, ChB, ChA})
        if (mask & bit) {
            const float s = channelOf(src, bit);
            setChannel(dst, bit, s + (channelOf(target, bit) - s) * a);
        }
    const bool moved = !v.hasColor || std::abs(dst.r - src.r) > kEps || std::abs(dst.g - src.g) > kEps
                       || std::abs(dst.b - src.b) > kEps || std::abs(dst.a - src.a) > kEps;
    if (moved) {
        v.hasColor = true;
        v.color = dst;
    }
    return moved;
}

struct Frame {
    Ogre::Vector3 t, b;
};

Frame frameOf(Ogre::Vector3 n)
{
    if (n.squaredLength() < 1e-12f) n = Ogre::Vector3::UNIT_Y;
    n.normalise();
    Ogre::Vector3 t = n.perpendicular();
    t.normalise();
    Ogre::Vector3 b = n.crossProduct(t);
    b.normalise();
    return {t, b};
}

struct Dab {
    const BrushParams& p;
    float radius;
    float strength;
    float exponent;
    Frame frame;
    float cosR, sinR;

    explicit Dab(const BrushParams& params) : p(params)
    {
        const float pr = std::clamp(p.pressure, 0.0f, 1.0f);
        radius = p.radius * pr;
        strength = std::clamp(p.strength, 0.0f, 1.0f) * pr;
        exponent = 1.0f + std::clamp(p.falloff, 0.0f, 1.0f) * 5.0f;
        frame = frameOf(p.normal);
        cosR = std::cos(-p.stampRotationRad);
        sinR = std::sin(-p.stampRotationRad);
    }

    bool active() const { return radius > 0.0f && strength > 0.0f; }

    /// Weight 0..1 at `pos` plus its brush-space offset; 0 outside the brush.
    float weightAt(const Ogre::Vector3& pos, float* dxOut = nullptr, float* dyOut = nullptr) const
    {
        const Ogre::Vector3 d = pos - p.center;
        float a = 0.0f;
        if (p.square) {
            if (std::fabs(d.x) > radius || std::fabs(d.y) > radius || std::fabs(d.z) > radius) return 0.0f;
            a = strength;
        } else {
            const float dist = d.length();
            if (dist > radius) return 0.0f;
            a = strength * std::pow(std::max(0.0f, 1.0f - dist / radius), exponent);
        }
        const float rx = d.dotProduct(frame.t) / radius;
        const float ry = d.dotProduct(frame.b) / radius;
        if (dxOut) *dxOut = rx;
        if (dyOut) *dyOut = ry;
        if (p.stamp && !p.stamp->empty()) {
            const float sx = rx * cosR - ry * sinR;
            const float sy = rx * sinR + ry * cosR;
            a *= BrushFootprint::sampleStampAlpha(*p.stamp, sx, sy);
        }
        return a;
    }

    Ogre::ColourValue colourAt(float dx, float dy) const
    {
        if (!p.useColourSource) return p.colour;
        BrushEngine::SampleParams sp = p.colourSource;
        sp.dx = dx;
        sp.dy = dy;
        const GradientRamp::Rgba c = BrushEngine::sampleColor(sp);
        return Ogre::ColourValue(c.r, c.g, c.b, c.a);
    }
};

std::vector<size_t> touchedFaces(const EditableSubMesh& sub, const Dab& dab)
{
    std::vector<size_t> out;
    const size_t n = VertexShading::faceCount(sub);
    for (size_t f = 0; f < n; ++f) {
        bool touched = dab.weightAt(faceCentroid(sub, f)) > 0.0f; // a brush over a face's middle paints it
        for (unsigned int v : VertexShading::faceCorners(sub, f)) {
            if (touched) break;
            touched = v < sub.vertices.size() && dab.weightAt(sub.vertices[v].position) > 0.0f;
        }
        if (touched) out.push_back(f);
    }
    return out;
}

bool paintSub(EditableSubMesh& sub, const Dab& dab, StrokeResult& r)
{
    bool changed = false;
    const size_t nf = VertexShading::faceCount(sub);

    std::vector<char> flatVertex(sub.vertices.size(), 0);
    std::vector<size_t> flatFaces;
    for (size_t f = 0; f < nf; ++f) {
        if (!VertexShading::isFlatLike(VertexShading::modeOf(sub, f))) continue;
        flatFaces.push_back(f);
        for (unsigned int v : VertexShading::faceCorners(sub, f))
            if (v < flatVertex.size()) flatVertex[v] = 1;
    }

    // Smooth path: every vertex no flat face owns, exactly like the legacy brush.
    for (size_t vi = 0; vi < sub.vertices.size(); ++vi) {
        if (flatVertex[vi]) continue;
        float dx = 0, dy = 0;
        const float a = dab.weightAt(sub.vertices[vi].position, &dx, &dy);
        if (a <= 0.0f) continue;
        if (blendInto(sub.vertices[vi], dab.colourAt(dx, dy), a, dab.p.channels)) {
            changed = true;
            ++r.verticesTouched;
        }
    }

    // Flat path: one colour per touched flat face.
    for (size_t f : flatFaces) {
        const auto corners = VertexShading::faceCorners(sub, f);
        const Ogre::Vector3 c = faceCentroid(sub, f);
        float a = dab.weightAt(c); // centroid counts too: a face is painted when the brush is over its middle
        for (unsigned int v : corners)
            if (v < sub.vertices.size()) a = std::max(a, dab.weightAt(sub.vertices[v].position));
        if (a <= 0.0f) continue;
        float dx = 0, dy = 0;
        dab.weightAt(c, &dx, &dy);
        const Ogre::ColourValue target = dab.colourAt(dx, dy);
        const Ogre::ColourValue mean = VertexShading::faceColour(sub, f);
        bool faceChanged = false;
        for (unsigned int v : corners) {
            if (v >= sub.vertices.size()) continue;
            EditableVertex& vert = sub.vertices[v];
            const Ogre::ColourValue before = vert.hasColor ? vert.color : Ogre::ColourValue::White;
            Ogre::ColourValue after = before;
            for (int bit : {ChR, ChG, ChB, ChA})
                if (dab.p.channels & bit) {
                    const float m = channelOf(mean, bit);
                    setChannel(after, bit, m + (channelOf(target, bit) - m) * a);
                }
            if (!vert.hasColor || std::abs(after.r - before.r) > kEps || std::abs(after.g - before.g) > kEps
                || std::abs(after.b - before.b) > kEps || std::abs(after.a - before.a) > kEps) {
                vert.hasColor = true;
                vert.color = after;
                faceChanged = true;
            }
        }
        if (faceChanged) {
            changed = true;
            ++r.facesTouched;
        }
    }
    return changed;
}

} // namespace

const char* strokeShadingId(StrokeShading s)
{
    switch (s) {
    case StrokeShading::Flat: return "flat";
    case StrokeShading::Smooth: return "smooth";
    case StrokeShading::Inherit: break;
    }
    return "inherit";
}

bool strokeShadingFromId(const std::string& id, StrokeShading* out)
{
    StrokeShading s;
    if (id == "inherit") s = StrokeShading::Inherit;
    else if (id == "flat") s = StrokeShading::Flat;
    else if (id == "smooth") s = StrokeShading::Smooth;
    else return false;
    if (out) *out = s;
    return true;
}

bool channelsFromId(const std::string& id, uint8_t* out)
{
    uint8_t m;
    if (id == "all" || id == "rgba") m = ChAll;
    else if (id == "colour" || id == "color" || id == "rgb") m = ChColour;
    else if (id == "alpha" || id == "a") m = ChA;
    else if (id == "r" || id == "red") m = ChR;
    else if (id == "g" || id == "green") m = ChG;
    else if (id == "b" || id == "blue") m = ChB;
    else return false;
    if (out) *out = m;
    return true;
}

StrokeResult applyBrush(std::vector<EditableSubMesh>& subs, const BrushParams& p)
{
    StrokeResult r;
    const Dab dab(p);
    if (!dab.active()) return r;

    for (auto& sub : subs) {
        // Stroke override: bring the touched faces into the requested mode FIRST
        // (this may split / merge vertices, so weights are recomputed after).
        if (p.shading != StrokeShading::Inherit) {
            const bool wantFlat = (p.shading == StrokeShading::Flat);
            // Flat -> Textured (and Smooth -> TexturedSmooth) are the same flatness: a stroke
            // override only fixes the flatness and keeps the texture bit, so group the touched
            // faces by their FULL destination mode.
            std::map<FaceShadingMode, std::vector<size_t>> byDest;
            for (size_t f : touchedFaces(sub, dab)) {
                const FaceShadingMode have = VertexShading::modeOf(sub, f);
                if (VertexShading::isFlatLike(have) == wantFlat) continue;
                const bool textured = (have == FaceShadingMode::Textured || have == FaceShadingMode::TexturedSmooth);
                const FaceShadingMode dest = wantFlat ? (textured ? FaceShadingMode::Textured : FaceShadingMode::Flat)
                                                      : (textured ? FaceShadingMode::TexturedSmooth : FaceShadingMode::Smooth);
                byDest[dest].push_back(f);
            }
            for (const auto& [dest, toChange] : byDest) {
                const size_t before = sub.vertices.size();
                const auto res = VertexShading::setModes(sub, toChange, dest);
                if (res.ok && (res.verticesSplit || res.verticesMerged || sub.vertices.size() != before))
                    r.topologyChanged = true;
                if (res.ok && res.changed) r.changed = true;
            }
        }
        if (paintSub(sub, dab, r)) r.changed = true;
    }
    return r;
}

std::vector<BrushParams> mirroredDabs(const BrushParams& p, const Ogre::Vector3& pivot, int axesMask)
{
    std::vector<BrushParams> out;
    for (int subset = 1; subset <= 7; ++subset) {
        if ((subset & ~axesMask) != 0) continue;
        BrushParams m = p;
        for (int axis = 0; axis < 3; ++axis) {
            if (!(subset & (1 << axis))) continue;
            m.center[axis] = 2.0f * pivot[axis] - m.center[axis];
            m.normal[axis] = -m.normal[axis];
        }
        out.push_back(m);
    }
    return out;
}

StrokeResult applyBrushSymmetric(std::vector<EditableSubMesh>& subs, const BrushParams& p,
                                 const Ogre::Vector3& pivot, int axesMask)
{
    StrokeResult total = applyBrush(subs, p);
    for (const BrushParams& m : mirroredDabs(p, pivot, axesMask)) {
        const StrokeResult r = applyBrush(subs, m);
        total.changed |= r.changed;
        total.topologyChanged |= r.topologyChanged;
        total.facesTouched += r.facesTouched;
        total.verticesTouched += r.verticesTouched;
    }
    return total;
}

// ----------------------------------------------------------------- fills

Ogre::Vector3 faceCentroid(const EditableSubMesh& sub, size_t f)
{
    Ogre::Vector3 s = Ogre::Vector3::ZERO;
    int n = 0;
    for (unsigned int v : VertexShading::faceCorners(sub, f))
        if (v < sub.vertices.size()) { s += sub.vertices[v].position; ++n; }
    return n ? s / static_cast<float>(n) : s;
}

size_t totalFaces(const std::vector<EditableSubMesh>& subs)
{
    size_t n = 0;
    for (const auto& s : subs) n += VertexShading::faceCount(s);
    return n;
}

std::vector<FaceRef> allFaces(const std::vector<EditableSubMesh>& subs)
{
    std::vector<FaceRef> out;
    for (size_t s = 0; s < subs.size(); ++s)
        for (size_t f = 0; f < VertexShading::faceCount(subs[s]); ++f) out.push_back({s, f});
    return out;
}

bool resolveGlobalFace(const std::vector<EditableSubMesh>& subs, size_t globalIndex, FaceRef* out)
{
    for (size_t s = 0; s < subs.size(); ++s) {
        const size_t n = VertexShading::faceCount(subs[s]);
        if (globalIndex < n) {
            if (out) *out = {s, globalIndex};
            return true;
        }
        globalIndex -= n;
    }
    return false;
}

namespace {

using Quant = std::tuple<long long, long long, long long>;

Quant quantize(const Ogre::Vector3& p)
{
    constexpr double q = 1e5;
    return {std::llround(p.x * q), std::llround(p.y * q), std::llround(p.z * q)};
}

struct QuantHash {
    size_t operator()(const Quant& k) const
    {
        const size_t a = std::hash<long long>()(std::get<0>(k));
        const size_t b = std::hash<long long>()(std::get<1>(k));
        const size_t c = std::hash<long long>()(std::get<2>(k));
        return a * 73856093u ^ b * 19349663u ^ c * 83492791u;
    }
};

Ogre::Vector3 faceNormal(const EditableSubMesh& sub, size_t f)
{
    const auto c = VertexShading::faceCorners(sub, f);
    if (c.size() < 3) return Ogre::Vector3::ZERO;
    const auto& a = sub.vertices[c[0]].position;
    const auto& b = sub.vertices[c[1]].position;
    const auto& d = sub.vertices[c[2]].position;
    Ogre::Vector3 n = (b - a).crossProduct(d - a);
    return n.squaredLength() > 0 ? n.normalisedCopy() : n;
}

} // namespace

std::vector<FaceRef> selectIsland(const std::vector<EditableSubMesh>& subs, FaceRef seed, const IslandOptions& opt)
{
    if (seed.sub >= subs.size() || seed.face >= VertexShading::faceCount(subs[seed.sub])) return {};

    // Welded vertex ids + edge -> faces adjacency over the whole mesh.
    std::unordered_map<Quant, unsigned int, QuantHash> weld;
    std::vector<std::vector<unsigned int>> weldId(subs.size());
    for (size_t s = 0; s < subs.size(); ++s) {
        weldId[s].resize(subs[s].vertices.size());
        for (size_t v = 0; v < subs[s].vertices.size(); ++v) {
            const auto it = weld.emplace(quantize(subs[s].vertices[v].position),
                                         static_cast<unsigned int>(weld.size()));
            weldId[s][v] = it.first->second;
        }
    }
    std::map<std::pair<unsigned int, unsigned int>, std::vector<FaceRef>> edgeFaces;
    for (size_t s = 0; s < subs.size(); ++s) {
        const size_t nf = VertexShading::faceCount(subs[s]);
        for (size_t f = 0; f < nf; ++f) {
            const auto c = VertexShading::faceCorners(subs[s], f);
            for (size_t i = 0; i < c.size(); ++i) {
                unsigned int a = weldId[s][c[i]], b = weldId[s][c[(i + 1) % c.size()]];
                if (a == b) continue;
                if (a > b) std::swap(a, b);
                edgeFaces[{a, b}].push_back({s, f});
            }
        }
    }

    const float cosSharp = std::cos(opt.sharpAngleDeg * 3.14159265f / 180.0f);
    const Ogre::ColourValue seedColour = VertexShading::faceColour(subs[seed.sub], seed.face);
    auto colourClose = [&](const FaceRef& f) {
        const Ogre::ColourValue c = VertexShading::faceColour(subs[f.sub], f.face);
        return std::abs(c.r - seedColour.r) <= opt.colourTolerance && std::abs(c.g - seedColour.g) <= opt.colourTolerance
            && std::abs(c.b - seedColour.b) <= opt.colourTolerance;
    };
    std::map<FaceRef, bool> seen;
    std::deque<FaceRef> queue{seed};
    seen[seed] = true;
    std::vector<FaceRef> out;
    while (!queue.empty()) {
        const FaceRef cur = queue.front();
        queue.pop_front();
        out.push_back(cur);
        const auto c = VertexShading::faceCorners(subs[cur.sub], cur.face);
        for (size_t i = 0; i < c.size(); ++i) {
            unsigned int a = weldId[cur.sub][c[i]], b = weldId[cur.sub][c[(i + 1) % c.size()]];
            if (a == b) continue;
            if (a > b) std::swap(a, b);
            for (const FaceRef& nb : edgeFaces[{a, b}]) {
                if (seen.count(nb)) continue;
                if (opt.stopAtShadingBoundary
                    && VertexShading::isFlatLike(VertexShading::modeOf(subs[cur.sub], cur.face))
                           != VertexShading::isFlatLike(VertexShading::modeOf(subs[nb.sub], nb.face)))
                    continue;
                if (opt.stopAtMaterialBoundary && subs[cur.sub].materialName != subs[nb.sub].materialName) continue;
                if (opt.stopAtSharpEdge
                    && faceNormal(subs[cur.sub], cur.face).dotProduct(faceNormal(subs[nb.sub], nb.face)) < cosSharp)
                    continue;
                if (opt.colourTolerance >= 0.0f && !colourClose(nb)) continue;
                seen[nb] = true;
                queue.push_back(nb);
            }
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<FaceRef> facesByMaterial(const std::vector<EditableSubMesh>& subs, size_t sub)
{
    std::vector<FaceRef> out;
    if (sub >= subs.size()) return out;
    for (size_t s = 0; s < subs.size(); ++s) {
        if (subs[s].materialName != subs[sub].materialName) continue;
        for (size_t f = 0; f < VertexShading::faceCount(subs[s]); ++f) out.push_back({s, f});
    }
    return out;
}

FillResult fillFaces(std::vector<EditableSubMesh>& subs, const std::vector<FaceRef>& faces,
                     const FaceColourFn& colourFor, uint8_t channels)
{
    FillResult r;
    std::map<size_t, std::vector<size_t>> bySub;
    for (const FaceRef& f : faces)
        if (f.sub < subs.size() && f.face < VertexShading::faceCount(subs[f.sub])) bySub[f.sub].push_back(f.face);

    for (auto& [si, list] : bySub) {
        EditableSubMesh& sub = subs[si];
        std::sort(list.begin(), list.end());
        list.erase(std::unique(list.begin(), list.end()), list.end());

        // Colours first: separating vertices does not move anything, but the
        // callback should see the mesh the caller handed in.
        std::vector<Ogre::ColourValue> colours;
        colours.reserve(list.size());
        for (size_t f : list) colours.push_back(colourFor({si, f}, faceCentroid(sub, f)));

        std::vector<size_t> smooth;
        for (size_t f : list)
            if (!VertexShading::isFlatLike(VertexShading::modeOf(sub, f))) smooth.push_back(f);
        if (!smooth.empty() && VertexShading::separateFromRest(sub, smooth) > 0) r.topologyChanged = true;

        for (size_t k = 0; k < list.size(); ++k) {
            for (unsigned int v : VertexShading::faceCorners(sub, list[k]))
                if (v < sub.vertices.size()) writeChannels(sub.vertices[v], colours[k], channels);
            ++r.facesFilled;
        }
    }
    return r;
}

FillResult fillFacesSolid(std::vector<EditableSubMesh>& subs, const std::vector<FaceRef>& faces,
                          const Ogre::ColourValue& colour, uint8_t channels)
{
    return fillFaces(subs, faces, [&](const FaceRef&, const Ogre::Vector3&) { return colour; }, channels);
}

FillResult fillFacesRandomPalette(std::vector<EditableSubMesh>& subs, const std::vector<FaceRef>& faces,
                                  const std::vector<Ogre::ColourValue>& palette, uint32_t seed)
{
    if (palette.empty()) return {};
    // Pick in a canonical (sorted) face order so the result does not depend on
    // the order the caller listed the faces in.
    std::vector<FaceRef> sorted = faces;
    std::sort(sorted.begin(), sorted.end());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
    std::mt19937 rng(seed); // NOSONAR(cpp:S2245): seeded on purpose — a reproducible colour pick, not a security use
    std::map<FaceRef, Ogre::ColourValue> pick;
    for (const FaceRef& f : sorted) pick[f] = palette[rng() % palette.size()];
    return fillFaces(subs, sorted, [&](const FaceRef& f, const Ogre::Vector3&) { return pick[f]; });
}

FillResult fillFacesGradient(std::vector<EditableSubMesh>& subs, const std::vector<FaceRef>& faces,
                             const GradientRamp::Ramp& ramp, const Ogre::Vector3& anchor, GradientShape shape)
{
    std::vector<Ogre::Vector3> cents;
    cents.reserve(faces.size());
    for (const FaceRef& f : faces)
        cents.push_back(f.sub < subs.size() ? faceCentroid(subs[f.sub], f.face) : anchor);
    float farthest = 0.0f;
    Ogre::Vector3 axis = Ogre::Vector3::ZERO;
    for (const auto& c : cents) {
        const float d = (c - anchor).length();
        if (d > farthest) { farthest = d; axis = (c - anchor) / d; }
    }
    return fillFaces(subs, faces, [&](const FaceRef&, const Ogre::Vector3& c) {
        float t = 0.0f;
        if (farthest > 1e-9f) {
            t = (shape == GradientShape::Radial) ? (c - anchor).length() / farthest
                                                 : (c - anchor).dotProduct(axis) / farthest;
        }
        const GradientRamp::Rgba col = ramp.sample(std::clamp(t, 0.0f, 1.0f));
        return Ogre::ColourValue(col.r, col.g, col.b, col.a);
    });
}

// ------------------------------------------------------------ eyedropper

namespace {

Sample fail(const char* msg)
{
    Sample s;
    s.error = msg;
    return s;
}

const EditableSubMesh* subOf(const std::vector<EditableSubMesh>& subs, FaceRef f)
{
    if (f.sub >= subs.size() || f.face >= VertexShading::faceCount(subs[f.sub])) return nullptr;
    return &subs[f.sub];
}

Ogre::ColourValue colourOfVertex(const EditableSubMesh& sub, unsigned int v)
{
    return (v < sub.vertices.size() && sub.vertices[v].hasColor) ? sub.vertices[v].color : Ogre::ColourValue::White;
}

} // namespace

Sample sampleFace(const std::vector<EditableSubMesh>& subs, FaceRef f, const Ogre::Vector3& pt)
{
    const EditableSubMesh* sub = subOf(subs, f);
    if (!sub) return fail("face out of range");
    Sample s;
    s.ok = true;
    s.mode = VertexShading::modeOf(*sub, f.face);
    if (VertexShading::isFlatLike(s.mode)) {
        s.colour = VertexShading::faceColour(*sub, f.face);
        return s;
    }
    const auto c = VertexShading::faceCorners(*sub, f.face);
    if (c.size() < 3) return fail("degenerate face");

    // Fan triangle containing the point, else the one it is nearest to.
    float bestMin = -1e30f;
    float bw[3] = {1, 0, 0};
    size_t bestI = 1;
    for (size_t i = 1; i + 1 < c.size(); ++i) {
        const Ogre::Vector3& a = sub->vertices[c[0]].position;
        const Ogre::Vector3& b = sub->vertices[c[i]].position;
        const Ogre::Vector3& d = sub->vertices[c[i + 1]].position;
        const Ogre::Vector3 v0 = b - a, v1 = d - a, v2 = pt - a;
        const float d00 = v0.dotProduct(v0), d01 = v0.dotProduct(v1), d11 = v1.dotProduct(v1);
        const float d20 = v2.dotProduct(v0), d21 = v2.dotProduct(v1);
        const float den = d00 * d11 - d01 * d01;
        if (std::abs(den) < 1e-20f) continue;
        const float v = (d11 * d20 - d01 * d21) / den;
        const float w = (d00 * d21 - d01 * d20) / den;
        const float u = 1.0f - v - w;
        const float mn = std::min({u, v, w});
        if (mn > bestMin) { bestMin = mn; bw[0] = u; bw[1] = v; bw[2] = w; bestI = i; }
    }
    // Outside the triangle: clamp + renormalise so the blend stays a convex mix.
    float sum = 0;
    for (float& w : bw) { w = std::max(0.0f, w); sum += w; }
    if (sum <= 0) { bw[0] = 1; bw[1] = bw[2] = 0; sum = 1; }
    const Ogre::ColourValue c0 = colourOfVertex(*sub, c[0]), c1 = colourOfVertex(*sub, c[bestI]),
                            c2 = colourOfVertex(*sub, c[bestI + 1]);
    s.colour = c0 * (bw[0] / sum) + c1 * (bw[1] / sum) + c2 * (bw[2] / sum);
    return s;
}

Sample sampleFaceBarycentric(const std::vector<EditableSubMesh>& subs, FaceRef f, float b0, float b1, float b2)
{
    const EditableSubMesh* sub = subOf(subs, f);
    if (!sub) return fail("face out of range");
    const auto c = VertexShading::faceCorners(*sub, f.face);
    if (c.size() < 3) return fail("degenerate face");
    Sample s;
    s.ok = true;
    s.mode = VertexShading::modeOf(*sub, f.face);
    if (VertexShading::isFlatLike(s.mode)) {
        s.colour = VertexShading::faceColour(*sub, f.face);
        return s;
    }
    const float sum = b0 + b1 + b2;
    if (!(sum > 0.0f)) return fail("barycentric weights must sum to a positive value");
    s.colour = colourOfVertex(*sub, c[0]) * (b0 / sum) + colourOfVertex(*sub, c[1]) * (b1 / sum)
               + colourOfVertex(*sub, c[2]) * (b2 / sum);
    return s;
}

Sample sampleNearestCorner(const std::vector<EditableSubMesh>& subs, FaceRef f, const Ogre::Vector3& pt)
{
    const EditableSubMesh* sub = subOf(subs, f);
    if (!sub) return fail("face out of range");
    const auto c = VertexShading::faceCorners(*sub, f.face);
    if (c.empty()) return fail("degenerate face");
    unsigned int best = c[0];
    float bd = 1e30f;
    for (unsigned int v : c) {
        if (v >= sub->vertices.size()) continue;
        const float d = sub->vertices[v].position.squaredDistance(pt);
        if (d < bd) { bd = d; best = v; }
    }
    Sample s;
    s.ok = true;
    s.mode = VertexShading::modeOf(*sub, f.face);
    s.colour = colourOfVertex(*sub, best);
    return s;
}

namespace {

/// Closest point on triangle abc to p (Ericson, Real-Time Collision Detection 5.1.5).
Ogre::Vector3 closestOnTriangle(const Ogre::Vector3& p, const Ogre::Vector3& a, const Ogre::Vector3& b,
                                const Ogre::Vector3& c)
{
    const Ogre::Vector3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = ab.dotProduct(ap), d2 = ac.dotProduct(ap);
    if (d1 <= 0 && d2 <= 0) return a;
    const Ogre::Vector3 bp = p - b;
    const float d3 = ab.dotProduct(bp), d4 = ac.dotProduct(bp);
    if (d3 >= 0 && d4 <= d3) return b;
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
    const Ogre::Vector3 cp = p - c;
    const float d5 = ab.dotProduct(cp), d6 = ac.dotProduct(cp);
    if (d6 >= 0 && d5 <= d6) return c;
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0)
        return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    const float den = 1.0f / (va + vb + vc);
    return a + ab * (vb * den) + ac * (vc * den);
}

} // namespace

bool faceAtLocalPoint(const std::vector<EditableSubMesh>& subs, const Ogre::Vector3& p, FaceRef* out, float* distance)
{
    float best = 1e30f;
    FaceRef bestRef;
    bool found = false;
    for (size_t s = 0; s < subs.size(); ++s) {
        const size_t nf = VertexShading::faceCount(subs[s]);
        for (size_t f = 0; f < nf; ++f) {
            const auto c = VertexShading::faceCorners(subs[s], f);
            for (size_t i = 1; i + 1 < c.size(); ++i) {
                if (c[0] >= subs[s].vertices.size() || c[i] >= subs[s].vertices.size() || c[i + 1] >= subs[s].vertices.size())
                    continue;
                const Ogre::Vector3 q = closestOnTriangle(p, subs[s].vertices[c[0]].position,
                                                          subs[s].vertices[c[i]].position,
                                                          subs[s].vertices[c[i + 1]].position);
                const float d = q.squaredDistance(p);
                if (d < best) { best = d; bestRef = {s, f}; found = true; }
            }
        }
    }
    if (found) {
        if (out) *out = bestRef;
        if (distance) *distance = std::sqrt(best);
    }
    return found;
}

} // namespace VertexPaint
