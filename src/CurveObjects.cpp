/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "CurveObjects.h"

#include "Manager.h"
#include "OgreWidget.h"
#include "SelectionSet.h"
#include "SpaceCamera.h"
#include "UndoManager.h"
#include "SculptController.h"
#include "ProceduralTools.h"
#include "SentryReporter.h"

#include <OgreCamera.h>
#include <OgreManualObject.h>
#include <OgreRay.h>
#include <OgreMaterialManager.h>
#include <OgreSceneManager.h>
#include <OgreSceneNode.h>
#include <OgreTechnique.h>

#include <cmath>
#include <functional>

namespace CurveObjects {

namespace {
constexpr const char* kTag = "scene_curve";
constexpr const char* kLineMat = "Curve/Line";
constexpr const char* kPointMat = "Curve/Point";
const std::string kOverlayPrefix = "Unnamed_CurveOverlay_"; // "Unnamed_" keeps it out of the scene tree

Ogre::MaterialPtr ensureMaterial(const char* name, float pointSize)
{
    auto& mm = Ogre::MaterialManager::getSingleton();
    Ogre::MaterialPtr mat = mm.getByName(name);
    if (mat) return mat;
    mat = mm.create(name, Ogre::ResourceGroupManager::INTERNAL_RESOURCE_GROUP_NAME);
    Ogre::Pass* pass = mat->getTechnique(0)->getPass(0);
    pass->setLightingEnabled(false);
    pass->setVertexColourTracking(Ogre::TVC_DIFFUSE);
    pass->setCullingMode(Ogre::CULL_NONE);
    pass->setDepthCheckEnabled(false);
    pass->setDepthWriteEnabled(false);
    if (pointSize > 0.0f) { pass->setPointSize(pointSize); pass->setPointSpritesEnabled(false); }
    else pass->setLineWidth(1.5f);
    return mat;
}

Ogre::SceneManager* scene() { return Manager::getSingletonPtr() ? Manager::getSingleton()->getSceneMgr() : nullptr; }

void destroyOverlay(const std::string& curveName)
{
    Ogre::SceneManager* sm = scene();
    if (!sm) return;
    const std::string node = kOverlayPrefix + curveName;
    const std::string line = "CurveLine_" + curveName, pts = "CurvePoints_" + curveName;
    if (sm->hasSceneNode(node)) {
        Ogre::SceneNode* n = sm->getSceneNode(node);
        n->detachAllObjects();
        if (n->getParent()) n->getParent()->removeChild(n);
        sm->destroySceneNode(n);
    }
    if (sm->hasManualObject(line)) sm->destroyManualObject(line);
    if (sm->hasManualObject(pts)) sm->destroyManualObject(pts);
}

void drawOverlay(Ogre::SceneNode* node, const Curve& c)
{
    Ogre::SceneManager* sm = scene();
    if (!sm) return;
    const std::string name = node->getName();
    destroyOverlay(name);
    ensureMaterial(kLineMat, 0.0f);
    ensureMaterial(kPointMat, 7.0f);
    Ogre::SceneNode* overlay = sm->createSceneNode(kOverlayPrefix + name);
    node->addChild(overlay);

    Ogre::ManualObject* line = sm->createManualObject("CurveLine_" + name);
    line->setQueryFlags(0);
    line->setRenderQueueGroup(Ogre::RENDER_QUEUE_OVERLAY - 1);
    const std::vector<Ogre::Vector3> s = sample(c);
    const Ogre::ColourValue lineCol(1.0f, 0.78f, 0.2f, 1.0f), ptCol(1.0f, 0.35f, 0.1f, 1.0f);
    line->begin(kLineMat, Ogre::RenderOperation::OT_LINE_STRIP);
    for (const Ogre::Vector3& p : s) { line->position(p); line->colour(lineCol); }
    if (c.closed && !s.empty()) { line->position(s.front()); line->colour(lineCol); }
    line->end();
    overlay->attachObject(line);

    Ogre::ManualObject* pts = sm->createManualObject("CurvePoints_" + name);
    pts->setQueryFlags(0);
    pts->setRenderQueueGroup(Ogre::RENDER_QUEUE_OVERLAY);
    pts->begin(kPointMat, Ogre::RenderOperation::OT_POINT_LIST);
    for (const Ogre::Vector3& p : c.points) { pts->position(p); pts->colour(ptCol); }
    pts->end();
    overlay->attachObject(pts);
}
} // namespace

bool validate(const Curve& c, QString* error)
{
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    if (c.points.size() < 2) return fail(QStringLiteral("a curve needs at least 2 points"));
    if (c.points.size() > 10000) return fail(QStringLiteral("a curve is limited to 10000 points"));
    for (size_t i = 0; i < c.points.size(); ++i)
        if (!std::isfinite(c.points[i].x) || !std::isfinite(c.points[i].y) || !std::isfinite(c.points[i].z))
            return fail(QStringLiteral("point %1 is not finite").arg(i));
    if (c.samplesPerSpan < 1 || c.samplesPerSpan > 64) return fail(QStringLiteral("samples per span must be between 1 and 64"));
    if (c.closed && c.points.size() < 3) return fail(QStringLiteral("a closed curve needs at least 3 points"));
    return true;
}

std::vector<Ogre::Vector3> sample(const Curve& c)
{
    if (!c.smooth) return c.points;
    return ProceduralTools::sampleCurve(c.points, c.samplesPerSpan, c.closed);
}

Ogre::SceneNode* create(const QString& name, const Ogre::Vector3& position, const Curve& curve, QString* error)
{
    auto fail = [&](const QString& m) -> Ogre::SceneNode* { if (error) *error = m; return nullptr; };
    if (name.isEmpty()) return fail(QStringLiteral("a curve needs a name"));
    if (!validate(curve, error)) return nullptr;
    Manager* mgr = Manager::getSingletonPtr();
    if (!mgr) return fail(QStringLiteral("no scene"));
    if (mgr->hasSceneNode(name)) return fail(QStringLiteral("a node named '%1' already exists").arg(name));
    Ogre::SceneNode* node = mgr->addSceneNode(name);
    if (!node) return fail(QStringLiteral("could not create the curve node"));
    node->setPosition(position);
    node->getUserObjectBindings().setUserAny(kTag, Ogre::Any(curve));
    drawOverlay(node, curve);
    SentryReporter::addBreadcrumb("scene.curve.create", name);
    return node;
}

bool isCurve(const Ogre::SceneNode* node)
{
    return node && node->getUserObjectBindings().getUserAny(kTag).has_value();
}

bool get(const Ogre::SceneNode* node, Curve* out)
{
    if (!isCurve(node)) return false;
    *out = Ogre::any_cast<Curve>(node->getUserObjectBindings().getUserAny(kTag));
    return true;
}

bool set(Ogre::SceneNode* node, const Curve& curve, QString* error)
{
    if (!isCurve(node)) { if (error) *error = QStringLiteral("not a curve object"); return false; }
    if (!validate(curve, error)) return false;
    node->getUserObjectBindings().setUserAny(kTag, Ogre::Any(curve));
    drawOverlay(node, curve);
    SentryReporter::addBreadcrumb("scene.curve.edit", QString::fromStdString(node->getName()));
    return true;
}

void remove(const QString& name)
{
    Manager* mgr = Manager::getSingletonPtr();
    if (!mgr || !mgr->hasSceneNode(name)) return;
    destroyOverlay(name.toStdString());
    mgr->destroySceneNode(mgr->getSceneMgr()->getSceneNode(name.toStdString()));
}

QStringList names()
{
    QStringList out;
    Ogre::SceneManager* sm = scene();
    if (!sm) return out;
    std::function<void(Ogre::SceneNode*)> walk = [&](Ogre::SceneNode* n) {
        if (isCurve(n)) out << QString::fromStdString(n->getName());
        for (Ogre::Node* c : n->getChildren())
            if (auto* sn = dynamic_cast<Ogre::SceneNode*>(c)) walk(sn);
    };
    walk(sm->getRootSceneNode());
    out.sort();
    return out;
}

std::vector<Ogre::Vector3> sampleWorld(const Ogre::SceneNode* node)
{
    Curve c;
    if (!get(node, &c)) return {};
    std::vector<Ogre::Vector3> pts = sample(c);
    const Ogre::Matrix4 xf = node->_getFullTransform();
    for (Ogre::Vector3& p : pts) p = xf * p;
    return pts;
}

void setOverlaysVisible(bool visible)
{
    for (const QString& n : names()) {
        const std::string o = kOverlayPrefix + n.toStdString();
        Ogre::SceneManager* sm = scene();
        if (sm && sm->hasSceneNode(o)) sm->getSceneNode(o)->setVisible(visible);
    }
}


EditCommand::EditCommand(const QString& name, Curve before, Curve after, bool alreadyApplied)
    : QUndoCommand(QStringLiteral("Edit curve %1").arg(name)), mName(name), mBefore(std::move(before)), mAfter(std::move(after)),
      mSkipFirstRedo(alreadyApplied) {}
void EditCommand::redo()
{
    if (mSkipFirstRedo) { mSkipFirstRedo = false; return; }
    apply(mAfter);
}
void EditCommand::undo() { apply(mBefore); }
void EditCommand::apply(const Curve& c)
{
    Manager* m = Manager::getSingletonPtr();
    if (!m || !m->hasSceneNode(mName)) return;
    QString e;
    set(m->getSceneMgr()->getSceneNode(mName.toStdString()), c, &e);
}

// --------------------------------------------------------------- viewport gizmo

namespace Gizmo {
namespace {
struct DragState {
    bool active = false;
    QString name;
    int index = -1;
    Curve before;
    Ogre::Vector3 planePoint = Ogre::Vector3::ZERO; ///< world position of the grabbed point at press
    Ogre::Vector3 planeNormal = Ogre::Vector3::UNIT_Z;
    Ogre::Vector3 grabOffset = Ogre::Vector3::ZERO; ///< world offset between the press ray hit and the point
};
DragState g;

bool cameraRay(OgreWidget* widget, const QPoint& pos, Ogre::Ray* ray, Ogre::Camera** camOut)
{
    auto* sc = widget ? widget->getSpaceCamera() : nullptr;
    Ogre::Camera* cam = sc ? sc->getCamera() : nullptr;
    if (!cam) return false;
    int vw = 0, vh = 0;
    widget->pixelSizeForCameraPicking(vw, vh);
    if (vw <= 0 || vh <= 0) return false;
    *ray = cam->getCameraToViewportRay(float(pos.x()) / vw, float(pos.y()) / vh);
    if (camOut) *camOut = cam;
    return true;
}

bool hitPlane(const Ogre::Ray& ray, const Ogre::Vector3& point, const Ogre::Vector3& normal, Ogre::Vector3* out)
{
    const float denom = ray.getDirection().dotProduct(normal);
    if (std::fabs(denom) < 1e-6f) return false;
    const float t = (point - ray.getOrigin()).dotProduct(normal) / denom;
    if (t < 0) return false;
    *out = ray.getOrigin() + ray.getDirection() * t;
    return true;
}
} // namespace

Ogre::SceneNode* selectedCurve()
{
    auto* sel = SelectionSet::getSingleton();
    if (!sel) return nullptr;
    for (Ogre::SceneNode* n : sel->getNodesSelectionList())
        if (n && isCurve(n)) return n;
    return nullptr;
}

bool dragging() { return g.active; }

bool pointWorld(const QString& name, int index, Ogre::Vector3* out)
{
    Manager* m = Manager::getSingletonPtr();
    if (!m || !m->hasSceneNode(name)) return false;
    Ogre::SceneNode* n = m->getSceneMgr()->getSceneNode(name.toStdString());
    Curve c;
    if (!get(n, &c) || index < 0 || index >= int(c.points.size())) return false;
    *out = n->_getFullTransform() * c.points[size_t(index)];
    return true;
}

bool beginDrag(OgreWidget* widget, const QPoint& pos)
{
    Ogre::SceneNode* node = selectedCurve();
    Ogre::Ray ray;
    Ogre::Camera* cam = nullptr;
    Curve c;
    if (!node || !get(node, &c) || !cameraRay(widget, pos, &ray, &cam)) return false;
    const Ogre::Affine3 xf = node->_getFullTransform();
    int best = -1;
    double bestD = 144.0; // 12 px
    for (size_t i = 0; i < c.points.size(); ++i) {
        QPoint sp;
        if (!SculptController::worldToScreen(widget, xf * c.points[i], &sp)) continue;
        const double dx = sp.x() - pos.x(), dy = sp.y() - pos.y();
        if (dx * dx + dy * dy < bestD) { bestD = dx * dx + dy * dy; best = int(i); }
    }
    if (best < 0) return false;
    g = DragState();
    g.active = true;
    g.name = QString::fromStdString(node->getName());
    g.index = best;
    g.before = c;
    g.planePoint = xf * c.points[size_t(best)];
    g.planeNormal = cam->getRealDirection();
    Ogre::Vector3 hitP;
    g.grabOffset = hitPlane(ray, g.planePoint, g.planeNormal, &hitP) ? (g.planePoint - hitP) : Ogre::Vector3::ZERO;
    return true;
}

void updateDrag(OgreWidget* widget, const QPoint& pos)
{
    if (!g.active) return;
    Manager* m = Manager::getSingletonPtr();
    if (!m || !m->hasSceneNode(g.name)) { g = DragState(); return; }
    Ogre::SceneNode* node = m->getSceneMgr()->getSceneNode(g.name.toStdString());
    Ogre::Ray ray;
    Ogre::Vector3 hitP;
    if (!cameraRay(widget, pos, &ray, nullptr) || !hitPlane(ray, g.planePoint, g.planeNormal, &hitP)) return;
    Curve c = g.before;
    if (size_t(g.index) >= c.points.size()) { g = DragState(); return; }
    c.points[size_t(g.index)] = node->_getFullTransform().inverse() * (hitP + g.grabOffset);
    QString e;
    set(node, c, &e);
}

void endDrag()
{
    if (!g.active) return;
    Manager* m = Manager::getSingletonPtr();
    if (m && m->hasSceneNode(g.name)) {
        Curve after;
        if (get(m->getSceneMgr()->getSceneNode(g.name.toStdString()), &after)
            && size_t(g.index) < after.points.size() && size_t(g.index) < g.before.points.size()   // another edit may have shortened the curve
            && (after.points[size_t(g.index)] - g.before.points[size_t(g.index)]).squaredLength() > 1e-12f) {
            SentryReporter::addBreadcrumb(QStringLiteral("scene.curve.drag"), QStringLiteral("point %1").arg(g.index));
            UndoManager::getSingleton()->push(new EditCommand(g.name, g.before, after, /*alreadyApplied=*/true));
        }
    }
    g = DragState();
}
} // namespace Gizmo

} // namespace CurveObjects
