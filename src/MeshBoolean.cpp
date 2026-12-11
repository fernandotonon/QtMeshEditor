/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "MeshBoolean.h"

#include <algorithm>
#include <cmath>
#include <map>

#ifdef ENABLE_MANIFOLD
#include <manifold/manifold.h>
#endif

namespace MeshBoolean {

QString opId(Op op)
{
    switch (op) {
    case Op::Union: return QStringLiteral("union");
    case Op::Difference: return QStringLiteral("difference");
    case Op::Intersect: return QStringLiteral("intersect");
    }
    return {};
}

bool opFromId(const QString& id, Op* out)
{
    const QString k = id.trimmed().toLower();
    Op o;
    if (k == "union" || k == "add") o = Op::Union;
    else if (k == "difference" || k == "subtract" || k == "diff") o = Op::Difference;
    else if (k == "intersect" || k == "intersection") o = Op::Intersect;
    else return false;
    if (out) *out = o;
    return true;
}

#ifndef ENABLE_MANIFOLD

bool available() { return false; }
Result run(const Mesh&, const Mesh&, Op)
{
    Result r;
    r.error = QStringLiteral("booleans need a build with -DENABLE_MANIFOLD=ON");
    return r;
}

#else

bool available() { return true; }

namespace {

QString validate(const Mesh& m, const char* name)
{
    if (m.indices.size() < 4 * 3 || m.indices.size() % 3 != 0)
        return QStringLiteral("mesh %1 needs at least 4 triangles").arg(name);
    for (const Ogre::Vector3& p : m.positions)
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
            return QStringLiteral("mesh %1 has non-finite vertex positions").arg(name);
    for (uint32_t i : m.indices)
        if (i >= m.positions.size()) return QStringLiteral("mesh %1 has an out-of-range index").arg(name);
    return {};
}

// Build a manifold::MeshGL: 5 props (xyz + uv), triangles sorted into runs by material group.
manifold::MeshGL toGL(const Mesh& m, uint32_t operand, const std::map<std::pair<uint32_t, int>, uint32_t>& ids)
{
    manifold::MeshGL gl;
    gl.numProp = 5;
    gl.vertProperties.reserve(m.positions.size() * 5);
    for (size_t i = 0; i < m.positions.size(); ++i) {
        gl.vertProperties.push_back(m.positions[i].x);
        gl.vertProperties.push_back(m.positions[i].y);
        gl.vertProperties.push_back(m.positions[i].z);
        const Ogre::Vector2 uv = m.uvs.size() == m.positions.size() ? m.uvs[i] : Ogre::Vector2::ZERO;
        gl.vertProperties.push_back(uv.x);
        gl.vertProperties.push_back(uv.y);
    }
    const size_t nTri = m.indices.size() / 3;
    std::vector<size_t> order(nTri);
    for (size_t i = 0; i < nTri; ++i) order[i] = i;
    auto grp = [&](size_t t) { return t < m.triGroup.size() ? m.triGroup[t] : 0; };
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return grp(a) < grp(b); });
    int cur = 0;
    for (size_t k = 0; k < nTri; ++k) {
        const size_t t = order[k];
        if (k == 0 || grp(t) != cur) {
            cur = grp(t);
            gl.runIndex.push_back(uint32_t(k * 3));
            gl.runOriginalID.push_back(ids.at({operand, cur}));
        }
        for (int c = 0; c < 3; ++c) gl.triVerts.push_back(m.indices[t * 3 + size_t(c)]);
    }
    gl.runIndex.push_back(uint32_t(nTri * 3));
    gl.Merge(); // weld coincident positions; UV-seam duplicates stay distinct property verts
    return gl;
}

