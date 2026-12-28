#include "MeshWrapScene.h"
#include "ModelTurntableRenderer.h"
#include "EditableMesh.h"
#include "Manager.h"
#include "UndoManager.h"
#include "SentryReporter.h"
#include "commands/LatticeCommands.h"

#include <QPoint>
#include <QVector>
#include <cmath>
#include <OgreEntity.h>
#include <OgreMesh.h>
#include <OgreSceneNode.h>
#include <OgreMatrix4.h>

namespace MeshWrapScene {

namespace {

struct Flat { std::vector<float> v; std::vector<int> f; };

Ogre::Matrix4 worldOf(Ogre::Entity* e)
{
    Ogre::SceneNode* n = e->getParentSceneNode();
    return n ? n->_getFullTransform() : Ogre::Matrix4::IDENTITY;
}

Flat flatten(EditableMesh& m, const Ogre::Matrix4& xf)
{
    Flat out;
    int base = 0;
    for (const auto& sm : m.subMeshes()) {
        for (const auto& v : sm.vertices) {
            const Ogre::Vector3 p = xf * v.position;
            out.v.insert(out.v.end(), {p.x, p.y, p.z});
        }
        for (const auto& t : sm.triangles)
            out.f.insert(out.f.end(), {base + int(t.indices[0]), base + int(t.indices[1]), base + int(t.indices[2])});
        base += int(sm.vertices.size());
    }
    return out;
}

}  // namespace

bool prepare(Ogre::Entity* source, Ogre::Entity* target, Job& job, QString* error)
{
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    if (!source || !target) return fail(QStringLiteral("source and target entities are required"));
    if (source == target) return fail(QStringLiteral("source and target must be different entities"));
    EditableMesh sm, tm;
    if (!sm.loadFromEntity(source)) return fail(QStringLiteral("could not read the source mesh"));
    if (!tm.loadFromEntity(target)) return fail(QStringLiteral("could not read the target mesh"));
    job.sourceWorld = worldOf(source);
    Flat s = flatten(sm, job.sourceWorld), t = flatten(tm, worldOf(target));
    job.srcV = std::move(s.v); job.srcF = std::move(s.f); job.tgtV = std::move(t.v); job.tgtF = std::move(t.f);
    job.sourceName = source->getName();
    job.meshIdentity = source->getMesh().get();
    job.rest.clear(); job.restNormals.clear();
    for (const auto& sub : sm.subMeshes()) {
        std::vector<Ogre::Vector3> a, n;
        for (const auto& v : sub.vertices) { a.push_back(v.position); n.push_back(v.normal); }
        job.rest.push_back(std::move(a)); job.restNormals.push_back(std::move(n));
    }
    return true;
}

bool prepareSource(Ogre::Entity* source, Job& job, QString* error)
{
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    if (!source) return fail(QStringLiteral("no source entity"));
    EditableMesh sm;
    if (!sm.loadFromEntity(source)) return fail(QStringLiteral("could not read the source mesh"));
    job.sourceWorld = worldOf(source);
    Flat s = flatten(sm, job.sourceWorld);
    job.srcV = std::move(s.v); job.srcF = std::move(s.f);
    job.sourceName = source->getName();
    job.meshIdentity = source->getMesh().get();
    job.rest.clear(); job.restNormals.clear();
    for (const auto& sub : sm.subMeshes()) {
        std::vector<Ogre::Vector3> a, n;
        for (const auto& v : sub.vertices) { a.push_back(v.position); n.push_back(v.normal); }
        job.rest.push_back(std::move(a)); job.restNormals.push_back(std::move(n));
    }
    return true;
}

bool restore(Ogre::Entity* source, const Job& job, QString* error)
{
    return LatticeCmd::writePositionsToEntity(source->getName(), job.rest, &job.restNormals,
                                              /*recomputeNormals=*/false, job.meshIdentity ? static_cast<const Ogre::Mesh*>(job.meshIdentity) : nullptr, error);
}

MeshWrap::Result compute(const Job& job, const MeshWrap::Options& opts)
{
    return MeshWrap::wrap(job.srcV, job.srcF, job.tgtV, job.tgtF, opts);
}

bool commit(Ogre::Entity* source, const Job& job, const MeshWrap::Result& r, bool undoable,
            Report* report, QString* error)
{
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    if (!r.ok) return fail(QString::fromStdString(r.error));
    if (!source || source->getName() != job.sourceName || source->getMesh().get() != job.meshIdentity)
        return fail(QStringLiteral("the source mesh changed while wrapping — nothing was applied"));
    // An in-place edit (lattice, sculpt, vertex move) keeps the entity and mesh identity, so compare the
    // live geometry and placement with what was prepared: applying a stale fit would overwrite the edit,
    // and its undo would restore the pre-edit state.
    {
        const Ogre::Matrix4 nowWorld = worldOf(source);
        for (int r0 = 0; r0 < 4; ++r0)
            for (int c0 = 0; c0 < 4; ++c0)
                if (std::fabs(nowWorld[r0][c0] - job.sourceWorld[r0][c0]) > 1e-5f)
                    return fail(QStringLiteral("the source mesh moved while wrapping — nothing was applied"));
        EditableMesh live;
        if (!live.loadFromEntity(source))
            return fail(QStringLiteral("could not re-read the source mesh — nothing was applied"));
        const auto& subs = live.subMeshes();
        bool same = subs.size() == job.rest.size();
        for (size_t si = 0; same && si < subs.size(); ++si) {
            same = subs[si].vertices.size() == job.rest[si].size();
            for (size_t vi = 0; same && vi < subs[si].vertices.size(); ++vi)
                same = (subs[si].vertices[vi].position - job.rest[si][vi]).squaredLength() < 1e-12f;
        }
        if (!same)
            return fail(QStringLiteral("the source mesh was edited while wrapping — nothing was applied"));
    }
    const Ogre::Matrix4 inv = job.sourceWorld.inverse();
    LatticeCmd::Positions rest = job.rest, restNormals = job.restNormals, wrapped;
    size_t k = 0;
    for (const auto& sub : job.rest) {
        std::vector<Ogre::Vector3> b;
        for (size_t i = 0; i < sub.size(); ++i, ++k)
            b.push_back(inv * Ogre::Vector3(r.positions[k*3], r.positions[k*3+1], r.positions[k*3+2]));
        wrapped.push_back(std::move(b));
    }
    SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.wrap"),
        QStringLiteral("verts=%1 mean=%2%").arg(int(k)).arg(r.meanResidualPct, 0, 'f', 3));
    auto* cmd = new LatticeApplyCommand(source->getName(), source->getMesh().get(), std::move(rest),
                                        std::move(restNormals), std::move(wrapped),
                                        QJsonObject{{"op", "wrap"}}, /*alreadyApplied=*/false);
    cmd->setText(QStringLiteral("Wrap to Target"));
    if (undoable) {
        UndoManager::getSingleton()->push(cmd);   // redo() runs synchronously
        if (!cmd->ok()) return fail(cmd->error());
    } else {
        cmd->redo();
        const bool ok = cmd->ok();
        const QString e = cmd->error();
        delete cmd;
        if (!ok) return fail(e);
    }
    if (report) {
        report->meanResidualPct = r.meanResidualPct; report->maxResidualPct = r.maxResidualPct;
        report->vertices = int(k); report->weldedVertices = r.weldedVertices; report->divergedVertices = r.divergedVertices;
    }
    return true;
}

