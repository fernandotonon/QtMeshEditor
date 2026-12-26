#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QQuickView>
#include <QQmlEngine>
#include <QAction>
#include <QTimer>

namespace Studio { class Session; }
class QDragEnterEvent;
class QDropEvent;
class EditorMenu;
struct EditorCommands;
class AnimationOverlays;
#include <OgreFrameListener.h>
#include <OgreMatrix4.h>
#include <QNetworkAccessManager>

#include "TransformOperator.h"
#include "FeedbackPrefill.h"

class LLMSettingsWidget;
class MCPServer;
class NormalVisualizer;
class LightVisualizer;
class MeshInfoOverlay;
class ViewCubeController;
class PropertiesPanelController;
class EditModeController;
class EditorModeController;
class WelcomeScreenController;
class AssetBrowserController;
class CanvasWorkspace;
class QQmlApplicationEngine;
class QTextDocument;
class QAction;
class CloudUploadProgress;
class QtMeshCloudSession;
struct CloudPackageUploadRequest;
class OgreWidget;

class EditorViewport;

class SpaceCamera;

namespace Ogre
{
    class Root;
    class SceneNode;
    class RaySceneQuery;
    class ManualObject;
    class AnimationState;
}

/// Snapshot of the active 3D viewport camera (issue #463).
struct ViewportCameraSnapshot {
    Ogre::Matrix4 viewMatrix;
    Ogre::Matrix4 projMatrix;
    bool valid = false;
    bool fromFocusedViewport = false;
};

class MainWindow : public QQuickView, public Ogre::FrameListener
{
    Q_OBJECT

public:
    explicit MainWindow(QWindow *parent = nullptr);
    virtual ~MainWindow();
    void importMeshs(const QStringList &_uriList);
    void loadFile(const QString& filePath);
    /// Focus the window and queue one or more OS launch paths for import.
    void openLaunchFiles(const QStringList& paths);
    void openCloudProjectFromDeepLink(const QString& ownerSlug, const QString& projectSlug);
    void importCloudDownloadedFile(const QString& localMainFile);
    void setMCPServer(MCPServer* server);

    /// Recreate Ogre render windows (e.g. after MSAA samples change in Preferences).
    void rebuildAllOgreViewports();

    /// Invokes the same merge flow as the menu action (Scene panel button).
    void triggerMergeAnimations();

    /// Invokes the same flow as Options → Material Editor (Mode Tools button).
    void triggerMaterialEditor();

    /// Returns the focused viewport camera when @p requireFocus is true; otherwise
    /// falls back to the first viewport when none has focus.
    ViewportCameraSnapshot queryViewportCamera(bool requireFocus = false) const;

    void keyPressEvent(QKeyEvent *event) override;
    void dropEvent(QDropEvent *event);
    
signals:
    void primitiveRequested(const QString& type);
    void colorRequested(const QString& target, const QColor& initial);
    void canvasLoaded(QQuickItem* item);

private slots:
    void on_actionImport_triggered();
    void on_actionOpen_Scene_triggered();
    void on_actionSave_Scene_triggered();
    void on_actionMaterial_Editor_triggered();
    void on_actionAbout_triggered();
    void on_actionMerge_Animations_triggered();

    void duplicateSelected();
    void groupSelected();
    void ungroupSelected();

    void on_actionExport_Selected_triggered();

    void chooseBgColor(void);

    void setTransformState(TransformOperator::TransformState newState);
    void createEditorViewport(void);
    void onWidgetClosing(EditorViewport* widget);

    void on_actionSingle_toggled(bool arg1);

    void on_action1x1_Side_by_Side_toggled(bool arg1);

    void on_action1x1_Upper_and_Lower_toggled(bool arg1);

    void on_action2x2_Grid_toggled(bool arg1);

    void on_actionAdd_Resource_location_triggered();

    void on_actionChange_Ambient_Light_triggered();

    void on_actionLight_toggled(bool arg1);

    void on_actionDark_toggled(bool arg1);

    void on_actionCustom_toggled(bool arg1);

    void on_actionVerify_Update_triggered();

