#include "Studio/Project.h"
#include "Studio/Session.h"
#include <memory>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#ifndef Q_OS_WIN
#include <unistd.h>
#endif
#include <QSettings>
#include <QSet>
#include <QGuiApplication>
#include <QLibraryInfo>
#include <QEventLoop>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QJsonArray>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QClipboard>
#include <QDesktopServices>
#include <QQuickWindow>
#include <QQmlApplicationEngine>
#include <QQmlEngine>
#include <QJSEngine>
#include <QEvent>
#include "SentryReporter.h"
#ifdef ENABLE_AUTO_UPDATER
#include "updater/UpdaterController.h"
#include "updater/UpdaterTelemetry.h"
#endif
#include <QScopeGuard>
#include <QThread>
#include "mainwindow.h"
#include "AppConsoleLog.h"
#include "AppSettingsKeys.h"
#include "GamificationManager.h"
#include "CloudCredentialStore.h"
#include "QtMeshId.h"
#include "CloudDeepLink.h"
#include "AppLaunchHandler.h"
#include "CloudProjectsController.h"
#include "MarketplaceController.h"
#include "CloudUploadPlanner.h"
#include "CloudUploadProgress.h"
#include "FeedbackDiagnostics.h"
#include "QtMeshCloudClient.h"
#include "FeedbackPromptController.h"
#include "FeedbackReportHelper.h"
#include "ProjectPackager.h"
#include "QtMeshCloudSession.h"
#include "EditorCommands.h"
#include "EditorDialogs.h"
#include "QtMeshEcosystem.h"
#include "DependencyResolver.h"
#include <QFontDatabase>
#include <QTextCursor>
#include <QTextDocument>
#include <QMimeData>
#include <QQmlContext>
#include "OgreWidget.h"
#include "OgreRenderTargetUtil.h"
#include "QtInputManager.h"
#include "Manager.h"
#include "LightManager.h"
#include <OgreCamera.h>

#include "PrimitiveObject.h"
#ifdef ENABLE_STABLE_DIFFUSION
#include "SDManager.h"
#endif
#include "MeshImporterExporter.h"
#include "EditorViewport.h"
#include "EditorActions.h"
#include "SpaceCamera.h"
#include "ViewportGrid.h"
#include "AnimationOverlays.h"
#include "AnimationMerger.h"
#include "SelectionSet.h"
#include "AnimationBlender.h"
#include "AnimationControlController.h"
#include "CurveEditModel.h"
#include "MaterialEditorQML.h"
#include "MCPServer.h"
#include "NormalVisualizer.h"
#include "LightVisualizer.h"
#include "LightGroupController.h"
#include "ViewportLightSoloController.h"
#include "MeshInfoOverlay.h"
#include "SubEntityHighlight.h"
#include "ViewCube/ViewCubeController.h"
#include "HDR/HdrEnvironmentController.h"
#include "HDR/HdrViewportController.h"
#include "HDR/HdrBundledLibrary.h"
#include "LLMManager.h"
#include "OnnxRuntimeSettings.h"
#ifdef ENABLE_ONNX
#include "AIAssistManager.h"
#endif
#ifdef ENABLE_PS1_RIP
#include "PS1/runtime/PS1RipSessionWindow.h"
#endif
#include "QMLMaterialHighlighter.h"
#include "ModelDownloader.h"
#include "AIModelCatalog.h"
#include "UndoManager.h"
#include "commands/TransformCommands.h"
#include "PropertiesPanelController.h"
#include "MeshLodController.h"
#include "MeshDecimatorController.h"
#include "PartOpsController.h"
#include "WrapController.h"
#include "VariantsController.h"
#include "VertexPaintController.h"
#include "LatticeController.h"
#include "SculptController.h"
#include "DccToolsController.h"
#include "MeshValidator.h"
#include "AssetScanController.h"
#include "UvUnwrapController.h"
#include "UVEditorController.h"
#include "QuadRetopoController.h"
#include "SkinWeightsController.h"
#include "FaceRigController.h"
#include "LipsyncController.h"
#include "LightsController.h"
#include "LightRigLibrary.h"
#include "SceneLightingController.h"
#include "ShadowController.h"
#include "LightPropertiesController.h"
#include "AutoRigController.h"
#include "SkeletonEditor.h"
#include "BoneDisplayController.h"
#include "EnvelopeController.h"
#include "MeshDepthRenderer.h"
#include "MaterialPresetLibrary.h"
#include "PaintChannelPresets.h"
#include "MaterialPreviewState.h"
#include "SkinWeightController.h"
#include "MaterialPreviewRenderer.h"
#include "AIChatManager.h"
#include "AIAgentManager.h"
#include "WelcomeScreenController.h"
#include "AssetBrowserController.h"
#include "EditModeController.h"
#include "TexturePaintController.h"
#include "PaintBufferImageProvider.h"
#include "VATBakerController.h"
#include "ThemeManager.h"
#include "IsometricSpritesController.h"
#include "RetargetController.h"
#include "AIMotion/KimodoController.h"
#include "AnimGeneratorManager.h"
#include "ConstraintManager.h"
#include "DNA/DnaCorrectiveManager.h"
#include "CharacterGen/CharacterController.h"
#include "CharacterGen/MpfbController.h"
#include "MotionGraphManager.h"
#include "ImageTo3D/MeshGenController.h"
#include "ImageTo3D/ImageSourceController.h"
#include "ImageTo3D/ShapeGuide.h"
#include "Mocap/MocapController.h"
#include "MorphAnimationManager.h"
#include "VertexAnimationManager.h"
#include "NodeAnimationManager.h"
#include "PoseLibrary.h"
#include "EditorModeController.h"
#include <QQmlError>

#include <QSignalBlocker>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMouseEvent>
#include <QAction>
#include <QQuickTextDocument>
#include <QQuickItem>
#include <QTimer>
#include <QDateTime>
#include <functional>
#include <atomic>

namespace {

QString transformSpaceLabel(TransformOperator::TransformSpace space)
{
    return space == TransformOperator::SPACE_LOCAL
        ? QObject::tr("Local")
        : QObject::tr("World");
}

void registerEditorQmlTypes()
{
    static bool registered = false;
    if (registered)
        return;

    qmlRegisterSingletonType<EditorModeController>("EditorMode", 1, 0, "EditorModeController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return EditorModeController::qmlInstance(engine, nullptr);
        });
    // Register QML types
    qmlRegisterSingletonType<MaterialEditorQML>("MaterialEditorQML", 1, 0, "MaterialEditorQML",
        [](QQmlEngine *engine, QJSEngine *scriptEngine) -> QObject* {
            return MaterialEditorQML::qmlInstance(engine, scriptEngine);
        });

    // Register LLMManager singleton for QML
    qmlRegisterSingletonType<LLMManager>("MaterialEditorQML", 1, 0, "LLMManager",
        [](QQmlEngine *engine, QJSEngine *scriptEngine) -> QObject* {
            return LLMManager::qmlInstance(engine, scriptEngine);
        });

    qmlRegisterSingletonType<OnnxRuntimeSettings>("MaterialEditorQML", 1, 0, "OnnxRuntimeSettings",
        [](QQmlEngine *engine, QJSEngine *scriptEngine) -> QObject* {
            return OnnxRuntimeSettings::qmlInstance(engine, scriptEngine);
        });

    // Register ModelDownloader singleton for QML
    qmlRegisterSingletonType<ModelDownloader>("MaterialEditorQML", 1, 0, "ModelDownloader",
        [](QQmlEngine *engine, QJSEngine *scriptEngine) -> QObject* {
            return ModelDownloader::qmlInstance(engine, scriptEngine);
        });

    qmlRegisterSingletonType<AIModelCatalog>("MaterialEditorQML", 1, 0, "AIModelCatalog",
        [](QQmlEngine *engine, QJSEngine *scriptEngine) -> QObject* {
            return AIModelCatalog::qmlInstance(engine, scriptEngine);
        });

#ifdef ENABLE_STABLE_DIFFUSION
    // Register SDManager singleton for QML
    qmlRegisterSingletonType<SDManager>("MaterialEditorQML", 1, 0, "SDManager",
        [](QQmlEngine *engine, QJSEngine *scriptEngine) -> QObject* {
            return SDManager::qmlInstance(engine, scriptEngine);
        });

#endif

    // Register QMLMaterialHighlighter for QML use
    qmlRegisterType<QMLMaterialHighlighter>("MaterialEditorQML", 1, 0, "MaterialHighlighter");


