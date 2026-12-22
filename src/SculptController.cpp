#include "SculptController.h"

#include "EditModeController.h"
#include "EditableMesh.h"
#include "Manager.h"
#include "ModelingOps.h"
#include "OgreWidget.h"
#include "SelectionSet.h"
#include "SentryReporter.h"
#include "SpaceCamera.h"
#include "UndoManager.h"
#include "commands/LatticeCommands.h"

#include <OgreCamera.h>
#include <OgreEntity.h>
#include <OgreManualObject.h>
#include <OgreMesh.h>
#include <OgreSceneManager.h>
#include <OgreRay.h>
#include <OgreSceneNode.h>

#include <QJsonObject>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <limits>

SculptController* SculptController::m_pSingleton = nullptr;

SculptController* SculptController::instance()
{
    if (!m_pSingleton) m_pSingleton = new SculptController();
    return m_pSingleton;
}

SculptController* SculptController::qmlInstance(QQmlEngine*, QJSEngine*)
{
    auto* inst = instance();
    QQmlEngine::setObjectOwnership(inst, QQmlEngine::CppOwnership);
    // canSculpt depends on the selection and on Edit mode: let the bindings that read it refresh.
    if (auto* sel = SelectionSet::getSingleton())
        QObject::connect(sel, &SelectionSet::selectionChanged, inst, &SculptController::changed, Qt::UniqueConnection);
    if (auto* edit = EditModeController::instance())
        QObject::connect(edit, &EditModeController::editModeChanged, inst, &SculptController::changed, Qt::UniqueConnection);
    return inst;
}

void SculptController::kill()
{
    delete m_pSingleton;
    m_pSingleton = nullptr;
}

Ogre::Entity* SculptController::selectedEntity(QString* why) const
{
    auto* sel = SelectionSet::getSingleton();
    const QList<Ogre::Entity*> ents = sel ? sel->getResolvedEntities() : QList<Ogre::Entity*>();
    if (ents.size() != 1 || !ents.first() || !ents.first()->getMesh()) { if (why) *why = tr("Select exactly one mesh to sculpt."); return nullptr; }
    if (ents.first()->hasSkeleton()) { if (why) *why = tr("Sculpting a skinned mesh is not supported."); return nullptr; }
    return ents.first();
}

bool SculptController::canSculpt() const { return selectedEntity() != nullptr; }

bool SculptController::setEnabled(bool on)
{
    if (on == m_enabled) return true;
    if (on) {
        QString why;
        if (!selectedEntity(&why)) { setStatus(why); return false; }
        // Sculpt lives in the Edit workflow: arming it leaves vertex editing (which owns the vertex buffers) but the
        // UI stays in Edit mode, so flag it armed BEFORE the exit (EditorModeController checks enabled()).
        m_enabled = true;
        if (auto* edit = EditModeController::instance(); edit && edit->isEditModeActive()) edit->exitEditMode(true);
    } else {
        if (m_strokeActive) endStroke();
        clearHover();
    }
    m_enabled = on;
    SentryReporter::addBreadcrumb(QStringLiteral("mesh.sculpt.toggle"), on ? QStringLiteral("on") : QStringLiteral("off"));
    setStatus(on ? tr("Sculpt brush armed: drag over the mesh.") : QString());
    return true;
}

bool SculptController::setMode(const QString& id)
{
    ModelingOps::SculptMode m;
    if (!ModelingOps::sculptModeFromId(id, &m)) return false;
    m_mode = id.toLower();
    emit changed();
    return true;
}

void SculptController::setRadius(double f) { m_radius = std::clamp(f, 0.005, 0.8); emit changed(); }
void SculptController::setStrength(double s) { m_strength = std::clamp(s, 0.0, 1.0); emit changed(); }

bool SculptController::setFalloff(const QString& id)
{
    ModelingOps::Falloff f;
    if (!ModelingOps::falloffFromId(id, &f)) return false;
    m_falloff = id.toLower();
    emit changed();
    return true;
}

bool SculptController::setMirrorAxis(const QString& id)
{
    const QString k = id.toLower();
    if (k != "off" && k != "x" && k != "y" && k != "z") return false;
    m_mirror = k;
    emit changed();
    return true;
}

bool SculptController::worldToScreen(OgreWidget* widget, const Ogre::Vector3& world, QPoint* out)
{
    auto* sc = widget ? widget->getSpaceCamera() : nullptr;
    Ogre::Camera* cam = sc ? sc->getCamera() : nullptr;
    if (!cam) return false;
    int vw = 0, vh = 0;
    widget->pixelSizeForCameraPicking(vw, vh);
    const Ogre::Vector4 clip = cam->getProjectionMatrix() * (cam->getViewMatrix() * Ogre::Vector4(world, 1.0f));
    if (clip.w <= 1e-6f || vw <= 0 || vh <= 0) return false;
    *out = QPoint(int(std::lround((clip.x / clip.w * 0.5f + 0.5f) * vw)), int(std::lround((1.0f - (clip.y / clip.w * 0.5f + 0.5f)) * vh)));
    return true;
}

