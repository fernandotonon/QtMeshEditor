#include "CanvasWorkflow.h"
#include <QAction>
#include <QFile>
#include <QImage>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWidget>
#include <QTemporaryDir>
#include <QUrl>
#include <QTest>
#include <gtest/gtest.h>

namespace {
QQuickItem *findCard(QQuickItem *item, const QString &name) {
    if (item->objectName() == name)
        return item;
    for (auto *child : item->childItems())
        if (auto *card = findCard(child, name))
            return card;
    return nullptr;
}
} // namespace

TEST(CanvasWorkspace, GraphAreaAcceptsNodeSelection) {
    CanvasWorkflow workflow;
    QQuickWidget view;
    view.rootContext()->setContextProperty("workflow", &workflow);
    view.setResizeMode(QQuickWidget::SizeRootObjectToView);
    view.resize(1100, 700);
    view.setSource(QUrl("qrc:/MaterialEditorQML/WorkflowCanvas.qml"));
    ASSERT_EQ(view.status(), QQuickWidget::Ready);
    auto id = workflow.add("Import mesh", 20, 20);
    view.show();
    QCoreApplication::processEvents();
    auto *card = findCard(view.rootObject(), "canvasNode_" + id);
    ASSERT_NE(card, nullptr);
    QTest::mouseClick(&view, Qt::LeftButton, {}, card->mapToScene(QPointF(40, 15)).toPoint());
    EXPECT_EQ(view.rootObject()->property("selected").toString(), id);
}

TEST(CanvasWorkspace, CardEditsAndExpandsSourceImage) {
    QTemporaryDir directory;
    const auto path = directory.filePath("source image.png");
    QImage image(160, 120, QImage::Format_RGB32);
    image.fill(QColor("#308b75"));
    ASSERT_TRUE(image.save(path));

    CanvasWorkflow workflow;
    const auto imageNode = workflow.add("Import image", 20, 25);
    const auto generator = workflow.add("Generate mesh", 320, 25);
    const auto optimizer = workflow.add("Optimize", 620, 25);
    ASSERT_TRUE(workflow.link(imageNode, generator));
    ASSERT_TRUE(workflow.link(generator, optimizer));
    workflow.edit(imageNode, path);

    QQuickWidget view;
    QAction save(&view);
    QUrl requestedImage;
    QObject::connect(&save, &QAction::triggered, &view, [&] {
        requestedImage = view.rootObject()->property("previewImageUrl").toUrl();
    });
    view.rootContext()->setContextProperty("workflow", &workflow);
    view.rootContext()->setContextProperty("canvasSaveThumbnail", &save);
    view.setResizeMode(QQuickWidget::SizeRootObjectToView);
    view.resize(1200, 700);
    view.setSource(QUrl("qrc:/MaterialEditorQML/WorkflowCanvas.qml"));
    ASSERT_EQ(view.status(), QQuickWidget::Ready);
    view.show();
    QCoreApplication::processEvents();

    auto *parameter = findCard(view.rootObject(), "canvasParameter_" + optimizer);
    ASSERT_NE(parameter, nullptr);
    QTest::mouseClick(&view, Qt::LeftButton, {}, parameter->mapToScene(QPointF(25, 12)).toPoint());
    ASSERT_TRUE(parameter->hasActiveFocus());
    parameter->setProperty("text", "0.25");
    QTest::keyClick(&view, Qt::Key_Return);
    EXPECT_EQ(workflow.nodes().last().toMap()["value"].toString(), "0.25");

    auto *thumbnail = findCard(view.rootObject(), "canvasThumbnail_" + imageNode);
    ASSERT_NE(thumbnail, nullptr);
    ASSERT_TRUE(thumbnail->isVisible());
    QTest::mouseClick(&view, Qt::LeftButton, {}, thumbnail->mapToScene(QPointF(20, 20)).toPoint());
    auto *preview = view.rootObject()->findChild<QObject *>("canvasThumbnailPreview");
    ASSERT_NE(preview, nullptr);
    ASSERT_TRUE(preview->property("visible").toBool());
    auto *saveButton = preview->findChild<QQuickItem *>("canvasSaveThumbnail");
    ASSERT_NE(saveButton, nullptr);
    ASSERT_TRUE(QTest::qWaitFor([&] { return saveButton->isEnabled(); }, 3000));
    QTest::mouseClick(&view, Qt::LeftButton, {}, saveButton->mapToScene(QPointF(20, 12)).toPoint());
    EXPECT_EQ(requestedImage.toLocalFile(), path);
    ASSERT_TRUE(QMetaObject::invokeMethod(preview, "close"));
    const QVariant title = QString("Asset preview");
    const QVariant url = QUrl::fromLocalFile(path);
    ASSERT_TRUE(QMetaObject::invokeMethod(view.rootObject(), "openPreview",
                                          Q_ARG(QVariant, title), Q_ARG(QVariant, url)));
    EXPECT_TRUE(preview->property("visible").toBool());
    EXPECT_EQ(view.rootObject()->property("previewImageUrl").toUrl(), url.toUrl());
}