    void showAIModelSettings();
    void showMCPSettings();
    void uploadFilesToQtMeshCloud();
    QtMeshCloudSession* cloudSessionForToken(const QString& token);
    void showSendFeedbackDialog(const FeedbackPrefill& prefill = FeedbackPrefill{});
    bool startMCPServer(int port);
    void stopMCPServer();

public slots:
    // Called from qml/ToolRail.qml (the account menu): QML can only reach PUBLIC
    // slots, and while these were private every account menu item was dead.
    void signInToQtMeshCloud();
    void signOutOfQtMeshCloud();
    void showCloudProjectsDialog();
    void showMarketplaceDialog();
    void setPlaying(bool playing);
    void appendConsoleLine(const QString& line);

public:
    QAction* actionShowGrid() const;
    QAction* actionShowNormals() const;
    QAction* actionShowMeshInfo() const;
    QAction* actionShowViewCube() const;
    QAction* actionShowLightIcons() const;
    /// Open viewports (per-viewport material preview menu: inherit-from-N).
    QList<EditorViewport*> editorViewports() const { return m_viewports; }
    Q_INVOKABLE void revealBottomTool(const QString& toolId);
    // Called from EditorWindow.qml: must be public, QML cannot see private invokables.
    Q_INVOKABLE void acceptColor(const QString& target, const QColor& color);
    Q_INVOKABLE void createPrimitive(const QString& type, const QString& name);

private:
    void createWorkspaceSwitch();
    CanvasWorkspace* createCanvasWorkspace();
    void setCanvasMode(bool active);
    bool inCanvasMode() const;
    bool inEditorMode() const { return m_editorAction && m_editorAction->isChecked(); }
    Studio::Session *m_studio = nullptr;
    bool confirmCanvasChanges();
    CanvasWorkspace* m_canvas = nullptr;
    void loadEditor();
    void syncViewports();
    void setViewportLayout(int count, bool stacked = false);
    void showMessage(const QString& message, int timeout = 0);
    QTimer m_messageTimer;
    bool m_stacked = false;
    AnimationOverlays* m_animation = nullptr;
    QMap<QString, QAction*> m_panels;
    QAction* m_editorAction = nullptr;
    QAction* m_canvasAction = nullptr;
    EditorCommands* ui;

    Ogre::Root*                 m_pRoot = nullptr;
    QList<EditorViewport*>      m_viewports;

    // Viewport render-loop interval, in ms. The loop used to run at
    // start(0) — a zero-interval QTimer fires as fast as the event loop can
    // dispatch, so renderOneFrame() ran unbounded with no vsync (the render
    // window is created without one) and no frame cap. Measured on an idle,
    // EMPTY scene that cost ~38% CPU and kept the GPU busy continuously,
    // while the same binary headless (--mcp) sat at 0.0%. Nothing above
    // display refresh is visible, so cap it.
    static constexpr int kRenderIntervalMs = 16;   // ~60 fps
    QTimer*                     m_pTimer = nullptr;
    // TransformWidget removed — replaced by QML Inspector panel

    QStringList                 mUriList;

    bool                        isPlaying = false;
    QString                     mCurrentPalette;

    void custom_Palette_Color_Selected(const QColor& color);
protected:
    bool frameStarted(const Ogre::FrameEvent& evt) override;
    bool frameRenderingQueued(const Ogre::FrameEvent &evt) override;
    bool frameEnded(const Ogre::FrameEvent& evt) override;

    void closeEvent(QCloseEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event);

    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void initToolBar();
    Q_INVOKABLE QString localBrushFile(const QUrl& url) const { return url.toLocalFile(); }
    void updateMergeAnimationsButton();

    NormalVisualizer* m_normalVisualizer = nullptr;
    LightVisualizer* m_lightVisualizer = nullptr;
    MeshInfoOverlay* m_meshInfoOverlay = nullptr;
    ViewCubeController* m_viewCubeController = nullptr;
    MCPServer* m_mcpServer = nullptr;
    QTextDocument* m_consoleDocument = nullptr;
    QList<QAction*> m_railActions;
    void createToolRail();
    CloudUploadProgress* m_cloudUploadProgress = nullptr;
    QtMeshCloudSession* m_cloudSession = nullptr;
    QAction* m_cloudUploadMenuAction = nullptr;
    bool m_cloudUploadListingInFlight = false;

    void updateCloudUploadActionState();
    void startCloudPackageUpload(QtMeshCloudSession* session,
                                 const CloudPackageUploadRequest& request);

    EditorMenu* m_recentFilesMenu = nullptr;
    void addToRecentFiles(const QString& filePath);
    void updateRecentFilesMenu();
    void openRecentFile();

    WelcomeScreenController* m_welcomeController = nullptr;
    void updateToolRailForMode();
    void setupCloudAccountStatusControl();
    void updateCloudAuthActions();
    void openCloudProjectsQmlDialog(const QString& ownerSlug = QString(),
                                    const QString& projectSlug = QString());
    void closeCloudProjectsQmlDialog();
    QObject* m_cloudProjectsWindow = nullptr;
    QObject* m_marketplaceWindow = nullptr;
    QQmlApplicationEngine* m_marketplaceEngine = nullptr;
    QQmlApplicationEngine* m_cloudProjectsEngine = nullptr;

#ifdef ENABLE_AUTO_UPDATER
    void showUpdaterDialog(bool runCheck = true);
    void showUpdateToast(const QString& version);
    QObject* m_updaterWindow = nullptr;
    QQmlApplicationEngine* m_updaterEngine = nullptr;
    QObject* m_updateToastWindow = nullptr;
    QQmlApplicationEngine* m_updateToastEngine = nullptr;
#endif
};

#endif // MAINWINDOW_H
