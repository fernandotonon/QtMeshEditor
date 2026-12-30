##############################################################
#  adding the files
##############################################################

add_subdirectory(Studio EXCLUDE_FROM_ALL)

set(SRC_FILES
AppConsoleLog.cpp
AppLaunchHandler.cpp
AnimationBlender.cpp
AnimationControlController.cpp
CurveEditModel.cpp
CurveResampler.cpp
main.cpp
Manager.cpp
MaterialEditorQML.cpp
mainwindow.cpp
CanvasWorkflow.cpp
CanvasWorkspace.cpp
PlatformShell.cpp
StudioModelLibrary.cpp
CanvasPlanner.cpp
MeshTransform.cpp
OgreWidget.cpp
QtInputManager.cpp
SpaceCamera.cpp
SkeletonDebug.cpp
BoneDisplay.cpp
BoneDisplayController.cpp
EnvelopeWeights.cpp
EnvelopeController.cpp
SkeletonTransform.cpp
SkeletonEditor.cpp
RigOps.cpp
MeshImporterExporter.cpp
MeshDracoEncoder.cpp
EditorViewport.cpp
RotationGizmo.cpp
TranslationGizmo.cpp
ScaleGizmo.cpp
BevelGizmo.cpp
TransformOperator.cpp
PrimitiveObject.cpp
ViewportGrid.cpp
AnimationOverlays.cpp
SelectionSet.cpp
LightManager.cpp
LightRigLibrary.cpp
LightLinking.cpp
LightGroupLibrary.cpp
LightGroupController.cpp
ViewportLightSoloController.cpp
IesProfile.cpp
AreaLight.cpp
LightVisualizer.cpp
LightsController.cpp
LightPropertiesController.cpp
SceneLightingController.cpp
ShadowController.cpp
SceneLightsIO.cpp
SceneLightsCLI.cpp
AIAgentCLI.cpp
SelectionBoxObject.cpp
ObjectItemModel.cpp
MaterialHighlighter.cpp
QMLMaterialHighlighter.cpp
LLMWorker.cpp
LLMManager.cpp
OnnxRuntimeSettings.cpp
ModelDownloader.cpp
ModelFetch.cpp
MCPServer.cpp
MCPServerRig.cpp
MCPServerSceneOps.cpp
MCPServerAgent.cpp
SentryReporter.cpp
BoneWeightOverlay.cpp
NormalVisualizer.cpp
AnimationMerger.cpp
AnimationRetargeter.cpp
AnimGenerators.cpp
AnimConstraints.cpp
AnimGraph.cpp
commands/RetargetAnimationCommand.cpp
RetargetController.cpp
AnimGeneratorManager.cpp
commands/AnimGeneratorCommands.cpp
ConstraintManager.cpp
commands/ConstraintCommands.cpp
MotionGraphManager.cpp
commands/MotionGraphCommands.cpp
FootContact.cpp
CLIPipeline.cpp
ConsoleLogSanitize.cpp
MeshInfoOverlay.cpp
RTShaderHelper.cpp
ViewCube/ViewCubeController.cpp
SDWorker.cpp
SDManager.cpp
UndoManager.cpp
SubMeshTransform.cpp
SubEntityHighlight.cpp
commands/TransformCommands.cpp
commands/LightCommands.cpp
commands/MoveKeyframeCommand.cpp
commands/BulkKeyframeCommands.cpp
commands/SetKeyframeValueCommand.cpp
commands/ResampleCurveCommand.cpp
commands/CurveEditModelChangeCommand.cpp
commands/DecimateTrackCommand.cpp
commands/BoneTransformCommand.cpp
commands/AddKeyframeCommand.cpp
commands/ApplyMaterialCommand.cpp
commands/DeleteKeyframeCommand.cpp
commands/MorphCommands.cpp
commands/NodeAnimCommands.cpp
commands/PoseLibraryCommands.cpp
commands/SkeletonResolver.cpp
commands/ComputeSkinWeightsCommand.cpp
commands/EnvelopeDocCommand.cpp
commands/AutoRigCommand.cpp
commands/SplitMeshCommand.cpp
commands/SubMeshCommands.cpp
commands/ReplaceEntityMeshCommand.cpp
commands/LatticeCommands.cpp
commands/ExplodePartsCommand.cpp
commands/JoinPartsCommand.cpp
commands/SkeletonBoneCommands.cpp
commands/WeldVerticesCommand.cpp
commands/UVEditCommand.cpp
commands/UvSeamCommands.cpp
UvSeamData.cpp
UvSeamOps.cpp
BoneDragRelease.cpp
PropertiesPanelController.cpp
SceneTreeModel.cpp
ThemeManager.cpp
BatchExporter.cpp
MaterialPresetLibrary.cpp
StylizedShaders.cpp
PaintChannelPresets.cpp
MaterialPreviewState.cpp
MaterialPreviewPresets.cpp
MaterialPreviewPaintLink.cpp
SymmetryMirrorMap.cpp
MeshLodController.cpp
MeshOptimizerLod.cpp
ExportOptimizer.cpp
MeshQuality.cpp
GltfMeshQuality.cpp
UvUnwrap.cpp
UvUnwrapController.cpp
UvProject.cpp
UvPipeline.cpp
UVEditorController.cpp
UVTransform.cpp
QuadRetopo.cpp
QuadRetopoController.cpp
QuadRemesh/QuadRemeshCore.cpp
QuadRemesh/QuadriFlowRunner.cpp
QuadRemesh/QuadRemeshEntity.cpp
SkinWeights.cpp
SkinWeightsPost.cpp
BoneNamingMap.cpp
PoseMirror.cpp
WeightPaintOps.cpp
SkinWeightController.cpp
GeodesicVoxelBind.cpp
SkinningDisplay.cpp
SkinMetrics.cpp
SkinEvaluate.cpp
SkinTokensPredictor.cpp
SkinWeightsController.cpp
AutoRig.cpp
AutoRigController.cpp
FaceRigController.cpp
UniRigPredictor.cpp
FaceRig/ArkitTemplate.cpp
FaceRig/NonRigidICP.cpp
FaceRig/SparseSolve.cpp
FaceRig/DeformationTransfer.cpp
FaceRig/FaceRigger.cpp
FaceRig/FaceRigAlign.cpp
FaceRig/FaceRigAttach.cpp
FaceRig/FaceLandmarkDetector.cpp
FaceRig/FaceRigLandmarks.cpp
# Audio2Face (#1019): audio -> ARKit blendshape weights. The solve is pure
# data and always compiles; the ONNX predictor above it is guarded.
AudioToFace/BlendshapeSolve.cpp
AudioToFace/A2FCoefficients.cpp
AudioToFace/AudioPreprocess.cpp
AudioToFace/NpzReader.cpp
AudioToFace/A2FPredictor.cpp
AudioToFace/WavReader.cpp
AudioToFace/LipsyncApply.cpp
AudioToFace/LipsyncCLI.cpp
LipsyncController.cpp
MotionInbetween.cpp
MotionLibrary.cpp
QuadrupedSkeleton.cpp
CreatureMotionExtract.cpp
CreatureMotionRetarget.cpp
MotionComposer.cpp
MotionGenerator.cpp
MeshSegmenter.cpp
GenericSeg/TriangleBvh.cpp
GenericSeg/SegMesh.cpp
GenericSeg/MeshRaster.cpp
GenericSeg/ShapeDiameter.cpp
GenericSeg/Leiden.cpp
GenericSeg/GraphCut.cpp
GenericSeg/GenericSegmenter.cpp
GenericSeg/SamMasks.cpp
GenericSeg/SamMaskProvider.cpp
MeshDepthRenderer.cpp
MultiViewTextureBaker.cpp
ProjectionPainter.cpp
DecalSession.cpp
TextureChannelPacker.cpp
TextureAtlasPacker.cpp
PaintBufferImageProvider.cpp
PaintLayerBlend.cpp
PaintLayerStack.cpp
PaintBakeTargets.cpp
PaintSelectionMask.cpp
GradientRamp.cpp
ColorPaletteLibrary.cpp
BrushPresetLibrary.cpp
BrushEngine.cpp
BrushFootprint.cpp
BrushAssetLibrary.cpp
TexturePaintBuffer.cpp
TexturePaintController.cpp
VertexColorBaker.cpp
VATBaker.cpp
BoneTextureBaker.cpp
VATBakerController.cpp
VATShaderEmitter.cpp
IsometricSpritesController.cpp
MinimalEXRWriter.cpp
HDR/HDREnvironmentManager.cpp
HDR/HdrEquirectLoader.cpp
HDR/HdrIblPrecompute.cpp
HDR/HdrCache.cpp
HDR/HdrPrecomputeWorker.cpp
HDR/HdrIblRtss.cpp
HDR/HdrTonemap.cpp
HDR/HdrViewportPipeline.cpp
HDR/HdrViewportController.cpp
HDR/HdrMaterialScript.cpp
HDR/HdrEnvironmentController.cpp
HDR/HdrBundledLibrary.cpp
MorphAnimationManager.cpp
NodeAnimationManager.cpp
PoseLibrary.cpp
VertexAnimationManager.cpp
AlembicImporter.cpp
AlembicExporter.cpp
UsdBridge.cpp
PoseSpaceRbf.cpp
DNA/DnaReader.cpp
CharacterGen/QmcBundle.cpp
CharacterGen/CharacterAssets.cpp
CharacterGen/CharacterController.cpp
CharacterGen/CharacterModel.cpp
CharacterGen/MpfbBody.cpp
CharacterGen/MhcloFit.cpp
CharacterGen/MpfbCLI.cpp
CharacterGen/MpfbController.cpp
CharacterGen/CharacterScene.cpp
CharacterGen/SkinTexture.cpp
CharacterGen/HairTint.cpp
CharacterGen/ProceduralHair.cpp
CharacterGen/HairFitting.cpp
CharacterGen/HairLibrary.cpp
CharacterGen/HairImport.cpp
CharacterGen/EyeTexture.cpp
CharacterGen/Eyelashes.cpp
CharacterGen/LidClose.cpp
CharacterGen/MouthMorphRepair.cpp
CharacterGen/Clothing.cpp
CharacterGen/PhotoAppearance.cpp
CharacterGen/PhotoCharacter.cpp
CharacterGen/MouthFit.cpp
CharacterGen/BodyShape.cpp
CharacterGen/Proportions.cpp
CharacterGen/CharacterCLI.cpp
DNA/DnaScene.cpp
DNA/DnaCLI.cpp
BodyFromPhoto/SamBodyPredictor.cpp
BodyFromPhoto/SamBodyHands.cpp
BodyFromPhoto/BodyFromPhotoCLI.cpp
BodyFromPhoto/SamBodyMotion.cpp
BodyFromPhoto/SamBodyRetarget.cpp
BodyFromPhoto/SamBodySequence.cpp
AIMotion/MotionInterchange.cpp
AIMotion/SomaSkeleton.cpp
AIMotion/SomaRetarget.cpp
AIMotion/KimodoPredictor.cpp
AIMotion/AIMotionCLI.cpp
AIMotion/MotionSceneApply.cpp
AIMotion/KimodoController.cpp
AIMotion/KimodoMath.cpp
AIMotion/KimodoLoop.cpp
AIMotion/HandShapes.cpp
AIMotion/KimodoTextEncoder.cpp
AIMotion/KimodoNative.cpp
AIMotion/QtMeshT2M.cpp
DNA/DnaRigLogic.cpp
DNA/DnaArkitMap.cpp
DNA/DnaFaceBake.cpp
DNA/DnaPsdBake.cpp
DNA/DnaTextures.cpp
DNA/DnaCorrectiveManager.cpp
Mocap/VideoFrameSource.cpp
Mocap/OneEuroFilter.cpp
Mocap/FaceCapMapper.cpp
Mocap/FaceExpressionCalibration.cpp
Mocap/FaceCapPose.cpp
Mocap/FaceCapGeom.cpp
Mocap/FaceCapPredictor.cpp
Mocap/MocapRecorder.cpp
Mocap/PoseCapPredictor.cpp
Mocap/PoseIKSolver.cpp
Mocap/MocapCLI.cpp
Mocap/MocapController.cpp
Mocap/MocapCameraHints.cpp
Mocap/MocapPoseDebugOverlay.cpp
Mocap/MocapBodyDriveDebug.cpp
Mocap/HandCapPredictor.cpp
commands/RecordMocapClipCommand.cpp
commands/LipsyncClipCommand.cpp
ApplyAtlas.cpp
EmbeddedTextureCache.cpp
GlbImageEmbed.cpp
WebPImage.cpp
NormalMapGenerator.cpp
ImageTo3D/MarchingCubes.cpp
ImageTo3D/MeshRefine.cpp
ImageTo3D/MeshGenCleanup.cpp
ImageTo3D/MeshGenBaker.cpp
ImageTo3D/PartUnwrap.cpp
ImageTo3D/PillowResample.cpp
ImageTo3D/MeshGenPredictor.cpp
ImageTo3D/CloudSettings.cpp
ImageTo3D/CloudProvider.cpp
ImageTo3D/CloudProviders.cpp
ImageTo3D/MeshyPredictor.cpp
ImageTo3D/RodinPredictor.cpp
ImageTo3D/GameReadyPresets.cpp
ImageTo3D/TripoSGPredictor.cpp
ImageTo3D/MeshVariants.cpp
ImageTo3D/TripoSplatPredictor.cpp
ImageTo3D/SplatToMesh.cpp
ImageTo3D/Trellis2Interchange.cpp
ImageTo3D/Trellis2Bake.cpp
ImageTo3D/ShapeGuide.cpp
ImageTo3D/ShapeGuideScene.cpp
ImageTo3D/Trellis2Predictor.cpp
ImageTo3D/MeshGenBuilder.cpp
ImageTo3D/MeshGenController.cpp
ImageTo3D/ImageSourceController.cpp
ImageTo3D/BackgroundRemover.cpp
ImageTo3D/ImageCaptioner.cpp
PbrMapSynth.cpp
PhotoDepth.cpp
TextureInpaint.cpp
TextureUpscaler.cpp
AIAssistManager.cpp
MemoryEstimator.cpp
DrawCallAnalyzer.cpp
VertexCacheOptimizer.cpp
MeshDecimator.cpp
MeshDecimatorController.cpp
MeshValidator.cpp
MeshWeldOps.cpp
AIChatManager.cpp
AIAgentManager.cpp
AIAgentVerifier.cpp
AIModelLifecycle.cpp
AIVisualInspection.cpp
AIAgentWorkflows.cpp
AssetBatch.cpp
AIAgentTypes.cpp
AICapabilityRegistry.cpp
AIToolRouter.cpp
AIModelCatalog.cpp
AppStorage.cpp
WelcomeScreenController.cpp
QtMeshEcosystem.cpp
QtMeshId.cpp
ScanConfig.cpp
ScanEngine.cpp
ScanBake.cpp
SculptController.cpp
PlatformProfile.cpp
QtMeshCloudClient.cpp
CloudCredentialStore.cpp
CloudUploadPlanner.cpp
DependencyResolver.cpp
ProjectPackager.cpp
QtMeshCloudSession.cpp
GamificationTypes.cpp
GamificationEventQueue.cpp
GamificationManager.cpp
CloudProjectsController.cpp
MarketplaceClient.cpp
MarketplaceController.cpp
MarketplaceCLI.cpp
CloudDeepLink.cpp
CloudUploadProgress.cpp
CloudCLIPipeline.cpp
FeedbackDiagnostics.cpp
FeedbackPromptController.cpp
FeedbackReportHelper.cpp
AssetBrowserController.cpp
AssetScanController.cpp
MaterialPreviewRenderer.cpp
ModelTurntableRenderer.cpp
ModelIsometricRenderer.cpp
EditableMesh.cpp
EditModeController.cpp
EditorModeController.cpp
HalfEdgeMesh.cpp
SubMeshOps.cpp
SceneOps.cpp
PartOpsMesh.cpp
PartOpsScene.cpp
PartOpsController.cpp
LatticeDeformer.cpp
MeshWrap.cpp
MeshWrapScene.cpp
WrapController.cpp
VariantsController.cpp
VertexShading.cpp
VertexPaintOps.cpp
VertexPalette.cpp
VertexBake.cpp
MapBaker.cpp
MeshCompare.cpp
ModelingOps.cpp
ProceduralTools.cpp
PhysicsSim.cpp
ClothSim.cpp
Ragdoll.cpp
PhysicsScene.cpp
PhysicsCLI.cpp
ModelingScene.cpp
ModelingCLI.cpp
CameraObjects.cpp
DccToolsController.cpp
CurveObjects.cpp
TextMesh.cpp
TextCLI.cpp
SequenceCLI.cpp
Cinematic.cpp
RenderCore/Denoise.cpp
MeshBoolean.cpp
MeshBooleanOps.cpp
MeshBooleanCLI.cpp
MCPServerDcc.cpp
MapBakerCLI.cpp
VertexPaintController.cpp
commands/VertexPaintCommands.cpp
VertexPaintCLI.cpp
MCPServerVertexPaint.cpp
LatticeController.cpp
)