#ifdef Q_OS_UNIX
TEST(CanvasWorkspace, ActiveGenerationCardCancelsWorkflow) {
    QTemporaryDir directory;
    const auto input = directory.filePath("input.png");
    QImage image(4, 4, QImage::Format_RGB32);
    image.fill(Qt::green);
    ASSERT_TRUE(image.save(input));

    QFile worker(directory.filePath("canvas-worker"));
    ASSERT_TRUE(worker.open(QIODevice::WriteOnly));
    worker.write("#!/bin/sh\n"
                 "while [ ! -f \"$QTMESH_CANVAS_CANCEL_FILE\" ]; do sleep 0.05; done\n"
                 "exit 1\n");
    worker.close();
    ASSERT_TRUE(worker.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                      QFileDevice::ExeOwner));

    CanvasWorkflow workflow(nullptr, worker.fileName(), true, directory.filePath("cache"));
    const auto source = workflow.add("Import image", 20, 25);
    const auto generation = workflow.add("Generate mesh", 320, 25);
    const auto downstream = workflow.add("Export GLB", 620, 25);
    workflow.edit(source, input);
    ASSERT_TRUE(workflow.link(source, generation));
    ASSERT_TRUE(workflow.link(generation, downstream));
    workflow.run(source, false);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !workflow.busy(); }, 3000));

    QQuickWidget view;
    view.rootContext()->setContextProperty("workflow", &workflow);
    view.setResizeMode(QQuickWidget::SizeRootObjectToView);
    view.resize(1200, 700);
    view.setSource(QUrl("qrc:/MaterialEditorQML/WorkflowCanvas.qml"));
    ASSERT_EQ(view.status(), QQuickWidget::Ready);
    view.show();
    workflow.run(downstream, false);
    QCoreApplication::processEvents();
    auto *cancel = findCard(view.rootObject(), "canvasRun_" + generation);
    ASSERT_NE(cancel, nullptr);
    ASSERT_EQ(cancel->property("text").toString(), "Cancel");
    QTest::mouseClick(&view, Qt::LeftButton, {}, cancel->mapToScene(QPointF(20, 12)).toPoint());
    ASSERT_TRUE(QTest::qWaitFor([&] { return !workflow.busy(); }, 3000));
    EXPECT_EQ(workflow.nodes()[1].toMap()["status"].toString(), "Cancelled");
    EXPECT_TRUE(workflow.artifact(downstream).isEmpty());
}
#endif

#include "CanvasPlanner.h"
#include "LLMManager.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QJsonDocument>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

