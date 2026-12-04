#ifndef VERTEX_PAINT_COMMANDS_H
#define VERTEX_PAINT_COMMANDS_H

#include "EditableMesh.h"

#include <QString>
#include <QUndoCommand>

#include <string>
#include <vector>

/**
 * Undo for every VertexPaint (#631) operation: shading-mode changes, strokes,
 * fills, palette quantisation and bakes. The command holds the complete
 * before / after submesh state (vertex split / merge changes vertex counts, so
 * only a full snapshot restores a mesh BYTE-EXACTLY) and resolves the entity
 * by NAME, never a cached pointer — SceneOps swaps destroy and recreate
 * entities.
 *
 * Restoring is cheap when only colours differ (same vertex counts, same faces):
 * just the diffuse stream is rewritten. Otherwise the buffers are rebuilt.
 */
class VertexPaintSnapshotCommand : public QUndoCommand
{
public:
    VertexPaintSnapshotCommand(const std::string& entityName,
                               std::vector<EditableSubMesh> before,
                               std::vector<EditableSubMesh> after,
                               const QString& text,
                               bool alreadyApplied = true,
                               QUndoCommand* parent = nullptr);

    void undo() override;
    void redo() override;

    /// Write `state` onto the named entity. False when the entity is gone or no longer matches.
    static bool applyState(const std::string& entityName, const std::vector<EditableSubMesh>& state);

private:
    std::string mEntityName;
    std::vector<EditableSubMesh> mBefore;
    std::vector<EditableSubMesh> mAfter;
    bool mSkipFirstRedo;
};

#endif // VERTEX_PAINT_COMMANDS_H
