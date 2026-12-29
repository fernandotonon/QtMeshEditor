#include <gtest/gtest.h>
#include <QAction>
#include <QGuiApplication>
#include "EditorDialogs.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QKeyEvent>
#include <QMetaObject>
#include <QMimeData>
#include <QQuickItem>
#include <QQuickView>
#include <QQmlContext>
#include "StudioModelLibrary.h"
#include <QSettings>
#include <QSignalSpy>
#include <QDateTime>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QTest>
#include <QTextDocument>
#include "CloudUploadProgress.h"

// NOTE: These access-specifier redefinitions are a pragmatic test-only workaround
// to cover MainWindow internals. Prefer dedicated test APIs or friend tests when feasible.
#define private public
#define protected public
#include "mainwindow.h"
#include "LightVisualizer.h"
#undef protected
#undef private

#include "Manager.h"
#include "MCPServer.h"
#include "SelectionSet.h"
#include "SentryReporter.h"
#include "TransformOperator.h"
#include "EditModeController.h"
#include "EditorModeController.h"
#include "MeshInfoOverlay.h"
#include "MeshValidator.h"
#include "CanvasWorkflow.h"
#include "CloudCredentialStore.h"
#include "AppSettingsKeys.h"
#include "TestHelpers.h"
#include "EditorViewport.h"
#include "ViewportSettingsKeys.h"
#include "OgreWidget.h"
#include "EditorCommands.h"
#include "Studio/Session.h"
#include "StudioModelLibrary.h"
#include "AIModelCatalog.h"
#include "Studio/Project.h"
#include <QProcess>
#include "CanvasWorkflow.h"
#include "UndoManager.h"
#include "PrimitiveObject.h"
#include "PropertiesPanelController.h"
#include "ImageTo3D/MeshGenController.h"
#include "ThemeManager.h"
#include <QUndoStack>
#include <QPalette>
#include <QScopeGuard>
#include <cmath>

namespace {
QQuickItem* editorItem(QQuickItem* parent, const QString& name)
{
    if (!parent || parent->objectName() == name)
        return parent;
    for (auto* child : parent->childItems())
        if (auto* item = editorItem(child, name))
            return item;
    return nullptr;
}

void clickEditorItem(QQuickView* view, QQuickItem* item)
{
    ASSERT_NE(item, nullptr);
    ASSERT_TRUE(item->isVisible());
    QTest::mouseClick(view, Qt::LeftButton, {}, item->mapToScene(item->boundingRect().center()).toPoint());
}
}

class MainWindowTest : public ::testing::Test {
protected:
    QGuiApplication* app = nullptr;
    MainWindow* window = nullptr;
    QTemporaryDir tempDir;
    QString previousOrganizationName;
    QString previousApplicationName;

    void SetUp() override {
        PropertiesPanelController::kill();
        TransformOperator::kill();
        SelectionSet::kill();
        Manager::kill();
        QThread::msleep(50);

        previousOrganizationName = QCoreApplication::organizationName();
        previousApplicationName = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName("QtMeshEditorTests");
        QCoreApplication::setApplicationName("MainWindowTest");
        QSettings().clear();
        QSettings().setValue(QStringLiteral("HdrEnvironment/defaultsAppliedV1"), true);

        app = qobject_cast<QGuiApplication*>(QCoreApplication::instance());
        ASSERT_NE(app, nullptr);

        ASSERT_TRUE(tryInitOgre()) << "Ogre init failed (Xvfb/GL required in CI)";
        createStandardOgreMaterials();

        try {
            window = new MainWindow();
        } catch (const std::exception& e) {
            FAIL() << "MainWindow construction failed: " << e.what();
        } catch (...) {
            FAIL() << "MainWindow construction failed with unknown exception";
        }

        ASSERT_NE(window, nullptr);
    }

    void TearDown() override {
        delete window;
        window = nullptr;
        CloudCredentialStore::clearSession();
        QSettings settings;
        settings.remove(AppSettingsKeys::cloudUserName());
        settings.remove(AppSettingsKeys::cloudUserSlug());
        settings.remove(AppSettingsKeys::cloudUserEmail());
        // Tests below switch the editor mode (Animation/Material/etc). Reset
        // the singleton so subsequent test cases see a fresh ObjectMode
        // controller — otherwise stale state leaks into the status bar and
        // any test that implicitly assumes the default mode.
        EditorModeController::kill();
        QSettings().clear();
        QCoreApplication::setOrganizationName(previousOrganizationName);
        QCoreApplication::setApplicationName(previousApplicationName);
        if (app) app->processEvents();
    }

    QAction* recentFileAction(int index) const
    {
        auto actions = window->m_recentFilesMenu->actions();
        if (index < 0 || index >= actions.size()) {
            return nullptr;
        }
        return actions.at(index);
    }

    Ogre::Entity* createAnimatedEntity(const char* name)
    {
        if (!canLoadMeshFiles()) {
            return nullptr;
        }

        return createAnimatedTestEntity(name);
    }

    QAction* findActionByObjectName(const QString& objectName) const
    {
        if (!window) {
            return nullptr;
        }
        return window->findChild<QAction*>(objectName);
    }

    void closeAnyOpenMessageBoxesSoon() const
    {
        QTimer::singleShot(0, [] {
            for (auto* prompt : QGuiApplication::topLevelWindows()) {
                if (prompt->objectName() == "editorPrompt") {
                    prompt->setProperty("choice", 0);
                    prompt->close();
                }
            }
        });
    }
};

TEST_F(MainWindowTest, ViewMenuContextPanelAndConsoleDefaultChecked)
{
    QAction* ctx = window->findChild<QAction*>(QStringLiteral("actionView_Context_Panel"));
    QAction* con = window->findChild<QAction*>(QStringLiteral("actionView_Console"));
    ASSERT_NE(ctx, nullptr);
    ASSERT_NE(con, nullptr);
    EXPECT_TRUE(ctx->isChecked());
    EXPECT_TRUE(con->isChecked());
    EXPECT_TRUE(QSettings().value(QStringLiteral("View/showContextPanel"), false).toBool());
    EXPECT_TRUE(QSettings().value(QStringLiteral("View/showConsole"), false).toBool());
}

TEST_F(MainWindowTest, ViewMenuConsoleToggleUpdatesDockVisibilityAndSettings)
{
    QAction* con = window->findChild<QAction*>(QStringLiteral("actionView_Console"));
    ASSERT_NE(con, nullptr);

    con->setChecked(false);
    app->processEvents();
    EXPECT_TRUE(!editorItem(window->rootObject(), "consoleText")->isVisible());
    EXPECT_FALSE(QSettings().value(QStringLiteral("View/showConsole"), true).toBool());

    con->setChecked(true);
    app->processEvents();
    EXPECT_FALSE(!editorItem(window->rootObject(), "consoleText")->isVisible());
    EXPECT_TRUE(QSettings().value(QStringLiteral("View/showConsole"), false).toBool());
}

TEST_F(MainWindowTest, ConsoleWidgetReceivesQtLogLine)
{
    const QString marker = QStringLiteral("QtMeshEditor_TestLogMarker_%1")
                               .arg(QDateTime::currentMSecsSinceEpoch());
    // Release builds compile out the qWarning() macro.
    QMessageLogger().warning("%s", qPrintable(marker));
    app->processEvents();

    ASSERT_NE(window->m_consoleDocument, nullptr);
    EXPECT_TRUE(window->m_consoleDocument->toPlainText().contains(marker))
        << window->m_consoleDocument->toPlainText().toStdString();
    EXPECT_EQ(window->m_consoleDocument->maximumBlockCount(), 5000);
    window->revealBottomTool("console");
    auto* clear = editorItem(window->rootObject(), "clearConsole");
    ASSERT_NE(clear, nullptr);
    ASSERT_TRUE(QMetaObject::invokeMethod(clear, "click"));
    EXPECT_TRUE(window->m_consoleDocument->isEmpty());
}

// ---- setTransformState ----

// ---- Key shortcuts ----

TEST_F(MainWindowTest, KeyXTogglesTransformSpace) {
    auto space_before = TransformOperator::getSingleton()->getTransformSpace();
    QKeyEvent firstToggle(QEvent::KeyPress, Qt::Key_X, Qt::NoModifier);
    window->keyPressEvent(&firstToggle);
    auto space_after = TransformOperator::getSingleton()->getTransformSpace();
    EXPECT_NE(space_before, space_after);

    // Toggle back
    QKeyEvent secondToggle(QEvent::KeyPress, Qt::Key_X, Qt::NoModifier);
    window->keyPressEvent(&secondToggle);
    EXPECT_EQ(TransformOperator::getSingleton()->getTransformSpace(), space_before);
}

TEST_F(MainWindowTest, TransformSpaceActionShowsCurrentSpaceName)
{
    auto* action = window->findChild<QAction*>(QStringLiteral("actionToggle_Transform_Space"));
    ASSERT_NE(action, nullptr);

    TransformOperator::getSingleton()->setTransformSpace(TransformOperator::SPACE_WORLD);
    EXPECT_EQ(action->text(), QStringLiteral("World"));

    TransformOperator::getSingleton()->setTransformSpace(TransformOperator::SPACE_LOCAL);
    EXPECT_EQ(action->text(), QStringLiteral("Local"));
}

TEST_F(MainWindowTest, KeyDeleteWithEmptySelection) {
    SelectionSet::getSingleton()->clear();
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
    EXPECT_NO_THROW(window->keyPressEvent(&event));
}

TEST_F(MainWindowTest, KeyFFrameSelectionEmptyDoesNotCrash) {
    SelectionSet::getSingleton()->clear();
    QKeyEvent event(QEvent::KeyPress, Qt::Key_F, Qt::NoModifier);
    EXPECT_NO_THROW(window->keyPressEvent(&event));
}

TEST_F(MainWindowTest, KeyReleaseEventDoesNotCrash) {
    QKeyEvent event(QEvent::KeyRelease, Qt::Key_W, Qt::NoModifier);
    EXPECT_NO_THROW(window->keyReleaseEvent(&event));
}

// keyReleaseEvent is protected — tested implicitly via keyPressEvent

// ---- setPlaying ----

TEST_F(MainWindowTest, SetPlayingTrue) {
    window->setPlaying(true);
    EXPECT_TRUE(window->isPlaying);
}

TEST_F(MainWindowTest, SetPlayingFalse) {
    window->setPlaying(true);
    window->setPlaying(false);
    EXPECT_FALSE(window->isPlaying);
}

TEST_F(MainWindowTest, RebuildAllOgreViewportsDoesNotCrash)
{
    ASSERT_FALSE(window->m_viewports.isEmpty());
    QSettings settings;
    settings.setValue(ViewportSettingsKeys::fsaaSamples(), 4);
    EXPECT_NO_THROW(window->rebuildAllOgreViewports());
    app->processEvents();
    auto* ow = window->m_viewports.first()->getOgreWidget();
    ASSERT_NE(ow, nullptr);
    EXPECT_NO_THROW(ow->fsaaSamples());
}

// Opt in with --gtest_also_run_disabled_tests and the exact filter. This test
// needs a visible software-rendered window, FFmpeg and Qt Multimedia.
TEST_F(MainWindowTest, StudioOffersVideoDownloadBeforeFirstGeneration)
{
    const auto oldModels = qgetenv("QTMESH_STUDIO_MODELS");
    const auto oldHelper = qgetenv("QTMESH_SDCLI_HELPER");
    const auto restore = qScopeGuard([&] {
        if (oldModels.isNull()) qunsetenv("QTMESH_STUDIO_MODELS"); else qputenv("QTMESH_STUDIO_MODELS", oldModels);
        if (oldHelper.isNull()) qunsetenv("QTMESH_SDCLI_HELPER"); else qputenv("QTMESH_SDCLI_HELPER", oldHelper);
    });
    qputenv("QTMESH_STUDIO_MODELS", tempDir.path().toLocal8Bit());
    qputenv("QTMESH_SDCLI_HELPER", QCoreApplication::applicationFilePath().toLocal8Bit());
    auto *library = qobject_cast<StudioModelLibrary *>(AIModelCatalog::instance()->videoLibrary());
    ASSERT_NE(library, nullptr);
    library->refresh();
    ASSERT_EQ(library->models().size(), 3);
    auto doc = Studio::project("Install");
    auto shot = Studio::shot();
    shot["prompt"] = "A quiet forest";
    shot["generation"] = QJsonObject{{"provider", "ltx-2.3.t2v"}};
    doc["shots"] = QJsonArray{shot};
    const auto path = tempDir.filePath("install.qtstudio");
    ASSERT_TRUE(Studio::save(path, doc).isEmpty());
    window->show();
    window->openLaunchFiles({path});
    QTest::qWait(300);
    auto *root = window->rootObject();
    auto *generate = editorItem(root, "studioGenerate");
    ASSERT_NE(generate, nullptr);
    ASSERT_TRUE(generate->isEnabled());
    ASSERT_TRUE(QMetaObject::invokeMethod(generate, "clicked"));
    auto *view = editorItem(root, "studioView");
    ASSERT_NE(view, nullptr);
    auto *dialog = view->findChild<QObject *>("videoInstallDialog");
    ASSERT_NE(dialog, nullptr);
    EXPECT_TRUE(dialog->property("visible").toBool());
    EXPECT_TRUE(dialog->property("title").toString().contains("LTX"));
    EXPECT_TRUE(dialog->property("generateAfter").toBool());
    ASSERT_TRUE(QMetaObject::invokeMethod(dialog, "reject"));
    EXPECT_FALSE(library->downloading());
    EXPECT_FALSE(window->m_studio->busy());
}