        qmlRegisterSingletonType<PropertiesPanelController>("PropertiesPanel", 1, 0, "PropertiesPanelController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return PropertiesPanelController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<ThemeManager>("ThemeManager", 1, 0, "ThemeManager",
        [](QQmlEngine* engine, QJSEngine* scriptEngine) -> QObject* {
            return ThemeManager::qmlInstance(engine, scriptEngine);
        });
    qmlRegisterSingletonType<AnimationControlController>("AnimationControl", 1, 0, "AnimationControlController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return AnimationControlController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<AnimationBlender>("AnimationControl", 1, 0, "AnimationBlender",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return AnimationBlender::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<CurveEditModel>("AnimationControl", 1, 0, "CurveEditModel",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return CurveEditModel::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<MeshLodController>("PropertiesPanel", 1, 0, "MeshLodController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return MeshLodController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<MeshDecimatorController>(
        "PropertiesPanel", 1, 0, "MeshDecimatorController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return MeshDecimatorController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<UvUnwrapController>(
        "PropertiesPanel", 1, 0, "UvUnwrapController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return UvUnwrapController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<VariantsController>(
        "PropertiesPanel", 1, 0, "VariantsController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return VariantsController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<WrapController>(
        "PropertiesPanel", 1, 0, "WrapController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return WrapController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<PartOpsController>(
        "PropertiesPanel", 1, 0, "PartOpsController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return PartOpsController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<VertexPaintController>(
        "PropertiesPanel", 1, 0, "VertexPaintController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return VertexPaintController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<DccToolsController>(
        "PropertiesPanel", 1, 0, "DccToolsController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return DccToolsController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<SculptController>(
        "PropertiesPanel", 1, 0, "SculptController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return SculptController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<LatticeController>(
        "PropertiesPanel", 1, 0, "LatticeController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return LatticeController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<UVEditorController>(
        "PropertiesPanel", 1, 0, "UVEditorController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return UVEditorController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<QuadRetopoController>(
        "PropertiesPanel", 1, 0, "QuadRetopoController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return QuadRetopoController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<SkinWeightsController>(
        "PropertiesPanel", 1, 0, "SkinWeightsController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return SkinWeightsController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<MocapController>(
        "PropertiesPanel", 1, 0, "MocapController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return MocapController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<FaceRigController>(
        "PropertiesPanel", 1, 0, "FaceRigController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return FaceRigController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<LipsyncController>(
        "PropertiesPanel", 1, 0, "LipsyncController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return LipsyncController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<LightsController>(
        "PropertiesPanel", 1, 0, "LightsController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return LightsController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<LightPropertiesController>(
        "PropertiesPanel", 1, 0, "LightPropertiesController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return LightPropertiesController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<SceneLightingController>(
        "PropertiesPanel", 1, 0, "SceneLightingController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return SceneLightingController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<LightGroupController>(
        "PropertiesPanel", 1, 0, "LightGroupController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return LightGroupController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<ViewportLightSoloController>(
        "PropertiesPanel", 1, 0, "ViewportLightSoloController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return ViewportLightSoloController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<ShadowController>(
        "PropertiesPanel", 1, 0, "ShadowController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return ShadowController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<AutoRigController>(
        "PropertiesPanel", 1, 0, "AutoRigController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return AutoRigController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<SkeletonEditor>(
        "PropertiesPanel", 1, 0, "SkeletonEditor",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return SkeletonEditor::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<BoneDisplayController>(
        "PropertiesPanel", 1, 0, "BoneDisplayController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return BoneDisplayController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<EnvelopeController>(
        "PropertiesPanel", 1, 0, "EnvelopeController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return EnvelopeController::qmlInstance(engine, nullptr);
        });
#ifdef ENABLE_AUTO_UPDATER
    qmlRegisterSingletonType<UpdaterController>(
        "Updater", 1, 0, "UpdaterController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return UpdaterController::qmlInstance(engine, nullptr);
        });
#endif
    qmlRegisterSingletonType<MeshValidator>("PropertiesPanel", 1, 0, "MeshValidator",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return MeshValidator::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<AssetScanController>("PropertiesPanel", 1, 0, "AssetScanController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return AssetScanController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<MaterialPresetLibrary>("PropertiesPanel", 1, 0, "MaterialPresetLibrary",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return MaterialPresetLibrary::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<PaintChannelPresets>("PropertiesPanel", 1, 0, "PaintChannelPresets",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return PaintChannelPresets::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<MaterialPreviewState>("PropertiesPanel", 1, 0, "MaterialPreviewState",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return MaterialPreviewState::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<SkinWeightController>("PropertiesPanel", 1, 0, "SkinWeightController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return SkinWeightController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<HdrEnvironmentController>("HdrEnvironment", 1, 0, "HdrEnvironmentController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return HdrEnvironmentController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<AIChatManager>("AIChatPanel", 1, 0, "AIChatManager",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return AIChatManager::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<AIAgentManager>("AIChatPanel", 1, 0, "AIAgentManager",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return AIAgentManager::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<WelcomeScreenController>("WelcomeScreen", 1, 0, "WelcomeScreenController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return WelcomeScreenController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<GamificationManager>("WelcomeScreen", 1, 0, "GamificationManager",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return GamificationManager::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<GamificationManager>("PropertiesPanel", 1, 0, "GamificationManager",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return GamificationManager::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<AssetBrowserController>("AssetBrowser", 1, 0, "AssetBrowserController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return AssetBrowserController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<EditModeController>("PropertiesPanel", 1, 0, "EditModeController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return EditModeController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<TexturePaintController>("PropertiesPanel", 1, 0, "TexturePaintController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return TexturePaintController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<VATBakerController>("PropertiesPanel", 1, 0, "VATBakerController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return VATBakerController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<RetargetController>("PropertiesPanel", 1, 0, "RetargetController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return RetargetController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<AIMotion::KimodoController>("PropertiesPanel", 1, 0, "KimodoController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return AIMotion::KimodoController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<AnimGeneratorManager>("PropertiesPanel", 1, 0, "AnimGeneratorManager",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return AnimGeneratorManager::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<MotionGraphManager>("PropertiesPanel", 1, 0, "MotionGraphManager",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return MotionGraphManager::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<DnaCorrectiveManager>("PropertiesPanel", 1, 0, "DnaCorrectiveManager",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return DnaCorrectiveManager::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<CharacterController>("PropertiesPanel", 1, 0, "CharacterController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            auto* c = CharacterController::qmlInstance(engine, nullptr);
            return c;
        });
    qmlRegisterSingletonType<MpfbController>("PropertiesPanel", 1, 0, "MpfbController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return MpfbController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<ConstraintManager>("PropertiesPanel", 1, 0, "ConstraintManager",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return ConstraintManager::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<IsometricSpritesController>("PropertiesPanel", 1, 0, "IsometricSpritesController",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return IsometricSpritesController::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<ImageSourceController>("PropertiesPanel", 1, 0, "ImageSourceController",
        [](QQmlEngine* engine, QJSEngine* js) -> QObject* {
            return ImageSourceController::create(engine, js);
        });
    qmlRegisterSingletonType<MeshGenController>("MaterialEditorQML", 1, 0, "MeshGenController",
        [](QQmlEngine* engine, QJSEngine* js) -> QObject* {
            return MeshGenController::create(engine, js);
        });
    qmlRegisterSingletonType<MorphAnimationManager>("PropertiesPanel", 1, 0, "MorphAnimationManager",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return MorphAnimationManager::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<VertexAnimationManager>("PropertiesPanel", 1, 0, "VertexAnimationManager",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return VertexAnimationManager::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<NodeAnimationManager>("PropertiesPanel", 1, 0, "NodeAnimationManager",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return NodeAnimationManager::qmlInstance(engine, nullptr);
        });
    qmlRegisterSingletonType<PoseLibrary>("PropertiesPanel", 1, 0, "PoseLibrary",
        [](QQmlEngine* engine, QJSEngine*) -> QObject* {
            return PoseLibrary::qmlInstance(engine, nullptr);
        });
    registered = true;
}

QString storedCloudDisplayName()
{
    QSettings settings;
    QString display = settings.value(AppSettingsKeys::cloudUserName()).toString().trimmed();
    if (display.isEmpty())
        display = settings.value(AppSettingsKeys::cloudUserSlug()).toString().trimmed();
    if (display.isEmpty())
        display = CloudCredentialStore::loadSession().email.trimmed();
    return display;
}

QString primaryCloudAssetPath()
{
    QSettings settings;
    const QStringList recent = settings.value(QStringLiteral("RecentFiles/files")).toStringList();
    for (const QString& path : recent) {
        if (QFileInfo::exists(path))
            return path;
    }
    return {};
}

} // namespace

MainWindow::MainWindow(QWindow* parent) :
    QQuickView(parent), ui(new EditorCommands(this))
{
    EditorDialogs::editorWindow = this;
    setResizeMode(QQuickView::SizeRootObjectToView);
    setTitle(tr("QtMesh Platform"));
    setIcon(QIcon(":/icones/icone.ico"));
    setMinimumSize(QSize(800, 540));
    resize(1100, 800);
    installEventFilter(this);

    Manager* manager = Manager::getSingleton(this); // init the Ogre Root/RenderSystem/SceneManager

    createEditorViewport(/*TODO add the type of view (perspective, left,....*/);

    manager->loadResources(); // Resources should be loaded after createRenderWindow...

    // First-run HDR defaults need a GL context + RTSS (initRTShaderSystem runs in
    // loadResources). Loading in Manager's constructor was too early and could segfault.
    QTimer::singleShot(0, this, []() {
        HdrBundledLibrary::applyFirstRunDefaultsIfNeeded();
    });

    m_pRoot = manager->getRoot();
    m_pRoot->addFrameListener(this);

    manager->CreateEmptyScene();

    // Sync palette menu checkboxes only — ThemeManager::applySavedThemeFromSettings()
    // in main() already applied the palette before any widgets existed. Re-calling
    // QGuiApplication::setPalette() here (after initToolBar's QML docks) forces a
    // global repaint that can freeze the UI for tens of seconds.
    {
        QSettings settings;
        const QString appearanceTheme =
            settings.value(AppSettingsKeys::appearanceTheme()).toString().trimmed();
        const QString paletteTheme =
            settings.value(AppSettingsKeys::palette(), QStringLiteral("dark")).toString().trimmed();
        const QString paletteThemeLower = paletteTheme.toLower();
        mCurrentPalette =
            paletteThemeLower == QStringLiteral("custom")
                ? paletteTheme
                : (appearanceTheme.isEmpty() ? paletteTheme : appearanceTheme);
        ui->actionLight->blockSignals(true);
        ui->actionDark->blockSignals(true);
        ui->actionCustom->blockSignals(true);
        const QString themeLower = mCurrentPalette.trimmed().toLower();
        if (themeLower == QStringLiteral("light")) {
            ui->actionLight->setChecked(true);
        } else if (themeLower == QStringLiteral("custom")) {
            ui->actionCustom->setChecked(true);
        } else {
            ui->actionDark->setChecked(true);
        }
        ui->actionLight->blockSignals(false);
        ui->actionDark->blockSignals(false);
        ui->actionCustom->blockSignals(false);
    }

    initToolBar();
    createWorkspaceSwitch();
    createToolRail();

    FeedbackReportHelper::setOpenFeedbackHandler([this](const FeedbackPrefill& prefill) {
        showSendFeedbackDialog(prefill);
    });

    // Recent Files submenu in File menu
    m_recentFilesMenu = new EditorMenu(tr("Recent Files"), this); // NOSONAR — Qt parent manages lifetime
    m_recentFilesMenu->setObjectName("recentFilesMenu");
    ui->menuFile->insertMenu(ui->actionExport_Selected, m_recentFilesMenu);
    ui->menuFile->insertSeparator(ui->actionExport_Selected);

    m_cloudUploadMenuAction = new QAction(tr("Upload to QtMesh Cloud..."), this);
    m_cloudUploadMenuAction->setObjectName(QStringLiteral("actionUploadToQtMeshCloud"));
    connect(m_cloudUploadMenuAction, &QAction::triggered, this, [this]() {
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                      QStringLiteral("File menu: Upload to QtMesh Cloud"));
        uploadFilesToQtMeshCloud();
    });
    ui->menuFile->insertAction(ui->actionExport_Selected, m_cloudUploadMenuAction);

    m_cloudUploadProgress = new CloudUploadProgress(this);
    connect(CloudProjectsController::instance(), &CloudProjectsController::cloudProjectReady, this,
            [this](const QString& localMainFile) {
                m_cloudUploadProgress->finish(true, tr("Download complete"));
                closeCloudProjectsQmlDialog();
                QTimer::singleShot(0, this, [this, localMainFile]() {
                    importCloudDownloadedFile(localMainFile);
                    QTimer::singleShot(3000, m_cloudUploadProgress, &CloudUploadProgress::hideProgress);
                });
            });
    connect(CloudProjectsController::instance(), &CloudProjectsController::cloudOpenFailed, this,
            [this](const QString& error) {
                m_cloudUploadProgress->finish(false, tr("Download failed"));
                EditorDialogs::notify(this, tr("QtMesh Cloud"), error);
                QTimer::singleShot(3000, m_cloudUploadProgress, &CloudUploadProgress::hideProgress);
            });
    connect(CloudProjectsController::instance(), &CloudProjectsController::cloudDownloadProgress, this,
            [this](int current, int total, const QString& fileName) {
                if (m_cloudUploadProgress->isHidden())
                    m_cloudUploadProgress->start(tr("Downloading from QtMesh Cloud…"), qMax(total, 1));
                m_cloudUploadProgress->updateProgress(current, qMax(total, 1), fileName);
            });
    connect(CloudProjectsController::instance(), &CloudProjectsController::signInRequired, this,
            [this]() {
                signInToQtMeshCloud();
                if (CloudCredentialStore::hasSession())
                    CloudProjectsController::instance()->refresh();
            });
    connect(MarketplaceController::instance(), &MarketplaceController::assetReady, this,
            [this](const QString& localMainFile) {
                m_cloudUploadProgress->finish(true, tr("Download complete"));
                if (auto* window = qobject_cast<QQuickWindow*>(m_marketplaceWindow))
                    window->close();
                QTimer::singleShot(0, this, [this, localMainFile]() {
                    importCloudDownloadedFile(localMainFile);
                    QTimer::singleShot(3000, m_cloudUploadProgress, &CloudUploadProgress::hideProgress);
                });
            });
    connect(MarketplaceController::instance(), &MarketplaceController::downloadProgress, this,
            [this](int current, int total, const QString& fileName) {
                if (m_cloudUploadProgress->isHidden())
                    m_cloudUploadProgress->start(tr("Downloading from the Asset Library…"), qMax(total, 1));
                m_cloudUploadProgress->updateProgress(current, qMax(total, 1), fileName);
            });
    connect(MarketplaceController::instance(), &MarketplaceController::downloadFailed, this,
            [this](const QString&) {
                m_cloudUploadProgress->finish(false, tr("Download failed"));
                QTimer::singleShot(3000, m_cloudUploadProgress, &CloudUploadProgress::hideProgress);
            });
    connect(MarketplaceController::instance(), &MarketplaceController::signInRequired, this,
            [this]() {
                signInToQtMeshCloud();
                emit MarketplaceController::instance()->signedInChanged();
            });
    connect(CloudProjectsController::instance(), &CloudProjectsController::uploadRequested,
            this, &MainWindow::uploadFilesToQtMeshCloud);

    updateRecentFilesMenu();

    ui->menuOp_es->insertAction(ui->actionChange_Ambient_Light, ui->actionMaterial_Editor);
    ui->menuOp_es->insertSeparator(ui->actionChange_Ambient_Light);

    ///// Workaround, when using mRoot->startRendering() there's a flickering effect on the grid
    m_pTimer = new QTimer(this);
    connect(m_pTimer, &QTimer::timeout, this, [this](){
        if (!isVisible()) return;
        for (auto* viewport : m_viewports) viewport->syncGeometry();
        if (inEditorMode() && m_pRoot && m_pRoot->getRenderSystem())
        {
            // A transient render exception must NOT kill the render loop for
            // the rest of the session (a permanently frozen viewport looks
            // like an app hang). Skip the bad frame and keep going; only give
            // up after many CONSECUTIVE failures (a persistent error would
            // otherwise spam at timer frequency).
            static int consecutiveRenderFailures = 0;
            constexpr int kMaxConsecutiveRenderFailures = 300;
            const auto onRenderError = [this](const QString& what) {
                ++consecutiveRenderFailures;
                if (consecutiveRenderFailures == 1) {
                    fprintf(stderr, "RENDER ERROR: %s\n", qPrintable(what));
                    SentryReporter::captureMessage(
                        QString("Render error: %1").arg(what), "error");
                    showMessage(
                        tr("Render error (frame skipped): %1").arg(what), 15000);
                }
                if (consecutiveRenderFailures >= kMaxConsecutiveRenderFailures) {
                    fprintf(stderr, "RENDER ERROR: %d consecutive failures — "
                                    "stopping the render loop\n",
                            consecutiveRenderFailures);
                    SentryReporter::captureMessage(
                        QString("Render loop stopped after %1 consecutive "
                                "failures: %2")
                            .arg(consecutiveRenderFailures).arg(what), "error");
                    showMessage(
                        tr("Rendering stopped — persistent render error: %1")
                            .arg(what));
                    if (m_pTimer) m_pTimer->stop();
                }
            };
            try {
                OgreRenderTargetUtil::restoreEditorRenderTarget();
                m_pRoot->renderOneFrame();
                consecutiveRenderFailures = 0;
            } catch (Ogre::Exception& e) {
                onRenderError(QString::fromStdString(e.getFullDescription()));
            } catch (std::exception& e) {
                onRenderError(QString::fromUtf8(e.what()));
            } catch (...) {
                onRenderError(QStringLiteral("unknown exception"));
            }
        }
    });
    m_pTimer->start(kRenderIntervalMs);

    // The MCP server object doubles as the in-process TOOL DISPATCHER for
    // the AI chat/agent (callTool needs no transport). Create it always so
    // the agent has an executor on a fresh install (review finding on
    // #1052: with MCP/enabled=false every agent message failed with "tool
    // server not available"); the HTTP transport stays opt-in below.
    if (!m_mcpServer) {
        m_mcpServer = new MCPServer(this);
        m_mcpServer->setMainWindow(this);
        AIChatManager::instance()->setMcpServer(m_mcpServer);
        DccToolsController::instance()->setServer(m_mcpServer);
        connect(SelectionSet::getSingleton(), &SelectionSet::selectionChanged,
                DccToolsController::instance(), &DccToolsController::notifySelectionChanged);
    }
    // Auto-start MCP HTTP server if enabled in settings
    QSettings mcpSettings;
    bool mcpEnabled = mcpSettings.value("MCP/enabled", false).toBool();
    int mcpPort = mcpSettings.value("MCP/port", 8080).toInt();
    if (mcpEnabled && !m_mcpServer->isHttpRunning()) {
        startMCPServer(mcpPort);
    }

    connect(this, &QQuickWindow::afterAnimating, this, [this] {
        for (auto* viewport : m_viewports) viewport->syncGeometry();
    });
    m_canvas = createCanvasWorkspace();
    loadEditor();
    AppConsoleLog::attachMainWindow(this);
}

MainWindow::~MainWindow()
{
    AppConsoleLog::detachMainWindow(this);

    if (m_pTimer) m_pTimer->stop();
    m_consoleDocument = nullptr;
    if (m_welcomeController) m_welcomeController->setMainWindow(nullptr);
    setSource(QUrl());
    delete m_viewCubeController;
    m_viewCubeController = nullptr;
    PropertiesPanelController::instance()->setAnimationWidget(nullptr);
    delete m_animation;
    delete m_meshInfoOverlay;
    m_meshInfoOverlay = nullptr;
    delete m_normalVisualizer;
    m_normalVisualizer = nullptr;
    delete m_lightVisualizer;
    m_lightVisualizer = nullptr;

    // Stop MCP server if running
    if (m_mcpServer) {
        m_mcpServer->stop();
        delete m_mcpServer;
        m_mcpServer = nullptr;
    }

    if(m_pTimer)
    {
        m_pTimer->stop();
        m_pTimer->disconnect(); // Disconnect all signals to prevent any pending calls
        delete m_pTimer;
        m_pTimer = nullptr;
    }

    // Remove the frame listener before destroying native surfaces.
    if(m_pRoot)
    {
        try {
            m_pRoot->removeFrameListener(this);
        } catch (...) {
            // Ignore exceptions during shutdown
        }
    }

    // Closing through the UI schedules deferred deletion. At shutdown each
    // viewport must release its render target before Manager destroys Ogre.
    qDeleteAll(findChildren<EditorViewport*>(Qt::FindDirectChildrenOnly));
    m_viewports.clear();

    delete ui;
    // This ensures that OGRE resources are cleaned up in the correct order
    // The Manager will clean up all OGRE resources (scene manager, root, etc.)
    // Only destroy Manager if it still exists and belongs to this MainWindow
    // (In tests, Manager may be destroyed separately in TearDown)
    // In tests, other suites may have already destroyed Manager (and therefore
    // Ogre resources). In that case, destroying Ogre-backed singletons can
    // crash due to dangling SceneManager pointers — skip teardown and let the
    // process exit cleanly.
    EditorModeController::kill();
    Manager* manager = Manager::getSingletonPtr();
    if (manager) {
        // Paint controller holds an EditableMesh + ring overlay objects
        // owned by the SceneManager. Kill it before Manager teardown
        // so its destructor runs against a live Ogre.
        VertexPaintController::kill(); // owns an overlay on the SceneManager
        TexturePaintController::kill();
        EditModeController::kill();
        SubEntityHighlight::kill();
        AnimationBlender::kill();
        AnimationControlController::kill();
        CurveEditModel::kill();
        MeshLodController::kill();
        UvUnwrapController::kill();
        UVEditorController::kill();
        QuadRetopoController::kill();
        SkinWeightsController::kill();
        EnvelopeController::kill();
        FaceRigController::kill();
        LipsyncController::kill();
        LightsController::kill();
        LightPropertiesController::kill();
        SceneLightingController::kill();
        LightGroupController::kill();
        ViewportLightSoloController::kill();
        IsometricSpritesController::kill();
        RetargetController::kill();
        AIMotion::KimodoController::kill();
        AnimGeneratorManager::kill();
        ConstraintManager::kill();
        DnaCorrectiveManager::kill();
        CharacterController::kill();
        MpfbController::kill();
        MotionGraphManager::kill();
        MeshGenController::kill();
        ImageSourceController::kill();
        MocapController::kill();
        MeshDepthRenderer::shutdown();
        MeshValidator::kill();
        MaterialPresetLibrary::kill();
        PaintChannelPresets::kill();
        MaterialPreviewState::kill();
        MaterialPreviewRenderer::kill();
        AIChatManager::kill();
        AIAgentManager::kill();
        ShadowController::kill();

        // Only destroy Manager if it still exists and belongs to this MainWindow
        if (manager->getMainWindow() == this)
            Manager::kill();
    } else {
        ShadowController::kill();
    }
}

void MainWindow::initToolBar()
{
    //Import the mesh's sent by parameter
    QStringList uris = QCoreApplication::arguments();
    for(int c=uris.size()-1;c>=0;--c)
    {
        QString uri = uris.at(c);

        if(Manager::getSingleton()->isValidFileExtention(uri))
        {
            uri.replace("%20"," ");
            uris.replace(c,uri);
        }
        else
        {
            uris.removeAt(c);
        }
    }

    mUriList.append(uris);

    setTransformState(TransformOperator::TS_SELECT);
    connect(ui->actionSelect_Object, &QAction::triggered, this, [this]{setTransformState(TransformOperator::TS_SELECT);});
    connect(ui->actionTranslate_Object, &QAction::triggered, this, [this]{setTransformState(TransformOperator::TS_TRANSLATE);});
    connect(ui->actionRotate_Object, &QAction::triggered, this, [this]{setTransformState(TransformOperator::TS_ROTATE);});
    connect(ui->actionScale_Object, &QAction::triggered, this, [this]{setTransformState(TransformOperator::TS_SCALE);});
    connect(ui->actionRemove_Object, &QAction::triggered, this, []{
        if (!EditModeController::instance()->isEditModeActive())
            TransformOperator::getSingleton()->removeSelected();
    });
    connect(ui->actionToggle_Transform_Space, &QAction::toggled, this, [](bool checked){
        TransformOperator::getSingleton()->setTransformSpace(
            checked ? TransformOperator::SPACE_LOCAL : TransformOperator::SPACE_WORLD);
    });
    connect(TransformOperator::getSingleton(), &TransformOperator::transformSpaceChanged, this, [this](TransformOperator::TransformSpace space){
        ui->actionToggle_Transform_Space->setChecked(space == TransformOperator::SPACE_LOCAL);
        ui->actionToggle_Transform_Space->setText(transformSpaceLabel(space));
    });
    ui->actionToggle_Transform_Space->setText(
        transformSpaceLabel(TransformOperator::getSingleton()->getTransformSpace()));

    // Undo/Redo
    connect(ui->actionUndo, &QAction::triggered, UndoManager::getSingleton(), &UndoManager::undo);
    connect(ui->actionRedo, &QAction::triggered, UndoManager::getSingleton(), &UndoManager::redo);

    // Duplicate
    connect(ui->actionDuplicate, &QAction::triggered, this, &MainWindow::duplicateSelected);

    // Group / Ungroup
    connect(ui->actionGroup, &QAction::triggered, this, &MainWindow::groupSelected);
    connect(ui->actionUngroup, &QAction::triggered, this, &MainWindow::ungroupSelected);

    // Enable/disable group actions based on selection
    connect(SelectionSet::getSingleton(), &SelectionSet::selectionChanged, this, [this]() {
        auto* sel = SelectionSet::getSingleton();
        int nodeCount = sel->getNodesCount();
        ui->actionGroup->setEnabled(nodeCount >= 2);
        bool canUngroup = (nodeCount == 1) && Manager::getSingleton()->isGroupNode(
            sel->getNodesSelectionList().first());
        ui->actionUngroup->setEnabled(canUngroup);
    });

    // Refresh gizmo position after undo/redo (deferred to avoid re-entrant scene access)
    connect(UndoManager::getSingleton()->stack(), &QUndoStack::indexChanged, this, [](int) {
        QTimer::singleShot(0, []() {
            // Re-trigger selection to update gizmo position and Inspector values
            auto* sel = SelectionSet::getSingleton();
            if (!sel->isEmpty())
                emit sel->selectionChanged();
            // Force the animated entity to recompute skeleton derived
            // transforms so bone-visual TagPoints + skinning catch up
            // immediately. Without this, undo/redo of bone TRS edits
            // updates the data but the SkeletonDebug overlay stays at
            // its pre-undo pose until the next animation tick.
            auto* animCtrl = AnimationControlController::instance();
            // #521: the Pose Library poses SelectionSet's entity, which is NOT
            // necessarily AnimationControlController's (that one stays null
            // until a clip is picked in the Animation panel). Release-guard
            // every selected entity that is holding a pose, not just the
            // animation panel's — otherwise the first Apply after a fresh
            // selection falls through to reset(true) below and is wiped,
            // while later clicks (once the panel has synced) survive.
            auto* poseLib = PoseLibrary::instance();
            for (Ogre::Entity* selEnt : SelectionSet::getSingleton()->getResolvedEntities()) {
                if (!selEnt || !poseLib || !poseLib->hasHeldBones(selEnt)) continue;
                if (Ogre::SkeletonInstance* hs = selEnt->getSkeleton()) {
                    hs->_notifyManualBonesDirty();
                    hs->_updateTransforms();
                }
            }
            // Drop cached track / keyframe pointers BEFORE refreshing
            // anything: AddKeyframeCommand::undo can destroy a track
            // entirely, and a stale m_selectedTrack would crash on the
            // next slider scrub.
            animCtrl->onUndoRedoCommandApplied();
            if (Ogre::Entity* ent = animCtrl->selectedEntity()) {
                if (Ogre::SkeletonInstance* skel = ent->getSkeleton()) {
                    // Force a full skeleton refresh so SkeletonDebug
                    // bone visuals + any TagPoint-attached entities
                    // pick up the post-undo pose immediately.
                    //   1. reset(true) — restore ALL bones (including
                    //      manual ones) to their initial state.
                    //   2. _updateAnimation — re-applies enabled
                    //      animation states + computes derived
                    //      transforms. Higher-level than calling
                    //      Animation::apply ourselves and handles
                    //      empty-track and missing-mask edge cases.
                    //   3. _updateTransforms — extra push to make
                    //      TagPoint-attached entities catch up.
                    // #521: an applied Pose-Library pose HOLDS its bones
                    // (manual control + zeroed blend mask). reset(true)
                    // resets ALL bones including manual ones, and the
                    // masked-out clip then contributes nothing — so the
                    // held pose would snap to BIND (the "pose blinks then
                    // reverts to T-pose" bug). A held pose is already the
                    // authoritative skeleton state, so just push derived
                    // transforms and skip the reset/re-apply.
                    if (poseLib && poseLib->hasHeldBones(ent)) {
                        skel->_notifyManualBonesDirty();
                        skel->_updateTransforms();
                        return;
                    }
                    // reset(true) discards manual control, so never run it on
                    // a skeleton some other selected entity is holding.
                    skel->reset(true);
                    skel->_notifyManualBonesDirty();
                    ent->_updateAnimation();
                    // _updateAnimation correctly skips disabled
                    // animation states, leaving bones at bind pose
                    // when no animation is active — that's what the
                    // user expects (e.g. baking from a T-pose view
                    // should keep the T-pose). Don't second-guess
                    // it: an enabled-but-paused state still applies
                    // through _updateAnimation at its current time.
                    skel->_updateTransforms();
                }
            }
        });
    });

    // QML Properties Panel (replaces old Transform tab with modern collapsible inspector)
    {
        registerEditorQmlTypes();
        connect(MeshLodController::instance(), &MeshLodController::exportLodsRequested,
                this, [this](const QString& format) {
            // Defer via singleShot so QML's event processing finishes before the
            // native file picker opens (required on macOS to avoid invisible dialog).
            QTimer::singleShot(0, this, [this, format]() {
                QString dir = EditorDialogs::pick(this, EditorDialogs::Selection::Folder, "Export LOD levels to directory", QDir::homePath());
                if (!dir.isEmpty())
                    MeshLodController::instance()->doExportLods(format, dir);
            });
        });
        // Layered material preview (#610).
        // Skel Slice D (#558): skin weight painting.
        connect(IsometricSpritesController::instance(), &IsometricSpritesController::outputPathPickRequested,
                this, [this](const QString &startPath) {
            QTimer::singleShot(0, this, [this, startPath]() {
                SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                              QStringLiteral("Isometric sprite save dialog requested"));
                const QString seed = IsometricSpritesController::normalizedSaveSeed(startPath);

                const QString chosen = EditorDialogs::pick(this, EditorDialogs::Selection::Save, tr("Save isometric sprite sheet"), seed,
                    tr("PNG image (*.png)"));
                SentryReporter::addBreadcrumb(
                    chosen.isEmpty() ? QStringLiteral("ui.action") : QStringLiteral("file.export"),
                    chosen.isEmpty() ? QStringLiteral("Isometric sprite save dialog cancelled")
                                     : QStringLiteral("Isometric sprite save dialog accepted: %1")
                                           .arg(chosen));
                emit IsometricSpritesController::instance()->outputPathPicked(chosen);
            });
        });
        connect(LipsyncController::instance(), &LipsyncController::browseRequested,
                this, [this]() {
            QTimer::singleShot(0, this, [this]() {
                const QString path = EditorDialogs::pick(this, EditorDialogs::Selection::Open, tr("Select Speech Audio"), QString(),
                    tr("Audio (*.wav);;All Files (*)"));
                SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                    path.isEmpty() ? QStringLiteral("lipsync.browseCancelled")
                                   : QStringLiteral("lipsync.browse"));
                if (!path.isEmpty())
                    LipsyncController::instance()->generateAsync(path);
            });
        });
        connect(HdrEnvironmentController::instance(), &HdrEnvironmentController::browseRequested,
                this, [this]() {
            QTimer::singleShot(0, this, [this]() {
                auto* hdrCtrl = HdrEnvironmentController::instance();
                const QString path = EditorDialogs::pick(this, EditorDialogs::Selection::Open, tr("Select HDR Environment"),
                    hdrCtrl->browseStartDirectory(),
                    tr("HDR Images (*.hdr *.exr);;All Files (*)"));
                SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                              path.isEmpty()
                                                  ? QStringLiteral("hdr.browseCancelled")
                                                  : QStringLiteral("hdr.browseAccepted=%1")
                                                        .arg(QFileInfo(path).fileName()));
                hdrCtrl->completeBrowseFromDialog(path);
            });
        });
        connect(LatticeController::instance(), &LatticeController::saveLatticeRequested,
                this, [this]() {
            QTimer::singleShot(0, this, [this]() {
                const QString path = EditorDialogs::pick(this, EditorDialogs::Selection::Save, tr("Save Lattice"), QString(),
                    tr("Lattice (*.lattice.json);;JSON (*.json);;All Files (*)"));
                if (path.isEmpty()) return;
                LatticeController::instance()->saveLatticeToFile(path);
            });
        });
        connect(LatticeController::instance(), &LatticeController::loadLatticeRequested,
                this, [this]() {
            QTimer::singleShot(0, this, [this]() {
                const QString path = EditorDialogs::pick(this, EditorDialogs::Selection::Open, tr("Load Lattice"), QString(),
                    tr("Lattice (*.lattice.json *.json);;All Files (*)"));
                if (path.isEmpty()) return;
                LatticeController::instance()->loadLatticeFromFile(path);
            });
        });
        connect(PoseLibrary::instance(), &PoseLibrary::exportLibraryRequested,
                this, [this]() {
            QTimer::singleShot(0, this, [this]() {
                const QString path = EditorDialogs::pick(this, EditorDialogs::Selection::Save, tr("Export Pose Library"),
                    QString(),
                    tr("Pose Library (*.poselib);;All Files (*)"));
                if (path.isEmpty()) {
                    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                                  QStringLiteral("poselib.exportCancelled"));
                    return;
                }
                const bool ok = PoseLibrary::instance()->savePoseLibraryForSelection(path);
                SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                    QStringLiteral("poselib.export%1=%2")
                        .arg(ok ? QStringLiteral("Saved") : QStringLiteral("Failed"),
                             QFileInfo(path).fileName()));
            });
        });
        connect(PoseLibrary::instance(), &PoseLibrary::importLibraryRequested,
                this, [this]() {
            QTimer::singleShot(0, this, [this]() {
                const QString path = EditorDialogs::pick(this, EditorDialogs::Selection::Open, tr("Import Pose Library"),
                    QString(),
                    tr("Pose Library (*.poselib);;All Files (*)"));
                if (path.isEmpty()) {
                    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                                  QStringLiteral("poselib.importCancelled"));
                    return;
                }
                const bool ok = PoseLibrary::instance()->loadPoseLibraryForSelection(path);
                SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                    QStringLiteral("poselib.import%1=%2")
                        .arg(ok ? QStringLiteral("Loaded") : QStringLiteral("Failed"),
                             QFileInfo(path).fileName()));
            });
        });

        // Same image provider the detached editor window uses — serves the
        // live paint buffer as a QImage view (no PNG encode, no base64).
        // Without this the Inspector thumbnail had to PNG-encode + reload
        // a brand-new data URI per refresh, which visibly blinked the
        // thumbnail during a paint stroke.
        engine()->addImageProvider(
            QStringLiteral("paintbuffer"), new PaintBufferImageProvider());

#ifdef ENABLE_AUTO_UPDATER
        connect(UpdaterController::instance(), &UpdaterController::showDialogRequested,
                this, [this](bool runCheck) { showUpdaterDialog(runCheck); });
        connect(UpdaterController::instance(), &UpdaterController::backgroundUpdateAvailable,
                this, [this](const QString& version) { showUpdateToast(version); });
#ifndef QTMESH_UNIT_TESTS
        QTimer::singleShot(5000, this, []() {
            UpdaterController::instance()->checkForUpdatesInBackground();
        });
#endif
#endif

    }

    {
        m_welcomeController = WelcomeScreenController::instance();
        m_welcomeController->setMainWindow(this);

        // Connect controller signals to MainWindow actions
        connect(m_welcomeController, &WelcomeScreenController::requestOpenFile,
                this, [this](const QString& path) {
            if (QFileInfo::exists(path)) {
                addToRecentFiles(path);
                if (path.endsWith(".scene.glb") || path.endsWith(".scene.gltf"))
                    MeshImporterExporter::sceneImporter(path);
                else
                    mUriList.append(path);
            }
        });
        connect(m_welcomeController, &WelcomeScreenController::requestOpenFileDialog,
                this, &MainWindow::on_actionImport_triggered);
        connect(m_welcomeController, &WelcomeScreenController::requestNewScene,
                this, []() {
            Manager::getSingleton()->CreateEmptyScene();
        });

    }


    // AI Chat — first on the contextual rail in every mode (before Add Primitive).
    auto aiChatButton = new QAction(this);
    aiChatButton->setText("\u2728");  // ✨
    aiChatButton->setToolTip(tr("Open AI Chat"));
    connect(aiChatButton, &QAction::triggered, this, [this]() {
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                      QStringLiteral("Toolbar: Open AI Chat"));
        if (rootObject()) rootObject()->setProperty("chatOpen", true);
    });
    m_railActions.append(aiChatButton);
    aiChatButton->setObjectName("modeAnyAiChatAction");

    auto addPrimitiveAction = new QAction(this);
    addPrimitiveAction->setIcon(QIcon(":/icones/cube.png"));
    addPrimitiveAction->setToolTip(tr("Add Primitive"));

    auto addPrimitiveMenu = new EditorMenu(this);

    auto pAddCube       = new QAction(QIcon(":/icones/cube.png"),tr("Cube"), addPrimitiveAction);
    auto pAddSphere     = new QAction(QIcon(":/icones/sphere.png"),tr("Sphere"), addPrimitiveAction);
    auto pAddPlane      = new QAction(QIcon(":/icones/square.png"),tr("Plane"), addPrimitiveAction);
    auto pAddCylinder   = new QAction(QIcon(":/icones/cylinder.png"),tr("Cylinder"), addPrimitiveAction);
    auto pAddCone       = new QAction(QIcon(":/icones/cone.png"),tr("Cone"), addPrimitiveAction);
    auto pAddTorus      = new QAction(QIcon(":/icones/torus.png"),tr("Torus"), addPrimitiveAction);
    // TODO add correct icon for tube and polish the existing ones
    auto pAddTube       = new QAction(QIcon(":/icones/torus.png"),tr("Tube"), addPrimitiveAction);
    auto pAddCapsule    = new QAction(QIcon(":/icones/capsule.png"),tr("Capsule"), addPrimitiveAction);
    auto pAddIcoSphere  = new QAction(QIcon(":/icones/sphere.png"),tr("IcoSphere"), addPrimitiveAction);
    auto pAddRoundedBox = new QAction(QIcon(":/icones/roundedbox.png"),tr("Rounded Box"), addPrimitiveAction);
    auto pAddSpring     = new QAction(QIcon(":/icones/spring.png"),tr("Spring"), addPrimitiveAction);

    addPrimitiveMenu->addAction(pAddCube);
    addPrimitiveMenu->addAction(pAddSphere);
    addPrimitiveMenu->addAction(pAddPlane);
    addPrimitiveMenu->addAction(pAddCylinder);
    addPrimitiveMenu->addAction(pAddCone);
    addPrimitiveMenu->addAction(pAddTorus);
    addPrimitiveMenu->addAction(pAddTube);
    addPrimitiveMenu->addAction(pAddCapsule);
    addPrimitiveMenu->addAction(pAddIcoSphere);
    addPrimitiveMenu->addAction(pAddRoundedBox);
    addPrimitiveMenu->addAction(pAddSpring);

    // Scene objects of the DCC-parity epic (#821): created here, edited in their own mode sections.
    addPrimitiveMenu->addSeparator();
    auto pAddText = addPrimitiveMenu->addAction(tr("3D Text…"));
    auto pAddCurve = addPrimitiveMenu->addAction(tr("Curve"));
    auto pAddCamera = addPrimitiveMenu->addAction(tr("Camera (frames selection)"));
    connect(pAddText, &QAction::triggered, this, [this]() {
        SentryReporter::addBreadcrumb("ui.action", "Add: 3D Text");
        EditorDialogs::open(this, "EditorText");
    });
    connect(pAddCurve, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Add: Curve");
        DccToolsController::instance()->createDefaultCurve();
    });
    connect(pAddCamera, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Add: Camera");
        DccToolsController::instance()->createCameraFramingSelection();
    });

    // Blockouts: rough shapes built from boxes (houses, vehicles, props, a
    // humanoid). Plain editable meshes; select one and use it as the shape
    // guide of an image-to-3D generation (AI: Image -> 3D, TRELLIS.2).
    addPrimitiveMenu->addSeparator();
    EditorMenu* blockoutMenu = addPrimitiveMenu->addMenu(tr("Blockouts"));

    QMap<QString, EditorMenu*> blockoutCategories;
    for (const ShapeGuide::PresetInfo& p : ShapeGuide::presets()) {
        EditorMenu*& cat = blockoutCategories[p.category];
        if (!cat)
            cat = blockoutMenu->addMenu(p.category);
        QAction* a = cat->addAction(p.label);
        a->setToolTip(p.hint);
        const QString id = p.id;
        connect(a, &QAction::triggered, this, [id] {
            if (MeshGenController* mg = MeshGenController::instance())
                mg->insertGuidePreset(id);
        });
    }

    EditorMenu::attach(addPrimitiveAction, addPrimitiveMenu);
    m_railActions.append(addPrimitiveAction);
    addPrimitiveAction->setObjectName("modeObjectPrimitiveAction");

    auto addLightAction = new QAction(this);
    addLightAction->setText(QStringLiteral("\u2600"));
    addLightAction->setToolTip(tr("Add Light"));
    auto addLightMenu = new EditorMenu(this);
    auto addDirectional = addLightMenu->addAction(tr("Directional Light"));
    auto addPoint = addLightMenu->addAction(tr("Point Light"));
    auto addSpot = addLightMenu->addAction(tr("Spot Light"));
    addLightMenu->addSeparator();
    auto addDirectionalViewport = addLightMenu->addAction(tr("Directional at Viewport Center"));
    auto addPointViewport = addLightMenu->addAction(tr("Point at Viewport Center"));
    auto addSpotViewport = addLightMenu->addAction(tr("Spot at Viewport Center"));

    connect(addDirectional, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                      QStringLiteral("Add directional light"));
        LightsController::instance()->addDirectionalLight();
    });
    connect(addPoint, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                      QStringLiteral("Add point light"));
        LightsController::instance()->addPointLight();
    });
    connect(addSpot, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                      QStringLiteral("Add spot light"));
        LightsController::instance()->addSpotLight();
    });
    connect(addDirectionalViewport, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                      QStringLiteral("Add directional light at viewport"));
        LightsController::instance()->addDirectionalLightAtViewport();
    });
    connect(addPointViewport, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                      QStringLiteral("Add point light at viewport"));
        LightsController::instance()->addPointLightAtViewport();
    });
    connect(addSpotViewport, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                      QStringLiteral("Add spot light at viewport"));
        LightsController::instance()->addSpotLightAtViewport();
    });
    addLightMenu->addSeparator();
    EditorMenu* presetRigMenu = addLightMenu->addMenu(tr("Preset Rig…"));
    for (const QString& rigId : LightRigLibrary::rigIds())
    {
        QAction* rigAction = presetRigMenu->addAction(LightRigLibrary::displayNameForId(rigId));
        connect(rigAction, &QAction::triggered, this, [rigId]() {
            SentryReporter::addBreadcrumb(
                QStringLiteral("ui.action"),
                QStringLiteral("Apply preset rig from toolbar: %1").arg(rigId));
            SceneLightingController::instance()->applyRig(rigId, true);
        });
    }

    EditorMenu::attach(addLightAction, addLightMenu);
    m_railActions.append(addLightAction);
    addLightAction->setObjectName("modeObjectLightAction");

    // Topology tools — toolbar shortcuts for Extrude / Bevel. They
    // delegate to the same EditModeController actions the Inspector
    // buttons used to trigger, and enable/disable themselves based on
    // the current edit-mode state so the Inspector can be slimmed down.
    //
    auto* editCtrlForTopo = EditModeController::instance();

    auto addRailButton = [this](const QString& text,
                                              const QString& tooltip,
                                              const QString& actionObjectName,
                                              const std::function<void()>& triggered) {
        auto* action = new QAction(text, this);
        action->setObjectName(actionObjectName);
        action->setToolTip(tooltip);
        connect(action, &QAction::triggered, this, triggered);
        m_railActions.append(action);
        return action;
    };

    addRailButton(
        QStringLiteral("D"),
        tr("Show Dope Sheet"),
        QStringLiteral("modeAnimationDopeSheetAction"),
        [this]() {
            SentryReporter::addBreadcrumb("ui.action", "Rail: Dope Sheet");
            revealBottomTool("dopeSheet");
        });

    addRailButton(
        QStringLiteral("C"),
        tr("Show Curve Editor"),
        QStringLiteral("modeAnimationCurveEditorAction"),
        [this]() {
            SentryReporter::addBreadcrumb("ui.action", "Rail: Curve Editor");
            revealBottomTool("curveEditor");
        });

    addRailButton(
        QStringLiteral("UV"),
        tr("Open UV Editor"),
        QStringLiteral("modeUVEditorAction"),
        []() {
            SentryReporter::addBreadcrumb("ui.action", "Rail: UV Editor");
            EditorModeController::instance()->setCurrentMode(
                EditorModeController::MaterialMode);
            UVEditorController::instance()->openEditorWindow();
        });

    addRailButton(
        QStringLiteral("\u2713"),
        tr("Validate selected mesh"),
        QStringLiteral("modeValidationRunAction"),
        []() {
            SentryReporter::addBreadcrumb("ui.action", "Rail: Validate Mesh");
            MeshValidator::instance()->validate();
        });

    // Extrude: face mode only.
    auto extrudeAction = new QAction(this);
    extrudeAction->setText("\u2B06");  // ⬆ (extrude = push outward)
    const QString extrudeShortcutLabel =
