/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "MapBaker.h"

#include <array>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

extern "C" {
#include "mikktspace.h"
}

namespace MapBaker {

using Ogre::Vector2;
using Ogre::Vector3;

// ---------------------------------------------------------------- ids

namespace {
struct MapName { MapType type; const char* id; };
const MapName kNames[] = {
    {MapType::NormalTangent, "normal"},   {MapType::NormalObject, "normal_object"},
    {MapType::AO, "ao"},                  {MapType::Position, "position"},
    {MapType::Thickness, "thickness"},    {MapType::Height, "height"},
    {MapType::MaterialId, "id"},          {MapType::Curvature, "curvature"},
};
} // namespace

QString mapId(MapType t)
{
    for (const MapName& n : kNames) if (n.type == t) return QString::fromLatin1(n.id);
    return {};
}

bool mapFromId(const QString& id, MapType* out)
{
    const QString k = id.trimmed().toLower();
    for (const MapName& n : kNames)
        if (k == QLatin1String(n.id)) { if (out) *out = n.type; return true; }
    return false;
}

QStringList allMapIds()
{
    QStringList l;
    for (const MapName& n : kNames) l << QString::fromLatin1(n.id);
    return l;
}

// ---------------------------------------------------------------- helpers

Vector3 normalAt(const Mesh& m, int tri, float u, float v, bool smooth)
{
    const uint32_t i0 = m.indices[size_t(tri) * 3], i1 = m.indices[size_t(tri) * 3 + 1],
                   i2 = m.indices[size_t(tri) * 3 + 2];
    if (smooth && m.normals.size() == m.positions.size()) {
        Vector3 n = m.normals[i0] * (1.0f - u - v) + m.normals[i1] * u + m.normals[i2] * v;
        if (n.squaredLength() > 1e-20f) { n.normalise(); return n; }
    }
    Vector3 n = (m.positions[i1] - m.positions[i0]).crossProduct(m.positions[i2] - m.positions[i0]);
    if (n.squaredLength() > 1e-30f) n.normalise();
    return n;
}

// ---------------------------------------------------------------- BVH

Bvh::Bvh(const Mesh& mesh) : m_mesh(mesh)
{
    const int n = int(mesh.indices.size() / 3);
    m_order.resize(size_t(n));
    m_centroid.resize(size_t(n));
    m_min = Vector3(1e30f, 1e30f, 1e30f);
    m_max = Vector3(-1e30f, -1e30f, -1e30f);
    for (int i = 0; i < n; ++i) {
        m_order[size_t(i)] = i;
        const Vector3& a = mesh.positions[mesh.indices[size_t(i) * 3]];
        const Vector3& b = mesh.positions[mesh.indices[size_t(i) * 3 + 1]];
        const Vector3& c = mesh.positions[mesh.indices[size_t(i) * 3 + 2]];
        m_centroid[size_t(i)] = (a + b + c) / 3.0f;
        for (const Vector3* p : {&a, &b, &c}) { m_min.makeFloor(*p); m_max.makeCeil(*p); }
    }
    if (n > 0) { m_nodes.reserve(size_t(n) * 2); build(0, n); }
}

int Bvh::build(int first, int count)
{
    const int idx = int(m_nodes.size());
    m_nodes.emplace_back();
    Vector3 lo(1e30f, 1e30f, 1e30f), hi(-1e30f, -1e30f, -1e30f);
    Vector3 clo = lo, chi = hi;
    for (int i = first; i < first + count; ++i) {
        const int t = m_order[size_t(i)];
        for (int k = 0; k < 3; ++k) {
            const Vector3& p = m_mesh.positions[m_mesh.indices[size_t(t) * 3 + size_t(k)]];
            lo.makeFloor(p); hi.makeCeil(p);
        }
        clo.makeFloor(m_centroid[size_t(t)]); chi.makeCeil(m_centroid[size_t(t)]);
    }
    m_nodes[size_t(idx)].lo = lo;
    m_nodes[size_t(idx)].hi = hi;
    if (count <= 4) {
        m_nodes[size_t(idx)].first = first;
        m_nodes[size_t(idx)].count = count;
        return idx;
    }
    const Vector3 ext = chi - clo;
    const int axis = (ext.x >= ext.y && ext.x >= ext.z) ? 0 : (ext.y >= ext.z ? 1 : 2);
    const int mid = count / 2;
    std::nth_element(m_order.begin() + first, m_order.begin() + first + mid,
                     m_order.begin() + first + count, [&](int a, int b) {
                         return m_centroid[size_t(a)][size_t(axis)] < m_centroid[size_t(b)][size_t(axis)];
                     });
    const int l = build(first, mid);
    const int r = build(first + mid, count - mid);
    m_nodes[size_t(idx)].left = l;
    m_nodes[size_t(idx)].right = r;
    return idx;
}

bool Bvh::intersectTri(int tri, const Vector3& o, const Vector3& d, float maxT, Hit* h) const
{
    const Vector3& a = m_mesh.positions[m_mesh.indices[size_t(tri) * 3]];
    const Vector3& b = m_mesh.positions[m_mesh.indices[size_t(tri) * 3 + 1]];
    const Vector3& c = m_mesh.positions[m_mesh.indices[size_t(tri) * 3 + 2]];
    const Vector3 e1 = b - a, e2 = c - a;
    const Vector3 p = d.crossProduct(e2);
    const float det = e1.dotProduct(p);
    if (std::fabs(det) < 1e-12f) return false; // parallel (two-sided: no culling)
    const float inv = 1.0f / det;
    const Vector3 s = o - a;
    const float u = s.dotProduct(p) * inv;
    if (u < 0.0f || u > 1.0f) return false;
    const Vector3 q = s.crossProduct(e1);
    const float v = d.dotProduct(q) * inv;
    if (v < 0.0f || u + v > 1.0f) return false;
    const float t = e2.dotProduct(q) * inv;
    if (t < 0.0f || t > maxT) return false;
    h->t = t; h->tri = tri; h->u = u; h->v = v;
    return true;
}

namespace {
bool slab(const Vector3& lo, const Vector3& hi, const Vector3& o, const Vector3& invD, float maxT)
{
    float t0 = 0.0f, t1 = maxT;
    for (int k = 0; k < 3; ++k) {
        float a = (lo[size_t(k)] - o[size_t(k)]) * invD[size_t(k)];
        float b = (hi[size_t(k)] - o[size_t(k)]) * invD[size_t(k)];
        if (a > b) std::swap(a, b);
        t0 = std::max(t0, a);
        t1 = std::min(t1, b);
        if (t0 > t1) return false;
    }
    return true;
}
} // namespace

bool Bvh::closest(const Vector3& o, const Vector3& d, float maxT, Hit* hit) const
{
    if (m_nodes.empty()) return false;
    const Vector3 invD(d.x != 0.0f ? 1.0f / d.x : 1e30f, d.y != 0.0f ? 1.0f / d.y : 1e30f,
                       d.z != 0.0f ? 1.0f / d.z : 1e30f);
    bool found = false;
    float best = maxT;
    int stack[64];
    int sp = 0;
    stack[sp++] = 0;
    while (sp > 0) {
        const Node& nd = m_nodes[size_t(stack[--sp])];
        if (!slab(nd.lo, nd.hi, o, invD, best)) continue;
        if (nd.left < 0) {
            for (int i = nd.first; i < nd.first + nd.count; ++i) {
                Hit h;
                if (intersectTri(m_order[size_t(i)], o, d, best, &h)) { best = h.t; *hit = h; found = true; }
            }
        } else if (sp < 62) {
            stack[sp++] = nd.left;
            stack[sp++] = nd.right;
        }
    }
    return found;
}

bool Bvh::occluded(const Vector3& o, const Vector3& d, float maxT) const
{
    Hit h;
    return closest(o, d, maxT, &h);
}

// ---------------------------------------------------------------- bake

namespace {

float radicalInverse2(uint32_t bits)
{
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return float(bits) * 2.3283064365386963e-10f;
}

void basisAround(const Vector3& n, Vector3* t, Vector3* b)
{
    const Vector3 up = std::fabs(n.y) < 0.99f ? Vector3(0, 1, 0) : Vector3(1, 0, 0);
    *t = up.crossProduct(n);
    t->normalise();
    *b = n.crossProduct(*t);
}


// ---------------------------------------------------------------- MikkTSpace

/// Per triangle-corner tangent + handedness from the reference MikkTSpace generator
/// (bitangent = sign * cross(normal, tangent), V up: same convention as the UV frame).
struct CornerTangents {
    std::vector<Vector3> t;  ///< 3 per triangle
    std::vector<float> sign; ///< 3 per triangle
    bool ok = false;
};

struct MikkCtx {
    const Mesh* mesh;
    bool smooth;
    CornerTangents* out;
};

Vector3 cornerNormal(const Mesh& m, int tri, int k, bool smooth)
{
    const uint32_t i0 = m.indices[size_t(tri) * 3], i1 = m.indices[size_t(tri) * 3 + 1],
                   i2 = m.indices[size_t(tri) * 3 + 2];
    if (smooth && m.normals.size() == m.positions.size()) {
        const Vector3 n = m.normals[k == 0 ? i0 : k == 1 ? i1 : i2];
        if (n.squaredLength() > 1e-20f) return n.normalisedCopy();
    }
    Vector3 n = (m.positions[i1] - m.positions[i0]).crossProduct(m.positions[i2] - m.positions[i0]);
    if (n.squaredLength() > 1e-30f) n.normalise();
    return n;
}

CornerTangents mikkTangents(const Mesh& m, bool smooth)
{
    CornerTangents r;
    if (m.uvs.size() != m.positions.size() || m.indices.size() < 3) return r;
    const size_t corners = m.indices.size() / 3 * 3;
    r.t.assign(corners, Vector3::ZERO);
    r.sign.assign(corners, 1.0f);
    MikkCtx ctx{&m, smooth, &r};

    SMikkTSpaceInterface itf{};
    itf.m_getNumFaces = [](const SMikkTSpaceContext* c) {
        return int(static_cast<const MikkCtx*>(c->m_pUserData)->mesh->indices.size() / 3);
    };
    itf.m_getNumVerticesOfFace = [](const SMikkTSpaceContext*, const int) { return 3; };
    itf.m_getPosition = [](const SMikkTSpaceContext* c, float out[], const int f, const int v) {
        const MikkCtx* x = static_cast<const MikkCtx*>(c->m_pUserData);
        const Vector3& p = x->mesh->positions[x->mesh->indices[size_t(f) * 3 + size_t(v)]];
        out[0] = p.x; out[1] = p.y; out[2] = p.z;
    };
    itf.m_getNormal = [](const SMikkTSpaceContext* c, float out[], const int f, const int v) {
        const MikkCtx* x = static_cast<const MikkCtx*>(c->m_pUserData);
        const Vector3 n = cornerNormal(*x->mesh, f, v, x->smooth);
        out[0] = n.x; out[1] = n.y; out[2] = n.z;
    };
    itf.m_getTexCoord = [](const SMikkTSpaceContext* c, float out[], const int f, const int v) {
        const MikkCtx* x = static_cast<const MikkCtx*>(c->m_pUserData);
        const Vector2& uv = x->mesh->uvs[x->mesh->indices[size_t(f) * 3 + size_t(v)]];
        out[0] = uv.x; out[1] = uv.y;
    };
    itf.m_setTSpaceBasic = [](const SMikkTSpaceContext* c, const float t[], const float sign, const int f, const int v) {
        CornerTangents* o = static_cast<const MikkCtx*>(c->m_pUserData)->out;
        o->t[size_t(f) * 3 + size_t(v)] = Vector3(t[0], t[1], t[2]);
        o->sign[size_t(f) * 3 + size_t(v)] = sign;
    };
    SMikkTSpaceContext sc{};
    sc.m_pInterface = &itf;
    sc.m_pUserData = &ctx;
    r.ok = genTangSpaceDefault(&sc) != 0;
    return r;
}

float aoAt(const Bvh& bvh, const Vector3& p, const Vector3& n, int samples, float dist, float eps)
{
    Vector3 t, b;
    basisAround(n, &t, &b);
    int blocked = 0;
    for (int i = 0; i < samples; ++i) {
        const float u = radicalInverse2(uint32_t(i));
        const float v = (float(i) + 0.5f) / float(samples);
        const float phi = 6.2831853f * u;
        const float sinT = std::sqrt(v), cosT = std::sqrt(1.0f - v);
        const Vector3 d = t * (std::cos(phi) * sinT) + b * (std::sin(phi) * sinT) + n * cosT;
        if (bvh.occluded(p + n * eps, d, dist)) ++blocked;
    }
    return 1.0f - float(blocked) / float(samples);
}

float triCurvature(const Mesh& m, int tri)
{
    if (m.normals.size() != m.positions.size()) return 0.0f;
    float k = 0.0f;
    for (int e = 0; e < 3; ++e) {
        const uint32_t a = m.indices[size_t(tri) * 3 + size_t(e)];
        const uint32_t b = m.indices[size_t(tri) * 3 + size_t((e + 1) % 3)];
        const Vector3 dp = m.positions[b] - m.positions[a];
        const float l2 = dp.squaredLength();
        if (l2 > 1e-20f) k += (m.normals[b] - m.normals[a]).dotProduct(dp) / l2;
    }
    return k / 3.0f; // ~ 1/R for a sphere: positive = convex
}

// Texels are kept as float RGBA all the way through (dilation included) and only
// quantised to 8 bit at the end, so an EXR / float result keeps full precision.
using Texel = std::array<float, 4>;

Texel pack(float r, float g, float b, float a = 1.0f)
{
    return {std::clamp(r, 0.0f, 1.0f), std::clamp(g, 0.0f, 1.0f), std::clamp(b, 0.0f, 1.0f), a};
}

Texel hashColour(int id)
{
    uint32_t h = uint32_t(id) * 2654435761u;
    return pack((64 + (h & 0x7F)) / 255.0f, (64 + ((h >> 8) & 0x7F)) / 255.0f, (64 + ((h >> 16) & 0x7F)) / 255.0f);
}

Texel defaultFor(MapType t)
{
    switch (t) {
    case MapType::NormalTangent: return pack(128 / 255.f, 128 / 255.f, 1.0f);
    case MapType::NormalObject:  return pack(128 / 255.f, 128 / 255.f, 128 / 255.f);
    case MapType::AO:            return pack(1.0f, 1.0f, 1.0f);
    case MapType::Height:
    case MapType::Curvature:     return pack(128 / 255.f, 128 / 255.f, 128 / 255.f);
    default:                     return pack(0.0f, 0.0f, 0.0f);
    }
}

struct TexelSurface { Vector3 pos, n, t, b; };

struct Ctx {
    const Mesh& low;
    const Mesh& high;
    const Bvh& bvh;
    const Options& opt;
    float cage, aoDist, eps, diag;
    Vector3 hmin, hext;
};

Texel shade(const Ctx& c, MapType type, const TexelSurface& s, const Hit& hit, const Vector3& hp)
{
    const Vector3 nh = normalAt(c.high, hit.tri, hit.u, hit.v, true);
    switch (type) {
    case MapType::NormalObject:
        return pack(nh.x * 0.5f + 0.5f, nh.y * 0.5f + 0.5f, nh.z * 0.5f + 0.5f);
    case MapType::NormalTangent: {
        Vector3 n(nh.dotProduct(s.t), nh.dotProduct(s.b), nh.dotProduct(s.n));
        if (n.squaredLength() > 1e-20f) n.normalise();
        const float g = c.opt.flipGreen ? -n.y : n.y;
        return pack(n.x * 0.5f + 0.5f, g * 0.5f + 0.5f, n.z * 0.5f + 0.5f);
    }
    case MapType::AO: {
        const float a = aoAt(c.bvh, hp, nh, std::max(1, c.opt.aoSamples), c.aoDist, c.eps);
        return pack(a, a, a);
    }
    case MapType::Position: {
        const Vector3 p = (hp - c.hmin);
        return pack(c.hext.x > 0 ? p.x / c.hext.x : 0.f, c.hext.y > 0 ? p.y / c.hext.y : 0.f,
                    c.hext.z > 0 ? p.z / c.hext.z : 0.f);
    }
    case MapType::Thickness: {
        Hit back;
        float th = 0.0f;
        if (c.bvh.closest(hp - nh * c.eps, -nh, c.aoDist, &back)) th = back.t / c.aoDist;
        return pack(th, th, th);
    }
    case MapType::Height: {
        const float h = (c.cage - hit.t) / c.cage * 0.5f + 0.5f;
        return pack(h, h, h);
    }
    case MapType::MaterialId: {
        const int id = size_t(hit.tri) < c.high.triMaterial.size() ? c.high.triMaterial[size_t(hit.tri)] : 0;
        return hashColour(id);
    }
    case MapType::Curvature: {
        const float k = triCurvature(c.high, hit.tri) * c.aoDist * 0.5f;
        const float v = std::clamp(k, -0.5f, 0.5f) + 0.5f;
        return pack(v, v, v);
    }
    }
    return pack(0.0f, 0.0f, 0.0f);
}

void dilate(std::vector<std::vector<float>*>& bufs, std::vector<uint8_t>& cov, int w, int h, int iterations)
{
    for (int it = 0; it < iterations; ++it) {
        std::vector<uint8_t> next = cov;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                if (cov[size_t(y) * size_t(w) + size_t(x)]) continue;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int nx = x + dx, ny = y + dy;
                        if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                        if (!cov[size_t(ny) * size_t(w) + size_t(nx)]) continue;
                        for (std::vector<float>* b : bufs)
                            std::copy_n(b->begin() + (size_t(ny) * size_t(w) + size_t(nx)) * 4, 4,
                                        b->begin() + (size_t(y) * size_t(w) + size_t(x)) * 4);
                        next[size_t(y) * size_t(w) + size_t(x)] = 1;
                        goto filled;
                    }
            filled:;
            }
        cov.swap(next);
    }
}

} // namespace