TEST(CanvasWorkspace, StructuredProposalNeedsApprovalAndRefinesWithoutSourcePaths) {
    QTemporaryDir models;
    ASSERT_TRUE(models.isValid());
    QFile modelFile(models.filePath("test-chat-model.gguf"));
    ASSERT_TRUE(modelFile.open(QIODevice::WriteOnly));
    modelFile.close();
    auto *llm = LLMManager::instance();
    struct RestoreModelDirectory {
        LLMManager *manager;
        QString directory;
        ~RestoreModelDirectory() { manager->setModelsDirectory(directory); }
    } restore{llm, llm->modelsDirectory()};
    llm->setModelsDirectory(models.path());
    CanvasWorkflow graph;
    const auto source = graph.add("Import mesh", 10, 10);
    graph.edit(source, "/private/artist/work.obj");
    QTcpServer server;
    ASSERT_TRUE(server.listen(QHostAddress::LocalHost, 0));
    QByteArray request;
    CanvasPlannerSession session;
    QString requestText = "Add a repair step.";
    int expectedNodes = 1;
    bool inspected = false;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, &server, [&, socket, bytes = QByteArray{}]() mutable {
            bytes += socket->readAll();
            const auto headersEnd = bytes.indexOf("\r\n\r\n");
            if (headersEnd < 0)
                return;
            const auto payload = QJsonDocument::fromJson(bytes.mid(headersEnd + 4));
            if (!payload.isObject())
                return;
            request += bytes;
            const auto messages = payload.object()["messages"].toArray();
            const auto last = messages.last().toObject();
            const bool inspect = expectedNodes == 1 && last["role"] != "tool";
            if (expectedNodes == 1 && !inspect) {
                const auto result = QJsonDocument::fromJson(last["content"].toString().toUtf8()).object();
                inspected = last["tool_call_id"] == "call_inspect" && result["nodes"].toArray().size() == 1;
                EXPECT_EQ(graph.nodes().size(), 1);
            }
            const auto parent = graph.nodes().last().toMap()["id"].toString();
            const auto operation = expectedNodes == 1 ? "Repair mesh" : "Export GLB";
            const auto edits = QString(
                R"({"edits":[{"action":"add","id":"new","op":"%1"},{"action":"connect","from":"%2","to":"new"}]})")
                                   .arg(operation, parent);
            const QJsonObject call{{"id", inspect ? "call_inspect" : "call_proposal"}, {"type", "function"},
                                   {"function", QJsonObject{{"name", inspect ? "inspect_workflow" : "propose_workflow_edits"},
                                                             {"arguments", inspect ? QString("{}") : edits}}}};
            const QJsonObject message{{"tool_calls", QJsonArray{call}}};
            const auto response =
                QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{{"message", message}}}}}).toJson();
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: " +
                          QByteArray::number(response.size()) + "\r\n\r\n" + response);
            socket->disconnectFromHost();
        });
    });
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, [] {
        if (auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
            d->reject();
    });
    timeout.start(5000);
    auto openPlanner = [&] {
        QTimer::singleShot(0, [&] {
            auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            ASSERT_NE(d, nullptr);
            auto *remote = d->findChild<QCheckBox *>("canvasCustomEndpoint");
            ASSERT_NE(remote, nullptr);
            auto *endpoint = d->findChild<QLineEdit *>("canvasEndpoint");
            ASSERT_NE(endpoint, nullptr);
            if (expectedNodes == 1) {
                EXPECT_FALSE(remote->isChecked());
                EXPECT_TRUE(endpoint->isHidden());
                auto *picker = d->findChild<QComboBox *>("canvasLocalModel");
                ASSERT_NE(picker, nullptr);
                EXPECT_GE(picker->findData(modelFile.fileName()), 0);
            }
            remote->setChecked(true);
            d->findChild<QLineEdit *>("canvasEndpoint")
                ->setText(QString("http://127.0.0.1:%1/test").arg(server.serverPort()));
            d->findChild<QLineEdit *>("canvasModel")->setText("test");
            d->findChild<QPlainTextEdit *>("canvasRequest")->setPlainText(requestText);
            auto *proposal = d->findChild<QPlainTextEdit *>("canvasProposal");
            QObject::connect(proposal, &QPlainTextEdit::textChanged, d, [&, d] {
                EXPECT_EQ(graph.nodes().size(), expectedNodes);
                QTimer::singleShot(0, d, [d] { d->findChild<QPushButton *>("canvasApply")->click(); });
            });
            d->findChild<QPushButton *>("canvasSend")->click();
        });
        showCanvasPlanner(nullptr, &graph, &session);
    };
    openPlanner();
    EXPECT_FALSE(request.contains("/private/artist"));
    EXPECT_TRUE(request.contains("Repair mesh"));
    ASSERT_EQ(graph.nodes().size(), 2);
    EXPECT_TRUE(request.contains("propose_workflow_edits"));
    EXPECT_TRUE(inspected);
    request.clear();
    requestText = "Export that result.";
    expectedNodes = 2;
    timeout.start(5000);
    openPlanner();
    EXPECT_TRUE(request.contains("Add a repair step."));
    EXPECT_TRUE(request.contains("Export that result."));
    EXPECT_FALSE(request.contains("/private/artist"));
    EXPECT_EQ(graph.nodes().size(), 3);
}

