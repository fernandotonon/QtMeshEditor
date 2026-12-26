#include "DccToolsController.h"
#include "mainwindow.h"
#include "EditorActions.h"
#include "EditorCommands.h"
#include "MeshInfoOverlay.h"
#include "Studio/Session.h"
#include "Studio/Preview.h"
#include "AIModelCatalog.h"
#include <QActionGroup>
#include <QCoreApplication>
#include <QQmlContext>

void MainWindow::createWorkspaceSwitch() {
    auto *menu = ui->menuBar->addMenu(tr("Workspace"));
    auto *group = new QActionGroup(menu);
    QtMesh::Workspaces registry;
    auto add = [&](const QtMesh::Workspace &module) {
        auto *action = menu->addAction(module.title);
        registry.add(module, action);
        group->addAction(action);
        return action;
    };
    m_editorAction = add({"editor", tr("Editor"), tr("Edit the 3D scene"), {}});
    m_canvasAction = add({"canvas", tr("Canvas"), tr("Build and run node workflows"),
                          QUrl("qrc:/MaterialEditorQML/WorkflowCanvas.qml")});
    auto *studioAction = add({"studio", tr("Studio"), tr("Storyboard, narrate and export video"),
         QUrl("qrc:/ModeBar/StudioWorkspace.qml")});
    m_editorAction->setChecked(true);

    m_studio = new Studio::Session(this);
    connect(m_studio, &Studio::Session::activateRequested, studioAction, &QAction::trigger);
    m_studio->renderer = QCoreApplication::applicationFilePath();
    auto *context = rootContext();
    context->setContextProperty("cinematicEditor", DccToolsController::instance());
    context->setContextProperty("studioModels", AIModelCatalog::instance()->videoLibrary());
    context->setContextProperty("studioPreviewAvailable", Studio::registerPreview());
    context->setContextProperty("studioSession", m_studio);
    context->setContextProperty("workspaceModules", registry.entries());
    context->setContextProperty("editorCommand", m_editorAction);
    context->setContextProperty("canvasCommand", m_canvasAction);
    context->setContextProperty("transformTools", EditorActions::model({
        ui->actionSelect_Object, ui->actionTranslate_Object, ui->actionRotate_Object,
        ui->actionScale_Object, ui->actionToggle_Transform_Space}));
    connect(group, &QActionGroup::triggered, this, [this](QAction *action) {
        if (action == m_editorAction) setCanvasMode(false);
        else requestActivate();
    });
}

bool MainWindow::inCanvasMode() const {
    return m_canvasAction && m_canvasAction->isChecked();
}

void MainWindow::setCanvasMode(bool active) {
    (active ? m_canvasAction : m_editorAction)->setChecked(true);
    requestActivate();
    if (!active && m_meshInfoOverlay)
        m_meshInfoOverlay->refresh();
}