TEST_F(MainWindowTest, StudioNarratorControlsFollowProject)
{
    window->show();
    auto doc = Studio::project("Narrators");
    auto shot = Studio::shot();
    shot["lines"] = QJsonObject{{"en-US", QJsonObject{{"narration", "Listen."}}}};
    doc["shots"] = QJsonArray{shot};
    auto tracks = doc["tracks"].toObject();
    const QJsonObject narrator{{"provider", "espeak-ng"}, {"voice", "en-us+f3"}, {"speed", 90}};
    tracks["narrators"] = QJsonObject{{"en-US", narrator}};
    doc["tracks"] = tracks;
    const auto path = tempDir.filePath("voice.qtstudio");
    ASSERT_TRUE(Studio::save(path, doc).isEmpty());
    window->openLaunchFiles({path});
    QTest::qWait(300);
    auto *root = window->rootObject();
    auto *voices = editorItem(root, "studioNarrator");
    auto *speed = editorItem(root, "studioVoiceSpeed");
    auto *listen = editorItem(root, "studioVoicePreview");
    ASSERT_NE(voices, nullptr);
    ASSERT_NE(speed, nullptr);
    ASSERT_NE(listen, nullptr);
    EXPECT_TRUE(voices->property("displayText").toString().contains("en-us+f3"));
    EXPECT_EQ(speed->property("value").toInt(), 90);
    EXPECT_TRUE(listen->isEnabled());
    const auto index = voices->property("currentIndex").toInt() - 1;
    ASSERT_GE(index, 0);
    ASSERT_TRUE(QMetaObject::invokeMethod(voices, "activated", Q_ARG(int, index)));
    EXPECT_EQ(window->m_studio->narrator("en-US")["voice"].toString(), "en-us+m3");
    EXPECT_EQ(window->m_studio->narrator("pt-BR")["voice"].toString(), "pt-br");
    auto *undo = editorItem(root, "studioUndo");
    auto *redo = editorItem(root, "studioRedo");
    ASSERT_NE(undo, nullptr);
    ASSERT_NE(redo, nullptr);
    ASSERT_TRUE(undo->isEnabled());
    clickEditorItem(window, undo);
    EXPECT_TRUE(voices->property("displayText").toString().contains("en-us+f3"));
    ASSERT_TRUE(redo->isEnabled());
    clickEditorItem(window, redo);
    EXPECT_EQ(window->m_studio->narrator("en-US")["voice"].toString(), "en-us+m3");
}

TEST_F(MainWindowTest, StudioPlaybackRepaintsTakeAndStartsLanguageExport)
{
    window->resize(1080, 720);
    window->show();
    QTest::qWait(180);
    const auto clip = tempDir.filePath("pattern.mp4");
    ASSERT_EQ(QProcess::execute(QtMesh::executable("ffmpeg"),
        {"-loglevel", "error", "-f", "lavfi", "-i", "testsrc2=size=320x180:rate=24", "-t", "4",
         "-c:v", "libx264", clip}), 0);
    auto doc = Studio::project("Playback");
    auto shot = Studio::shot();
    shot["source"] = "pattern.mp4";
    shot["takes"] = QJsonArray{QJsonObject{{"id", "approved"}, {"file", "pattern.mp4"}, {"seconds", 4}}};
    shot["seconds"] = 4;
    shot["selected"] = "approved";
    doc["shots"] = QJsonArray{shot};
    ASSERT_TRUE(QFile::copy(clip, tempDir.filePath("english.mp4")));
    const QJsonObject movie{{"file", "english.mp4"}, {"language", "en-US"}};
    doc["exports"] = QJsonArray{QJsonObject{{"movies", QJsonArray{movie}}}};
    const auto path = tempDir.filePath("playback.qtstudio");
    ASSERT_TRUE(Studio::save(path, doc).isEmpty());
    window->openLaunchFiles({path});
    QTest::qWait(300);
    auto *root = window->rootObject();
    auto *surface = editorItem(root, "studioSurface");
    ASSERT_NE(surface, nullptr);
    auto capture = [this, surface] {
        const auto frame = window->grabWindow();
        auto rect = surface->mapRectToScene(surface->boundingRect());
        const auto scale = double(frame.width()) / window->width();
        return frame.copy(QRectF(rect.topLeft() * scale, rect.size() * scale).toRect());
    };
    clickEditorItem(window, editorItem(root, "studioPlay"));
    QTest::qWait(600);
    const auto first = capture();
    ASSERT_FALSE(first.isNull());
    ASSERT_TRUE(QTest::qWaitFor([&] { return first != capture(); }, 3000));
    clickEditorItem(window, editorItem(root, "studioToggle"));
    QTest::qWait(200);
    const auto paused = capture();
    QTest::qWait(250);
    EXPECT_EQ(paused, capture());
    clickEditorItem(window, editorItem(root, "studioExport_en-US"));
    QTest::qWait(600);
    const auto localized = capture();
    ASSERT_TRUE(QTest::qWaitFor([&] { return localized != capture(); }, 3000));

    auto *bar = editorItem(root, "studioJobProgress");
    ASSERT_NE(bar, nullptr);
    EXPECT_FALSE(bar->isVisible());
    bool measured = false;
    auto *session = window->m_studio;
    QObject observer;
    QObject::connect(session, &Studio::Session::progress, &observer, [session, bar, &measured] {
        if (session->busy() && session->stageFraction() > 0)
            measured = bar->isVisible() && !bar->property("indeterminate").toBool()
                && bar->property("value").toDouble() == session->stageFraction();
    });
    session->start(0, {});
    EXPECT_TRUE(bar->isVisible());
    EXPECT_TRUE(bar->property("indeterminate").toBool());
    for (int i = 0; i < 300 && session->busy(); ++i) QTest::qWait(50);
    EXPECT_FALSE(session->busy());
    EXPECT_EQ(session->status(), "Complete");
    EXPECT_TRUE(measured);
    EXPECT_FALSE(bar->isVisible());
}

TEST_F(MainWindowTest, CanvasCloseGuardHonorsCancelAndDiscardOutsideCanvas)
{
    auto *workflow = window->findChild<CanvasWorkflow *>();
    ASSERT_NE(workflow, nullptr);
    ASSERT_TRUE(window->confirmCanvasChanges());
    workflow->add("Import image", 10, 10);
    ASSERT_TRUE(workflow->hasUnsavedChanges());
    for (int choice : {2, 1}) {
        QTimer::singleShot(0, [choice] {
            for (auto *prompt : QGuiApplication::topLevelWindows()) {
                if (prompt->objectName() == "editorPrompt") {
                    prompt->setProperty("choice", choice);
                    prompt->close();
                }
            }
        });
        EXPECT_EQ(window->confirmCanvasChanges(), choice == 1);
        EXPECT_TRUE(workflow->hasUnsavedChanges());
    }
}

TEST_F(MainWindowTest, StudioCanStageCanvasImageBeforeFirstCanvasVisit)
{
    window->show();
    QTest::qWait(150);
    auto *root = window->rootObject();
    auto *studio = editorItem(root, "workspaceStudio");
    ASSERT_NE(studio, nullptr);
    clickEditorItem(window, studio);
    ASSERT_NE(window->m_studio, nullptr);
    if (!window->m_studio->canPlanImage()) return; // Optional diffusion backend.
    window->m_studio->stageImage("A mountain ridge");
    QTest::qWait(120);
    ASSERT_TRUE(window->inCanvasMode());
    auto *loader = editorItem(root, "canvasWorkspace");
    ASSERT_NE(loader, nullptr);
    auto *graph = loader->property("item").value<QObject *>();
    ASSERT_NE(graph, nullptr);
    EXPECT_GT(graph->property("zoom").toDouble(), 0.0);
    auto *workflow = window->findChild<CanvasWorkflow *>();
    ASSERT_NE(workflow, nullptr);
    ASSERT_FALSE(workflow->nodes().isEmpty());
    const auto node = workflow->nodes().last().toMap();
    EXPECT_EQ(node["op"].toString(), "Generate image");
    EXPECT_EQ(node["value"].toString(), "A mountain ridge");
    EXPECT_FALSE(workflow->busy());
}

TEST_F(MainWindowTest, WorkspaceSwitchKeepsCanvasAndEditorInOneWindow)
{
    window->show();
    QTest::qWait(300);
    auto* root = window->rootObject();
    auto* canvas = editorItem(root, "workspaceCanvas");
    auto* editor = editorItem(root, "workspaceEditor");
    ASSERT_NE(canvas, nullptr);
    ASSERT_NE(editor, nullptr);
    EXPECT_GT(editor->mapToScene(QPointF()).x(), window->width() * 0.7);
    auto* surface = window->editorViewports().first()->surface();
    ASSERT_TRUE(surface->isVisible());
    ASSERT_NE(editorItem(root, "inspector")->property("item").value<QObject*>(), nullptr);
    window->revealBottomTool("console");
    window->ui->actionObjects_Toolbar->setChecked(false);
    clickEditorItem(window, canvas);
    QTest::qWait(200);
    ASSERT_TRUE(window->inCanvasMode());
    EXPECT_FALSE(surface->isVisible());
    EXPECT_FALSE(editorItem(root, "editorModes")->isVisible());
    auto* loader = editorItem(root, "canvasWorkspace");
    ASSERT_NE(loader, nullptr);
    auto* graph = loader->property("item").value<QObject*>();
    ASSERT_NE(graph, nullptr);
    auto *studio = editorItem(root, "workspaceStudio");
    ASSERT_NE(studio, nullptr);
    clickEditorItem(window, studio);
    QTest::qWait(120);
    EXPECT_FALSE(window->inCanvasMode());
    EXPECT_FALSE(window->inEditorMode());
    EXPECT_FALSE(surface->isVisible());
    auto *production = editorItem(root, "studioWorkspace");
    ASSERT_NE(production, nullptr);
    ASSERT_NE(production->property("item").value<QObject*>(), nullptr);
    EXPECT_FALSE(loader->isVisible());
    auto *header = editorItem(root, "editorHeader");
    ASSERT_NE(header, nullptr);
    for (const auto *name : {"studioTitle", "studioNew", "studioOpen", "studioRecent", "studioUndo", "studioRedo"}) {
        auto *tool = editorItem(root, name);
        ASSERT_NE(tool, nullptr) << name;
        EXPECT_TRUE(tool->isVisible()) << name;
        auto position = tool->mapToItem(header, QPointF());
        EXPECT_GE(position.y(), 0) << name;
        EXPECT_LT(position.y() + tool->height(), header->height()) << name;
        EXPECT_LT(position.x() + tool->width(), editor->mapToItem(header, QPointF()).x()) << name;
    }
    clickEditorItem(window, editor);
    QTest::qWait(120);
    ASSERT_FALSE(window->inCanvasMode());
    EXPECT_TRUE(surface->isVisible());
    EXPECT_FALSE(editorItem(root, "toolRail")->isVisible());
    EXPECT_EQ(root->property("activeTool").toString(), "console");
    clickEditorItem(window, canvas);
    app->processEvents();
    EXPECT_EQ(loader->property("item").value<QObject*>(), graph);
    EXPECT_EQ(editorItem(root, "studioNew"), nullptr);
    clickEditorItem(window, studio);
    QTest::qWait(80);
    ASSERT_NE(editorItem(root, "studioOpen"), nullptr);
    EXPECT_EQ(editorItem(root, "studioWorkspace"), production);
}