set(HEADER_FILES
AnimationBlender.h
AnimationControlController.h
CurveEditModel.h
CurveResampler.h
ConsoleLogSanitize.h
GlobalDefinitions.h
Euler.h
AppConsoleLog.h
AppLaunchHandler.h
AppSettingsKeys.h
mainwindow.h
Manager.h
MaterialEditorQML.h
MeshTransform.h
OgreWidget.h
QtInputManager.h
QtKeyListener.h
QtMouseListener.h
SpaceCamera.h
SkeletonDebug.h
SkeletonTransform.h
SkeletonEditor.h
MeshImporterExporter.h
MeshDracoEncoder.h
EditorViewport.h
EditorActions.h
RotationGizmo.h
TranslationGizmo.h
ScaleGizmo.h
BevelGizmo.h
TransformOperator.h
PrimitiveObject.h
ViewportGrid.h
ViewportSettingsKeys.h
AnimationOverlays.h
SelectionSet.h
LightManager.h
LightRigLibrary.h
LightVisualizer.h
LightsController.h
LightPropertiesController.h
SceneLightingController.h
ShadowController.h
SceneLightsIO.h
SelectionBoxObject.h
ObjectItemModel.h
MaterialHighlighter.h
QMLMaterialHighlighter.h
LLMWorker.h
LLMManager.h
OnnxRuntimeSettings.h
ModelDownloader.h
ModelFetch.h
MCPServer.h
SentryReporter.h
BoneWeightOverlay.h
NormalVisualizer.h
AnimationMerger.h
AnimationRetargeter.h
AnimGenerators.h
AnimConstraints.h
AnimGraph.h
commands/RetargetAnimationCommand.h
RetargetController.h
AnimGeneratorManager.h
commands/AnimGeneratorCommands.h
ConstraintManager.h
commands/ConstraintCommands.h
MotionGraphManager.h
commands/MotionGraphCommands.h
FootContact.h
CLIPipeline.h
MeshInfoOverlay.h
RTShaderHelper.h
ViewCube/ViewCubeController.h
SDWorker.h
SdCliHelper.h
SDManager.h
UndoManager.h
SubMeshTransform.h
SubEntityHighlight.h
commands/TransformCommands.h
commands/LightCommands.h
commands/ApplyMaterialCommand.h
PropertiesPanelController.h
SceneTreeModel.h
ThemeManager.h
BatchExporter.h
MaterialPresetLibrary.h
StylizedShaders.h
PaintChannelPresets.h
MaterialPreviewState.h
MaterialPreviewPresets.h
MaterialPreviewPaintLink.h
MeshLodController.h
MeshOptimizerLod.h
ExportOptimizer.h
MeshQuality.h
GltfMeshQuality.h
UvUnwrap.h
UvUnwrapController.h
UvProject.h
UvPipeline.h
UVEditorController.h
UvSeamData.h
UvSeamOps.h
commands/UvSeamCommands.h
QuadRetopo.h
QuadRetopoController.h
SkinWeights.h
SkinWeightsPost.h
EnvelopeWeights.h
EnvelopeController.h
BoneNamingMap.h
PoseMirror.h
WeightPaintOps.h
SkinWeightController.h
GeodesicVoxelBind.h
SkinningDisplay.h
SkinMetrics.h
SkinEvaluate.h
SkinTokensPredictor.h
SkinWeightsController.h
AutoRig.h
AutoRigController.h
FaceRigController.h
UniRigPredictor.h
MotionInbetween.h
MotionLibrary.h
MotionComposer.h
PhotoDepth.h
TextureInpaint.h
MotionGenerator.h
MeshSegmenter.h
GenericSeg/TriangleBvh.h
GenericSeg/SegMesh.h
GenericSeg/MeshRaster.h
GenericSeg/ShapeDiameter.h
GenericSeg/Leiden.h
GenericSeg/GraphCut.h
GenericSeg/GenericSegmenter.h
GenericSeg/SamMasks.h
GenericSeg/SamMaskProvider.h
MeshDepthRenderer.h
MultiViewTextureBaker.h
ProjectionPainter.h
DecalSession.h
ProjectionMath.h
TextureChannelPacker.h
TextureAtlasPacker.h
PaintBufferImageProvider.h
PaintLayerBlend.h
PaintLayerStack.h
PaintBakeTargets.h
PaintChannel.h
SymmetryMirrorMap.h
PaintSelectionMask.h
GradientRamp.h
ColorPaletteLibrary.h
BrushPresetLibrary.h
BrushEngine.h
TexturePaintBuffer.h
UpdateVersion.h
TexturePaintController.h
VertexColorBaker.h
ApplyAtlas.h
EmbeddedTextureCache.h
GlbImageEmbed.h
WebPImage.h
NormalMapGenerator.h
MemoryEstimator.h
DrawCallAnalyzer.h
VertexCacheOptimizer.h
MeshDecimator.h
MeshDecimatorController.h
PartOpsController.h
LatticeDeformer.h
CinematicLattice.h
CinematicTrace.h
MeshWrap.h
MeshWrapScene.h
WrapController.h
VariantsController.h
VertexShading.h
VertexPaintOps.h
VertexPalette.h
VertexBake.h
MapBaker.h
MeshCompare.h
ModelingOps.h
ProceduralTools.h
PhysicsSim.h
ClothSim.h
Ragdoll.h
PhysicsScene.h
PhysicsCLI.h
ModelingScene.h
ModelingCLI.h
CameraObjects.h
DccToolsController.h
CurveObjects.h
TextMesh.h
TextCLI.h
SequenceCLI.h
MeshBoolean.h
MeshBooleanOps.h
MeshBooleanCLI.h
MapBakerCLI.h
VertexPaintController.h
commands/VertexPaintCommands.h
VertexPaintCLI.h
LatticeController.h
commands/LatticeCommands.h
MeshValidator.h
MeshWeldOps.h
AIChatManager.h
AIAgentManager.h
AIAgentCLI.h
AIAgentVerifier.h
AIModelLifecycle.h
AIVisualInspection.h
AIAgentWorkflows.h
AssetBatch.h
AIAgentTypes.h
AICapabilityRegistry.h
AIToolRouter.h
AIModelCatalog.h
WelcomeScreenController.h
QtMeshEcosystem.h
QtMeshId.h
AppBranding.h
ScanConfig.h
ScanEngine.h
ScanBake.h
SculptController.h
PlatformProfile.h
QtMeshCloudClient.h
CloudCredentialStore.h
CloudUploadPlanner.h
DependencyResolver.h
ProjectPackager.h
QtMeshCloudSession.h
GamificationTypes.h
GamificationEventQueue.h
GamificationManager.h
CloudProjectsController.h
MarketplaceClient.h
MarketplaceController.h
MarketplaceCLI.h
CloudDeepLink.h
CloudUploadProgress.h
CloudCLIPipeline.h
FeedbackPrefill.h
FeedbackDiagnostics.h
FeedbackPromptController.h
FeedbackReportHelper.h
AssetBrowserController.h
AssetScanController.h
MaterialPreviewRenderer.h
ModelTurntableRenderer.h
ModelIsometricRenderer.h
IsometricSpritesController.h
ImageTo3D/MeshGenController.h
ImageTo3D/ImageSourceController.h
EditableMesh.h
EditModeController.h
EditorModeController.h
HalfEdgeMesh.h
HDR/HDREnvironmentManager.h
HDR/HdrEquirectLoader.h
HDR/HdrIblPrecompute.h
HDR/HdrCache.h
HDR/HdrPrecomputeWorker.h
HDR/HdrIblRtss.h
HDR/HdrTonemap.h
HDR/HdrViewportPipeline.h
HDR/HdrViewportController.h
HDR/HdrMaterialScript.h
HDR/HdrEnvironmentController.h
HDR/HdrBundledLibrary.h
)