bool SculptController::hit(OgreWidget* widget, const QPoint& pos, const EditableMesh* mesh, Ogre::Vector3* localHit,
                           Ogre::Vector3* localDir, Ogre::Vector3* localNormal) const
{
    auto* sc = widget ? widget->getSpaceCamera() : nullptr;
    Ogre::Camera* cam = sc ? sc->getCamera() : nullptr;
    Ogre::Entity* entity = selectedEntity();
    if (!cam || !entity || !mesh || !entity->getParentSceneNode()) return false;
    int vw = 0, vh = 0;
    widget->pixelSizeForCameraPicking(vw, vh);
    if (vw <= 0 || vh <= 0) return false;
    const Ogre::Ray ray = cam->getCameraToViewportRay(float(pos.x()) / vw, float(pos.y()) / vh);
    const Ogre::Affine3 inv = entity->getParentSceneNode()->_getFullTransform().inverse();
    const Ogre::Vector3 o = inv * ray.getOrigin();
    Ogre::Vector3 d = inv * (ray.getOrigin() + ray.getDirection()) - o;
    d.normalise();
    float best = std::numeric_limits<float>::max();
    Ogre::Vector3 bestN = Ogre::Vector3::UNIT_Y;
    for (const auto& sm : mesh->subMeshes()) {
        for (const auto& t : sm.triangles) {
            const Ogre::Vector3& a = sm.vertices[t.indices[0]].position;
            const Ogre::Vector3& b = sm.vertices[t.indices[1]].position;
            const Ogre::Vector3& c = sm.vertices[t.indices[2]].position;
            const Ogre::Vector3 e1 = b - a, e2 = c - a, p = d.crossProduct(e2);
            const float det = e1.dotProduct(p);
            if (std::fabs(det) < 1e-12f) continue;
            const float inv = 1.0f / det;
            const Ogre::Vector3 s = o - a;
            const float u = s.dotProduct(p) * inv;
            if (u < 0 || u > 1) continue;
            const Ogre::Vector3 q = s.crossProduct(e1);
            const float v = d.dotProduct(q) * inv;
            if (v < 0 || u + v > 1) continue;
            const float tt = e2.dotProduct(q) * inv;
            if (tt > 1e-6f && tt < best) { best = tt; bestN = e1.crossProduct(e2); }
        }
    }
    if (best == std::numeric_limits<float>::max()) return false;
    *localHit = o + d * best;
    *localDir = d;
    if (localNormal) { bestN.normalise(); if (bestN.dotProduct(d) > 0) bestN = -bestN; *localNormal = bestN; }
    return true;
}

bool SculptController::beginStroke(OgreWidget* widget, const QPoint& pos)
{
    if (!m_enabled || m_strokeActive) return false;
    QString why;
    Ogre::Entity* entity = selectedEntity(&why);
    if (!entity) { setStatus(why); return false; }
    auto mesh = std::make_unique<EditableMesh>();
    if (!mesh->loadFromEntity(entity)) { setStatus(tr("Could not read the mesh's vertex data.")); return false; }
    m_mesh = std::move(mesh);
    m_name = entity->getName();
    m_identity = entity->getMesh().get();
    m_rest.clear();
    m_restNormals.clear();
    Ogre::Vector3 mn(1e30f), mx(-1e30f);
    for (const auto& sm : m_mesh->subMeshes()) {
        std::vector<Ogre::Vector3> p, n;
        for (const auto& v : sm.vertices) { p.push_back(v.position); n.push_back(v.normal); mn.makeFloor(v.position); mx.makeCeil(v.position); }
        m_rest.push_back(std::move(p));
        m_restNormals.push_back(std::move(n));
    }
    m_radiusLocal = std::max(1e-5f, float(m_radius) * (mx - mn).length());
    Ogre::Vector3 h, dir;
    m_dabs = 0;   // a stroke that misses the mesh must not report the previous stroke's count
    if (!hit(widget, pos, m_mesh.get(), &h, &dir)) { m_mesh.reset(); return true; } // armed: swallow a click that misses the mesh
    m_strokeActive = true;
    m_dabs = 0;
    m_grabLast = m_lastDab = h;
    m_grabDir = dir;
    SentryReporter::addBreadcrumb(QStringLiteral("mesh.sculpt.stroke"), QStringLiteral("begin %1").arg(m_mode));
    dab(h, Ogre::Vector3::ZERO);
    return true;
}