TEST(CanvasWorkspace, LibraryFindsModesAndAddsCompatibleSteps) {
    CanvasWorkflow workflow;
    const auto model = workflow.add("Import mesh", 20, 20);
    const auto image = workflow.add("Import image", 20, 240);
    QQuickWidget view;
    view.rootContext()->setContextProperty("workflow", &workflow);
    view.setResizeMode(QQuickWidget::SizeRootObjectToView);
    view.resize(1150, 700);
    view.setSource(QUrl("qrc:/MaterialEditorQML/WorkflowCanvas.qml"));
    ASSERT_EQ(view.status(), QQuickWidget::Ready);
    view.show();
    QCoreApplication::processEvents();
    const auto item = [&](const QString &name) { return findCard(view.rootObject(), name); };
    const auto click = [&](const QString &name) {
        auto *button = item(name);
        if (!button)
            return false;
        QTest::mouseClick(&view, Qt::LeftButton, {}, button->mapToScene(button->boundingRect().center()).toPoint());
        QCoreApplication::processEvents();
        return true;
    };
    auto *search = item("canvasSearch");
    ASSERT_NE(search, nullptr);
    ASSERT_NE(item("canvasAdd_Import image"), nullptr);
    EXPECT_EQ(item("canvasAdd_Edit image"), nullptr);
    EXPECT_EQ(item("canvasAdd_Export FBX"), nullptr);
    EXPECT_EQ(item("canvasAdd_Bake VAT"), nullptr);
    ASSERT_TRUE(click("canvasMore"));
    ASSERT_TRUE(QTest::qWaitFor([&] { return item("canvasAdd_Bake VAT") != nullptr; }, 1000));
    ASSERT_TRUE(click("canvasMore"));
    EXPECT_FALSE(view.rootObject()->property("showMore").toBool());
    search->setProperty("text", "bone textures");
    QCoreApplication::processEvents();
    ASSERT_NE(item("canvasAdd_Bake bone textures"), nullptr);
    search->setProperty("text", "");
    QCoreApplication::processEvents();
    ASSERT_TRUE(click("canvasOutput_" + model));
    EXPECT_EQ(item("canvasAdd_Import image"), nullptr);
    search->setProperty("text", "FBX");
    QCoreApplication::processEvents();
    ASSERT_TRUE(click("canvasAdd_Export FBX"));
    ASSERT_EQ(workflow.nodes().size(), 3);
    const auto result = workflow.nodes().last().toMap();
    EXPECT_EQ(result["parent"].toString(), model);
    EXPECT_EQ(result["op"].toString(), "Export FBX");
    const auto picker = "canvasMode_" + result["id"].toString();
    auto *mode = item(picker);
    ASSERT_NE(mode, nullptr);
    EXPECT_EQ(mode->property("currentText").toString(), "FBX");
    mode->forceActiveFocus();
    QTest::keyClick(&view, Qt::Key_Up);
    EXPECT_EQ(workflow.nodes().last().toMap()["op"].toString(), "Export GLB");
    workflow.undo();
    workflow.undo();
    EXPECT_EQ(workflow.nodes().size(), 2);
#ifdef ENABLE_STABLE_DIFFUSION
    ASSERT_TRUE(click("canvasOutput_" + image));
    ASSERT_TRUE(click("canvasAdd_Edit image"));
    EXPECT_EQ(workflow.nodes().last().toMap()["parent"].toString(), image);
    EXPECT_EQ(workflow.nodes().last().toMap()["op"].toString(), "Edit image");
#endif
}