set(TEST_SOURCES "")

ADD_SUBDIRECTORY("${CMAKE_CURRENT_SOURCE_DIR}/OgreXML")
ADD_SUBDIRECTORY("${CMAKE_CURRENT_SOURCE_DIR}/Assimp")
ADD_SUBDIRECTORY("${CMAKE_CURRENT_SOURCE_DIR}/FBX")
ADD_SUBDIRECTORY("${CMAKE_CURRENT_SOURCE_DIR}/PS1")

#file(GLOB UI_FILES ./ui_files/*.ui)
# if we don't include this CMake will not include ui headers properly:
include_directories(${CMAKE_CURRENT_SOURCE_DIR} ${BUILD_INCLUDE_DIR} ${BUILD_UIH_DIR})

if(ENABLE_AUTO_UPDATER OR BUILD_TESTS)
    add_subdirectory(updater)
endif()

##############################################################
#  Processing ogre-procedural
##############################################################
set(OgreProcedural_CONFIG_FREETYPE "PROCEDURAL_NO_FREETYPE")
set(OGRE_PROCEDURAL_LIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/dependencies/ogre-procedural/library/")
set(OgreProcedural_TEMPLATES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/dependencies/ogre-procedural/CMake/Templates")
include_directories(${OGRE_PROCEDURAL_LIB_DIR}include)

configure_file(${OgreProcedural_TEMPLATES_DIR}/ProceduralPlatform.h.in ${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralPlatform.h)

set(SRC_FILES
${SRC_FILES}
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralBoxGenerator.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralCapsuleGenerator.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralConeGenerator.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralCylinderGenerator.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralIcoSphereGenerator.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralPlaneGenerator.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralRoundedBoxGenerator.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralSphereGenerator.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralTorusGenerator.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralTorusKnotGenerator.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralTubeGenerator.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralUtils.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralShape.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralShapeGenerators.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralPath.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralPathGenerators.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralTrack.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralExtruder.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralLathe.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralTriangulator.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralPrecompiledHeaders.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralMultiShape.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralMultiShapeGenerators.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralGeometryHelpers.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralBoolean.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralSpringGenerator.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralSVG.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralDebugRendering.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralTextureGenerator.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralTextureModifiers.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralNoise.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralMeshModifiers.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralTextureBuffer.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralTriangleBuffer.cpp
${OGRE_PROCEDURAL_LIB_DIR}src/ProceduralPrismGenerator.cpp
)

set(HEADER_FILES
${HEADER_FILES}
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralPlatform.h
${OGRE_PROCEDURAL_LIB_DIR}include/Procedural.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralMeshGenerator.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralBoxGenerator.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralCapsuleGenerator.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralConeGenerator.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralCylinderGenerator.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralIcoSphereGenerator.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralPlaneGenerator.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralSphereGenerator.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralRoundedBoxGenerator.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralTorusGenerator.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralTorusKnotGenerator.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralTubeGenerator.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralUtils.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralExtruder.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralLathe.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralShape.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralShapeGenerators.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralShapeGeneratorsBase.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralPath.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralPathGenerators.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralPathGeneratorsBase.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralTrack.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralSplines.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralTriangulator.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralTriangleBuffer.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralStableHeaders.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralMultiShape.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralMultiShapeGenerators.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralGeometryHelpers.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralBoolean.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralSpringGenerator.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralSVG.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralDebugRendering.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralTextureGenerator.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralTextureModifiers.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralNoise.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralMeshModifiers.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralTextureBuffer.h
${OGRE_PROCEDURAL_LIB_DIR}include/ProceduralPrismGenerator.h
)

##############################################################
#  Adding resources  
##############################################################
qt_add_resources(RESOURCE_SRCS "${CMAKE_CURRENT_SOURCE_DIR}/../resources/resource.qrc")
qt_add_resources(VAT_SHADER_RESOURCE_SRCS "${CMAKE_CURRENT_SOURCE_DIR}/../tools/vat-shaders/vat_shaders.qrc")

##############################################################
#  Adding QML Resources  
##############################################################
qt_add_resources(QML_RESOURCE_SRCS "${CMAKE_CURRENT_SOURCE_DIR}/qml_resources.qrc")

##############################################################
#  Adding QML Resources  
##############################################################
# Set Qt policies to suppress warnings
if(POLICY QTP0001)
    qt_policy(SET QTP0001 NEW)
endif()
if(POLICY QTP0004)
    qt_policy(SET QTP0004 NEW)
endif()

# Temporarily disable qt_add_qml_module to use simple QRC approach
# qt_add_qml_module(${CMAKE_PROJECT_NAME}_qml
#     URI MaterialEditorQML
#     VERSION 1.0
#     OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/MaterialEditorQML
#     QML_FILES
#         qml/MaterialEditorWindow.qml
#         qml/PassPropertiesPanel.qml
#         qml/TexturePropertiesPanel.qml
#     SOURCES
#         MaterialEditorQML.h
#         MaterialEditorQML.cpp
# )

#if(WIN32)
        file(GLOB RES "${CMAKE_CURRENT_SOURCE_DIR}/../resources/*.rc")
        file(GLOB PNG "${CMAKE_CURRENT_SOURCE_DIR}/../resources/*.png")
        file(GLOB ICO "${CMAKE_CURRENT_SOURCE_DIR}/../resources/*.ico")
        set(RESOURCE_SRCS ${RESOURCE_SRCS} ${RES} ${PNG} ${ICO})
#endif(WIN32)

OPTION(BUILD_QT_MESH_EDITOR "Build the application Qt Mesh Editor" ON)
IF(BUILD_QT_MESH_EDITOR)
##############################################################
#  Building the executable
##############################################################
if(WIN32)
        add_executable(${CMAKE_PROJECT_NAME} WIN32
	${HEADER_FILES}
	${SRC_FILES}
        ${RESOURCE_SRCS}
        ${QML_RESOURCE_SRCS}
        ${VAT_SHADER_RESOURCE_SRCS}
        MaterialEditorQML.h
        MaterialEditorQML.cpp
        )
elseif(APPLE)
        add_executable(${CMAKE_PROJECT_NAME}
	${HEADER_FILES}
	${SRC_FILES}
        ${RESOURCE_SRCS}
        ${QML_RESOURCE_SRCS}
        ${VAT_SHADER_RESOURCE_SRCS}
        MaterialEditorQML.h
        MaterialEditorQML.cpp
        )
        set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES MACOSX_BUNDLE TRUE)
else()
        add_executable(${CMAKE_PROJECT_NAME}
        ${HEADER_FILES}
        ${SRC_FILES}
        ${RESOURCE_SRCS}
        ${QML_RESOURCE_SRCS}
        ${VAT_SHADER_RESOURCE_SRCS}
        MaterialEditorQML.h
        MaterialEditorQML.cpp
        )
endif()

##############################################################
#  Create 'qtmesh' symlink/wrapper for CLI pipeline mode
##############################################################
if(APPLE)
    add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E create_symlink
            "$<TARGET_BUNDLE_DIR:${CMAKE_PROJECT_NAME}>/Contents/MacOS/${CMAKE_PROJECT_NAME}"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/qtmesh"
        COMMENT "Creating qtmesh symlink -> app bundle binary"
    )
elseif(WIN32)
    # Build a tiny qtmesh.exe launcher instead of a .cmd wrapper.
    # WinGet portable manifests don't allow .cmd files.
    add_executable(qtmesh qtmesh_launcher.cpp)
    set_target_properties(qtmesh PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
    )
else()
    add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E create_symlink
            "${CMAKE_PROJECT_NAME}"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/qtmesh"
        COMMENT "Creating qtmesh symlink -> ${CMAKE_PROJECT_NAME}"
    )
