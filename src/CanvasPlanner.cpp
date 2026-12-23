#include "CanvasPlanner.h"
#include "CanvasWorkflow.h"
#include "AIChatManager.h"
#include "LLMManager.h"
#include "EditorDialogs.h"
#include <QAction>
#include <QCoreApplication>
#include <QFileInfo>
#include <QProcess>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <functional>

namespace {
QJsonObject editTool(const QString &name, const QString &description) {
    QJsonObject properties;
    for (const auto *field : {"id", "op", "from", "to", "value"})
        properties[field] = QJsonObject{{"type", "string"}};
    properties["secondary"] = QJsonObject{{"type", "boolean"}};
    properties["action"] = QJsonObject{{"type", "string"},
                                       {"enum", QJsonArray{"add", "connect", "set", "remove"}}};
    const QJsonObject item{{"type", "object"}, {"properties", properties},
                           {"required", QJsonArray{"action"}}, {"additionalProperties", false}};
    const QJsonObject edits{{"type", "array"}, {"items", item}, {"minItems", 1}, {"maxItems", 128}};
    const QJsonObject parameters{{"type", "object"}, {"properties", QJsonObject{{"edits", edits}}},
                                 {"required", QJsonArray{"edits"}}, {"additionalProperties", false}};
    return {{"type", "function"},
            {"function", QJsonObject{{"name", name},
                                     {"description", description},
                                     {"parameters", parameters}}}};
}

QJsonObject inspectionTool(const QString &name, const QString &description) {
    return {{"type", "function"},
            {"function", QJsonObject{{"name", name}, {"description", description},
                                     {"parameters", QJsonObject{{"type", "object"},
                                                                {"properties", QJsonObject{}},
                                                                {"additionalProperties", false}}}}}};
}
QString proposalContent(const QJsonObject &message) {
    const auto calls = message["tool_calls"].toArray();
    if (calls.isEmpty())
        return message["content"].toString();
    if (calls.size() != 1)
        return {};
    const auto function = calls.first().toObject()["function"].toObject();
    return function["name"] == "propose_workflow_edits" ? function["arguments"].toString() : QString();
}
} // namespace