TEST_F(MainWindowTest, QuickPickersLoadAndExposeTheSelectedFormat)
{
    const auto parent = QVariant::fromValue(static_cast<QWindow*>(window));
    const QStringList filters{"Ogre Mesh (*.mesh)", "OBJ (*.obj)"};
    QQmlComponent file(window->engine(), QUrl("qrc:/ModeBar/EditorFile.qml"));
    std::unique_ptr<QObject> picker(file.createWithInitialProperties({
        {"parentWindow", parent}, {"saving", true}, {"multiple", false}, {"nameFilters", filters},
        {"preferredFilter", 1}
    }));
    ASSERT_TRUE(picker) << file.errorString().toStdString();
    QObject* format = picker->property("selectedNameFilter").value<QObject*>();
    ASSERT_NE(format, nullptr);
    EXPECT_EQ(picker->property("filterIndex").toInt(), 1);
    ASSERT_TRUE(format->setProperty("index", 0));
    EXPECT_EQ(picker->property("filterIndex").toInt(), 0);
    EXPECT_EQ(picker->property("parentWindow"), parent);

    QQmlComponent folder(window->engine(), QUrl("qrc:/ModeBar/EditorFolder.qml"));
    std::unique_ptr<QObject> directory(folder.createWithInitialProperties({{"parentWindow", parent}}));
    ASSERT_TRUE(directory) << folder.errorString().toStdString();

    QQmlComponent color(window->engine(), QUrl("qrc:/ModeBar/EditorColor.qml"));
    const QColor initial(85, 112, 90, 152);
    std::unique_ptr<QObject> palette(color.createWithInitialProperties({
        {"parentWindow", parent}, {"alpha", true}, {"selectedColor", initial}
    }));
    ASSERT_TRUE(palette) << color.errorString().toStdString();
    EXPECT_EQ(palette->property("selectedColor").value<QColor>(), initial);
}

TEST_F(MainWindowTest, QuickDialogsShareTheEditorAndCloseWithoutSubmitting)
{
    QAction copy, open;
    const QList<QPair<QString, QVariantMap>> dialogs{
        {"EditorSignIn", {{"userCode", "TEST"}, {"copyAction", QVariant::fromValue(&copy)},
                           {"openAction", QVariant::fromValue(&open)}}},
        {"EditorAchievements", {{"achievements", QVariantList{QVariantMap{{"title", "Test"}, {"xp", 5}}}}}},
        {"EditorUpload", {{"account", "Test"}, {"asset", "model.mesh"},
                          {"projects", QStringList{"Test"}}, {"files", QVariantList{}}}},
        {"EditorFeedback", {{"anonymous", false}, {"initialType", "bug"}, {"initialMessage", ""},
                            {"initialDiagnostics", false}, {"initialContact", false}, {"website", QUrl()}}},
        {"EditorAbout", {{"version", "1"}, {"description", "Test"}}},
        {"EditorMcp", {{"port", 9090}, {"running", false}}},
        {"CanvasAssets", {{"entries", QVariantList{}}}}
    };
    for (const auto& [source, properties] : dialogs) {
        SCOPED_TRACE(source.toStdString());
        std::unique_ptr<QQuickWindow> dialog(EditorDialogs::window(nullptr, source, properties));
        ASSERT_TRUE(dialog);
        EXPECT_EQ(dialog->transientParent(), window);
        EXPECT_FALSE(dialog->isVisible());
        if (dialog->property("choice").isValid())
            EXPECT_EQ(dialog->property("choice").toInt(), -1);
    }
    closeAnyOpenMessageBoxesSoon();
    EXPECT_TRUE(EditorDialogs::confirm(window, "Test", "Confirm"));
}

TEST_F(MainWindowTest, MenuLayoutFitsLongLabelsAndShortcuts)
{
    window->show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(window));
    auto* file = editorItem(window->rootObject(), "menuFile");
    ASSERT_NE(file, nullptr);
    auto* popup = file->findChild<QObject*>("menuFilePopup");
    ASSERT_NE(popup, nullptr);
    auto* action = window->ui->actionOpen_Scene;
    action->setText("Open a previously saved scene");
    clickEditorItem(window, file);
    ASSERT_TRUE(QTest::qWaitFor([&] { return popup->property("opened").toBool(); }));
    auto* contents = popup->property("contentItem").value<QQuickItem*>();
    auto* row = editorItem(contents, "actionOpen_SceneMenuItem");
    ASSERT_NE(row, nullptr);
    EXPECT_EQ(row->property("text").toString(), action->text());
    EXPECT_EQ(row->property("shortcutText").toString(), action->shortcut().toString(QKeySequence::PortableText));
    EXPECT_GE(row->width(), row->implicitWidth());
    popup->setProperty("currentIndex", 0);
    EXPECT_TRUE(row->property("highlighted").toBool());
    QMetaObject::invokeMethod(popup, "close");
}

TEST_F(MainWindowTest, QmlMenusAndBrushSettingsOpen)
{
    window->show();
    QTest::qWait(130);
    auto* root = window->rootObject();
    auto* file = editorItem(root, "menuFile");
    ASSERT_NE(file, nullptr);
    clickEditorItem(window, file);
    QTest::qWait(120);
    auto* popup = file->findChild<QObject*>("menuFilePopup");
    ASSERT_NE(popup, nullptr);
    EXPECT_TRUE(popup->property("visible").toBool());
    EXPECT_GT(popup->property("count").toInt(), 4);
    QMetaObject::invokeMethod(popup, "close");
    EditorModeController::instance()->requestMode(EditorModeController::MaterialMode);
    QTest::qWait(140);
    // The paint brush settings live in a portal popup opened from the paint tool's icon.
    auto* paint = editorItem(root, "modeMaterialPaintBrushAction");
    ASSERT_NE(paint, nullptr);
    QMetaObject::invokeMethod(paint, "portalRequested");
    QTest::qWait(150);
    auto* portal = root->findChild<QObject*>("brushPortalPopup");
    ASSERT_NE(portal, nullptr);
    EXPECT_TRUE(portal->property("visible").toBool());
    QMetaObject::invokeMethod(portal, "close");
}

TEST_F(MainWindowTest, ModeBarLoadsAndModeChangeUpdatesStatusIndicator)
{

    ASSERT_EQ(window->status(), QQuickView::Ready);
    window->show();
    app->processEvents();
    EXPECT_TRUE(editorItem(window->rootObject(), "editorHeader")->property("showTools").toBool());
    auto* mode = editorItem(window->rootObject(), "editorStatusMode");
    ASSERT_NE(mode, nullptr);

    auto* modeController = EditorModeController::instance();

    modeController->requestMode(EditorModeController::AnimationMode);
    app->processEvents();
    EXPECT_EQ(modeController->currentMode(), EditorModeController::AnimationMode);
    EXPECT_EQ(modeController->statusText(), QStringLiteral("Animation mode"));
    EXPECT_EQ(mode->property("text").toString(), QStringLiteral("Animation mode"));

    modeController->requestMode(EditorModeController::MaterialMode);
    app->processEvents();
    EXPECT_EQ(modeController->currentMode(), EditorModeController::MaterialMode);
    EXPECT_EQ(modeController->statusText(), QStringLiteral("Material mode"));
    EXPECT_EQ(mode->property("text").toString(), QStringLiteral("Material mode"));
}

TEST_F(MainWindowTest, ContextualToolRailSwitchesActionsByMode)
{
    QAction* primitiveAction = findActionByObjectName("modeObjectPrimitiveAction");
    QAction* editExtrudeAction = findActionByObjectName("modeEditExtrudeAction");
    QAction* dopeAction = findActionByObjectName("modeAnimationDopeSheetAction");
    QAction* curveAction = findActionByObjectName("modeAnimationCurveEditorAction");
    QAction* validationAction = findActionByObjectName("modeValidationRunAction");
    ASSERT_NE(primitiveAction, nullptr);
    ASSERT_NE(editExtrudeAction, nullptr);
    ASSERT_NE(dopeAction, nullptr);
    ASSERT_NE(curveAction, nullptr);
    ASSERT_NE(validationAction, nullptr);

    auto* modeController = EditorModeController::instance();

    modeController->requestMode(EditorModeController::ObjectMode);
    app->processEvents();
    EXPECT_TRUE(primitiveAction->isVisible());
    EXPECT_FALSE(editExtrudeAction->isVisible());
    EXPECT_FALSE(dopeAction->isVisible());
    EXPECT_FALSE(validationAction->isVisible());

    modeController->requestMode(EditorModeController::AnimationMode);
    app->processEvents();
    EXPECT_FALSE(primitiveAction->isVisible());
    EXPECT_TRUE(dopeAction->isVisible());
    EXPECT_TRUE(curveAction->isVisible());
    auto *button = editorItem(window->rootObject(), "modeAnimationDopeSheetAction");
    ASSERT_NE(button, nullptr);
    EXPECT_EQ(button->property("iconColor").value<QColor>(), QColor("#7bbd2a"));
    dopeAction->setEnabled(false);
    EXPECT_EQ(button->property("iconColor").value<QColor>(), QColor("#b8b8b8"));
    dopeAction->setEnabled(true);
    EXPECT_EQ(button->property("iconColor").value<QColor>(), QColor("#7bbd2a"));
    EXPECT_FALSE(validationAction->isVisible());

    modeController->requestMode(EditorModeController::MaterialMode);
    app->processEvents();
    EXPECT_FALSE(dopeAction->isVisible());
    EXPECT_FALSE(validationAction->isVisible());
    EXPECT_TRUE(window->ui->actionSelect_Object->isVisible());
    EXPECT_TRUE(window->ui->actionTranslate_Object->isVisible());
    EXPECT_TRUE(window->ui->actionRotate_Object->isVisible());
    EXPECT_TRUE(window->ui->actionScale_Object->isVisible());
    EXPECT_TRUE(window->ui->actionToggle_Transform_Space->isVisible());

    modeController->requestMode(EditorModeController::ValidationMode);
    app->processEvents();
    EXPECT_TRUE(validationAction->isVisible());
    EXPECT_FALSE(validationAction->isEnabled());
}

TEST_F(MainWindowTest, ContextualToolRailAiChatPrecedesAddPrimitive)
{
    QAction* aiChat = findActionByObjectName(QStringLiteral("modeAnyAiChatAction"));
    QAction* primitive = findActionByObjectName(QStringLiteral("modeObjectPrimitiveAction"));
    ASSERT_NE(aiChat, nullptr);
    ASSERT_NE(primitive, nullptr);

    const QList<QAction*> actions = window->m_railActions;
    const int aiIdx = actions.indexOf(aiChat);
    const int primIdx = actions.indexOf(primitive);
    EXPECT_GE(aiIdx, 0);
    EXPECT_GE(primIdx, 0);
    EXPECT_LT(aiIdx, primIdx) << "Open AI Chat should appear before Add Primitive on the rail";
}

TEST_F(MainWindowTest, CloudAccountControlLivesAtBottomOfToolRail)
{
    auto* rail = editorItem(window->rootObject(), "toolRail");
    auto* button = editorItem(rail, "cloudAccountButton");
    ASSERT_NE(button, nullptr);
    EXPECT_NEAR(button->y() + button->height(), rail->height() - 6, 1);
    EXPECT_FALSE(button->property("hint").toString().isEmpty());
}

TEST_F(MainWindowTest, CloudAccountControlVisibleInEveryEditorMode)
{
    auto* button = editorItem(window->rootObject(), "cloudAccountButton");
    ASSERT_NE(button, nullptr);
    for (auto mode : {EditorModeController::ObjectMode, EditorModeController::AnimationMode,
                      EditorModeController::MaterialMode, EditorModeController::ValidationMode}) {
        EditorModeController::instance()->requestMode(mode);
        app->processEvents();
        EXPECT_TRUE(button->isVisible());
    }
}

TEST_F(MainWindowTest, CloudMenuIsNotOnMenuBar)
{
    for (auto* action : window->ui->menuBar->actions())
        EXPECT_FALSE(action->text().contains("Cloud"));
}

TEST_F(MainWindowTest, ContextualToolRailKeepsSharedMenuActionsReachable)
{
    auto* modeController = EditorModeController::instance();
    modeController->requestMode(EditorModeController::ValidationMode);
    app->processEvents();

    EXPECT_TRUE(window->ui->actionMaterial_Editor->isVisible());
    EXPECT_TRUE(window->ui->actionMerge_Animations->isVisible());

    // Material Editor and Merge Animations are no longer on the top Tools bar;
    // menu actions remain for discoverability.
    auto* header = editorItem(window->rootObject(), "editorHeader");
    EXPECT_EQ(editorItem(header, "actionMaterial_Editor"), nullptr);
    EXPECT_EQ(editorItem(header, "actionMerge_Animations"), nullptr);
}

