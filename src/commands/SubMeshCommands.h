#ifndef SUBMESH_COMMANDS_H
#define SUBMESH_COMMANDS_H

#include "SceneOps.h"

#include <QUndoCommand>

#include <string>

/**
 * Undo commands for the SceneOps epic (#623). Every structural submesh edit is
 * a `SceneOps::Plan` (entity-name keyed mesh swaps with both meshes kept
 * resident), so the four named commands share one implementation and differ in
 * their undo text and Sentry breadcrumb. Entities are always targeted by NAME,
 * never by a cached pointer (a swap destroys and recreates the Entity).
 */
class SubMeshPlanCommand : public QUndoCommand
{
public:
    SubMeshPlanCommand(SceneOps::Plan plan, const QString& text, const QString& breadcrumb,
                       QUndoCommand* parent = nullptr);
    void undo() override;
    void redo() override;
    bool ok() const { return mOk; }

protected:
    SceneOps::Plan mPlan;
    QString mBreadcrumb;
    bool mOk = false;
};

class MoveSubMeshCommand : public SubMeshPlanCommand
{
public:
    explicit MoveSubMeshCommand(SceneOps::Plan plan)
        : SubMeshPlanCommand(std::move(plan), QStringLiteral("Move Submesh"),
                             QStringLiteral("mesh.submesh.move")) {}
};

class JoinSubMeshesCommand : public SubMeshPlanCommand
{
public:
    explicit JoinSubMeshesCommand(SceneOps::Plan plan)
        : SubMeshPlanCommand(std::move(plan), QStringLiteral("Join Submeshes"),
                             QStringLiteral("mesh.submesh.join")) {}
};

class SplitSubMeshCommand : public SubMeshPlanCommand
{
public:
    explicit SplitSubMeshCommand(SceneOps::Plan plan)
        : SubMeshPlanCommand(std::move(plan), QStringLiteral("Split Submesh"),
                             QStringLiteral("mesh.submesh.split")) {}
};

class RemoveSubMeshCommand : public SubMeshPlanCommand
{
public:
    explicit RemoveSubMeshCommand(SceneOps::Plan plan)
        : SubMeshPlanCommand(std::move(plan), QStringLiteral("Remove Submesh"),
                             QStringLiteral("mesh.submesh.remove")) {}
};

/** Move an entity onto another scene node (optionally baking the relative node
 *  transform into the mesh so it keeps its world placement). */
class MoveEntityCommand : public QUndoCommand
{
public:
    MoveEntityCommand(std::string entityName, std::string fromNode, std::string toNode,
                      SceneOps::Plan bakePlan, QUndoCommand* parent = nullptr);
    void undo() override;
    void redo() override;
    bool ok() const { return mOk; }

private:
    std::string mEntity, mFrom, mTo;
    SceneOps::Plan mBake;
    bool mOk = false;
    bool mAttached = false;
    bool mBaked = false;
};

/** Toggle one SubEntity's visibility (in-scene authoring state). */
class SetSubMeshVisibleCommand : public QUndoCommand
{
public:
    SetSubMeshVisibleCommand(std::string entityName, int index, bool visible,
                             QUndoCommand* parent = nullptr);
    void undo() override;
    void redo() override;

private:
    std::string mEntity;
    int mIndex;
    bool mVisible;
    bool mPrevious = true; // visibility before the first redo
};

#endif // SUBMESH_COMMANDS_H
