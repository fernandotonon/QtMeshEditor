#include "CanvasPlanner.h"
#include "CanvasWorkflow.h"
#include "AIChatManager.h"
#include "LLMManager.h"
#include "LLMSettingsWidget.h"
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QFileInfo>
#include <QProcess>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>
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

void showCanvasPlanner(QWidget *parent, CanvasWorkflow *workflow, CanvasPlannerSession *session) {
    CanvasPlannerSession temporarySession;
    if (!session)
        session = &temporarySession;
    QString conversationKey;
    QString pendingPrompt;
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Workflow planner"));
    dialog.resize(630, 650);
    QVBoxLayout layout(&dialog);
    QFormLayout settings;
    auto *llm = LLMManager::instance();
    QComboBox localModel;
    localModel.setObjectName("canvasLocalModel");
    QPushButton modelSettings("AI Model Settings…");
    auto *modelRow = new QHBoxLayout;
    modelRow->addWidget(&localModel, 1);
    modelRow->addWidget(&modelSettings);
    settings.addRow("Chat model", modelRow);
    QCheckBox remote("Use a custom endpoint");
    remote.setObjectName("canvasCustomEndpoint");
    remote.setChecked(session->customEndpoint);
    settings.addRow(&remote);
    QLineEdit endpoint(session->endpoint.isEmpty()
                           ? qEnvironmentVariable("QTMESH_CANVAS_ENDPOINT", "http://127.0.0.1:11434/v1/chat/completions")
                           : session->endpoint);
    QLineEdit model(session->model.isEmpty() ? qEnvironmentVariable("QTMESH_CANVAS_MODEL") : session->model);
    QLineEdit key;
    model.setObjectName("canvasModel");
    endpoint.setObjectName("canvasEndpoint");
    key.setEchoMode(QLineEdit::Password);
    settings.addRow("Chat completions URL", &endpoint);
    settings.addRow("Endpoint model", &model);
    settings.addRow("API key (optional)", &key);
    QCheckBox tools("Use structured tool calls");
    tools.setChecked(session->structured);
    settings.addRow(&tools);
    QPushButton reset("Clear conversation");
    settings.addRow(&reset);

    auto refreshModels = [&] {
        const auto previous = localModel.currentData().toString();
        const auto available = llm->availableModels();
        localModel.clear();
        const auto loadedPath = llm->currentModelPath();
        if (!loadedPath.isEmpty() && QFileInfo(loadedPath).isFile())
            localModel.addItem(llm->currentModelName(), loadedPath);
        for (const auto &name : available) {
            const auto path = llm->getModelFilePath(name);
            if (!path.isEmpty() && localModel.findData(path) < 0)
                localModel.addItem(name, path);
        }
        auto preferred = previous.isEmpty() ? session->localModel : previous;
        if (preferred.isEmpty() && !loadedPath.isEmpty())
            preferred = loadedPath;
        if (preferred.isEmpty())
            preferred = llm->getModelFilePath(AIChatManager::pickAutoLoadModel(available, llm->lastModelName()));
        const int index = localModel.findData(preferred);
        if (index >= 0)
            localModel.setCurrentIndex(index);
        if (localModel.count() == 0)
            localModel.addItem("No AI model downloaded");
    };
    QObject::connect(llm, &LLMManager::availableModelsChanged, &dialog, refreshModels);
    QObject::connect(llm, &LLMManager::modelLoadedChanged, &dialog, refreshModels);
    QObject::connect(&modelSettings, &QPushButton::clicked, &dialog, [&] {
        LLMSettingsWidget modelDialog(&dialog);
        modelDialog.exec();
        refreshModels();
    });
    refreshModels();
    layout.addLayout(&settings);
    QPlainTextEdit prompt, plan;
    prompt.setObjectName("canvasRequest");
    plan.setObjectName("canvasProposal");
    prompt.setPlaceholderText("Describe the workflow or a change to the current graph.");
    layout.addWidget(&prompt);
    QPushButton send("Send request to endpoint");
    send.setObjectName("canvasSend");
    layout.addWidget(&send);
    const QString disclosure = "Sends your request, recent conversation, operation schemas and graph connections. "
                               "Review the proposed edits before applying.";
    QLabel note(disclosure);
    QObject::connect(&reset, &QPushButton::clicked, &dialog, [&] {
        session->conversations.clear();
        plan.clear();
        note.setText(disclosure);
    });
    note.setWordWrap(true);
    layout.addWidget(&note);
    plan.setPlaceholderText("Editable JSON proposal");
    layout.addWidget(&plan);
    QPushButton validate("Validate proposal");
    layout.addWidget(&validate);
    QObject::connect(&validate, &QPushButton::clicked, &dialog, [&] {
        const auto error = workflow->applyPlan(plan.toPlainText().toUtf8(), false);
        note.setText(error.isEmpty() ? "Proposal validated. Review before applying." : error);
    });
    QPushButton apply("Validate and apply edits");
    apply.setObjectName("canvasApply");
    layout.addWidget(&apply);
    QPushButton execute("Approve edits and run workflow");
    layout.addWidget(&execute);
    QObject::connect(&execute, &QPushButton::clicked, &dialog, [&] {
        const auto error = workflow->applyPlan(plan.toPlainText().toUtf8(), true);
        if (!error.isEmpty()) {
            note.setText(error);
            return;
        }
        const auto issues = workflow->validate();
        if (!issues.isEmpty()) {
            QMessageBox::information(&dialog, QObject::tr("Workflow edits applied"),
                                     QObject::tr("Resolve this issue before running the workflow. %1")
                                         .arg(issues.first().toMap().value("message").toString()));
        } else {
            workflow->run({}, false);
        }
        dialog.accept();
    });
    auto setWaiting = [&](bool waiting) {
        send.setEnabled(!waiting);
        validate.setEnabled(!waiting);
        apply.setEnabled(!waiting);
        execute.setEnabled(!waiting);
        reset.setEnabled(!waiting);
        remote.setEnabled(!waiting);
        localModel.setEnabled(!waiting && !remote.isChecked());
        modelSettings.setEnabled(!waiting && !remote.isChecked());
    };
    QProcess localWorker;
    auto updateProvider = [&] {
        const bool custom = remote.isChecked();
        for (auto *field : {&endpoint, &model, &key}) {
            field->setVisible(custom);
            settings.labelForField(field)->setVisible(custom);
        }
        tools.setVisible(custom);
        localModel.setEnabled(!custom);
        modelSettings.setEnabled(!custom);
        send.setText(custom ? "Send request to endpoint" : "Generate proposal");
        note.setText(custom ? disclosure : "Uses your chat model. Review the proposed edits before applying.");
    };
    QObject::connect(&remote, &QCheckBox::toggled, &dialog, updateProvider);
    updateProvider();
    auto display = [&](QString content) {
        content = content.trimmed();
        if (content.startsWith("```") && content.endsWith("```"))
            content = content.mid(content.indexOf('\n') + 1).chopped(3).trimmed();
        plan.setPlainText(content);
        const auto error = workflow->applyPlan(content.toUtf8(), false);
        if (error.isEmpty()) {
            auto &history = session->conversations[conversationKey];
            history.append(QJsonObject{{"role", "user"}, {"content", pendingPrompt}});
            history.append(QJsonObject{{"role", "assistant"}, {"content", content}});
            while (history.size() > 8)
                history.removeFirst();
        }
        note.setText(error.isEmpty() ? "Proposal validated. Review before applying." : error);
    };
    QObject::connect(&localWorker, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), &dialog,
                     [&](int code, QProcess::ExitStatus status) {
                         setWaiting(false);
                         if (code == 0 && status == QProcess::NormalExit)
                             display(QString::fromUtf8(localWorker.readAllStandardOutput()));
                         else
                             note.setText("Local provider failed: " +
                                          QString::fromUtf8(localWorker.readAllStandardError()).right(500));
                     });
    QObject::connect(&localWorker, &QProcess::errorOccurred, &dialog, [&](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            setWaiting(false);
            note.setText(localWorker.errorString());
        }
    });
    QNetworkAccessManager network;
    std::function<void(const QNetworkRequest &, QJsonObject, QJsonObject, int)> requestProposal;
    requestProposal = [&](const QNetworkRequest &req, QJsonObject payload, QJsonObject context, int remaining) {
        auto *reply = network.post(req, QJsonDocument(payload).toJson());
        QObject::connect(reply, &QNetworkReply::finished, &dialog,
                         [&, reply, req, payload, context, remaining]() mutable {
            const auto choices = QJsonDocument::fromJson(reply->readAll()).object()["choices"].toArray();
            const auto error = reply->error();
            const auto errorText = reply->errorString();
            reply->deleteLater();
            if (error != QNetworkReply::NoError || choices.isEmpty()) {
                setWaiting(false);
                note.setText(error == QNetworkReply::NoError ? "Provider returned no proposal." :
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
                note.setText("Provider did not return a proposal within the supported tool calls.");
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
                note.setText("Provider requested an unknown tool.");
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
    QObject::connect(&send, &QPushButton::clicked, &dialog, [&] {
        const bool custom = remote.isChecked();
        const auto modelPath = localModel.currentData().toString();
        const QUrl url(endpoint.text());
        const bool local = url.host() == "localhost" || url.host() == "127.0.0.1" || url.host() == "::1";
        pendingPrompt = prompt.toPlainText();
        if (pendingPrompt.trimmed().isEmpty()) {
            note.setText("Describe the workflow or the change you want.");
            return;
        }
        if (custom && (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty() ||
                       (url.scheme() != "https" && !(local && url.scheme() == "http")) ||
                       model.text().trimmed().isEmpty())) {
            note.setText("Enter a model and an HTTPS or local HTTP endpoint.");
            return;
        }
        if (!custom && (modelPath.isEmpty() || !QFileInfo(modelPath).isFile())) {
            note.setText("Choose or download a chat model in AI Model Settings.");
            return;
        }
        conversationKey = custom ? "http:" + url.toString() + '\n' + model.text() : "local:" + modelPath;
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
            note.setText("Generating a proposal with the selected local model…");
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
        if (!key.text().isEmpty())
            req.setRawHeader("Authorization", "Bearer " + key.text().toUtf8());
        QJsonObject payload{{"model", model.text()}, {"messages", messages}, {"stream", false}};
        if (tools.isChecked()) {
            payload["tools"] = QJsonArray{
                inspectionTool("discover_operations", "List registered operations and their typed parameters."),
                inspectionTool("inspect_workflow", "Read graph connections and artifact availability."),
                editTool("validate_workflow_edits", "Validate proposed graph edits without committing them."),
                editTool("propose_workflow_edits", "Stage graph edits for human review.")};
            payload["parallel_tool_calls"] = false;
        }
        setWaiting(true);
        note.setText("Waiting for proposal…");
        requestProposal(req, payload, context, 3);
    });
    QObject::connect(&apply, &QPushButton::clicked, &dialog, [&] {
        auto error = workflow->applyPlan(plan.toPlainText().toUtf8(), true);
        if (error.isEmpty())
            dialog.accept();
        else
            note.setText(error);
    });
    dialog.exec();
    session->customEndpoint = remote.isChecked();
    session->endpoint = endpoint.text();
    session->structured = tools.isChecked();
    session->localModel = localModel.currentData().toString();
    session->model = model.text();
    if (localWorker.state() != QProcess::NotRunning) {
        localWorker.kill();
        localWorker.waitForFinished();
    }
}