endif()

# Dev runs expect `media/` beside the executable: resources.cfg uses
# media/materials/* and RTShaderHelper adds media/RTShaderLib + media/Main
# (OgreUnifiedShader.h). Without this copy the viewport can stay black.
add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/media
        $<TARGET_FILE_DIR:${CMAKE_PROJECT_NAME}>/media
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/profiles
        $<TARGET_FILE_DIR:${CMAKE_PROJECT_NAME}>/profiles
    COMMENT "Copying media/ and profiles/ next to QtMeshEditor"
)

##############################################################
#  Linking the executable
##############################################################
if(APPLE)
    SET(OGRE_Codec_Assimp_LIBRARY_REL ${OGRE_PLUGIN_DIR}/Codec_Assimp.dylib)
elseif(UNIX)
    SET(OGRE_Codec_Assimp_LIBRARY_REL ${OGRE_PLUGIN_DIR}/Codec_Assimp.so)
elseif(WIN32)
    SET(OGRE_Codec_Assimp_LIBRARY_REL ${OGRE_PLUGIN_DIR}/libCodec_Assimp.dll.a)
endif()

# Check if Codec_Assimp exists (optional - QtMeshEditor has its own Assimp integration)
if(EXISTS "${OGRE_Codec_Assimp_LIBRARY_REL}")
    set(CODEC_ASSIMP_LINK_LIB ${OGRE_Codec_Assimp_LIBRARY_REL})
    message(STATUS "Found OGRE Codec_Assimp: ${OGRE_Codec_Assimp_LIBRARY_REL}")
else()
    set(CODEC_ASSIMP_LINK_LIB "")
    message(STATUS "OGRE Codec_Assimp not found, using built-in Assimp integration")
endif()

find_package(OpenGL REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME}
        OpenGL::GL qtmesh_studio_view
${CODEC_ASSIMP_LINK_LIB}
${OGRE_LIBRARIES}
${ASSIMP_LIBRARIES}
Qt::Gui
Qt::Core
Qt::Network
Qt::Qml
Qt::Quick
Qt::QuickControls2
meshoptimizer
xatlas
qtmesh_mikktspace
qtmesh_webp
qtmesh_sodium
)

if(stb_SOURCE_DIR)
    target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${stb_SOURCE_DIR})
endif()
if(ENABLE_OPENEXR AND tinyexr_SOURCE_DIR)
    target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
        ${tinyexr_SOURCE_DIR}
        ${tinyexr_SOURCE_DIR}/deps/miniz)
    # stable-diffusion.cpp compiles its own miniz into libstable-diffusion
    # (thirdparty/zip.c). Linking tinyexr's copy as well gave MinGW 115
    # "multiple definition of mz_*" errors, so tinyexr uses sd's miniz then
    # (it only calls mz_compress / mz_uncompress).
    if(TARGET tinyexr_miniz AND NOT TARGET stable-diffusion)
        target_link_libraries(${CMAKE_PROJECT_NAME} tinyexr_miniz)
    endif()