#ifdef Q_OS_MACOS
        QStringLiteral("Cmd+E");
#else
        QStringLiteral("Ctrl+E");
#endif
    extrudeAction->setToolTip(tr("Extrude selected faces (%1)").arg(extrudeShortcutLabel));
    // On successful extrude, auto-switch to the Translate tool so the
    // user can immediately move the freshly-extruded geometry.
    connect(extrudeAction, &QAction::triggered, this, [this]() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Extrude");
        auto* c = EditModeController::instance();
        if (c->extrudeSelection()) {
            setTransformState(TransformOperator::TS_TRANSLATE);
        }
    });
    m_railActions.append(extrudeAction);
    extrudeAction->setObjectName("modeEditExtrudeAction");

    // Bevel: edge OR vertex mode.
    auto bevelAction = new QAction(this);
    bevelAction->setText("\u25E2");  // ◢ (cut corner)
    const QString bevelShortcutLabel =
#ifdef Q_OS_MACOS
        QStringLiteral("Cmd+B");
#else
        QStringLiteral("Ctrl+B");
#endif
    bevelAction->setToolTip(tr("Bevel selected edges / vertices (%1)").arg(bevelShortcutLabel));
    connect(bevelAction, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Bevel");
        EditModeController::instance()->bevelSelection();
    });
    m_railActions.append(bevelAction);
    bevelAction->setObjectName("modeEditBevelAction");

    // Knife: opens a multi-point cut session. Available in edit mode
    // regardless of selection component (vertex/edge/face), because
    // the knife's own hit-test snaps to geometry.
    auto knifeAction = new QAction(this);
    knifeAction->setText(QStringLiteral("\u2702"));  // ✂ scissors
    knifeAction->setToolTip(tr("Knife — place cut points, Enter to commit, Esc to cancel (K)"));
    connect(knifeAction, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Knife");
        auto* c = EditModeController::instance();
        // Pressing the button while a session is already open commits
        // it — matches the bevel button pattern (click = open / commit).
        if (c->knifeSessionActive()) c->commitKnife();
        else                         c->beginKnife();
    });
    m_railActions.append(knifeAction);
    knifeAction->setObjectName("modeEditKnifeAction");

    // Merge: vertex-mode-only collapse of the current selection. Drops a
    // small popup so the user can pick the survivor target (Center / First
    // / Last / By Distance) without having to memorise a four-key chord.
    auto mergeAction = new QAction(this);
    mergeAction->setText(QStringLiteral("\u2A00"));   // ⨀ circled-dot — fuse
    mergeAction->setToolTip(tr("Merge vertices… — collapse selection (M)"));

    auto mergeMenu = new EditorMenu(this);
    auto* actAtCenter   = mergeMenu->addAction(tr("At Center"));
    auto* actAtFirst    = mergeMenu->addAction(tr("At First"));
    auto* actAtLast     = mergeMenu->addAction(tr("At Last"));
    mergeMenu->addSeparator();
    auto* actByDistance = mergeMenu->addAction(tr("By Distance"));
    EditorMenu::attach(mergeAction, mergeMenu);

    auto runMerge = [](int (EditModeController::*op)(), const char* label) {
        SentryReporter::addBreadcrumb("ui.action",
            QString("Toolbar: Merge %1").arg(label));
        auto* c = EditModeController::instance();
        const int removed = (c->*op)();
        Q_UNUSED(removed); // status reporting handled by Sentry breadcrumb for now
    };
    connect(actAtCenter, &QAction::triggered, this, [runMerge]() {
        runMerge(&EditModeController::mergeAtCenter, "At Center");
    });
    connect(actAtFirst, &QAction::triggered, this, [runMerge]() {
        runMerge(&EditModeController::mergeAtFirst, "At First");
    });
    connect(actAtLast, &QAction::triggered, this, [runMerge]() {
        runMerge(&EditModeController::mergeAtLast, "At Last");
    });
    connect(actByDistance, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Merge By Distance");
        EditModeController::instance()->mergeByDistance(1e-4f);
    });
    m_railActions.append(mergeAction);
    mergeAction->setObjectName("modeEditMergeAction");

    // Delete / Dissolve: works in any selection mode. The dropdown lets
    // the user pick "Delete" (remove element + adjacent geometry) or
    // "Dissolve" (remove element while keeping the surrounding region
    // watertight). Bound to X (delete) and Ctrl+X / Cmd+X (dissolve).
    auto deleteAction = new QAction(this);
    deleteAction->setText(QStringLiteral("\u2715"));  // ✕ (cross — destructive)
    const QString deleteShortcutLabel =
#ifdef Q_OS_MACOS
        QStringLiteral("X / Cmd+X");
#else
        QStringLiteral("X / Ctrl+X");
