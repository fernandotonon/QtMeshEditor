#include "SubMeshCommands.h"

#include "SentryReporter.h"

SubMeshPlanCommand::SubMeshPlanCommand(SceneOps::Plan plan, const QString& text,
                                       const QString& breadcrumb, QUndoCommand* parent)
    : QUndoCommand(parent), mPlan(std::move(plan)), mBreadcrumb(breadcrumb)
{
    setText(text);
}

void SubMeshPlanCommand::redo()
{
    mOk = SceneOps::applyPlan(mPlan);
    if (!mOk) {
        setObsolete(true); // nothing was committed: do not keep a no-op undo step
        return;
    }
    SentryReporter::addBreadcrumb(mBreadcrumb,
                                  QStringLiteral("meshes=%1").arg(mPlan.swaps.size()));
}

void SubMeshPlanCommand::undo()
{
    if (!mOk) return; // redo committed nothing
    SceneOps::revertPlan(mPlan);
}

MoveEntityCommand::MoveEntityCommand(std::string entityName, std::string fromNode,
                                     std::string toNode, SceneOps::Plan bakePlan,
                                     QUndoCommand* parent)
    : QUndoCommand(parent), mEntity(std::move(entityName)), mFrom(std::move(fromNode)),
      mTo(std::move(toNode)), mBake(std::move(bakePlan))
{
    setText(QStringLiteral("Move Entity to Node"));
}

void MoveEntityCommand::redo()
{
    mAttached = SceneOps::attachEntityToNode(mEntity, mTo);
    mBaked = false;
    mOk = mAttached;
    if (mAttached && mBake.ok && !mBake.swaps.empty()) {
        mBaked = SceneOps::applyPlan(mBake);
        if (!mBaked) { // restore the original attachment before reporting failure
            SceneOps::attachEntityToNode(mEntity, mFrom);
            mAttached = false;
            mOk = false;
        }
    }
    if (!mOk) {
        setObsolete(true);
        return;
    }
    SentryReporter::addBreadcrumb(QStringLiteral("scene.tree.move_entity"),
                                  QStringLiteral("baked=%1").arg(!mBake.swaps.empty()));
}

void MoveEntityCommand::undo()
{
    if (mBaked)
        SceneOps::revertPlan(mBake);
    if (mAttached)
        SceneOps::attachEntityToNode(mEntity, mFrom);
}

SetSubMeshVisibleCommand::SetSubMeshVisibleCommand(std::string entityName, int index,
                                                   bool visible, QUndoCommand* parent)
    : QUndoCommand(parent), mEntity(std::move(entityName)), mIndex(index), mVisible(visible)
{
    setText(visible ? QStringLiteral("Show Submesh") : QStringLiteral("Hide Submesh"));
    mPrevious = SceneOps::isSubEntityVisible(mEntity, mIndex);
}

void SetSubMeshVisibleCommand::redo()
{
    SceneOps::setSubEntityVisible(mEntity, mIndex, mVisible);
    SentryReporter::addBreadcrumb(QStringLiteral("mesh.submesh.visibility"),
                                  mVisible ? QStringLiteral("show") : QStringLiteral("hide"));
}

void SetSubMeshVisibleCommand::undo()
{
    SceneOps::setSubEntityVisible(mEntity, mIndex, mPrevious);
}
