/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "ModelingOps.h"

#include "SubMeshOps.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <queue>
#include <set>
#include <tuple>
#include <unordered_map>

namespace ModelingOps {

using Ogre::Vector3;

QString falloffId(Falloff f)
{
    switch (f) {
    case Falloff::Smooth: return QStringLiteral("smooth");
    case Falloff::Sphere: return QStringLiteral("sphere");
    case Falloff::Linear: return QStringLiteral("linear");
    case Falloff::Sharp:  return QStringLiteral("sharp");
    }
    return {};
}

bool falloffFromId(const QString& id, Falloff* out)
{
    const QString k = id.trimmed().toLower();
    for (Falloff f : {Falloff::Smooth, Falloff::Sphere, Falloff::Linear, Falloff::Sharp})
        if (k == falloffId(f)) { if (out) *out = f; return true; }
    return false;
}

namespace {

float diagonalOf(const EditableSubMesh& sm)
{
    if (sm.vertices.empty()) return 1.0f;
    Vector3 lo = sm.vertices[0].position, hi = lo;
    for (const EditableVertex& v : sm.vertices) { lo.makeFloor(v.position); hi.makeCeil(v.position); }
    return std::max((hi - lo).length(), 1e-6f);
}

EditableVertex lerpVertex(const EditableVertex& a, const EditableVertex& b, float t)
{
    EditableVertex r = a;
    r.position = a.position + (b.position - a.position) * t;
    if (a.hasNormal && b.hasNormal) {
        r.normal = a.normal + (b.normal - a.normal) * t;
        if (r.normal.squaredLength() > 1e-20f) r.normal.normalise();
    }
    r.uv = a.uv + (b.uv - a.uv) * t;
    r.color = a.color + (b.color - a.color) * t;
    r.tangent = a.tangent + (b.tangent - a.tangent) * t;
    return r;
}

Vector3 triNormal(const EditableSubMesh& sm, size_t t)
{
    const auto& i = sm.triangles[t].indices;
    Vector3 n = (sm.vertices[i[1]].position - sm.vertices[i[0]].position)
                    .crossProduct(sm.vertices[i[2]].position - sm.vertices[i[0]].position);
    if (n.squaredLength() > 1e-30f) n.normalise();
    return n;
}

Vector3 triCentroid(const EditableSubMesh& sm, size_t t)
{
    const auto& i = sm.triangles[t].indices;
    return (sm.vertices[i[0]].position + sm.vertices[i[1]].position + sm.vertices[i[2]].position) / 3.0f;
}

void dropStaleMetadata(EditableSubMesh& sm)
{
    sm.faces.clear();
    sm.seamEdges.clear();
    sm.pinnedVertices.clear();
    sm.faceShading.clear();
    sm.splitOrigin.clear();
    sm.originalPositions.clear();
    for (const EditableVertex& v : sm.vertices) sm.originalPositions.push_back(v.position);
}

// Drop vertices no triangle references, remapping indices.
void compactVertices(EditableSubMesh& sm)
{
    std::vector<int> remap(sm.vertices.size(), -1);
    std::vector<EditableVertex> out;
    for (EditableTriangle& t : sm.triangles)
        for (unsigned& idx : t.indices) {
            if (remap[idx] < 0) { remap[idx] = int(out.size()); out.push_back(sm.vertices[idx]); }
            idx = unsigned(remap[idx]);
        }
    sm.vertices = std::move(out);
    dropStaleMetadata(sm);
}

} // namespace

std::vector<int> weldIds(const EditableSubMesh& sm, float eps)
{
    if (eps <= 0.0f) eps = 1e-5f * diagonalOf(sm);
    const float inv = 1.0f / eps;
    std::map<std::tuple<long, long, long>, int> ids;
    std::vector<int> out(sm.vertices.size());
    for (size_t i = 0; i < sm.vertices.size(); ++i) {
        const Vector3& p = sm.vertices[i].position;
        const auto key = std::make_tuple(std::lround(p.x * inv), std::lround(p.y * inv), std::lround(p.z * inv));
        auto it = ids.find(key);
        if (it == ids.end()) it = ids.emplace(key, int(ids.size())).first;
        out[i] = it->second;
    }
    return out;
}

// ============================================================== inset

Result insetFaces(EditableSubMesh& sm, const std::vector<uint32_t>& tris, float thickness, float depth,
                  bool individual)
{
    if (tris.empty()) return Result::fail(QStringLiteral("no faces selected"));
    if (!(thickness > 0.0f) && std::fabs(depth) < 1e-9f) return Result::fail(QStringLiteral("thickness must be positive"));
    for (uint32_t t : tris) if (t >= sm.triangles.size()) return Result::fail(QStringLiteral("face index out of range"));
    std::vector<uint32_t> sel(tris);
    std::sort(sel.begin(), sel.end());
    sel.erase(std::unique(sel.begin(), sel.end()), sel.end());
    if (sel.size() == sm.triangles.size() && !individual && false) return Result::fail({});

    const std::vector<int> weld = weldIds(sm);
    using EdgeKey = std::pair<int, int>;
    auto ek = [&](unsigned a, unsigned b) { return EdgeKey(std::min(weld[a], weld[b]), std::max(weld[a], weld[b])); };

    // Region mode: edges used by exactly one selected triangle bound the region.
    std::map<EdgeKey, int> edgeUse;
    for (uint32_t t : sel)
        for (int k = 0; k < 3; ++k)
            edgeUse[ek(sm.triangles[t].indices[k], sm.triangles[t].indices[(k + 1) % 3])]++;
    auto onBoundary = [&](unsigned a, unsigned b) { return individual || edgeUse[ek(a, b)] == 1; };

    // Welded vertices that move (region mode: boundary vertices; individual: all).
    std::set<int> movers;
    for (uint32_t t : sel)
        for (int k = 0; k < 3; ++k) {
            const unsigned a = sm.triangles[t].indices[k], b = sm.triangles[t].indices[(k + 1) % 3];
            if (onBoundary(a, b)) { movers.insert(weld[a]); movers.insert(weld[b]); }
        }
    if (movers.empty()) return Result::fail(QStringLiteral("the selection has no boundary to inset (it covers a closed surface)"));

    // Inward direction + normal per moving welded vertex (region mode).
    struct Acc { Vector3 centroid = Vector3::ZERO, normal = Vector3::ZERO; int n = 0; };
    std::map<int, Acc> acc;
    if (!individual)
        for (uint32_t t : sel)
            for (int k = 0; k < 3; ++k) {
                Acc& a = acc[weld[sm.triangles[t].indices[k]]];
                a.centroid += triCentroid(sm, t); a.normal += triNormal(sm, t); a.n++;
            }

    auto innerOf = [&](unsigned idx, uint32_t t) {
        EditableVertex v = sm.vertices[idx];
        Vector3 toward, n;
        if (individual) { toward = triCentroid(sm, t) - v.position; n = triNormal(sm, t); }
        else {
            const Acc& a = acc[weld[idx]];
            toward = a.centroid / float(a.n) - v.position;
            n = a.normal; if (n.squaredLength() > 1e-30f) n.normalise();
        }
        const float dist = toward.length();
        if (dist > 1e-12f) v.position += toward / dist * std::min(thickness, 0.9f * dist);
        v.position += n * depth;
        return v;
    };

    std::map<std::pair<uint32_t, unsigned>, unsigned> dup; // (face or 0 in region mode, old index) -> new
    auto dupOf = [&](unsigned idx, uint32_t t) {
        const auto key = std::make_pair(individual ? t : 0u, idx);
        auto it = dup.find(key);
        if (it != dup.end()) return it->second;
        sm.vertices.push_back(innerOf(idx, t));
        return dup[key] = unsigned(sm.vertices.size() - 1);
    };

    std::vector<EditableTriangle> ring;
    for (uint32_t t : sel) {
        const EditableTriangle old = sm.triangles[t];
        EditableTriangle nt = old;
        bool replaced[3];
        for (int k = 0; k < 3; ++k) {
            replaced[k] = individual || movers.count(weld[old.indices[k]]);
            if (replaced[k]) nt.indices[k] = dupOf(old.indices[k], t);
        }
        for (int k = 0; k < 3; ++k) {
            const unsigned a = old.indices[k], b = old.indices[(k + 1) % 3];
            if (!onBoundary(a, b)) continue;
            const unsigned a2 = nt.indices[k], b2 = nt.indices[(k + 1) % 3];
            ring.push_back({{a, b, b2}});
            ring.push_back({{a, b2, a2}});
        }
        sm.triangles[t] = nt;
    }
    const int created = int(ring.size());
    for (const EditableTriangle& r : ring) sm.triangles.push_back(r);
    dropStaleMetadata(sm);
    return Result::success(created);
}

// ============================================================== bridge

std::vector<EdgeLoop> edgeLoops(const std::vector<std::pair<uint32_t, uint32_t>>& edges)
{
    std::map<uint32_t, std::vector<uint32_t>> adj;
    for (const auto& e : edges) {
        if (e.first == e.second) continue;
        adj[e.first].push_back(e.second);
        adj[e.second].push_back(e.first);
    }
    std::set<std::pair<uint32_t, uint32_t>> used;
    auto key = [](uint32_t a, uint32_t b) { return std::make_pair(std::min(a, b), std::max(a, b)); };
    std::vector<EdgeLoop> loops;
    auto walk = [&](uint32_t start) {
        EdgeLoop l;
        l.verts.push_back(start);
        uint32_t cur = start;
        for (;;) {
            uint32_t next = UINT32_MAX;
            for (uint32_t n : adj[cur])
                if (!used.count(key(cur, n))) { next = n; break; }
            if (next == UINT32_MAX) break;
            used.insert(key(cur, next));
            if (next == start) { l.closed = true; break; }
            l.verts.push_back(next);
            cur = next;
            if (adj[cur].size() > 2) break;
        }
        return l;
    };
    // Open chains first (start at degree-1 / branching vertices), then cycles.
    for (auto& kv : adj)
        if (kv.second.size() != 2) while (true) { EdgeLoop l = walk(kv.first); if (l.verts.size() < 2) break; loops.push_back(l); }
    for (auto& kv : adj)
        while (true) { EdgeLoop l = walk(kv.first); if (l.verts.size() < 2) break; loops.push_back(l); }
    return loops;
}

Result bridgeLoops(EditableSubMesh& sm, const EdgeLoop& a, const EdgeLoop& b, int segments)
{
    const size_t n = a.verts.size();
    if (n < 2 || b.verts.size() != n)
        return Result::fail(QStringLiteral("bridging needs two loops with the same number of vertices (%1 vs %2)").arg(n).arg(b.verts.size()));
    if (a.closed != b.closed) return Result::fail(QStringLiteral("cannot bridge a closed loop to an open chain"));
    if (segments < 1 || segments > 64) return Result::fail(QStringLiteral("segments must be between 1 and 64"));
    for (uint32_t v : a.verts) if (v >= sm.vertices.size()) return Result::fail(QStringLiteral("vertex index out of range"));
    for (uint32_t v : b.verts) if (v >= sm.vertices.size()) return Result::fail(QStringLiteral("vertex index out of range"));
    if (a.closed && n < 3) return Result::fail(QStringLiteral("a closed loop needs at least 3 vertices"));

    // Align B to A: both directions, and every start offset for closed loops.
    double best = 1e300;
    std::vector<uint32_t> bb;
    for (int dir = 0; dir < 2; ++dir) {
        std::vector<uint32_t> cand = b.verts;
        if (dir) std::reverse(cand.begin(), cand.end());
        const size_t shifts = a.closed ? n : 1;
        for (size_t s = 0; s < shifts; ++s) {
            double cost = 0;
            for (size_t i = 0; i < n; ++i)
                cost += (sm.vertices[a.verts[i]].position - sm.vertices[cand[(i + s) % n]].position).squaredLength();
            if (cost < best) {
                best = cost;
                bb.assign(n, 0);
                for (size_t i = 0; i < n; ++i) bb[i] = cand[(i + s) % n];
            }
        }
    }

    // Rings 0..segments of vertex indices (0 = A, segments = B, in between = new).
    std::vector<std::vector<uint32_t>> rings(size_t(segments) + 1, std::vector<uint32_t>(n));
    rings[0] = a.verts;
    rings[size_t(segments)] = bb;
    for (int r = 1; r < segments; ++r)
        for (size_t i = 0; i < n; ++i) {
            sm.vertices.push_back(lerpVertex(sm.vertices[a.verts[i]], sm.vertices[bb[i]], float(r) / float(segments)));
            rings[size_t(r)][i] = unsigned(sm.vertices.size() - 1);
        }

    // Orientation: normals should point away from the bridge axis (a tube) — flip as a whole.
    Vector3 cA = Vector3::ZERO, cB = Vector3::ZERO;
    for (size_t i = 0; i < n; ++i) { cA += sm.vertices[a.verts[i]].position; cB += sm.vertices[bb[i]].position; }
    cA /= float(n); cB /= float(n);
    Vector3 axis = cB - cA;
    if (axis.squaredLength() > 1e-20f) axis.normalise();
    const Vector3 mid = (cA + cB) * 0.5f;

    std::vector<EditableTriangle> out;
    const size_t segCount = a.closed ? n : n - 1;
    double vote = 0;
    for (int r = 0; r < segments; ++r)
        for (size_t i = 0; i < segCount; ++i) {
            const size_t j = (i + 1) % n;
            const unsigned p00 = rings[size_t(r)][i], p01 = rings[size_t(r)][j];
            const unsigned p10 = rings[size_t(r) + 1][i], p11 = rings[size_t(r) + 1][j];
            out.push_back({{p00, p01, p11}});
            out.push_back({{p00, p11, p10}});
            if (r == 0) {
                const Vector3 nrm = (sm.vertices[p01].position - sm.vertices[p00].position)
                                        .crossProduct(sm.vertices[p10].position - sm.vertices[p00].position);
                Vector3 radial = sm.vertices[p00].position - mid;
                radial -= axis * radial.dotProduct(axis);
                vote += nrm.dotProduct(radial);
            }
        }
    if (vote < 0)
        for (EditableTriangle& t : out) std::swap(t.indices[1], t.indices[2]);
    const int created = int(out.size());
    for (const EditableTriangle& t : out) sm.triangles.push_back(t);
    dropStaleMetadata(sm);
    return Result::success(created);
}

Result solidify(EditableSubMesh& sm, float thickness)
{
    if (sm.triangles.empty()) return Result::fail(QStringLiteral("the submesh has no triangles"));
    sm.faces.clear();
    const int walls = SubMeshOps::solidify(sm, thickness);
    dropStaleMetadata(sm);
    return Result::success(walls);
}

// ============================================================== symmetry

std::vector<int> mirrorMap(const EditableSubMesh& sm, int axis, float offset, float eps)
{
    std::vector<int> out(sm.vertices.size(), -1);
    if (axis < 0 || axis > 2 || sm.vertices.empty()) return out;
    const float cell = std::max(eps * 2.0f, 1e-9f);
    auto cellOf = [&](const Vector3& p) {
        return std::make_tuple(long(std::floor(p.x / cell)), long(std::floor(p.y / cell)), long(std::floor(p.z / cell)));
    };
    std::map<std::tuple<long, long, long>, std::vector<int>> grid;
    for (size_t i = 0; i < sm.vertices.size(); ++i) grid[cellOf(sm.vertices[i].position)].push_back(int(i));
    for (size_t i = 0; i < sm.vertices.size(); ++i) {
        Vector3 m = sm.vertices[i].position;
        m[size_t(axis)] = 2.0f * offset - m[size_t(axis)];
        const auto c = cellOf(m);
        float bestD = eps * eps * 4.0f;
        for (long dx = -1; dx <= 1; ++dx) for (long dy = -1; dy <= 1; ++dy) for (long dz = -1; dz <= 1; ++dz) {
            auto it = grid.find({std::get<0>(c) + dx, std::get<1>(c) + dy, std::get<2>(c) + dz});
            if (it == grid.end()) continue;
            for (int j : it->second) {
                const float d = (sm.vertices[size_t(j)].position - m).squaredLength();
                if (d <= bestD) { bestD = d; out[i] = j; }
            }
        }
    }
    return out;
}

Result symmetrize(EditableSubMesh& sm, int axis, bool keepPositive, float offset, float eps)
{
    if (axis < 0 || axis > 2) return Result::fail(QStringLiteral("axis must be 0 (X), 1 (Y) or 2 (Z)"));
    if (sm.triangles.empty()) return Result::fail(QStringLiteral("the submesh has no triangles"));
    for (const EditableVertex& v : sm.vertices)
        if (!v.boneAssignments.empty())
            return Result::fail(QStringLiteral("symmetrize is not available for skinned meshes (the mirror half would carry the wrong bone weights)"));

    const float sgn = keepPositive ? 1.0f : -1.0f;
    auto dist = [&](const EditableVertex& v) { return (v.position[size_t(axis)] - offset) * sgn; };

    EditableSubMesh out;
    out.materialName = sm.materialName;
    std::unordered_map<unsigned, unsigned> keptVert;
    std::map<std::pair<unsigned, unsigned>, unsigned> cutVert;
    auto keep = [&](unsigned v) {
        auto it = keptVert.find(v);
        if (it != keptVert.end()) return it->second;
        EditableVertex nv = sm.vertices[v];
        if (std::fabs(dist(nv)) <= eps) nv.position[size_t(axis)] = offset;
        out.vertices.push_back(nv);
        return keptVert[v] = unsigned(out.vertices.size() - 1);
    };
    auto cut = [&](unsigned a, unsigned b) {
        const auto key = std::make_pair(std::min(a, b), std::max(a, b));
        auto it = cutVert.find(key);
        if (it != cutVert.end()) return it->second;
        const float da = dist(sm.vertices[key.first]), db = dist(sm.vertices[key.second]);
        const float t = da / (da - db);
        EditableVertex nv = lerpVertex(sm.vertices[key.first], sm.vertices[key.second], t);
        nv.position[size_t(axis)] = offset;
        out.vertices.push_back(nv);
        return cutVert[key] = unsigned(out.vertices.size() - 1);
    };

    for (const EditableTriangle& t : sm.triangles) {
        // Sutherland-Hodgman against the half-space d >= -eps.
        std::vector<unsigned> poly;
        for (int k = 0; k < 3; ++k) {
            const unsigned a = t.indices[k], b = t.indices[(k + 1) % 3];
            const float da = dist(sm.vertices[a]), db = dist(sm.vertices[b]);
            const bool ina = da >= -eps, inb = db >= -eps;
            if (ina) poly.push_back(keep(a));
            if (ina != inb) {
                if (ina && std::fabs(da) <= eps) continue;   // a already on the plane
                if (inb && std::fabs(db) <= eps) continue;   // b lands on the plane next iteration
                poly.push_back(cut(a, b));
            }
        }
        if (poly.size() < 3) continue;
        for (size_t i = 1; i + 1 < poly.size(); ++i) {
            if (poly[0] == poly[i] || poly[i] == poly[i + 1] || poly[0] == poly[i + 1]) continue;
            out.triangles.push_back({{poly[0], poly[i], poly[i + 1]}});
        }
    }
    if (out.triangles.empty()) return Result::fail(QStringLiteral("nothing lies on the kept side of the plane"));

    // Mirror: copy off-plane vertices, share on-plane ones; reverse winding.
    const size_t baseV = out.vertices.size();
    std::vector<int> mirrorOf(baseV, -1);
    for (size_t i = 0; i < baseV; ++i) {
        if (std::fabs(dist(out.vertices[i])) <= eps) { mirrorOf[i] = int(i); continue; }
        EditableVertex mv = out.vertices[i];
        mv.position[size_t(axis)] = 2.0f * offset - mv.position[size_t(axis)];
        mv.normal[size_t(axis)] = -mv.normal[size_t(axis)];
        mv.tangent[size_t(axis)] = -mv.tangent[size_t(axis)];
        mv.tangent.w = -mv.tangent.w;
        out.vertices.push_back(mv);
        mirrorOf[i] = int(out.vertices.size() - 1);
    }
    const size_t baseT = out.triangles.size();
    for (size_t i = 0; i < baseT; ++i) {
        const auto& s = out.triangles[i].indices;
        out.triangles.push_back({{unsigned(mirrorOf[s[0]]), unsigned(mirrorOf[s[2]]), unsigned(mirrorOf[s[1]])}});
    }
    sm.vertices = std::move(out.vertices);
    sm.triangles = std::move(out.triangles);
    dropStaleMetadata(sm);
    return Result::success(int(sm.triangles.size()));
}

// ============================================================== proportional

namespace {
float shape(Falloff f, float t) // t = distance / radius in [0,1]; returns influence
{
    const float u = 1.0f - std::clamp(t, 0.0f, 1.0f);
    switch (f) {
    case Falloff::Smooth: return u * u * (3.0f - 2.0f * u);
    case Falloff::Sphere: return std::sqrt(std::max(0.0f, 1.0f - t * t));
    case Falloff::Linear: return u;
    case Falloff::Sharp:  return u * u;
    }
    return u;
}
} // namespace

std::vector<float> softWeights(const EditableSubMesh& sm, const std::vector<uint32_t>& selected, float radius,
                               Falloff falloff, bool connectedOnly)
{
    std::vector<float> w(sm.vertices.size(), 0.0f);
    if (selected.empty() || !(radius > 0.0f)) {
        for (uint32_t s : selected) if (s < w.size()) w[s] = 1.0f;
        return w;
    }
    const std::vector<int> weld = weldIds(sm);
    int groups = 0;
    for (int g : weld) groups = std::max(groups, g + 1);
    std::vector<Vector3> pos(static_cast<size_t>(groups));
    for (size_t i = 0; i < sm.vertices.size(); ++i) pos[size_t(weld[i])] = sm.vertices[i].position;

    std::vector<float> d(size_t(groups), std::numeric_limits<float>::max());
    std::vector<int> sources;
    for (uint32_t s : selected) if (s < sm.vertices.size()) sources.push_back(weld[s]);

    if (connectedOnly) {
        std::vector<std::vector<int>> adj(static_cast<size_t>(groups));
        for (const EditableTriangle& t : sm.triangles)
            for (int k = 0; k < 3; ++k) {
                const int a = weld[t.indices[k]], b = weld[t.indices[(k + 1) % 3]];
                if (a == b) continue;
                adj[size_t(a)].push_back(b); adj[size_t(b)].push_back(a);
            }
        using QE = std::pair<float, int>;
        std::priority_queue<QE, std::vector<QE>, std::greater<QE>> pq;
        for (int s : sources) { d[size_t(s)] = 0.0f; pq.push({0.0f, s}); }
        while (!pq.empty()) {
            const auto [dd, u] = pq.top(); pq.pop();
            if (dd > d[size_t(u)] || dd > radius) continue;
            for (int v : adj[size_t(u)]) {
                const float nd = dd + (pos[size_t(u)] - pos[size_t(v)]).length();
                if (nd < d[size_t(v)]) { d[size_t(v)] = nd; pq.push({nd, v}); }
            }
        }
    } else {
        std::sort(sources.begin(), sources.end());
        sources.erase(std::unique(sources.begin(), sources.end()), sources.end());
        for (int g = 0; g < groups; ++g) {
            float best = std::numeric_limits<float>::max();
            for (int s : sources) best = std::min(best, (pos[size_t(g)] - pos[size_t(s)]).squaredLength());
            d[size_t(g)] = std::sqrt(best);
        }
    }
    for (size_t i = 0; i < sm.vertices.size(); ++i) {
        const float dd = d[size_t(weld[i])];
        w[i] = dd >= radius ? 0.0f : (dd <= 0.0f ? 1.0f : shape(falloff, dd / radius));
    }
    return w;
}

void applyWeighted(EditableSubMesh& sm, const std::vector<float>& weights,
                   const std::function<Vector3(const Vector3&)>& transform)
{
    for (size_t i = 0; i < sm.vertices.size() && i < weights.size(); ++i) {
        if (weights[i] <= 0.0f) continue;
        const Vector3 p = sm.vertices[i].position;
        sm.vertices[i].position = p + (transform(p) - p) * weights[i];
    }
}

} // namespace ModelingOps
