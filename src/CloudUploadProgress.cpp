#include "CloudUploadProgress.h"
#include "SentryReporter.h"

void CloudUploadProgress::cancel()
{
    if (m_visible && !m_finished) {
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                      QStringLiteral("Cloud upload progress: Cancel"));
        emit cancelRequested();
    }
}

void CloudUploadProgress::start(const QString& label, int total)
{
    m_visible = true;
    m_finished = m_failed = false;
    m_label = label;
    m_current = 0;
    m_total = qMax(1, total);
    emit changed();
}

void CloudUploadProgress::updateProgress(int current, int total, const QString& fileName)
{
    m_total = qMax(1, total);
    m_current = qBound(0, current, m_total);
    if (!fileName.isEmpty())
        m_label = fileName.endsWith(QChar(0x2026)) || fileName.endsWith(QLatin1Char('.'))
            ? fileName : tr("Uploading %1…").arg(fileName);
    emit changed();
}

void CloudUploadProgress::finish(bool ok, const QString& message)
{
    m_label = message;
    m_current = m_total;
    m_finished = true;
    m_failed = !ok;
    emit changed();
}

void CloudUploadProgress::hideProgress()
{
    m_visible = false;
    emit changed();
}