endif()

if(ENABLE_AUTO_UPDATER)
    target_link_libraries(${CMAKE_PROJECT_NAME} qtmesh_updater)
endif()

# Windows registry reads (updater/InstallFlavor).
if(WIN32)
    target_link_libraries(${CMAKE_PROJECT_NAME} advapi32)
elseif(APPLE)
    target_link_libraries(${CMAKE_PROJECT_NAME} "-framework Security" "-framework CoreFoundation")
endif()

# Debug macro, scoped to OUR target only (never the FetchContent deps — see
# the QTMESH_DEFINE_DEBUG note in the top-level CMakeLists).
if(QTMESH_DEFINE_DEBUG)
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE DEBUG)
endif()

# Link llama.cpp if enabled
if(ENABLE_LOCAL_LLM)
    target_link_libraries(${CMAKE_PROJECT_NAME} llama ggml)
    # mtmd = multimodal (image captioning via SmolVLM, #764). Not on Win-MinGW
    # (its llama-tools CLIs don't link there); ImageCaptioner degrades gracefully.
    if(QTMESH_HAVE_MTMD)
        target_link_libraries(${CMAKE_PROJECT_NAME} mtmd)
    endif()
    if(APPLE)
        target_link_libraries(${CMAKE_PROJECT_NAME}
            "-framework Metal"
            "-framework Foundation"
            "-framework MetalKit"
        )
    endif()
endif()

# Link stable-diffusion.cpp if enabled
if(ENABLE_STABLE_DIFFUSION)
    target_link_libraries(${CMAKE_PROJECT_NAME} stable-diffusion)
endif()

# Link ONNX Runtime if enabled (#404 — AI PBR map synthesis). The imported
# target is a SHARED lib, so copy it next to the binary at build time or it
# won't be found at runtime.
if(ENABLE_ALEMBIC)
    target_link_libraries(${CMAKE_PROJECT_NAME} qtmesh_alembic)
endif()
if(ENABLE_MANIFOLD)
    target_link_libraries(${CMAKE_PROJECT_NAME} qtmesh_manifold)
endif()
if(ENABLE_BULLET)
    target_link_libraries(${CMAKE_PROJECT_NAME} qtmesh_bullet)
endif()
if(ENABLE_USD)
    target_link_libraries(${CMAKE_PROJECT_NAME} qtmesh_usd)
endif()

if(ENABLE_OPENRIGLOGIC)
    target_link_libraries(${CMAKE_PROJECT_NAME} qtmesh_openriglogic)
endif()

if(ENABLE_DRACO AND QTMESH_DRACO_FOUND)
    target_link_libraries(${CMAKE_PROJECT_NAME} qtmesh_draco)
endif()

if(ENABLE_ONNX)
    target_link_libraries(${CMAKE_PROJECT_NAME} qtmesh_onnx)
    if(QTMESH_ONNX_LIB_DIR)
        # Copy the versioned lib AND its SONAME symlinks (libonnxruntime.so.1 /
        # .so) — the loader requests the SONAME, not the resolved versioned name,
        # so copying only one file breaks `.deb`/Docker packaging.
        file(GLOB _ort_runtime_libs
            "${QTMESH_ONNX_LIB_DIR}/libonnxruntime.so*"
            "${QTMESH_ONNX_LIB_DIR}/libonnxruntime*.dylib"
            "${QTMESH_ONNX_LIB_DIR}/libonnxruntime_providers*.so"
            "${QTMESH_ONNX_LIB_DIR}/onnxruntime.dll"
            "${QTMESH_ONNX_LIB_DIR}/onnxruntime_providers_*.dll")
        foreach(_ortlib ${_ort_runtime_libs})
            add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        "${_ortlib}" "$<TARGET_FILE_DIR:${CMAKE_PROJECT_NAME}>"
                COMMENT "Copying ONNX Runtime lib ${_ortlib} next to QtMeshEditor")
        endforeach()
    endif()
endif()

if(ENABLE_SD_CLI_HELPER AND TARGET qtmesh_sdcli)
    # Ship the FLUX.3 helper next to the editor binary (macOS: Contents/MacOS,
    # where the codesign loop signs every executable). SdCliHelper probes this
    # location; it is a self-contained static binary (see cmake/SdCliHelper.cmake).
    add_dependencies(${CMAKE_PROJECT_NAME} qtmesh_sdcli)
    # MIT compliance: ship the sd.cpp and ggml copyright + permission notices
    # with the binary, in every package (ConcatFiles errors on a missing/empty
    # input — a 0-byte notices file once shipped for trellis-cli).
    set(_sdcli_lic "${CMAKE_BINARY_DIR}/qtmesh_sdcli.THIRD_PARTY_LICENSES.txt")
    add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND}
                -DOUT=${_sdcli_lic}
                "-DIN=${QTMESH_SDCLI_SRC}/LICENSE|${QTMESH_SDCLI_SRC}/ggml/LICENSE"
                -P ${CMAKE_SOURCE_DIR}/cmake/ConcatFiles.cmake
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${QTMESH_SDCLI_BINARY}"
                "$<TARGET_FILE_DIR:${CMAKE_PROJECT_NAME}>/qtmesh_sdcli"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${_sdcli_lic}"
                "$<TARGET_FILE_DIR:${CMAKE_PROJECT_NAME}>"
        COMMENT "Copying the FLUX.3 helper (qtmesh_sdcli) next to QtMeshEditor"
        VERBATIM)
    # `make install` (the CI packaging path) must carry the helper too.
    install(PROGRAMS "${QTMESH_SDCLI_BINARY}"
            DESTINATION ${CMAKE_INSTALL_PREFIX} RENAME qtmesh_sdcli)
    install(FILES "${_sdcli_lic}" DESTINATION ${CMAKE_INSTALL_PREFIX})
endif()

if(ENABLE_TRELLIS_CPP AND TARGET qtmesh_trelliscpp)
    # Ship the bundled TRELLIS.2 runtime next to the editor binary (macOS:
    # inside Contents/MacOS). Trellis2Predictor probes this location, and the
    # GGUF weights come from AI Model Settings — so a fresh install needs no
    # extra runtime setup. Built as an isolated ExternalProject (its vendored
    # ggml fork collides with llama.cpp's ggml targets otherwise).
    add_dependencies(${CMAKE_PROJECT_NAME} qtmesh_trelliscpp)
    # MIT compliance: redistributing trellis-cli requires shipping the
    # upstream copyright + permission notices — concatenate trellis.cpp's
    # LICENSE with its vendored dependencies' notices into ONE file that
    # travels next to the binary in every package.
    set(_trellis_src "${CMAKE_BINARY_DIR}/_deps/qtmesh_trelliscpp-src")
    set(_trellis_build "${CMAKE_BINARY_DIR}/_deps/qtmesh_trelliscpp-build")
    set(_trellis_lic "${CMAKE_BINARY_DIR}/trellis-cli.THIRD_PARTY_LICENSES.txt")
    add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND}
                -DOUT=${_trellis_lic}
                "-DIN=${_trellis_src}/LICENSE|${_trellis_src}/thirdparty/ggml/LICENSE|${_trellis_src}/thirdparty/fqms/LICENSE.md|${_trellis_src}/thirdparty/meshoptimizer/LICENSE.md"
                -P ${CMAKE_SOURCE_DIR}/cmake/ConcatFiles.cmake
        COMMAND ${CMAKE_COMMAND}
                -DDEST=$<TARGET_FILE_DIR:${CMAKE_PROJECT_NAME}>
                -DCLI=${QTMESH_TRELLIS_CLI_BINARY}
                -DBUILD_DIR=${_trellis_build}
                -DLIC=${_trellis_lic}
                -P ${CMAKE_SOURCE_DIR}/cmake/CopyTrellisRuntime.cmake
        COMMENT "Copying bundled trellis-cli (+ ggml libs) next to QtMeshEditor"
        # VERBATIM is what keeps the '|' separators inside -DIN as literal
        # argument characters — without it the recipe shell can parse the
        # unquoted command line and treat '|' as a pipe.
        VERBATIM)
    # `make install` (the CI packaging path) must carry the runtime too —
    # the POST_BUILD copy only reaches the build tree. install(CODE) reuses
    # the same scoop so any leftover libggml*.so land beside the CLI AND get
    # picked up by the .deb's `cp ./bin/*.so*` → /usr/lib/qtmesheditor step
    # (snap inherits that path via LD_LIBRARY_PATH). CMAKE_INSTALL_PREFIX is
    # already the runtime bin/ dir in this project.
    install(CODE "
        execute_process(COMMAND \"${CMAKE_COMMAND}\"
            -DDEST=\${CMAKE_INSTALL_PREFIX}
            -DCLI=${QTMESH_TRELLIS_CLI_BINARY}
            -DBUILD_DIR=${_trellis_build}
            -DLIC=${_trellis_lic}
            -P \"${CMAKE_SOURCE_DIR}/cmake/CopyTrellisRuntime.cmake\"
            COMMAND_ERROR_IS_FATAL ANY)
        ")
endif()

# QuadriFlow remesh helper: QuadRemesh probes for it next to the editor
# binary. On Linux/Windows that is already the shared runtime output dir; on
# macOS it must be copied into the bundle's Contents/MacOS (where the
# codesign loop signs every executable).
# Native Kimodo post-processing (vendored NVIDIA MotionCorrection, cmake/KimodoMotionCorrection.cmake). Its licence
# notices sit next to the binary; on macOS they are copied into the bundle like the QuadriFlow helper's.
target_link_libraries(${CMAKE_PROJECT_NAME} qtmesh_kimodo_mc)
if(APPLE)
    add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${QTMESH_KIMODO_MC_LICENSES}" "$<TARGET_FILE_DIR:${CMAKE_PROJECT_NAME}>"
        COMMENT "Copying the Kimodo MotionCorrection licence notices into the app bundle")
