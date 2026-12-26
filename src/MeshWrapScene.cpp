#include "MeshWrapScene.h"
#include "EditableMesh.h"
#include "UndoManager.h"
#include "SentryReporter.h"
#include "commands/LatticeCommands.h"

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

}  // namespace MeshWrapScene