bool wrapEntity(Ogre::Entity* source, Ogre::Entity* target, const MeshWrap::Options& opts,
                bool undoable, Report* report, QString* error)
{
    Job job;
    if (!prepare(source, target, job, error)) return false;
    return commit(source, job, compute(job, opts), undoable, report, error);
}

QImage renderFrontView(Ogre::Entity* entity, int size, QString* error, bool facesPlusZ)
{
    if (!entity) { if (error) *error = QStringLiteral("no entity"); return {}; }
    const Ogre::AxisAlignedBox box = entity->getWorldBoundingBox(true);
    if (box.isNull() || box.isInfinite()) { if (error) *error = QStringLiteral("the mesh has no bounds"); return {}; }
    const Ogre::Vector3 center = box.getCenter();
    const float radius = std::max(0.001f, box.getHalfSize().length());
    const float fov = 30.0f;
    const float dist = radius / std::sin(Ogre::Degree(fov * 0.5f).valueRadians()) * 1.05f;
    QList<QImage> frames;
    // renderShots draws the whole scene: hide every other mesh so a neighbour overlapping the subject from
    // this camera does not end up in the reference image (restored right after).
    std::vector<Ogre::Entity*> hidden;
    if (Manager* mgr = Manager::getSingletonPtr())
        for (Ogre::Entity* o : mgr->getEntities())
            if (o && o != entity && o->getMovableType() == "Entity" && o->getVisible()) { o->setVisible(false); hidden.push_back(o); }
    const bool ok = ModelTurntableRenderer::renderShots(
        {entity}, size, size, /*studio=*/true, 1,
        [&](int, ModelTurntableRenderer::CameraShot* s) {
            // default: the editor front (-Z) looking toward +Z; facesPlusZ: from +Z looking toward -Z
            s->position = center + Ogre::Vector3(0, 0, facesPlusZ ? dist : -dist);
            s->orientation = facesPlusZ ? Ogre::Quaternion::IDENTITY : Ogre::Quaternion(Ogre::Degree(180), Ogre::Vector3::UNIT_Y);
            s->fovYDegrees = fov;
            s->nearClip = std::max(0.01f, dist - radius * 1.5f);
            s->farClip = dist + radius * 3.0f;
            return true;
        },
        &frames, error);
    for (Ogre::Entity* o : hidden) o->setVisible(true);
    ModelTurntableRenderer::shutdown();   // leave no RTT/camera behind (the live viewport keeps rendering afterwards)
    if (!ok || frames.isEmpty()) return {};
    // The renderer clears to a dark grey; image-conditioned models expect the subject on white.
    QImage img = frames.first().convertToFormat(QImage::Format_RGB888);
    const QRgb bg = img.pixel(0, 0);
    auto isBackground = [&](QRgb p) { return std::abs(qRed(p) - qRed(bg)) < 4 && std::abs(qGreen(p) - qGreen(bg)) < 4 && std::abs(qBlue(p) - qBlue(bg)) < 4; };
    QVector<QPoint> stack;
    std::vector<char> seen(size_t(img.width()) * size_t(img.height()), 0);
    for (int x = 0; x < img.width(); ++x) { stack.append({x, 0}); stack.append({x, img.height() - 1}); }
    for (int y = 0; y < img.height(); ++y) { stack.append({0, y}); stack.append({img.width() - 1, y}); }
    while (!stack.isEmpty()) {
        const QPoint p = stack.takeLast();
        if (p.x() < 0 || p.y() < 0 || p.x() >= img.width() || p.y() >= img.height()) continue;
        char& vis = seen[size_t(p.y()) * size_t(img.width()) + size_t(p.x())];
        if (vis || !isBackground(img.pixel(p))) continue;
        vis = 1;
        img.setPixel(p, qRgb(255, 255, 255));
        stack.append({p.x() + 1, p.y()}); stack.append({p.x() - 1, p.y()});
        stack.append({p.x(), p.y() + 1}); stack.append({p.x(), p.y() - 1});
    }
    return img;
}

}  // namespace MeshWrapScene