endif()

if(TARGET qtmesh_quadriflow)
    add_dependencies(${CMAKE_PROJECT_NAME} qtmesh_quadriflow)
    if(APPLE)
        add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:qtmesh_quadriflow>"
                    "${QTMESH_QUADRIFLOW_LICENSES}"
                    "$<TARGET_FILE_DIR:${CMAKE_PROJECT_NAME}>"
            COMMENT "Copying qtmesh_quadriflow helper into the app bundle")
    endif()
endif()

# Link Sentry if enabled
if(ENABLE_SENTRY)
    target_link_libraries(${CMAKE_PROJECT_NAME} sentry)
endif()

if(ENABLE_PS1_RIP AND TARGET Qt6::Gamepad)
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE HAVE_QT_GAMEPAD)
    target_link_libraries(${CMAKE_PROJECT_NAME} Qt6::Gamepad)
endif()

# Performance capture (epic #869): Qt Multimedia for the frame sources
if(ENABLE_MOCAP)
    target_link_libraries(${CMAKE_PROJECT_NAME} Qt6::Multimedia)
    # macOS: the camera/microphone PERMISSION backends ship as STATIC Qt
    # plugins (libqdarwin*permission.a). Merely linking QtMultimedia does NOT
    # pull them in — without an explicit import, QCameraPermission's
    # requestPermission() logs "Could not find permission plugin" and returns
    # Denied instantly, so macOS never shows the prompt and the app never
    # appears under Privacy & Security → Camera. Import them so the request
    # reaches TCC. (Qt's QDarwin{Camera,Microphone}PermissionPlugin.)
    if(APPLE)
        qt_import_plugins(${CMAKE_PROJECT_NAME}
            INCLUDE Qt6::QDarwinCameraPermissionPlugin
                    Qt6::QDarwinMicrophonePermissionPlugin)
    endif()
endif()

if(ENABLE_AUTO_UPDATER AND TARGET qtmesh-relauncher)
    add_dependencies(${CMAKE_PROJECT_NAME} qtmesh-relauncher)
    if(APPLE)
        add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy
                "${CMAKE_BINARY_DIR}/bin/qtmesh-relauncher"
                "$<TARGET_BUNDLE_DIR:${CMAKE_PROJECT_NAME}>/Contents/MacOS/qtmesh-relauncher"
            COMMENT "Copying qtmesh-relauncher into app bundle"
        )
    endif()
endif()
ENDIF()

##############################################################
#  build the tests
##############################################################

