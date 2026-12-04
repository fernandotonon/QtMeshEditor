/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "VertexBake.h"

#include "VertexShading.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <unordered_map>

namespace VertexBake {

namespace {

struct Tri {
    Ogre::Vector3 a, b, c;
};

/// Uniform grid over the triangle soup: short rays only look at the few cells
/// their segment touches, so a bake stays linear-ish in vertex count.
class Grid {
public:
    explicit Grid(const std::vector<Tri>& tris) : m_tris(tris)
    {
        Ogre::Vector3 mn(1e30f, 1e30f, 1e30f), mx(-1e30f, -1e30f, -1e30f);
        for (const Tri& t : tris)
            for (const Ogre::Vector3* p : {&t.a, &t.b, &t.c}) { mn.makeFloor(*p); mx.makeCeil(*p); }
        if (tris.empty()) { mn = mx = Ogre::Vector3::ZERO; }
        m_min = mn;
        const Ogre::Vector3 ext = mx - mn;
        const int n = std::clamp(static_cast<int>(std::cbrt(static_cast<double>(tris.size()))) * 2, 1, 64);
        for (int i = 0; i < 3; ++i) {
            m_dim[i] = n;
            m_cell[i] = std::max(ext[i] / static_cast<float>(n), 1e-9f);
        }
        m_cells.resize(static_cast<size_t>(n) * n * n);
        for (size_t i = 0; i < tris.size(); ++i) {
            Ogre::Vector3 lo = tris[i].a, hi = tris[i].a;
            for (const Ogre::Vector3* p : {&tris[i].b, &tris[i].c}) { lo.makeFloor(*p); hi.makeCeil(*p); }
            forCells(lo, hi, [&](size_t cell) { m_cells[cell].push_back(static_cast<unsigned>(i)); });
        }
        m_mark.assign(tris.size(), 0);
    }

    /// True when a triangle crosses the open segment (origin, origin + dir*maxT).
    bool hit(const Ogre::Vector3& o, const Ogre::Vector3& d, float minT, float maxT)
    {
        const Ogre::Vector3 e = o + d * maxT;
        Ogre::Vector3 lo = o, hi = o;
        lo.makeFloor(e); hi.makeCeil(e);
        ++m_stamp;
        bool found = false;
        forCells(lo, hi, [&](size_t cell) {
            if (found) return;
            for (unsigned idx : m_cells[cell]) {
                if (m_mark[idx] == m_stamp) continue;
                m_mark[idx] = m_stamp;
                if (intersect(m_tris[idx], o, d, minT, maxT)) { found = true; return; }
            }
        });
        return found;
    }

private:
    template <class F>
    void forCells(const Ogre::Vector3& lo, const Ogre::Vector3& hi, F fn) const
    {
        int a[3], b[3];
        for (int i = 0; i < 3; ++i) {
            a[i] = std::clamp(static_cast<int>(std::floor((lo[i] - m_min[i]) / m_cell[i])), 0, m_dim[i] - 1);
            b[i] = std::clamp(static_cast<int>(std::floor((hi[i] - m_min[i]) / m_cell[i])), 0, m_dim[i] - 1);
        }
        for (int z = a[2]; z <= b[2]; ++z)
            for (int y = a[1]; y <= b[1]; ++y)
                for (int x = a[0]; x <= b[0]; ++x)
                    fn((static_cast<size_t>(z) * m_dim[1] + y) * m_dim[0] + x);
    }

    static bool intersect(const Tri& t, const Ogre::Vector3& o, const Ogre::Vector3& d, float minT, float maxT)
    {
        const Ogre::Vector3 e1 = t.b - t.a, e2 = t.c - t.a;
        const Ogre::Vector3 h = d.crossProduct(e2);
        const float det = e1.dotProduct(h);
        if (std::abs(det) < 1e-14f) return false;
        const float inv = 1.0f / det;
        const Ogre::Vector3 s = o - t.a;
        const float u = inv * s.dotProduct(h);
        if (u < 0.0f || u > 1.0f) return false;
        const Ogre::Vector3 q = s.crossProduct(e1);
        const float v = inv * d.dotProduct(q);
        if (v < 0.0f || u + v > 1.0f) return false;
        const float tt = inv * e2.dotProduct(q);
        return tt > minT && tt < maxT;
    }