#endif
    deleteAction->setToolTip(tr("Delete / Dissolve selection (%1)").arg(deleteShortcutLabel));

    auto deleteMenu = new EditorMenu(this);
    auto* actDelete   = deleteMenu->addAction(tr("Delete"));
    auto* actDissolve = deleteMenu->addAction(tr("Dissolve"));
    EditorMenu::attach(deleteAction, deleteMenu);

    connect(actDelete, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Delete");
        EditModeController::instance()->deleteSelection();
    });
    connect(actDissolve, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Dissolve");
        EditModeController::instance()->dissolveSelection();
    });
    m_railActions.append(deleteAction);
    deleteAction->setObjectName("modeEditDeleteAction");

    // Subdivide: dropdown with two modes.
    //  - Standard: 1-to-4 triangle split on the selected faces/edges
    //    (what was always there).
    //  - Catmull-Clark: whole-mesh subdivide-surface step. Always
    //    produces quads regardless of input topology.
    auto subdivideAction = new QAction(this);
    subdivideAction->setText(QStringLiteral("\u229E"));  // ⊞ box-plus, evokes a 4-cell split
    subdivideAction->setToolTip(tr("Subdivide… (Standard / Catmull-Clark)"));
    auto subdivideMenu = new EditorMenu(this);
    auto* actSubStandard = subdivideMenu->addAction(tr("Standard (1-to-4 split, selected faces)"));
    auto* actSubCC = subdivideMenu->addAction(tr("Catmull-Clark (whole mesh, smoothed quads)"));
    EditorMenu::attach(subdivideAction, subdivideMenu);

    connect(actSubStandard, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Subdivide (standard)");
        EditModeController::instance()->subdivideSelection();
    });
    connect(actSubCC, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Subdivide (Catmull-Clark)");
        EditModeController::instance()->subdivideCatmullClarkAll();
    });
    m_railActions.append(subdivideAction);
    subdivideAction->setObjectName("modeEditSubdivideAction");

    // Modeling shortcuts (#821 T3). Thickness / mirror settings live in the Edit Mode "Modeling" section.
    auto insetAction = new QAction(this);
    insetAction->setText(QStringLiteral("\u25A3"));  // white square containing black small square
    insetAction->setToolTip(tr("Inset selected faces: move the mouse to size it (right = thickness, up = depth), click or Enter to commit, Esc to cancel"));
    connect(insetAction, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Inset");
        auto* c = EditModeController::instance();
        // Interactive: move the mouse in the viewport to size it (click/Enter commit, Esc cancel).
        // A second press, or no usable face selection, falls back to the one-shot numeric inset.
        if (c->insetSessionActive()) c->commitInset();
        else if (!c->beginInset(false)) c->insetSelection(c->insetThickness(), 0.0, false);
    });
    m_railActions.append(insetAction);
    insetAction->setObjectName("modeEditInsetAction");

    auto bridgeAction = new QAction(this);
    bridgeAction->setText(QStringLiteral("\u2550"));  // double horizontal line
    bridgeAction->setToolTip(tr("Bridge two selected edge loops"));
    connect(bridgeAction, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Bridge");
        EditModeController::instance()->bridgeSelectedLoops(1);
    });
    m_railActions.append(bridgeAction);
    bridgeAction->setObjectName("modeEditBridgeAction");

    auto solidifyAction = new QAction(this);
    solidifyAction->setText(QStringLiteral("\u25A4"));  // square with horizontal fill
    solidifyAction->setToolTip(tr("Solidify: give the mesh wall thickness (Modeling section; 0 = automatic)"));
    connect(solidifyAction, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Solidify");
        EditModeController::instance()->solidifyMesh(EditModeController::instance()->solidifyThickness());
    });
    m_railActions.append(solidifyAction);
    solidifyAction->setObjectName("modeEditSolidifyAction");

    // Fill: vertex mode (3-4+ verts → triangle / fan) or edge mode (closed
    // boundary loop → fan-triangulated cap, useful for capping holes).
    auto fillAction = new QAction(this);
    fillAction->setText(QStringLiteral("\u25C6"));  // ◆ filled diamond — "fill"
    fillAction->setToolTip(tr("Fill selected vertices / edge loop (F)"));
    connect(fillAction, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Fill");
        EditModeController::instance()->fillSelection();
    });
    m_railActions.append(fillAction);
    fillAction->setObjectName("modeEditFillAction");

    // Loop cut: edge mode only — pick one edge, the op walks the
    // perpendicular ring of quads and bisects each one.
    auto loopCutAction = new QAction(this);
    loopCutAction->setText(QStringLiteral("\u25EB"));  // ◫ square with a vertical cut — "loop cut"
    loopCutAction->setToolTip(tr("Loop Cut (Ctrl+R) — bisect quads perpendicular to the selected edge"));
    connect(loopCutAction, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Loop Cut");
        EditModeController::instance()->loopCutSelection();
    });
    m_railActions.append(loopCutAction);
    loopCutAction->setObjectName("modeEditLoopCutAction");

    // UV seam mark/clear (edge mode — issue #462).
    auto markSeamAction = new QAction(this);
    markSeamAction->setText(QStringLiteral("\u2691"));  // ⚑ flag: mark
    markSeamAction->setToolTip(tr("Mark UV Seam on selected edges"));
    connect(markSeamAction, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Mark UV Seam");
        EditModeController::instance()->markSeamOnSelection();
    });
    m_railActions.append(markSeamAction);
    markSeamAction->setObjectName("modeEditMarkSeamAction");

    auto clearSeamAction = new QAction(this);
    clearSeamAction->setText(QStringLiteral("\u2690"));  // ⚐ empty flag: clear
    clearSeamAction->setToolTip(tr("Clear UV Seam on selected edges"));
    connect(clearSeamAction, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Clear UV Seam");
        EditModeController::instance()->clearSeamOnSelection();
    });
    m_railActions.append(clearSeamAction);
    clearSeamAction->setObjectName("modeEditClearSeamAction");

    // Convert to Quads: walks the mesh and merges coplanar adjacent
    // triangle pairs into n-gon quads. Useful when an imported tri
    // mesh blocks loop cut / n-gon-aware bevel.
    auto convertToQuadsAction = new QAction(this);
    convertToQuadsAction->setText(QStringLiteral("\u25A6"));  // ▦ — "tessellated/quad grid"
    convertToQuadsAction->setToolTip(tr("Convert to Quads — merge coplanar triangle pairs into quads"));
    connect(convertToQuadsAction, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Convert to Quads");
        EditModeController::instance()->convertToQuads();
    });
    m_railActions.append(convertToQuadsAction);
    convertToQuadsAction->setObjectName("modeEditConvertToQuadsAction");

    // Vertex paint: toggle on main click; arrow opens brush settings (color, radius, strength).
    auto makeVertexPaintBrushIcon = []() -> QIcon {
        // Do not rely on SVG icon plugins being present in packaged builds.
        // Paint a small green brush icon that matches the topology tool theme.
        constexpr int kSize = 18;
        QPixmap pm(kSize, kSize);
        pm.fill(Qt::transparent);

        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QColor accent(0x7A, 0xBD, 0x2A);      // matches topo selected state
        const QColor accentDark(0x58, 0x8F, 0x1E);
        const QColor metal(0xC8, 0xCF, 0xDB);
        const QColor metalDark(0x8B, 0x93, 0xA1);

        // Handle
        p.setPen(QPen(accentDark, 2.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(13.8, 3.3), QPointF(7.1, 10.0));

        // Ferrule
        p.setPen(QPen(metalDark, 2.2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(6.7, 10.4), QPointF(5.1, 12.0));

        // Bristles (filled)
        QPainterPath tip;
        tip.moveTo(3.4, 12.1);
        tip.lineTo(5.7, 13.3);
        tip.lineTo(4.1, 16.1);
        tip.lineTo(1.9, 14.9);
        tip.closeSubpath();
        p.fillPath(tip, metal);
        p.setPen(QPen(accent, 1.0));
        p.drawPath(tip);

        return QIcon(pm);
    };

    auto* vertexPaintAction = new QAction(this);
    vertexPaintAction->setCheckable(true);
    vertexPaintAction->setIcon(makeVertexPaintBrushIcon());
    vertexPaintAction->setToolTip(tr("Paint brush"));
    rootContext()->setContextProperty("brushHost", this);

    // The brush button is a tool selector. The paint-mode
    // master toggle is the Off/Vertex/Texture switch in the right
    // panel. Toolbar buttons
    // only pick which tool the user is using. Clicking the brush
    // button selects ToolPaint (or no-ops if it was already
    // selected).
    connect(vertexPaintAction, &QAction::triggered, this, [vertexPaintAction]() {
        vertexPaintAction->setChecked(true);
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: tool = Paint");
        TexturePaintController::instance()->setBrushTool(
            static_cast<int>(TexturePaintController::ToolPaint));
    });
    // Tool button reflects "this tool is selected" rather than "paint
    // mode is on" — matches the wand button's pattern.
    auto syncPaintBtnChecked = [vertexPaintAction]() {
        const bool selected =
            TexturePaintController::instance()->brushTool()
                == static_cast<int>(TexturePaintController::ToolPaint);
        vertexPaintAction->setChecked(selected);
    };
    syncPaintBtnChecked();
    connect(TexturePaintController::instance(),
            &TexturePaintController::brushToolChanged, this, syncPaintBtnChecked);

    m_railActions.append(vertexPaintAction);
    vertexPaintAction->setObjectName("modeMaterialPaintBrushAction");

    // Sculpt brush (#821 T6a): a viewport tool, so it lives on the rail; brush settings are in
    // the Object-mode "Sculpt Brush" section.
    auto sculptAction = new QAction(this);
    sculptAction->setText(QStringLiteral("\u270E"));  // lower right pencil
    sculptAction->setToolTip(tr("Sculpt brush: drag over the selected static mesh (settings in the Sculpt Brush section)"));
    sculptAction->setCheckable(true);
    connect(sculptAction, &QAction::triggered, this, [this, sculptAction]() {
        SentryReporter::addBreadcrumb("ui.action", "Toolbar: Sculpt");
        // The brush only takes presses in the Select tool: leave Translate/Rotate/Scale when arming it.
        if (sculptAction->isChecked()) setTransformState(TransformOperator::TS_SELECT);
        SculptController::instance()->setEnabled(sculptAction->isChecked());
    });
    connect(SculptController::instance(), &SculptController::changed, this, [sculptAction]() {
        sculptAction->setChecked(SculptController::instance()->enabled());
    });
    m_railActions.append(sculptAction);
    sculptAction->setObjectName("modeEditSculptAction");
    // Entering vertex editing owns the vertex buffers: the brush disarms.
    connect(EditModeController::instance(), &EditModeController::editModeChanged, this, []() {
        if (EditModeController::instance()->isEditModeActive()) SculptController::instance()->setEnabled(false);
    });

    // Wand (smart-select) toolbar button. Lives directly under the
    // paint brush so the user can swap between "paint" and "magic-
    // wand select" without leaving the toolbar. Click toggles between
    // the Paint tool and the Wand tool — paint stays the default
    // when the button is unchecked.
    //
    // Icon is drawn in two QIcon modes: green (Normal) and dimmed
    // grey (Disabled) — matching the green / grey rhythm of the
    // surrounding topology buttons.
    auto paintWand = [](QPixmap& pm, const QColor& color) {
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(3.0, 15.0), QPointF(13.5, 4.5));
        p.setBrush(color);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(14.4, 3.6), 2.1, 2.1);  // tip ball
        p.drawEllipse(QPointF(3.0, 15.0), 1.2, 1.2);  // handle nub
    };
    auto makeWandIcon = [paintWand]() -> QIcon {
        constexpr int kSize = 18;
        QPixmap onPm(kSize, kSize);
        paintWand(onPm, QColor(0x7B, 0xBD, 0x2A));  // green, matches topology buttons
        QPixmap offPm(kSize, kSize);
        paintWand(offPm, QColor(0xB8, 0xB8, 0xB8)); // grey for disabled
        QIcon icon;
        icon.addPixmap(onPm,  QIcon::Normal,   QIcon::Off);
        icon.addPixmap(onPm,  QIcon::Active,   QIcon::Off);
        icon.addPixmap(onPm,  QIcon::Selected, QIcon::Off);
        icon.addPixmap(onPm,  QIcon::Normal,   QIcon::On);
        icon.addPixmap(offPm, QIcon::Disabled, QIcon::Off);
        icon.addPixmap(offPm, QIcon::Disabled, QIcon::On);
        return icon;
    };

    auto* wandAction = new QAction(this);
    wandAction->setCheckable(true);
    wandAction->setIcon(makeWandIcon());
    wandAction->setToolTip(tr("Smart-select (Wand)\n"
                              "Click a region to select pixels of similar color.\n"
                              "Drag horizontally while clicking to widen / narrow.\n"
                              "Click outside the mesh to clear the selection.\n"
                              "Available for texture and vertex painting."));

    auto syncWandChecked = [wandAction]() {
        const bool wandActive =
            TexturePaintController::instance()->brushTool()
                == static_cast<int>(TexturePaintController::ToolSmartSelect);
        wandAction->setChecked(wandActive);
    };
    // The disabled icon comes from QIcon's Disabled mode pixmap added
    // in makeWandIcon, so the grey state matches the other toolbar
    // buttons' disabled treatment.
    auto syncWandEnabled = [wandAction]() {
        auto* tpc = TexturePaintController::instance();
        const bool canWand = tpc->texturePaintEnabled()
            && (tpc->paintTarget() == static_cast<int>(TexturePaintController::TargetTexture)
                || tpc->paintTarget() == static_cast<int>(TexturePaintController::TargetVertex));
        wandAction->setEnabled(canWand);
        if (!canWand && wandAction->isChecked()) {
            // Auto-uncheck so the next paint-mode re-entry starts clean.
            wandAction->setChecked(false);
            tpc->setBrushTool(static_cast<int>(TexturePaintController::ToolPaint));
        }
    };
    syncWandChecked();
    syncWandEnabled();

    connect(wandAction, &QAction::triggered, this, [](bool on) {
        auto* tpc = TexturePaintController::instance();
        const int newTool = on
            ? static_cast<int>(TexturePaintController::ToolSmartSelect)
            : static_cast<int>(TexturePaintController::ToolPaint);
        tpc->setBrushTool(newTool);
        // Make sure paint mode is on while the user is reaching for
        // the wand — otherwise the toolbar toggle does nothing visible.
        if (on)
            tpc->setTexturePaintEnabled(true);
        SentryReporter::addBreadcrumb("ui.action",
            QStringLiteral("Toolbar: Wand %1").arg(on ? "on" : "off"));
    });
    connect(TexturePaintController::instance(),
            &TexturePaintController::brushToolChanged, this, syncWandChecked);
    connect(TexturePaintController::instance(),
            &TexturePaintController::texturePaintChanged, this, syncWandEnabled);
    connect(TexturePaintController::instance(),
            &TexturePaintController::paintTargetChanged, this, syncWandEnabled);
    connect(EditorModeController::instance(), &EditorModeController::modeChanged, this, syncWandEnabled);

    m_railActions.append(wandAction);
    wandAction->setObjectName("modeMaterialWandAction");

    // Per-tool toolbar buttons (Bucket / Eraser / Eyedropper / Smudge)
    // below the wand. Same green-active / grey-disabled treatment as
    // the wand. Each is a TexturePaintController tool selector — it
    // doesn't enable paint mode; the Off/Vertex/Texture switch in
    // the right panel is the master gate.
    struct ToolButtonEntry {
        int tool;
        const char* label;
        const char* objectName;
        std::function<void(QPainter&, const QColor&)> paint;
    };

    // Drawing helpers. Same green/grey palette as the wand, drawn at
    // 18x18 — keep the icons high-contrast and silhouette-distinct so
    // users can pick them out in a vertical column without reading
    // tooltips.
    const std::vector<ToolButtonEntry> tools = {
        {
            static_cast<int>(TexturePaintController::ToolFill),
            "Bucket", "modeMaterialBucketAction",
            [](QPainter& p, const QColor& c) {
                // Bucket: trapezoid body + handle, with a paint drip.
                p.setPen(QPen(c, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p.setBrush(Qt::NoBrush);
                QPainterPath bucket;
                bucket.moveTo(3.5, 6.5);
                bucket.lineTo(14.5, 6.5);
                bucket.lineTo(13.5, 14.5);
                bucket.lineTo(4.5, 14.5);
                bucket.closeSubpath();
                p.drawPath(bucket);
                // Rim
                p.drawLine(QPointF(2.8, 6.5), QPointF(15.2, 6.5));
                // Handle arc
                p.drawArc(QRectF(5.5, 2.5, 7, 5), 30 * 16, 120 * 16);
                // Drip
                p.setBrush(c);
                p.setPen(Qt::NoPen);
                p.drawEllipse(QPointF(11.5, 10.5), 1.5, 2.0);
            }
        },
        {
            static_cast<int>(TexturePaintController::ToolErase),
            "Eraser", "modeMaterialEraserAction",
            [](QPainter& p, const QColor& c) {
                // Eraser block: rounded rect with a diagonal split
                // between the rubber and the metal ferrule.
                p.setPen(QPen(c, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p.setBrush(Qt::NoBrush);
                p.save();
                p.translate(9, 9);
                p.rotate(-30);
                p.drawRoundedRect(QRectF(-6, -3, 12, 6), 1.5, 1.5);
                // Inner ferrule line
                p.drawLine(QPointF(0, -3), QPointF(0, 3));
                p.restore();
            }
        },
        {
            static_cast<int>(TexturePaintController::ToolColorPicker),
            "Pick", "modeMaterialPickAction",
            [](QPainter& p, const QColor& c) {
                // Eyedropper: long diagonal pipette + bulb.
                p.setPen(QPen(c, 1.8, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(QPointF(3.0, 15.0), QPointF(10.0, 8.0));
                p.setBrush(c);
                p.setPen(Qt::NoPen);
                // Bulb (top end)
                p.save();
                p.translate(13, 5);
                p.rotate(45);
                p.drawRoundedRect(QRectF(-3, -2, 6, 4), 1, 1);
                p.restore();
                // Drip tip
                p.drawEllipse(QPointF(3.0, 15.0), 1.1, 1.1);
            }
        },
        {
            static_cast<int>(TexturePaintController::ToolSmudge),
            "Smudge", "modeMaterialSmudgeAction",
            [](QPainter& p, const QColor& c) {
                // Smudge: finger-tip outline + wavy smear trail.
                p.setPen(QPen(c, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p.setBrush(Qt::NoBrush);
                // Finger pad as a rotated tear-drop
                QPainterPath finger;
                finger.moveTo(12, 4);
                finger.cubicTo(14, 6, 14, 10, 11, 12);
                finger.cubicTo(8, 13, 6, 10, 8, 8);
                finger.cubicTo(9, 6, 11, 4, 12, 4);
                p.drawPath(finger);
                // Smear trail
                QPainterPath smear;
                smear.moveTo(3, 14);
                smear.cubicTo(5, 12, 7, 16, 9, 14);
                p.drawPath(smear);
            }
        },
        {
            static_cast<int>(TexturePaintController::ToolDecal),
            "Decal", "modeMaterialDecalAction",
            [](QPainter& p, const QColor& c) {
                // Decal: a rectangle with small corner handle squares.
                p.setPen(QPen(c, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p.setBrush(Qt::NoBrush);
                p.drawRect(QRectF(4.5, 5.5, 9, 7));
                p.setBrush(c); p.setPen(Qt::NoPen);
                for (const QPointF& corner : { QPointF(4.5, 5.5), QPointF(13.5, 5.5),
                                               QPointF(13.5, 12.5), QPointF(4.5, 12.5) })
                    p.drawRect(QRectF(corner.x() - 1.2, corner.y() - 1.2, 2.4, 2.4));
            }
        }
    };

    std::vector<QAction*> toolActions;
    toolActions.reserve(tools.size());

    for (const auto& tdef : tools) {
        auto makeIcon = [paint = tdef.paint](const QColor& color) -> QPixmap {
            QPixmap pm(18, 18);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, true);
            paint(p, color);
            return pm;
        };
        const QColor green(0x7B, 0xBD, 0x2A);
        const QColor disabled(0xB8, 0xB8, 0xB8);
        QIcon icon;
        const QPixmap onPm = makeIcon(green);
        const QPixmap offPm = makeIcon(disabled);
        icon.addPixmap(onPm,  QIcon::Normal,   QIcon::Off);
        icon.addPixmap(onPm,  QIcon::Active,   QIcon::Off);
        icon.addPixmap(onPm,  QIcon::Selected, QIcon::Off);
        icon.addPixmap(onPm,  QIcon::Normal,   QIcon::On);
        icon.addPixmap(offPm, QIcon::Disabled, QIcon::Off);
        icon.addPixmap(offPm, QIcon::Disabled, QIcon::On);

        auto* btn = new QAction(this);
        btn->setCheckable(true);
        btn->setIcon(icon);
        btn->setToolTip(tr("%1 — paint tool").arg(tr(tdef.label)));

        const int targetTool = tdef.tool;
        connect(btn, &QAction::triggered, this, [btn, targetTool, label = tdef.label]() {
            SentryReporter::addBreadcrumb("ui.action",
                QStringLiteral("Toolbar: tool = %1").arg(label));
            // Decal isn't a plain brush: selecting it starts the image-pick +
            // placement session (Paint v2 Slice F #549). Other tools just switch.
            if (targetTool == static_cast<int>(TexturePaintController::ToolDecal))
                TexturePaintController::instance()->beginDecalInteractive();
            else
                TexturePaintController::instance()->setBrushTool(targetTool);
            btn->setChecked(TexturePaintController::instance()->brushTool() == targetTool);
        });

        m_railActions.append(btn);
        btn->setObjectName(tdef.objectName);
        toolActions.push_back(btn);
    }

    // Sync the per-tool button check / enabled state. Tools other than
    // Paint and Wand only make sense when paint mode is on AND target
    // is Texture (vertex paint doesn't use flood-fill, picker, etc).
    //
    // Capture toolActions AND the tool int IDs *by value* — the `tools`
    // descriptor vector is a local that disappears at the end of the
    // ctor, so binding it by reference would crash the next time the
    // user changed paint target / enable (the lambda would deref a
    // freed std::vector). Bug found mid-iteration: the Texture-button
    // click hit exactly this path.
    std::vector<int> toolIds;
    toolIds.reserve(tools.size());
    for (const auto& t : tools) toolIds.push_back(t.tool);

    auto syncToolButtons = [toolActions, toolIds]() {
        auto* tpc = TexturePaintController::instance();
        const int cur = tpc->brushTool();
        const bool canTextureTool =
            tpc->texturePaintEnabled()
            && tpc->paintTarget() == static_cast<int>(TexturePaintController::TargetTexture);
        for (size_t i = 0; i < toolActions.size() && i < toolIds.size(); ++i) {
            toolActions[i]->setChecked(cur == toolIds[i]);
            const bool vertexTool = tpc->paintTarget() == static_cast<int>(TexturePaintController::TargetVertex)
                && (toolIds[i] == static_cast<int>(TexturePaintController::ToolColorPicker)
                    || toolIds[i] == static_cast<int>(TexturePaintController::ToolFill));
            toolActions[i]->setEnabled(canTextureTool || vertexTool);
        }
    };
    syncToolButtons();
    connect(TexturePaintController::instance(),
            &TexturePaintController::brushToolChanged, this, syncToolButtons);
    connect(TexturePaintController::instance(),
            &TexturePaintController::texturePaintChanged, this, syncToolButtons);
    connect(TexturePaintController::instance(),
            &TexturePaintController::paintTargetChanged, this, syncToolButtons);
    connect(EditorModeController::instance(), &EditorModeController::modeChanged, this, syncToolButtons);

    // FG/BG color swatch widget — Photoshop / GIMP style. Two overlapping
    // rectangles showing the foreground and background colors. The user
    // can click either to open a color picker, click the small swap
    // arrow to flip them, or use the tiny "reset" indicator to put back
    // FG=black, BG=white. Toolbar-resident so it's always one click away,
    // no popup needed.
    auto* paintColorsAction = new QAction(this);
    paintColorsAction->setObjectName("modeMaterialPaintColorsAction");
    auto choosePaintColor = [this](bool background) {
        auto* edit = EditModeController::instance();
        emit colorRequested(background ? "background" : "foreground",
                            background ? edit->vertexPaintBackgroundColor() : edit->vertexPaintColor());
    };
    auto* fg = new QAction(this);
    auto* bg = new QAction(this);
    connect(fg, &QAction::triggered, this, [choosePaintColor] { choosePaintColor(false); });
    connect(bg, &QAction::triggered, this, [choosePaintColor] { choosePaintColor(true); });
    rootContext()->setContextProperty("paintColors", paintColorsAction);
    rootContext()->setContextProperty("chooseForeground", fg);
    rootContext()->setContextProperty("chooseBackground", bg);

    // The paint brush is contextual:
    //  - Material Mode → texture paint (paint into the BaseColor)
    //  - Edit Mode    → vertex paint (paint vertex colors)
    //  - Other modes  → hidden
    // Switching modes turns the previous mode's brush off so we don't
    // leave a stale checked state.
    auto refreshPaintBrushVisibility = [vertexPaintAction,
                                        paintColorsAction, wandAction,
                                        toolActions]() {
        const auto mode = EditorModeController::instance()->currentMode();
        const bool material = mode == EditorModeController::MaterialMode;
        // Paint brush lives in Material Mode only. The user chooses
        // between Vertex and Texture painting via the panel's target
        // picker; both run through TexturePaintController.
        vertexPaintAction->setVisible(material);
        vertexPaintAction->setEnabled(material);
        // FG/BG swatch stays available in Edit Mode too — vertex paint
        // runs from Edit Mode and the brush popup no longer holds a
        // color picker, so without this the user has no toolbar
        // access to the foreground color while painting vertex colors.
        const bool edit = mode == EditorModeController::EditMode;
        paintColorsAction->setVisible(material || edit);
        wandAction->setVisible(material);
        for (auto* a : toolActions)
            if (a) a->setVisible(material);
        // wandAction enabled state is driven by syncWandEnabled —
        // paint-on + target=Texture. Hide here when out of Material
        // Mode but don't overrule enabled.
        // Disable both brushes AND reset the button's checked state on
        // mode change. Without resetting the checked flag, the user's
        // next click toggles "on→off" (since we silently set the
        // controllers off but left the button visually checked).
        EditModeController::instance()->setVertexPaintEnabled(false);
        TexturePaintController::instance()->setTexturePaintEnabled(false);
        SentryReporter::addBreadcrumb(
            "ui.action",
            QStringLiteral("Mode switch: paint state reset"));
        // Reset the tool to Paint on every mode entry so the wand
        // toolbar button starts unchecked too.
        TexturePaintController::instance()->setBrushTool(
            static_cast<int>(TexturePaintController::ToolPaint));
        wandAction->setChecked(false);
    };
    refreshPaintBrushVisibility();
    connect(EditorModeController::instance(), &EditorModeController::modeChanged,
            this, refreshPaintBrushVisibility);

    // Context-aware visibility + enabled:
    //  - Hidden entirely when NOT in edit mode.
    //  - In edit mode: stay visible but only enable when the current
    //    mode matches AND the relevant element type actually has a
    //    non-empty selection.
    auto refreshTopoButtons = [extrudeAction, bevelAction, knifeAction, mergeAction, deleteAction,
                               subdivideAction, fillAction, loopCutAction, markSeamAction, clearSeamAction,
                               convertToQuadsAction, insetAction]() {
        auto* c = EditModeController::instance();
        const bool active = c->isEditModeActive();
        // Inset only makes sense on faces; a live session keeps it enabled so the button can still commit.
        insetAction->setEnabled(active && ((c->selectionMode() == 2 && c->selectedFaceCount() > 0) || c->insetSessionActive()));
        extrudeAction->setVisible(active);
        bevelAction->setVisible(active);
        knifeAction->setVisible(active);
        mergeAction->setVisible(active);
        deleteAction->setVisible(active);
        subdivideAction->setVisible(active);
        fillAction->setVisible(active);
        loopCutAction->setVisible(active);
        markSeamAction->setVisible(active);
        clearSeamAction->setVisible(active);
        convertToQuadsAction->setVisible(active);
        if (!active) return;
        const int mode = c->selectionMode();  // 0 vertex, 1 edge, 2 face
        const bool hasFaces = c->selectedFaceCount() > 0;
        const bool hasEdges = c->selectedEdgeCount() > 0;
        const bool hasVerts = c->selectedVertexCount() > 0;
        extrudeAction->setEnabled(mode == 2 && hasFaces);
        bevelAction->setEnabled((mode == 1 && hasEdges)
                             || (mode == 0 && hasVerts));
        // Knife is always enabled in edit mode; the session has its own
        // point-based hit-tests and doesn't need a pre-existing selection.
        knifeAction->setEnabled(true);
        // Merge needs a multi-vertex selection in vertex mode — the four
        // operations (Center/First/Last/ByDistance) all require ≥2 verts.
        mergeAction->setEnabled(mode == 0 && c->selectedVertexCount() >= 2);
        // Delete works in any mode; enable when the matching selection is
        // non-empty.
        deleteAction->setEnabled((mode == 0 && hasVerts)
                              || (mode == 1 && hasEdges)
                              || (mode == 2 && hasFaces));
        // Subdivide: enabled whenever in edit mode. The Standard option
        // self-gates on a face/edge selection (no-op otherwise);
        // Catmull-Clark operates on the whole mesh and never needs a
        // selection.
        subdivideAction->setEnabled(true);
        // Fill: needs ≥3 verts (vertex mode) or ≥3 edges that form a
        // closed loop (edge mode — degree check happens at apply time).
        fillAction->setEnabled((mode == 0 && c->selectedVertexCount() >= 3)
                            || (mode == 1 && c->selectedEdgeCount() >= 3));
        // Loop cut: edge mode with at least one selected edge. The op
        // uses the first selected edge as the start; multi-edge loop
        // cuts aren't in scope for the MVP.
        loopCutAction->setEnabled(mode == 1 && hasEdges);
        markSeamAction->setEnabled(mode == 1 && hasEdges);
        clearSeamAction->setEnabled(mode == 1 && hasEdges);
        // Convert to Quads: whole-mesh; disable only when EVERY submesh
        // is already n-gon canonical. Mixed meshes (some submeshes tri,
        // some quad) still qualify — the tri-only submeshes can still
        // be merged. (CodeRabbit follow-up on PR #347.)
        convertToQuadsAction->setEnabled(c->canConvertToQuads());
    };
    refreshTopoButtons();
    connect(editCtrlForTopo, &EditModeController::editModeChanged,
            this, refreshTopoButtons);
    connect(editCtrlForTopo, &EditModeController::selectionModeChanged,
            this, refreshTopoButtons);
    connect(editCtrlForTopo, &EditModeController::editSelectionChanged,
            this, refreshTopoButtons);
    // Mesh-data changes (extrude/bevel/convertToQuads/undo) flip the
    // n-gon-vs-tri state — refresh so "Convert to Quads" disables once
    // the mesh has been promoted.
    connect(editCtrlForTopo, &EditModeController::meshDataChanged,
            this, refreshTopoButtons);
    connect(EditorModeController::instance(), &EditorModeController::modeChanged,
            this, &MainWindow::updateToolRailForMode);

    setupCloudAccountStatusControl();
    updateToolRailForMode();

    for (auto* action : {pAddCube, pAddSphere, pAddPlane, pAddCylinder, pAddCone, pAddTorus, pAddTube, pAddCapsule, pAddIcoSphere, pAddRoundedBox, pAddSpring}) {
        connect(action, &QAction::triggered, this, [this, action] {
            emit primitiveRequested(action->text());
        });
    }
    m_animation = new AnimationOverlays(this);
    PropertiesPanelController::instance()->setAnimationWidget(m_animation);

    // Connect Inspector's playing state to MainWindow animation playback
    connect(PropertiesPanelController::instance(), &PropertiesPanelController::playingChanged, this, [this]() {
        setPlaying(PropertiesPanelController::instance()->isPlaying());
    });

    // Merge Animations button — enable/disable based on selection
    connect(SelectionSet::getSingleton(), &SelectionSet::selectionChanged,
            this, &MainWindow::updateMergeAnimationsButton);
    connect(SelectionSet::getSingleton(), &SelectionSet::selectionChanged,
            this, &MainWindow::updateToolRailForMode);
    connect(MeshValidator::instance(), &MeshValidator::selectionChanged,
            this, &MainWindow::updateToolRailForMode);

    // Viewport
    connect(ui->actionAdd_Viewport, SIGNAL(triggered()), this, SLOT(createEditorViewport()));
    connect(ui->actionChange_BG_Color, SIGNAL(triggered()), this, SLOT(chooseBgColor()));

    // show grid
    connect(ui->actionShow_Grid, SIGNAL(toggled(bool)),Manager::getSingleton()->getViewportGrid(),SLOT(setVisible(bool)));

    // show normals
    m_normalVisualizer = new NormalVisualizer(Manager::getSingleton()->getSceneMgr(), this);
    connect(ui->actionShow_Normals, &QAction::toggled, m_normalVisualizer, &NormalVisualizer::setVisible);

    // viewport light icons + helper gizmos (Slice D #486)
    m_lightVisualizer = new LightVisualizer(Manager::getSingleton()->getSceneMgr(), this);
    connect(ui->actionShow_Light_Icons, &QAction::toggled, m_lightVisualizer, &LightVisualizer::setIconsVisible);
    // Off by default: the sun/spot/area gizmos sit in the middle of the model and
    // end up in screenshots. `toggled` does not fire for the initial state, so
    // push it explicitly (the View menu action carries the default).
    m_lightVisualizer->setIconsVisible(ui->actionShow_Light_Icons->isChecked());
    connect(ui->actionShow_Selected_Light_Gizmo_Only,
            &QAction::toggled,
            m_lightVisualizer,
            &LightVisualizer::setSelectedGizmosOnly);

    // Sub-entity selection highlight (auto-connects to SelectionSet signals)
    SubEntityHighlight::getSingleton();

    // show mesh info overlay
    m_meshInfoOverlay = new MeshInfoOverlay(this);
    connect(ui->actionShow_Mesh_Info, &QAction::toggled, m_meshInfoOverlay, &MeshInfoOverlay::setVisible);
    // Sync menu checkmark when MCP or other code toggles the overlay directly
    connect(m_meshInfoOverlay, &MeshInfoOverlay::visibilityChanged, ui->actionShow_Mesh_Info, &QAction::setChecked);
    // Connect viewports created before the overlay existed
    for (EditorViewport* vp : m_viewports)
        connect(vp->getOgreWidget(), &OgreWidget::focusOnWidget, m_meshInfoOverlay, &MeshInfoOverlay::setActiveWidget);

    auto panel = [this](const QString& id, QAction* action, const QString& key, bool shown) {
        m_panels.insert(id, action);
        action->setCheckable(true);
        QSettings prefs;
        if (!prefs.contains(key)) prefs.setValue(key, shown);
        action->setChecked(prefs.value(key).toBool());
        connect(action, &QAction::toggled, this, [this, id, key](bool visible) {
            QSettings().setValue(key, visible);
            if (visible) revealBottomTool(id);
        });
    };
    panel("context", ui->menuView->addAction(tr("Context Panel")), "View/showContextPanel", true);
    panel("scene", ui->menuView->addAction(tr("Scene")), "View/showScene", true);
    panel("history", ui->menuView->addAction(tr("History")), "View/showHistory", true);
    panel("console", ui->menuView->addAction(tr("Console")), "View/showConsole", true);
    panel("assetBrowser", ui->actionAsset_Browser, "View/showAssetBrowser", false);
    panel("dopeSheet", ui->menuView->addAction(tr("Dope Sheet")), "View/showDopeSheet", true);
    panel("curveEditor", ui->menuView->addAction(tr("Curve Editor")), "View/showCurveEditor", true);
    m_panels["context"]->setObjectName("actionView_Context_Panel");
    m_panels["scene"]->setObjectName("actionView_Scene");
    m_panels["history"]->setObjectName("actionView_History");
    m_panels["console"]->setObjectName("actionView_Console");
    m_panels["dopeSheet"]->setObjectName("actionView_Dope_Sheet");
    m_panels["curveEditor"]->setObjectName("actionView_Curve_Editor");
    if (ui->menuView) {
        auto* uvAct = new QAction(tr("UV Editor Window…"), this);
        uvAct->setObjectName(QStringLiteral("actionView_UV_Editor_Window"));
        ui->menuView->addAction(uvAct);
        connect(uvAct, &QAction::triggered, this, []() {
            SentryReporter::addBreadcrumb("ui.action", "View: UV Editor Window");
            EditorModeController::instance()->setCurrentMode(
                EditorModeController::MaterialMode);
            UVEditorController::instance()->openEditorWindow();
        });
    }
    // Connect Browse button to a native file dialog (must be parented to MainWindow on macOS)
    connect(AssetBrowserController::instance(), &AssetBrowserController::browseRequested,
            this, [this]() {
        QTimer::singleShot(0, this, [this]() {
            QString dir = EditorDialogs::pick(this, EditorDialogs::Selection::Folder, tr("Select Asset Directory"),
                AssetBrowserController::instance()->rootPath());
            if (!dir.isEmpty())
                AssetBrowserController::instance()->setRootPath(dir);
        });
    });

    // ViewCube (3D navigation gizmo) — top-level window positioned over the active viewport
    m_viewCubeController = new ViewCubeController(this);
    m_viewCubeController->initWidget();

    connect(ui->actionShow_View_Cube, &QAction::toggled, m_viewCubeController, &ViewCubeController::setVisible);
    connect(m_viewCubeController, &ViewCubeController::visibilityChanged, ui->actionShow_View_Cube, &QAction::setChecked);

    // Connect viewports created before the ViewCube existed
    for (EditorViewport* vp : m_viewports) {
        connect(vp->getOgreWidget(), &OgreWidget::focusOnWidget,
                m_viewCubeController, &ViewCubeController::setActiveWidget);
    }

    // Activate the first viewport, then set visible
    // (setActiveWidget emits visibilityChanged which checks isVisible(),
    //  so m_visible must be true AND the widget must be visible)
    if (!m_viewports.isEmpty())
        m_viewCubeController->setActiveWidget(m_viewports.first()->getOgreWidget());
    m_viewCubeController->setVisible(true);

    for (EditorViewport* vp : m_viewports) {
        connect(vp->getOgreWidget(), &OgreWidget::focusOnWidget,
                [](OgreWidget* widget) {
                    if (auto* ctrl = HdrViewportController::getSingletonPtr())
                        ctrl->setActiveWidget(widget);
                    HdrEnvironmentController::instance()->setActiveWidget(widget);
                    ViewportLightSoloController::instance()->setActiveWidget(widget);
                MaterialPreviewState::instance()->setEditViewport(widget);
                });
    }

    // AI Settings menu
    EditorMenu* sceneMenu = ui->menuBar->addMenu(tr("&Scene"));
    sceneMenu->setObjectName("menuScene");
    EditorMenu* addLightSceneMenu = sceneMenu->addMenu(tr("Add Light"));
    addLightSceneMenu->addAction(tr("Directional Light"), this, []() {
        LightsController::instance()->addDirectionalLight();
    });
    addLightSceneMenu->addAction(tr("Point Light"), this, []() {
        LightsController::instance()->addPointLight();
    });
    addLightSceneMenu->addAction(tr("Spot Light"), this, []() {
        LightsController::instance()->addSpotLight();
    });
    addLightSceneMenu->addSeparator();
    addLightSceneMenu->addAction(tr("Directional at Viewport Center"), this, []() {
        LightsController::instance()->addDirectionalLightAtViewport();
    });
    addLightSceneMenu->addAction(tr("Point at Viewport Center"), this, []() {
        LightsController::instance()->addPointLightAtViewport();
    });
    addLightSceneMenu->addAction(tr("Spot at Viewport Center"), this, []() {
        LightsController::instance()->addSpotLightAtViewport();
    });
    addLightSceneMenu->addSeparator();
    EditorMenu* scenePresetRigMenu = addLightSceneMenu->addMenu(tr("Preset Rig…"));
    for (const QString& rigId : LightRigLibrary::rigIds())
    {
        QAction* rigAction = scenePresetRigMenu->addAction(LightRigLibrary::displayNameForId(rigId));
        connect(rigAction, &QAction::triggered, this, [rigId]() {
            SentryReporter::addBreadcrumb(
                QStringLiteral("ui.action"),
                QStringLiteral("Apply preset rig from menu: %1").arg(rigId));
            SceneLightingController::instance()->applyRig(rigId, true);
        });
    }

    EditorMenu* aiMenu = ui->menuBar->addMenu(tr("&AI"));
    aiMenu->setObjectName("menuAI");
    QAction* aiChatAction = aiMenu->addAction(QIcon(":/icones/ai.png"), tr("AI Chat..."));
    aiChatAction->setObjectName("actionAIChatDock");
    connect(aiChatAction, &QAction::triggered, this, [this]() {
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                      QStringLiteral("AI menu: Open AI Chat"));
        if (rootObject()) rootObject()->setProperty("chatOpen", true);
    });
    aiMenu->addSeparator();
    QAction* aiSettingsAction = aiMenu->addAction(tr("AI Model Settings..."));
    connect(aiSettingsAction, &QAction::triggered, this, &MainWindow::showAIModelSettings);

    QAction* mcpSettingsAction = aiMenu->addAction(tr("MCP Server Settings..."));
    connect(mcpSettingsAction, &QAction::triggered, this, &MainWindow::showMCPSettings);

#ifdef ENABLE_AUTO_UPDATER
    ui->actionVerify_Update->setText(tr("Check for Updates..."));
#else
    ui->menuHelp->removeAction(ui->actionVerify_Update);
#endif

    // Keyboard Shortcuts reference in Help menu
    QAction* shortcutsAction = ui->menuHelp->addAction(tr("Keyboard Shortcuts"));
    shortcutsAction->setObjectName("actionKeyboardShortcuts");
    shortcutsAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Slash));
    connect(shortcutsAction, &QAction::triggered, this, [this]() {
        SentryReporter::addBreadcrumb("ui.action", "Help > Keyboard Shortcuts opened");

        auto* view = new QQuickView(engine(), this);
        view->setParent(nullptr);
        view->setTransientParent(this);
        view->setFlags(Qt::Dialog);
        view->setResizeMode(QQuickView::SizeRootObjectToView);
        view->setMinimumSize(QSize(520, 560));
        view->resize(view->minimumSize());
        view->setTitle(tr("Keyboard Shortcuts"));
        view->setSource(QUrl("qrc:/ShortcutReference/ShortcutReference.qml"));
        connect(view, &QWindow::visibleChanged, view, [view](bool open) {
            if (!open) view->deleteLater();
        });
        view->show();
    });

    // Preferences dialog (Edit > Preferences, Ctrl+,)
    connect(ui->actionPreferences, &QAction::triggered, this, [this]() {
        SentryReporter::addBreadcrumb("ui.action", "Edit > Preferences opened");

        auto* view = new QQuickView(engine(), this);
        view->setParent(nullptr);
        view->setTransientParent(this);
        view->setFlags(Qt::Dialog);
        view->setResizeMode(QQuickView::SizeRootObjectToView);
        view->setMinimumSize(QSize(480, 520));
        view->resize(view->minimumSize());
        view->setTitle(tr("Preferences"));
        view->setSource(QUrl("qrc:/PreferencesDialog/PreferencesDialog.qml"));
        connect(view, &QWindow::visibleChanged, view, [view](bool open) {
            if (!open) view->deleteLater();
        });
        view->show();
    });

    // Send Feedback (#701)
    QAction* sendFeedbackAction = ui->menuHelp->addAction(tr("Send Feedback..."));
    sendFeedbackAction->setObjectName(QStringLiteral("actionSendFeedback"));
    connect(sendFeedbackAction, &QAction::triggered, this, [this]() {
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                      QStringLiteral("Help > Send Feedback"));
        showSendFeedbackDialog({});
    });

    // Crash reporting toggle in Help menu
    ui->menuHelp->addSeparator();
    QAction* crashReportAction = ui->menuHelp->addAction(tr("Send Crash Reports"));
    crashReportAction->setObjectName("actionCrashReports");
    crashReportAction->setCheckable(true);
    crashReportAction->setChecked(SentryReporter::isEnabled());
    connect(crashReportAction, &QAction::toggled, this, [this](bool checked) {
        SentryReporter::setEnabled(checked);
        if (checked) {
            EditorDialogs::notify(this, QObject::tr("Crash Reporting"),
                QObject::tr("Crash reporting will be enabled on next launch."));
        }
    });

    // Initialize LLMManager after the window is up — starting the worker thread
    // during initToolBar competes with Ogre + QML startup on the main thread.
    QTimer::singleShot(0, this, []() { LLMManager::instance(); });

    // Image-to-3D (epic #764) lives in the Object-mode "Mode Tools" panel
    // (qml/PropertiesPanel.qml → MeshGenController), not a Tools-menu item.

#ifdef ENABLE_PS1_RIP
    EditorMenu *toolsMenu = ui->menuBar->addMenu(tr("&Tools"));
    toolsMenu->setObjectName(QStringLiteral("menuTools"));
    EditorMenu *experimentalMenu = toolsMenu->addMenu(tr("Experimental"));
    QAction *ps1RipAction = experimentalMenu->addAction(tr("PS1 Runtime Ripper…"));
    ps1RipAction->setObjectName(QStringLiteral("actionPS1RuntimeRipper"));
    connect(ps1RipAction, &QAction::triggered, this, []() {
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                      QStringLiteral("Tools > Experimental > PS1 Runtime Ripper"));
        PS1RipSessionWindow::showSession(nullptr);
    });
#endif
}

void MainWindow::setupCloudAccountStatusControl()
{
    // Sign-in/out may happen on any surface (account button, Welcome screens,
    // Cloud dialogs); keep every account view and the Cloud session in step.
    connect(QtMeshId::instance(), &QtMeshId::sessionChanged, this, [this]() {
        if (m_cloudSession && !CloudCredentialStore::hasSession()) {
            m_cloudSession->deleteLater();
            m_cloudSession = nullptr;
            // A listing still in flight on that session will never report back
            // (its callback drops results once the session is gone): reset the
            // state its handler would have reset, or uploads stay blocked.
            if (m_cloudUploadListingInFlight) {
                m_cloudUploadListingInFlight = false;
                m_cloudUploadProgress->hideProgress();
                showMessage({});
            }
        }
        updateCloudAuthActions();
    });
    updateCloudAuthActions();
    updateCloudUploadActionState();

    // Gamification (#796): one restrained toast on unlock, and the one-time
    // non-blocking consent prompt the first time an event would be recorded.
    auto* gamify = GamificationManager::instance();
    connect(gamify, &GamificationManager::achievementsUnlocked, this,
            [this](const QVariantList& achievements) {
                EditorDialogs::open(nullptr, "EditorAchievements", {{"achievements", achievements}});
            });
    connect(gamify, &GamificationManager::consentPromptRequested, this, [this]() {
        EditorDialogs::open(this, "EditorPrompt", {
            {"title", tr("Sync your QtMesh progress?")},
            {"message", tr("Track milestones on your QtMesh Cloud profile? Only feature names, counts "
                           "and numeric metrics are sent. Your models, textures and file names stay local. "
                           "You can change this in Preferences.")},
            {"buttons", QStringList{tr("Enable sync"), tr("Not now")}}, {"consent", true}
        });
    });

    // Contextual feedback prompt (#1058). The churn question is whether a
    // one-time user left because they FINISHED or because they got STUCK —
    // those look identical in retention data, so the wording has to separate
    // them rather than ask a generic "how's it going".
    connect(FeedbackPromptController::instance(),
            &FeedbackPromptController::promptRequested, this,
            [this](FeedbackPromptController::Trigger trigger) {
        auto* ctrl = FeedbackPromptController::instance();

        QString message;
        switch (trigger) {
        case FeedbackPromptController::Trigger::ImportFailure:
            message = tr("That import didn't work. Want to tell us what happened?");
            break;
        case FeedbackPromptController::Trigger::ExportFailure:
            message = tr("That export didn't work. Want to tell us what happened?");
            break;
        case FeedbackPromptController::Trigger::FirstExport:
            message = tr("You just exported your first model — did it come out the way "
                               "you wanted?");
            break;
        case FeedbackPromptController::Trigger::SessionNoExport:
            message = tr("Did you get what you came for today?");
            break;
        case FeedbackPromptController::Trigger::FirstImport:
            message = tr("How is QtMesh Editor working out so far?");
            break;
        }
        auto* prompt = EditorDialogs::window(this, "EditorPrompt", {
            {"title", tr("How did that go?")},
            {"message", message + tr("\n\nNo model content or file names are sent.")},
            {"buttons", QStringList{tr("Got what I needed"), tr("Something didn't work"), tr("Not now")}}
        });
        if (!prompt) return;
        connect(prompt, &QWindow::visibleChanged, this, [this, prompt, ctrl](bool visible) {
            if (visible) return;
            const int choice = prompt->property("choice").toInt();
            prompt->deleteLater();
            if (choice == 0) ctrl->reportPositive();
            else if (choice == 1) {
                ctrl->reportNegative();
                showSendFeedbackDialog(ctrl->prefillForLastTrigger());
            } else ctrl->reportDismissed();
        });
        prompt->show();
    });

    // The session trigger has to fire while the window is still up: closeEvent
    // calls QGuiApplication::quit() (and _exit() on macOS), so a prompt raised
    // there would never be seen. Poll instead — the controller itself decides
    // whether anything is warranted, and stops after one prompt per session.
    auto* feedbackSessionTimer = new QTimer(this);
    feedbackSessionTimer->setInterval(60 * 1000);
    connect(feedbackSessionTimer, &QTimer::timeout, this, []() {
        FeedbackPromptController::instance()->evaluateSession();
    });
    feedbackSessionTimer->start();
}

void MainWindow::updateCloudAuthActions()
{
    // Picks up changes made outside QtMeshId (legacy migration, API-key login).
    QtMeshId::instance()->refresh();
    GamificationManager::instance()->handleSessionChanged();
    updateCloudUploadActionState();
}

void MainWindow::updateCloudUploadActionState()
{
    const bool hasAsset = !primaryCloudAssetPath().isEmpty()
        || !Manager::getSingleton()->getEntities().isEmpty();
    if (m_cloudUploadMenuAction) {
        m_cloudUploadMenuAction->setEnabled(hasAsset);
        m_cloudUploadMenuAction->setToolTip(hasAsset
            ? tr("Upload the current asset and its dependencies to QtMesh Cloud")
            : tr("Open a model first"));
    }
}

void MainWindow::showSendFeedbackDialog(const FeedbackPrefill& prefill)
{
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                  QStringLiteral("Send Feedback dialog opened"));

    QStringList intro;
    if (!prefill.relatedFormat.isEmpty())
        intro << (prefill.relatedOperation == "export" ? tr("Export failed for %1.") : tr("Import failed for %1."))
                     .arg(prefill.relatedFormat);
    if (!prefill.errorMessage.isEmpty()) intro << prefill.errorMessage;
    if (!prefill.relatedOperation.isEmpty() || !prefill.errorMessage.isEmpty())
        FeedbackDiagnostics::setOperationContext(prefill.relatedOperation, prefill.relatedFormat,
                                                 prefill.errorCode, prefill.errorMessage);
    QSettings prefs;
    std::unique_ptr<QQuickWindow> dialog(EditorDialogs::window(this, "EditorFeedback", {
        {"anonymous", !SentryReporter::anonymousInstallationId().isEmpty()},
        {"initialType", prefill.type}, {"initialMessage", intro.join('\n')},
        {"initialDiagnostics", prefs.value("Feedback/includeDiagnostics", true)},
        {"initialContact", prefs.value("Feedback/contactAllowed", true)},
        {"website", QUrl(QStringLiteral(QTMESH_CLOUD_WEB_URL "/#/feedback"))}
    }));
    while (EditorDialogs::exec(dialog.get())) {
        dialog->setProperty("choice", -1);
        const auto session = CloudCredentialStore::loadSession();
        QtMeshCloudClient::FeedbackSubmission submission;
        if (!session.hasToken()) {
            submission.anonymousInstallationId = SentryReporter::anonymousInstallationId();
            if (submission.anonymousInstallationId.isEmpty()) {
                dialog->setProperty("failure", tr("Sign in before sending feedback."));
                continue;
            }
        }
        submission.type = dialog->property("feedbackType").toString();
        submission.rating = dialog->property("rating").toString();
        submission.message = dialog->property("message").toString().trimmed();
        if (submission.message.isEmpty() || submission.message.size() > 4000) continue;
        submission.relatedOperation = prefill.relatedOperation;
        submission.relatedFormat = prefill.relatedFormat;
        submission.includeDiagnostics = dialog->property("includeDiagnostics").toBool();
        submission.contactAllowed = dialog->property("contactAllowed").toBool();
        if (submission.includeDiagnostics)
            submission.diagnosticsJson = FeedbackDiagnostics::collectDiagnostics(true);
        const auto result = QtMeshCloudClient::submitFeedback(session.token, submission);
        if (!result.ok) {
            dialog->setProperty("failure", result.userMessage.isEmpty() ? result.errorString : result.userMessage);
            continue;
        }
        prefs.setValue("Feedback/includeDiagnostics", submission.includeDiagnostics);
        prefs.setValue("Feedback/contactAllowed", submission.contactAllowed);
        SentryReporter::captureTelemetryEvent("feedback.submitted", {
            {"feedback_id", result.id}, {"feedback_type", submission.type},
            {"rating", submission.rating}, {"related_operation", submission.relatedOperation},
            {"file_format", submission.relatedFormat}, {"anonymous", !session.hasToken()},
            {"message_length", submission.message.size()}
        });
        FeedbackPromptController::instance()->reportSubmitted(submission.category);
        EditorDialogs::notify(this, tr("Thank you"), tr("Your feedback was sent to the QtMesh team."));
        break;
    }
}

void MainWindow::signInToQtMeshCloud()
{
    // The device-code flow lives in QtMeshId so the Welcome screens share it.
    if (!QtMeshId::instance()->signIn(nullptr))
        return;
    EditorDialogs::notify(this, tr("QtMesh ID"),
                             tr("Signed in with QtMesh ID as %1.")
                                 .arg(QtMeshId::instance()->displayName()));
}

void MainWindow::signOutOfQtMeshCloud()
{
    QtMeshId::instance()->signOut();
    EditorDialogs::notify(this, tr("QtMesh ID"), tr("Signed out of QtMesh ID."));
}

QtMeshCloudSession* MainWindow::cloudSessionForToken(const QString& token)
{
    if (m_cloudSession && m_cloudSession->bearerToken() != token) {
        m_cloudSession->deleteLater();
        m_cloudSession = nullptr;
    }
    if (!m_cloudSession)
        m_cloudSession = new QtMeshCloudSession(token, this);
    return m_cloudSession;
}

void MainWindow::showCloudProjectsDialog()
{
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                  QStringLiteral("My Cloud Projects dialog requested"));

    if (!CloudCredentialStore::hasSession()) {
        const bool choice = EditorDialogs::confirm(this, tr("QtMesh Cloud"),
            tr("Sign in to QtMesh Cloud to view your projects?"));
        if (!choice)
            return;
        signInToQtMeshCloud();
        if (!CloudCredentialStore::hasSession())
            return;
    }

    openCloudProjectsQmlDialog();
}

void MainWindow::showMarketplaceDialog()
{
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                  QStringLiteral("Asset Library dialog requested"));

    if (m_marketplaceWindow) {
        if (auto* window = qobject_cast<QQuickWindow*>(m_marketplaceWindow)) {
            QMetaObject::invokeMethod(window, "open");
            return;
        }
    }

    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    auto* engine = new QQmlApplicationEngine(this);
    m_marketplaceEngine = engine;
    engine->addImportPath(QStringLiteral("qrc:/"));
    engine->addImportPath(QLibraryInfo::path(QLibraryInfo::QmlImportsPath));

    qmlRegisterSingletonType<PropertiesPanelController>(
        "PropertiesPanel", 1, 0, "PropertiesPanelController",
        [](QQmlEngine* eng, QJSEngine*) -> QObject* {
            return PropertiesPanelController::qmlInstance(eng, nullptr);
        });
    qmlRegisterSingletonType<MarketplaceController>(
        "Marketplace", 1, 0, "MarketplaceController",
        [](QQmlEngine* eng, QJSEngine*) -> QObject* {
            return MarketplaceController::qmlInstance(eng, nullptr);
        });

    connect(engine, &QQmlApplicationEngine::objectCreated, this,
            [this, engine](QObject* obj, const QUrl&) {
                if (!obj) {
                    engine->deleteLater();
                    m_marketplaceEngine = nullptr;
                    return;
                }
                m_marketplaceWindow = obj;
                if (auto* window = qobject_cast<QQuickWindow*>(obj)) {
                    connect(window, &QQuickWindow::visibleChanged, this,
                            [this, window, engine](bool visible) {
                                if (visible || m_marketplaceWindow != window)
                                    return;
                                m_marketplaceWindow = nullptr;
                                m_marketplaceEngine = nullptr;
                                engine->deleteLater();
                            });
                    QMetaObject::invokeMethod(window, "open");
                }
            });

    engine->load(QUrl(QStringLiteral("qrc:/Marketplace/MarketplaceDialog.qml")));
}