void showCanvasPlanner(QQuickView *parent, CanvasWorkflow *workflow, CanvasPlannerSession *session) {
    CanvasPlannerSession temporarySession;
    if (!session)
        session = &temporarySession;
    QString conversationKey;
    QString pendingPrompt;
    QAction send, validate, apply, execute, reset;
    auto *llm = LLMManager::instance();
    std::unique_ptr<QQuickWindow> dialog(EditorDialogs::window(parent, "CanvasPlanner", {
        {"remote", session->customEndpoint}, {"structured", session->structured},
        {"endpoint", session->endpoint.isEmpty()
            ? qEnvironmentVariable("QTMESH_CANVAS_ENDPOINT", "http://127.0.0.1:11434/v1/chat/completions")
            : session->endpoint},
        {"modelName", session->model.isEmpty() ? qEnvironmentVariable("QTMESH_CANVAS_MODEL") : session->model},
        {"sendCommand", QVariant::fromValue(&send)}, {"validateCommand", QVariant::fromValue(&validate)},
        {"applyCommand", QVariant::fromValue(&apply)}, {"runCommand", QVariant::fromValue(&execute)},
        {"resetCommand", QVariant::fromValue(&reset)}
    }));
    if (!dialog) return;
    auto text = [&](const char* name) { return dialog->property(name).toString(); };
    auto note = [&](const QString& status) { dialog->setProperty("status", status); };
    auto refreshModels = [&] {
        const auto previous = text("modelPath");
        const auto available = llm->availableModels();
        QVariantList models;
        QStringList paths;
        auto add = [&](const QString& name, const QString& path) {
            if (path.isEmpty() || paths.contains(path)) return;
            paths << path;
            models.append(QVariantMap{{"name", name}, {"path", path}});
        };
        const auto loaded = llm->currentModelPath();
        if (QFileInfo(loaded).isFile()) add(llm->currentModelName(), loaded);
        for (const auto& name : available) add(name, llm->getModelFilePath(name));
        auto preferred = previous.isEmpty() ? session->localModel : previous;
        if (preferred.isEmpty()) preferred = loaded;
        if (preferred.isEmpty())
            preferred = llm->getModelFilePath(AIChatManager::pickAutoLoadModel(available, llm->lastModelName()));
        dialog->setProperty("models", models);
        dialog->setProperty("modelIndex", paths.isEmpty() ? -1 : qMax(0, int(paths.indexOf(preferred))));
    };
    QObject::connect(llm, &LLMManager::availableModelsChanged, dialog.get(), refreshModels);
    QObject::connect(llm, &LLMManager::modelLoadedChanged, dialog.get(), refreshModels);
    refreshModels();
    QObject::connect(&reset, &QAction::triggered, dialog.get(), [&] { session->conversations.clear(); });
    QObject::connect(&validate, &QAction::triggered, dialog.get(), [&] {
        const auto error = workflow->applyPlan(text("proposal").toUtf8(), false);
        note(error.isEmpty() ? "Proposal validated. Review before applying." : error);
    });
    QObject::connect(&execute, &QAction::triggered, dialog.get(), [&] {
        const auto error = workflow->applyPlan(text("proposal").toUtf8(), true);
        if (!error.isEmpty()) {
            note(error);
            return;
        }
        const auto issues = workflow->validate();
        if (!issues.isEmpty()) {
            EditorDialogs::notify(parent, QObject::tr("Workflow edits applied"),
                QObject::tr("Resolve this issue before running the workflow. %1")
                    .arg(issues.first().toMap().value("message").toString()));
        } else {
            workflow->run({}, false);
        }
        dialog->close();
    });
    auto setWaiting = [&](bool waiting) { dialog->setProperty("waiting", waiting); };
    QProcess localWorker;
    auto display = [&](QString content) {
        content = content.trimmed();
        if (content.startsWith("```") && content.endsWith("```"))
            content = content.mid(content.indexOf('\n') + 1).chopped(3).trimmed();
        dialog->setProperty("proposal", content);
        const auto error = workflow->applyPlan(content.toUtf8(), false);
        if (error.isEmpty()) {
            auto &history = session->conversations[conversationKey];
            history.append(QJsonObject{{"role", "user"}, {"content", pendingPrompt}});
            history.append(QJsonObject{{"role", "assistant"}, {"content", content}});
            while (history.size() > 8)
                history.removeFirst();
        }
        note(error.isEmpty() ? "Proposal validated. Review before applying." : error);
    };
    QObject::connect(&localWorker, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), dialog.get(),
                     [&](int code, QProcess::ExitStatus status) {
                         setWaiting(false);
                         if (code == 0 && status == QProcess::NormalExit)
                             display(QString::fromUtf8(localWorker.readAllStandardOutput()));
                         else
                             note("Local provider failed: " +
                                          QString::fromUtf8(localWorker.readAllStandardError()).right(500));
                     });
    QObject::connect(&localWorker, &QProcess::errorOccurred, dialog.get(), [&](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            setWaiting(false);
            note(localWorker.errorString());
        }
    });
    QNetworkAccessManager network;
    std::function<void(const QNetworkRequest &, QJsonObject, QJsonObject, int)> requestProposal;
    requestProposal = [&](const QNetworkRequest &req, QJsonObject payload, QJsonObject context, int remaining) {
        auto *reply = network.post(req, QJsonDocument(payload).toJson());
        QObject::connect(reply, &QNetworkReply::finished, dialog.get(),
                         [&, reply, req, payload, context, remaining]() mutable {
            const auto choices = QJsonDocument::fromJson(reply->readAll()).object()["choices"].toArray();
            const auto error = reply->error();
            const auto errorText = reply->errorString();
            reply->deleteLater();
            if (error != QNetworkReply::NoError || choices.isEmpty()) {
                setWaiting(false);
                note(error == QNetworkReply::NoError ? "Provider returned no proposal." :
                                                              "Provider failed: " + errorText);
                return;
            }
            const auto message = choices.first().toObject()["message"].toObject();
            const auto calls = message["tool_calls"].toArray();
            const auto call = calls.isEmpty() ? QJsonObject{} : calls.first().toObject();
            const auto function = call["function"].toObject();
            const auto name = function["name"].toString();
            if (calls.isEmpty() || (calls.size() == 1 && name == "propose_workflow_edits")) {
                setWaiting(false);
                display(proposalContent(message));
                return;
            }
            if (remaining == 0 || !payload.contains("tools") || calls.size() != 1 ||
                call["id"].toString().isEmpty()) {
                setWaiting(false);
                note("Provider did not return a proposal within the supported tool calls.");
                return;
            }
            QJsonObject result;
            if (name == "discover_operations")
                result["operations"] = context["operations"];
            else if (name == "inspect_workflow")
                result["nodes"] = context["nodes"];
            else if (name == "validate_workflow_edits") {
                const auto problem = workflow->applyPlan(function["arguments"].toString().toUtf8(), false);
                result = {{"valid", problem.isEmpty()}, {"message", problem}};
            } else {
                setWaiting(false);
                note("Provider requested an unknown tool.");
                return;
            }
            auto messages = payload["messages"].toArray();
            messages.append(QJsonObject{{"role", "assistant"}, {"tool_calls", calls}});
            messages.append(QJsonObject{{"role", "tool"}, {"tool_call_id", call["id"]},
                                        {"content", QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact))}});
            payload["messages"] = messages;
            requestProposal(req, payload, context, remaining - 1);
        });
    };
    QObject::connect(&send, &QAction::triggered, dialog.get(), [&] {
        const bool custom = dialog->property("remote").toBool();
        const auto modelPath = text("modelPath");
        const QUrl url(text("endpoint"));
        const bool local = url.host() == "localhost" || url.host() == "127.0.0.1" || url.host() == "::1";
        pendingPrompt = text("request");
        if (pendingPrompt.trimmed().isEmpty()) {
            note("Describe the workflow or the change you want.");
            return;
        }
        if (custom && (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty() ||
                       (url.scheme() != "https" && !(local && url.scheme() == "http")) ||
                       text("modelName").trimmed().isEmpty())) {
            note("Enter a model and an HTTPS or local HTTP endpoint.");
            return;
        }
        if (!custom && (modelPath.isEmpty() || !QFileInfo(modelPath).isFile())) {
            note("Choose or download a chat model in AI Model Settings.");
            return;
        }
        conversationKey = custom ? "http:" + url.toString() + '\n' + text("modelName") : "local:" + modelPath;
        const auto history = session->conversations.value(conversationKey);
        QJsonArray nodes;
        for (auto v : workflow->nodes()) {
            const auto n = v.toMap();
            nodes.append(QJsonObject{{"id", n["id"].toString()},
                                     {"op", n["op"].toString()},
                                     {"parent", n["parent"].toString()},
                                     {"second", n["second"].toString()},
                                     {"state", n["artifact"].toString().isEmpty() ? "pending" : "ready"}});
        }
        QJsonObject context{{"operations", QJsonArray::fromVariantList(workflow->operations())},
                            {"nodes", nodes}};
        QString instructions =
            "Propose edits using the provided tool if available, or return only JSON with an edits array. Actions: add {action,id,op}, connect "
            "{action,from,to,secondary:false} (secondary:true for a second port), set {action,id,value}, "
            "remove {action,id}. Use "
            "temporary unique IDs for additions or existing IDs for refinement. Connect every non-source "
            "node. Only set non-source parameters as strings. Users choose files. Reuse existing nodes. "
            "Graph and registry: ";
        const auto system = instructions + QString::fromUtf8(QJsonDocument(context).toJson(QJsonDocument::Compact));
        QJsonArray messages{QJsonObject{{"role", "system"}, {"content", system}}};
        for (const auto &turn : history)
            messages.append(turn);
        messages.append(QJsonObject{{"role", "user"}, {"content", pendingPrompt}});
        if (!custom) {
            setWaiting(true);
            note("Generating a proposal with the selected local model…");
            localWorker.start(QCoreApplication::applicationFilePath(), {"canvas-plan", modelPath});
            auto localSystem = system;
            if (!history.isEmpty())
                localSystem += "\nPrevious conversation: " +
                               QString::fromUtf8(QJsonDocument(history).toJson(QJsonDocument::Compact));
            const auto config = llm->getSettings();
            const QJsonObject parameters{{"contextSize", config.contextSize}, {"maxTokens", config.maxTokens},
                                         {"temperature", config.temperature}, {"gpuLayers", config.gpuLayers},
                                         {"threads", config.threads}, {"topP", config.topP}, {"topK", config.topK},
                                         {"repeatPenalty", config.repeatPenalty}};
            localWorker.write(QJsonDocument(QJsonObject{{"system", localSystem}, {"user", pendingPrompt},
                                                        {"settings", parameters}}).toJson());
            localWorker.closeWriteChannel();
            return;
        }
        QNetworkRequest req(url);
        req.setTransferTimeout(120000);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        if (!text("apiKey").isEmpty())
            req.setRawHeader("Authorization", "Bearer " + text("apiKey").toUtf8());
        QJsonObject payload{{"model", text("modelName")}, {"messages", messages}, {"stream", false}};
        if (dialog->property("structured").toBool()) {
            payload["tools"] = QJsonArray{
                inspectionTool("discover_operations", "List registered operations and their typed parameters."),
                inspectionTool("inspect_workflow", "Read graph connections and artifact availability."),
                editTool("validate_workflow_edits", "Validate proposed graph edits without committing them."),
                editTool("propose_workflow_edits", "Stage graph edits for human review.")};
            payload["parallel_tool_calls"] = false;
        }
        setWaiting(true);
        note("Waiting for proposal…");
        requestProposal(req, payload, context, 3);
    });
    QObject::connect(&apply, &QAction::triggered, dialog.get(), [&] {
        auto error = workflow->applyPlan(text("proposal").toUtf8(), true);
        if (error.isEmpty())
            dialog->close();
        else
            note(error);
    });
    EditorDialogs::exec(dialog.get());
    session->customEndpoint = dialog->property("remote").toBool();
    session->endpoint = text("endpoint");
    session->structured = dialog->property("structured").toBool();
    session->localModel = text("modelPath");
    session->model = text("modelName");
    if (localWorker.state() != QProcess::NotRunning) {
        localWorker.kill();
        localWorker.waitForFinished();
    }
}