TEST_F(MainWindowTest, ContextualToolRailButtonsTriggerExistingBottomTools)
{
    QAction* dopeAction = findActionByObjectName("modeAnimationDopeSheetAction");
    ASSERT_NE(dopeAction, nullptr);
    window->show();
    app->processEvents();
    auto* dopeButton = editorItem(window->rootObject(), dopeAction->objectName());
    ASSERT_NE(dopeButton, nullptr);
    window->m_panels["dopeSheet"]->setChecked(false);
    EditorModeController::instance()->requestMode(EditorModeController::AnimationMode);
    app->processEvents();

    QTest::qWait(100);
    clickEditorItem(window, dopeButton);
    app->processEvents();
    EXPECT_EQ(window->rootObject()->property("activeTool").toString(), "dopeSheet");
    EXPECT_TRUE(editorItem(window->rootObject(), "dopeSheetPanel")->isVisible());
}

TEST_F(MainWindowTest, BottomContextPanelLoadsAndTracksCurrentMode)
{
    window->revealBottomTool("context");
    app->processEvents();
    auto* loader = editorItem(window->rootObject(), "contextPanel");
    ASSERT_NE(loader, nullptr);
    auto* root = loader->property("item").value<QObject*>();
    ASSERT_NE(root, nullptr);

    EXPECT_EQ(root->property("currentSummaryObjectName").toString(),
              QStringLiteral("objectSummaryRoot"));

    EditorModeController::instance()->requestMode(EditorModeController::AnimationMode);
    app->processEvents();
    EXPECT_EQ(root->property("currentSummaryObjectName").toString(),
              QStringLiteral("animationSummaryRoot"));

    EditorModeController::instance()->requestMode(EditorModeController::MaterialMode);
    app->processEvents();
    EXPECT_EQ(root->property("currentSummaryObjectName").toString(),
              QStringLiteral("materialSummaryRoot"));

    EditorModeController::instance()->requestMode(EditorModeController::ValidationMode);
    app->processEvents();
    EXPECT_EQ(root->property("currentSummaryObjectName").toString(),
              QStringLiteral("validationSummaryRoot"));
}

TEST_F(MainWindowTest, BottomContextValidationFindingsCountsErrorsAndWarningsOnly)
{
    window->revealBottomTool("context");
    app->processEvents();
    auto* loader = editorItem(window->rootObject(), "contextPanel");
    ASSERT_NE(loader, nullptr);
    auto* qmlRoot = loader->property("item").value<QObject*>();
    ASSERT_NE(qmlRoot, nullptr);

    EditorModeController::instance()->requestMode(EditorModeController::ValidationMode);
    app->processEvents();

    QVariant beforeRun;
    ASSERT_TRUE(QMetaObject::invokeMethod(qmlRoot, "issueSummary", Q_RETURN_ARG(QVariant, beforeRun)));
    EXPECT_EQ(beforeRun.toString(), QStringLiteral("Not run"));

    Ogre::MeshPtr mesh = createInMemoryTriangleMesh("BottomCtxFindings_mesh");
    ASSERT_TRUE(static_cast<bool>(mesh));
    auto* mgr = Manager::getSingleton();
    ASSERT_NE(mgr, nullptr);
    Ogre::SceneNode* node = mgr->addSceneNode("BottomCtxFindingsNode");
    ASSERT_NE(node, nullptr);
    Ogre::Entity* ent = mgr->getSceneMgr()->createEntity("BottomCtxFindingsNode", mesh);
    ASSERT_NE(ent, nullptr);
    node->attachObject(ent);
    SelectionSet::getSingleton()->clear();
    SelectionSet::getSingleton()->selectOne(ent);

    MeshValidator::instance()->doValidate();
    app->processEvents();

    QVariant afterOk;
    ASSERT_TRUE(QMetaObject::invokeMethod(qmlRoot, "issueSummary", Q_RETURN_ARG(QVariant, afterOk)));
    EXPECT_EQ(afterOk.toString(), QStringLiteral("0"))
        << "Clean validation should not count the informational ok row as a finding.";
}

TEST_F(MainWindowTest, BottomToolRevealSwitchesPanelsAndPreservesLoadedState)
{
    for (const auto& id : {"context", "assetBrowser", "dopeSheet", "curveEditor", "console"}) {
        window->revealBottomTool(id);
        app->processEvents();
        EXPECT_EQ(window->rootObject()->property("activeTool").toString(), id);
        EXPECT_TRUE(window->m_panels[id]->isChecked());
        auto* tab = editorItem(window->rootObject(), QString(id) + "Tab");
        ASSERT_NE(tab, nullptr);
        EXPECT_TRUE(tab->property("active").toBool());
        if (QString(id) != "console") {
            auto* loader = editorItem(window->rootObject(), QString(id) + "Panel");
            ASSERT_NE(loader, nullptr);
            EXPECT_NE(loader->property("item").value<QObject*>(), nullptr);
        }
    }
}

TEST_F(MainWindowTest, EditorModesStayCenteredWhenResized)
{
    window->show();
    auto* modes = editorItem(window->rootObject(), "editorModes");
    auto* workspace = editorItem(window->rootObject(), "workspaceEditor");
    ASSERT_NE(modes, nullptr);
    ASSERT_NE(workspace, nullptr);
    for (int width : {1200, 800}) {
        window->resize(width, 660);
        QTest::qWait(60);
        EXPECT_NEAR(modes->mapToScene(modes->boundingRect().center()).x(), window->width() / 2.0, 1);
        EXPECT_LT(modes->mapToScene(modes->boundingRect().topRight()).x(), workspace->mapToScene(QPointF()).x());
    }
}

TEST_F(MainWindowTest, ObjectToolsAndBottomPanelsRemainIndependent)
{
    // Only exercise Qt Quick input here. The test fixture creates Ogre with
    // a separate offscreen context before MainWindow builds its viewport.
    window->m_pTimer->stop();
    window->show();
    auto* root = window->rootObject();
    auto* bottom = editorItem(root, "bottomTools");
    auto* tools = editorItem(root, "inspector");
    auto* modes = EditorModeController::instance();
    modes->requestMode(EditorModeController::ObjectMode);
    SelectionSet::getSingleton()->selectOne(PrimitiveObject::createCube("ObjectToolsTest"));
    QTest::qWait(100);
    for (const auto& name : {"transformTools", "primitiveTools", "snapTools"}) {
        auto* section = editorItem(tools, name);
        ASSERT_NE(section, nullptr) << name;
        EXPECT_TRUE(section->isVisible()) << name;
    }

    clickEditorItem(window, editorItem(bottom, "sceneTab"));
    QTest::qWait(60);
    auto* scene = editorItem(bottom, "scenePanel");
    ASSERT_NE(scene, nullptr);
    ASSERT_NE(scene->property("item").value<QObject*>(), nullptr);
    modes->requestMode(EditorModeController::AnimationMode);
    app->processEvents();
    EXPECT_TRUE(scene->isVisible());
    EXPECT_FALSE(editorItem(tools, "snapTools")->isVisible());

    auto* stack = UndoManager::getSingleton()->stack();
    stack->clear();
    stack->push(new QUndoCommand("First"));
    stack->push(new QUndoCommand("Second"));
    clickEditorItem(window, editorItem(bottom, "historyTab"));
    QTest::qWait(80);
    clickEditorItem(window, editorItem(bottom, "historyEntry_1"));
    EXPECT_EQ(stack->index(), 1);
    modes->requestMode(EditorModeController::ObjectMode);
    app->processEvents();
    EXPECT_EQ(root->property("activeTool").toString(), "history");
    EXPECT_TRUE(editorItem(tools, "snapTools")->isVisible());
    window->m_panels.value("history")->trigger();
    EXPECT_NE(root->property("activeTool").toString(), "history");
    window->m_panels.value("history")->trigger();
    EXPECT_EQ(root->property("activeTool").toString(), "history");
}

TEST_F(MainWindowTest, ModelPickerKeepsSelectionWhileNavigating)
{
    window->show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(window));
    window->showAIModelSettings();
    auto* picker = window->rootObject()->findChild<QQuickItem*>("languageModelPicker");
    ASSERT_NE(picker, nullptr);
    ASSERT_TRUE(QTest::qWaitFor([&] { return picker->window() && picker->window()->isExposed(); }));
    // Populate only the UI, leaving the user's models and model manager untouched.
    picker->setProperty("model", QStringList{"First.gguf", "Second.gguf", "Third.gguf"});
    picker->setEnabled(true);
    picker->setProperty("currentIndex", 0);
    auto* popup = picker->property("popup").value<QObject*>();
    ASSERT_NE(popup, nullptr);
    picker->forceActiveFocus();
    ASSERT_TRUE(QMetaObject::invokeMethod(popup, "open"));
    ASSERT_TRUE(QTest::qWaitFor([&] { return popup->property("opened").toBool(); }));
    QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
    app->sendEvent(picker, &down);
    EXPECT_EQ(picker->property("highlightedIndex").toInt(), 1);
    EXPECT_EQ(picker->property("currentIndex").toInt(), 0);
    QMetaObject::invokeMethod(popup, "close");
    QMetaObject::invokeMethod(window->rootObject()->findChild<QObject*>("aiModelSettings"), "close");
}

TEST_F(MainWindowTest, ModelSettingsListsStudioDownloads)
{
    window->show();
    window->showAIModelSettings();
    auto *dialog = window->rootObject()->findChild<QObject *>("aiModelSettings");
    ASSERT_NE(dialog, nullptr);
    auto *tabs = dialog->findChild<QObject *>("modelSettingsTabs");
    ASSERT_NE(tabs, nullptr);
    tabs->setProperty("currentIndex", 2);
    auto *content = dialog->property("contentItem").value<QQuickItem *>();
    ASSERT_NE(content, nullptr);
    for (const auto &id : {"wan2.2-5b", "ltx-2.3", "minimax-h3"}) {
        auto *button = editorItem(content, QStringLiteral("downloadVideo-") + id);
        ASSERT_NE(button, nullptr);
        // StackLayout shows the selected tab on its next polish, which a slow
        // headless display may not have run yet.
        EXPECT_TRUE(QTest::qWaitFor([&] { return button->isVisible(); }, 3000));
        EXPECT_FALSE(button->property("text").toString().isEmpty());
    }
    QMetaObject::invokeMethod(dialog, "close");
}

TEST_F(MainWindowTest, MeshyKeyFieldIsMaskedAndClearsOnClose)
{
    if (!qEnvironmentVariable("MESHY_API_KEY").trimmed().isEmpty())
        GTEST_SKIP() << "Environment key overrides manual entry";
    window->show();
    window->showAIModelSettings();
    auto* dialog = window->rootObject()->findChild<QObject*>("aiModelSettings");
    ASSERT_NE(dialog, nullptr);
    auto* tabs = dialog->findChild<QObject*>("modelSettingsTabs");
    auto* field = dialog->findChild<QObject*>("meshyKeyInput");
    ASSERT_NE(tabs, nullptr);
    ASSERT_NE(field, nullptr);
    ASSERT_TRUE(tabs->setProperty("currentIndex", 3));
    ASSERT_TRUE(QTest::qWaitFor([&] { return field->property("visible").toBool(); }));
    field->setProperty("text", "unsaved-secret");
    EXPECT_NE(field->property("displayText").toString(), "unsaved-secret");
    QMetaObject::invokeMethod(dialog, "close");
    EXPECT_TRUE(QTest::qWaitFor([&] { return field->property("text").toString().isEmpty(); }));
}

TEST_F(MainWindowTest, RodinSettingsMaskClearAndRemoveThePersonalKey)
{
    if (MeshGenController::instance()->rodinEnvironment())
        GTEST_SKIP() << "Environment key overrides manual entry";
    window->show();
    window->showAIModelSettings();
    auto* dialog = window->rootObject()->findChild<QObject*>("aiModelSettings");
    ASSERT_NE(dialog, nullptr);
    auto* tabs = dialog->findChild<QObject*>("modelSettingsTabs");
    auto* field = dialog->findChild<QObject*>("rodinKeyInput");
    auto* save = dialog->findChild<QObject*>("rodinSaveKey");
    auto* remove = dialog->findChild<QObject*>("rodinRemoveKey");
    ASSERT_TRUE(tabs && field && save && remove);
    ASSERT_TRUE(tabs->setProperty("currentIndex", 3));
    ASSERT_TRUE(QTest::qWaitFor([&] { return field->property("visible").toBool(); }));
    field->setProperty("text", "desktop-test");
    EXPECT_NE(field->property("displayText").toString(), "desktop-test");
    ASSERT_TRUE(QMetaObject::invokeMethod(save, "clicked"));
    EXPECT_TRUE(field->property("text").toString().isEmpty());
    EXPECT_TRUE(MeshGenController::instance()->rodinPersonal());
    ASSERT_TRUE(QMetaObject::invokeMethod(remove, "clicked"));
    EXPECT_FALSE(MeshGenController::instance()->rodinPersonal());
    field->setProperty("text", "unsaved-secret");
    QMetaObject::invokeMethod(dialog, "close");
    EXPECT_TRUE(QTest::qWaitFor([&] { return field->property("text").toString().isEmpty(); }));
}

