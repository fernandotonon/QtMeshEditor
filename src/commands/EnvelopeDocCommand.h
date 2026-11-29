#ifndef ENVELOPE_DOC_COMMAND_H
#define ENVELOPE_DOC_COMMAND_H

// Undo step for bone-envelope document edits (#563). Every mutation —
// auto-fit, per-bone radius edit, falloff / max-influences change —
// is ONE command that swaps two EnvelopeWeights::Document snapshots
// for a named entity. The first redo() is skipped: the controller
// already applied the change before pushing.

#include "EnvelopeWeights.h"

#include <QString>
#include <QUndoCommand>

class EnvelopeDocCommand : public QUndoCommand
{
public:
    EnvelopeDocCommand(QString entityName,
                       EnvelopeWeights::Document before,
                       EnvelopeWeights::Document after,
                       const QString& text,
                       QUndoCommand* parent = nullptr);
    void undo() override;
    void redo() override;

private:
    QString m_entityName;
    EnvelopeWeights::Document m_before;
    EnvelopeWeights::Document m_after;
    bool m_skipFirstRedo = true;
};

#endif