void MainWindow::openCloudProjectsQmlDialog(const QString& ownerSlug, const QString& projectSlug)
{
    if (m_cloudProjectsWindow) {
        if (auto* window = qobject_cast<QQuickWindow*>(m_cloudProjectsWindow)) {
            QMetaObject::invokeMethod(window, "open", Q_ARG(QVariant, ownerSlug),
                                      Q_ARG(QVariant, projectSlug));
            window->show();
            window->raise();
            window->requestActivate();
        }
        return;
    }

    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    auto* engine = new QQmlApplicationEngine(this);
    m_cloudProjectsEngine = engine;
    engine->addImportPath(QStringLiteral("qrc:/"));
    engine->addImportPath(QLibraryInfo::path(QLibraryInfo::QmlImportsPath));

    qmlRegisterSingletonType<PropertiesPanelController>(
        "PropertiesPanel", 1, 0, "PropertiesPanelController",
        [](QQmlEngine* eng, QJSEngine*) -> QObject* {
            return PropertiesPanelController::qmlInstance(eng, nullptr);
        });
    qmlRegisterSingletonType<CloudProjectsController>(
        "CloudProjects", 1, 0, "CloudProjectsController",
        [](QQmlEngine* eng, QJSEngine*) -> QObject* {
            return CloudProjectsController::qmlInstance(eng, nullptr);
        });

    connect(engine, &QQmlApplicationEngine::objectCreated, this,
            [this, engine, ownerSlug, projectSlug](QObject* obj, const QUrl&) {
                if (!obj) {
                    engine->deleteLater();
                    m_cloudProjectsEngine = nullptr;
                    return;
                }

                m_cloudProjectsWindow = obj;
                if (auto* window = qobject_cast<QQuickWindow*>(obj)) {
                    connect(window, &QQuickWindow::visibleChanged, this,
                            [this, window, engine](bool visible) {
                                if (visible || m_cloudProjectsWindow != window)
                                    return;
                                m_cloudProjectsWindow = nullptr;
                                m_cloudProjectsEngine = nullptr;
                                engine->deleteLater();
                            });

                    QMetaObject::invokeMethod(window, "open", Q_ARG(QVariant, ownerSlug),
                                              Q_ARG(QVariant, projectSlug));
                    window->show();
                    window->raise();
                    window->requestActivate();
                }
            });

    engine->load(QUrl(QStringLiteral("qrc:/CloudProjects/CloudProjectsDialog.qml")));
}

void MainWindow::closeCloudProjectsQmlDialog()
{
    CloudProjectsController::instance()->closeProjectFiles();
    if (auto* window = qobject_cast<QQuickWindow*>(m_cloudProjectsWindow))
        window->close();
}

void MainWindow::uploadFilesToQtMeshCloud()
{
    SentryReporter::addBreadcrumb(QStringLiteral("cloud.upload"),
                                  QStringLiteral("QtMesh Cloud upload requested"));

    if (!CloudCredentialStore::hasSession()) {
        const bool choice = EditorDialogs::confirm(this, tr("QtMesh Cloud Upload"),
            tr("Sign in to QtMesh Cloud before uploading?"));
        if (!choice)
            return;
        signInToQtMeshCloud();
        if (!CloudCredentialStore::hasSession())
            return;
    }

    const QString mainAssetPath = primaryCloudAssetPath();
    if (mainAssetPath.isEmpty()) {
        EditorDialogs::notify(this, tr("QtMesh Cloud Upload"),
                                 tr("Open a model first, then upload it with its dependencies."));
        return;
    }

    const QString token = CloudCredentialStore::loadSession().token;
    if (token.isEmpty()) {
        EditorDialogs::notify(this, tr("QtMesh Cloud Upload"),
                             tr("The saved QtMesh Cloud session is empty. Sign in again."));
        updateCloudAuthActions();
        return;
    }

    if (m_cloudUploadListingInFlight) {
        showMessage(tr("Cloud upload already in progress…"), 3000);
        return;
    }
    m_cloudUploadListingInFlight = true;

    showMessage(tr("Loading cloud projects…"), 0);
    m_cloudUploadProgress->start(tr("Loading cloud projects…"), 1);

    QtMeshCloudSession* session = cloudSessionForToken(token);
    disconnect(session, &QtMeshCloudSession::projectsListed, this, nullptr);
    QPointer<MainWindow> self(this);
    connect(session, &QtMeshCloudSession::projectsListed, this,
            [self, token, mainAssetPath](const QList<QtMeshCloudClient::ProjectSummary>& projects,
                                         const QString& listError, const QString&, bool) {
                if (!self)
                    return;

                self->m_cloudUploadListingInFlight = false;
                self->m_cloudUploadProgress->hideProgress();
                self->showMessage({});

                if (!listError.isEmpty()) {
                    EditorDialogs::notify(self, MainWindow::tr("QtMesh Cloud Upload"),
                                         MainWindow::tr("Could not load your cloud projects.\n\n%1")
                                             .arg(listError));
                    return;
                }
                if (projects.isEmpty()) {
                    EditorDialogs::notify(self, MainWindow::tr("QtMesh Cloud Upload"),
                        MainWindow::tr("You do not have any cloud projects yet. Create a project on "
                                 "QtMesh Cloud first, then upload files into it."));
                    return;
                }

                if (!CloudCredentialStore::hasSession()) {
                    EditorDialogs::notify(self, MainWindow::tr("QtMesh Cloud Upload"),
                                         MainWindow::tr("Your QtMesh Cloud session expired. Sign in again."));
                    self->updateCloudAuthActions();
                    return;
                }
                const QString currentToken = CloudCredentialStore::loadSession().token;
                if (currentToken.isEmpty() || currentToken != token) {
                    EditorDialogs::notify(self, MainWindow::tr("QtMesh Cloud Upload"),
                                         MainWindow::tr("Your QtMesh Cloud session changed while loading "
                                                  "projects. Sign in again and retry."));
                    self->updateCloudAuthActions();
                    return;
                }

                QStringList choices;
                for (const auto& project : projects) {
                    const auto path = project.ownerSlug + "/" + project.projectSlug;
                    choices.append(project.name.isEmpty() ? path : project.name + " (" + path + ")");
                }
                QVariantList files;
                for (const auto& entry : DependencyResolver::detect(mainAssetPath)) {
                    files.append(QVariantMap{{"path", entry.absolutePath}, {"exists", entry.exists},
                        {"selected", entry.checkedByDefault}, {"reference", entry.referencedBy}});
                }
                std::unique_ptr<QQuickWindow> dialog(EditorDialogs::window(self, "EditorUpload", {
                    {"account", storedCloudDisplayName()}, {"projects", choices},
                    {"asset", mainAssetPath}, {"files", files}
                }));
                if (!EditorDialogs::exec(dialog.get())) return;
                const int index = dialog->property("choice").toInt();
                if (index < 0 || index >= projects.size()) return;
                const auto& selectedProject = projects.at(index);
                CloudPackageUploadRequest request;
                request.mainAssetPath = mainAssetPath;
                request.selectedAbsolutePaths = dialog->property("selectedFiles").toStringList();
                request.projectName = selectedProject.name.isEmpty() ? selectedProject.projectSlug : selectedProject.name;
                request.ownerSlug = selectedProject.ownerSlug;
                request.projectSlug = selectedProject.projectSlug;
                request.createNewProject = false;
                request.runLocalScan = dialog->property("scan").toBool();

                self->startCloudPackageUpload(self->cloudSessionForToken(currentToken), request);
            },
            Qt::SingleShotConnection);

    session->listProjects();
}

void MainWindow::startCloudPackageUpload(QtMeshCloudSession* session,
                                         const CloudPackageUploadRequest& request)
{
    if (!session)
        return;

    disconnect(session, &QtMeshCloudSession::uploadProgress, this, nullptr);
    disconnect(session, &QtMeshCloudSession::uploadFinished, this, nullptr);
    disconnect(session, &QtMeshCloudSession::uploadCanceled, this, nullptr);
    disconnect(session, &QtMeshCloudSession::uploadPrepareWarning, this, nullptr);
    disconnect(m_cloudUploadProgress, &CloudUploadProgress::cancelRequested, session, nullptr);

    m_cloudUploadProgress->start(tr("Preparing QtMesh Cloud upload…"), 1);

    connect(session, &QtMeshCloudSession::uploadProgress, this,
            [this](int current, int total, const QString& fileName) {
                m_cloudUploadProgress->updateProgress(current, total, fileName);
            });
    connect(session, &QtMeshCloudSession::uploadPrepareWarning, this,
            [this](const QString& warning) {
                if (!warning.isEmpty())
                    showMessage(warning, 8000);
            });
    connect(m_cloudUploadProgress, &CloudUploadProgress::cancelRequested, session,
            &QtMeshCloudSession::cancel);

    connect(session, &QtMeshCloudSession::uploadCanceled, this, [this]() {
        m_cloudUploadProgress->finish(false, tr("Upload canceled"));
        QTimer::singleShot(3000, m_cloudUploadProgress, &CloudUploadProgress::hideProgress);
    }, Qt::SingleShotConnection);

    connect(session, &QtMeshCloudSession::uploadFinished, this,
            [this](bool ok, const QString& error, const QString& projectUrl,
                   const QString& scanStatus) {
                if (!ok) {
                    m_cloudUploadProgress->finish(false, tr("Upload failed"));
                    EditorDialogs::notify(this, tr("QtMesh Cloud Upload"),
                                         tr("Upload failed.\n\n%1").arg(error));
                    QTimer::singleShot(3000, m_cloudUploadProgress, &CloudUploadProgress::hideProgress);
                    return;
                }

                m_cloudUploadProgress->finish(true, tr("Upload complete"));
                showMessage(tr("Uploaded to QtMesh Cloud."), 5000);
                GamificationManager::noteFeature(QStringLiteral("cloud_upload"));

                const auto info = !error.isEmpty() ? error : scanStatus;
                const int choice = EditorDialogs::choose(this, tr("QtMesh Cloud Upload"),
                    tr("Upload to QtMesh Cloud completed.") + "\n" + info, projectUrl.isEmpty()
                    ? QStringList{tr("OK")} : QStringList{tr("Open in Browser"), tr("Copy Link"), tr("OK")});
                if (!projectUrl.isEmpty() && choice == 0) QDesktopServices::openUrl(QUrl(projectUrl));
                if (!projectUrl.isEmpty() && choice == 1) QGuiApplication::clipboard()->setText(projectUrl);

                QTimer::singleShot(3000, m_cloudUploadProgress, &CloudUploadProgress::hideProgress);
            },
            Qt::SingleShotConnection);

    session->uploadPackageFromAssets(request);
}

void MainWindow::setPlaying(bool playing)
{
    // Node-transform clips (#517) are SceneManager-level and play from the main
    // transport. Their "armed to play" state is the AnimationState enabled
    // flag, controlled solely by the Animations-list Enable checkbox — we must
    // NOT force it here (doing so fought the checkbox: unchecking appeared to
    // do nothing). The frame loop advances enabled node states only while
    // isPlaying; an enabled clip poses its node (locked) — uncheck it to edit.
    //
    // #521: an applied Pose-Library pose HOLDS its bones (manual control +
    // zeroed blend mask) so the pose is not wiped by Skeleton::reset or by a
    // running track. Pressing Play means the author wants the clip back, so
    // release the hold here — otherwise playback would visibly skip the
    // posed bones.
    if (playing && !isPlaying) {
        // Release EVERY pose-held entity in the scene, not just the current
        // selection: pose character A, select character B, press Play, and A
        // would otherwise keep skipAnimationStateUpdate + zeroed masks — its
        // timeline advancing while its skeleton stayed frozen.
        if (auto* poseLib = PoseLibrary::instance()) {
            if (auto* mgr = Manager::getSingletonPtr()) {
                for (Ogre::SceneNode* node : mgr->getSceneNodes()) {
                    if (!node) continue;
                    for (int i = 0; i < static_cast<int>(node->numAttachedObjects()); ++i) {
                        Ogre::MovableObject* obj = node->getAttachedObject(i);
                        if (!obj || obj->getMovableType() != "Entity") continue;
                        poseLib->releasePosedBones(static_cast<Ogre::Entity*>(obj));
                    }
                }
            }
        }
    }
    isPlaying = playing;
}

QAction* MainWindow::actionShowGrid() const
{
    return ui ? ui->actionShow_Grid : nullptr;
}

QAction* MainWindow::actionShowNormals() const
{
    return ui ? ui->actionShow_Normals : nullptr;
}

QAction* MainWindow::actionShowMeshInfo() const
{
    return ui ? ui->actionShow_Mesh_Info : nullptr;
}

QAction* MainWindow::actionShowViewCube() const
{
    return ui ? ui->actionShow_View_Cube : nullptr;
}

QAction* MainWindow::actionShowLightIcons() const
{
    return ui ? ui->actionShow_Light_Icons : nullptr;
}

void MainWindow::revealBottomTool(const QString& toolId)
{
    if (toolId == QStringLiteral("uvEditor"))
    {
        SentryReporter::addBreadcrumb("ui.action", QStringLiteral("Rail: UV Editor"));
        EditorModeController::instance()->setCurrentMode(
            EditorModeController::MaterialMode);
        UVEditorController::instance()->openEditorWindow();
        return;
    }

    if (auto* action = m_panels.value(toolId)) {
        if (!action->isChecked()) action->setChecked(true);
        else if (rootObject()) rootObject()->setProperty("activeTool", toolId);
    }
}

void MainWindow::appendConsoleLine(const QString& line)
{
    if (!m_consoleDocument)
        return;
    QTextCursor cursor(m_consoleDocument);
    cursor.movePosition(QTextCursor::End);
    if (!m_consoleDocument->isEmpty())
        cursor.insertBlock();
    cursor.insertText(line);
}

void MainWindow::createToolRail()
{
    rootContext()->setContextProperty("railTools", EditorActions::model(m_railActions, true));
}