void SculptController::dab(const Ogre::Vector3& center, const Ogre::Vector3& delta)
{
    if (!m_mesh) return;
    ModelingOps::SculptDab d;
    ModelingOps::sculptModeFromId(m_mode, &d.mode);
    ModelingOps::falloffFromId(m_falloff, &d.falloff);
    d.center = center;
    d.delta = delta;
    d.radius = m_radiusLocal;
    d.strength = float(m_strength);
    d.mirrorAxis = m_mirror == "x" ? 0 : m_mirror == "y" ? 1 : m_mirror == "z" ? 2 : -1;
    int moved = 0;
    for (auto& sm : m_mesh->subMeshes()) {
        const ModelingOps::Result r = ModelingOps::sculptDab(sm, d);
        if (r.ok) moved += r.created;
    }
    if (moved > 0) { ++m_dabs; flush(); }
}

void SculptController::flush()
{
    if (m_flushPending) return;
    m_flushPending = true;
    QTimer::singleShot(0, this, [this]() {
        if (!m_flushPending) return;
        m_flushPending = false;
        if (!m_mesh) return;
        Ogre::Entity* e = selectedEntity();
        if (e && e->getMesh().get() == m_identity) m_mesh->commitToEntity(e, /*recomputeNormals=*/true);
    });
}

void SculptController::updateStroke(OgreWidget* widget, const QPoint& pos)
{
    if (!m_strokeActive) return;
    Ogre::Vector3 h, dir;
    if (m_mode == "grab") {
        // Drag the grabbed point across the plane through it facing the camera.
        Ogre::Entity* entity = selectedEntity();
        auto* sc = widget ? widget->getSpaceCamera() : nullptr;
        Ogre::Camera* cam = sc ? sc->getCamera() : nullptr;
        if (!entity || !cam || !entity->getParentSceneNode()) return;
        int vw = 0, vh = 0;
        widget->pixelSizeForCameraPicking(vw, vh);
        const Ogre::Ray ray = cam->getCameraToViewportRay(float(pos.x()) / vw, float(pos.y()) / vh);
        const Ogre::Affine3 inv = entity->getParentSceneNode()->_getFullTransform().inverse();
        const Ogre::Vector3 o = inv * ray.getOrigin();
        Ogre::Vector3 d = inv * (ray.getOrigin() + ray.getDirection()) - o;
        d.normalise();
        const float denom = d.dotProduct(m_grabDir);
        if (std::fabs(denom) < 1e-6f) return;
        const float t = (m_grabLast - o).dotProduct(m_grabDir) / denom;
        const Ogre::Vector3 p = o + d * t;
        const Ogre::Vector3 delta = p - m_grabLast;
        if (delta.squaredLength() < 1e-14f) return;
        dab(m_grabLast, delta);
        m_grabLast = p;
        return;
    }
    if (!hit(widget, pos, m_mesh.get(), &h, &dir)) return;
    if ((h - m_lastDab).length() < 0.25f * m_radiusLocal) return; // dab spacing
    m_lastDab = h;
    dab(h, Ogre::Vector3::ZERO);
}

void SculptController::endStroke()
{
    if (!m_strokeActive) { m_mesh.reset(); return; }
    m_strokeActive = false;
    // Commit synchronously so the undo command sees the final geometry on the GPU.
    m_flushPending = false;
    Ogre::Entity* e = selectedEntity();
    if (m_mesh && e && e->getMesh().get() == m_identity && m_dabs > 0) {
        m_mesh->commitToEntity(e, /*recomputeNormals=*/true);
        LatticeCmd::Positions deformed;
        for (const auto& sm : m_mesh->subMeshes()) {
            std::vector<Ogre::Vector3> p;
            for (const auto& v : sm.vertices) p.push_back(v.position);
            deformed.push_back(std::move(p));
        }
        auto* cmd = new LatticeApplyCommand(m_name, m_identity, m_rest, m_restNormals, std::move(deformed), QJsonObject(), /*alreadyApplied=*/true);
        cmd->setText(tr("Sculpt stroke (%1)").arg(m_mode));
        UndoManager::getSingleton()->push(cmd);
        setStatus(tr("Sculpt stroke: %1 dab(s).").arg(m_dabs));
    }
    SentryReporter::addBreadcrumb(QStringLiteral("mesh.sculpt.stroke"), QStringLiteral("end dabs=%1").arg(m_dabs));
    m_mesh.reset();
    m_hoverMesh.reset(); // the geometry changed: reload on the next hover
}