if(BUILD_TESTS)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
    
    foreach(src IN LISTS SRC_FILES)
        if(NOT src MATCHES "main.cpp")
            list(APPEND TEST_SOURCES ${src})
        endif()
    endforeach()

    # Add all files ending with _test.cpp to the set (recursively to include subdirectories like Assimp)
    file(GLOB_RECURSE TestFiles "${CMAKE_CURRENT_SOURCE_DIR}/*_test.cpp")
    foreach(TestFile ${TestFiles})
        # The PS1 runtime sources (src/PS1/runtime/*.cpp) are only added to
        # SRC_FILES when ENABLE_PS1_RIP is ON, so their *_test.cpp counterparts
        # must be gated the same way — otherwise the test links a stub test
        # (e.g. TextureDecoder_test.cpp) against a missing impl and fails with
        # undefined symbols like qHash(TextureDecoder::MaterialKey).
        if(NOT ENABLE_PS1_RIP AND TestFile MATCHES "/PS1/runtime/")
            continue()
        endif()
        list(APPEND TEST_SOURCES ${TestFile})
    endforeach()

    # Include legacy widget sources that are only exercised by unit tests.
    list(APPEND TEST_SOURCES
        about.cpp
        about.h
        material.cpp
        material.h
        PrimitivesWidget.cpp
        PrimitivesWidget.h
        AnimationWidget.cpp
        AnimationWidget.h
        MaterialComboDelegate.cpp
        MaterialComboDelegate.h
        LLMSettingsWidget.cpp
        LLMSettingsWidget.h
        MCPSettingsDialog.cpp
        MCPSettingsDialog.h
        WelcomeDialog.cpp
        WelcomeDialog.h
        EcosystemWidgets.cpp
        EcosystemWidgets.h
        QtMeshIdPanel.cpp
        QtMeshIdPanel.h
        CloudAccountMenuButton.cpp
        GamificationToast.cpp
        GamificationToast.h
        CloudUploadDialog.cpp
        CloudUploadDialog.h
        FeedbackDialog.cpp
        FeedbackDialog.h
        ClickFocusFilter.h
        NativeMessageBoxGuard.h
        ${CMAKE_CURRENT_SOURCE_DIR}/animationcontrolslider.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/animationcontrolslider.h
    )

    # Create the test executable (uses custom main for gcov signal handlers)
    add_executable(UnitTests
    ${HEADER_FILES}
    ${TEST_SOURCES}
    ${RESOURCE_SRCS}
    ${QML_RESOURCE_SRCS}
    # Compile the VAT shader qrc into the test binary so VATShaderEmitter's
    # writeShaders() tests run for real instead of GTEST_SKIP-ing (the CI
    # harness treats a suite that only skips as a failure).
    ${VAT_SHADER_RESOURCE_SRCS}
    ${CMAKE_CURRENT_SOURCE_DIR}/test_main.cpp
    )
    # Use the production CLI when available. Tests-only builds run the
    # same CLI dispatcher in a child UnitTests process.
    if(TARGET ${CMAKE_PROJECT_NAME})
        add_dependencies(UnitTests ${CMAKE_PROJECT_NAME})
        set_property(SOURCE CanvasWorkflow_test.cpp APPEND PROPERTY COMPILE_DEFINITIONS
            QTMESH_CANVAS_EDITOR_PATH="$<TARGET_FILE:${CMAKE_PROJECT_NAME}>")
    endif()
    target_compile_definitions(UnitTests PRIVATE BATCH_EXPORTER_TEST_SEAM QTMESH_UNIT_TESTS
        "QTMESH_UT_SOURCE_ROOT=\"${CMAKE_SOURCE_DIR}\"")
    # QuadRemesh tests drive the real QuadriFlow helper (same bin/ dir).
    if(TARGET qtmesh_quadriflow)
        add_dependencies(UnitTests qtmesh_quadriflow)
    endif()
    # Debug macro, scoped to the test target only (not FetchContent deps).
    if(QTMESH_DEFINE_DEBUG)
        target_compile_definitions(UnitTests PRIVATE DEBUG)
    endif()
    # Opt-in local integration tests that boot a real libretro core against a
    # user-supplied BIOS+ISO (env-gated at runtime too). Off in CI.
    option(ENABLE_PS1_LIBRETRO_INTEGRATION_TESTS
        "Compile PS1 libretro integration tests (need local BIOS/ISO)" OFF)
    if(ENABLE_PS1_LIBRETRO_INTEGRATION_TESTS)
        target_compile_definitions(UnitTests PRIVATE QTMESH_PS1_LIBRETRO_INTEGRATION_TESTS)
    endif()

    # Link against Google Test libraries (no gtest_main - we provide our own main)
    target_link_libraries(UnitTests
        OpenGL::GL qtmesh_studio_view
    gtest
    gmock
    ${CODEC_ASSIMP_LINK_LIB}
    ${OGRE_LIBRARIES}
    ${ASSIMP_LIBRARIES}
    Qt::Widgets Qt::Core Qt::Gui Qt::Test Qt::Network Qt::Qml Qt::Quick Qt::QuickWidgets Qt::QuickControls2
    meshoptimizer xatlas qtmesh_mikktspace qtmesh_webp qtmesh_sodium qtmesh_updater)

    if(stb_SOURCE_DIR)
        target_include_directories(UnitTests PRIVATE ${stb_SOURCE_DIR})
    endif()
    if(ENABLE_OPENEXR AND tinyexr_SOURCE_DIR)
        target_include_directories(UnitTests PRIVATE
            ${tinyexr_SOURCE_DIR}
            ${tinyexr_SOURCE_DIR}/deps/miniz)
        # stable-diffusion.cpp compiles its own miniz into libstable-diffusion
        # (thirdparty/zip.c). Linking tinyexr's copy as well gave MinGW 115
        # "multiple definition of mz_*" errors, so tinyexr uses sd's miniz then
        # (it only calls mz_compress / mz_uncompress).
        if(TARGET tinyexr_miniz AND NOT TARGET stable-diffusion)
            target_link_libraries(UnitTests tinyexr_miniz)
        endif()
    endif()

    # Windows registry reads (updater/InstallFlavor), same as the app.
    if(WIN32)
        target_link_libraries(UnitTests advapi32)
    elseif(APPLE)
        target_link_libraries(UnitTests "-framework Security" "-framework CoreFoundation")
    endif()

    # Link llama.cpp for tests if enabled (mtmd for the captioner where present)
    target_link_libraries(UnitTests qtmesh_kimodo_mc)
    if(ENABLE_LOCAL_LLM)
        target_link_libraries(UnitTests llama ggml)
        if(QTMESH_HAVE_MTMD)
            target_link_libraries(UnitTests mtmd)
        endif()
    endif()

    # Link stable-diffusion.cpp for tests if enabled
    if(ENABLE_STABLE_DIFFUSION)
        target_link_libraries(UnitTests stable-diffusion)
    endif()

    if(ENABLE_ALEMBIC)
        target_link_libraries(UnitTests qtmesh_alembic)
    endif()

    if(ENABLE_MANIFOLD)
        target_link_libraries(UnitTests qtmesh_manifold)
    endif()
    if(ENABLE_BULLET)
        target_link_libraries(UnitTests qtmesh_bullet)
    endif()
    if(ENABLE_USD)
        target_link_libraries(UnitTests qtmesh_usd)
    endif()

    if(ENABLE_OPENRIGLOGIC)
        target_link_libraries(UnitTests qtmesh_openriglogic)
    endif()

    if(ENABLE_DRACO AND QTMESH_DRACO_FOUND)
        target_link_libraries(UnitTests qtmesh_draco)
    endif()

    # Link ONNX Runtime for tests if enabled (#404)
    if(ENABLE_ONNX)
        target_link_libraries(UnitTests qtmesh_onnx)
        if(QTMESH_ONNX_LIB_DIR)
            file(GLOB _ort_test_libs
                "${QTMESH_ONNX_LIB_DIR}/libonnxruntime.so*"
                "${QTMESH_ONNX_LIB_DIR}/libonnxruntime*.dylib"
                "${QTMESH_ONNX_LIB_DIR}/libonnxruntime_providers*.so"
                "${QTMESH_ONNX_LIB_DIR}/onnxruntime.dll"
                "${QTMESH_ONNX_LIB_DIR}/onnxruntime_providers_*.dll")
            foreach(_ortlib ${_ort_test_libs})
                add_custom_command(TARGET UnitTests POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                            "${_ortlib}" "$<TARGET_FILE_DIR:UnitTests>"
                    COMMENT "Copying ONNX Runtime lib ${_ortlib} next to UnitTests")
            endforeach()
        endif()
    endif()

    # Link Sentry for tests if enabled
    if(ENABLE_SENTRY)
        target_link_libraries(UnitTests sentry)
    endif()

    ADD_DEPENDENCIES(UnitTests ui)

    # Performance capture (epic #869): Qt Multimedia for the frame sources
    if(ENABLE_MOCAP)
        target_link_libraries(UnitTests Qt6::Multimedia)
    endif()

    if(ENABLE_PS1_RIP)
        add_dependencies(UnitTests qtmesh_ps1core_stub)
        if(TARGET qtmesh_ps1core_libretro)
            add_dependencies(UnitTests qtmesh_ps1core_libretro)
        endif()
        if(TARGET Qt6::Gamepad)
            target_compile_definitions(UnitTests PRIVATE HAVE_QT_GAMEPAD)
            target_link_libraries(UnitTests Qt6::Gamepad)
        endif()

        # Test-only fake libretro core exporting the qtmesh rip ABI (#817):
        # lets InCoreRipCapture_test exercise the full in-core capture chain
        # (handshake → GTE records → GP0 correlation → provenance) through the
        # real plugin trampolines with zero ROMs/BIOS. Plain C, no Qt.
        add_library(fake_rip_core MODULE
            ${CMAKE_SOURCE_DIR}/tests/fake_rip_core/fake_rip_core.c)
        target_include_directories(fake_rip_core PRIVATE
            ${CMAKE_SOURCE_DIR}/src/PS1/runtime)
        set_target_properties(fake_rip_core PROPERTIES
            PREFIX ""
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
        if(APPLE)
            # MODULE libraries default to .so even on macOS; the test resolves
            # the artifact with the platform's shared-library suffix.
            set_target_properties(fake_rip_core PROPERTIES SUFFIX ".dylib")
        endif()
        add_dependencies(UnitTests fake_rip_core)
    endif()

    # On macOS, create symlinks from Ogre plugin .framework bundles into the
    # UnitTests binary directory so that plugins.cfg (PluginFolder=../) can
    # find them.  The app bundle has these in Contents/MacOS/ via INSTALL
    # commands, but UnitTests is a plain executable — not a bundle.
    # Discover tests at ctest time (not build time) so CI can provide Xvfb/GL env.
    gtest_discover_tests(UnitTests DISCOVERY_MODE PRE_TEST)

    # Copy RTSS shader resources to the UnitTests binary directory so that
    # RTSSResourcesTest can find them without requiring cmake --install.
    # The test looks for media/RTShaderLib/ and media/Main/ relative to
    # applicationDirPath().
    add_custom_command(TARGET UnitTests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_SOURCE_DIR}/media/RTShaderLib
            $<TARGET_FILE_DIR:UnitTests>/media/RTShaderLib
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_SOURCE_DIR}/media/Main
            $<TARGET_FILE_DIR:UnitTests>/media/Main
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_SOURCE_DIR}/media/paint
            $<TARGET_FILE_DIR:UnitTests>/media/paint
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_SOURCE_DIR}/profiles
            $<TARGET_FILE_DIR:UnitTests>/profiles
        COMMENT "Copying RTSS shader resources and platform profiles to test binary directory"
    )
endif()


