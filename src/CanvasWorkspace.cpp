#include "AnimationControlController.h"
#include "CanvasPlanner.h"
#include "CanvasWorkflow.h"
#include "ImageTo3D/MeshGenPredictor.h"
#include "ImageTo3D/Trellis2Predictor.h"
#include "MeshImporterExporter.h"
#include "MeshInfoOverlay.h"
#include "SelectionSet.h"
#include "mainwindow.h"
#include "ui_mainwindow.h"
#include <OgreEntity.h>
#include <QActionGroup>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QDirIterator>
#include <QDockWidget>
#include <QFileDialog>
#include <QImageReader>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWidget>
#include <QSaveFile>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>

// Keep the graph, planner conversation and QML view alive between visits.
class CanvasWorkspace final : public QQuickWidget {
  public:
    using QQuickWidget::QQuickWidget;
    CanvasPlannerSession plannerSession;
    QToolBar *controls = nullptr;
    QList<QPointer<QWidget>> editorWidgets;
    QList<QPointer<QDockWidget>> activeTabs;
    QList<QPointer<QAction>> editorMenus;
};

void MainWindow::createWorkspaceSwitch() {
    auto *menu = menuBar()->addMenu(tr("Workspace"));
    auto *group = new QActionGroup(menu);
    m_editorAction = menu->addAction(tr("Editor"));
    m_canvasAction = menu->addAction(tr("Canvas"));
    m_editorAction->setToolTip(tr("Edit the 3D scene"));
    m_canvasAction->setToolTip(tr("Build and run node workflows"));

    m_workspaceBar = new QToolBar(tr("Workspace"), this);
    m_workspaceBar->setObjectName("workspaceToolbar");
    m_workspaceBar->setMovable(false);
    m_workspaceBar->setFloatable(false);
    m_workspaceBar->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_workspaceBar->setStyleSheet(QStringLiteral(
        "QToolButton { padding: 5px 12px; border: 1px solid palette(mid);"
        " border-radius: 4px; background: palette(button); color: palette(button-text); }"
        "QToolButton:hover { border-color: palette(highlight); }"
        "QToolButton:checked { background: palette(highlight); color: palette(highlighted-text);"
        " border-color: palette(highlight); }"));
    // The last toolbar fills the remaining row in both workspaces.
    auto *spacer = new QWidget(m_workspaceBar);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_workspaceBar->addWidget(spacer);
    m_workspaceBar->addSeparator();
    for (auto *action : {m_editorAction, m_canvasAction}) {
        action->setCheckable(true);
        group->addAction(action);
        m_workspaceBar->addAction(action);
    }
    m_editorAction->setChecked(true);
    m_workspaceBar->setMinimumWidth(m_workspaceBar->sizeHint().width());
    addToolBar(Qt::TopToolBarArea, m_workspaceBar);
    connect(group, &QActionGroup::triggered, this, [this](QAction *action) {
        setCanvasMode(action == m_canvasAction);
    });
}

bool MainWindow::inCanvasMode() const {
    return m_canvas && !m_canvas->isHidden();
}

void MainWindow::setCanvasMode(bool active) {
    if (active == inCanvasMode())
        return;
    if (!m_canvas) {
        m_canvas = createCanvasWorkspace();
        if (!m_canvas) {
            m_editorAction->setChecked(true);
            QMessageBox::warning(this, tr("Canvas"), tr("The Canvas workspace could not be loaded."));
            return;
        }
        setCentralWidget(m_canvas);
    }

    (active ? m_canvasAction : m_editorAction)->setChecked(true);
    if (active) {
        // Viewports are docks too. Record visibility before hiding anything,
        // since hiding a tab can activate another dock in the same group.
        m_canvas->controls->setMinimumHeight(m_workspaceBar->height());
        for (auto *dock : findChildren<QDockWidget *>(Qt::FindDirectChildrenOnly)) {
            if (dock->isHidden())
                continue;
            m_canvas->editorWidgets.append(dock);
            if (dock->geometry().intersects(rect()) && !tabifiedDockWidgets(dock).isEmpty())
                m_canvas->activeTabs.append(dock);
        }
        for (auto *bar : findChildren<QToolBar *>(Qt::FindDirectChildrenOnly)) {
            if (bar != m_workspaceBar && bar != m_canvas->controls && !bar->isHidden())
                m_canvas->editorWidgets.append(bar);
        }
        if (!statusBar()->isHidden())
            m_canvas->editorWidgets.append(statusBar());
        for (auto &widget : m_canvas->editorWidgets)
            widget->hide();
        for (auto *action : menuBar()->actions()) {
            if (action->isVisible() && action->menu() != ui->menuHelp &&
                action->menu() != m_editorAction->parent()) {
                m_canvas->editorMenus.append(action);
                action->setVisible(false);
            }
        }
        m_canvas->controls->show();
        m_canvas->show();
        m_canvas->raise();
        m_canvas->setFocus();
    } else {
        m_canvas->controls->hide();
        for (auto &action : m_canvas->editorMenus)
            if (action)
                action->setVisible(true);
        m_canvas->editorMenus.clear();
        for (auto &widget : m_canvas->editorWidgets)
            if (widget)
                widget->show();
        m_canvas->editorWidgets.clear();
        m_canvas->hide();
        for (auto &dock : m_canvas->activeTabs)
            if (dock)
                dock->raise();
        m_canvas->activeTabs.clear();
        m_meshInfoOverlay->refresh();
        setFocus();
    }
    update();
}

