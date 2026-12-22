/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "PhysicsScene.h"

#include "ClothSim.h"
#include "EditableMesh.h"
#include "Manager.h"
#include "NodeAnimationManager.h"
#include "PhysicsSim.h"
#include "Ragdoll.h"
#include "SceneOps.h"
#include "VertexAnimationManager.h"

#include <OgreAnimation.h>
#include <OgreBone.h>
#include <OgreEntity.h>
#include <OgreMesh.h>
#include <OgreSceneNode.h>
#include <OgreSkeleton.h>
#include <OgreSkeletonInstance.h>

#include <QJsonArray>

#include <algorithm>
#include <cmath>
#include <functional>

namespace PhysicsScene {

namespace {

using Ogre::Quaternion;
using Ogre::Vector3;

Outcome fail(const QString& e) { Outcome o; o.error = e; return o; }

bool vec3(const QJsonValue& v, Vector3* out)
{
    const QJsonArray a = v.toArray();
    if (a.size() != 3) return false;
    *out = Vector3(float(a[0].toDouble()), float(a[1].toDouble()), float(a[2].toDouble()));
    return true;
}

float num(const QJsonObject& o, const char* k, float d) { return o.contains(QLatin1String(k)) ? float(o.value(QLatin1String(k)).toDouble(d)) : d; }

QStringList stringList(const QJsonValue& v)
{
    QStringList l;
    for (const QJsonValue& e : v.toArray()) l << e.toString();
    return l;
}

bool matchesAny(const QString& name, const QStringList& pats)
{
    for (const QString& p : pats)
        if (!p.isEmpty() && name.contains(p, Qt::CaseInsensitive)) return true;
    return false;
}

std::vector<Ogre::Entity*> allEntities()
{
    std::vector<Ogre::Entity*> out;
    if (Manager* m = Manager::getSingletonPtr())
        for (Ogre::Entity* e : m->getEntities())
            if (e && e->getMovableType() == "Entity" && e->getParentSceneNode()) out.push_back(e);
    return out;
}

Ogre::Entity* oneEntity(const QJsonObject& spec, QString* err)
{
    const QString name = spec.value("entity").toString();
    if (name.isEmpty()) {
        const auto all = allEntities();
        if (all.empty()) { *err = QStringLiteral("the scene has no meshes"); return nullptr; }
        return all.front();
    }
    Ogre::Entity* e = SceneOps::findEntity(name.toStdString());
    if (!e) *err = QStringLiteral("no entity named '%1'").arg(name);
    return e;
}

bool commonSettings(const QJsonObject& spec, PhysicsSim::Settings* s, QString* err)
{
    s->fps = num(spec, "fps", 30.0f);
    s->frames = spec.value("frames").toInt(60);
    s->substeps = spec.value("substeps").toInt(8);
    if (spec.contains("gravity") && !vec3(spec.value("gravity"), &s->gravity)) { *err = QStringLiteral("'gravity' must be [x,y,z]"); return false; }
    return true;
}

// ------------------------------------------------------------------ rigid

Outcome runRigid(const QJsonObject& spec)
{
    PhysicsSim::Settings settings;
    QString err;
    if (!commonSettings(spec, &settings, &err)) return fail(err);
    if (!PhysicsSim::available()) return fail(QStringLiteral("physics needs a build with -DENABLE_BULLET=ON"));

    std::vector<Ogre::Entity*> entities;
    const QStringList wanted = stringList(spec.value("entities"));
    for (Ogre::Entity* e : allEntities())
        if (wanted.isEmpty() || matchesAny(QString::fromStdString(e->getName()), wanted)) entities.push_back(e);
    if (entities.empty()) return fail(QStringLiteral("no matching meshes in the scene"));

    const QStringList statics = stringList(spec.value("static"));
    PhysicsSim::ShapeType shape = PhysicsSim::ShapeType::Box;
    if (spec.contains("shape") && !PhysicsSim::shapeFromId(spec.value("shape").toString(), &shape))
        return fail(QStringLiteral("'shape' must be box, sphere, capsule or hull"));

    struct Driven { Ogre::Entity* entity; Vector3 center; Quaternion orient0; Vector3 pos0; };
    std::vector<PhysicsSim::Body> bodies;
    std::vector<Driven> driven; // parallel to the DYNAMIC bodies (index into bodies)
    std::vector<int> drivenBody;
    for (Ogre::Entity* e : entities) {
        const QString name = QString::fromStdString(e->getName());
        const Ogre::AxisAlignedBox box = e->getWorldBoundingBox(true);
        if (box.isNull() || box.isInfinite()) continue;
        const Vector3 center = box.getCenter(), half = box.getHalfSize();
        PhysicsSim::Body b;
        b.name = name;
        b.type = matchesAny(name, statics) ? PhysicsSim::BodyType::Static : PhysicsSim::BodyType::Dynamic;
        b.position = center;
        b.shape = shape;
        b.halfExtents = Vector3(std::max(half.x, 1e-3f), std::max(half.y, 1e-3f), std::max(half.z, 1e-3f));
        b.radius = std::max({half.x, half.y, half.z, 1e-3f});
        if (shape == PhysicsSim::ShapeType::Capsule) { b.radius = std::max(std::min(half.x, half.z), 1e-3f); b.height = std::max(2.0f * half.y - 2.0f * b.radius, 0.001f); }
        if (shape == PhysicsSim::ShapeType::ConvexHull) {
            EditableMesh em;
            if (!em.loadFromEntity(e)) return fail(QStringLiteral("could not read '%1' for a convex hull").arg(name));
            const Ogre::Matrix4 xf = e->getParentSceneNode()->_getFullTransform();
            for (const EditableSubMesh& sm : em.subMeshes())
                for (size_t i = 0; i < sm.vertices.size(); i += std::max<size_t>(1, sm.vertices.size() / 400))
                    b.points.push_back(xf * sm.vertices[i].position - center);
        }
        // Default mass: bounding-box volume x a wood-like density, so heavier-looking props weigh more.
        b.mass = spec.contains("mass") ? float(spec.value("mass").toDouble()) : std::max(0.1f, 8.0f * half.x * half.y * half.z * 500.0f);
        b.friction = num(spec, "friction", b.friction);
        b.restitution = num(spec, "restitution", b.restitution);
        if (b.type == PhysicsSim::BodyType::Dynamic) {
            Ogre::SceneNode* n = e->getParentSceneNode();
            driven.push_back({e, center, n->_getDerivedOrientation(), n->_getDerivedPosition()});
            drivenBody.push_back(int(bodies.size()));
        }
        bodies.push_back(std::move(b));
    }
    if (driven.empty()) return fail(QStringLiteral("every mesh is static — nothing would move"));

    if (spec.contains("ground") && !(spec.value("ground").isBool() && !spec.value("ground").toBool())) {
        float y = 0.0f;
        if (spec.value("ground").isDouble()) y = float(spec.value("ground").toDouble());
        else { y = 1e9f; for (auto& b : bodies) y = std::min(y, b.position.y - b.halfExtents.y); y -= 0.0f; }
        PhysicsSim::Body g;
        g.name = QStringLiteral("__ground");
        g.type = PhysicsSim::BodyType::Static;
        g.halfExtents = Vector3(500, 0.5f, 500);
        g.position = Vector3(0, y - 0.5f, 0);
        g.friction = num(spec, "friction", 0.7f);
        bodies.push_back(std::move(g));
    }

    const PhysicsSim::Result sim = PhysicsSim::simulate(bodies, {}, settings);
    if (!sim.ok()) return fail(sim.error);

    const QString clip = spec.value("clip").toString(QStringLiteral("Physics"));
    NodeAnimationManager* nam = NodeAnimationManager::instance();
    if (nam->listClips().contains(clip)) nam->deleteClip(clip);
    const double length = double(settings.frames - 1) / double(settings.fps);
    if (!nam->createClip(clip, std::max(length, 1e-3))) return fail(QStringLiteral("could not create the clip '%1'").arg(clip));
    for (size_t di = 0; di < driven.size(); ++di) {
        Ogre::SceneNode* node = driven[di].entity->getParentSceneNode();
        Ogre::SceneNode* parent = node->getParentSceneNode();
        for (size_t f = 0; f < sim.frames.size(); ++f) {
            const Vector3 bp = sim.frames[f].position[size_t(drivenBody[di])];
            const Quaternion bq = sim.frames[f].orientation[size_t(drivenBody[di])];
            const Vector3 worldPos = bp + bq * (driven[di].pos0 - driven[di].center);
            const Quaternion worldRot = bq * driven[di].orient0;
            Vector3 lp = worldPos; Quaternion lq = worldRot;
            if (parent) { lp = parent->convertWorldToLocalPosition(worldPos); lq = parent->convertWorldToLocalOrientation(worldRot); }
            nam->addKeyframe(clip, QString::fromStdString(node->getName()), double(f) / double(settings.fps), lp, lq, node->getScale());
        }
    }
    Outcome o; o.ok = true;
    o.info = QJsonObject{{"mode", "rigid"}, {"clip", clip}, {"frames", settings.frames}, {"bodies", int(driven.size())}};
    return o;
}

// ------------------------------------------------------------------ ragdoll

Outcome runRagdoll(const QJsonObject& spec)
{
    PhysicsSim::Settings settings;
    QString err;
    if (!commonSettings(spec, &settings, &err)) return fail(err);
    if (!PhysicsSim::available()) return fail(QStringLiteral("physics needs a build with -DENABLE_BULLET=ON"));
    Ogre::Entity* e = oneEntity(spec, &err);
    if (!e) return fail(err);
    if (!e->hasSkeleton()) return fail(QStringLiteral("'%1' has no skeleton to ragdoll").arg(QString::fromStdString(e->getName())));
    Ogre::SkeletonInstance* skel = e->getSkeleton();
    Ogre::SceneNode* node = e->getParentSceneNode();
    const Vector3 nodePos = node->_getDerivedPosition();
    const Quaternion nodeRot = node->_getDerivedOrientation();
    const Vector3 nodeScale = node->_getDerivedScale();

    // Bones parents-first, in WORLD space, from the CURRENT pose.
    std::vector<Ogre::Bone*> order;
    std::function<void(Ogre::Bone*)> visit = [&](Ogre::Bone* b) {
        order.push_back(b);
        for (auto* c : b->getChildren()) visit(static_cast<Ogre::Bone*>(c));
    };
    for (Ogre::Bone* root : skel->getRootBones()) visit(root);
    std::vector<Ragdoll::Bone> bones;
    std::map<Ogre::Bone*, int> index;
    for (Ogre::Bone* b : order) {
        Ragdoll::Bone rb;
        rb.name = QString::fromStdString(b->getName());
        rb.parent = b->getParent() ? index[static_cast<Ogre::Bone*>(b->getParent())] : -1;
        rb.position = nodePos + nodeRot * (b->_getDerivedPosition() * nodeScale);
        rb.orientation = nodeRot * b->_getDerivedOrientation();
        index[b] = int(bones.size());
        bones.push_back(rb);
    }
    Ragdoll::Config cfg;
    if (!spec.value("ignore_clip_range").toBool(false)) {
        // Range actually used by the rig's own clips: 16 samples per animation, rotation away from rest per bone.
        cfg.observedAngle.assign(order.size(), 0.0f);
        for (unsigned short ai = 0; ai < skel->getNumAnimations(); ++ai) {
            Ogre::Animation* a = skel->getAnimation(ai);
            if (!a || a->getName() == spec.value("clip").toString(QStringLiteral("Ragdoll")).toStdString()) continue;
            for (int k = 0; k <= 16; ++k) {
                skel->reset(true);
                a->apply(skel, a->getLength() * float(k) / 16.0f);
                for (size_t bi = 0; bi < order.size(); ++bi) {
                    const Quaternion d = order[bi]->getInitialOrientation().Inverse() * order[bi]->getOrientation();
                    Ogre::Radian ang; Vector3 ax;
                    Quaternion q = d; if (q.w < 0) q = Quaternion(-q.w, -q.x, -q.y, -q.z);
                    q.ToAngleAxis(ang, ax);
                    cfg.observedAngle[bi] = std::max(cfg.observedAngle[bi], ang.valueRadians());
                }
            }
        }
        skel->reset(true);
    }
    cfg.totalMass = num(spec, "total_mass", cfg.totalMass);
    cfg.limitScale = num(spec, "limit_scale", cfg.limitScale);
    Ragdoll::Rig rig = Ragdoll::build(bones, cfg);
    if (!rig.ok()) return fail(rig.error);

    std::vector<PhysicsSim::Body> bodies = rig.bodies;
    float minY = 1e9f; for (const auto& b : bones) minY = std::min(minY, b.position.y);
    const float groundY = num(spec, "ground_height", minY - 0.02f);
    const float angle = num(spec, "ground_angle", 0.0f) * 3.14159265f / 180.0f;
    PhysicsSim::Body g;
    g.name = QStringLiteral("__ground");
    g.type = PhysicsSim::BodyType::Static;
    g.halfExtents = Vector3(100, 0.5f, 100);
    g.position = Vector3(0, groundY - 0.5f, 0);
    g.orientation = Quaternion(Ogre::Radian(angle), Vector3::UNIT_Z);
    g.friction = num(spec, "friction", 0.8f);
    bodies.push_back(g);

    const PhysicsSim::Result sim = PhysicsSim::simulate(bodies, rig.joints, settings);
    if (!sim.ok()) return fail(sim.error);

    const QString clip = spec.value("clip").toString(QStringLiteral("Ragdoll"));
    if (skel->hasAnimation(clip.toStdString())) skel->removeAnimation(clip.toStdString());
    const double length = double(settings.frames - 1) / double(settings.fps);
    Ogre::Animation* anim = skel->createAnimation(clip.toStdString(), float(std::max(length, 1e-3)));
    std::vector<Ogre::NodeAnimationTrack*> tracks;
    for (Ogre::Bone* b : order) tracks.push_back(anim->createNodeTrack(b->getHandle(), b));

    const Quaternion nodeInv = nodeRot.Inverse();
    for (size_t f = 0; f < sim.frames.size(); ++f) {
        PhysicsSim::Frame fr = sim.frames[f];
        fr.position.resize(rig.bodies.size());
        fr.orientation.resize(rig.bodies.size());
        std::vector<Ragdoll::LocalPose> world = Ragdoll::worldPoses(rig, bones, fr);
        for (auto& w : world) { // world -> skeleton space
            w.position = nodeInv * (w.position - nodePos) / nodeScale;
            w.orientation = nodeInv * w.orientation;
        }
        const std::vector<Ragdoll::LocalPose> local = Ragdoll::toLocal(bones, world);
        for (size_t i = 0; i < order.size(); ++i) {
            Ogre::Bone* b = order[i];
            Ogre::TransformKeyFrame* kf = tracks[i]->createNodeKeyFrame(float(f) / settings.fps);
            kf->setRotation(b->getInitialOrientation().Inverse() * local[i].orientation);
            kf->setTranslate(local[i].position - b->getInitialPosition());
            kf->setScale(Vector3::UNIT_SCALE);
        }
    }
    e->refreshAvailableAnimationState();
    Outcome o; o.ok = true;
    o.info = QJsonObject{{"mode", "ragdoll"}, {"clip", clip}, {"frames", settings.frames},
                         {"bodies", int(rig.bodies.size())}, {"joints", int(rig.joints.size())}};
    return o;
}

// ------------------------------------------------------------------ cloth

Outcome runCloth(const QJsonObject& spec)
{
    QString err;
    Ogre::Entity* e = oneEntity(spec, &err);
    if (!e) return fail(err);
    EditableMesh em;
    if (!em.loadFromEntity(e) || em.subMeshes().empty()) return fail(QStringLiteral("could not read the cloth mesh"));
    if (em.subMeshes().size() != 1) return fail(QStringLiteral("the cloth must be a single-submesh mesh (join its submeshes first)"));
    const EditableSubMesh& sm = em.subMeshes()[0];

    ClothSim::Cloth cloth;
    for (const EditableVertex& v : sm.vertices) cloth.positions.push_back(v.position);
    for (const EditableTriangle& t : sm.triangles) cloth.indices.insert(cloth.indices.end(), {t.indices[0], t.indices[1], t.indices[2]});
    for (const QJsonValue& v : spec.value("pin").toArray()) {
        const int i = v.toInt(-1);
        if (i < 0 || size_t(i) >= cloth.positions.size()) return fail(QStringLiteral("pin index %1 is out of range").arg(i));
        cloth.pinned.push_back(uint32_t(i));
    }
    if (spec.contains("pin_top")) {
        float lo = 1e9f, hi = -1e9f; for (auto& p : cloth.positions) { lo = std::min(lo, p.y); hi = std::max(hi, p.y); }
        const float cut = hi - std::clamp(num(spec, "pin_top", 0.02f), 0.0f, 1.0f) * (hi - lo) - 1e-6f;
        for (size_t i = 0; i < cloth.positions.size(); ++i) if (cloth.positions[i].y >= cut) cloth.pinned.push_back(uint32_t(i));
    }

    std::vector<ClothSim::Collider> colliders;
    for (const QJsonValue& cv : spec.value("colliders").toArray()) {
        const QJsonObject c = cv.toObject();
        ClothSim::Collider col;
        const QString type = c.value("type").toString();
        if (type == "sphere") { col.type = ClothSim::Collider::Type::Sphere; if (!vec3(c.value("center"), &col.center)) return fail(QStringLiteral("sphere collider needs 'center'")); col.radius = num(c, "radius", 0.5f); }
        else if (type == "capsule") { col.type = ClothSim::Collider::Type::Capsule; if (!vec3(c.value("a"), &col.center) || !vec3(c.value("b"), &col.end)) return fail(QStringLiteral("capsule collider needs 'a' and 'b'")); col.radius = num(c, "radius", 0.2f); }
        else if (type == "plane") { col.type = ClothSim::Collider::Type::Plane; if (!vec3(c.value("normal"), &col.normal)) return fail(QStringLiteral("plane collider needs 'normal'")); col.normal.normalise(); col.offset = num(c, "offset", 0.0f); }
        else return fail(QStringLiteral("collider type must be sphere, capsule or plane"));
        colliders.push_back(col);
    }
    if (spec.value("ground").isDouble() || spec.value("ground").toBool(false)) {
        // `ground: true` = a floor just under the cloth (like rigid mode), a number = that height
        float floorY = 0.0f;
        if (spec.value("ground").isDouble()) floorY = float(spec.value("ground").toDouble());
        else { float lo = 1e9f; for (const auto& p : cloth.positions) lo = std::min(lo, p.y); floorY = lo - 0.02f - 1.0f; }
        ClothSim::Collider g; g.type = ClothSim::Collider::Type::Plane; g.normal = Vector3(0, 1, 0); g.offset = floorY;
        colliders.push_back(g);
    }

    ClothSim::Settings cs;
    cs.fps = num(spec, "fps", 30.0f);
    cs.frames = spec.value("frames").toInt(60);
    cs.substeps = spec.value("substeps").toInt(cs.substeps);
    cs.stretchCompliance = num(spec, "stretch_compliance", cs.stretchCompliance);
    cs.bendCompliance = num(spec, "bend_compliance", cs.bendCompliance);
    cs.selfCollision = spec.value("self_collision").toBool(false);
    cs.selfDistance = num(spec, "self_distance", 0.0f);
    if (spec.contains("gravity") && !vec3(spec.value("gravity"), &cs.gravity)) return fail(QStringLiteral("'gravity' must be [x,y,z]"));
    if (spec.contains("wind") && !vec3(spec.value("wind"), &cs.wind)) return fail(QStringLiteral("'wind' must be [x,y,z]"));
    const ClothSim::Result r = ClothSim::simulate(cloth, colliders, cs);
    if (!r.ok()) return fail(r.error);

    VertexAnimationManager::FrameSet fs;
    fs.vertexCount = int(cloth.positions.size());
    fs.fps = int(cs.fps);
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    for (size_t f = 0; f < r.frames.size(); ++f) {
        VertexAnimationManager::FrameData fd;
        fd.time = float(f) / cs.fps;
        for (const Vector3& p : r.frames[f]) {
            fd.positions.insert(fd.positions.end(), {p.x, p.y, p.z});
            for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], p[size_t(k)]); hi[k] = std::max(hi[k], p[size_t(k)]); }
        }
        fs.frames.push_back(std::move(fd));
    }
    fs.aabb = {lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]};
    const QString clip = spec.value("clip").toString(QStringLiteral("Cloth"));
    if (!VertexAnimationManager::buildClipFromFrames(e->getMesh().get(), clip, fs))
        return fail(QStringLiteral("could not attach the baked cloth to the mesh"));
    // A static entity has no AnimationStateSet yet (refreshAvailableAnimationState would crash):
    // recreate it on the same node so it picks up the new vertex clip.
    const std::string entityName = e->getName();          // copy: the swap destroys `e`
    const Ogre::MeshPtr meshPtr = e->getMesh();
    if (!SceneOps::swapEntityMesh(entityName, meshPtr))
        return fail(QStringLiteral("could not refresh the entity after baking the cloth"));
    Outcome o; o.ok = true;
    o.info = QJsonObject{{"mode", "cloth"}, {"clip", clip}, {"frames", cs.frames}, {"vertices", fs.vertexCount},
                         {"pinned", int(cloth.pinned.size())}};
    return o;
}

} // namespace

Outcome run(const QJsonObject& spec)
{
    const QString mode = spec.value("mode").toString();
    if (mode == QLatin1String("rigid")) return runRigid(spec);
    if (mode == QLatin1String("ragdoll")) return runRagdoll(spec);
    if (mode == QLatin1String("cloth")) return runCloth(spec);
    return fail(QStringLiteral("'mode' must be rigid, ragdoll or cloth"));
}

} // namespace PhysicsScene