void MainWindow::loadEditor()
{
    auto* context = rootContext();
    context->setContextProperty("editorHost", this);
    context->setContextProperty("editorMenus", ui->menuBar);
    context->setContextProperty("upload", m_cloudUploadProgress);
    context->setContextProperty("progressStats", GamificationManager::instance());
    context->setContextProperty("feedbackCommand", findChild<QAction*>("actionSendFeedback"));
    context->setContextProperty("uploadCommand", m_cloudUploadMenuAction);
    context->setContextProperty("fixedFamily", QFontDatabase::systemFont(QFontDatabase::FixedFont).family());
    context->setContextProperty("materialCommand", ui->actionMaterial_Editor);
    context->setContextProperty("inspectorCommand", ui->actionMeshEditor);
    context->setContextProperty("railCommand", ui->actionObjects_Toolbar);
    context->setContextProperty("toolsCommand", ui->actionTools_Toolbar);
    context->setContextProperty("gridCommand", actionShowGrid());
    context->setContextProperty("cubeCommand", actionShowViewCube());
    context->setContextProperty("infoCommand", actionShowMeshInfo());
    context->setContextProperty("lightsCommand", actionShowLightIcons());
    context->setContextProperty("normalsCommand", actionShowNormals());
    QVariantMap panels;
    for (auto it = m_panels.cbegin(); it != m_panels.cend(); ++it)
        panels.insert(it.key(), QVariant::fromValue(it.value()));
    context->setContextProperty("panelCommands", panels);
    QVariantList shortcuts;
    for (auto* action : findChildren<QAction*>())
        if (!action->shortcut().isEmpty()) shortcuts.append(EditorActions::model({action}));
    context->setContextProperty("editorShortcuts", shortcuts);
    setSource(QUrl("qrc:/ModeBar/EditorWindow.qml"));
    if (!rootObject()) {
        for (const auto& error : errors()) QMessageLogger().critical() << error.toString();
        throw std::runtime_error("Could not load the QML editor");
    }
    syncViewports();
    auto* doc = rootObject()->property("logDocument").value<QQuickTextDocument*>();
    if (doc) {
        m_consoleDocument = doc->textDocument();
        m_consoleDocument->setMaximumBlockCount(5000);
    }
    m_messageTimer.setSingleShot(true);
    connect(&m_messageTimer, &QTimer::timeout, this, [this] { showMessage({}); });
}

void MainWindow::showMessage(const QString& message, int timeout)
{
    m_messageTimer.stop();
    if (rootObject()) rootObject()->setProperty("message", message);
    if (timeout > 0) m_messageTimer.start(timeout);
}

void MainWindow::updateToolRailForMode()
{
    const int mode = EditorModeController::instance()->currentMode();
    const bool objectMode = mode == EditorModeController::ObjectMode;
    const bool editMode = mode == EditorModeController::EditMode;
    const bool animationMode = mode == EditorModeController::AnimationMode;
    const bool validationMode = mode == EditorModeController::ValidationMode;

    for (QAction* action : std::as_const(m_railActions)) {
        const QString name = action->objectName();
        if (name.startsWith(QStringLiteral("modeObject"))) {
            action->setVisible(objectMode);
        } else if (name == QStringLiteral("modeEditSculptAction")) {
            action->setVisible(editMode); // sculpting works on the selected mesh, with or without vertex editing
        } else if (name.startsWith(QStringLiteral("modeEdit"))) {
            action->setVisible(editMode && EditModeController::instance()->isEditModeActive());
        } else if (name.startsWith(QStringLiteral("modeAnimation"))) {
            action->setVisible(animationMode);
        } else if (name.startsWith(QStringLiteral("modeValidation"))) {
            action->setVisible(validationMode);
        } else if (name == QStringLiteral("modeAnyAiChatAction")) {
            action->setVisible(!editMode); // Edit mode has many tools of its own; the chat stays one click away elsewhere
        } else if (name.startsWith(QStringLiteral("modeAny"))) {
            action->setVisible(true);
        }

        if (name == QStringLiteral("modeValidationRunAction"))
            action->setEnabled(MeshValidator::instance()->hasSelection());
    }

    // Top Tools bar: gizmo mode + space toggle stay visible in every editor mode.
    ui->actionSelect_Object->setVisible(true);
    ui->actionTranslate_Object->setVisible(true);
    ui->actionRotate_Object->setVisible(true);
    ui->actionScale_Object->setVisible(true);
    ui->actionToggle_Transform_Space->setVisible(true);
}

// LCOV_EXCL_START — Ogre frame listener requires render loop
bool MainWindow::frameStarted(const Ogre::FrameEvent &evt)
{    return true;   }

namespace {

// Advance every enabled animation state on `ent`. The selected clip on the
// active entity goes through advanceTime() (slice-A speed + loop region);
// everything else uses speed-scaled raw addTime().
void advanceEntityStates(Ogre::Entity* ent, bool isActiveEntity,
                         const std::string& activeAnim,
                         const AnimationControlController* animCtrl,
                         double dt, double scaledDt)
{
    const auto* set = ent->getAllAnimationStates();
    if (!set) return;
    for (const auto& [key, value] : set->getAnimationStates()) {
        if (!value->getEnabled()) continue;
        if (isActiveEntity && key == activeAnim) {
            const auto   now  = static_cast<double>(value->getTimePosition());
            const double next = animCtrl->advanceTime(now, dt);
            value->setTimePosition(static_cast<float>(next));
        } else {
            value->addTime(static_cast<float>(scaledDt));
        }
    }
}

} // namespace

bool MainWindow::frameRenderingQueued(const Ogre::FrameEvent &evt)
{
    // This fires on every rendered frame, including frames that sneak in while a
    // MainWindow is still being constructed / torn down (e.g. MainWindowTest
    // rebuilds it many times under Xvfb). Guard the singletons before use — a
    // null AnimationControlController / Manager here would segfault the render
    // thread. (#517: the SceneManager-state advance below is new, so this path
    // now runs earlier in the frame than before.)
    const auto* animCtrl = AnimationControlController::instance();
    auto* manager = Manager::getSingletonPtr();
    if (!animCtrl || !manager) return true;
    const auto   dt       = static_cast<double>(evt.timeSinceLastFrame);
    const double scaledDt = dt * animCtrl->playbackSpeed();

    // Advance any in-flight pose-library time blend (#521 slice D). This runs
    // BEFORE (and independently of) the isPlaying gate on purpose: a blended
    // "apply pose" is an authoring transition, not clip playback, so it has to
    // complete whether or not the transport is running — the author is usually
    // paused while posing. Uses raw dt rather than scaledDt for the same
    // reason: the playback-speed knob belongs to clips, not to this.
    // No-op (single hash check) when nothing is blending.
    if (auto* poseLib = PoseLibrary::instance())
        poseLib->tickBlend(static_cast<float>(dt));

    // Procedural generators (#524): advance the generator clock and drive the
    // runtime targets (pose weight / light / material). Track-backed targets
    // are materialised into their clips and play with them, so they need
    // nothing here. Paused, the clock follows the timeline slider.
    if (auto* gens = AnimGeneratorManager::peek())
        gens->tick(scaledDt, isPlaying);

    // Motion graph preview (#526): the graph has its own Play/Stop and owns
    // its entity's animation states while it runs, independent of the main
    // transport (playback speed still applies).
    auto* motionGraph = MotionGraphManager::peek();
    if (motionGraph) motionGraph->tick(scaledDt);

    // Advance SceneManager-level animation states — the NodeAnimationManager's
    // transform clips (animated props/doors, #517 slice C) live here. They now
    // play from the MAIN transport like skeletal/vertex clips: setPlaying()
    // enables the selected node clip's state on Play and disables all node
    // states on pause, so gating the advance on `isPlaying` keeps a scrubbed
    // (paused-but-enabled-for-preview) clip from drifting off its frame. Entity
    // states are handled in the per-mesh loop below (also isPlaying-gated).
    if (isPlaying) {
        if (auto* sm = manager->getSceneMgr()) {
            for (const auto& [key, state] : sm->getAnimationStates()) {
                if (state && state->getEnabled())
                    state->addTime(static_cast<float>(scaledDt));
            }
        }
    }

    // Advance time for every entity that has enabled animation states.
    // Speed is global (scales dt for all states). The loop region applies only
    // to the entity+animation selected in the Animation Control panel. Gated on
    // the global Play button.
    if (!isPlaying) return true;

    auto*       blender  = AnimationBlender::instance();
    const std::string activeEntity = animCtrl->selectedEntityName().toStdString();
    const std::string activeAnim   = animCtrl->selectedAnimation().toStdString();

    for (Ogre::SceneNode* node : manager->getSceneNodes()) {
        if (!node) continue;
        for (int i = 0; i < static_cast<int>(node->numAttachedObjects()); ++i) {
            Ogre::MovableObject* obj = node->getAttachedObject(i);
            if (!obj || obj->getMovableType() != "Entity") continue;

            auto* ent = static_cast<Ogre::Entity*>(obj);
            if (motionGraph && motionGraph->drives(ent)) continue;   // the graph advances it
            const bool isActiveEntity =
                (!activeEntity.empty() && ent->getName() == activeEntity);

            // The blender owns the active entity when active — it writes all
            // weights and advances time itself. Pass raw dt so its internal
            // advanceTime() can apply playback speed + loop region.
            if (isActiveEntity && blender->apply(ent, dt)) continue;
            advanceEntityStates(ent, isActiveEntity, activeAnim, animCtrl, dt, scaledDt);
        }
    }
    return true;
}

bool MainWindow::frameEnded(const Ogre::FrameEvent &evt)
{
    if(mUriList.size())
    {
        // Auto-hide the welcome screen when a file is loaded
        if (m_welcomeController && m_welcomeController->isVisible())
            m_welcomeController->setVisible(false);

        importMeshs(mUriList);
        mUriList.clear();
    }


    // Update ViewCube orientation from camera
    if (m_viewCubeController)
        m_viewCubeController->updateOrientation();

    //Update the status bar
    QString statusMessage;

    // Transform mode
    auto* tOp = TransformOperator::getSingleton();
    switch (tOp->getTransformSpace()) {
    case TransformOperator::SPACE_WORLD: statusMessage += "World | "; break;
    case TransformOperator::SPACE_LOCAL: statusMessage += "Local | "; break;
    }

    // Selection info
    auto* sel = SelectionSet::getSingleton();
    if (sel->hasNodes())
        statusMessage += QString("Nodes: %1").arg(sel->getNodesCount());
    else if (sel->hasEntities())
        statusMessage += QString("Entities: %1").arg(sel->getEntitiesCount());
    else if (sel->hasSubEntities())
        statusMessage += QString("Submeshes: %1").arg(sel->getSubEntitiesCount());
    else
        statusMessage += "No selection";

    if (auto* root = rootObject(); root && root->property("selection") != statusMessage)
        root->setProperty("selection", statusMessage);

    return true;
}
// LCOV_EXCL_STOP

void MainWindow::duplicateSelected()
{
    SentryReporter::addBreadcrumb("ui.action", "Duplicate selected objects");

    SelectionSet* sel = SelectionSet::getSingleton();
    if (!sel || sel->getNodesCount() == 0) return;

    QList<Ogre::SceneNode*> sources = sel->getNodesSelectionList();
  if (!sources.isEmpty())
  {
    bool allLights = true;
    for (Ogre::SceneNode* src : sources)
    {
      if (!LightManager::sceneNodeIsUserLight(src))
      {
        allLights = false;
        break;
      }
    }
    if (allLights)
    {
      LightsController::instance()->duplicateSelectedLights();
      return;
    }
  }

    QList<Ogre::SceneNode*> clones;

    for (Ogre::SceneNode* src : sources) {
        Ogre::SceneNode* clone = Manager::getSingleton()->duplicateSceneNode(src);
        if (clone) clones.append(clone);
    }

    if (!clones.isEmpty()) {
        UndoManager::getSingleton()->push(new DuplicateCommand(sources, clones));

        // Select the clones instead of the originals
        sel->clearList();
        for (Ogre::SceneNode* clone : clones)
            sel->append(clone);
    }
}

void MainWindow::groupSelected()
{
    SentryReporter::addBreadcrumb("ui.action", "Group selected nodes");

    SelectionSet* sel = SelectionSet::getSingleton();
    if (!sel || sel->getNodesCount() < 2) return;

    QList<Ogre::SceneNode*> nodes = sel->getNodesSelectionList();
    Ogre::SceneNode* groupNode = Manager::getSingleton()->groupNodes(nodes);
    if (groupNode)
        UndoManager::getSingleton()->push(new GroupCommand(nodes, nullptr));
}

void MainWindow::ungroupSelected()
{
    SentryReporter::addBreadcrumb("ui.action", "Ungroup selected node");

    SelectionSet* sel = SelectionSet::getSingleton();
    if (!sel || sel->getNodesCount() != 1) return;

    Ogre::SceneNode* node = sel->getSceneNode(0);
    if (!Manager::getSingleton()->isGroupNode(node)) return;

    UndoManager::getSingleton()->push(new UngroupCommand(node));
    Manager::getSingleton()->ungroupNode(node);
}

void MainWindow::keyPressEvent(QKeyEvent *event)
{
    if (QGuiApplication::focusWindow() == this) {
        event->ignore();
        QQuickView::keyPressEvent(event);
        if (event->isAccepted()) return;
    }
    if (!inEditorMode() || (m_welcomeController && m_welcomeController->isVisible())) return;
    QtInputManager::getInstance().keyPressEvent(event);

    // Edit mode shortcuts take priority when edit mode is active
    auto* editCtrl = EditModeController::instance();

    // Interactive inset: Esc cancels, Enter commits, other keys are swallowed.
    if (editCtrl->insetSessionActive()) {
        if (event->key() == Qt::Key_Escape) editCtrl->cancelInset();
        else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) editCtrl->commitInset();
        event->accept();
        return;
    }

    // Esc cancels an active bevel session regardless of current tool.
    if (editCtrl->bevelSessionActive() && event->key() == Qt::Key_Escape) {
        SentryReporter::addBreadcrumb("ui.shortcut", "Esc — cancel bevel");
        editCtrl->cancelBevel();
        event->accept();
        return;
    }

    // Knife session: Esc cancels, Enter commits. Every other key is
    // swallowed while the session is open — otherwise selection-mode
    // shortcuts (1/2/3), Ctrl+E/B, Ctrl+A, and friends would silently
    // mutate state mid-cut and leave the user with a preview that no
    // longer matches the tool they're in. The user can't mean those
    // keys while the knife preview is on screen.
    if (editCtrl->knifeSessionActive()) {
        if (event->key() == Qt::Key_Escape) {
            SentryReporter::addBreadcrumb("ui.shortcut", "Esc — cancel knife");
            editCtrl->cancelKnife();
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            SentryReporter::addBreadcrumb("ui.shortcut", "Enter — commit knife");
            editCtrl->commitKnife();
            event->accept();
            return;
        }
        // Swallow everything else so fall-through handlers don't fire.
        event->accept();
        return;
    }

    // Paint v2 Slice F (#549): decal session — Enter commits, Esc cancels,
    // everything else is swallowed while placing/editing (mirrors the knife).
    if (TexturePaintController::instance()->decalSessionActive()) {
        if (event->key() == Qt::Key_Escape) {
            SentryReporter::addBreadcrumb("ui.shortcut", "Esc — cancel decal");
            TexturePaintController::instance()->cancelDecal();
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            SentryReporter::addBreadcrumb("ui.shortcut", "Enter — commit decal");
            TexturePaintController::instance()->commitDecal();
            event->accept();
            return;
        }
        event->accept();
        return;
    }

    // Lattice deformer: Enter applies, Esc cancels, Ctrl+A selects every
    // control point. Other keys pass through (the cage is not modal — camera
    // and tool shortcuts keep working while it is open).
    if (auto* lat = LatticeController::instance(); lat->sessionActive()) {
        if (event->key() == Qt::Key_Escape) {
            SentryReporter::addBreadcrumb("ui.shortcut", "Esc — cancel lattice");
            lat->cancelSession();
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            SentryReporter::addBreadcrumb("ui.shortcut", "Enter — apply lattice");
            lat->applySession();
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_A && (event->modifiers() & Qt::ControlModifier)) {
            lat->selectAllPoints();
            event->accept();
            return;
        }
    }

    if (editCtrl->isEditModeActive()) {
        switch (event->key()) {
        case Qt::Key_1:
            SentryReporter::addBreadcrumb("ui.shortcut", "1 — Vertex selection mode");
            editCtrl->setSelectionMode(EditModeController::VertexMode);
            event->accept();
            return;
        case Qt::Key_2:
            SentryReporter::addBreadcrumb("ui.shortcut", "2 — Edge selection mode");
            editCtrl->setSelectionMode(EditModeController::EdgeMode);
            event->accept();
            return;
        case Qt::Key_3:
            SentryReporter::addBreadcrumb("ui.shortcut", "3 — Face selection mode");
            editCtrl->setSelectionMode(EditModeController::FaceMode);
            event->accept();
            return;
        case Qt::Key_A:
            if (event->modifiers() & Qt::ControlModifier) {
                SentryReporter::addBreadcrumb("ui.shortcut", "Ctrl+A — Select All (edit mode)");
                editCtrl->selectAll();
                event->accept();
                return;
            } else if (event->modifiers() & Qt::AltModifier) {
                SentryReporter::addBreadcrumb("ui.shortcut", "Alt+A — Deselect All (edit mode)");
                editCtrl->deselectAll();
                event->accept();
                return;
            }
            break;
        case Qt::Key_E:
            // Cmd+E (Ctrl+E on Linux/Windows): Extrude selection in face/edge mode
            if (event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) {
                SentryReporter::addBreadcrumb("ui.shortcut", "Cmd+E — Extrude (edit mode)");
                editCtrl->extrudeSelection();
                event->accept();
                return;
            }
            // No modifier: fall through to rotate mode
            break;
        case Qt::Key_B:
            // Cmd+B (Ctrl+B on Linux/Windows): Bevel selection in edge mode
            if (event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) {
                SentryReporter::addBreadcrumb("ui.shortcut", "Cmd+B — Bevel (edit mode)");
                editCtrl->bevelSelection();
                event->accept();
                return;
            }
            break;
        case Qt::Key_K:
            // K: enter knife mode. No modifier required — follows the
            // Blender convention for topology tools.
            if (!(event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier))) {
                SentryReporter::addBreadcrumb("ui.shortcut", "K — Knife (edit mode)");
                editCtrl->beginKnife();
                event->accept();
                return;
            }
            break;
        case Qt::Key_M:
            // M: Merge At Center on the current vertex selection. Phase-4
            // issue spec calls this out as the headline merge gesture; the
            // other targets (First / Last / By Distance) remain on the
            // toolbar dropdown. No modifier so it doesn't collide with
            // platform shortcuts (Cmd+M minimises on macOS — guarded).
            if (!(event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier))
                && editCtrl->selectionMode() == EditModeController::VertexMode
                && editCtrl->selectedVertexCount() >= 2) {
                SentryReporter::addBreadcrumb("ui.shortcut", "M — Merge At Center (edit mode)");
                editCtrl->mergeAtCenter();
                event->accept();
                return;
            }
            break;
        case Qt::Key_X: {
            // X: delete current edit-mode selection.
            // Ctrl/Cmd+X: dissolve current selection.
            // If nothing is selected we fall through so the outer Object-
            // mode "toggle World/Local space" handler runs — same gating
            // as the toolbar's refreshTopoButtons. (CodeRabbit Minor)
            const int mode = editCtrl->selectionMode();
            const bool hasSelection =
                   (mode == EditModeController::VertexMode && editCtrl->selectedVertexCount() > 0)
                || (mode == EditModeController::EdgeMode   && editCtrl->selectedEdgeCount()   > 0)
                || (mode == EditModeController::FaceMode   && editCtrl->selectedFaceCount()   > 0);
            if (event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) {
                if (hasSelection) {
                    SentryReporter::addBreadcrumb("ui.shortcut", "Ctrl+X — Dissolve (edit mode)");
                    editCtrl->dissolveSelection();
                    event->accept();
                    return;
                }
                break;
            }
            if (!(event->modifiers() & (Qt::AltModifier | Qt::ShiftModifier))) {
                if (hasSelection) {
                    SentryReporter::addBreadcrumb("ui.shortcut", "X — Delete (edit mode)");
                    editCtrl->deleteSelection();
                    event->accept();
                    return;
                }
            }
            break;
        }
        default:
            break;
        }
    }

    switch(event->key()){
    case Qt::Key_Q:
        SentryReporter::addBreadcrumb("ui.shortcut", "Q — Select mode");
        setTransformState(TransformOperator::TS_SELECT);
       break;
    case Qt::Key_W:
        SentryReporter::addBreadcrumb("ui.shortcut", "W — Translate mode");
        setTransformState(TransformOperator::TS_TRANSLATE);
       break;
    case Qt::Key_E:
        SentryReporter::addBreadcrumb("ui.shortcut", "E — Rotate mode");
        setTransformState(TransformOperator::TS_ROTATE);
       break;
    case Qt::Key_R:
        // Ctrl+R in edit-mode + edge-selection: loop cut. Otherwise R
        // is Scale mode (Unity convention). The Ctrl modifier
        // disambiguates without disturbing the existing shortcut.
        if (event->modifiers() & Qt::ControlModifier) {
            if (editCtrl->isEditModeActive()
                && editCtrl->selectionMode() == EditModeController::EdgeMode
                && editCtrl->selectedEdgeCount() > 0) {
                // Always consume Ctrl+R when loop cut is the active
                // shortcut — even when the op short-circuits (e.g. tri
                // mesh). Falling through to Scale would silently switch
                // tools mid-loop-cut, which is what the user actually
                // pressed but isn't what they meant.
                editCtrl->loopCutSelection();
                SentryReporter::addBreadcrumb("ui.shortcut", "Ctrl+R — Loop Cut");
                event->accept();
                return;
            }
        }
        SentryReporter::addBreadcrumb("ui.shortcut", "R — Scale mode");
        setTransformState(TransformOperator::TS_SCALE);
       break;
    case Qt::Key_F:
    {
        // In edit mode, F fills selected vertices / edge loop (Blender
        // convention). Object mode + edit mode without a fillable
        // selection both fall through to "frame selection" (zoom-to-fit).
        if (editCtrl->isEditModeActive()) {
            const int mode = editCtrl->selectionMode();
            const bool fillable =
                   (mode == EditModeController::VertexMode
                    && editCtrl->selectedVertexCount() >= 3)
                || (mode == EditModeController::EdgeMode
                    && editCtrl->selectedEdgeCount() >= 3);
            if (fillable) {
                // Only swallow the keypress when the fill actually
                // produced geometry. Edge-mode selections that don't
                // form a closed boundary loop, or vertex selections
                // whose fan would duplicate an existing tri, return 0
                // — in those cases fall through so F still acts as
                // Frame-Selection. (Codex P2 / CodeRabbit Major)
                if (editCtrl->fillSelection() > 0) {
                    SentryReporter::addBreadcrumb("ui.shortcut", "F — Fill (edit mode)");
                    event->accept();
                    return;
                }
            }
        }
        SentryReporter::addBreadcrumb("ui.shortcut", "F — Frame selection");
        // Frame selection: zoom camera to fit selected objects
        SpaceCamera* cam = nullptr;
        for (auto* vp : m_viewports) {
            if (vp->getOgreWidget()->hasFocus()) {
                cam = vp->getOgreWidget()->getSpaceCamera();
                break;
            }
        }
        if (!cam && !m_viewports.isEmpty())
            cam = m_viewports.first()->getOgreWidget()->getSpaceCamera();
        if (cam) cam->frameSelection();
        break;
    }
    case Qt::Key_X:
        SentryReporter::addBreadcrumb("ui.shortcut", "X — Toggle transform space");
        TransformOperator::getSingleton()->toggleTransformSpace();
       break;
    case Qt::Key_P:
        SentryReporter::addBreadcrumb("ui.shortcut", "P — Cycle pivot mode");
        TransformOperator::getSingleton()->cyclePivotMode();
       break;
    case Qt::Key_Delete:
        if (!EditModeController::instance()->isEditModeActive()) {
            SentryReporter::addBreadcrumb("ui.shortcut", "Delete — Remove selected");
            TransformOperator::getSingleton()->removeSelected();
        }
       break;
    case Qt::Key_Tab:
        SentryReporter::addBreadcrumb("ui.shortcut", "Tab — Toggle Edit Mode");
        EditorModeController::instance()->toggleObjectEditMode();
        event->accept();
       break;
    default:
       break;
    }

}

void MainWindow::keyReleaseEvent(QKeyEvent *event)
{
    if (QGuiApplication::focusWindow() == this)
        QQuickView::keyReleaseEvent(event);
    if (inEditorMode())
        QtInputManager::getInstance().keyReleaseEvent(event);
}

void MainWindow::dropEvent(QDropEvent *event)
{
#ifdef ENABLE_PS1_RIP
    // PS1 Extracted Asset Browser → editor viewport drag-and-drop (#426).
    // The asset browser publishes its tile's mesh-index list under a custom
    // MIME type and the matching meshIndex list under a sibling type so the
    // promote path doesn't have to re-parse the assetId string. We dispatch
    // before the URL/file path branch so a drag that also carries a text
    // representation doesn't get mis-routed as a file import. Whole branch
    // is guarded by `ENABLE_PS1_RIP` because `PS1RipSessionWindow` lives in
    // the optional PS1 ripping subsystem (off on macOS CI builds).
    static constexpr auto kPs1RipMeshMime = "application/x-ps1rip-mesh";
    static constexpr auto kPs1RipMeshIndexMime = "application/x-ps1rip-meshindex";
    if (event->mimeData()->hasFormat(QString::fromLatin1(kPs1RipMeshMime))) {
        const QStringList assetIds =
            QString::fromUtf8(event->mimeData()->data(QString::fromLatin1(kPs1RipMeshMime)))
                .split(QLatin1Char(';'), Qt::SkipEmptyParts);
        const QStringList meshIndexes =
            QString::fromUtf8(event->mimeData()->data(QString::fromLatin1(kPs1RipMeshIndexMime)))
                .split(QLatin1Char(';'), Qt::SkipEmptyParts);
        for (int i = 0; i < assetIds.size(); ++i) {
            const int meshIndex = i < meshIndexes.size() ? meshIndexes.at(i).toInt() : -1;
            PS1RipSessionWindow::promoteUniqueMeshById(meshIndex, assetIds.at(i));
        }
        event->acceptProposedAction();
        return;
    }
#endif // ENABLE_PS1_RIP

    QStringList validFiles;
    for (const QUrl& url : event->mimeData()->urls())
    {
        QString filePath = url.toLocalFile();
        if (!filePath.isEmpty() && Manager::getSingleton()->isValidFileExtention(filePath))
            validFiles.append(filePath);
    }
    for (const QString& f : validFiles)
        addToRecentFiles(f);
    mUriList.append(validFiles);
}

