#include "commands/EnvelopeDocCommand.h"

#include "EnvelopeController.h"
#include "SentryReporter.h"

EnvelopeDocCommand::EnvelopeDocCommand(QString entityName,
                                       EnvelopeWeights::Document before,
                                       EnvelopeWeights::Document after,
                                       const QString& text,
                                       QUndoCommand* parent)
    : QUndoCommand(text, parent)
    , m_entityName(std::move(entityName))
    , m_before(std::move(before))
    , m_after(std::move(after))
{
}

void EnvelopeDocCommand::undo()
{
    if (auto* c = EnvelopeController::instance())
        c->applyDocument(m_entityName, m_before);
    SentryReporter::addBreadcrumb(QStringLiteral("scene.skel.envelope.undo"), text());
}

void EnvelopeDocCommand::redo()
{
    if (m_skipFirstRedo) {
        m_skipFirstRedo = false;
        return;
    }
    if (auto* c = EnvelopeController::instance())
        c->applyDocument(m_entityName, m_after);
    SentryReporter::addBreadcrumb(QStringLiteral("scene.skel.envelope.redo"), text());
}

EnvelopePaintMaskCommand::EnvelopePaintMaskCommand(QString entityName,
                                                   std::vector<std::uint8_t> before,
                                                   std::vector<std::uint8_t> after,
                                                   const QString& text)
    : QUndoCommand(text)
    , m_entityName(std::move(entityName))
    , m_before(std::move(before))
    , m_after(std::move(after))
{
}

void EnvelopePaintMaskCommand::undo()
{
    if (auto* c = EnvelopeController::instance()) c->applyPaintedMask(m_entityName, m_before);
}

void EnvelopePaintMaskCommand::redo()
{
    if (m_skipFirstRedo) { m_skipFirstRedo = false; return; }
    if (auto* c = EnvelopeController::instance()) c->applyPaintedMask(m_entityName, m_after);
}
