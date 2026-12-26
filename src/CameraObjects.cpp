/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "CameraObjects.h"

#include "Manager.h"
#include "ModelTurntableRenderer.h"
#include "NodeAnimationManager.h"
#include "OgreWidget.h"
#include "SpaceCamera.h"
#include "SentryReporter.h"

#include <OgreAnimationState.h>
#include <OgreCamera.h>
#include <OgreManualObject.h>
#include <OgreMaterialManager.h>
#include <OgreTechnique.h>
#include <OgreEntity.h>
#include <OgreRoot.h>
#include <OgreSceneManager.h>
#include <OgreSceneNode.h>

#include <algorithm>
#include <cmath>
#include <map>

namespace CameraObjects {

bool validateLens(const Lens& l, QString* error)
{
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    if (!(l.fovYDeg > 1.0f && l.fovYDeg < 170.0f)) return fail(QStringLiteral("fov must be between 1 and 170 degrees"));
    if (!(l.nearClip > 0.0f)) return fail(QStringLiteral("near clip must be > 0"));
    if (!(l.farClip > l.nearClip)) return fail(QStringLiteral("far clip must be greater than near clip"));
    return true;
}

Ogre::Quaternion lookAt(const Ogre::Vector3& position, const Ogre::Vector3& target, const Ogre::Vector3& up)
{
    Ogre::Vector3 dir = target - position;
    if (dir.squaredLength() < 1e-12f) return Ogre::Quaternion::IDENTITY;
    dir.normalise();
    const Ogre::Vector3 z = -dir; // camera looks down -Z
    Ogre::Vector3 x = up.crossProduct(z);
    if (x.squaredLength() < 1e-10f) x = Ogre::Vector3::UNIT_X.crossProduct(z); // looking along the up axis
    if (x.squaredLength() < 1e-10f) x = Ogre::Vector3::UNIT_Z.crossProduct(z);
    x.normalise();
    const Ogre::Vector3 y = z.crossProduct(x);
    return Ogre::Quaternion(x, y, z);
}

bool validatePath(const Path& path, QString* error)
{
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    if (path.keys.empty()) return fail(QStringLiteral("a camera path needs at least one key"));
    for (size_t i = 0; i < path.keys.size(); ++i) {
        const Key& k = path.keys[i];
        const bool finite = std::isfinite(k.time) && std::isfinite(k.position.x) && std::isfinite(k.position.y) &&
                            std::isfinite(k.position.z) && std::isfinite(k.target.x) && std::isfinite(k.target.y) &&
                            std::isfinite(k.target.z);
        if (!finite) return fail(QStringLiteral("key %1 has a non-finite value").arg(i));
        if (k.time < 0.0f) return fail(QStringLiteral("key %1 has a negative time").arg(i));
        if (i > 0 && !(k.time > path.keys[i - 1].time)) return fail(QStringLiteral("key times must be strictly increasing (key %1)").arg(i));
    }
    return true;
}

void evaluate(const Path& path, float t, Ogre::Vector3* position, Ogre::Vector3* target)
{
    const auto& k = path.keys;
    if (k.empty()) return;
    if (k.size() == 1 || t <= k.front().time) { *position = k.front().position; *target = k.front().target; return; }
    if (t >= k.back().time) { *position = k.back().position; *target = k.back().target; return; }
    size_t i = 0;
    while (i + 1 < k.size() && t > k[i + 1].time) ++i;
    float u = (t - k[i].time) / (k[i + 1].time - k[i].time);
    if (path.interp == Interp::Spline) {
        // Time-weighted cubic Hermite tangents keep velocity continuous across
        // unequally spaced keys. Endpoints use the one-sided slope.
        const auto& before = k[i ? i-1 : i];
        const auto& after = k[i+2 < k.size() ? i+2 : i+1];
        const float duration = k[i+1].time - k[i].time;
        auto interpolate = [&](Ogre::Vector3 Key::*field) -> Ogre::Vector3 {
            const auto a = k[i].*field, b = k[i+1].*field;
            const auto m0 = (b-before.*field)*(duration/(k[i+1].time-before.time));
            const auto m1 = (after.*field-a)*(duration/(after.time-k[i].time));
            return a + (b-a)*(u*u*(3-2*u)) + m0*(u*(1-u)*(1-u)) - m1*(u*u*(1-u));
        };
        *position = interpolate(&Key::position);
        *target = interpolate(&Key::target);
        return;
    }
    if (path.interp == Interp::Smooth) u = u * u * (3.0f - 2.0f * u);
    *position = k[i].position + (k[i + 1].position - k[i].position) * u;
    *target = k[i].target + (k[i + 1].target - k[i].target) * u;
}

namespace {
bool parseVec3(const QString& s, Ogre::Vector3* out)
{
    const QStringList p = s.split(',');
    if (p.size() != 3) return false;
    float v[3];
    for (int i = 0; i < 3; ++i) {
        bool ok = false;
        v[i] = p[i].trimmed().toFloat(&ok);
        if (!ok) return false;
    }
    *out = Ogre::Vector3(v[0], v[1], v[2]);
    return true;
}
} // namespace

bool parsePath(const QString& spec, Path* out, QString* error)
{
    Path p;
    for (const QString& item : spec.split(';', Qt::SkipEmptyParts)) {
        const int colon = item.indexOf(':'), gt = item.indexOf('>');
        Key k;
        bool ok = false;
        if (colon > 0 && gt > colon) k.time = item.left(colon).trimmed().toFloat(&ok);
        if (!ok || !parseVec3(item.mid(colon + 1, gt - colon - 1), &k.position) || !parseVec3(item.mid(gt + 1), &k.target)) {
            if (error) *error = QStringLiteral("bad camera key '%1' (expected time:px,py,pz>tx,ty,tz)").arg(item.trimmed());
            return false;
        }
        p.keys.push_back(k);
    }
    if (!validatePath(p, error)) return false;
    *out = std::move(p);
    return true;
}

std::vector<float> frameTimes(float start, float end, float fps, int maxFrames)
{
    std::vector<float> t;
    if (!(fps > 0.0f) || !std::isfinite(fps)) fps = 24.0f;
    const double span = std::max(0.0, double(end) - double(start));
    const double steps = std::min(std::floor(span * double(fps) + 1e-6), double(std::max(1, maxFrames) - 1));
    const int n = int(steps) + 1;
    for (int i = 0; i < n; ++i) t.push_back(float(double(start) + double(i) / double(fps)));
    // The requested final time is part of the sequence (a key at end=1.1 must be sampled), unless the cap cut it short.
    if (n < maxFrames && span > 0.0 && double(t.back()) < double(end) - 1e-6) t.push_back(end);
    return t;
}

// ===================================================================== scene

namespace {
constexpr const char* kTag = "scene_camera";
constexpr const char* kFov = "scene_camera_fov";
constexpr const char* kNear = "scene_camera_near";
constexpr const char* kFar = "scene_camera_far";

void storeLens(Ogre::SceneNode* n, const Lens& l)
{
    Ogre::UserObjectBindings& b = n->getUserObjectBindings();
    b.setUserAny(kFov, Ogre::Any(l.fovYDeg));
    b.setUserAny(kNear, Ogre::Any(l.nearClip));
    b.setUserAny(kFar, Ogre::Any(l.farClip));
}
} // namespace

Ogre::SceneNode* createCamera(const QString& name, const Ogre::Vector3& position, const Ogre::Vector3& target,
                              const Lens& lens, QString* error)
{
    auto fail = [&](const QString& m) -> Ogre::SceneNode* { if (error) *error = m; return nullptr; };
    if (name.isEmpty()) return fail(QStringLiteral("a camera needs a name"));
    if (!validateLens(lens, error)) return nullptr;
    Manager* mgr = Manager::getSingletonPtr();
    if (!mgr) return fail(QStringLiteral("no scene"));
    if (mgr->hasSceneNode(name)) return fail(QStringLiteral("a node named '%1' already exists").arg(name));
    Ogre::SceneNode* node = mgr->addSceneNode(name);
    if (!node) return fail(QStringLiteral("could not create the camera node"));
    node->setPosition(position);
    node->setOrientation(lookAt(position, target));
    node->getUserObjectBindings().setUserAny(kTag, Ogre::Any(true));
    storeLens(node, lens);
    refreshGizmo(node);
    SentryReporter::addBreadcrumb("scene.camera.create", name);
    return node;
}

bool isCamera(const Ogre::SceneNode* node)
{
    return node && node->getUserObjectBindings().getUserAny(kTag).has_value();
}

bool lensOf(const Ogre::SceneNode* node, Lens* out)
{
    if (!isCamera(node)) return false;
    const Ogre::UserObjectBindings& b = node->getUserObjectBindings();
    Lens l;
    if (b.getUserAny(kFov).has_value()) l.fovYDeg = Ogre::any_cast<float>(b.getUserAny(kFov));
    if (b.getUserAny(kNear).has_value()) l.nearClip = Ogre::any_cast<float>(b.getUserAny(kNear));
    if (b.getUserAny(kFar).has_value()) l.farClip = Ogre::any_cast<float>(b.getUserAny(kFar));
    *out = l;
    return true;
}

bool setLens(Ogre::SceneNode* node, const Lens& lens, QString* error)
{
    if (!isCamera(node)) { if (error) *error = QStringLiteral("not a camera object"); return false; }
    if (!validateLens(lens, error)) return false;
    storeLens(node, lens);
    refreshGizmo(node);
    return true;
}

// ---- viewport gizmo + look-through -------------------------------------------------------------

namespace {
const std::string kGizmoPrefix = "Unnamed_CameraGizmo_"; // "Unnamed_" keeps it out of the scene tree
constexpr const char* kGizmoMat = "Camera/Gizmo";

Ogre::SceneManager* sceneMgr() { return Manager::getSingletonPtr() ? Manager::getSingleton()->getSceneMgr() : nullptr; }

void destroyGizmo(const std::string& camName)
{
    Ogre::SceneManager* sm = sceneMgr();
    if (!sm) return;
    const std::string node = kGizmoPrefix + camName, obj = "CameraGizmoLines_" + camName;
    if (sm->hasSceneNode(node)) {
        Ogre::SceneNode* n = sm->getSceneNode(node);
        n->detachAllObjects();
        if (n->getParent()) n->getParent()->removeChild(n);
        sm->destroySceneNode(n);
    }
    if (sm->hasManualObject(obj)) sm->destroyManualObject(obj);
}

// "Look through camera" bookkeeping: the view to restore.
struct LookState {
    bool active = false;
    QString name;
    Ogre::Vector3 target, cam;
    Ogre::Quaternion orient = Ogre::Quaternion::IDENTITY;
    Ogre::Radian fov;
    float nearClip = 0.1f, farClip = 1000.0f;
};
LookState gLook;
} // namespace

void refreshGizmo(Ogre::SceneNode* node)
{
    Ogre::SceneManager* sm = sceneMgr();
    if (!sm || !isCamera(node)) return;
    const std::string name = node->getName();
    destroyGizmo(name);
    auto& mm = Ogre::MaterialManager::getSingleton();
    if (!mm.getByName(kGizmoMat)) {
        Ogre::MaterialPtr mat = mm.create(kGizmoMat, Ogre::ResourceGroupManager::INTERNAL_RESOURCE_GROUP_NAME);
        Ogre::Pass* pass = mat->getTechnique(0)->getPass(0);
        pass->setLightingEnabled(false);
        pass->setVertexColourTracking(Ogre::TVC_DIFFUSE);
        pass->setDepthCheckEnabled(false);
        pass->setDepthWriteEnabled(false);
        pass->setLineWidth(1.5f);
    }
    Lens lens;
    lensOf(node, &lens);
    const float d = 0.8f; // frustum depth in node units
    const float hh = d * std::tan(lens.fovYDeg * 0.5f * 3.14159265f / 180.0f), hw = hh * (16.0f / 9.0f);
    const Ogre::Vector3 apex(0, 0, 0), a(-hw, hh, -d), b(hw, hh, -d), c(hw, -hh, -d), e(-hw, -hh, -d);
    Ogre::SceneNode* overlay = sm->createSceneNode(kGizmoPrefix + name);
    node->addChild(overlay);
    Ogre::ManualObject* o = sm->createManualObject("CameraGizmoLines_" + name);
    o->setQueryFlags(0);
    o->setRenderQueueGroup(Ogre::RENDER_QUEUE_OVERLAY - 1);
    o->begin(kGizmoMat, Ogre::RenderOperation::OT_LINE_LIST);
    const Ogre::ColourValue col(0.55f, 0.85f, 1.0f, 1.0f);
    auto seg = [&](const Ogre::Vector3& p, const Ogre::Vector3& q) { o->position(p); o->colour(col); o->position(q); o->colour(col); };
    seg(apex, a); seg(apex, b); seg(apex, c); seg(apex, e);
    seg(a, b); seg(b, c); seg(c, e); seg(e, a);
    const Ogre::Vector3 t1(-hw * 0.3f, hh * 1.05f, -d), t2(hw * 0.3f, hh * 1.05f, -d), t3(0, hh * 1.4f, -d); // "up" triangle
    seg(t1, t2); seg(t2, t3); seg(t3, t1);
    o->end();
    overlay->attachObject(o);
}

void remove(const QString& name)
{
    destroyGizmo(name.toStdString());
    Manager* m = Manager::getSingletonPtr();
    if (m && m->hasSceneNode(name)) m->destroySceneNode(m->getSceneMgr()->getSceneNode(name.toStdString()));
}

void setGizmosVisible(bool visible)
{
    Ogre::SceneManager* sm = sceneMgr();
    if (!sm) return;
    for (const QString& n : cameraNames()) {
        const std::string g = kGizmoPrefix + n.toStdString();
        if (sm->hasSceneNode(g)) sm->getSceneNode(g)->setVisible(visible);
    }
}

QString lookThroughName() { return gLook.active ? gLook.name : QString(); }

bool lookThrough(OgreWidget* widget, const QString& cameraName, QString* error)
{
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    SpaceCamera* sc = widget ? widget->getSpaceCamera() : nullptr;
    Ogre::Camera* cam = sc ? sc->getCamera() : nullptr;
    Manager* mgr = Manager::getSingletonPtr();
    if (!cam) return fail(QStringLiteral("no active viewport"));
    if (!mgr || !mgr->hasSceneNode(cameraName)) return fail(QStringLiteral("no camera named '%1'").arg(cameraName));
    Ogre::SceneNode* node = mgr->getSceneMgr()->getSceneNode(cameraName.toStdString());
    if (!isCamera(node)) return fail(QStringLiteral("'%1' is not a camera object").arg(cameraName));
    if (!gLook.active) {
        sc->getViewportPose(gLook.target, gLook.cam, gLook.orient);
        gLook.fov = cam->getFOVy();
        gLook.nearClip = cam->getNearClipDistance();
        gLook.farClip = cam->getFarClipDistance();
        gLook.active = true;
    }
    gLook.name = cameraName;
    const Shot shot = shotOf(node);
    const Ogre::Vector3 forward = shot.orientation * Ogre::Vector3::NEGATIVE_UNIT_Z;
    sc->applyViewportPose(shot.position + forward * 5.0f, shot.position, Ogre::Quaternion::IDENTITY);
    // The viewport rig is an orbit rig: its camera sits at local -Z of the target node and looks along the target's +Z with
    // the target's +Y as "up". applyViewportPose ends in lookAt(), which picks an arbitrary roll (it came out upside down),
    // so set the orientation explicitly: +Z = the shot's forward, +Y = the shot's up.
    {
        const Ogre::Vector3 up = shot.orientation * Ogre::Vector3::UNIT_Y;
        const Ogre::Vector3 zAxis = forward.normalisedCopy();
        const Ogre::Vector3 xAxis = up.crossProduct(zAxis).normalisedCopy();
        const Ogre::Vector3 yAxis = zAxis.crossProduct(xAxis);
        sc->animateToOrientation(Ogre::Quaternion(xAxis, yAxis, zAxis), 0.0f);
    }
    cam->setFOVy(Ogre::Degree(shot.lens.fovYDeg));
    cam->setNearClipDistance(shot.lens.nearClip);
    cam->setFarClipDistance(shot.lens.farClip);
    SentryReporter::addBreadcrumb("scene.camera.look_through", cameraName);
    return true;
}

bool exitLookThrough(OgreWidget* widget)
{
    if (!gLook.active) return false;
    gLook.active = false;
    SpaceCamera* sc = widget ? widget->getSpaceCamera() : nullptr;
    Ogre::Camera* cam = sc ? sc->getCamera() : nullptr;
    if (!cam) return false;
    sc->applyViewportPose(gLook.target, gLook.cam, gLook.orient);
    sc->animateToOrientation(gLook.orient, 0.0f); // lookAt() inside applyViewportPose would otherwise change the roll
    cam->setFOVy(gLook.fov);
    cam->setNearClipDistance(gLook.nearClip);
    cam->setFarClipDistance(gLook.farClip);
    return true;
}

QStringList cameraNames()
{
    QStringList out;
    Manager* mgr = Manager::getSingletonPtr();
    if (!mgr || !mgr->getSceneMgr()) return out;
    std::function<void(Ogre::SceneNode*)> walk = [&](Ogre::SceneNode* n) {
        if (isCamera(n)) out << QString::fromStdString(n->getName());
        for (Ogre::Node* c : n->getChildren())
            if (auto* sn = dynamic_cast<Ogre::SceneNode*>(c)) walk(sn);
    };
    walk(mgr->getSceneMgr()->getRootSceneNode());
    out.sort();
    return out;
}

Shot shotOf(const Ogre::SceneNode* node)
{
    Shot s;
    if (!node) return s;
    s.position = node->_getDerivedPosition();
    s.orientation = node->_getDerivedOrientation();
    lensOf(node, &s.lens);
    return s;
}

namespace {
struct StateSnap { Ogre::AnimationState* st; bool enabled, loop; float time; };

std::vector<StateSnap> snapshotNodeClips(Ogre::SceneManager* sm)
{
    std::vector<StateSnap> v;
    if (auto* nam = NodeAnimationManager::instance())
        for (const QString& c : nam->listClips()) {
            const std::string n = c.toStdString();
            if (sm->hasAnimationState(n)) {
                Ogre::AnimationState* st = sm->getAnimationState(n);
                v.push_back({st, st->getEnabled(), st->getLoop(), st->getTimePosition()});
            }
        }
    return v;
}
void restore(const std::vector<StateSnap>& v)
{
    for (const StateSnap& s : v) { s.st->setEnabled(s.enabled); s.st->setLoop(s.loop); s.st->setTimePosition(s.time); }
}
} // namespace

bool renderSequence(const QList<Ogre::Entity*>& entities, const std::function<bool(float, Shot*)>& shotAt,
                    const SequenceOptions& o, QList<QImage>* frames, QString* error)
{
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    frames->clear();
    Manager* mgr = Manager::getSingletonPtr();
    if (!mgr || !mgr->getSceneMgr()) return fail(QStringLiteral("no scene"));
    Ogre::SceneManager* sm = mgr->getSceneMgr();
    if (entities.isEmpty()) return fail(QStringLiteral("nothing to render: the scene has no meshes"));
    if (!(o.fps > 0.0f) || o.fps > 240.0f) return fail(QStringLiteral("fps must be between 0 and 240"));

    // Node clips reset the nodes they drive to their initial state when applied; put every node back as it was.
    struct NodeSnap { std::string name; Ogre::Vector3 pos, scale; Ogre::Quaternion rot; };
    std::vector<NodeSnap> nodeSnaps;
    std::function<void(Ogre::SceneNode*)> collect = [&](Ogre::SceneNode* n) {
        // The renderer owns (and re-creates, e.g. when the resolution changes) its own rig nodes: never snapshot those,
        // and look the others up by NAME when restoring so a node destroyed meanwhile cannot be written through.
        if (n->getName().rfind("ModelTurntable", 0) == 0) return;
        nodeSnaps.push_back({n->getName(), n->getPosition(), n->getScale(), n->getOrientation()});
        for (Ogre::Node* c : n->getChildren())
            if (auto* sn = dynamic_cast<Ogre::SceneNode*>(c)) collect(sn);
    };
    collect(sm->getRootSceneNode());

    // ---- what moves
    std::vector<StateSnap> nodeStates = snapshotNodeClips(sm);
    std::vector<StateSnap> driven;
    for (const StateSnap& s : nodeStates)
        if (o.nodeClip.isEmpty() || QString::fromStdString(s.st->getAnimationName()) == o.nodeClip) driven.push_back(s);
    if (!o.nodeClip.isEmpty() && driven.empty()) return fail(QStringLiteral("node clip '%1' not found").arg(o.nodeClip));

    struct EntState { Ogre::Entity* e; Ogre::AnimationState* st; std::vector<StateSnap> all; };
    std::vector<EntState> skel;
    float skelLen = 0.0f;
    if (!o.animation.isEmpty()) {
        const std::string wanted = o.animation.toStdString();
        for (Ogre::Entity* e : entities) {
            if (!e->hasSkeleton() || !e->getAllAnimationStates() || !e->getAllAnimationStates()->hasAnimationState(wanted)) continue;
            EntState es{e, e->getAllAnimationStates()->getAnimationState(wanted), {}};
            for (const auto& kv : e->getAllAnimationStates()->getAnimationStates())
                es.all.push_back({kv.second, kv.second->getEnabled(), kv.second->getLoop(), kv.second->getTimePosition()});
            skelLen = std::max(skelLen, es.st->getLength());
            skel.push_back(std::move(es));
        }
        if (skel.empty()) return fail(QStringLiteral("skeletal animation '%1' not found on any mesh").arg(o.animation));
    }

    float end = o.end;
    if (end < 0.0f) {
        end = skelLen;
        for (const StateSnap& s : driven) end = std::max(end, s.st->getLength());
    }
    if (end < o.start) return fail(QStringLiteral("end time must not be before the start time"));
    const std::vector<float> times = frameTimes(o.start, end, o.fps);

    if (!o.nodeClip.isEmpty())   // only the requested clip may move the scene: switch the other node clips off (restore() puts them back)
        for (const StateSnap& s : nodeStates) s.st->setEnabled(false);
    for (const StateSnap& s : driven) { s.st->setEnabled(true); s.st->setLoop(false); }
    for (EntState& es : skel) {
        for (StateSnap& s : es.all) s.st->setEnabled(false);
        es.st->setEnabled(true);
        es.st->setLoop(false);
        es.e->addSoftwareAnimationRequest(true);
    }

    SentryReporter::addBreadcrumb("scene.camera.sequence", QStringLiteral("frames=%1 %2x%3").arg(times.size()).arg(o.width).arg(o.height));
    QString shotError;
    std::vector<Shot> shots;
    shots.reserve(times.size());

    // The renderer owns the RTT/lighting; it calls back per frame, where we pose the scene first.
    const bool ok = ModelTurntableRenderer::renderShots(
        entities, o.width, o.height, o.studio, int(times.size()),
        [&](int i, ModelTurntableRenderer::CameraShot* out) {
            const float t = times[size_t(i)];
            for (const StateSnap& s : driven) s.st->setTimePosition(std::min(t, s.st->getLength()));
            for (EntState& es : skel) {
                es.st->setTimePosition(std::min(t, es.st->getLength()));
                es.e->getAllAnimationStates()->_notifyDirty();
            }
            sm->_applySceneAnimations();
            sm->getRootSceneNode()->_update(true, false);
            Ogre::FrameEvent ev{};
            Ogre::Root::getSingleton()._fireFrameRenderingQueued(ev); // refresh cached bone matrices
            for (EntState& es : skel) es.e->_updateAnimation();
            Shot shot;
            if (!shotAt(t, &shot)) { shotError = QStringLiteral("could not evaluate the camera at t=%1").arg(t); return false; }
            if (!validateLens(shot.lens, &shotError)) return false;
            out->position = shot.position;
            out->orientation = shot.orientation;
            out->fovYDegrees = shot.lens.fovYDeg;
            out->nearClip = shot.lens.nearClip;
            out->farClip = shot.lens.farClip;
            return true;
        },
        frames, error);

    restore(nodeStates);
    for (EntState& es : skel) {
        for (const StateSnap& s : es.all) { s.st->setEnabled(s.enabled); s.st->setLoop(s.loop); s.st->setTimePosition(s.time); }
        es.e->removeSoftwareAnimationRequest(true);
    }
    for (const NodeSnap& n : nodeSnaps) {
        if (!sm->hasSceneNode(n.name)) continue;
        Ogre::SceneNode* node = sm->getSceneNode(n.name);
        node->setPosition(n.pos); node->setScale(n.scale); node->setOrientation(n.rot);
    }
    sm->getRootSceneNode()->_update(true, false);
    if (!ok && !shotError.isEmpty() && error) *error = shotError;
    return ok;
}

} // namespace CameraObjects
