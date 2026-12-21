#include "FeedbackReportHelper.h"

#include "FeedbackDiagnostics.h"
#include "SentryReporter.h"

#include "EditorDialogs.h"

namespace {

FeedbackReportHelper::OpenFeedbackHandler g_openFeedbackHandler;

} // namespace

void FeedbackReportHelper::setOpenFeedbackHandler(OpenFeedbackHandler handler)
{
    g_openFeedbackHandler = std::move(handler);
}

bool FeedbackReportHelper::showFailureWithReportOption(QObject* /*parent*/,
                                                         const QString& title,
                                                         const QString& text,
                                                         const FeedbackPrefill& prefill)
{
    FeedbackDiagnostics::setOperationContext(prefill.relatedOperation,
                                             prefill.relatedFormat,
                                             prefill.errorCode,
                                             prefill.errorMessage);

    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                  QStringLiteral("Import/export failure shown: %1").arg(title));

    if (EditorDialogs::choose(nullptr, title, text,
            {QObject::tr("OK"), QObject::tr("Report Problem…")}) == 1) {
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                      QStringLiteral("Report Problem chosen after failure"));
        if (g_openFeedbackHandler)
            g_openFeedbackHandler(prefill);
        return true;
    }
    return false;
}

FeedbackPrefill FeedbackReportHelper::importFailurePrefill(const QString& format,
                                                           const QString& errorMessage,
                                                           const QString& errorCode)
{
    FeedbackPrefill prefill;
    prefill.type = QStringLiteral("import_problem");
    prefill.relatedOperation = QStringLiteral("import");
    prefill.relatedFormat = format;
    prefill.errorCode = errorCode;
    prefill.errorMessage = errorMessage;
    return prefill;
}

FeedbackPrefill FeedbackReportHelper::exportFailurePrefill(const QString& format,
                                                           const QString& errorMessage,
                                                           const QString& errorCode)
{
    FeedbackPrefill prefill;
    prefill.type = QStringLiteral("export_problem");
    prefill.relatedOperation = QStringLiteral("export");
    prefill.relatedFormat = format;
    prefill.errorCode = errorCode;
    prefill.errorMessage = errorMessage;
    return prefill;
}

void FeedbackReportHelper::resetForTests()
{
    g_openFeedbackHandler = {};
}
