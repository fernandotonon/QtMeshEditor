/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "ModelingScene.h"

#include "ModelingOps.h"
#include "PartOpsMesh.h"

#include <OgreEntity.h>
#include <OgreMesh.h>

#include <QJsonArray>

#include <atomic>
#include <cmath>

namespace ModelingScene {

QStringList opIds()
{
    return {QStringLiteral("inset"), QStringLiteral("bridge"), QStringLiteral("solidify"),
            QStringLiteral("symmetrize"), QStringLiteral("proportional_move"), QStringLiteral("weighted_normals"),
            QStringLiteral("auto_smooth"), QStringLiteral("sculpt"), QStringLiteral("voxel_remesh"), QStringLiteral("bisect")};
}

namespace {

bool uintList(const QJsonValue& v, std::vector<uint32_t>* out)
{
    if (!v.isArray()) return false;
    for (const QJsonValue& e : v.toArray()) {
        const double d = e.toDouble(-1);
        if (!e.isDouble() || d < 0 || d != std::floor(d) || d > 4e9) return false;
        out->push_back(uint32_t(d));
    }
    return true;
}

int axisOf(const QJsonValue& v, int fallback)
{
    if (v.isDouble()) { const int a = v.toInt(-1); return (a >= 0 && a <= 2) ? a : -1; }
    const QString s = v.toString().toLower();
    if (s == "x") return 0;
    if (s == "y") return 1;
    if (s == "z") return 2;
    return v.isUndefined() ? fallback : -1;
}

float num(const QJsonObject& o, const char* k, float d);

bool normalsOp(const QString& op) { return op == QLatin1String("weighted_normals") || op == QLatin1String("auto_smooth"); }

ModelingOps::Result runSculpt(EditableSubMesh& sm, const QJsonObject& spec)
{
    ModelingOps::SculptDab d;
    if (!ModelingOps::sculptModeFromId(spec.value("mode").toString("inflate"), &d.mode))
        return ModelingOps::Result::fail(QStringLiteral("'mode' must be grab, smooth, inflate, pinch, flatten or crease"));
    if (spec.contains("falloff") && !ModelingOps::falloffFromId(spec.value("falloff").toString(), &d.falloff))
        return ModelingOps::Result::fail(QStringLiteral("'falloff' must be smooth, sphere, linear or sharp"));
    d.radius = num(spec, "radius", 0.5f);
    d.strength = num(spec, "strength", 0.5f);
    const int mirror = axisOf(spec.value("mirror_axis"), -2);
    if (mirror == -1) return ModelingOps::Result::fail(QStringLiteral("'mirror_axis' must be x, y or z"));
    d.mirrorAxis = mirror >= 0 ? mirror : -1;
    if (spec.contains("delta")) {
        const QJsonArray a = spec.value("delta").toArray();
        if (a.size() != 3) return ModelingOps::Result::fail(QStringLiteral("'delta' must be [x,y,z]"));
        d.delta = Ogre::Vector3(float(a[0].toDouble()), float(a[1].toDouble()), float(a[2].toDouble()));
    }
    const QJsonArray pts = spec.value("points").toArray();
    if (pts.isEmpty()) return ModelingOps::Result::fail(QStringLiteral("'points' must list at least one [x,y,z] dab position"));
    int moved = 0;
    for (const QJsonValue& pv : pts) {
        const QJsonArray a = pv.toArray();
        if (a.size() != 3) return ModelingOps::Result::fail(QStringLiteral("every point must be [x,y,z]"));
        d.center = Ogre::Vector3(float(a[0].toDouble()), float(a[1].toDouble()), float(a[2].toDouble()));
        const ModelingOps::Result r = ModelingOps::sculptDab(sm, d);
        if (!r.ok) return r;
        moved += r.created;
    }
    return ModelingOps::Result::success(moved);
}

float num(const QJsonObject& o, const char* k, float d) { return o.contains(QLatin1String(k)) ? float(o.value(QLatin1String(k)).toDouble(d)) : d; }

} // namespace

SceneOps::Plan planOp(Ogre::Entity* entity, const QJsonObject& spec)
{
    SceneOps::Plan p;
    if (!entity || !entity->getMesh()) { p.error = QStringLiteral("no mesh"); return p; }
    const QString op = spec.value("op").toString();
    if (!opIds().contains(op)) { p.error = QStringLiteral("unknown op '%1' (valid: %2)").arg(op, opIds().join(',')); return p; }
    const bool moveOnly = op == QLatin1String("proportional_move");
    if (entity->hasSkeleton() && !moveOnly) {
        p.error = QStringLiteral("'%1' needs a static mesh: new vertices would have no bone weights (remove the skeleton first)").arg(op);
        return p;
    }

    if (entity->getMesh()->getPoseCount() > 0 || entity->getMesh()->hasVertexAnimation()) {
        p.error = QStringLiteral("'%1' would drop the mesh's blend shapes / vertex animation; remove them first").arg(op);
        return p;
    }
    if (spec.value("submesh").isString() && (spec.value("submesh").toString() != QLatin1String("all") || !normalsOp(op))) {
        p.error = QStringLiteral("'submesh' must be an index (\"all\" is only valid for weighted_normals and auto_smooth)");
        return p;
    }
    SceneOps::SubMeshSet set;
    if (!SceneOps::readSet(entity, set) || set.subs.empty()) { p.error = QStringLiteral("could not read the mesh"); return p; }
    const int sub = spec.value("submesh").toInt(0);
    if (sub < 0 || size_t(sub) >= set.subs.size()) { p.error = QStringLiteral("submesh index out of range"); return p; }
    EditableSubMesh& sm = set.subs[size_t(sub)];

    ModelingOps::Result r;
    if (op == QLatin1String("inset")) {
        std::vector<uint32_t> faces;
        if (!uintList(spec.value("faces"), &faces)) { p.error = QStringLiteral("'faces' must be an array of triangle indices"); return p; }
        r = ModelingOps::insetFaces(sm, faces, num(spec, "thickness", 0.1f), num(spec, "depth", 0.0f),
                                    spec.value("individual").toBool(false));
    } else if (op == QLatin1String("bridge")) {
        ModelingOps::EdgeLoop a, b;
        if (!uintList(spec.value("loop_a"), &a.verts) || !uintList(spec.value("loop_b"), &b.verts)) {
            p.error = QStringLiteral("'loop_a' and 'loop_b' must be arrays of vertex indices"); return p;
        }
        a.closed = b.closed = spec.value("closed").toBool(true);
        r = ModelingOps::bridgeLoops(sm, a, b, spec.value("segments").toInt(1));
    } else if (op == QLatin1String("solidify")) {
        r = ModelingOps::solidify(sm, num(spec, "thickness", 0.0f));
    } else if (op == QLatin1String("voxel_remesh")) {
        r = ModelingOps::voxelRemesh(sm, spec.value("resolution").toInt(96));
    } else if (op == QLatin1String("symmetrize")) {
        const int axis = axisOf(spec.value("axis"), 0);
        if (axis < 0) { p.error = QStringLiteral("'axis' must be x, y or z"); return p; }
        const QString keep = spec.value("keep").toString("positive").toLower();
        if (keep != "positive" && keep != "negative") { p.error = QStringLiteral("'keep' must be positive or negative"); return p; }
        r = ModelingOps::symmetrize(sm, axis, keep == "positive", num(spec, "offset", 0.0f));
    } else if (op == QLatin1String("bisect")) {
        Ogre::Vector3 normal = Ogre::Vector3::UNIT_X;
        if (spec.contains("normal")) {
            const QJsonArray a = spec.value("normal").toArray();
            if (a.size() != 3 || !a[0].isDouble() || !a[1].isDouble() || !a[2].isDouble()) {
                p.error = QStringLiteral("'normal' must be [x, y, z]"); return p;
            }
            normal = Ogre::Vector3(float(a[0].toDouble()), float(a[1].toDouble()), float(a[2].toDouble()));
        } else {
            const int axis = axisOf(spec.value("axis"), 0);
            if (axis < 0) { p.error = QStringLiteral("'axis' must be x, y or z"); return p; }
            normal = Ogre::Vector3::ZERO; normal[size_t(axis)] = 1.0f;
        }
        const QString keep = spec.value("keep").toString("positive").toLower();
        if (keep != "positive" && keep != "negative") { p.error = QStringLiteral("'keep' must be positive or negative"); return p; }
        r = ModelingOps::bisect(sm, normal, num(spec, "offset", 0.0f), keep == "positive", spec.value("fill").toBool(true));
    } else if (op == QLatin1String("weighted_normals") || op == QLatin1String("auto_smooth")) {
        ModelingOps::NormalWeight w = ModelingOps::NormalWeight::AreaAngle;
        if (spec.contains("weight") && !ModelingOps::normalWeightFromId(spec.value("weight").toString(), &w)) {
            p.error = QStringLiteral("'weight' must be area, angle or area_angle"); return p;
        }
        const bool isAuto = op == QLatin1String("auto_smooth");
        const float angle = num(spec, "angle", 30.0f);
        auto run = [&](EditableSubMesh& target) {
            return isAuto ? ModelingOps::autoSmooth(target, angle, w) : ModelingOps::weightedNormals(target, w);
        };
        if (spec.value("submesh").toString() == QLatin1String("all")) {
            // "all" covers every submesh, so a multi-material model is not left half-fixed.
            r = ModelingOps::Result::success(0);
            for (auto& each : set.subs) {
                r = run(each);
                if (!r.ok) break;
            }
        } else {
            r = run(sm);
        }
    } else if (op == QLatin1String("sculpt")) {
        r = runSculpt(sm, spec);
    } else { // proportional_move
        std::vector<uint32_t> verts;
        if (!uintList(spec.value("vertices"), &verts) || verts.empty()) { p.error = QStringLiteral("'vertices' must be a non-empty array of vertex indices"); return p; }
        const QJsonArray d = spec.value("delta").toArray();
        if (d.size() != 3) { p.error = QStringLiteral("'delta' must be [x,y,z]"); return p; }
        for (uint32_t v : verts) if (v >= sm.vertices.size()) { p.error = QStringLiteral("vertex index out of range"); return p; }
        ModelingOps::Falloff f = ModelingOps::Falloff::Smooth;
        if (spec.contains("falloff") && !ModelingOps::falloffFromId(spec.value("falloff").toString(), &f)) {
            p.error = QStringLiteral("'falloff' must be smooth, sphere, linear or sharp"); return p;
        }
        const float radius = num(spec, "radius", 1.0f);
        const bool connected = spec.value("connected_only").toBool(false);
        const Ogre::Vector3 delta(float(d[0].toDouble()), float(d[1].toDouble()), float(d[2].toDouble()));
        std::vector<float> w = ModelingOps::softWeights(sm, verts, radius, f, connected);
        std::vector<Ogre::Vector3> moved(sm.vertices.size(), Ogre::Vector3::ZERO);
        for (size_t i = 0; i < w.size(); ++i) moved[i] = delta * w[i];
        const int mirror = axisOf(spec.value("mirror_axis"), -2);
        if (mirror == -1) { p.error = QStringLiteral("'mirror_axis' must be x, y or z"); return p; }
        if (mirror >= 0) { // symmetry editing: the counterpart follows with the reflected move
            const std::vector<int> mm = ModelingOps::mirrorMap(sm, mirror);
            Ogre::Vector3 md = delta; md[size_t(mirror)] = -md[size_t(mirror)];
            std::vector<uint32_t> msel;
            for (uint32_t v : verts) if (mm[v] >= 0 && uint32_t(mm[v]) != v) msel.push_back(uint32_t(mm[v]));
            const std::vector<float> w2 = ModelingOps::softWeights(sm, msel, radius, f, connected);
            for (size_t i = 0; i < w2.size(); ++i)
                if (w2[i] > 0) moved[i] = (w[i] >= w2[i]) ? moved[i] : md * w2[i];
        }
        for (size_t i = 0; i < sm.vertices.size(); ++i) sm.vertices[i].position += moved[i];
        r = ModelingOps::Result::success(0);
    }
    if (!r.ok) { p.error = r.error; return p; }

    static std::atomic<int> counter{0};
    const std::string name = "Model_" + entity->getName() + "_" + std::to_string(++counter);
    Ogre::MeshPtr mesh = PartOpsMesh::buildMesh(set.subs, name,
        entity->hasSkeleton() ? QString::fromStdString(entity->getMesh()->getSkeletonName()) : QString(),
        {}, /*recomputeNormals=*/!normalsOp(op));
    if (!mesh) { p.error = QStringLiteral("could not rebuild the mesh"); return p; }
    SceneOps::Swap s;
    s.entityName = entity->getName();
    s.before = entity->getMesh();
    s.after = mesh;
    p.swaps.push_back(std::move(s));
    p.warning = r.warning;
    p.ok = true;
    return p;
}

} // namespace ModelingScene