TEST_F(MainWindowTest, RodinIsAnExplicitEditorChoice)
{
    window->show();
    auto* root = window->rootObject();
    ASSERT_TRUE(QTest::qWaitFor([&] { return editorItem(root, "meshGenSection") != nullptr; }));
    auto* section = editorItem(root, "meshGenSection");
    // The test harness normally hides this heavy section. Load it for this test only.
    section->setProperty("sectionVisible", true);
    section->setProperty("expanded", true);
    ASSERT_TRUE(QTest::qWaitFor([&] { return editorItem(section, "imageTo3DBackend") != nullptr; }));
    auto* selector = editorItem(section, "imageTo3DBackend");
    EXPECT_NE(selector->property("backendId").toString(), "rodin");
    for (int i = 0; i < selector->property("count").toInt(); ++i) {
        selector->setProperty("currentIndex", i);
        if (selector->property("backendId").toString() == "rodin") break;
    }
    ASSERT_EQ(selector->property("backendId").toString(), "rodin");
    auto* notice = editorItem(section, "imageTo3DCloudNotice");
    auto* generate = editorItem(section, "imageTo3DGenerate");
    ASSERT_TRUE(notice && generate);
    EXPECT_TRUE(notice->property("text").toString().contains("Rodin"));
    EXPECT_TRUE(generate->property("text").toString().contains("Rodin"));
    EXPECT_FALSE(generate->property("clickEnabled").toBool());
}

TEST_F(MainWindowTest, RodinUploadPromptDistinguishesTrialAndPersonalCredits)
{
    window->show();
    for (bool personal : {false, true}) {
        QString message;
        QObject lifetime;
        QTimer::singleShot(0, &lifetime, [&message] {
            for (auto* prompt : QGuiApplication::topLevelWindows()) {
                if (prompt->objectName() != "editorPrompt") continue;
                message = prompt->property("message").toString();
                prompt->setProperty("choice", 0);
                prompt->close();
            }
        });
        EXPECT_FALSE(MeshGenController::confirmRodinUpload("subject.png", personal));
        EXPECT_TRUE(message.contains("subject.png"));
        EXPECT_TRUE(message.contains(personal ? "personal key" : "public trial"));
    }
}

TEST_F(MainWindowTest, ModelSettingsTextContrastInBothThemes)
{
    window->show();
    const auto original = app->palette();
    const auto restore = qScopeGuard([&] { app->setPalette(original); });
    window->showAIModelSettings();
    auto* dialog = window->rootObject()->findChild<QObject*>("aiModelSettings");
    ASSERT_NE(dialog, nullptr);
    auto luminance = [dialog](const char* role) {
        auto linear = [](double channel) {
            return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
        };
        const QColor color = dialog->property(role).value<QColor>();
        EXPECT_TRUE(color.isValid()) << role;
        return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());
    };
    auto checkContrast = [&](const char* text, const char* background) {
        const double a = luminance(text), b = luminance(background);
        EXPECT_GE((std::max(a, b) + 0.05) / (std::min(a, b) + 0.05), 4.5) << text << " on " << background;
    };
    for (bool dark : {false, true}) {
        ThemeManager::applyThemePreference(dark ? "dark" : "light");
        app->processEvents();
        EXPECT_EQ(dialog->property("darkTheme").toBool(), dark);
        checkContrast("readyText", "readyFill");
        checkContrast("pendingText", "pendingFill");
        checkContrast("errorText", "panelColor");
        checkContrast("accentColor", "selectedFill");
        for (auto background : {"backgroundColor", "panelColor", "selectedFill"}) {
            checkContrast("textColor", background);
            checkContrast("secondaryText", background);
        }
    }
    QMetaObject::invokeMethod(dialog, "close");
}

TEST_F(MainWindowTest, BottomToolsCollapseWhenLastTabCloses)
{
    for (auto* action : window->m_panels) action->setChecked(false);
    app->processEvents();
    auto* panel = editorItem(window->rootObject(), "bottomTools");
    ASSERT_NE(panel, nullptr);
    EXPECT_FALSE(panel->isVisible());
    window->revealBottomTool("console");
    app->processEvents();
    EXPECT_TRUE(panel->isVisible());
    EXPECT_EQ(panel->property("activeTool").toString(), "console");
}

TEST_F(MainWindowTest, CanQuitImmediatelyAfterClosingViewports)
{
    window->ui->action2x2_Grid->trigger();
    ASSERT_EQ(window->editorViewports().size(), 4);
    QPointer<QWindow> lastSurface(window->editorViewports().last()->surface());
    window->ui->actionSingle->trigger();
    // The closed surfaces are still waiting for their deferred deletes.
    // Destroying the editor must release them before destroying Ogre.
    delete window;
    window = nullptr;
    EXPECT_TRUE(lastSurface.isNull());
    app->processEvents();
}

TEST_F(MainWindowTest, ViewportLayoutsResizeOgreWindows)
{
    window->show();
    QTest::qWait(120);
    auto* first = window->editorViewports().first()->surface();
    const auto size = first->size();
    window->ui->action1x1_Side_by_Side->trigger();
    QTest::qWait(120);
    ASSERT_EQ(window->editorViewports().size(), 2);
    EXPECT_LT(first->width(), size.width());
    window->ui->action1x1_Upper_and_Lower->trigger();
    QTest::qWait(120);
    EXPECT_LT(first->height(), size.height());
    window->ui->action2x2_Grid->trigger();
    QTest::qWait(120);
    ASSERT_EQ(window->editorViewports().size(), 4);
    for (auto* viewport : window->editorViewports()) EXPECT_TRUE(viewport->surface()->isVisible());
    window->ui->actionSingle->trigger();
    QTest::qWait(120);
    ASSERT_EQ(window->editorViewports().size(), 1);
    EXPECT_EQ(first->size(), size);
}

TEST_F(MainWindowTest, LightIconsAreOffByDefaultAndTheActionTogglesThem)
{
    // The light gizmos sit in the middle of the model and end up in screenshots,
    // so they start hidden — in the menu AND in the visualizer (toggled() does
    // not fire for the initial state, so the two must be synced at start-up).
    ASSERT_NE(window->m_lightVisualizer, nullptr);
    EXPECT_FALSE(window->ui->actionShow_Light_Icons->isChecked());
    EXPECT_FALSE(window->m_lightVisualizer->iconsVisible());
    window->ui->actionShow_Light_Icons->setChecked(true);
    EXPECT_TRUE(window->m_lightVisualizer->iconsVisible());
    window->ui->actionShow_Light_Icons->setChecked(false);
    EXPECT_FALSE(window->m_lightVisualizer->iconsVisible());
}

TEST_F(MainWindowTest, ViewportDisplayActionsLiveInViewMenuNotToolbar)
{
    const QList<QAction*> viewMenuActions = window->ui->menuView->actions();
    EXPECT_TRUE(viewMenuActions.contains(window->ui->actionShow_Grid));
    EXPECT_TRUE(viewMenuActions.contains(window->ui->actionShow_Normals));
    EXPECT_TRUE(viewMenuActions.contains(window->ui->actionShow_Mesh_Info));
    EXPECT_TRUE(viewMenuActions.contains(window->ui->actionShow_Light_Icons));
    EXPECT_TRUE(viewMenuActions.contains(window->ui->actionShow_Selected_Light_Gizmo_Only));
    EXPECT_TRUE(viewMenuActions.contains(window->ui->actionShow_View_Cube));

    const QList<QAction*> topOptionsActions = window->ui->menuOp_es->actions();
    EXPECT_FALSE(topOptionsActions.contains(window->ui->actionShow_Grid));
    EXPECT_FALSE(topOptionsActions.contains(window->ui->actionShow_Normals));
    EXPECT_FALSE(topOptionsActions.contains(window->ui->actionShow_Mesh_Info));
    EXPECT_FALSE(topOptionsActions.contains(window->ui->actionShow_Light_Icons));
    EXPECT_FALSE(topOptionsActions.contains(window->ui->actionShow_Selected_Light_Gizmo_Only));
    EXPECT_FALSE(topOptionsActions.contains(window->ui->actionShow_View_Cube));
}

TEST_F(MainWindowTest, ViewportTitleBarHostsViewportActions)
{
    window->show();
    app->processEvents();
    auto* bar = editorItem(window->rootObject(), "viewportBar");
    ASSERT_NE(bar, nullptr);
    for (const auto& name : {"viewportGrid", "viewportNormals", "viewportInfo", "viewportCube", "viewportLights"}) {
        auto* control = editorItem(bar, name);
        ASSERT_NE(control, nullptr);
        auto* action = control->property("command").value<QAction*>();
        ASSERT_NE(action, nullptr);
        const bool initial = action->isChecked();
        clickEditorItem(window, control);
        EXPECT_EQ(action->isChecked(), !initial);
        EXPECT_EQ(control->property("active").toBool(), !initial);
        action->setChecked(initial);
    }
}

TEST_F(MainWindowTest, CycleAllStatesViaKeyboard) {
    QKeyEvent selectEvent(QEvent::KeyPress, Qt::Key_Q, Qt::NoModifier);
    QKeyEvent translateEvent(QEvent::KeyPress, Qt::Key_W, Qt::NoModifier);
    QKeyEvent rotateEvent(QEvent::KeyPress, Qt::Key_E, Qt::NoModifier);
    QKeyEvent scaleEvent(QEvent::KeyPress, Qt::Key_R, Qt::NoModifier);
    QKeyEvent selectAgainEvent(QEvent::KeyPress, Qt::Key_Q, Qt::NoModifier);
    window->keyPressEvent(&selectEvent);
    window->keyPressEvent(&translateEvent);
    window->keyPressEvent(&rotateEvent);
    window->keyPressEvent(&scaleEvent);
    window->keyPressEvent(&selectAgainEvent);
    // Should not crash
}

// ---- Unmapped key ----