CanvasWorkspace *MainWindow::createCanvasWorkspace() {
    auto *canvas = new CanvasWorkspace(this);
    canvas->hide();
    auto *workflow = new CanvasWorkflow(
        canvas, {}, MeshGenPredictor::isAvailable() || Trellis2Predictor::runtimeAvailable());
    canvas->setResizeMode(QQuickWidget::SizeRootObjectToView);
    canvas->rootContext()->setContextProperty("workflow", workflow);
    auto *controls = new QToolBar(tr("Workflow"), this);
    controls->setObjectName("workflowToolbar");
    controls->setMovable(false);
    controls->setFloatable(false);
    controls->hide();
    canvas->controls = controls;
    controls->addAction(tr("Assets"), canvas, [=] {
        QDialog dialog(canvas);
        dialog.setWindowTitle(tr("Workflow assets"));
        dialog.resize(580, 420);
        QVBoxLayout layout(&dialog);
        QListWidget assets;
        assets.setIconSize(QSize(40, 40));
        layout.addWidget(&assets);
        const auto setThumbnail = [](QListWidgetItem *item, const QString &path) {
            if (!path.isEmpty()) {
                item->setIcon(QIcon(path));
                item->setData(Qt::UserRole + 1, QUrl::fromLocalFile(path));
            }
        };
        for (auto v : workflow->nodes()) {
            const auto n = v.toMap();
            const auto artifact = workflow->artifact(n["id"].toString());
            for (const auto &entry : n["revisions"].toList()) {
                const QFileInfo revision(entry.toString());
                if (!revision.isFile())
                    continue;
                auto *old = new QListWidgetItem(
                    n["op"].toString() + tr(" · previous · ") + revision.dir().dirName(), &assets);
                old->setData(Qt::UserRole, revision.absoluteFilePath());
                const auto rendered = revision.dir().filePath("preview.png");
                setThumbnail(old, QFileInfo::exists(rendered) ? rendered :
                                      QImageReader(revision.absoluteFilePath()).canRead()
                                          ? revision.absoluteFilePath() : QString());
            }
            if (!QFileInfo(artifact["path"].toString()).isFile())
                continue;
            auto *item =
                new QListWidgetItem(n["op"].toString() + "   ·   " + artifact["type"].toString() +
                                        "   ·   " + artifact["version"].toString(),
                                    &assets);
            setThumbnail(item, QUrl(artifact["thumbnail"].toString()).toLocalFile());
            item->setData(Qt::UserRole, artifact["path"]);
        }
        QPushButton expand(tr("Expand preview…"));
        layout.addWidget(&expand);
        QVariant previewTitle, previewUrl;
        const auto showPreview = [&] {
            const auto *item = assets.currentItem();
            if (!item || item->data(Qt::UserRole + 1).toUrl().isEmpty())
                return;
            previewTitle = item->text();
            previewUrl = item->data(Qt::UserRole + 1);
            dialog.accept();
        };
        connect(&expand, &QPushButton::clicked, &dialog, showPreview);
        connect(&assets, &QListWidget::itemDoubleClicked, &dialog, showPreview);
        QPushButton reveal(tr("Open artifact folder"));
        layout.addWidget(&reveal);
        connect(&reveal, &QPushButton::clicked, &dialog, [&] {
            if (auto *item = assets.currentItem()) {
                const auto folder = QFileInfo(item->data(Qt::UserRole).toString()).absolutePath();
                if (!QFileInfo(folder).isDir() || !QDesktopServices::openUrl(QUrl::fromLocalFile(folder)))
                    QMessageBox::warning(&dialog, tr("Workflow assets"), tr("Could not open the artifact folder."));
            }
        });
        QPushButton gate(tr("Run QtMesh Cloud quality gate…"));
        layout.addWidget(&gate);
        const auto updateActions = [&](QListWidgetItem *item) {
            expand.setEnabled(item && !item->data(Qt::UserRole + 1).toUrl().isEmpty());
            reveal.setEnabled(item != nullptr);
            gate.setEnabled(item != nullptr);
        };
        connect(&assets, &QListWidget::currentItemChanged, &dialog, updateActions);
        assets.setCurrentRow(0);
        updateActions(assets.currentItem());
        if (assets.count() == 0)
            layout.insertWidget(0, new QLabel(tr("Run a workflow to produce assets."), &dialog));
        connect(&gate, &QPushButton::clicked, &dialog, [&] {
            auto *item = assets.currentItem();
            if (!item)
                return;
            if (qEnvironmentVariableIsEmpty("QTMESH_TOKEN") &&
                qEnvironmentVariableIsEmpty("QTMESH_CLOUD_TOKEN")) {
                QMessageBox::information(
                    &dialog, tr("Cloud quality gate"),
                    tr("Configure QTMESH_CLOUD_TOKEN to use your Cloud rules and submit a scan report."));
                return;
            }
            const auto dir = QFileInfo(item->data(Qt::UserRole).toString()).absolutePath();
            if (QMessageBox::question(&dialog, tr("Submit scan report?"),
                                      tr("Scan %1, fetch your Cloud rules and upload the findings to the "
                                         "configured QtMesh Cloud endpoint?")
                                          .arg(dir)) != QMessageBox::Yes)
                return;
            dialog.accept();
            auto *job = new QProcess(canvas);
            job->setWorkingDirectory(dir);
            job->setProcessChannelMode(QProcess::MergedChannels);
            connect(job, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), canvas,
                    [=](int code, QProcess::ExitStatus status) {
                        QMessageBox::information(
                            canvas, tr("Cloud quality gate"),
                            (code == 0 && status == QProcess::NormalExit ? tr("Passed") : tr("Failed")) +
                                "\n" + QString::fromUtf8(job->readAll()).right(2000));
                        job->deleteLater();
                    });
            connect(job, &QProcess::errorOccurred, canvas, [=](QProcess::ProcessError err) {
                if (err == QProcess::FailedToStart) {
                    QMessageBox::warning(canvas, tr("Cloud quality gate"), job->errorString());
                    job->deleteLater();
                }
            });
            job->start(QCoreApplication::applicationFilePath(),
                       {"scan", dir, "--strict-upload", "--fail-on", "error"});
        });
        dialog.exec();
        if (previewUrl.isValid() &&
            !QMetaObject::invokeMethod(canvas->rootObject(), "openPreview",
                                       Q_ARG(QVariant, previewTitle), Q_ARG(QVariant, previewUrl)))
            QMessageBox::warning(canvas, tr("Workflow assets"), tr("Could not open the preview."));
    });
    auto *planner = new QAction(tr("Plan workflow…"), canvas);
    connect(planner, &QAction::triggered, canvas,
            [=] { showCanvasPlanner(canvas, workflow, &canvas->plannerSession); });
    canvas->rootContext()->setContextProperty("canvasPlanner", planner);
    auto *batch = new QAction(tr("Batch inputs…"), canvas);
    connect(batch, &QAction::triggered, canvas, [=] {
        const auto files =
            QFileDialog::getOpenFileNames(canvas, tr("Add one workflow branch per input"));
        if (workflow->batch(canvas->rootObject()->property("selected").toString(), files))
            QMetaObject::invokeMethod(canvas->rootObject(), "fit", Qt::QueuedConnection);
    });
    canvas->rootContext()->setContextProperty("canvasBatch", batch);
    auto *templatesButton = new QToolButton(controls);
    templatesButton->setText(tr("Templates"));
    templatesButton->setPopupMode(QToolButton::InstantPopup);
    auto *templates = new QMenu(templatesButton);
    templatesButton->setMenu(templates);
    controls->addWidget(templatesButton);
    controls->addSeparator();
    for (const auto &file : QDir(":/workflows").entryList({"*.qmcanvas"}, QDir::Files)) {
        templates->addAction(QFileInfo(file).completeBaseName(), canvas, [=] {
            if (workflow->load(":/workflows/" + file)) {
                canvas->plannerSession.conversations.clear();
                QMetaObject::invokeMethod(canvas->rootObject(), "fit", Qt::QueuedConnection);
            }
        });
    }
    templates->addSeparator();
    templates->addAction(tr("Save reusable template…"), canvas, [=] {
        const auto path = QFileDialog::getSaveFileName(
            canvas, tr("Save workflow without local file references"), {}, "*.qmcanvas");
        if (!path.isEmpty() && !workflow->save(path, true))
            QMessageBox::warning(canvas, tr("Canvas"), tr("Could not save template."));
    });
    templates->addAction(tr("Open saved revision…"), canvas, [=] {
        const auto project =
            QFileDialog::getOpenFileName(canvas, tr("Select project"), {}, "*.qmcanvas");
        if (project.isEmpty())
            return;
        if (!QDir(project + ".revisions").exists()) {
            QMessageBox::information(canvas, tr("History"), tr("No previous saves for this file."));
            return;
        }
        const auto path = QFileDialog::getOpenFileName(canvas, tr("Open previous save"),
                                                       project + ".revisions", "*.qmcanvas");
        if (!path.isEmpty() && workflow->load(path)) {
            canvas->plannerSession.conversations.clear();
            QMetaObject::invokeMethod(canvas->rootObject(), "fit", Qt::QueuedConnection);
        }
    });
    controls->addAction(tr("New"), canvas, [=] {
        if (workflow->busy())
            return;
        if (workflow->hasUnsavedChanges() &&
            QMessageBox::warning(canvas, tr("Unsaved workflow"),
                                 tr("Discard unsaved changes and start a new workflow?"),
                                 QMessageBox::Discard | QMessageBox::Cancel,
                                 QMessageBox::Cancel) != QMessageBox::Discard)
            return;
        workflow->newWorkflow();
        canvas->plannerSession.conversations.clear();
    });
    controls->addAction(tr("Open workflow"), canvas, [=] {
        const auto path =
            QFileDialog::getOpenFileName(canvas, tr("Open workflow"), {}, "*.qmcanvas");
        if (path.isEmpty())
            return;
        if (workflow->load(path)) {
            canvas->plannerSession.conversations.clear();
            QMetaObject::invokeMethod(canvas->rootObject(), "fit", Qt::QueuedConnection);
        } else
            QMessageBox::warning(canvas, tr("Canvas"), tr("Cannot open this workflow."));
    });
    controls->addAction(tr("Save as"), canvas, [=] {
        const auto path =
            QFileDialog::getSaveFileName(canvas, tr("Save workflow"), {}, "*.qmcanvas");
        if (!path.isEmpty() && !workflow->save(path))
            QMessageBox::warning(canvas, tr("Canvas"), tr("Cannot save this workflow."));
    });
    auto *chooseInput = new QAction(tr("Choose file…"), canvas);
    connect(chooseInput, &QAction::triggered, canvas, [=] {
        const auto id = canvas->rootObject()->property("selected").toString();
        if (id.isEmpty() || workflow->busy())
            return;
        if (!canvas->rootObject()->property("sourceSelected").toBool())
            return;
        const bool image = canvas->rootObject()->property("imageSelected").toBool();
        const auto filter =
            image ? tr("Images (*.png *.jpg *.jpeg *.webp *.bmp *.tif *.tiff);;All files (*)")
                  : tr("Meshes (*.glb *.gltf *.obj *.fbx *.dae *.mesh *.ply *.stl);;All files (*)");
        const bool audio = canvas->rootObject()->property("audioSelected").toBool();
        const auto path =
            QFileDialog::getOpenFileName(canvas,
                                         audio   ? tr("Choose audio")
                                         : image ? tr("Choose reference image")
                                                 : tr("Choose mesh"),
                                         {}, audio ? tr("Audio (*.wav);;All files (*)") : filter);
        if (!path.isEmpty())
            workflow->edit(id, path);
    });
    canvas->rootContext()->setContextProperty("canvasChooseInput", chooseInput);
    controls->addAction(tr("Import editor selection"), canvas, [=] {
        if (workflow->busy())
            return;
        auto *selection = SelectionSet::getSingleton();
        Ogre::SceneNode *node = nullptr;
        if (selection->hasNodes())
            node = *selection->getNodesSelectionList().begin();
        else if (selection->hasEntities())
            node = (*selection->getEntitiesSelectionList().begin())->getParentSceneNode();
        if (!node) {
            QMessageBox::information(canvas, tr("Canvas"),
                                     tr("Select a mesh in the editor first."));
            return;
        }
        const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
                               "/canvas/" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!QDir().mkpath(directory))
            return;
        const auto path = directory + "/selection.glb";
        const bool rendering = m_pTimer && m_pTimer->isActive();
        if (rendering)
            m_pTimer->stop();
        AnimationControlController::instance()->suspendPollTimer();
        const auto restore = qScopeGuard([&] {
            AnimationControlController::instance()->resumePollTimer();
            if (rendering)
                m_pTimer->start();
        });
        try {
            if (MeshImporterExporter::exporter(node, path, "glTF 2.0 Binary (*.glb)") == 0) {
                workflow->edit(workflow->add("Import mesh", 40, 40), path);
                return;
            }
        } catch (const std::exception &) {
        }
        QMessageBox::warning(canvas, tr("Canvas"), tr("Could not snapshot the selected mesh."));
    });
    auto *openArtifact = controls->addAction(tr("Open in editor"), canvas, [=] {
        const auto source = canvas->rootObject()->property("meshArtifact").toString();
        if (source.isEmpty())
            return;
        const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
                               "/canvas-edits/" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto workingCopy = QDir(directory).filePath(QFileInfo(source).fileName());
        if (!QDir().mkpath(directory) || !QFile::copy(source, workingCopy)) {
            QMessageBox::warning(canvas, tr("Canvas"), tr("Could not create an editable copy."));
            return;
        }
        openLaunchFiles({workingCopy});
    });
    canvas->rootContext()->setContextProperty("canvasOpenArtifact", openArtifact);
    controls->addAction(tr("Save artifact"), canvas, [=] {
        const auto source = workflow->artifact(canvas->rootObject()->property("selected").toString())
                                .value("path")
                                .toString();
        if (source.isEmpty())
            return;
        const auto revision = QFileInfo(source).dir();
        const auto entries = revision.entryList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot);
        if (entries.size() > (entries.contains("preview.png") ? 2 : 1)) {
            const auto parentDir = QFileDialog::getExistingDirectory(
                canvas, tr("Choose destination for artifact bundle"));
            if (parentDir.isEmpty())
                return;
            QTemporaryDir staging(QDir(parentDir).filePath(".canvas-export-XXXXXX"));
            if (!staging.isValid()) {
                QMessageBox::warning(canvas, tr("Canvas"), tr("Cannot create bundle."));
                return;
            }
            QDirIterator it(revision.absolutePath(), QDir::Files | QDir::NoSymLinks,
                            QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const auto file = it.next(), relative = revision.relativeFilePath(file);
                if (relative == "preview.png")
                    continue;
                const auto dest = staging.filePath(relative);
                if (!QDir().mkpath(QFileInfo(dest).absolutePath()) || !QFile::copy(file, dest)) {
                    QMessageBox::warning(canvas, tr("Canvas"), tr("Cannot copy bundle files."));
                    return;
                }
            }
            const auto finalDir = QDir(parentDir).filePath("canvas-" + revision.dirName());
            if (!QDir().rename(staging.path(), finalDir))
                QMessageBox::warning(
                    canvas, tr("Canvas"),
                    tr("Cannot publish bundle. Check for an existing revision in the destination."));
            return;
        }
        const auto path =
            QFileDialog::getSaveFileName(canvas, tr("Save artifact"), QFileInfo(source).fileName());
        if (!path.isEmpty() && !QFile::copy(source, path))
            QMessageBox::warning(canvas, tr("Canvas"), tr("Choose a writable, unused file name."));
    });
    auto *saveThumbnail = new QAction(tr("Save preview image…"), canvas);
    connect(saveThumbnail, &QAction::triggered, canvas, [=] {
        const auto source = canvas->rootObject()->property("previewImageUrl").toUrl().toLocalFile();
        if (source.isEmpty())
            return;
        const QFileInfo info(source);
        const auto suffix = info.suffix();
        QFileDialog dialog(canvas, tr("Save preview image"));
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix(suffix);
        dialog.selectFile(info.fileName());
        if (dialog.exec() != QDialog::Accepted)
            return;
        const auto destination = dialog.selectedFiles().first();
        if (QFileInfo(destination).canonicalFilePath() == info.canonicalFilePath())
            return;
        QFile input(source);
        QSaveFile output(destination);
        bool ok = input.open(QIODevice::ReadOnly) && output.open(QIODevice::WriteOnly);
        while (ok && !input.atEnd()) {
            const auto chunk = input.read(64 * 1024);
            ok = !chunk.isEmpty() && output.write(chunk) == chunk.size();
        }
        if (!ok || !output.commit())
            QMessageBox::warning(canvas, tr("Canvas"), tr("Could not save the preview image."));
    });
    canvas->rootContext()->setContextProperty("canvasSaveThumbnail", saveThumbnail);
    canvas->setSource(QUrl("qrc:/MaterialEditorQML/WorkflowCanvas.qml"));
    if (canvas->status() != QQuickWidget::Ready) {
        delete controls;
        delete canvas;
        return nullptr;
    }
    insertToolBar(ui->toolToolbar, controls);
    return canvas;
}