    const std::vector<Tri>& m_tris;
    Ogre::Vector3 m_min = Ogre::Vector3::ZERO;
    float m_cell[3] = {1, 1, 1};
    int m_dim[3] = {1, 1, 1};
    std::vector<std::vector<unsigned>> m_cells;
    std::vector<unsigned> m_mark;
    unsigned m_stamp = 0;
};

std::vector<Tri> trianglesOf(const std::vector<EditableSubMesh>& subs)
{
    std::vector<Tri> tris;
    for (const auto& sub : subs) {
        const size_t nf = VertexShading::faceCount(sub);
        for (size_t f = 0; f < nf; ++f) {
            const auto c = VertexShading::faceCorners(sub, f);
            for (size_t i = 1; i + 1 < c.size(); ++i)
                if (c[0] < sub.vertices.size() && c[i] < sub.vertices.size() && c[i + 1] < sub.vertices.size())
                    tris.push_back({sub.vertices[c[0]].position, sub.vertices[c[i]].position,
                                    sub.vertices[c[i + 1]].position});
        }
    }
    return tris;
}

/// Geometric vertex normals: area-weighted sum of the incident face normals.
/// (Stored normals can be stale after edits, and a flat face's corners carry
/// the face normal exactly this way.)
std::vector<Ogre::Vector3> geometricNormals(const EditableSubMesh& sub)
{
    std::vector<Ogre::Vector3> n(sub.vertices.size(), Ogre::Vector3::ZERO);
    const size_t nf = VertexShading::faceCount(sub);
    for (size_t f = 0; f < nf; ++f) {
        const auto c = VertexShading::faceCorners(sub, f);
        for (size_t i = 1; i + 1 < c.size(); ++i) {
            if (c[0] >= n.size() || c[i] >= n.size() || c[i + 1] >= n.size()) continue;
            const Ogre::Vector3 cr = (sub.vertices[c[i]].position - sub.vertices[c[0]].position)
                                         .crossProduct(sub.vertices[c[i + 1]].position - sub.vertices[c[0]].position);
            n[c[0]] += cr; n[c[i]] += cr; n[c[i + 1]] += cr;
        }
    }
    for (auto& v : n)
        if (v.squaredLength() > 0) v.normalise();
    return n;
}

float diagonalOf(const std::vector<EditableSubMesh>& subs)
{
    Ogre::Vector3 mn(1e30f, 1e30f, 1e30f), mx(-1e30f, -1e30f, -1e30f);
    bool any = false;
    for (const auto& s : subs)
        for (const auto& v : s.vertices) { mn.makeFloor(v.position); mx.makeCeil(v.position); any = true; }
    return any ? (mx - mn).length() : 0.0f;
}

double radicalInverse2(unsigned bits)
{
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return static_cast<double>(bits) * 2.3283064365386963e-10;
}

/// After a bake the corners of a flat-like face may disagree; make them one colour again.
void collapseFlatFaces(EditableSubMesh& sub)
{
    const size_t nf = VertexShading::faceCount(sub);
    for (size_t f = 0; f < nf; ++f) {
        if (!VertexShading::isFlatLike(VertexShading::modeOf(sub, f))) continue;
        const Ogre::ColourValue mean = VertexShading::faceColour(sub, f);
        for (unsigned int v : VertexShading::faceCorners(sub, f))
            if (v < sub.vertices.size()) { sub.vertices[v].hasColor = true; sub.vertices[v].color = mean; }
    }
}

} // namespace

bool aoTargetFromId(const std::string& id, AoTarget* out)
{
    AoTarget t;
    if (id == "rgb" || id == "colour" || id == "color") t = AoTarget::Rgb;
    else if (id == "alpha") t = AoTarget::Alpha;
    else if (id == "both") t = AoTarget::Both;
    else return false;
    if (out) *out = t;
    return true;
}

std::vector<std::vector<float>> computeAo(const std::vector<EditableSubMesh>& subs, int samples, float distanceFraction)
{
    std::vector<std::vector<float>> out(subs.size());
    samples = std::clamp(samples, 1, 1024);
    const float diag = diagonalOf(subs);
    const std::vector<Tri> tris = trianglesOf(subs);
    Grid grid(tris);
    const float maxT = std::max(diag * std::clamp(distanceFraction, 0.0f, 1.0f), 1e-9f);
    const float eps = diag * 1e-4f;
    const float minT = diag * 1e-7f;

    // Fixed hemisphere sample set (Hammersley, cosine weighted) so the bake is reproducible.
    std::vector<Ogre::Vector3> dirs;
    for (int i = 0; i < samples; ++i) {
        const double u = (i + 0.5) / samples, v = radicalInverse2(static_cast<unsigned>(i));
        const double r = std::sqrt(u), phi = 6.283185307179586 * v;
        dirs.emplace_back(static_cast<float>(r * std::cos(phi)), static_cast<float>(r * std::sin(phi)),
                          static_cast<float>(std::sqrt(std::max(0.0, 1.0 - u))));
    }

    for (size_t s = 0; s < subs.size(); ++s) {
        const auto normals = geometricNormals(subs[s]);
        out[s].assign(subs[s].vertices.size(), 1.0f);
        for (size_t v = 0; v < subs[s].vertices.size(); ++v) {
            const Ogre::Vector3 n = normals[v];
            if (n.squaredLength() < 0.5f) continue; // vertex no face uses: leave open
            Ogre::Vector3 t = n.perpendicular();
            t.normalise();
            const Ogre::Vector3 b = n.crossProduct(t);
            const Ogre::Vector3 origin = subs[s].vertices[v].position + n * eps;
            int hits = 0;
            for (const Ogre::Vector3& d : dirs) {
                const Ogre::Vector3 w = t * d.x + b * d.y + n * d.z;
                if (grid.hit(origin, w, minT, maxT)) ++hits;
            }
            out[s][v] = 1.0f - static_cast<float>(hits) / static_cast<float>(samples);
        }
    }
    return out;
}

BakeResult bakeAo(std::vector<EditableSubMesh>& subs, const AoOptions& opt)
{
    BakeResult r;
    if (diagonalOf(subs) <= 0.0f) {
        r.ok = false;
        r.error = "mesh has no extent";
        return r;
    }
    const auto ao = computeAo(subs, opt.samples, opt.distanceFraction);
    for (size_t s = 0; s < subs.size(); ++s) {
        for (size_t v = 0; v < subs[s].vertices.size(); ++v) {
            EditableVertex& vert = subs[s].vertices[v];
            const float a = ao[s][v];
            const Ogre::ColourValue src = vert.hasColor ? vert.color : Ogre::ColourValue::White;
            Ogre::ColourValue dst = src;
            if (opt.target != AoTarget::Alpha) {
                if (opt.multiply) { dst.r = src.r * a; dst.g = src.g * a; dst.b = src.b * a; }
                else dst.r = dst.g = dst.b = a;
            }
            if (opt.target != AoTarget::Rgb) dst.a = opt.multiply ? src.a * a : a;
            vert.hasColor = true;
            vert.color = dst;
            ++r.verticesBaked;
            r.minValue = std::min(r.minValue, a);
            r.maxValue = std::max(r.maxValue, a);
        }
        collapseFlatFaces(subs[s]);
    }
    return r;
}

std::vector<std::vector<float>> computeCavity(const std::vector<EditableSubMesh>& subs)
{
    // Welded ids so a UV-seam / flat-split duplicate still sees its true neighbours.
    using Q = std::tuple<long long, long long, long long>;
    std::map<Q, unsigned> weld;
    std::vector<Ogre::Vector3> weldPos;
    std::vector<std::vector<unsigned>> id(subs.size());
    for (size_t s = 0; s < subs.size(); ++s) {
        id[s].resize(subs[s].vertices.size());
        for (size_t v = 0; v < subs[s].vertices.size(); ++v) {
            const Ogre::Vector3& p = subs[s].vertices[v].position;
            const Q key{std::llround(p.x * 1e5), std::llround(p.y * 1e5), std::llround(p.z * 1e5)};
            const auto it = weld.emplace(key, static_cast<unsigned>(weldPos.size()));
            if (it.second) weldPos.push_back(p);
            id[s][v] = it.first->second;
        }
    }
    std::vector<std::vector<unsigned>> neighbours(weldPos.size());
    for (size_t s = 0; s < subs.size(); ++s) {
        const size_t nf = VertexShading::faceCount(subs[s]);
        for (size_t f = 0; f < nf; ++f) {
            const auto c = VertexShading::faceCorners(subs[s], f);
            for (size_t i = 0; i < c.size(); ++i) {
                const unsigned a = id[s][c[i]], b = id[s][c[(i + 1) % c.size()]];
                if (a == b) continue;
                neighbours[a].push_back(b);
                neighbours[b].push_back(a);
            }
        }
    }
    for (auto& n : neighbours) {
        std::sort(n.begin(), n.end());
        n.erase(std::unique(n.begin(), n.end()), n.end());
    }

    std::vector<std::vector<float>> out(subs.size());
    for (size_t s = 0; s < subs.size(); ++s) {
        const auto normals = geometricNormals(subs[s]);
        out[s].assign(subs[s].vertices.size(), 0.0f);
        for (size_t v = 0; v < subs[s].vertices.size(); ++v) {
            const auto& nb = neighbours[id[s][v]];
            if (nb.empty() || normals[v].squaredLength() < 0.5f) continue;
            double sum = 0;
            int n = 0;
            for (unsigned u : nb) {
                Ogre::Vector3 d = weldPos[u] - subs[s].vertices[v].position;
                if (d.squaredLength() < 1e-18f) continue;
                d.normalise();
                sum += d.dotProduct(normals[v]);
                ++n;
            }
            if (!n) continue;
            // A sharp 90 degree inner corner reads ~0.58 per edge; saturate there.
            out[s][v] = std::clamp(static_cast<float>(sum / n) / 0.5f, 0.0f, 1.0f);
        }
    }
    return out;
}

BakeResult bakeDirt(std::vector<EditableSubMesh>& subs, const DirtOptions& opt)
{
    BakeResult r;
    const auto cav = computeCavity(subs);
    const float thr = std::clamp(opt.threshold, 0.0f, 0.999f);
    const float strength = std::clamp(opt.strength, 0.0f, 1.0f);
    for (size_t s = 0; s < subs.size(); ++s) {
        for (size_t v = 0; v < subs[s].vertices.size(); ++v) {
            const float mask = std::clamp((cav[s][v] - thr) / (1.0f - thr), 0.0f, 1.0f);
            if (mask <= 0.0f) continue;
            const float t = mask * strength;
            EditableVertex& vert = subs[s].vertices[v];
            const Ogre::ColourValue src = vert.hasColor ? vert.color : Ogre::ColourValue::White;
            vert.hasColor = true;
            vert.color = Ogre::ColourValue(src.r + (opt.colour.r - src.r) * t, src.g + (opt.colour.g - src.g) * t,
                                           src.b + (opt.colour.b - src.b) * t, src.a);
            ++r.verticesBaked;
            r.minValue = std::min(r.minValue, mask);
            r.maxValue = std::max(r.maxValue, mask);
        }
        collapseFlatFaces(subs[s]);
    }
    return r;
}

int resetAlpha(std::vector<EditableSubMesh>& subs, float alpha)
{
    int changed = 0;
    for (auto& sub : subs)
        for (auto& v : sub.vertices) {
            const float cur = v.hasColor ? v.color.a : 1.0f;
            if (!v.hasColor || std::abs(cur - alpha) > 1e-6f) ++changed;
            if (!v.hasColor) { v.hasColor = true; v.color = Ogre::ColourValue::White; }
            v.color.a = alpha;
        }
    return changed;
}

bool hasVertexAlpha(const std::vector<EditableSubMesh>& subs)
{
    for (const auto& sub : subs)
        for (const auto& v : sub.vertices)
            if (v.hasColor && v.color.a < 0.999f) return true;
    return false;
}

} // namespace VertexBake