QString describe(manifold::Manifold::Error e, const char* which)
{
    using E = manifold::Manifold::Error;
    switch (e) {
    case E::NotManifold:
        return QStringLiteral("mesh %1 is not a closed manifold (holes or edges shared by >2 faces) — "
                              "run `qtmesh fix`/validate on it first").arg(which);
    case E::NonFiniteVertex: return QStringLiteral("mesh %1 has non-finite vertices").arg(which);
    case E::VertexOutOfBounds: return QStringLiteral("mesh %1 has an out-of-range index").arg(which);
    default: return QStringLiteral("mesh %1 was rejected by the boolean engine (code %2)").arg(which).arg(int(e));
    }
}

} // namespace

Result run(const Mesh& a, const Mesh& b, Op op)
{
    Result r;
    QString e = validate(a, "A");
    if (e.isEmpty()) e = validate(b, "B");
    if (!e.isEmpty()) { r.error = e; return r; }

    // One reserved original-ID per (operand, material group).
    std::map<std::pair<uint32_t, int>, uint32_t> ids;
    auto collect = [&](const Mesh& m, uint32_t operand) {
        const size_t nTri = m.indices.size() / 3;
        for (size_t t = 0; t < nTri; ++t) ids[{operand, t < m.triGroup.size() ? m.triGroup[t] : 0}] = 0;
    };
    collect(a, 0);
    collect(b, 1);
    uint32_t next = manifold::Manifold::ReserveIDs(uint32_t(ids.size()));
    std::map<uint32_t, std::pair<uint32_t, int>> reverse;
    for (auto& kv : ids) { kv.second = next++; reverse[kv.second] = kv.first; }

    const manifold::Manifold ma(toGL(a, 0, ids)), mb(toGL(b, 1, ids));
    if (ma.Status() != manifold::Manifold::Error::NoError) { r.error = describe(ma.Status(), "A"); return r; }
    if (mb.Status() != manifold::Manifold::Error::NoError) { r.error = describe(mb.Status(), "B"); return r; }

    manifold::OpType mop = manifold::OpType::Add;
    if (op == Op::Difference) mop = manifold::OpType::Subtract;
    else if (op == Op::Intersect) mop = manifold::OpType::Intersect;
    const manifold::Manifold out = ma.Boolean(mb, mop);
    if (out.Status() != manifold::Manifold::Error::NoError) { r.error = describe(out.Status(), "result"); return r; }
    if (out.IsEmpty()) { r.error = QStringLiteral("the %1 is empty (the meshes do not overlap that way)").arg(opId(op)); return r; }

    const manifold::MeshGL gl = out.GetMeshGL();
    const size_t np = gl.numProp, nv = gl.vertProperties.size() / np;
    r.mesh.positions.resize(nv);
    const bool hasUv = np >= 5;
    if (hasUv) r.mesh.uvs.resize(nv);
    for (size_t i = 0; i < nv; ++i) {
        r.mesh.positions[i] = Ogre::Vector3(gl.vertProperties[i * np], gl.vertProperties[i * np + 1], gl.vertProperties[i * np + 2]);
        if (hasUv) r.mesh.uvs[i] = Ogre::Vector2(gl.vertProperties[i * np + 3], gl.vertProperties[i * np + 4]);
    }
    r.mesh.indices.assign(gl.triVerts.begin(), gl.triVerts.end());
    const size_t nTri = r.mesh.indices.size() / 3;
    r.mesh.triGroup.assign(nTri, 0);
    r.mesh.triOperand.assign(nTri, 0);
    for (size_t run = 0; run + 1 < gl.runIndex.size() && run < gl.runOriginalID.size(); ++run) {
        const auto it = reverse.find(gl.runOriginalID[run]);
        if (it == reverse.end()) continue;
        for (size_t k = gl.runIndex[run] / 3; k < gl.runIndex[run + 1] / 3 && k < nTri; ++k) {
            r.mesh.triOperand[k] = uint8_t(it->second.first);
            r.mesh.triGroup[k] = it->second.second;
        }
    }
    return r;
}

#endif // ENABLE_MANIFOLD

} // namespace MeshBoolean
