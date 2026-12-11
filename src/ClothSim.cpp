/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "ClothSim.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <tuple>

namespace ClothSim {

using Ogre::Vector3;

namespace {

struct Constraint { int a, b; float rest; float compliance; };

bool finite(const Vector3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// Push p out of the collider; returns the contact normal (zero = no contact).
Vector3 resolve(const Collider& c, Vector3& p, float skin)
{
    switch (c.type) {
    case Collider::Type::Sphere: {
        const Vector3 d = p - c.center;
        const float len = d.length(), r = c.radius + skin;
        if (len >= r) return Vector3::ZERO;
        const Vector3 n = len > 1e-9f ? d / len : Vector3(0, 1, 0);
        p = c.center + n * r;
        return n;
    }
    case Collider::Type::Plane: {
        const float dist = c.normal.dotProduct(p) - c.offset;
        if (dist >= skin) return Vector3::ZERO;
        p += c.normal * (skin - dist);
        return c.normal;
    }
    case Collider::Type::Capsule: {
        const Vector3 ab = c.end - c.center;
        const float l2 = ab.squaredLength();
        const float t = l2 > 1e-12f ? std::clamp((p - c.center).dotProduct(ab) / l2, 0.0f, 1.0f) : 0.0f;
        const Vector3 q = c.center + ab * t;
        const Vector3 d = p - q;
        const float len = d.length(), r = c.radius + skin;
        if (len >= r) return Vector3::ZERO;
        const Vector3 n = len > 1e-9f ? d / len : Vector3(0, 1, 0);
        p = q + n * r;
        return n;
    }
    }
    return Vector3::ZERO;
}

} // namespace

Result simulate(const Cloth& cloth, const std::vector<Collider>& colliders, const Settings& s)
{
    Result r;
    const size_t nOrig = cloth.positions.size();
    if (nOrig < 3 || cloth.indices.size() < 3 || cloth.indices.size() % 3 != 0) { r.error = QStringLiteral("the cloth mesh has no triangles"); return r; }
    for (const Vector3& p : cloth.positions) if (!finite(p)) { r.error = QStringLiteral("the cloth has non-finite vertices"); return r; }
    for (uint32_t i : cloth.indices) if (i >= nOrig) { r.error = QStringLiteral("cloth index out of range"); return r; }
    for (uint32_t p : cloth.pinned) if (p >= nOrig) { r.error = QStringLiteral("pinned vertex index out of range"); return r; }
    if (s.frames < 1 || s.frames > 100000) { r.error = QStringLiteral("frames must be between 1 and 100000"); return r; }
    if (!(s.fps > 0 && s.fps <= 240)) { r.error = QStringLiteral("fps must be in (0, 240]"); return r; }
    if (s.substeps < 1 || s.substeps > 64 || s.iterations < 1 || s.iterations > 64) { r.error = QStringLiteral("substeps and iterations must be in 1..64"); return r; }
    if (s.stretchCompliance < 0 || s.bendCompliance < 0) { r.error = QStringLiteral("compliance must be >= 0"); return r; }

    // Weld by position (tolerance relative to the cloth size).
    Vector3 lo = cloth.positions[0], hi = lo;
    for (const Vector3& p : cloth.positions) { lo.makeFloor(p); hi.makeCeil(p); }
    const float eps = std::max((hi - lo).length() * 1e-6f, 1e-9f);
    std::map<std::tuple<long, long, long>, int> ids;
    std::vector<int> particleOf(nOrig);
    std::vector<Vector3> pos;
    for (size_t i = 0; i < nOrig; ++i) {
        const Vector3& p = cloth.positions[i];
        const auto key = std::make_tuple(std::lround(p.x / eps), std::lround(p.y / eps), std::lround(p.z / eps));
        auto it = ids.find(key);
        if (it == ids.end()) { it = ids.emplace(key, int(pos.size())).first; pos.push_back(p); }
        particleOf[i] = it->second;
    }
    const size_t n = pos.size();
    std::vector<uint8_t> pin(n, 0);
    for (uint32_t p : cloth.pinned) pin[size_t(particleOf[p])] = 1;

    // Constraints.
    std::vector<Constraint> cons;
    std::map<std::pair<int, int>, int> edgeOpposite; // edge -> opposite vertex of its first triangle
    std::set<std::pair<int, int>> stretchSeen;
    auto addDist = [&](int a, int b, float compliance) {
        if (a == b) return;
        cons.push_back({a, b, (pos[size_t(a)] - pos[size_t(b)]).length(), compliance});
    };
    for (size_t t = 0; t + 2 < cloth.indices.size(); t += 3) {
        int v[3] = {particleOf[cloth.indices[t]], particleOf[cloth.indices[t + 1]], particleOf[cloth.indices[t + 2]]};
        if (v[0] == v[1] || v[1] == v[2] || v[0] == v[2]) continue;
        for (int k = 0; k < 3; ++k) {
            const int a = v[k], b = v[(k + 1) % 3], opp = v[(k + 2) % 3];
            const auto e = std::make_pair(std::min(a, b), std::max(a, b));
            if (stretchSeen.insert(e).second) addDist(e.first, e.second, s.stretchCompliance);
            auto it = edgeOpposite.find(e);
            if (it == edgeOpposite.end()) edgeOpposite[e] = opp;
            else if (it->second != opp) addDist(it->second, opp, s.bendCompliance);
        }
    }

    std::vector<Vector3> vel(n, Vector3::ZERO), pred(n);
    const float dt = 1.0f / (s.fps * float(s.substeps));
    const Vector3 acc = s.gravity + s.wind;
    std::vector<float> lambda(cons.size());

    auto capture = [&]() {
        std::vector<Vector3> f(nOrig);
        for (size_t i = 0; i < nOrig; ++i) f[i] = pos[size_t(particleOf[i])];
        r.frames.push_back(std::move(f));
    };
    capture();
    for (int frame = 1; frame < s.frames; ++frame) {
        for (int sub = 0; sub < s.substeps; ++sub) {
            for (size_t i = 0; i < n; ++i) {
                if (pin[i]) { pred[i] = pos[i]; continue; }
                vel[i] += acc * dt;
                pred[i] = pos[i] + vel[i] * dt;
            }
            std::fill(lambda.begin(), lambda.end(), 0.0f);
            for (int it = 0; it < s.iterations; ++it) {
                for (size_t ci = 0; ci < cons.size(); ++ci) {
                    const Constraint& c = cons[ci];
                    const float wa = pin[size_t(c.a)] ? 0.0f : 1.0f, wb = pin[size_t(c.b)] ? 0.0f : 1.0f;
                    if (wa + wb == 0.0f) continue;
                    Vector3 d = pred[size_t(c.a)] - pred[size_t(c.b)];
                    const float len = d.length();
                    if (len < 1e-9f) continue;
                    const float alpha = c.compliance / (dt * dt);
                    const float dl = (-(len - c.rest) - alpha * lambda[ci]) / (wa + wb + alpha);
                    lambda[ci] += dl;
                    d /= len;
                    pred[size_t(c.a)] += d * (dl * wa);
                    pred[size_t(c.b)] -= d * (dl * wb);
                }
                for (size_t i = 0; i < n; ++i) {
                    if (pin[i]) continue;
                    for (const Collider& col : colliders) resolve(col, pred[i], s.thickness);
                }
            }
            for (size_t i = 0; i < n; ++i) {
                if (pin[i]) { vel[i] = Vector3::ZERO; continue; }
                vel[i] = (pred[i] - pos[i]) / dt;
                vel[i] *= (1.0f - s.damping);
                // Friction: bleed tangential speed while in contact (skin-deep probe).
                for (const Collider& col : colliders) {
                    Vector3 probe = pred[i];
                    const Vector3 nrm = resolve(col, probe, s.thickness * 1.5f);
                    if (nrm.squaredLength() > 0) {
                        const Vector3 vn = nrm * vel[i].dotProduct(nrm);
                        vel[i] = vn + (vel[i] - vn) * (1.0f - s.friction * 0.1f);
                    }
                }
                pos[i] = pred[i];
            }
        }
        for (const Vector3& p : pos) if (!finite(p)) { r.error = QStringLiteral("the cloth simulation diverged — try more substeps or iterations"); return r; }
        capture();
    }
    return r;
}

} // namespace ClothSim