// LCOV_EXCL_START — already tested via keyPressEvent
void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!confirmCanvasChanges()) {
        event->ignore();
        return;
    }
    if (m_studio) {
        if (!inEditorMode() && rootObject()) rootObject()->forceActiveFocus();
        m_studio->shutdown();
    }
    // Shut down LLM worker to release model resources
    LLMManager::instance()->shutdownWorkerThread();

    QQuickView::closeEvent(event);

    // Use _exit() to skip static destructors — ggml-metal's global device cleanup
    // asserts if any compute pipeline sets remain, but there's no public API to
    // release them. CLIPipeline uses the same workaround. See:
    // https://github.com/ggml-org/llama.cpp/pull/17869
    // It must come BEFORE QGuiApplication::quit(): since Qt 6.12, quit() during a
    // Quit Apple Event (Cmd+Q, Dock > Quit) calls [NSApp terminate:] right away,
    // which exit()s and runs those destructors before we get here (SIGABRT).
#ifdef Q_OS_MACOS
    _exit(0);
#else
    // Process pending deletions and let Ogre shut down cleanly
    QGuiApplication::quit();
#endif
}
// LCOV_EXCL_STOP

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (!inEditorMode()) {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (inEditorMode()) {
        if (event->type() == QEvent::DragEnter) {
            dragEnterEvent(static_cast<QDragEnterEvent*>(event));
            return event->isAccepted();
        }
        if (event->type() == QEvent::Drop) {
            dropEvent(static_cast<QDropEvent*>(event));
            return event->isAccepted();
        }
        if (watched != this) {
            if (event->type() == QEvent::KeyPress)
                keyPressEvent(static_cast<QKeyEvent*>(event));
            if (event->type() == QEvent::KeyRelease)
                keyReleaseEvent(static_cast<QKeyEvent*>(event));
        }
    }
    return QQuickView::eventFilter(watched, event);
}

////////////////////////////////////////////////////////////////////////////////////////////////////////
// LCOV_EXCL_START — opens QFileDialog
void MainWindow::on_actionImport_triggered()
{
    SentryReporter::addBreadcrumb("ui.action", "Import mesh files");

    QStringList fileNames = EditorDialogs::select(this, EditorDialogs::Selection::Multiple, tr("Select a mesh file to import"),
                                                     "",
                                                     MeshImporterExporter::importFileDialogFilter());

    for (const QString& f : fileNames)
        addToRecentFiles(f);
    mUriList.append(fileNames);
}
// LCOV_EXCL_STOP

void MainWindow::loadFile(const QString& filePath)
{
    if (filePath.isEmpty()) return;
    addToRecentFiles(filePath);
    if (filePath.endsWith(".scene.glb") || filePath.endsWith(".scene.gltf"))
        MeshImporterExporter::sceneImporter(filePath);
    else
        mUriList.append(filePath);
    updateCloudUploadActionState();
}

void MainWindow::openLaunchFiles(const QStringList& paths)
{
    if (paths.isEmpty())
        return;

    m_welcomeController->setVisible(false);
    show();
    raise();
    requestActivate();

    for (const QString& path : paths) {
        if (path.endsWith(".qmscene", Qt::CaseInsensitive)) {
            SentryReporter::addBreadcrumb(QStringLiteral("app.launch.file_open"),QStringLiteral("cinematic scene"));
            DccToolsController::instance()->editScene(QUrl::fromLocalFile(path));
            continue;
        }
        if (Studio::isProjectPath(path)) {
            emit m_studio->activateRequested();
            m_studio->open(QUrl::fromLocalFile(path), false);
            continue;
        }
        setCanvasMode(false);
        CloudDeepLinkTarget cloud;
        if (CloudDeepLink::decodeLaunchToken(path, &cloud)) {
            openCloudProjectFromDeepLink(cloud.ownerSlug, cloud.projectSlug);
            continue;
        }
        SentryReporter::addBreadcrumb(QStringLiteral("app.launch.file_open"),
                                      QFileInfo(path).fileName());
        loadFile(path);
    }
}

void MainWindow::openCloudProjectFromDeepLink(const QString& ownerSlug, const QString& projectSlug)
{
    show();
    raise();
    requestActivate();

    if (!CloudCredentialStore::hasSession()) {
        EditorDialogs::notify(this, tr("Sign in to QtMesh Cloud"),
                                 tr("Sign in to your QtMesh Cloud account to open %1/%2.")
                                     .arg(ownerSlug, projectSlug));
        signInToQtMeshCloud();
        if (!CloudCredentialStore::hasSession())
            return;
    }

    openCloudProjectsQmlDialog(ownerSlug, projectSlug);
}

void MainWindow::importCloudDownloadedFile(const QString& localMainFile)
{
    const QFileInfo fileInfo(localMainFile);
    if (!fileInfo.exists() || !fileInfo.isFile()) {
        EditorDialogs::notify(this, tr("QtMesh Cloud"),
                             tr("Downloaded project file was not found on disk."));
        return;
    }
    if (!AppLaunchHandler::isImportableMeshPath(localMainFile)) {
        EditorDialogs::notify(this, tr("QtMesh Cloud"),
                             tr("The downloaded project does not contain a supported mesh file."));
        return;
    }

    addToRecentFiles(localMainFile);
    if (m_welcomeController && m_welcomeController->isVisible())
        m_welcomeController->setVisible(false);

    MeshImporterExporter::prepareCloudCachedImport(localMainFile);

    QSet<QString> entityNamesBefore;
    for (auto* obj : Manager::getSingleton()->getEntities()) {
        if (obj && obj->getMovableType() == QLatin1String("Entity"))
            entityNamesBefore.insert(QString::fromStdString(obj->getName()));
    }

    auto countEntities = []() {
        int count = 0;
        for (auto* obj : Manager::getSingleton()->getEntities()) {
            if (obj && obj->getMovableType() == QLatin1String("Entity"))
                ++count;
        }
        return count;
    };

    const int entitiesBefore = countEntities();
    try {
        importMeshs({localMainFile});
    } catch (...) {
        EditorDialogs::notify(this, tr("QtMesh Cloud"),
                             tr("Could not import the downloaded project."));
        throw;
    }

    if (countEntities() == entitiesBefore) {
        EditorDialogs::notify(this, tr("QtMesh Cloud"),
                             tr("Download finished, but the mesh could not be imported."));
        return;
    }

    for (auto* obj : Manager::getSingleton()->getEntities()) {
        if (!obj || obj->getMovableType() != QLatin1String("Entity"))
            continue;
        if (entityNamesBefore.contains(QString::fromStdString(obj->getName())))
            continue;

        auto* entity = static_cast<Ogre::Entity*>(obj);
        MeshImporterExporter::rebindEntityMaterials(
            entity, MeshImporterExporter::textureSearchRootsForImportFile(localMainFile));
    }

    SpaceCamera* cam = nullptr;
    for (EditorViewport* vp : m_viewports) {
        if (vp->getOgreWidget()->hasFocus()) {
            cam = vp->getOgreWidget()->getSpaceCamera();
            break;
        }
    }
    if (!cam && !m_viewports.isEmpty())
        cam = m_viewports.first()->getOgreWidget()->getSpaceCamera();
    if (cam)
        cam->frameSelection();

    QTimer::singleShot(0, this, [this, localMainFile, entityNamesBefore]() {
        const QStringList textureRoots =
            MeshImporterExporter::textureSearchRootsForImportFile(localMainFile);
        for (auto* obj : Manager::getSingleton()->getEntities()) {
            if (!obj || obj->getMovableType() != QLatin1String("Entity"))
                continue;
            if (entityNamesBefore.contains(QString::fromStdString(obj->getName())))
                continue;

            MeshImporterExporter::rebindEntityMaterials(static_cast<Ogre::Entity*>(obj), textureRoots);
        }

        if (m_pRoot && m_pRoot->getRenderSystem()) {
            try {
                m_pRoot->renderOneFrame();
            } catch (...) {
            }
        }
        for (EditorViewport* vp : m_viewports)
            vp->getOgreWidget()->requestUpdate();
    });
}

void MainWindow::importMeshs(const QStringList &_uriList)
{
    QSet<QString> entityNamesBefore;
    for (auto* obj : Manager::getSingleton()->getEntities()) {
        if (obj && obj->getMovableType() == QLatin1String("Entity"))
            entityNamesBefore.insert(QString::fromStdString(obj->getName()));
    }

    QElapsedTimer importTimer;
    importTimer.start();
    SentryReporter::addBreadcrumb(QStringLiteral("file.import"),
                                  QStringLiteral("Importing meshes"));
    const QString firstImportPath = _uriList.isEmpty() ? QString() : _uriList.first();
    SentryReporter::captureFileWorkflowEvent(
        {QStringLiteral("import"), QStringLiteral("started"), QStringLiteral("gui"), firstImportPath});
    auto txn = SentryReporter::startTransaction("ui.import", "file.import");
    QList<Ogre::SkeletonPtr> animOnlySkeletons;
    try {
        MeshImporterExporter::importer(_uriList, 0, &animOnlySkeletons);
    } catch (...) {
        SentryReporter::captureFileWorkflowEvent({QStringLiteral("import"), QStringLiteral("failed"),
            QStringLiteral("gui"), firstImportPath, QString(), importTimer.elapsed(), false, QStringLiteral("exception")});
        FeedbackPromptController::instance()->noteImport(false, QFileInfo(firstImportPath).suffix().toLower(), QStringLiteral("exception"));
        SentryReporter::finishTransaction(txn);
        throw;
    }
    SentryReporter::captureFileWorkflowEvent({QStringLiteral("import"), QStringLiteral("completed"),
        QStringLiteral("gui"), firstImportPath, QString(), importTimer.elapsed(), true, QString(),
        static_cast<int>(Manager::getSingleton()->getEntities().size()),
        static_cast<int>(animOnlySkeletons.size()), QFileInfo(firstImportPath).size()});
    // #1058: only the extension, never the path.
    FeedbackPromptController::instance()->noteImport(
        true, QFileInfo(firstImportPath).suffix().toLower());
    SentryReporter::finishTransaction(txn);

    // Material rebinding (texture hydration + per-material RTSS sync + a
    // whole-scene material walk) is deferred to the next event-loop tick so it
    // doesn't block the import call and freeze the UI. It used to run here
    // (immediately) AND again in the QTimer below — doing the expensive work
    // TWICE per imported entity. Now it runs once, deferred.
    QTimer::singleShot(0, this, [this, entityNamesBefore]() {
        for (auto* obj : Manager::getSingleton()->getEntities()) {
            if (!obj || obj->getMovableType() != QLatin1String("Entity"))
                continue;
            if (entityNamesBefore.contains(QString::fromStdString(obj->getName())))
                continue;

            auto* entity = static_cast<Ogre::Entity*>(obj);
            MeshImporterExporter::rebindEntityMaterials(
                entity, MeshImporterExporter::textureSearchRootsForEntity(entity));
        }

        if (m_pRoot && m_pRoot->getRenderSystem()) {
            try {
                m_pRoot->renderOneFrame();
            } catch (...) {
            }
        }
        for (EditorViewport* vp : m_viewports)
            vp->getOgreWidget()->requestUpdate();
    });

    // Handle animation-only files: show a notification and offer an immediate merge
    // if a compatible entity is already selected.
    for (const Ogre::SkeletonPtr& skel : animOnlySkeletons) {
        if (!skel) continue;
        SentryReporter::addBreadcrumb("import",
            QString("Animation-only file detected: %1 animation(s)").arg(skel->getNumAnimations()));
        unsigned short numAnims = skel->getNumAnimations();
        QString animList;
        for (unsigned short i = 0; i < numAnims; ++i)
            animList += "\n  \u2022 " + QString::fromStdString(skel->getAnimation(i)->getName());

        QString displayName = QString::fromStdString(skel->getName());
        if (displayName.endsWith(".skeleton", Qt::CaseInsensitive))
            displayName.chop(9);

        Ogre::Entity* baseEntity = nullptr;
        auto selected = SelectionSet::getSingleton()->getResolvedEntities();
        for (Ogre::Entity* e : selected) {
            if (e && e->hasSkeleton()) { baseEntity = e; break; }
        }

        if (baseEntity) {
            auto btn = EditorDialogs::confirm(this, "Animation-only file",
                QString("'%1' contains no mesh geometry \u2014 %2 animation(s) were found:%3\n\n"
                        "Merge these animations into '%4'?")
                    .arg(displayName).arg(numAnims).arg(animList)
                    .arg(baseEntity->getName().c_str()));
            if (btn) {
                SentryReporter::addBreadcrumb("ui.action", "Merge animation-only file into selected mesh");
                QString errMsg;
                Ogre::Entity* merged = AnimationMerger::mergeAnimations(baseEntity, {}, {skel}, errMsg);
                if (!merged) {
                    EditorDialogs::notify(this, "Merge failed",
                        errMsg.isEmpty() ? "Merge failed (unknown error)" : errMsg);
                } else {
                    // Re-select so the inspector panel refreshes its animation list.
                    SelectionSet::getSingleton()->append(baseEntity);
                }
            }
        } else {
            EditorDialogs::notify(this, "Animation-only file",
                QString("'%1' contains no mesh geometry \u2014 %2 animation(s) were imported:%3\n\n"
                        "To use these animations: import the target mesh, select it, "
                        "then import this file again.")
                    .arg(displayName).arg(numAnims).arg(animList));
        }
    }
}

// LCOV_EXCL_START — opens QFileDialog
void MainWindow::on_actionOpen_Scene_triggered()
{
    SentryReporter::addBreadcrumb("ui.action", "Open scene file");

    QString fileName = EditorDialogs::pick(this, EditorDialogs::Selection::Open, tr("Open Scene"),
                                                    "",
                                                    tr("Scene Files (*.scene.glb *.scene.gltf);;glTF / VRM (*.gltf *.glb *.vrm);;All Files (*)"));
    if (fileName.isEmpty()) return;

    QElapsedTimer sceneImportTimer;
    sceneImportTimer.start();
    SentryReporter::captureFileWorkflowEvent(
        {QStringLiteral("import"), QStringLiteral("started"), QStringLiteral("gui"), fileName});
    auto txn = SentryReporter::startTransaction("ui.import", "scene.import");
    try {
        if (!MeshImporterExporter::sceneImporter(fileName)) {
            FeedbackReportHelper::showFailureWithReportOption(
                nullptr, tr("Open Scene"), tr("Could not import scene file."),
                FeedbackReportHelper::importFailurePrefill(
                    QFileInfo(fileName).suffix(), tr("Could not import scene file.")));
            SentryReporter::captureFileWorkflowEvent({QStringLiteral("import"), QStringLiteral("failed"),
                QStringLiteral("gui"), fileName, QString(), sceneImportTimer.elapsed(), false, QStringLiteral("import_failed")});
            FeedbackPromptController::instance()->noteImport(false, QFileInfo(fileName).suffix().toLower(), QStringLiteral("import_failed"));
            SentryReporter::finishTransaction(txn);
            return;
        }
    } catch (...) {
        SentryReporter::captureFileWorkflowEvent({QStringLiteral("import"), QStringLiteral("failed"),
            QStringLiteral("gui"), fileName, QString(), sceneImportTimer.elapsed(), false, QStringLiteral("exception")});
        FeedbackPromptController::instance()->noteImport(false, QFileInfo(fileName).suffix().toLower(), QStringLiteral("exception"));
        SentryReporter::finishTransaction(txn);
        throw;
    }
    SentryReporter::captureFileWorkflowEvent({QStringLiteral("import"), QStringLiteral("completed"),
        QStringLiteral("gui"), fileName, QString(), sceneImportTimer.elapsed(), true, QString(),
        static_cast<int>(Manager::getSingleton()->getEntities().size()), -1, QFileInfo(fileName).size()});
    FeedbackPromptController::instance()->noteImport(
        true, QFileInfo(fileName).suffix().toLower());
    SentryReporter::finishTransaction(txn);
    addToRecentFiles(fileName);
}
// LCOV_EXCL_STOP

// LCOV_EXCL_START — opens QFileDialog
// #525: glTF/FBX cannot store constraints. Before an export with live
// constraints, offer to bake them into keyframes so the exported clip moves
// the way the viewport does. Returns false when the user cancels the export.
static bool offerConstraintBakeBeforeExport(QQuickView* parent)
{
    ConstraintManager* cm = ConstraintManager::peek();
    if (!cm || cm->activeCount() == 0) return true;
    const int choice = EditorDialogs::choose(parent, QObject::tr("Animation Constraints"),
        QObject::tr("%n active constraint(s) drive this scene. Bake them into keyframes first? "
                    "Without baking, their motion is excluded and the constraints are saved in "
                    "a .constraints.json file.", "", cm->activeCount()),
        {QObject::tr("Bake and export"), QObject::tr("Export without baking"), QObject::tr("Cancel")});
    if (choice == 0) {
        SentryReporter::addBreadcrumb("ui.action", "Export: bake constraints");
        const ConstraintManager::Result r = cm->bake(ConstraintManager::BakeOptions{});
        if (!r.ok) {
            // The user asked for the motion in the file; exporting without it
            // would silently drop it.
            EditorDialogs::notify(parent, QObject::tr("Animation Constraints"),
                                 QObject::tr("Could not bake the constraints, so the export was cancelled:\n%1").arg(r.error));
            return false;
        }
        return true;
    }
    if (choice == 1) {
        SentryReporter::addBreadcrumb("ui.action", "Export: keep constraints unbaked");
        return true;
    }
    return false;
}

void MainWindow::on_actionSave_Scene_triggered()
{
    SentryReporter::addBreadcrumb("ui.action", "Save scene file");
    if (!offerConstraintBakeBeforeExport(this)) return;

    QString fileName = EditorDialogs::pick(this, EditorDialogs::Selection::Save, tr("Save Scene"),
                                                    "scene.scene.glb",
                                                    tr("Scene glTF Binary (*.scene.glb);;Scene glTF (*.scene.gltf)"));
    if (fileName.isEmpty()) return;

    m_cloudUploadProgress->start(tr("Saving scene…"), 100);
    const auto finishProgress = qScopeGuard([this] { m_cloudUploadProgress->hideProgress(); });

    QElapsedTimer sceneExportTimer;
    sceneExportTimer.start();
    SentryReporter::captureFileWorkflowEvent(
        {QStringLiteral("export"), QStringLiteral("started"), QStringLiteral("gui"), QString(), fileName});
    auto txn = SentryReporter::startTransaction("ui.export", "scene.export");
    try {
        int result = MeshImporterExporter::sceneExporter(fileName,
            [this](int progress, const QString& status) {
                m_cloudUploadProgress->updateProgress(progress, 100, status);
                QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
            });
        if (result != 0) {
            SentryReporter::captureFileWorkflowEvent({QStringLiteral("export"), QStringLiteral("failed"),
                QStringLiteral("gui"), QString(), fileName, sceneExportTimer.elapsed(), false, QStringLiteral("export_failed")});
            FeedbackPromptController::instance()->noteExport(false, QFileInfo(fileName).suffix().toLower(), QStringLiteral("export_failed"));
            FeedbackReportHelper::showFailureWithReportOption(
                nullptr, tr("Save Scene"), tr("Failed to save scene."),
                FeedbackReportHelper::exportFailurePrefill(
                    QFileInfo(fileName).suffix(), tr("Failed to save scene."),
                    QString::number(result)));
            SentryReporter::finishTransaction(txn);
            return;
        }
    } catch (...) {
        SentryReporter::captureFileWorkflowEvent({QStringLiteral("export"), QStringLiteral("failed"),
            QStringLiteral("gui"), QString(), fileName, sceneExportTimer.elapsed(), false, QStringLiteral("exception")});
        FeedbackPromptController::instance()->noteExport(false, QFileInfo(fileName).suffix().toLower(), QStringLiteral("exception"));
        SentryReporter::finishTransaction(txn);
        throw;
    }
    SentryReporter::captureFileWorkflowEvent({QStringLiteral("export"), QStringLiteral("completed"),
        QStringLiteral("gui"), QString(), fileName, sceneExportTimer.elapsed(), true, QString(),
        static_cast<int>(Manager::getSingleton()->getEntities().size()), -1, QFileInfo(fileName).size()});
    FeedbackPromptController::instance()->noteExport(
        true, QFileInfo(fileName).suffix().toLower());
    SentryReporter::finishTransaction(txn);
}
// LCOV_EXCL_STOP

// LCOV_EXCL_START — opens QFileDialog
void MainWindow::on_actionExport_Selected_triggered()
{
    SentryReporter::addBreadcrumb("ui.action", "Export selected mesh");
    if (!offerConstraintBakeBeforeExport(this)) return;
    QElapsedTimer exportTimer;
    exportTimer.start();
    SentryReporter::captureFileWorkflowEvent(
        {QStringLiteral("export"), QStringLiteral("started"), QStringLiteral("gui")});
    auto txn = SentryReporter::startTransaction("ui.export", "file.export");

    // Stop EVERY timer that could mutate the mesh / skeleton state
    // while a nested event loop is open (QFileDialog) OR while the
    // serializer walks the buffers. Qt fires queued timers inside
    // nested event loops, so without these pauses:
    //   * `MainWindow::m_pTimer` keeps calling renderOneFrame() — the
    //     animation state advances mid-export, leaving the SkeletonInstance
    //     pointers stale to whatever the serializer is reading.
    //   * `AnimationControlController::m_pollTimer` (60fps) calls
    //     `setAnimationFrame()`, which mutates AnimationState's
    //     time position and re-applies skeleton transforms — same race.
    //
    // FBX / PS1 exporters happened to survive because they snapshot
    // their inputs into temp buffers up front; Ogre's MeshSerializer
    // and Assimp's exporters walk the live mesh in place and crash.
    //
    // See #681 export-crash repro.
    const bool wasRendering = m_pTimer && m_pTimer->isActive();
    if (wasRendering) m_pTimer->stop();
    AnimationControlController::instance()->suspendPollTimer();

    // #1058: exporter() returns an empty path when the user cancels the save
    // dialog, declines texture flattening, or there is nothing exportable.
    // Recording success then would mark firstExportDone, claim "you just
    // exported your first model", and suppress the session-no-export trigger
    // — for a session in which nothing was written.
    QString lastExportedPath;
    try {
        const auto* sel = SelectionSet::getSingleton();

        if(sel->hasNodes())
        {
            foreach(Ogre::SceneNode* node, sel->getNodesSelectionList())
            {
                QString exportedPath = MeshImporterExporter::exporter(node, nullptr);
                if (!exportedPath.isEmpty()) {
                    lastExportedPath = exportedPath;
                    addToRecentFiles(exportedPath);
                }
            }
        }
        else if(sel->hasEntities())
        {
            foreach(Ogre::Entity* entity, sel->getEntitiesSelectionList())
            {
                auto* node = entity->getParentSceneNode();
                if (!node) continue;
                QString exportedPath = MeshImporterExporter::exporter(node, nullptr);
                if (!exportedPath.isEmpty()) {
                    lastExportedPath = exportedPath;
                    addToRecentFiles(exportedPath);
                }
            }
        }
    } catch (...) {
        AnimationControlController::instance()->resumePollTimer();
        if (wasRendering) m_pTimer->start();
        SentryReporter::captureFileWorkflowEvent({QStringLiteral("export"), QStringLiteral("failed"),
            QStringLiteral("gui"), QString(), QString(), exportTimer.elapsed(), false, QStringLiteral("exception")});
        FeedbackPromptController::instance()->noteExport(false, QString(), QStringLiteral("exception"));
        SentryReporter::finishTransaction(txn);
        throw;
    }
    AnimationControlController::instance()->resumePollTimer();
    if (wasRendering) m_pTimer->start();
    // A cancelled save dialog / declined flatten / empty selection leaves
    // lastExportedPath empty — nothing was written, so this is not a
    // completed export. Reporting success=true here would inflate the export
    // funnel with sessions that produced no file, which is precisely the
    // signal #1058 is trying to measure.
    if (lastExportedPath.isEmpty()) {
        SentryReporter::captureFileWorkflowEvent({QStringLiteral("export"),
            QStringLiteral("cancelled"), QStringLiteral("gui"), QString(), QString(),
            exportTimer.elapsed(), false, QStringLiteral("no_output")});
    } else {
        SentryReporter::captureFileWorkflowEvent({QStringLiteral("export"),
            QStringLiteral("completed"), QStringLiteral("gui"), QString(), lastExportedPath,
            exportTimer.elapsed(), true, QString(),
            static_cast<int>(Manager::getSingleton()->getEntities().size())});
        FeedbackPromptController::instance()->noteExport(
            true, QFileInfo(lastExportedPath).suffix().toLower());
    }
    SentryReporter::finishTransaction(txn);
}
// LCOV_EXCL_STOP