Result bake(const Mesh& low, const Mesh& high, const std::vector<MapType>& maps, const Options& options)
{
    Result r;
    if (maps.empty()) { r.error = QStringLiteral("no maps requested"); return r; }
    if (options.resolution < 8 || options.resolution > 16384) {
        r.error = QStringLiteral("resolution must be between 8 and 16384"); return r;
    }
    if (low.indices.size() < 3 || low.indices.size() % 3 != 0 || low.positions.empty()) {
        r.error = QStringLiteral("the low-poly mesh has no triangles"); return r;
    }
    if (high.indices.size() < 3 || high.indices.size() % 3 != 0 || high.positions.empty()) {
        r.error = QStringLiteral("the high-poly mesh has no triangles"); return r;
    }
    if (low.uvs.size() != low.positions.size()) {
        r.error = QStringLiteral("the low-poly mesh has no UVs (run `qtmesh uv --unwrap` first)"); return r;
    }
    for (uint32_t i : low.indices) if (i >= low.positions.size()) { r.error = QStringLiteral("low-poly index out of range"); return r; }
    for (uint32_t i : high.indices) if (i >= high.positions.size()) { r.error = QStringLiteral("high-poly index out of range"); return r; }

    const Bvh bvh(high);
    const Vector3 hext = bvh.boundsMax() - bvh.boundsMin();
    const float diag = std::max(hext.length(), 1e-6f);

    Options opt = options;
    Ctx c{low, high, bvh, opt,
          opt.cageDistance > 0 ? opt.cageDistance : 0.02f * diag,
          opt.aoDistance > 0 ? opt.aoDistance : 0.10f * diag,
          1e-4f * diag, diag, bvh.boundsMin(), hext};
    r.cageDistance = c.cage;

    const int N = opt.resolution;
    std::vector<MapType> uniq;
    for (MapType m : maps) if (std::find(uniq.begin(), uniq.end(), m) == uniq.end()) uniq.push_back(m);
    std::map<MapType, std::vector<float>> buf; // RGBA float, row 0 at the top
    for (MapType m : uniq) buf[m].assign(size_t(N) * size_t(N) * 4, 0.0f);
    std::vector<uint8_t> cov(size_t(N) * size_t(N), 0);
    std::vector<uint8_t> hitPix(size_t(N) * size_t(N), 0);

    const int nTri = int(low.indices.size() / 3);
    CornerTangents mikk;
    if (opt.tangents == TangentBasis::Mikk) mikk = mikkTangents(low, opt.averageNormals);
    r.tangentsUsed = mikk.ok ? TangentBasis::Mikk : TangentBasis::Uv;
    const int progressStep = std::max(1, nTri / 100);
    for (int tri = 0; tri < nTri; ++tri) {
        if (opt.progress && tri % progressStep == 0 && !opt.progress(0.95f * float(tri) / float(nTri))) {
            r.error = QStringLiteral("cancelled");
            return r;
        }
        const uint32_t ia = low.indices[size_t(tri) * 3], ib = low.indices[size_t(tri) * 3 + 1],
                       ic = low.indices[size_t(tri) * 3 + 2];
        // UV -> pixel space (V up in UV, row 0 at the top of the image).
        auto px = [&](const Vector2& uv) { return Vector2(uv.x * float(N), (1.0f - uv.y) * float(N)); };
        const Vector2 pa = px(low.uvs[ia]), pb = px(low.uvs[ib]), pc = px(low.uvs[ic]);
        const float det = (pb.x - pa.x) * (pc.y - pa.y) - (pc.x - pa.x) * (pb.y - pa.y);
        if (std::fabs(det) < 1e-12f) continue;

        // Tangent frame from the UV parametrisation (V up).
        const Vector3 &A = low.positions[ia], &B = low.positions[ib], &C = low.positions[ic];
        const Vector2 &ua = low.uvs[ia], &ub = low.uvs[ib], &uc = low.uvs[ic];
        const Vector3 dp1 = B - A, dp2 = C - A;
        const Vector2 du1 = ub - ua, du2 = uc - ua;
        const float ud = du1.x * du2.y - du2.x * du1.y;
        Vector3 faceT = Vector3::ZERO, faceB = Vector3::ZERO;
        if (std::fabs(ud) > 1e-20f) {
            const float inv = 1.0f / ud;
            faceT = (dp1 * du2.y - dp2 * du1.y) * inv;
            faceB = (dp2 * du1.x - dp1 * du2.x) * inv;
        }

        const int x0 = std::max(0, int(std::floor(std::min({pa.x, pb.x, pc.x}))));
        const int x1 = std::min(N - 1, int(std::ceil(std::max({pa.x, pb.x, pc.x}))));
        const int y0 = std::max(0, int(std::floor(std::min({pa.y, pb.y, pc.y}))));
        const int y1 = std::min(N - 1, int(std::ceil(std::max({pa.y, pb.y, pc.y}))));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const float qx = float(x) + 0.5f, qy = float(y) + 0.5f;
                const float w1 = ((qx - pa.x) * (pc.y - pa.y) - (pc.x - pa.x) * (qy - pa.y)) / det;
                const float w2 = ((pb.x - pa.x) * (qy - pa.y) - (qx - pa.x) * (pb.y - pa.y)) / det;
                const float w0 = 1.0f - w1 - w2;
                const float e = -1e-4f;
                if (w0 < e || w1 < e || w2 < e) continue;

                TexelSurface s;
                s.pos = A * w0 + B * w1 + C * w2;
                s.n = normalAt(low, tri, w1, w2, opt.averageNormals);
                if (mikk.ok) {
                    const size_t k0 = size_t(tri) * 3;
                    Vector3 mt = mikk.t[k0] * w0 + mikk.t[k0 + 1] * w1 + mikk.t[k0 + 2] * w2;
                    const float sg = mikk.sign[k0] * w0 + mikk.sign[k0 + 1] * w1 + mikk.sign[k0 + 2] * w2;
                    mt -= s.n * s.n.dotProduct(mt);
                    if (mt.squaredLength() < 1e-20f) {
                        basisAround(s.n, &mt, &s.b);
                    } else {
                        mt.normalise();
                        s.b = s.n.crossProduct(mt) * (sg < 0.0f ? -1.0f : 1.0f);
                    }
                    s.t = mt;
                } else {
                    Vector3 t = faceT - s.n * s.n.dotProduct(faceT);
                    if (t.squaredLength() < 1e-20f) basisAround(s.n, &t, &s.b);
                    t.normalise();
                    s.t = t;
                    Vector3 b = s.n.crossProduct(t);
                    if (b.dotProduct(faceB) < 0.0f) b = -b; // keep the UV handedness
                    s.b = b;
                }

                Hit hit;
                const bool got = bvh.closest(s.pos + s.n * c.cage, -s.n, 2.0f * c.cage, &hit);
                const size_t pix = size_t(y) * size_t(N) + size_t(x);
                if (!cov[pix]) {
                    ++r.texelsCovered;
                    if (got) ++r.texelsHit;
                } else if (got && !hitPix[pix]) {
                    ++r.texelsHit;
                }
                cov[pix] = 1;
                if (got) hitPix[pix] = 1;
                const Vector3 hp = s.pos + s.n * c.cage - s.n * hit.t;
                for (auto& kv : buf) {
                    const Texel t = got ? shade(c, kv.first, s, hit, hp) : defaultFor(kv.first);
                    std::copy(t.begin(), t.end(), kv.second.begin() + pix * 4);
                }
            }
    }

    std::vector<std::vector<float>*> bufs;
    for (auto& kv : buf) bufs.push_back(&kv.second);
    if (opt.progress) opt.progress(0.97f);
    dilate(bufs, cov, N, N, std::max(0, opt.paddingPixels));

    for (auto& kv : buf) {
        QImage im(N, N, QImage::Format_RGBA8888);
        im.fill(Qt::transparent);
        for (int y = 0; y < N; ++y) {
            uchar* row = im.scanLine(y);
            for (int x = 0; x < N; ++x)
                for (int k = 0; k < 4; ++k)
                    row[x * 4 + k] = uchar(std::lround(kv.second[(size_t(y) * size_t(N) + size_t(x)) * 4 + size_t(k)] * 255.0f));
        }
        r.maps[kv.first] = im;
        if (opt.keepFloat) r.floatMaps[kv.first] = std::move(kv.second);
    }
    return r;
}

