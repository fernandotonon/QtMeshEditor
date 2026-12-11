/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "MeshBooleanOps.h"

#include "EditableMesh.h"
#include "PartOpsMesh.h"

#include <OgreEntity.h>
#include <OgreMesh.h>
#include <OgreSceneNode.h>

#include <atomic>
#include <map>

namespace MeshBooleanOps {

bool read(Ogre::Entity* entity, Input* out, QString* error)
{
    if (!entity || !entity->getMesh()) { *error = QStringLiteral("no mesh"); return false; }
    if (entity->hasSkeleton()) {
        *error = QStringLiteral("'%1' is skinned — a boolean would discard its skin weights; "
                                "remove the skeleton or boolean a static copy").arg(QString::fromStdString(entity->getName()));
        return false;
    }
    EditableMesh em;
    if (!em.loadFromEntity(entity)) { *error = QStringLiteral("could not read the mesh geometry"); return false; }
    Ogre::Matrix4 xf = Ogre::Matrix4::IDENTITY;
    if (entity->getParentSceneNode()) xf = entity->getParentSceneNode()->_getFullTransform();

    std::map<std::string, int> ids;
    for (const EditableSubMesh& sm : em.subMeshes()) {
        const uint32_t base = uint32_t(out->mesh.positions.size());
        for (const EditableVertex& v : sm.vertices) {
            out->mesh.positions.push_back(xf * v.position);
            out->mesh.uvs.push_back(v.hasUV ? v.uv : Ogre::Vector2::ZERO);
        }
        auto it = ids.find(sm.materialName);
        if (it == ids.end()) {
            it = ids.emplace(sm.materialName, int(ids.size())).first;
            out->materials.push_back(sm.materialName);
        }
        for (const EditableTriangle& t : sm.triangles) {
            for (int k = 0; k < 3; ++k) out->mesh.indices.push_back(base + t.indices[k]);
            out->mesh.triGroup.push_back(it->second);
        }
    }
    if (out->mesh.indices.empty()) { *error = QStringLiteral("the mesh has no triangles"); return false; }
    return true;
}

bool buildSubMeshes(const MeshBoolean::Result& r, const Input& a, const Input& b,
                    const Ogre::Matrix4& inverse, std::vector<EditableSubMesh>* out)
{
    std::map<std::string, EditableSubMesh> byMat;
    std::map<std::string, std::map<uint32_t, uint32_t>> remap;
    std::vector<std::string> order;
    const size_t nTri = r.mesh.indices.size() / 3;
    for (size_t t = 0; t < nTri; ++t) {
        const Input& src = r.mesh.triOperand[t] == 0 ? a : b;
        const int g = r.mesh.triGroup[t];
        const std::string mat = (g >= 0 && size_t(g) < src.materials.size()) ? src.materials[size_t(g)] : std::string();
        auto it = byMat.find(mat);
        if (it == byMat.end()) { it = byMat.emplace(mat, EditableSubMesh{}).first; it->second.materialName = mat; order.push_back(mat); }
        EditableSubMesh& sm = it->second;
        EditableTriangle tri;
        for (int c = 0; c < 3; ++c) {
            const uint32_t vi = r.mesh.indices[t * 3 + size_t(c)];
            auto& rm = remap[mat];
            auto f = rm.find(vi);
            if (f == rm.end()) {
                EditableVertex v;
                v.position = inverse * r.mesh.positions[vi];
                if (!r.mesh.uvs.empty()) { v.uv = r.mesh.uvs[vi]; v.hasUV = true; }
                f = rm.emplace(vi, uint32_t(sm.vertices.size())).first;
                sm.vertices.push_back(v);
            }
            tri.indices[c] = f->second;
        }
        sm.triangles.push_back(tri);
    }
    for (const std::string& m : order) out->push_back(std::move(byMat[m]));
    return !out->empty();
}

SceneOps::Plan plan(Ogre::Entity* a, Ogre::Entity* b, MeshBoolean::Op op)
{
    SceneOps::Plan p;
    if (!a || !b) { p.error = QStringLiteral("two meshes are required"); return p; }
    if (a == b) { p.error = QStringLiteral("choose two different meshes"); return p; }
    Input ia, ib;
    QString e;
    if (!read(a, &ia, &e)) { p.error = QStringLiteral("A: ") + e; return p; }
    if (!read(b, &ib, &e)) { p.error = QStringLiteral("B: ") + e; return p; }
    const MeshBoolean::Result r = MeshBoolean::run(ia.mesh, ib.mesh, op);
    if (!r.ok()) { p.error = r.error; return p; }
    Ogre::Matrix4 inv = Ogre::Matrix4::IDENTITY;
    if (a->getParentSceneNode()) inv = Ogre::Matrix4(a->getParentSceneNode()->_getFullTransform().inverse());
    std::vector<EditableSubMesh> subs;
    if (!buildSubMeshes(r, ia, ib, inv, &subs)) { p.error = QStringLiteral("the result has no geometry"); return p; }
    static std::atomic<int> counter{0};
    const std::string name = "Boolean_" + a->getName() + "_" + std::to_string(++counter);
    Ogre::MeshPtr mesh = PartOpsMesh::buildMesh(subs, name, QString(), {}, /*recomputeNormals=*/true);
    if (!mesh) { p.error = QStringLiteral("could not build the result mesh"); return p; }
    SceneOps::Swap s;
    s.entityName = a->getName();
    s.before = a->getMesh();
    s.after = mesh;
    p.swaps.push_back(std::move(s));
    p.ok = true;
    return p;
}

} // namespace MeshBooleanOps