int SculptController::strokePoints(OgreWidget* widget, const std::vector<QPoint>& screenPoints,
                                   const std::vector<Ogre::Vector3>& worldPoints, QString* error)
{
    std::vector<QPoint> pts = screenPoints;
    if (pts.empty())
        for (const Ogre::Vector3& w : worldPoints) {
            QPoint p;
            if (!worldToScreen(widget, w, &p)) { *error = QStringLiteral("a world point is behind the camera"); return -1; }
            pts.push_back(p);
        }
    if (pts.empty()) { *error = QStringLiteral("no points"); return -1; }
    if (!m_enabled) { *error = QStringLiteral("the sculpt brush is not armed (sculpt_set_brush {enabled:true})"); return -1; }
    if (!beginStroke(widget, pts.front())) { *error = m_status.isEmpty() ? QStringLiteral("cannot start a stroke") : m_status; return -1; }
    // Interpolate between samples so a sparse polyline still dabs at brush spacing.
    QPoint prev = pts.front();
    for (size_t i = 1; i < pts.size(); ++i) {
        const int steps = std::max(1, int(std::ceil(std::hypot(double(pts[i].x() - prev.x()), double(pts[i].y() - prev.y())) / 6.0)));
        for (int s = 1; s <= steps; ++s)
            updateStroke(widget, QPoint(prev.x() + (pts[i].x() - prev.x()) * s / steps, prev.y() + (pts[i].y() - prev.y()) * s / steps));
        prev = pts[i];
    }
    const int dabs = m_dabs;
    endStroke();
    return dabs;
}


// ---------------------------------------------------------------- brush ring

void SculptController::clearHover()
{
    if (m_ring) m_ring->setVisible(false);
    m_hoverMesh.reset();
}

void SculptController::updateHover(OgreWidget* widget, const QPoint& pos)
{
    if (!m_enabled || m_strokeActive) { if (m_ring) m_ring->setVisible(false); return; }
    Ogre::Entity* entity = selectedEntity();
    if (!entity || !entity->getParentSceneNode()) { clearHover(); return; }
    if (!m_hoverMesh || m_hoverIdentity != entity->getMesh().get()) {
        auto mesh = std::make_unique<EditableMesh>();
        if (!mesh->loadFromEntity(entity)) { clearHover(); return; }
        m_hoverMesh = std::move(mesh);
        m_hoverIdentity = entity->getMesh().get();
        Ogre::Vector3 mn(1e30f), mx(-1e30f);
        for (const auto& sm : m_hoverMesh->subMeshes())
            for (const auto& v : sm.vertices) { mn.makeFloor(v.position); mx.makeCeil(v.position); }
        m_hoverDiagonal = (mx - mn).length();
    }
    Ogre::Vector3 h, dir, n;
    if (!hit(widget, pos, m_hoverMesh.get(), &h, &dir, &n)) { if (m_ring) m_ring->setVisible(false); return; }
    drawRing(entity, h, n, float(m_radius) * m_hoverDiagonal);
}

void SculptController::drawRing(Ogre::Entity* entity, const Ogre::Vector3& localCenter, const Ogre::Vector3& localNormal, float localRadius)
{
    Ogre::SceneManager* sm = Manager::getSingleton()->getSceneMgr();
    if (!sm || !entity->getParentSceneNode()) return;
    const Ogre::Affine3 xf = entity->getParentSceneNode()->_getFullTransform();
    const Ogre::Vector3 c = xf * localCenter;
    Ogre::Vector3 nw = xf.linear() * localNormal;
    nw.normalise();
    const Ogre::Vector3 sc = entity->getParentSceneNode()->_getDerivedScale();
    const float r = localRadius * (sc.x + sc.y + sc.z) / 3.0f;
    Ogre::Vector3 u = nw.crossProduct(std::fabs(nw.y) < 0.9f ? Ogre::Vector3::UNIT_Y : Ogre::Vector3::UNIT_X);
    u.normalise();
    const Ogre::Vector3 v = nw.crossProduct(u);
    if (!m_ring) {
        const std::string name = "Unnamed_SculptBrushRing";
        if (sm->hasManualObject(name)) sm->destroyManualObject(name);
        m_ring = sm->createManualObject(name);
        m_ring->setQueryFlags(0);
        m_ring->setRenderQueueGroup(Ogre::RENDER_QUEUE_OVERLAY);
        m_ringNode = sm->getRootSceneNode()->createChildSceneNode("Unnamed_SculptBrushRingNode");
        m_ringNode->attachObject(m_ring);
    }
    m_ring->clear();
    m_ring->begin("BaseWhiteNoLighting", Ogre::RenderOperation::OT_LINE_STRIP);
    const Ogre::ColourValue col(1.0f, 0.85f, 0.2f, 1.0f);
    const float lift = 0.002f * r;
    for (int i = 0; i <= 64; ++i) {
        const float a = float(i) / 64.0f * 6.2831853f;
        m_ring->position(c + nw * lift + (u * std::cos(a) + v * std::sin(a)) * r);
        m_ring->colour(col);
    }
    m_ring->end();
    m_ring->setVisible(true);
}