namespace ModelingScene {

bool morphFromSpec(Ogre::Entity* entity, const QJsonObject& spec, std::map<unsigned int, Ogre::Vector3>* offsets,
                   unsigned short* handle, QString* error)
{
    if (!entity || !entity->getMesh()) { *error = QStringLiteral("no mesh"); return false; }
    SceneOps::SubMeshSet set;
    if (!SceneOps::readSet(entity, set) || set.subs.empty()) { *error = QStringLiteral("could not read the mesh"); return false; }
    const int sub = spec.value("submesh").toInt(0);
    if (sub < 0 || size_t(sub) >= set.subs.size()) { *error = QStringLiteral("submesh index out of range"); return false; }
    const EditableSubMesh before = set.subs[size_t(sub)];
    EditableSubMesh after = before;
    const QString op = spec.value("op").toString("sculpt");
    ModelingOps::Result r;
    if (op == QLatin1String("sculpt")) r = runSculpt(after, spec);
    else { *error = QStringLiteral("only 'sculpt' can be turned into a morph target"); return false; }
    if (!r.ok) { *error = r.error; return false; }
    *offsets = ModelingOps::morphOffsets(before, after);
    if (offsets->empty()) { *error = QStringLiteral("the stroke did not move any vertex"); return false; }
    *handle = before.usesSharedVertices ? 0 : static_cast<unsigned short>(sub + 1);
    return true;
}

} // namespace ModelingScene
