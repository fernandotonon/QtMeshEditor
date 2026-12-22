/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "ProceduralTools.h"

#include <algorithm>
#include <cmath>
#include <random>

namespace ProceduralTools {

using Ogre::Quaternion;
using Ogre::Vector2;
using Ogre::Vector3;

namespace {
double signedVolume(const EditableSubMesh& sm)
{
    double v = 0;
    for (const EditableTriangle& t : sm.triangles)
        v += double(sm.vertices[t.indices[0]].position.dotProduct(sm.vertices[t.indices[1]].position.crossProduct(sm.vertices[t.indices[2]].position))) / 6.0;
    return v;
}
void flip(EditableSubMesh& sm) { for (EditableTriangle& t : sm.triangles) std::swap(t.indices[1], t.indices[2]); }
EditableVertex vert(const Vector3& p, float u, float v)
{
    EditableVertex e; e.position = p; e.uv = Vector2(u, v); e.hasUV = true; return e;
}
} // namespace

MeshResult lathe(const std::vector<Vector2>& profile, int segments, float angleDeg)
{
    MeshResult r;
    if (profile.size() < 2) { r.error = QStringLiteral("the profile needs at least 2 points"); return r; }
    if (segments < 3 || segments > 512) { r.error = QStringLiteral("segments must be between 3 and 512"); return r; }
    if (!(angleDeg > 0.0f && angleDeg <= 360.0f)) { r.error = QStringLiteral("angle must be in (0, 360]"); return r; }
    std::vector<Vector2> prof = profile;
    for (Vector2& p : prof) {
        if (p.x < 0.0f && p.x > -1e-5f) p.x = 0.0f; // float noise from sin(pi) etc.
        if (p.x < 0.0f || !std::isfinite(p.x) || !std::isfinite(p.y)) { r.error = QStringLiteral("profile x (distance from the axis) must be >= 0 and finite"); return r; }
    }
    const bool closed = angleDeg >= 359.999f;
    const int rings = closed ? segments : segments + 1;
    const float step = angleDeg * 3.14159265f / 180.0f / float(segments);
    for (int i = 0; i < rings; ++i) {
        const float a = float(i) * step;
        for (size_t j = 0; j < prof.size(); ++j)
            r.mesh.vertices.push_back(vert(Vector3(prof[j].x * std::cos(a), prof[j].y, prof[j].x * std::sin(a)),
                                           float(i) / float(segments), float(j) / float(prof.size() - 1)));
    }
    const unsigned np = unsigned(prof.size());
    for (int i = 0; i < segments; ++i) {
        const unsigned i0 = unsigned(i), i1 = unsigned(closed ? (i + 1) % segments : i + 1);
        for (unsigned j = 0; j + 1 < np; ++j) {
            const unsigned a = i0 * np + j, b = i1 * np + j, c = i1 * np + j + 1, d = i0 * np + j + 1;
            if (prof[j].x < 1e-7f && prof[j + 1].x < 1e-7f) continue; // on the axis: degenerate
            r.mesh.triangles.push_back({{a, c, b}});
            r.mesh.triangles.push_back({{a, d, c}});
        }
    }
    // Remove degenerate triangles produced when a profile end sits on the axis.
    std::vector<EditableTriangle> keep;
    for (const EditableTriangle& t : r.mesh.triangles) {
        const Vector3 n = (r.mesh.vertices[t.indices[1]].position - r.mesh.vertices[t.indices[0]].position)
                              .crossProduct(r.mesh.vertices[t.indices[2]].position - r.mesh.vertices[t.indices[0]].position);
        if (n.squaredLength() > 1e-14f) keep.push_back(t);
    }
    r.mesh.triangles = std::move(keep);
    if (r.mesh.triangles.empty()) { r.error = QStringLiteral("the profile produced no surface"); return r; }
    if (closed && signedVolume(r.mesh) < 0) flip(r.mesh);
    return r;
}

std::vector<Vector3> sampleCurve(const std::vector<Vector3>& cp, int samples, bool closed)
{
    std::vector<Vector3> out;
    const int n = int(cp.size());
    if (n < 2 || samples < 1) return cp;
    auto at = [&](int i) { return closed ? cp[size_t(((i % n) + n) % n)] : cp[size_t(std::clamp(i, 0, n - 1))]; };
    const int spans = closed ? n : n - 1;
    for (int s = 0; s < spans; ++s)
        for (int k = 0; k < samples; ++k) {
            const float t = float(k) / float(samples), t2 = t * t, t3 = t2 * t;
            const Vector3 p0 = at(s - 1), p1 = at(s), p2 = at(s + 1), p3 = at(s + 2);
            out.push_back(((p1 * 2.0f) + (p2 - p0) * t + (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * t2 + (p1 * 3.0f - p0 - p2 * 3.0f + p3) * t3) * 0.5f);
        }
    if (!closed) out.push_back(cp.back());
    return out;
}

MeshResult sweep(const std::vector<Vector2>& profile, const std::vector<Vector3>& path, bool closedProfile, bool closedPath,
                 float startScale, float endScale)
{
    MeshResult r;
    if (profile.size() < 2) { r.error = QStringLiteral("the profile needs at least 2 points"); return r; }
    if (path.size() < 2) { r.error = QStringLiteral("the path needs at least 2 points"); return r; }
    const size_t np = profile.size(), nPath = path.size();
    // Parallel-transport frames.
    std::vector<Vector3> T(nPath), N(nPath), B(nPath);
    for (size_t i = 0; i < nPath; ++i) {
        Vector3 t = closedPath ? path[(i + 1) % nPath] - path[(i + nPath - 1) % nPath]
                               : path[std::min(i + 1, nPath - 1)] - path[i == 0 ? 0 : i - 1];
        if (t.squaredLength() < 1e-20f) { r.error = QStringLiteral("the path has coincident points"); return r; }
        t.normalise();
        T[i] = t;
    }
    Vector3 up = std::fabs(T[0].y) < 0.99f ? Vector3(0, 1, 0) : Vector3(1, 0, 0);
    N[0] = up.crossProduct(T[0]); N[0].normalise();
    B[0] = T[0].crossProduct(N[0]);
    for (size_t i = 1; i < nPath; ++i) {
        const Quaternion q = T[i - 1].getRotationTo(T[i]);
        N[i] = q * N[i - 1]; B[i] = q * B[i - 1];
    }
    const size_t rings = nPath;
    for (size_t i = 0; i < rings; ++i) {
        const float s = startScale + (endScale - startScale) * float(i) / float(std::max<size_t>(1, nPath - 1));
        for (size_t j = 0; j < np; ++j)
            r.mesh.vertices.push_back(vert(path[i] + N[i] * (profile[j].x * s) + B[i] * (profile[j].y * s),
                                           float(i) / float(nPath - 1), float(j) / float(np - 1)));
    }
    const size_t spansI = closedPath ? rings : rings - 1;
    const size_t spansJ = closedProfile ? np : np - 1;
    for (size_t i = 0; i < spansI; ++i) {
        const size_t i1 = (i + 1) % rings;
        for (size_t j = 0; j < spansJ; ++j) {
            const size_t j1 = (j + 1) % np;
            const unsigned a = unsigned(i * np + j), b = unsigned(i1 * np + j), c = unsigned(i1 * np + j1), d = unsigned(i * np + j1);
            r.mesh.triangles.push_back({{a, b, c}});
            r.mesh.triangles.push_back({{a, c, d}});
        }
    }
    // Caps for an open path with a closed profile (fan around the centroid).
    if (closedProfile && !closedPath) {
        for (int end = 0; end < 2; ++end) {
            const size_t ring = end == 0 ? 0 : rings - 1;
            Vector3 c = Vector3::ZERO;
            for (size_t j = 0; j < np; ++j) c += r.mesh.vertices[ring * np + j].position;
            c /= float(np);
            r.mesh.vertices.push_back(vert(c, 0.5f, 0.5f));
            const unsigned ci = unsigned(r.mesh.vertices.size() - 1);
            for (size_t j = 0; j < np; ++j) {
                const unsigned a = unsigned(ring * np + j), b = unsigned(ring * np + (j + 1) % np);
                if (end == 0) r.mesh.triangles.push_back({{ci, a, b}}); else r.mesh.triangles.push_back({{ci, b, a}});
            }
        }
    }
    if (closedProfile && signedVolume(r.mesh) < 0) flip(r.mesh);
    return r;
}

std::vector<Placement> scatter(const EditableSubMesh& sm, const ScatterOptions& opt)
{
    std::vector<Placement> out;
    if (sm.triangles.empty() || opt.count <= 0) return out;
    std::vector<uint32_t> tris;
    if (opt.faces.empty()) for (uint32_t t = 0; t < sm.triangles.size(); ++t) tris.push_back(t);
    else for (uint32_t t : opt.faces) if (t < sm.triangles.size()) tris.push_back(t);
    if (tris.empty()) return out;
    std::vector<double> cum;
    double total = 0;
    for (uint32_t t : tris) {
        const auto& i = sm.triangles[t].indices;
        total += double((sm.vertices[i[1]].position - sm.vertices[i[0]].position).crossProduct(sm.vertices[i[2]].position - sm.vertices[i[0]].position).length()) * 0.5;
        cum.push_back(total);
    }
    if (total <= 0) return out;
    std::mt19937 rng(opt.seed);   // NOSONAR(cpp:S2245): deterministic, seeded scatter placement - not a security context
    std::uniform_real_distribution<float> uni(0.0f, 1.0f);
    const float d2 = opt.minDistance * opt.minDistance;
    const int maxTries = opt.count * 30;
    for (int tries = 0; tries < maxTries && int(out.size()) < opt.count; ++tries) {
        const double pick = double(uni(rng)) * total;
        const size_t k = size_t(std::lower_bound(cum.begin(), cum.end(), pick) - cum.begin());
        const auto& i = sm.triangles[tris[std::min(k, tris.size() - 1)]].indices;
        float u = uni(rng), v = uni(rng);
        if (u + v > 1.0f) { u = 1.0f - u; v = 1.0f - v; }
        const Vector3 &a = sm.vertices[i[0]].position, &b = sm.vertices[i[1]].position, &c = sm.vertices[i[2]].position;
        Placement p;
        p.position = a + (b - a) * u + (c - a) * v;
        if (d2 > 0) { bool close = false; for (const Placement& q : out) if ((q.position - p.position).squaredLength() < d2) { close = true; break; } if (close) continue; }
        Vector3 n = (b - a).crossProduct(c - a);
        if (n.squaredLength() > 1e-20f) n.normalise(); else n = Vector3(0, 1, 0);
        if (!opt.alignToNormal) n = Vector3(0, 1, 0);
        Quaternion q = Vector3(0, 1, 0).getRotationTo(n);
        if (opt.tiltJitterDeg > 0) {
            const float tilt = opt.tiltJitterDeg * 3.14159265f / 180.0f * uni(rng), dir = 6.2831853f * uni(rng);
            q = q * Quaternion(Ogre::Radian(tilt), Vector3(std::cos(dir), 0, std::sin(dir)));
        }
        if (opt.yawJitterDeg > 0) q = q * Quaternion(Ogre::Radian(opt.yawJitterDeg * 3.14159265f / 180.0f * uni(rng)), Vector3(0, 1, 0));
        p.orientation = q;
        p.scale = opt.minScale + (opt.maxScale - opt.minScale) * uni(rng);
        out.push_back(p);
    }
    return out;
}

} // namespace ProceduralTools
