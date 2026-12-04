#include "VertexPaintCommands.h"

#include "EditModeController.h"
#include "SceneOps.h"
#include "SentryReporter.h"
#include "TexturePaintController.h"
#include "UvSeamData.h"

#include <OgreEntity.h>
#include <OgreMesh.h>

VertexPaintSnapshotCommand::VertexPaintSnapshotCommand(const std::string& entityName,
                                                       std::vector<EditableSubMesh> before,
                                                       std::vector<EditableSubMesh> after,
                                                       const QString& text, bool alreadyApplied,
                                                       QUndoCommand* parent)
    : QUndoCommand(text, parent)
    , mEntityName(entityName)
    , mBefore(std::move(before))
    , mAfter(std::move(after))
    , mSkipFirstRedo(alreadyApplied)
{
}

namespace {

bool sameLayout(const std::vector<EditableSubMesh>& a, const std::vector<EditableSubMesh>& b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].vertices.size() != b[i].vertices.size() || a[i].faces.size() != b[i].faces.size()
            || a[i].triangles.size() != b[i].triangles.size())
            return false;
        for (size_t t = 0; t < a[i].triangles.size(); ++t)
            for (int k = 0; k < 3; ++k)
                if (a[i].triangles[t].indices[k] != b[i].triangles[t].indices[k]) return false;
    }
    return true;
}

} // namespace

bool VertexPaintSnapshotCommand::applyState(const std::string& entityName, const std::vector<EditableSubMesh>& state)
{
    Ogre::Entity* e = SceneOps::findEntity(entityName);
    if (!e) return false;
    if (static_cast<size_t>(e->getMesh()->getNumSubMeshes()) != state.size()) return false;

    EditableMesh em;
    if (!em.loadFromEntity(e)) return false;
    const bool colourOnly = sameLayout(em.subMeshes(), state);
    em.subMeshes() = state;
    if (colourOnly) {
        em.ensureVertexColorBuffers(e);
        em.commitVertexColorsToEntity(e);
        UvSeamData::writeBindingsToMesh(e->getMesh().get(), em.subMeshes()); // shading metadata
    } else {
        em.resizeEntityBuffers(e);
        EditModeController::rewriteEntityAfterTopologyChange(e);
    }
    TexturePaintController::forgetPaintMeshFor(e);
    return true;
}

void VertexPaintSnapshotCommand::undo()
{
    SentryReporter::addBreadcrumb(QStringLiteral("paint.vertex.undo"), text());
    applyState(mEntityName, mBefore);
}

void VertexPaintSnapshotCommand::redo()
{
    if (mSkipFirstRedo) {
        mSkipFirstRedo = false;
        return;
    }
    SentryReporter::addBreadcrumb(QStringLiteral("paint.vertex.redo"), text());
    applyState(mEntityName, mAfter);
}