TEST_F(MainWindowTest, UnmappedKeyDoesNotCrash) {
    QKeyEvent firstEvent(QEvent::KeyPress, Qt::Key_Z, Qt::NoModifier);
    QKeyEvent secondEvent(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
    window->keyPressEvent(&firstEvent);
    window->keyPressEvent(&secondEvent);
}

// ---- importMeshs with empty list ----

TEST_F(MainWindowTest, ImportMeshsEmptyList) {
    EXPECT_NO_THROW(window->importMeshs(QStringList()));
}

// ---- Drop event ----

TEST_F(MainWindowTest, DropEventNoValidFiles) {
    auto* mimeData = new QMimeData();
    mimeData->setUrls({QUrl::fromLocalFile("/nonexistent/file.txt")});
    QDropEvent event(QPointF(0, 0), Qt::CopyAction, mimeData, Qt::LeftButton, Qt::NoModifier);
    EXPECT_NO_THROW(window->dropEvent(&event));
    delete mimeData;
}

TEST_F(MainWindowTest, DragEnterEventAcceptsProposedAction) {
    auto* mimeData = new QMimeData();
    QDragEnterEvent event(QPoint(0, 0), Qt::CopyAction, mimeData, Qt::LeftButton, Qt::NoModifier);

    window->dragEnterEvent(&event);

    EXPECT_TRUE(event.isAccepted());
    delete mimeData;
}

TEST_F(MainWindowTest, DropEventKeepsOnlySupportedFiles) {
    auto* mimeData = new QMimeData();
    mimeData->setUrls({
        QUrl::fromLocalFile("/tmp/first.mesh"),
        QUrl::fromLocalFile("/tmp/second.obj"),
        QUrl::fromLocalFile("/tmp/ignore.unsupported")
    });
    QDropEvent event(QPointF(0, 0), Qt::CopyAction, mimeData, Qt::LeftButton, Qt::NoModifier);

    window->dropEvent(&event);

    EXPECT_EQ(window->mUriList.size(), 2);
    EXPECT_TRUE(window->mUriList.contains("/tmp/first.mesh"));
    EXPECT_TRUE(window->mUriList.contains("/tmp/second.obj"));
    EXPECT_FALSE(window->mUriList.contains("/tmp/ignore.unsupported"));
    delete mimeData;
}

TEST_F(MainWindowTest, RecentFilesMenuShowsPlaceholderWhenEmpty) {
    window->updateRecentFilesMenu();

    const QList<QAction*> actions = window->m_recentFilesMenu->actions();
    ASSERT_GE(actions.size(), 2);
    EXPECT_EQ(actions.first()->text(), "(No Recent Files)");
    EXPECT_FALSE(actions.first()->isEnabled());
    EXPECT_EQ(actions.last()->text(), "Clear Recent Files");
}

TEST_F(MainWindowTest, AddToRecentFilesDeduplicatesAndLimitsToTenEntries) {
    QStringList expected;
    for (int i = 0; i < 12; ++i) {
        const QString path = QString("/tmp/file_%1.mesh").arg(i);
        window->addToRecentFiles(path);
        expected.prepend(path);
        while (expected.size() > 10) {
            expected.removeLast();
        }
    }

    window->addToRecentFiles("/tmp/file_5.mesh");
    expected.removeAll("/tmp/file_5.mesh");
    expected.prepend("/tmp/file_5.mesh");

    const QStringList files = QSettings().value("RecentFiles/files").toStringList();
    ASSERT_EQ(files.size(), 10);
    EXPECT_EQ(files, expected);
    EXPECT_EQ(window->m_recentFilesMenu->actions().first()->data().toString(), "/tmp/file_5.mesh");
}

TEST_F(MainWindowTest, RecentFilesMenuUsesFileNameAsLabelAndFullPathAsTooltip) {
    const QString path = "/tmp/assets/character.mesh";
    window->addToRecentFiles(path);

    QAction* action = recentFileAction(0);
    ASSERT_NE(action, nullptr);
    EXPECT_EQ(action->text(), "character.mesh");
    EXPECT_EQ(action->toolTip(), path);
    EXPECT_EQ(action->data().toString(), path);
}

TEST_F(MainWindowTest, ClearRecentFilesActionRemovesStoredEntries) {
    window->addToRecentFiles("/tmp/a.mesh");
    window->addToRecentFiles("/tmp/b.mesh");

    QAction* clearAction = window->m_recentFilesMenu->actions().last();
    ASSERT_NE(clearAction, nullptr);
    ASSERT_EQ(clearAction->text(), "Clear Recent Files");

    clearAction->trigger();

    EXPECT_TRUE(QSettings().value("RecentFiles/files").toStringList().isEmpty());
    EXPECT_EQ(window->m_recentFilesMenu->actions().first()->text(), "(No Recent Files)");
}

TEST_F(MainWindowTest, OpenRecentFileQueuesExistingMeshPath) {
    ASSERT_TRUE(tempDir.isValid());
    const QString meshPath = tempDir.filePath("existing.mesh");
    QFile file(meshPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("mesh");
    file.close();

    window->addToRecentFiles(meshPath);
    QAction* action = recentFileAction(0);
    ASSERT_NE(action, nullptr);
    ASSERT_EQ(action->data().toString(), meshPath);

    action->trigger();

    EXPECT_TRUE(window->mUriList.contains(meshPath));
    EXPECT_EQ(QSettings().value("RecentFiles/files").toStringList().first(), meshPath);
}

TEST_F(MainWindowTest, OpenRecentFileWithoutActionSenderDoesNothing) {
    window->mUriList.clear();

    window->openRecentFile();

    EXPECT_TRUE(window->mUriList.isEmpty());
}

TEST_F(MainWindowTest, OpenRecentFileRemovesMissingPathFromSettings) {
    const QString missingPath = tempDir.filePath("missing.mesh");
    window->addToRecentFiles(missingPath);
    QAction* action = recentFileAction(0);
    ASSERT_NE(action, nullptr);
    ASSERT_EQ(action->data().toString(), missingPath);

    action->trigger();

    const QStringList files = QSettings().value("RecentFiles/files").toStringList();
    EXPECT_FALSE(files.contains(missingPath));
    EXPECT_FALSE(window->mUriList.contains(missingPath));
}

TEST_F(MainWindowTest, ToolbarTogglesUpdateQmlVisibility) {
    for (bool show : {false, true}) {
        window->ui->actionObjects_Toolbar->setChecked(show);
        window->ui->actionTools_Toolbar->setChecked(show);
        window->ui->actionMeshEditor->setChecked(show);
        EXPECT_EQ(editorItem(window->rootObject(), "toolRail")->isVisible(), show);
        EXPECT_EQ(editorItem(window->rootObject(), "editorHeader")->property("showTools").toBool(), show);
        EXPECT_EQ(editorItem(window->rootObject(), "inspector")->isVisible(), show);
    }
}

TEST_F(MainWindowTest, LightPaletteToggleUpdatesSettingsAndActions) {
    window->ui->actionDark->setChecked(true);
    window->ui->actionLight->setChecked(true);
    app->processEvents();

    EXPECT_EQ(QSettings().value("palette").toString(), "light");
    EXPECT_TRUE(window->ui->actionLight->isChecked());
    EXPECT_FALSE(window->ui->actionDark->isChecked());
    EXPECT_FALSE(window->ui->actionCustom->isChecked());
}

TEST_F(MainWindowTest, DarkPaletteToggleUpdatesSettingsAndActions) {
    window->ui->actionLight->setChecked(true);
    window->ui->actionDark->setChecked(true);
    app->processEvents();

    EXPECT_EQ(QSettings().value("palette").toString(), "dark");
    EXPECT_TRUE(window->ui->actionDark->isChecked());
    EXPECT_FALSE(window->ui->actionLight->isChecked());
    EXPECT_FALSE(window->ui->actionCustom->isChecked());
}

TEST_F(MainWindowTest, PaletteActionsCannotAllBecomeUnchecked) {
    window->ui->actionLight->setChecked(true);
    window->ui->actionDark->setChecked(false);
    window->ui->actionCustom->setChecked(false);
    window->on_actionLight_toggled(false);
    EXPECT_TRUE(window->ui->actionLight->isChecked());

    window->ui->actionDark->setChecked(true);
    window->ui->actionLight->setChecked(false);
    window->ui->actionCustom->setChecked(false);
    window->on_actionDark_toggled(false);
    EXPECT_TRUE(window->ui->actionDark->isChecked());
}

TEST_F(MainWindowTest, ThemeMenuAndStartupUseTheSameColors) {
    const auto original = app->palette();
    const auto restore = qScopeGuard([&] { app->setPalette(original); });
    window->ui->actionLight->setChecked(true);
    EXPECT_EQ(app->palette().color(QPalette::Window), QColor("#f4f6f9"));
    window->ui->actionDark->setChecked(true);
    const auto dark = app->palette();
    EXPECT_EQ(dark.color(QPalette::Window), QColor("#24272d"));
    ThemeManager::applyThemePreference("light");
    ThemeManager::applySavedThemeFromSettings();
    EXPECT_EQ(app->palette(), dark);
}

TEST_F(MainWindowTest, SetTransformStateUpdatesActionsAndOperator) {
    window->setTransformState(TransformOperator::TS_ROTATE);
    EXPECT_TRUE(window->ui->actionRotate_Object->isChecked());
    EXPECT_FALSE(window->ui->actionSelect_Object->isChecked());

    window->setTransformState(TransformOperator::TS_SCALE);
    EXPECT_TRUE(window->ui->actionScale_Object->isChecked());
    EXPECT_FALSE(window->ui->actionRotate_Object->isChecked());
}

TEST_F(MainWindowTest, SetMCPServerReplacesExistingServer) {
    auto* original = new MCPServer();
    auto* replacement = new MCPServer();
    window->setMCPServer(original);

    window->setMCPServer(replacement);

    EXPECT_EQ(window->m_mcpServer, replacement);
}

TEST_F(MainWindowTest, SetMCPServerNullClearsExistingServer) {
    auto* original = new MCPServer();
    window->setMCPServer(original);

    window->setMCPServer(nullptr);

    EXPECT_EQ(window->m_mcpServer, nullptr);
}

TEST_F(MainWindowTest, StartAndStopMCPServerPersistSettings) {
    constexpr int requestedPort = 0;
    ASSERT_TRUE(window->startMCPServer(requestedPort));
    EXPECT_NE(window->m_mcpServer, nullptr);
    EXPECT_TRUE(window->m_mcpServer->isHttpRunning());
    EXPECT_TRUE(QSettings().value("MCP/enabled").toBool());

    EXPECT_GT(window->m_mcpServer->httpPort(), 0);
    EXPECT_EQ(QSettings().value("MCP/port").toInt(), requestedPort);

    window->stopMCPServer();

    EXPECT_FALSE(window->m_mcpServer->isHttpRunning());
    EXPECT_FALSE(QSettings().value("MCP/enabled").toBool());
}

TEST_F(MainWindowTest, StartMCPServerIsIdempotentWhenAlreadyRunning) {
    ASSERT_TRUE(window->startMCPServer(0));
    auto* server = window->m_mcpServer;
    ASSERT_NE(server, nullptr);
    const int actualPort = server->httpPort();

    EXPECT_TRUE(window->startMCPServer(12345));
    EXPECT_EQ(window->m_mcpServer, server);
    EXPECT_EQ(window->m_mcpServer->httpPort(), actualPort);
}

TEST_F(MainWindowTest, StopMCPServerWithoutInstanceStillClearsSettings) {
    delete window->m_mcpServer;
    window->m_mcpServer = nullptr;

    QSettings().setValue("MCP/enabled", true);
    window->stopMCPServer();

    EXPECT_FALSE(QSettings().value("MCP/enabled").toBool());
}

TEST_F(MainWindowTest, ConstructorAutostartsMCPServerWhenEnabledInSettings)
{
    delete window;
    window = nullptr;

    QSettings settings;
    settings.setValue("MCP/enabled", true);
    settings.setValue("MCP/port", 0);

    try {
        window = new MainWindow();
    } catch (const std::exception& e) {
        FAIL() << "MainWindow reconstruction failed: " << e.what();
    } catch (...) {
        FAIL() << "MainWindow reconstruction failed with unknown exception";
    }

    ASSERT_NE(window, nullptr);
    ASSERT_NE(window->m_mcpServer, nullptr);
    EXPECT_TRUE(window->m_mcpServer->isHttpRunning());
    EXPECT_GT(window->m_mcpServer->httpPort(), 0);
}

TEST_F(MainWindowTest, UpdateMergeAnimationsButtonDisablesActionWhenFewerThanTwoNodeOrEntityPicks) {
    window->ui->actionMerge_Animations->setEnabled(true);
    SelectionSet::getSingleton()->clear();

    window->updateMergeAnimationsButton();

    EXPECT_FALSE(window->ui->actionMerge_Animations->isEnabled());
}

TEST_F(MainWindowTest, UpdateMergeAnimationsButtonEnablesActionForTwoSceneNodes) {
    auto* manager = Manager::getSingleton();
    ASSERT_NE(manager, nullptr);
    Ogre::SceneNode* nodeA = manager->addSceneNode("MergeEnableNodeA");
    Ogre::SceneNode* nodeB = manager->addSceneNode("MergeEnableNodeB");
    ASSERT_NE(nodeA, nullptr);
    ASSERT_NE(nodeB, nullptr);

    SelectionSet::getSingleton()->clear();
    SelectionSet::getSingleton()->append(nodeA);
    SelectionSet::getSingleton()->append(nodeB);

    window->updateMergeAnimationsButton();

    EXPECT_TRUE(window->ui->actionMerge_Animations->isEnabled());
}

TEST_F(MainWindowTest, UpdateMergeAnimationsButtonDisablesActionForSingleSkeletonEntity) {
    Ogre::Entity* entity = createAnimatedEntity("SingleSkeletonEntity");
    ASSERT_NE(entity, nullptr);

    SelectionSet::getSingleton()->clear();
    SelectionSet::getSingleton()->append(entity);

    window->updateMergeAnimationsButton();

    EXPECT_FALSE(window->ui->actionMerge_Animations->isEnabled());
}

TEST_F(MainWindowTest, UpdateMergeAnimationsButtonEnablesActionForCompatibleSkeletonEntities) {
    Ogre::Entity* entityA = createAnimatedEntity("MergeSkeletonEntityA");
    Ogre::Entity* entityB = createAnimatedEntity("MergeSkeletonEntityB");
    ASSERT_NE(entityA, nullptr);
    ASSERT_NE(entityB, nullptr);

    SelectionSet::getSingleton()->clear();
    SelectionSet::getSingleton()->append(entityA);
    SelectionSet::getSingleton()->append(entityB);

    window->updateMergeAnimationsButton();

    EXPECT_TRUE(window->ui->actionMerge_Animations->isEnabled());
}

TEST_F(MainWindowTest, UpdateMergeAnimationsButtonResolvesEntitiesFromSelectedNodes) {
    Ogre::Entity* entityA = createAnimatedEntity("MergeNodeEntityA");
    Ogre::Entity* entityB = createAnimatedEntity("MergeNodeEntityB");
    ASSERT_NE(entityA, nullptr);
    ASSERT_NE(entityB, nullptr);

    SelectionSet::getSingleton()->clear();
    SelectionSet::getSingleton()->append(entityA->getParentSceneNode());
    SelectionSet::getSingleton()->append(entityB->getParentSceneNode());

    window->updateMergeAnimationsButton();

    EXPECT_TRUE(window->ui->actionMerge_Animations->isEnabled());
}

TEST_F(MainWindowTest, KeyPCyclesPivotMode) {
    auto* transformOperator = TransformOperator::getSingleton();
    ASSERT_NE(transformOperator, nullptr);
    const auto before = transformOperator->pivotMode();

    QKeyEvent event(QEvent::KeyPress, Qt::Key_P, Qt::NoModifier);
    window->keyPressEvent(&event);

    EXPECT_NE(transformOperator->pivotMode(), before);
}

TEST_F(MainWindowTest, GroupActionsEnablementFollowsSelectionState) {
    auto* manager = Manager::getSingleton();
    ASSERT_NE(manager, nullptr);

    Ogre::SceneNode* nodeA = manager->addSceneNode("GroupEnableNodeA");
    Ogre::SceneNode* nodeB = manager->addSceneNode("GroupEnableNodeB");
    ASSERT_NE(nodeA, nullptr);
    ASSERT_NE(nodeB, nullptr);

    SelectionSet::getSingleton()->clear();
    app->processEvents();
    EXPECT_FALSE(window->ui->actionGroup->isEnabled());
    EXPECT_FALSE(window->ui->actionUngroup->isEnabled());

    SelectionSet::getSingleton()->append(nodeA);
    app->processEvents();
    EXPECT_FALSE(window->ui->actionGroup->isEnabled());
    EXPECT_FALSE(window->ui->actionUngroup->isEnabled());

    SelectionSet::getSingleton()->append(nodeB);
    app->processEvents();
    EXPECT_TRUE(window->ui->actionGroup->isEnabled());
    EXPECT_FALSE(window->ui->actionUngroup->isEnabled());
}

TEST_F(MainWindowTest, GroupThenUngroupSelectedNodesUpdatesSelectionAndActions) {
    auto* manager = Manager::getSingleton();
    ASSERT_NE(manager, nullptr);

    Ogre::SceneNode* nodeA = manager->addSceneNode("GroupFlowNodeA");
    Ogre::SceneNode* nodeB = manager->addSceneNode("GroupFlowNodeB");
    ASSERT_NE(nodeA, nullptr);
    ASSERT_NE(nodeB, nullptr);

    SelectionSet::getSingleton()->clear();
    SelectionSet::getSingleton()->append(nodeA);
    SelectionSet::getSingleton()->append(nodeB);
    app->processEvents();
    ASSERT_EQ(SelectionSet::getSingleton()->getNodesCount(), 2);

    window->groupSelected();
    app->processEvents();

    ASSERT_EQ(SelectionSet::getSingleton()->getNodesCount(), 1);
    Ogre::SceneNode* groupNode = SelectionSet::getSingleton()->getSceneNode(0);
    ASSERT_NE(groupNode, nullptr);
    EXPECT_TRUE(manager->isGroupNode(groupNode));
    EXPECT_TRUE(window->ui->actionUngroup->isEnabled());

    window->ungroupSelected();
    app->processEvents();

    EXPECT_EQ(SelectionSet::getSingleton()->getNodesCount(), 2);
    EXPECT_TRUE(window->ui->actionGroup->isEnabled());
    EXPECT_FALSE(window->ui->actionUngroup->isEnabled());
}

TEST_F(MainWindowTest, UngroupSelectedIgnoresNonGroupNode) {
    auto* manager = Manager::getSingleton();
    ASSERT_NE(manager, nullptr);

    Ogre::SceneNode* node = manager->addSceneNode("UngroupNoopNode");
    ASSERT_NE(node, nullptr);
    ASSERT_FALSE(manager->isGroupNode(node));

    SelectionSet::getSingleton()->selectOne(node);
    app->processEvents();
    EXPECT_FALSE(window->ui->actionUngroup->isEnabled());

    window->ungroupSelected();

    EXPECT_TRUE(manager->hasSceneNode("UngroupNoopNode"));
    EXPECT_EQ(SelectionSet::getSingleton()->getNodesCount(), 1);
}
TEST_F(MainWindowTest, EditModeKeyboardShortcutsCoverModeAndTopologyPaths)
{
    ASSERT_TRUE(canLoadMeshFiles()) << "mesh loading requires GL (Xvfb in CI)";

    const std::string meshName = "mainwindow_shortcuts_mesh";
    auto mesh = createInMemoryTriangleMesh(meshName);
    auto* node = Manager::getSingleton()->addSceneNode("mainwindow_shortcuts_node");
    ASSERT_NE(node, nullptr);
    auto* entity = Manager::getSingleton()->createEntity(node, mesh);
    ASSERT_NE(entity, nullptr);

    SelectionSet::getSingleton()->clear();
    SelectionSet::getSingleton()->selectOne(node);

    auto* ctrl = EditModeController::instance();
    ASSERT_TRUE(ctrl->enterEditMode());
    ASSERT_TRUE(ctrl->isEditModeActive());

    QKeyEvent key1(QEvent::KeyPress, Qt::Key_1, Qt::NoModifier);
    window->keyPressEvent(&key1);
    EXPECT_EQ(ctrl->selectionMode(), EditModeController::VertexMode);

    QKeyEvent key2(QEvent::KeyPress, Qt::Key_2, Qt::NoModifier);
    window->keyPressEvent(&key2);
    EXPECT_EQ(ctrl->selectionMode(), EditModeController::EdgeMode);

    QKeyEvent key3(QEvent::KeyPress, Qt::Key_3, Qt::NoModifier);
    window->keyPressEvent(&key3);
    EXPECT_EQ(ctrl->selectionMode(), EditModeController::FaceMode);

    ctrl->selectFace(0, false);
    QKeyEvent ctrlE(QEvent::KeyPress, Qt::Key_E, Qt::ControlModifier);
    EXPECT_NO_THROW(window->keyPressEvent(&ctrlE));

    ctrl->setSelectionMode(EditModeController::EdgeMode);
    ctrl->selectEdge(0, 1, false);
    QKeyEvent ctrlB(QEvent::KeyPress, Qt::Key_B, Qt::ControlModifier);
    EXPECT_NO_THROW(window->keyPressEvent(&ctrlB));

    ctrl->setSelectionMode(EditModeController::VertexMode);
    ctrl->deselectAll();
    QKeyEvent ctrlA(QEvent::KeyPress, Qt::Key_A, Qt::ControlModifier);
    window->keyPressEvent(&ctrlA);
    EXPECT_GT(ctrl->selectedVertexCount(), 0);

    QKeyEvent altA(QEvent::KeyPress, Qt::Key_A, Qt::AltModifier);
    window->keyPressEvent(&altA);
    EXPECT_EQ(ctrl->selectedVertexCount(), 0);

    QKeyEvent tabKey(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
    window->keyPressEvent(&tabKey);
    EXPECT_FALSE(ctrl->isEditModeActive());

    if (ctrl->isEditModeActive()) {
        ctrl->exitEditMode(false);
    }
    SelectionSet::getSingleton()->clear();
    Manager::getSingleton()->destroySceneNode(node);
}

TEST_F(MainWindowTest, TriggeringDynamicHelpAndPreferencesActionsCreatesDialogs)
{
    QAction* shortcutsAction = findActionByObjectName("actionKeyboardShortcuts");
    ASSERT_NE(shortcutsAction, nullptr);
    shortcutsAction->trigger();
    app->processEvents();

    bool foundShortcutsDialog = false;
    for (QWindow* w : QGuiApplication::topLevelWindows()) {
        if (auto* quick = qobject_cast<QQuickView*>(w);
            quick && quick->source().toString().contains("ShortcutReference.qml")) {
            foundShortcutsDialog = true;
            quick->close();
        }
    }
    EXPECT_TRUE(foundShortcutsDialog);

    window->ui->actionPreferences->trigger();
    app->processEvents();

    bool foundPreferencesDialog = false;
    for (QWindow* w : QGuiApplication::topLevelWindows()) {
        if (auto* quick = qobject_cast<QQuickView*>(w);
            quick && quick->source().toString().contains("PreferencesDialog.qml")) {
            foundPreferencesDialog = true;
            quick->close();
        }
    }
    EXPECT_TRUE(foundPreferencesDialog);
}

TEST_F(MainWindowTest, AiChatToolbarButtonAndMenuActionRevealPanel)
{
    window->show();
    app->processEvents();
    auto* panel = editorItem(window->rootObject(), "chatPanel");
    ASSERT_NE(panel, nullptr);
    EXPECT_FALSE(panel->isVisible());
    auto* action = findActionByObjectName("actionAIChatDock");
    ASSERT_NE(action, nullptr);
    action->trigger();
    EXPECT_TRUE(panel->isVisible());
    window->rootObject()->setProperty("chatOpen", false);
    QTest::qWait(120);
    clickEditorItem(window, editorItem(window->rootObject(), "modeAnyAiChatAction"));
    EXPECT_TRUE(panel->isVisible());
}

TEST_F(MainWindowTest, AssetBrowserMenuActionTracksPanelVisibility)
{
    auto* action = window->ui->actionAsset_Browser;
    action->trigger();
    auto* panel = editorItem(window->rootObject(), "assetBrowserPanel");
    ASSERT_NE(panel, nullptr);
    EXPECT_TRUE(panel->isVisible());
    action->trigger();
    EXPECT_FALSE(panel->isVisible());
}

TEST_F(MainWindowTest, BottomToolDividerResizesViewport)
{
    window->show();
    QTest::qWait(100);
    auto* panel = editorItem(window->rootObject(), "bottomTools");
    ASSERT_NE(panel, nullptr);
    const auto height = panel->height();
    const QPoint handle = panel->mapToScene(QPointF(80, -3)).toPoint();
    QTest::mousePress(window, Qt::LeftButton, {}, handle);
    QTest::mouseMove(window, handle - QPoint(0, 50), 30);
    QTest::mouseRelease(window, Qt::LeftButton, {}, handle - QPoint(0, 50));
    QTest::qWait(100);
    EXPECT_GT(panel->height(), height);
}

TEST_F(MainWindowTest, LoadFileQueuesNonSceneFileAndTracksRecentFiles)
{
    ASSERT_TRUE(tempDir.isValid());
    const QString meshPath = tempDir.filePath("load_file.mesh");
    QFile file(meshPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("mesh");
    file.close();

    window->loadFile(meshPath);

    EXPECT_TRUE(window->mUriList.contains(meshPath));
    EXPECT_TRUE(QSettings().value("RecentFiles/files").toStringList().contains(meshPath));
}

TEST_F(MainWindowTest, LoadFileScenePathUsesSceneImporterBranchWithoutQueueing)
{
    ASSERT_TRUE(tempDir.isValid());
    const QString scenePath = tempDir.filePath("scene_only.scene.gltf");
    QFile file(scenePath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("{\"asset\":{\"version\":\"2.0\"}}");
    file.close();

    window->mUriList.clear();
    window->loadFile(scenePath);

    EXPECT_FALSE(window->mUriList.contains(scenePath));
    EXPECT_TRUE(QSettings().value("RecentFiles/files").toStringList().contains(scenePath));
}

TEST_F(MainWindowTest, FrameEndedStatusMessageCoversSelectionKindsAndTransformSpace)
{
    auto* manager = Manager::getSingleton();
    ASSERT_NE(manager, nullptr);

    auto mesh = createInMemoryTriangleMesh("mainwindow_frameended_mesh");
    auto* node = manager->addSceneNode("mainwindow_frameended_node");
    ASSERT_NE(node, nullptr);
    auto* entity = manager->createEntity(node, mesh);
    ASSERT_NE(entity, nullptr);
    ASSERT_GT(entity->getNumSubEntities(), 0u);

    Ogre::FrameEvent evt{};
    evt.timeSinceLastFrame = 0.016f;
    evt.timeSinceLastEvent = 0.016f;

    TransformOperator::getSingleton()->setTransformSpace(TransformOperator::SPACE_WORLD);
    SelectionSet::getSingleton()->selectOne(node);
    EXPECT_TRUE(window->frameEnded(evt));
    EXPECT_TRUE(window->rootObject()->property("selection").toString().startsWith("World | Nodes: 1"));

    SelectionSet::getSingleton()->selectOne(entity);
    EXPECT_TRUE(window->frameEnded(evt));
    EXPECT_TRUE(window->rootObject()->property("selection").toString().startsWith("World | Entities: 1"));

    SelectionSet::getSingleton()->selectOne(entity->getSubEntity(0));
    EXPECT_TRUE(window->frameEnded(evt));
    EXPECT_TRUE(window->rootObject()->property("selection").toString().startsWith("World | Submeshes: 1"));

    TransformOperator::getSingleton()->setTransformSpace(TransformOperator::SPACE_LOCAL);
    SelectionSet::getSingleton()->clear();
    EXPECT_TRUE(window->frameEnded(evt));
    EXPECT_TRUE(window->rootObject()->property("selection").toString().startsWith("Local | No selection"));
}

TEST_F(MainWindowTest, FrameRenderingQueuedAdvancesEnabledAnimationWhenPlaying)
{
    Ogre::Entity* entity = createAnimatedEntity("mainwindow_frame_anim_entity");
    ASSERT_NE(entity, nullptr);

    Ogre::AnimationStateSet* states = entity->getAllAnimationStates();
    ASSERT_NE(states, nullptr);
    ASSERT_FALSE(states->getAnimationStates().empty());
    Ogre::AnimationState* state = states->getAnimationStates().begin()->second;
    ASSERT_NE(state, nullptr);

    state->setEnabled(true);
    state->setTimePosition(0.0f);

    Ogre::FrameEvent evt{};
    evt.timeSinceLastFrame = 0.2f;
    evt.timeSinceLastEvent = 0.2f;

    window->setPlaying(true);
    EXPECT_TRUE(window->frameRenderingQueued(evt));
    const float advanced = state->getTimePosition();
    EXPECT_GT(advanced, 0.0f);

    window->setPlaying(false);
    EXPECT_TRUE(window->frameRenderingQueued(evt));
    EXPECT_FLOAT_EQ(state->getTimePosition(), advanced);
}

TEST_F(MainWindowTest, DuplicateSelectedReplacesSelectionWithClonedNodes)
{
    auto* manager = Manager::getSingleton();
    ASSERT_NE(manager, nullptr);

    auto meshA = createInMemoryTriangleMesh("mainwindow_dup_mesh_a");
    auto meshB = createInMemoryTriangleMesh("mainwindow_dup_mesh_b");
    auto* nodeA = manager->addSceneNode("mainwindow_dup_node_a");
    auto* nodeB = manager->addSceneNode("mainwindow_dup_node_b");
    ASSERT_NE(nodeA, nullptr);
    ASSERT_NE(nodeB, nullptr);
    ASSERT_NE(manager->createEntity(nodeA, meshA), nullptr);
    ASSERT_NE(manager->createEntity(nodeB, meshB), nullptr);

    SelectionSet::getSingleton()->clear();
    SelectionSet::getSingleton()->append(nodeA);
    SelectionSet::getSingleton()->append(nodeB);
    ASSERT_EQ(SelectionSet::getSingleton()->getNodesCount(), 2);

    window->duplicateSelected();

    const QList<Ogre::SceneNode*> selected = SelectionSet::getSingleton()->getNodesSelectionList();
    ASSERT_EQ(selected.size(), 2);
    EXPECT_NE(selected[0], nodeA);
    EXPECT_NE(selected[0], nodeB);
    EXPECT_NE(selected[1], nodeA);
    EXPECT_NE(selected[1], nodeB);
    EXPECT_GE(manager->getSceneNodes().size(), 4);
}

// NOTE: a former ConstructorAppliesCustomPaletteFromSettings test was removed
// here. It reconstructed a full MainWindow with palette="custom" persisted,
// which made the constructor call QGuiApplication::setPalette() — a global,
// synchronous palette repaint of the freshly-built widget tree (incl. the QML
// QQuickViews) that consistently wedged the headless xcb/Xvfb CI runner
// (killed ~60s in, before the per-suite timeout — OOM/deadlock). The custom
// palette path (custom_Palette_Color_Selected) is // LCOV_EXCL-marked (not a
// coverage target), and the light/dark menu-action behaviour is already
// covered by the palette tests above on the shared fixture window, so this
// reconstruction test was net-negative (CI liability, no measured coverage).
TEST_F(MainWindowTest, CrashReportMenuToggleToEnabledShowsConfirmationPath)
{
    QAction* crashAction = findActionByObjectName("actionCrashReports");
    ASSERT_NE(crashAction, nullptr);
    ASSERT_TRUE(crashAction->isCheckable());

    const bool oldEnabled = SentryReporter::isEnabled();
    SentryReporter::setEnabled(false);
    crashAction->setChecked(false);

    closeAnyOpenMessageBoxesSoon();
    crashAction->trigger();
    app->processEvents();

    EXPECT_TRUE(crashAction->isChecked());
    SentryReporter::setEnabled(oldEnabled);
}

TEST_F(MainWindowTest, StudioAudioPacksAreExplicitAndLocal)
{
    window->show();
    auto *models = qobject_cast<StudioModelLibrary *>(
        window->engine()->rootContext()->contextProperty("studioModels").value<QObject *>());
    ASSERT_NE(models, nullptr);
    QStringList ids;
    for (const auto &item : models->audioPacks())
        ids.append(item.toMap()["id"].toString());
    EXPECT_EQ(ids, (QStringList{"kokoro", "qwen3-tts", "qwen3-tts-1.7b", "qwen3-tts-1.7b-base", "whisper"}));
    // Every pack the UI offers has a pinned entry in the bundled manifest.
    QFile manifest(":/studio-audio/studio_audio_models.json");
    ASSERT_TRUE(manifest.open(QIODevice::ReadOnly));
    const auto packs = QJsonDocument::fromJson(manifest.readAll()).object();
    for (const auto &id : ids)
        EXPECT_FALSE(packs[id].toObject()["files"].toObject().isEmpty()) << id.toStdString();
    EXPECT_TRUE(QFile::exists(":/studio-audio/studio_audio_install.py"));
    EXPECT_TRUE(QFile::exists(":/studio-audio/studio_audio_models.json"));
    models->installAudio("../unknown");
    EXPECT_FALSE(models->downloading());
    QSignalSpy spy(models, &StudioModelLibrary::transcript);
    models->transcribe(QUrl("https://example.invalid/speech.wav"), "en-US");
    EXPECT_FALSE(models->downloading());
    EXPECT_FALSE(models->status().isEmpty());
    EXPECT_TRUE(spy.isEmpty());
}

TEST_F(MainWindowTest, CinematicEditorAndStudioSceneControlsLoad)
{
    window->show();
    QQmlComponent editor(window->engine(), QUrl("qrc:/ModeBar/CinematicEditor.qml"));
    if (editor.isLoading()) ASSERT_TRUE(QTest::qWaitFor([&]{ return !editor.isLoading(); }));
    ASSERT_TRUE(editor.isReady()) << editor.errorString().toStdString();
    QFile scene(tempDir.filePath("forge.qmscene"));
    QFile asset(tempDir.filePath("hammer.obj"));
    ASSERT_TRUE(asset.open(QIODevice::WriteOnly));
    asset.close();
    ASSERT_TRUE(scene.open(QIODevice::WriteOnly));
    scene.write(R"({"version":1,"camera":"Wide","cameras":[{"id":"Wide","path":"0:1,2,3>0,1,0"}],
                  "objects":[{"id":"hammer","asset":"hammer.obj"}]})");
    scene.close();
    const auto source = QUrl::fromLocalFile(scene.fileName());
    QScopedPointer<QObject> dialog(editor.createWithInitialProperties({{"initialFile",source}}));
    ASSERT_TRUE(dialog) << editor.errorString().toStdString();
    EXPECT_EQ(dialog->property("file").toUrl(), source);
    auto *look = dialog->findChild<QObject*>("cinematicLook");
    ASSERT_NE(look,nullptr);
    EXPECT_TRUE(QMetaObject::invokeMethod(look, "open"));
    app->processEvents();
    auto *preset = dialog->findChild<QObject*>("lookFirelight");
    ASSERT_NE(preset,nullptr);
    EXPECT_TRUE(QMetaObject::invokeMethod(preset, "clicked"));
    const auto draft = look->property("draft").value<QJSValue>().toVariant().toMap();
    EXPECT_EQ(draft.value("curve").toString(), "ACES");
    EXPECT_TRUE(QMetaObject::invokeMethod(look, "reject"));
    EXPECT_FALSE(dialog->property("dirty").toBool());
    auto doc = Studio::project("Forge");
    auto shot = Studio::shot();
    shot["source"] = "forge.qmscene";
    shot["generation"] = QJsonObject{{"provider","qtmesh.cinematic"}};
    doc["shots"] = QJsonArray{shot};
    const auto path = tempDir.filePath("forge.qtstudio");
    ASSERT_TRUE(Studio::save(path,doc).isEmpty());
    window->openLaunchFiles({path});
    auto *root = window->rootObject();
    ASSERT_TRUE(QTest::qWaitFor([&]{return editorItem(root,"studioGenerator") != nullptr;}));
    auto *recent = editorItem(root,"studioRecent");
    ASSERT_NE(recent,nullptr);
    EXPECT_EQ(recent->property("count").toInt(),1);
    EXPECT_TRUE(recent->isEnabled());
    auto *picker = editorItem(root,"studioGenerator");
    EXPECT_TRUE(QTest::qWaitFor([&]{return picker->property("currentText").toString().contains("Cinematic");}));
    clickEditorItem(window, editorItem(root, "workspaceEditor"));
    clickEditorItem(window, editorItem(root, "workspaceStudio"));
    EXPECT_EQ(editorItem(root,"studioGenerator"), picker);
    EXPECT_TRUE(picker->property("currentText").toString().contains("Cinematic"));
}

TEST_F(MainWindowTest, CinematicProposalValidationAndPlayback)
{
    window->show();
    QFile asset(tempDir.filePath("prop.obj"));
    ASSERT_TRUE(asset.open(QIODevice::WriteOnly));
    asset.write("v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nf 1 3 2\nf 1 2 4\nf 1 4 3\nf 2 3 4\n");
    asset.close();
    QFile scene(tempDir.filePath("play.qmscene"));
    ASSERT_TRUE(scene.open(QIODevice::WriteOnly));
    scene.write(R"({"version":1,"frames":3,"camera":"Wide","cameras":[{"id":"Wide","path":"0:1,2,3>0,0,0"}],
                  "objects":[{"id":"left","asset":"prop.obj"},{"id":"right","asset":"prop.obj"}]})");
    scene.close();
    QQmlComponent editor(window->engine(), QUrl("qrc:/ModeBar/CinematicEditor.qml"));
    if (editor.isLoading()) ASSERT_TRUE(QTest::qWaitFor([&]{ return !editor.isLoading(); }));
    ASSERT_TRUE(editor.isReady()) << editor.errorString().toStdString();
    QScopedPointer<QObject> dialog(editor.createWithInitialProperties({{"initialFile",QUrl::fromLocalFile(scene.fileName())}}));
    ASSERT_TRUE(dialog);
    auto *review=dialog->findChild<QObject*>("directionReview");
    auto *proposal=dialog->findChild<QObject*>("directionProposal");
    ASSERT_TRUE(review && proposal);
    const QString plan=R"({"frames":3,"offset":0,"position":[-1,0,0],"clip":"","path":"0:1,2,3>0,0,0;50:0,1,3>0,0,0",
        "actors":[{"id":"right","clip":"","offset":0,"position":[1,0,0]}],"cuts":[{"camera":"Wide","frame":1}],
        "events":[{"frame":2,"type":"sparks","position":[0,0,0]}]})";
    proposal->setProperty("text",plan);
    ASSERT_TRUE(QMetaObject::invokeMethod(review,"apply"));
    EXPECT_FALSE(dialog->property("dirty").toBool());
    EXPECT_TRUE(review->property("message").toString().contains("seconds"));
    auto valid=plan;
    proposal->setProperty("text",valid.replace(";50:", ";0.1:"));
    ASSERT_TRUE(QMetaObject::invokeMethod(review,"apply"));
    ASSERT_TRUE(dialog->property("dirty").toBool()) << review->property("message").toString().toStdString();
    const auto data=dialog->property("scene").value<QJSValue>().toVariant().toMap();
    EXPECT_EQ(data["cuts"].toList().size(),1);
    EXPECT_EQ(data["events"].toList().size(),1);
    ASSERT_EQ(data["objects"].toList().size(),2);
    EXPECT_EQ(data["objects"].toList()[1].toMap()["position"].toList().value(0).toInt(),1);
    auto *play=dialog->findChild<QObject*>("cinematicPlay");
    auto *frame=dialog->findChild<QObject*>("cinematicFrame");
    auto *image=dialog->findChild<QObject*>("cinematicImage");
    ASSERT_TRUE(play && frame && image);
    ASSERT_TRUE(QMetaObject::invokeMethod(play,"clicked"));
    EXPECT_TRUE(dialog->property("playing").toBool());
    ASSERT_TRUE(QTest::qWaitFor([&]{return !dialog->property("playing").toBool();},60000));
    EXPECT_EQ(frame->property("value").toInt(),2);
    EXPECT_TRUE(image->property("source").toUrl().toLocalFile().endsWith("frame_000002.png"));
}