namespace {
// Splits "Rock_low.001" into ("Rock", low). side: 0 none, 1 low, 2 high.
int sideOfName(const QString& name, QString* base)
{
    static const QRegularExpression re(
        QStringLiteral("^(.*?)[ _.\\-](low|lp|lowpoly|high|hp|highpoly)(?:[ _.\\-]?\\d+)?$"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = re.match(name.trimmed());
    if (!m.hasMatch() || m.captured(1).isEmpty()) return 0;
    *base = m.captured(1);
    const QString tag = m.captured(2).toLower();
    return tag.startsWith(QLatin1Char('l')) ? 1 : 2;
}
} // namespace

NamePairing pairByName(const std::vector<QString>& names)
{
    std::map<QString, NameGroup> byBase; // keyed lower-case so Rock_low pairs with rock_HIGH
    std::map<QString, QString> display;
    for (size_t i = 0; i < names.size(); ++i) {
        QString base;
        const int side = sideOfName(names[i], &base);
        if (!side) continue;
        const QString key = base.toLower();
        NameGroup& g = byBase[key];
        if (!display.count(key)) display[key] = base;
        (side == 1 ? g.low : g.high).push_back(int(i));
    }
    NamePairing out;
    for (auto& kv : byBase) {
        NameGroup g = kv.second;
        g.base = display[kv.first];
        if (!g.low.empty() && !g.high.empty()) out.groups.push_back(g);
        else out.unpaired << QStringLiteral("%1 (no %2)").arg(g.base, g.low.empty() ? QStringLiteral("low") : QStringLiteral("high"));
    }
    return out;
}

void appendMesh(Mesh& dst, const Mesh& src)
{
    const uint32_t base = uint32_t(dst.positions.size());
    const bool hadNormals = !dst.normals.empty() || dst.positions.empty();
    dst.positions.insert(dst.positions.end(), src.positions.begin(), src.positions.end());
    if (hadNormals && !src.normals.empty() && src.normals.size() == src.positions.size())
        dst.normals.insert(dst.normals.end(), src.normals.begin(), src.normals.end());
    else dst.normals.clear(); // mixed: fall back to face normals everywhere
    if (src.uvs.size() == src.positions.size()) dst.uvs.insert(dst.uvs.end(), src.uvs.begin(), src.uvs.end());
    else dst.uvs.resize(dst.positions.size(), Vector2::ZERO);
    for (uint32_t i : src.indices) dst.indices.push_back(base + i);
    dst.triMaterial.insert(dst.triMaterial.end(), src.triMaterial.begin(), src.triMaterial.end());
}

} // namespace MapBaker
