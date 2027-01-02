/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "ModelingOps.h"
#include "TextMesh.h"

#include "SubMeshOps.h"
#include "QuadRemesh/QuadRemeshCore.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <queue>
#include <set>
#include <tuple>
#include <unordered_map>

namespace ModelingOps {

using Ogre::Vector3;
namespace { float shapeFor(Falloff f, float t); }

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

Result voxelRemesh(EditableSubMesh& sm, int resolution)
{
    if (sm.triangles.empty()) return Result::fail(QStringLiteral("the submesh has no triangles"));
    if (resolution < 16 || resolution > 512) return Result::fail(QStringLiteral("resolution must be between 16 and 512"));
    std::vector<float> pos;
    std::vector<uint32_t> idx;
    pos.reserve(sm.vertices.size() * 3);
    for (const EditableVertex& v : sm.vertices) { pos.push_back(v.position.x); pos.push_back(v.position.y); pos.push_back(v.position.z); }
    for (const EditableTriangle& t : sm.triangles) for (int k = 0; k < 3; ++k) idx.push_back(t.indices[k]);
    std::vector<float> outPos;
    std::vector<uint32_t> outIdx;
    QString err;
    if (!QuadRemesh::voxelRemesh(pos, idx, resolution, outPos, outIdx, &err))
        return Result::fail(err.isEmpty() ? QStringLiteral("voxel remesh failed") : err);
    if (outIdx.size() < 3) return Result::fail(QStringLiteral("the voxel remesh produced no surface (is the mesh empty or flat?)"));

    EditableSubMesh out;
    out.materialName = sm.materialName;
    out.vertices.resize(outPos.size() / 3);
    for (size_t i = 0; i < out.vertices.size(); ++i)
        out.vertices[i].position = Ogre::Vector3(outPos[i * 3], outPos[i * 3 + 1], outPos[i * 3 + 2]);
    out.triangles.resize(outIdx.size() / 3);
    for (size_t i = 0; i < out.triangles.size(); ++i)
        for (int k = 0; k < 3; ++k) out.triangles[i].indices[k] = outIdx[i * 3 + size_t(k)];
    sm = std::move(out);
    return Result::success(int(sm.triangles.size()));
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

Result bisect(EditableSubMesh& sm, const Vector3& normalIn, float offset, bool keepPositive, bool fill, float eps)
{
    if (sm.triangles.empty()) return Result::fail(QStringLiteral("the submesh has no triangles"));
    if (normalIn.squaredLength() < 1e-12f) return Result::fail(QStringLiteral("the plane normal must not be zero"));
    // The plane is normal.p = offset: normalising the normal scales the offset too.
    const float normalLength = normalIn.length();
    const Vector3 n = normalIn / normalLength;
    offset /= normalLength;
    const float sgn = keepPositive ? 1.0f : -1.0f;
    auto dist = [&](const Vector3& p) { return (n.dotProduct(p) - offset) * sgn; };
    auto project = [&](Vector3 p) { return p - n * (n.dotProduct(p) - offset); };

    EditableSubMesh out;
    out.materialName = sm.materialName;
    std::unordered_map<unsigned, unsigned> keptVert;
    std::map<std::pair<unsigned, unsigned>, unsigned> cutVert;
    auto keep = [&](unsigned v) {
        auto it = keptVert.find(v);
        if (it != keptVert.end()) return it->second;
        EditableVertex nv = sm.vertices[v];
        if (std::fabs(dist(nv.position)) <= eps) nv.position = project(nv.position);
        out.vertices.push_back(nv);
        return keptVert[v] = unsigned(out.vertices.size() - 1);
    };
    auto cut = [&](unsigned a, unsigned b) {
        const auto key = std::make_pair(std::min(a, b), std::max(a, b));
        auto it = cutVert.find(key);
        if (it != cutVert.end()) return it->second;
        const float da = dist(sm.vertices[key.first].position), db = dist(sm.vertices[key.second].position);
        EditableVertex nv = lerpVertex(sm.vertices[key.first], sm.vertices[key.second], da / (da - db));
        if (!sm.vertices[key.first].boneAssignments.empty())
            nv.boneAssignments = (da / (da - db) < 0.5f ? sm.vertices[key.first] : sm.vertices[key.second]).boneAssignments;
        nv.position = project(nv.position);
        out.vertices.push_back(nv);
        return cutVert[key] = unsigned(out.vertices.size() - 1);
    };
    for (const EditableTriangle& t : sm.triangles) {
        std::vector<unsigned> poly;   // Sutherland-Hodgman against d >= -eps
        for (int k = 0; k < 3; ++k) {
            const unsigned a = t.indices[k], b = t.indices[(k + 1) % 3];
            const float da = dist(sm.vertices[a].position), db = dist(sm.vertices[b].position);
            const bool ina = da >= -eps, inb = db >= -eps;
            if (ina) poly.push_back(keep(a));
            if (ina != inb) {
                if (ina && std::fabs(da) <= eps) continue;
                if (inb && std::fabs(db) <= eps) continue;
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

    int caps = 0;
    bool leftOpen = false;
    if (fill) {
        // Weld by position (UV seams duplicate vertices), then find the open edges that lie on the plane.
        // Weld within a distance, searching the neighbouring grid cells too: rounding alone
        // can put two coincident points on either side of a cell boundary.
        const float cell = std::max(eps * 4.0f, diagonalOf(out) * 1e-6f);
        std::map<std::tuple<long, long, long>, std::vector<int>> grid;
        std::vector<int> weld(out.vertices.size());
        std::vector<unsigned> rep;
        for (size_t i = 0; i < out.vertices.size(); ++i) {
            const Vector3& p = out.vertices[i].position;
            const long cx = long(std::floor(p.x / cell)), cy = long(std::floor(p.y / cell)), cz = long(std::floor(p.z / cell));
            int found = -1;
            for (long dx = -1; dx <= 1 && found < 0; ++dx)
                for (long dy = -1; dy <= 1 && found < 0; ++dy)
                    for (long dz = -1; dz <= 1 && found < 0; ++dz) {
                        auto it = grid.find(std::make_tuple(cx + dx, cy + dy, cz + dz));
                        if (it == grid.end()) continue;
                        for (int w : it->second)
                            if (out.vertices[rep[size_t(w)]].position.squaredDistance(p) <= cell * cell) { found = w; break; }
                    }
            if (found < 0) {
                found = int(rep.size());
                rep.push_back(unsigned(i));
                grid[std::make_tuple(cx, cy, cz)].push_back(found);
            }
            weld[i] = found;
        }
        auto onPlane = [&](int w) { return std::fabs(dist(out.vertices[rep[size_t(w)]].position)) <= cell * 2.0f; };
        std::map<std::pair<int, int>, int> directed;   // welded directed edge -> count
        for (const EditableTriangle& t : out.triangles)
            for (int k = 0; k < 3; ++k) {
                const int a = weld[t.indices[k]], b = weld[t.indices[(k + 1) % 3]];
                if (a != b) directed[{a, b}]++;
            }
        // An open edge appears once and its reverse never; walk it reversed so the cap winds against the shell.
        std::unordered_map<int, int> next;
        for (const auto& [e, count] : directed) {
            if (count != 1 || directed.count({e.second, e.first})) continue;
            if (!onPlane(e.first) || !onPlane(e.second)) continue;
            next[e.second] = e.first;
        }
        std::set<int> used;
        const Vector3 outward = -n * sgn;
        std::vector<std::vector<int>> loops;
        bool openChain = false;
        for (const auto& [start, unusedNext] : next) {
            if (used.count(start)) continue;
            std::vector<int> loop;
            int cur = start;
            while (!used.count(cur) && next.count(cur)) { used.insert(cur); loop.push_back(cur); cur = next[cur]; }
            if (cur != start || loop.size() < 3) { openChain = true; continue; }
            loops.push_back(std::move(loop));
        }
        // An open chain (the mesh is open or non-manifold on the plane) cannot be capped;
        // the closed loops still are, and the caller is told.
        leftOpen = openChain;
        if (!loops.empty()) {
            // All loops are triangulated together in the plane, so concave outlines and
            // holes (a tube's inner wall) cap correctly. Basis: u x v = outward, so the
            // counter-clockwise triangles face out of the kept half.
            const Vector3 u = outward.perpendicular().normalisedCopy();
            const Vector3 v = outward.crossProduct(u);
            std::vector<TextMesh::Contour> contours;
            std::map<std::pair<float, float>, unsigned> capVertex;
            for (const auto& loop : loops) {
                TextMesh::Contour c;
                for (int w : loop) {
                    EditableVertex cv = out.vertices[rep[size_t(w)]];
                    const Ogre::Vector2 q(u.dotProduct(cv.position), v.dotProduct(cv.position));
                    cv.normal = outward; cv.hasNormal = true;
                    out.vertices.push_back(cv);
                    capVertex[{q.x, q.y}] = unsigned(out.vertices.size() - 1);
                    c.push_back(q);
                }
                contours.push_back(std::move(c));
            }
            const auto tri = TextMesh::triangulate(contours);
            if (!tri.ok())
                return Result::fail(QStringLiteral("could not cap the cut: %1").arg(tri.error));
            for (size_t i = 0; i + 2 < tri.indices.size(); i += 3) {
                unsigned idx[3];
                bool mapped = true;
                for (int k = 0; k < 3; ++k) {
                    const auto& q = tri.points[tri.indices[i + size_t(k)]];
                    auto it = capVertex.find({q.x, q.y});
                    if (it == capVertex.end()) { mapped = false; break; }
                    idx[k] = it->second;
                }
                if (mapped) out.triangles.push_back({{idx[0], idx[1], idx[2]}});
            }
            caps = int(loops.size());
        }
    }
    sm.vertices = std::move(out.vertices);
    sm.triangles = std::move(out.triangles);
    dropStaleMetadata(sm);
    (void)caps;
    auto result = Result::success(int(sm.triangles.size()));
    if (fill && leftOpen)
        result.warning = QStringLiteral("part of the cut is open (the mesh is not closed on the plane) and was left uncapped");
    return result;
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
namespace { float shapeFor(Falloff f, float t) { return shape(f, t); } }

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


// ============================================================== 6b normals

QString normalWeightId(NormalWeight w)
{
    switch (w) { case NormalWeight::Area: return QStringLiteral("area"); case NormalWeight::Angle: return QStringLiteral("angle");
                 case NormalWeight::AreaAngle: return QStringLiteral("area_angle"); }
    return {};
}
bool normalWeightFromId(const QString& id, NormalWeight* out)
{
    const QString k = id.trimmed().toLower();
    for (NormalWeight w : {NormalWeight::Area, NormalWeight::Angle, NormalWeight::AreaAngle})
        if (k == normalWeightId(w)) { if (out) *out = w; return true; }
    return false;
}

namespace {

// Weighted contribution of triangle t at its corner k.
Vector3 cornerNormal(const EditableSubMesh& sm, size_t t, int k, NormalWeight w)
{
    const auto& i = sm.triangles[t].indices;
    const Vector3& p = sm.vertices[i[k]].position;
    const Vector3& a = sm.vertices[i[(k + 1) % 3]].position;
    const Vector3& b = sm.vertices[i[(k + 2) % 3]].position;
    Vector3 n = (a - p).crossProduct(b - p);
    const float area2 = n.length();
    if (area2 < 1e-20f) return Vector3::ZERO;
    n /= area2;
    float weight = 1.0f;
    if (w == NormalWeight::Area || w == NormalWeight::AreaAngle) weight *= area2;
    if (w == NormalWeight::Angle || w == NormalWeight::AreaAngle) {
        Vector3 e1 = a - p, e2 = b - p;
        e1.normalise(); e2.normalise();
        weight *= std::acos(std::clamp(e1.dotProduct(e2), -1.0f, 1.0f));
    }
    return n * weight;
}

void setNormal(EditableVertex& v, Vector3 n)
{
    if (n.squaredLength() > 1e-20f) n.normalise(); else n = Vector3(0, 1, 0);
    v.normal = n; v.hasNormal = true;
}

} // namespace

Result weightedNormals(EditableSubMesh& sm, NormalWeight weight)
{
    if (sm.triangles.empty()) return Result::fail(QStringLiteral("the submesh has no triangles"));
    const std::vector<int> weld = weldIds(sm);
    std::vector<Vector3> acc(sm.vertices.size(), Vector3::ZERO);
    std::map<int, Vector3> byWeld;
    // Ogre::Vector3's default constructor leaves the members uninitialised, so map::operator[] would hand back
    // garbage on platforms whose heap is not zeroed (it only looked fine on macOS): seed every slot explicitly.
    for (int id : weld) byWeld.emplace(id, Vector3::ZERO);
    for (size_t t = 0; t < sm.triangles.size(); ++t)
        for (int k = 0; k < 3; ++k) byWeld[weld[sm.triangles[t].indices[k]]] += cornerNormal(sm, t, k, weight);
    for (size_t i = 0; i < sm.vertices.size(); ++i) setNormal(sm.vertices[i], byWeld[weld[i]]);
    return Result::success(int(sm.vertices.size()));
}

Result autoSmooth(EditableSubMesh& sm, float angleDeg, NormalWeight weight)
{
    if (sm.triangles.empty()) return Result::fail(QStringLiteral("the submesh has no triangles"));
    if (!(angleDeg >= 0.0f && angleDeg <= 180.0f)) return Result::fail(QStringLiteral("angle must be between 0 and 180 degrees"));
    const float cosLimit = std::cos(angleDeg * 3.14159265f / 180.0f);
    const std::vector<int> weld = weldIds(sm);
    const size_t nTri = sm.triangles.size();
    std::vector<Vector3> fn(nTri);
    for (size_t t = 0; t < nTri; ++t) fn[t] = triNormal(sm, t);

    // Triangles per welded vertex, and per welded edge.
    std::map<int, std::vector<size_t>> around;
    std::map<std::pair<int, int>, std::vector<size_t>> edgeTris;
    for (size_t t = 0; t < nTri; ++t)
        for (int k = 0; k < 3; ++k) {
            const int a = weld[sm.triangles[t].indices[k]], b = weld[sm.triangles[t].indices[(k + 1) % 3]];
            around[a].push_back(t);
            edgeTris[{std::min(a, b), std::max(a, b)}].push_back(t);
        }
    // Union-find over (triangle, corner) per welded vertex: neighbours across a SMOOTH edge join.
    std::vector<int> parent(nTri * 3);
    for (size_t i = 0; i < parent.size(); ++i) parent[i] = int(i);
    std::function<int(int)> find = [&](int x) { while (parent[size_t(x)] != x) { parent[size_t(x)] = parent[size_t(parent[size_t(x)])]; x = parent[size_t(x)]; } return x; };
    auto cornerOf = [&](size_t t, int weldId) { for (int k = 0; k < 3; ++k) if (weld[sm.triangles[t].indices[k]] == weldId) return int(t * 3 + size_t(k)); return int(t * 3); };
    for (auto& [edge, tris] : edgeTris)
        for (size_t i = 0; i < tris.size(); ++i)
            for (size_t j = i + 1; j < tris.size(); ++j)
                if (fn[tris[i]].dotProduct(fn[tris[j]]) >= cosLimit)
                    for (int w : {edge.first, edge.second}) {
                        const int a = find(cornerOf(tris[i], w)), b = find(cornerOf(tris[j], w));
                        if (a != b) parent[size_t(a)] = b;
                    }
    // One vertex per (original index, group).
    std::map<std::pair<unsigned, int>, unsigned> made;
    std::map<int, Vector3> groupNormal;
    for (size_t t = 0; t < nTri; ++t)
        for (int k = 0; k < 3; ++k) groupNormal.emplace(find(int(t * 3) + k), Vector3::ZERO);   // see weightedNormals
    for (size_t t = 0; t < nTri; ++t)
        for (int k = 0; k < 3; ++k) groupNormal[find(int(t * 3) + k)] += cornerNormal(sm, t, k, weight);
    std::vector<EditableVertex> out;
    for (size_t t = 0; t < nTri; ++t)
        for (int k = 0; k < 3; ++k) {
            const unsigned idx = sm.triangles[t].indices[k];
            const auto key = std::make_pair(idx, find(int(t * 3) + k));
            auto it = made.find(key);
            if (it == made.end()) {
                EditableVertex v = sm.vertices[idx];
                setNormal(v, groupNormal[key.second]);
                out.push_back(v);
                it = made.emplace(key, unsigned(out.size() - 1)).first;
            }
            sm.triangles[t].indices[k] = it->second;
        }
    const int added = int(out.size()) - int(sm.vertices.size());
    sm.vertices = std::move(out);
    dropStaleMetadata(sm);
    return Result::success(std::max(0, added));
}

Result transferNormals(EditableSubMesh& sm, const EditableSubMesh& source)
{
    if (source.triangles.empty()) return Result::fail(QStringLiteral("the source has no triangles"));
    EditableSubMesh src = source;
    weightedNormals(src, NormalWeight::AreaAngle);
    // Nearest source VERTEX within a coarse grid is enough for matching-detail meshes; fall back to brute force.
    for (EditableVertex& v : sm.vertices) {
        float best = std::numeric_limits<float>::max();
        const EditableVertex* hit = nullptr;
        for (const EditableVertex& s : src.vertices) {
            const float d = (s.position - v.position).squaredLength();
            if (d < best) { best = d; hit = &s; }
        }
        if (hit) { v.normal = hit->normal; v.hasNormal = true; }
    }
    return Result::success(int(sm.vertices.size()));
}

// ============================================================== 6a sculpt

QString sculptModeId(SculptMode m)
{
    switch (m) { case SculptMode::Grab: return QStringLiteral("grab"); case SculptMode::Smooth: return QStringLiteral("smooth");
                 case SculptMode::Inflate: return QStringLiteral("inflate"); case SculptMode::Pinch: return QStringLiteral("pinch");
                 case SculptMode::Flatten: return QStringLiteral("flatten"); case SculptMode::Crease: return QStringLiteral("crease"); }
    return {};
}
bool sculptModeFromId(const QString& id, SculptMode* out)
{
    const QString k = id.trimmed().toLower();
    for (SculptMode m : {SculptMode::Grab, SculptMode::Smooth, SculptMode::Inflate, SculptMode::Pinch, SculptMode::Flatten, SculptMode::Crease})
        if (k == sculptModeId(m)) { if (out) *out = m; return true; }
    return false;
}

namespace {
void applyDab(EditableSubMesh& sm, const SculptDab& d, const std::vector<int>& weld,
              const std::vector<std::vector<int>>& adj, const std::vector<Vector3>& wpos,
              const std::vector<Vector3>& wnormal, std::vector<Vector3>& moveByWeld)
{
    auto weightAt = [&](const Vector3& p) {
        const float dist = (p - d.center).length();
        return dist >= d.radius ? 0.0f : shapeFor(d.falloff, dist / d.radius);
    };
    // Flatten reference plane.
    Vector3 planeP = Vector3::ZERO, planeN = Vector3::ZERO;
    float wsum = 0;
    if (d.mode == SculptMode::Flatten) {
        for (size_t g = 0; g < wpos.size(); ++g) { const float w = weightAt(wpos[g]); planeP += wpos[g] * w; planeN += wnormal[g] * w; wsum += w; }
        if (wsum > 0) { planeP /= wsum; if (planeN.squaredLength() > 1e-20f) planeN.normalise(); }
    }
    for (size_t g = 0; g < wpos.size(); ++g) {
        const float w = weightAt(wpos[g]);
        if (w <= 0.0f) continue;
        const Vector3& p = wpos[g];
        const Vector3& n = wnormal[g];
        Vector3 m = Vector3::ZERO;
        switch (d.mode) {
        case SculptMode::Grab: m = d.delta * w; break;
        case SculptMode::Inflate: m = n * (d.strength * d.radius * 0.25f * w); break;
        case SculptMode::Smooth:
            if (!adj[g].empty()) { Vector3 avg = Vector3::ZERO; for (int a : adj[g]) avg += wpos[size_t(a)]; avg /= float(adj[g].size()); m = (avg - p) * (d.strength * w); }
            break;
        case SculptMode::Pinch: { Vector3 to = d.center - p; to -= n * to.dotProduct(n); m = to * (d.strength * w * 0.5f); break; }
        case SculptMode::Crease: { Vector3 to = d.center - p; to -= n * to.dotProduct(n); m = to * (d.strength * w * 0.4f) - n * (d.strength * d.radius * 0.15f * w); break; }
        case SculptMode::Flatten: if (wsum > 0) m = -planeN * (planeN.dotProduct(p - planeP) * d.strength * w); break;
        }
        moveByWeld[g] += m;
    }
    (void)weld;
}
} // namespace

Result sculptDab(EditableSubMesh& sm, const SculptDab& dab)
{
    if (sm.triangles.empty()) return Result::fail(QStringLiteral("the submesh has no triangles"));
    if (!(dab.radius > 0.0f)) return Result::fail(QStringLiteral("radius must be positive"));
    if (dab.strength < 0.0f || dab.strength > 1.0f) return Result::fail(QStringLiteral("strength must be between 0 and 1"));
    const std::vector<int> weld = weldIds(sm);
    int groups = 0; for (int g : weld) groups = std::max(groups, g + 1);
    std::vector<Vector3> wpos(static_cast<size_t>(groups)), wnormal(static_cast<size_t>(groups), Vector3::ZERO);
    for (size_t i = 0; i < sm.vertices.size(); ++i) wpos[size_t(weld[i])] = sm.vertices[i].position;
    for (size_t t = 0; t < sm.triangles.size(); ++t)
        for (int k = 0; k < 3; ++k) wnormal[size_t(weld[sm.triangles[t].indices[k]])] += cornerNormal(sm, t, k, NormalWeight::AreaAngle);
    for (Vector3& n : wnormal) if (n.squaredLength() > 1e-20f) n.normalise();
    std::vector<std::vector<int>> adj(static_cast<size_t>(groups));
    for (const EditableTriangle& t : sm.triangles)
        for (int k = 0; k < 3; ++k) {
            const int a = weld[t.indices[k]], b = weld[t.indices[(k + 1) % 3]];
            if (a != b) { adj[size_t(a)].push_back(b); adj[size_t(b)].push_back(a); }
        }
    std::vector<Vector3> move(static_cast<size_t>(groups), Vector3::ZERO);
    applyDab(sm, dab, weld, adj, wpos, wnormal, move);
    if (dab.mirrorAxis >= 0 && dab.mirrorAxis <= 2) {
        SculptDab m = dab;
        m.center[size_t(dab.mirrorAxis)] = -m.center[size_t(dab.mirrorAxis)];
        m.delta[size_t(dab.mirrorAxis)] = -m.delta[size_t(dab.mirrorAxis)];
        applyDab(sm, m, weld, adj, wpos, wnormal, move);
    }
    int moved = 0;
    for (size_t i = 0; i < sm.vertices.size(); ++i) {
        const Vector3& m = move[size_t(weld[i])];
        if (m.squaredLength() > 0) { sm.vertices[i].position += m; ++moved; }
    }
    return Result::success(moved);
}

std::map<unsigned int, Vector3> morphOffsets(const EditableSubMesh& before, const EditableSubMesh& after, float epsilon)
{
    std::map<unsigned int, Vector3> out;
    const size_t n = std::min(before.vertices.size(), after.vertices.size());
    for (size_t i = 0; i < n; ++i) {
        const Vector3 d = after.vertices[i].position - before.vertices[i].position;
        if (d.squaredLength() > epsilon * epsilon) out[unsigned(i)] = d;
    }
    return out;
}

} // namespace ModelingOps