##############################################################
#  Install libraries
##############################################################
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    IF(OGRE_Plugin_CgProgramManager_INCLUDE_DIR)
        SET(OGRELIBLIST cg
            Plugin_CgProgramManager_d
        )
    ENDIF()
    SET(OGRELIBLIST ${OGRELIBLIST}
        OgreMain_d
        Codec_Assimp_d
        Codec_STBI_d
        RenderSystem_GL_d
        Plugin_OctreeSceneManager_d
        Plugin_BSPSceneManager_d
        Plugin_ParticleFX_d
        Plugin_PCZSceneManager_d
        Plugin_OctreeZone_d
        OgrePaging_d
        OgreProperty_d
        OgreTerrain_d
        OgreRTShaderSystem_d
        OgreVolume_d
        OgreOverlay_d
        OgreMeshLodGenerator_d)

    FOREACH(ogrelib ${OGRELIBLIST})
        IF(WIN32)
            INSTALL(FILES ${OGRE_PLUGIN_DIR_DBG}/${ogrelib}.dll DESTINATION ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
        ENDIF()
    ENDFOREACH(ogrelib)
    IF(WIN32 AND OGRE_PLUGIN_DIR_DBG)
        file(GLOB _OGRE_WIN_RUNTIME_DLLS_DBG
            "${OGRE_PLUGIN_DIR_DBG}/Ogre*.dll"
            "${OGRE_PLUGIN_DIR_DBG}/Plugin_*.dll"
            "${OGRE_PLUGIN_DIR_DBG}/Codec_*.dll"
            "${OGRE_PLUGIN_DIR_DBG}/RenderSystem_*.dll"
            "${OGRE_PLUGIN_DIR_DBG}/cg.dll")
        if(_OGRE_WIN_RUNTIME_DLLS_DBG)
            install(FILES ${_OGRE_WIN_RUNTIME_DLLS_DBG}
                    DESTINATION ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
        endif()
    ENDIF()
else()
    IF(OGRE_Plugin_CgProgramManager_INCLUDE_DIR)
        SET(OGRELIBLIST cg
            Plugin_CgProgramManager
        )
    ENDIF()
    SET(OGRELIBLIST ${OGRELIBLIST}
        OgreMain
        Codec_Assimp
        Codec_STBI
        RenderSystem_GL
        Plugin_OctreeSceneManager
        Plugin_BSPSceneManager
        Plugin_ParticleFX
        Plugin_PCZSceneManager
        Plugin_OctreeZone
        OgrePaging
        OgreProperty
        OgreTerrain
        OgreRTShaderSystem
        OgreVolume
        OgreOverlay
        OgreMeshLodGenerator)
    IF(APPLE) # this is just for test, it is not using OgreBites yet. TODO: remove
        SET(OGRELIBLIST ${OGRELIBLIST}
            OgreBites
            OgreBullet
            RenderSystem_GL3Plus
        )
    ENDIF()
    FOREACH(ogrelib ${OGRELIBLIST})
        IF(WIN32)
            install(FILES ${OGRE_PLUGIN_DIR}/${ogrelib}.dll DESTINATION ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
        ELSEIF(APPLE)
            if(EXISTS ${OGRE_PLUGIN_DIR}/${ogrelib}.dylib)
                INSTALL(FILES ${OGRE_PLUGIN_DIR}/${ogrelib}.dylib DESTINATION ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/QtMeshEditor.app/Contents/MacOS)
                if(EXISTS ${OGRE_PLUGIN_DIR}/${ogrelib}.${OGRE_VERSION_MAJOR}.${OGRE_VERSION_MINOR}.dylib)
                    INSTALL(FILES ${OGRE_PLUGIN_DIR}/${ogrelib}.${OGRE_VERSION_MAJOR}.${OGRE_VERSION_MINOR}.dylib DESTINATION ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/QtMeshEditor.app/Contents/MacOS)
                endif()
            elseif(EXISTS ${OGRE_PLUGIN_DIR}/../lib${ogrelib}.dylib)
                INSTALL(FILES ${OGRE_PLUGIN_DIR}/../lib${ogrelib}.dylib DESTINATION ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/QtMeshEditor.app/Contents/MacOS)
                if(EXISTS ${OGRE_PLUGIN_DIR}/../lib${ogrelib}.${OGRE_VERSION_MAJOR}.${OGRE_VERSION_MINOR}.dylib)
                    INSTALL(FILES ${OGRE_PLUGIN_DIR}/../lib${ogrelib}.${OGRE_VERSION_MAJOR}.${OGRE_VERSION_MINOR}.dylib DESTINATION ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/QtMeshEditor.app/Contents/MacOS)
                endif()
            endif()
        ELSEIF(UNIX)
            IF(EXISTS ${OGRE_${ogrelib}_LIBRARY_REL})
                INSTALL(FILES ${OGRE_${ogrelib}_LIBRARY_REL}.${OGRE_VERSION_MAJOR}.${OGRE_VERSION_MINOR} DESTINATION ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
		INSTALL(FILES ${OGRE_${ogrelib}_LIBRARY_REL}.${OGRE_VERSION_MAJOR}.${OGRE_VERSION_MINOR} DESTINATION /usr/local/lib)
            ENDIF()
            IF(EXISTS ${OGRE_PLUGIN_DIR}/${ogrelib}.so.${OGRE_VERSION_MAJOR}.${OGRE_VERSION_MINOR})
                INSTALL(FILES ${OGRE_PLUGIN_DIR}/${ogrelib}.so.${OGRE_VERSION_MAJOR}.${OGRE_VERSION_MINOR} DESTINATION ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
		INSTALL(FILES ${OGRE_PLUGIN_DIR}/${ogrelib}.so.${OGRE_VERSION_MAJOR}.${OGRE_VERSION_MINOR} DESTINATION /usr/local/lib)
            ENDIF()
            IF(EXISTS ${OGRE_PLUGIN_DIR}/../lib${ogrelib}.so.${OGRE_VERSION_MAJOR}.${OGRE_VERSION_MINOR})
                INSTALL(FILES ${OGRE_PLUGIN_DIR}/../lib${ogrelib}.so.${OGRE_VERSION_MAJOR}.${OGRE_VERSION_MINOR} DESTINATION ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
		INSTALL(FILES ${OGRE_PLUGIN_DIR}/../lib${ogrelib}.so.${OGRE_VERSION_MAJOR}.${OGRE_VERSION_MINOR} DESTINATION /usr/local/lib)
            ENDIF()
        ENDIF()
    ENDFOREACH(ogrelib)
    # Windows: also install every Ogre runtime DLL beside the plugins dir so component
    # libraries (e.g. OgreMeshLodGenerator.dll) cannot be omitted from OGRELIBLIST.
    IF(WIN32 AND OGRE_PLUGIN_DIR)
        file(GLOB _OGRE_WIN_RUNTIME_DLLS
            "${OGRE_PLUGIN_DIR}/Ogre*.dll"
            "${OGRE_PLUGIN_DIR}/Plugin_*.dll"
            "${OGRE_PLUGIN_DIR}/Codec_*.dll"
            "${OGRE_PLUGIN_DIR}/RenderSystem_*.dll"
            "${OGRE_PLUGIN_DIR}/cg.dll"
            # Ogre's bundled zlib (Codec_STBI imports it). Its DLL name changed
            # with zlib 1.3.2 in Ogre 14.6: libzlib.dll -> libz.dll.
            "${OGRE_PLUGIN_DIR}/libz.dll"
            "${OGRE_PLUGIN_DIR}/libzlib.dll"
            "${OGRE_PLUGIN_DIR}/zlib*.dll")
        if(_OGRE_WIN_RUNTIME_DLLS)
            install(FILES ${_OGRE_WIN_RUNTIME_DLLS}
                    DESTINATION ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
        endif()
    ENDIF()
endif()

##############################################################
#  Configure Info.plist for Mac OS X
##############################################################
if(APPLE)
    # Configure the real Info.plist into the build tree AND set it as the
    # bundle's plist on the target, so the .app that the plain build produces
    # carries NSCameraUsageDescription + a stable CFBundleIdentifier + the file
    # associations — not CMake's empty MACOSX_BUNDLE default. Without this the
    # OS refuses the camera-permission prompt (empty bundle id + no usage
    # string) and the app never appears under Privacy & Security → Camera.
    # (Release/deploy.yml still copies the install-prefix copy too; harmless.)
    set(_QTMESH_BUNDLE_PLIST "${CMAKE_CURRENT_BINARY_DIR}/QtMeshEditor-Info.plist")
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
        "${_QTMESH_BUNDLE_PLIST}"
        @ONLY)
    set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${_QTMESH_BUNDLE_PLIST}")
    # Keep the install-prefix copy for the release manual-copy step.
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
        "${CMAKE_INSTALL_PREFIX}/Info.plist"
        @ONLY)
endif()

if(APPLE AND CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    # QTMESH_ENABLE_METAL_TRACE is declared in the top-level CMakeLists.txt.
    if(QTMESH_ENABLE_METAL_TRACE AND CMAKE_OSX_SYSROOT MATCHES "MacOSX10")
        message(STATUS "Metal tracing requires a newer SDK")
    elseif(QTMESH_ENABLE_METAL_TRACE)
        # OBJCXX is enabled in the top-level CMakeLists.txt.
        add_library(qtmesh_metal_trace STATIC RenderCore/MetalTrace.mm)
        set_target_properties(qtmesh_metal_trace PROPERTIES OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED YES)
        target_compile_options(qtmesh_metal_trace PRIVATE -fobjc-arc)
        target_compile_definitions(qtmesh_metal_trace PUBLIC QTMESH_METAL_TRACE=1)
        target_link_libraries(qtmesh_metal_trace PUBLIC "-framework Metal" "-framework Foundation")
        foreach(app IN ITEMS ${CMAKE_PROJECT_NAME} UnitTests)
            if(TARGET ${app})
                target_link_libraries(${app} qtmesh_metal_trace)
            endif()
        endforeach()
    endif()
endif()

# Intel Open Image Denoise (Apache-2.0) for traced frames. Optional: without it
# the native a-trous filter (RenderCore/Denoise.cpp) is used.
option(QTMESH_ENABLE_OIDN "Use Intel Open Image Denoise for traced frames when found" ON)
if(QTMESH_ENABLE_OIDN)
    find_package(OpenImageDenoise 2 CONFIG QUIET)
    if(OpenImageDenoise_FOUND)
        message(STATUS "Open Image Denoise ${OpenImageDenoise_VERSION}: traced-frame denoising enabled")
        foreach(app IN ITEMS ${CMAKE_PROJECT_NAME} UnitTests)
            if(TARGET ${app})
                target_link_libraries(${app} OpenImageDenoise)
                target_compile_definitions(${app} PRIVATE QTMESH_OIDN=1)
            endif()
        endforeach()
    else()
        message(STATUS "Open Image Denoise not found: traced frames use the a-trous denoiser")
    endif()
endif()

option(QTMESH_ENABLE_VULKAN_TRACE "Build experimental Vulkan ray queries" OFF)
if(QTMESH_ENABLE_VULKAN_TRACE)
    add_subdirectory(RenderCore)
    foreach(app IN ITEMS ${CMAKE_PROJECT_NAME} UnitTests)
        if(TARGET ${app})
            target_link_libraries(${app} qtmesh_vulkan_trace)
        endif()
    endforeach()
endif()