// LCOV_EXCL_START — opens QML window
void MainWindow::on_actionMaterial_Editor_triggered()
{
    try {
        // Force software rendering to avoid OpenGL conflicts with Ogre
        qputenv("QSG_RHI_BACKEND", "software");
        qputenv("QT_QUICK_BACKEND", "software");
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);

        // Create QML Application Engine for material list modal
        QQmlApplicationEngine* engine = new QQmlApplicationEngine(this);
        
        // Add QML import paths so the engine can find QtQuick.Controls etc.
        // This is needed when Qt libraries are bundled with the app.
        QString appDir = QCoreApplication::applicationDirPath();
        engine->addImportPath(appDir + "/qml");
        engine->addImportPath(QLibraryInfo::path(QLibraryInfo::QmlImportsPath));
        
        // Force software rendering on the engine
        engine->setProperty("_q_sg_renderloop", "basic");
        
        // Register QML types - must match registrations in main.cpp
        qmlRegisterSingletonType<MaterialEditorQML>("MaterialEditorQML", 1, 0, "MaterialEditorQML", 
            [](QQmlEngine *engine, QJSEngine *scriptEngine) -> QObject * {
                Q_UNUSED(engine)
                Q_UNUSED(scriptEngine)
                return MaterialEditorQML::qmlInstance(engine, scriptEngine);
            });
        
        // Register LLMManager singleton for QML
        qmlRegisterSingletonType<LLMManager>("MaterialEditorQML", 1, 0, "LLMManager",
            [](QQmlEngine *engine, QJSEngine *scriptEngine) -> QObject* {
                Q_UNUSED(engine)
                Q_UNUSED(scriptEngine)
                return LLMManager::qmlInstance(engine, scriptEngine);
            });

        qmlRegisterSingletonType<OnnxRuntimeSettings>("MaterialEditorQML", 1, 0, "OnnxRuntimeSettings",
            [](QQmlEngine *engine, QJSEngine *scriptEngine) -> QObject* {
                Q_UNUSED(engine)
                Q_UNUSED(scriptEngine)
                return OnnxRuntimeSettings::qmlInstance(engine, scriptEngine);
            });

        // Register ModelDownloader singleton for QML
        qmlRegisterSingletonType<ModelDownloader>("MaterialEditorQML", 1, 0, "ModelDownloader",
            [](QQmlEngine *engine, QJSEngine *scriptEngine) -> QObject* {
                Q_UNUSED(engine)
                Q_UNUSED(scriptEngine)
                return ModelDownloader::qmlInstance(engine, scriptEngine);
            });

        qmlRegisterSingletonType<AIModelCatalog>("MaterialEditorQML", 1, 0, "AIModelCatalog",
            [](QQmlEngine *engine, QJSEngine *scriptEngine) -> QObject* {
                Q_UNUSED(engine)
                Q_UNUSED(scriptEngine)
                return AIModelCatalog::qmlInstance(engine, scriptEngine);
            });

        // Register QMLMaterialHighlighter for QML use
        qmlRegisterType<QMLMaterialHighlighter>("MaterialEditorQML", 1, 0, "MaterialHighlighter");
        
        // Load the QML material list modal
        QUrl qmlUrl("qrc:/MaterialEditorQML/MaterialListModal.qml");
        qDebug() << "Attempting to load QML Material List Modal from:" << qmlUrl.toString();
        
        // Connect to check for loading errors
        connect(engine, &QQmlApplicationEngine::objectCreated, this, [this, engine](QObject *obj, const QUrl &/*objUrl*/) {
            if (!obj) {
                qDebug() << "QML Material List Modal failed to load";
                engine->deleteLater();
                
                EditorDialogs::notify(this, "QML Modal Error",
                    "QML Material List Modal failed to load. Please check the QML files and try again.");
            } else {
                qDebug() << "QML Material List Modal loaded successfully";
                // Set window title
                if (auto window = qobject_cast<QQuickWindow*>(obj)) {
                    window->setTitle("Material List");
                }
            }
        });
        
        engine->load(qmlUrl);
        
    } catch (const std::exception& e) {
        qDebug() << "Exception in QML Material List Modal creation:" << e.what();
        EditorDialogs::notify(this, "Material List Error",
            QString("QML Material List Modal encountered an error: %1").arg(e.what()));
        
    } catch (...) {
        qDebug() << "Unknown exception in QML Material List Modal creation";
        EditorDialogs::notify(this, "Material List Error",
            "QML Material List Modal encountered an unknown error.");
    }
}
// LCOV_EXCL_STOP

void MainWindow::updateMergeAnimationsButton()
{
    // SelectionSet::selectionChanged is wired to updateMergeAnimationsButton
    // first and updateToolRailForMode immediately after (see the connect()
    // pair where these slots are registered). Qt fires connections in
    // registration order, so the tool rail is always refreshed for free
    // after this slot completes — calling updateToolRailForMode() here
    // would just iterate every toolbar action twice per selection event.
    const auto* sel = SelectionSet::getSingleton();
    const bool enough =
        sel->getNodesCount() + sel->getEntitiesCount() >= 2;
    ui->actionMerge_Animations->setEnabled(enough);
}

void MainWindow::triggerMergeAnimations()
{
    on_actionMerge_Animations_triggered();
}

ViewportCameraSnapshot MainWindow::queryViewportCamera(bool requireFocus) const
{
    ViewportCameraSnapshot snap;
    SpaceCamera* spaceCam = nullptr;
    bool focused = false;

    for (EditorViewport* vp : m_viewports) {
        if (!vp || !vp->getOgreWidget())
            continue;
        if (vp->getOgreWidget()->hasFocus()) {
            spaceCam = vp->getOgreWidget()->getSpaceCamera();
            focused = true;
            break;
        }
    }

    // UV/material panels steal Qt focus — fall back to the last viewport the
    // user interacted with (same source as the transform gizmo / view cube).
    if (!spaceCam) {
        if (OgreWidget* active = TransformOperator::getSingleton()->getActiveWidget())
            spaceCam = active->getSpaceCamera();
    }

    if (!spaceCam && !requireFocus) {
        for (EditorViewport* vp : m_viewports) {
            if (vp && vp->getOgreWidget()) {
                spaceCam = vp->getOgreWidget()->getSpaceCamera();
                if (spaceCam)
                    break;
            }
        }
    }

    if (!spaceCam || (requireFocus && !focused))
        return snap;

    Ogre::Camera* camera = spaceCam->getCamera();
    if (!camera)
        return snap;

    snap.viewMatrix = camera->getViewMatrix();
    snap.projMatrix = camera->getProjectionMatrix();
    snap.valid = true;
    snap.fromFocusedViewport = focused;
    return snap;
}

void MainWindow::triggerMaterialEditor()
{
    on_actionMaterial_Editor_triggered();
}

// LCOV_EXCL_START — complex dialog with entity merging
void MainWindow::on_actionMerge_Animations_triggered()
{
    auto entities = SelectionSet::getSingleton()->getResolvedEntities();

    // Filter to entities with skeletons
    QList<Ogre::Entity*> skelEntities;
    for (Ogre::Entity* e : entities)
    {
        if (e && e->hasSkeleton())
            skelEntities.append(e);
    }

    if (skelEntities.size() < 2)
    {
        EditorDialogs::notify(this, tr("Merge Animations"),
            tr("Select at least 2 objects with skeletons to merge."));
        return;
    }

    Ogre::Entity* baseEntity = skelEntities.first();
    QString errorMsg;
    Ogre::Entity* merged = nullptr;

    try {
        merged = AnimationMerger::mergeAnimations(baseEntity, skelEntities, errorMsg);
    } catch (const Ogre::Exception& e) {
        errorMsg = QString("Ogre error: %1").arg(e.getFullDescription().c_str());
    } catch (const std::exception& e) {
        errorMsg = QString("Error: %1").arg(e.what());
    }

    if (!merged)
    {
        EditorDialogs::notify(this, tr("Merge Animations"), errorMsg);
        return;
    }

    // Clear selection BEFORE destroying nodes to avoid dangling references
    SelectionSet::getSingleton()->clear();

    // Collect nodes to destroy (separate from iteration to avoid issues)
    QList<Ogre::SceneNode*> nodesToDestroy;
    for (int i = 1; i < skelEntities.size(); ++i)
    {
        Ogre::Entity* e = skelEntities[i];
        if (auto* node = e->getParentSceneNode())
            nodesToDestroy.append(node);
    }

    for (Ogre::SceneNode* node : nodesToDestroy)
        Manager::getSingleton()->destroySceneNode(node);

    // Select the merged entity
    SelectionSet::getSingleton()->append(baseEntity);

    int animCount = 0;
    if (auto* set = baseEntity->getAllAnimationStates())
        animCount = static_cast<int>(set->getAnimationStates().size());

    EditorDialogs::notify(this, tr("Merge Animations"),
        tr("Successfully merged animations. The result has %1 animation(s).")
            .arg(animCount));
}
// LCOV_EXCL_STOP

void MainWindow::on_actionAbout_triggered()
{
    SentryReporter::addBreadcrumb("ui.action", "Help: About");
    EditorDialogs::open(this, "EditorAbout",
        {{"version", QTMESHEDITOR_VERSION}, {"description", QtMeshEcosystem::description()}});
}

void MainWindow::chooseBgColor()
{
    if (!m_viewports.isEmpty())
        emit colorRequested("viewport", m_viewports.first()->getOgreWidget()->getBackgroundColor());
}

void MainWindow::acceptColor(const QString& target, const QColor& color)
{
    if (!color.isValid()) return;
    if (target == "viewport") {
        for (auto* viewport : m_viewports) viewport->getOgreWidget()->setBackgroundColor(color);
    } else if (target == "palette") {
        custom_Palette_Color_Selected(color);
    } else if (target == "ambient") {
        Manager::getSingleton()->getSceneMgr()->setAmbientLight(
            Ogre::ColourValue(color.redF(), color.greenF(), color.blueF()));
    } else if (target == "foreground") {
        EditModeController::instance()->setVertexPaintColor(color);
    } else if (target == "background") {
        EditModeController::instance()->setVertexPaintBackgroundColor(color);
    }
}

void MainWindow::createPrimitive(const QString& type, const QString& name)
{
    using Creator = Ogre::SceneNode* (*)(const QString&);
    const QMap<QString, Creator> creators{
        {tr("Cube"), &PrimitiveObject::createCube},
        {tr("Sphere"), &PrimitiveObject::createSphere},
        {tr("Plane"), &PrimitiveObject::createPlane},
        {tr("Cylinder"), &PrimitiveObject::createCylinder},
        {tr("Cone"), &PrimitiveObject::createCone},
        {tr("Torus"), &PrimitiveObject::createTorus},
        {tr("Tube"), &PrimitiveObject::createTube},
        {tr("Capsule"), &PrimitiveObject::createCapsule},
        {tr("IcoSphere"), &PrimitiveObject::createIcoSphere},
        {tr("Rounded Box"), &PrimitiveObject::createRoundedBox}, // the menu action text
        {tr("Spring"), &PrimitiveObject::createSpring},
    };
    if (auto create = creators.value(type)) {
        SentryReporter::addBreadcrumb("ui.action", QString("Create primitive: %1").arg(type));
        create(name.isEmpty() ? type : name);
    }
}

void MainWindow::setTransformState(TransformOperator::TransformState newState)
{
    // Any tool switch commits the current bevel session (user's explicit
    // choice — fires whether triggered by keyboard, menu, or toolbar).
    if (EditModeController::instance()->bevelSessionActive())
        EditModeController::instance()->commitBevel();
    if (EditModeController::instance()->insetSessionActive())
        EditModeController::instance()->commitInset();

    ui->actionSelect_Object->setChecked(newState == TransformOperator::TS_SELECT);
    ui->actionTranslate_Object->setChecked(newState == TransformOperator::TS_TRANSLATE);
    ui->actionRotate_Object->setChecked(newState == TransformOperator::TS_ROTATE);
    ui->actionScale_Object->setChecked(newState == TransformOperator::TS_SCALE);

    if (newState != TransformOperator::TS_SELECT
        && EditModeController::instance()->vertexPaintEnabled()) {
        EditModeController::instance()->setVertexPaintEnabled(false);
    }

    TransformOperator::getSingleton()->onTransformStateChange(newState);
}

// LCOV_EXCL_START — creates OgreWidget, requires display
void MainWindow::createEditorViewport()
{
    int nextIndex = 1;
    for (auto* viewport : m_viewports)
        nextIndex = qMax(nextIndex, viewport->getIndex() + 1);
    auto* pOgreViewport = new EditorViewport(this, nextIndex);
    pOgreViewport->surface()->installEventFilter(this);
    connect(pOgreViewport, &EditorViewport::widgetAboutToClose, this, &MainWindow::onWidgetClosing);
    connect(pOgreViewport->getOgreWidget(), SIGNAL(focusOnWidget(OgreWidget*)), TransformOperator::getSingleton(), SLOT(setActiveWidget(OgreWidget*)));
    if (m_meshInfoOverlay)
        connect(pOgreViewport->getOgreWidget(), &OgreWidget::focusOnWidget, m_meshInfoOverlay, &MeshInfoOverlay::setActiveWidget);
    if (m_viewCubeController)
        connect(pOgreViewport->getOgreWidget(), &OgreWidget::focusOnWidget,
                m_viewCubeController, &ViewCubeController::setActiveWidget);
    connect(pOgreViewport->getOgreWidget(), &OgreWidget::focusOnWidget,
            [](OgreWidget* widget) {
                if (auto* ctrl = HdrViewportController::getSingletonPtr())
                    ctrl->setActiveWidget(widget);
                HdrEnvironmentController::instance()->setActiveWidget(widget);
                ViewportLightSoloController::instance()->setActiveWidget(widget);
                MaterialPreviewState::instance()->setEditViewport(widget);
            });

    if (!m_viewports.isEmpty())
    {
        QColor c = m_viewports.at(0)->getOgreWidget()->getBackgroundColor();
        pOgreViewport->getOgreWidget()->setBackgroundColor(c);
    }

    m_viewports.append(pOgreViewport);
    syncViewports();
}

void MainWindow::syncViewports()
{
    if (!rootObject()) return;
    QVariantList views;
    for (auto* viewport : m_viewports) views.append(QVariant::fromValue(viewport));
    rootObject()->setProperty("stacked", m_stacked);
    rootObject()->setProperty("viewports", views);
    const QList<QAction*> layouts{ui->actionSingle, ui->action1x1_Side_by_Side,
                                  ui->action1x1_Upper_and_Lower, ui->action2x2_Grid};
    const int selected = views.size() == 1 ? 0 : views.size() == 2 ? (m_stacked ? 2 : 1)
                       : views.size() == 4 ? 3 : -1;
    for (int i = 0; i < layouts.size(); ++i) {
        const QSignalBlocker blocker(layouts[i]);
        layouts[i]->setChecked(i == selected);
    }
}

void MainWindow::rebuildAllOgreViewports()
{
    for (EditorViewport* vp : m_viewports) {
        if (OgreWidget* w = vp->getOgreWidget())
            w->rebuildRenderWindow();
    }
}

void MainWindow::onWidgetClosing(EditorViewport* widget)
{
    if (m_viewports.size() <= 1 || !m_viewports.removeOne(widget)) return;
    syncViewports();
    auto* next = m_viewports.first()->getOgreWidget();
    emit next->focusOnWidget(next);
    widget->surface()->hide();
    widget->deleteLater();
}

void MainWindow::setViewportLayout(int count, bool stacked)
{
    m_stacked = stacked;
    while (m_viewports.size() > count) onWidgetClosing(m_viewports.last());
    while (m_viewports.size() < count) createEditorViewport();
    syncViewports();
}

void MainWindow::on_actionSingle_toggled(bool on) { if (on) setViewportLayout(1); }
void MainWindow::on_action1x1_Side_by_Side_toggled(bool on) { if (on) setViewportLayout(2); }
void MainWindow::on_action1x1_Upper_and_Lower_toggled(bool on) { if (on) setViewportLayout(2, true); }
void MainWindow::on_action2x2_Grid_toggled(bool on) { if (on) setViewportLayout(4); }

void MainWindow::on_actionAdd_Resource_location_triggered()
{
    try{
        const QString path = EditorDialogs::pick(this, EditorDialogs::Selection::Folder, tr("Add resource location"));
        if (path.isEmpty()) return;

        try{
            Ogre::ResourceGroupManager::getSingleton().destroyResourceGroup(path.toStdString());
        }catch(...){}

        Ogre::ResourceGroupManager::getSingleton().createResourceGroup(path.toStdString());
        Ogre::ResourceGroupManager::getSingleton().addResourceLocation(path.toStdString(),"FileSystem",path.toStdString(),false, true);
        Ogre::ResourceGroupManager::getSingleton().initialiseAllResourceGroups();
    }catch(const Ogre::Exception& ex)
    {
       EditorDialogs::notify(this, "Error on loading resources", ex.what());
    }
}
// LCOV_EXCL_STOP

// LCOV_EXCL_START — color dialog
void MainWindow::on_actionChange_Ambient_Light_triggered()
{
    Ogre::ColourValue c = Manager::getSingleton()->getSceneMgr()->getAmbientLight();
    emit colorRequested("ambient", QColor::fromRgbF(c.r, c.g, c.b, c.a));
}
// LCOV_EXCL_STOP

void MainWindow::on_actionLight_toggled(bool arg1)
{
    if(arg1){
        ThemeManager::applyThemePreference(QStringLiteral("light"));
        QSettings settings;
        settings.setValue(AppSettingsKeys::palette(), QStringLiteral("light"));
        settings.setValue(AppSettingsKeys::appearanceTheme(), QStringLiteral("Light"));
        ui->actionDark->setChecked(false);
        ui->actionCustom->blockSignals(true);
        ui->actionCustom->setChecked(false);
        ui->actionCustom->blockSignals(false);
    } else { //Doesn't allow unchecking
        ui->actionLight->setChecked(!ui->actionDark->isChecked() &&
                                   !ui->actionCustom->isChecked());
    }
}

void MainWindow::on_actionDark_toggled(bool arg1)
{
    if(arg1){
        ThemeManager::applyThemePreference(QStringLiteral("dark"));

        QSettings settings;
        settings.setValue(AppSettingsKeys::palette(), QStringLiteral("dark"));
        settings.setValue(AppSettingsKeys::appearanceTheme(), QStringLiteral("Dark"));
        ui->actionLight->setChecked(false);
        ui->actionCustom->blockSignals(true);
        ui->actionCustom->setChecked(false);
        ui->actionCustom->blockSignals(false);
    } else { //Doesn't allow unchecking
        ui->actionDark->setChecked(!ui->actionLight->isChecked() &&
                                   !ui->actionCustom->isChecked());
    }
}

// LCOV_EXCL_START — color dialog interaction
void MainWindow::on_actionCustom_toggled(bool arg1)
{
    emit colorRequested("palette", QGuiApplication::palette().color(QPalette::Window));
    ui->actionCustom->blockSignals(true);
    if(arg1){
        ui->actionCustom->setChecked(false);
    } else { //Doesn't allow unchecking
        ui->actionCustom->setChecked(!ui->actionLight->isChecked() &&
                                   !ui->actionDark->isChecked());
    }
    ui->actionCustom->blockSignals(false);
}
// LCOV_EXCL_STOP

// LCOV_EXCL_START — palette modification
void MainWindow::custom_Palette_Color_Selected(const QColor &color)
{
    QGuiApplication::setPalette(color);
    QSettings settings;
    settings.setValue("palette","custom");
    settings.setValue("customPalette",color);
    ui->actionCustom->blockSignals(true);
    ui->actionCustom->setChecked(true);
    ui->actionLight->setChecked(false);
    ui->actionDark->setChecked(false);
    ui->actionCustom->blockSignals(false);
}
// LCOV_EXCL_STOP

// LCOV_EXCL_START — updater dialog
#ifdef ENABLE_AUTO_UPDATER
void MainWindow::showUpdaterDialog(bool runCheck)
{
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                  QStringLiteral("Help > Check for Updates"));

    if (m_updaterWindow) {
        if (auto* window = qobject_cast<QQuickWindow*>(m_updaterWindow)) {
            QMetaObject::invokeMethod(window, "open", Q_ARG(QVariant, runCheck));
            window->show();
            window->raise();
            window->requestActivate();
        }
        return;
    }

    auto* engine = new QQmlApplicationEngine(this);
    m_updaterEngine = engine;
    engine->addImportPath(QLibraryInfo::path(QLibraryInfo::QmlImportsPath));

    qmlRegisterSingletonType<PropertiesPanelController>(
        "PropertiesPanel", 1, 0, "PropertiesPanelController",
        [](QQmlEngine* eng, QJSEngine*) -> QObject* {
            return PropertiesPanelController::qmlInstance(eng, nullptr);
        });
    qmlRegisterSingletonType<UpdaterController>(
        "Updater", 1, 0, "UpdaterController",
        [](QQmlEngine* eng, QJSEngine*) -> QObject* {
            return UpdaterController::qmlInstance(eng, nullptr);
        });

    connect(engine, &QQmlApplicationEngine::objectCreated, this,
            [this, engine, runCheck](QObject* obj, const QUrl&) {
                if (!obj) {
                    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                                  QStringLiteral("Updater dialog: QML load failed"));
                    engine->deleteLater();
                    m_updaterEngine = nullptr;
                    return;
                }

                m_updaterWindow = obj;
                if (auto* window = qobject_cast<QQuickWindow*>(obj)) {
                    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
                    connect(window, &QQuickWindow::visibleChanged, this,
                            [this, window, engine](bool visible) {
                                if (visible || m_updaterWindow != window) {
                                    return;
                                }
                                m_updaterWindow = nullptr;
                                m_updaterEngine = nullptr;
                                engine->deleteLater();
                            });
                    QMetaObject::invokeMethod(window, "open", Q_ARG(QVariant, runCheck));
                    window->show();
                    window->raise();
                    window->requestActivate();
                }
            });

    engine->load(QUrl(QStringLiteral("qrc:/UpdaterDialog/UpdaterDialog.qml")));
}

void MainWindow::showUpdateToast(const QString& version)
{
    UpdaterTelemetry::breadcrumb(QStringLiteral("updater.background.toast"),
                                 QStringLiteral("version=%1").arg(version));

    if (m_updateToastEngine) {
        if (auto* toast = m_updateToastWindow) {
            QMetaObject::invokeMethod(toast, "showForVersion", Q_ARG(QVariant, version));
        }
        return;
    }

    m_updateToastEngine = new QQmlApplicationEngine(this);
    m_updateToastEngine->addImportPath(QStringLiteral("qrc:/"));
    qmlRegisterSingletonType<PropertiesPanelController>(
        "PropertiesPanel", 1, 0, "PropertiesPanelController",
        [](QQmlEngine* eng, QJSEngine*) -> QObject* {
            return PropertiesPanelController::qmlInstance(eng, nullptr);
        });
    qmlRegisterSingletonType<UpdaterController>(
        "Updater", 1, 0, "UpdaterController",
        [](QQmlEngine* eng, QJSEngine*) -> QObject* {
            return UpdaterController::qmlInstance(eng, nullptr);
        });

    connect(m_updateToastEngine, &QQmlApplicationEngine::objectCreated, this,
            [this, version](QObject* obj, const QUrl&) {
                if (!obj) {
                    m_updateToastEngine->deleteLater();
                    m_updateToastEngine = nullptr;
                    return;
                }

                m_updateToastWindow = obj;
                if (auto* window = qobject_cast<QQuickWindow*>(obj)) {
                    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
                    connect(window, &QQuickWindow::destroyed, this, [this]() {
                        m_updateToastWindow = nullptr;
                        if (m_updateToastEngine) {
                            m_updateToastEngine->deleteLater();
                            m_updateToastEngine = nullptr;
                        }
                    });
                }
                QMetaObject::invokeMethod(obj, "showForVersion", Q_ARG(QVariant, version));
            });

    m_updateToastEngine->load(QUrl(QStringLiteral("qrc:/UpdateToast/UpdateToast.qml")));
}

void MainWindow::on_actionVerify_Update_triggered()
{
    showUpdaterDialog(true);
}
#else
void MainWindow::on_actionVerify_Update_triggered()
{
}
#endif
// LCOV_EXCL_STOP

// LCOV_EXCL_START — dialogs and server lifecycle
void MainWindow::showAIModelSettings()
{
    QMetaObject::invokeMethod(rootObject(), "openModelSettings");
}

void MainWindow::showMCPSettings()
{
    bool running = m_mcpServer && m_mcpServer->isHttpRunning();
    int port = m_mcpServer ? m_mcpServer->httpPort()
                           : QSettings().value("MCP/port", 8080).toInt();

    EditorDialogs::open(this, "EditorMcp", {{"port", port}, {"running", running}});
}

bool MainWindow::startMCPServer(int port)
{
    if (m_mcpServer && m_mcpServer->isHttpRunning())
        return true;

    if (!m_mcpServer) {
        m_mcpServer = new MCPServer(this);
        m_mcpServer->setMainWindow(this);
        AIChatManager::instance()->setMcpServer(m_mcpServer);
        DccToolsController::instance()->setServer(m_mcpServer);
    }

    bool ok = m_mcpServer->startHttp(port);
    if (ok) {
        QSettings settings;
        settings.setValue("MCP/enabled", true);
        settings.setValue("MCP/port", port);
    }
    return ok;
}

void MainWindow::stopMCPServer()
{
    if (m_mcpServer) {
        m_mcpServer->stopHttp();
    }
    QSettings settings;
    settings.setValue("MCP/enabled", false);
}
// LCOV_EXCL_STOP

void MainWindow::setMCPServer(MCPServer* server)
{
    if (m_mcpServer && m_mcpServer != server) {
        m_mcpServer->stop();
        delete m_mcpServer;
    }
    m_mcpServer = server;
    AIChatManager::instance()->setMcpServer(m_mcpServer);
        DccToolsController::instance()->setServer(m_mcpServer);
}

void MainWindow::addToRecentFiles(const QString& filePath)
{
    QSettings settings;
    QStringList files = settings.value("RecentFiles/files").toStringList();
    files.removeAll(filePath);
    files.prepend(filePath);
    int maxRecent = settings.value("General/recentFilesCount", 10).toInt();
    while (files.size() > maxRecent)
        files.removeLast();
    settings.setValue("RecentFiles/files", files);
    updateRecentFilesMenu();

    // Keep the welcome screen's recent files list in sync
    if (m_welcomeController)
        emit m_welcomeController->recentFilesChanged();
}

void MainWindow::updateRecentFilesMenu()
{
    m_recentFilesMenu->clear();

    QSettings settings;
    if (QStringList files = settings.value("RecentFiles/files").toStringList(); files.isEmpty()) {
        auto* noFilesAction = m_recentFilesMenu->addAction(tr("(No Recent Files)"));
        noFilesAction->setEnabled(false);
    } else {
        for (const QString& filePath : files) {
            QFileInfo fi(filePath);
            auto* action = m_recentFilesMenu->addAction(fi.fileName());
            action->setData(filePath);
            action->setToolTip(filePath);
            connect(action, &QAction::triggered, this, &MainWindow::openRecentFile);
        }
    }

    m_recentFilesMenu->addSeparator();
    const auto* clearAction = m_recentFilesMenu->addAction(tr("Clear Recent Files"));
    connect(clearAction, &QAction::triggered, this, [this]() {
        QSettings settings;
        settings.remove("RecentFiles/files");
        updateRecentFilesMenu();
        if (m_welcomeController)
            emit m_welcomeController->recentFilesChanged();
    });
}

void MainWindow::openRecentFile()
{
    const auto* action = qobject_cast<QAction*>(sender());
    if (!action)
        return;

    QString filePath = action->data().toString();
    if (QFileInfo::exists(filePath)) {
        addToRecentFiles(filePath);
        if (filePath.endsWith(".scene.glb") || filePath.endsWith(".scene.gltf"))
            MeshImporterExporter::sceneImporter(filePath);
        else
            mUriList.append(filePath);
    } else {
        EditorDialogs::notify(this, tr("File Not Found"),
            tr("The file \"%1\" no longer exists.").arg(filePath));
        QSettings settings;
        QStringList files = settings.value("RecentFiles/files").toStringList();
        files.removeAll(filePath);
        settings.setValue("RecentFiles/files", files);
        updateRecentFilesMenu();
        if (m_welcomeController)
            emit m_welcomeController->recentFilesChanged();
    }
}

// LCOV_EXCL_START — requires display
