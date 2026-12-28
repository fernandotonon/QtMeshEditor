#ifndef MCPSERVER_H
#define MCPSERVER_H

#include <QObject>
#include <QJsonObject>
#include "MeshSegmenter.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QFile>
#include <QSocketNotifier>
#include <QCoreApplication>
#include <QTcpServer>
#include <QTcpSocket>
#include <QHostAddress>
#include <QMap>
#include <QTimer>
#include <functional>
#include <memory>

#include <OgreException.h>

namespace Ogre { class SceneNode; class Entity; }

class MainWindow;

/**
 * @brief MCP (Model Context Protocol) Server for QtMeshEditor
 *
 * This server allows AI agents (Claude, Cursor, etc.) to interact with
 * QtMeshEditor programmatically via the MCP protocol.
 *
 * MCP uses JSON-RPC 2.0 over stdio for communication.
 */
class MCPServer : public QObject
{
    Q_OBJECT

public:
    explicit MCPServer(QObject *parent = nullptr);
    ~MCPServer();

    /**
     * @brief Start the MCP server in stdio mode
     * Reads from stdin, writes to stdout
     */
    void start();

    /**
     * @brief Stop the MCP server
     */
    void stop();

    /**
     * @brief Start the HTTP REST API server
     * @param port TCP port to listen on (default 8080)
     * @return true if the server started successfully
     */
    bool startHttp(int port = 8080);

    /**
     * @brief Call a tool by name with arguments (public API for HTTP and AI Chat)
     */
    QJsonObject callTool(const QString &name, const QJsonObject &args);

    /**
     * @brief Build the list of available tools (public API for AI Chat)
     */
    QJsonArray buildToolsList();

    /**
     * @brief Set the main window reference for accessing editor functionality
     */
    void setMainWindow(QObject *mainWindow);

    /**
     * @brief Set the file descriptor for MCP output (instead of stdout)
     * Used when stdout is redirected to stderr to avoid mixing with Ogre output
     */
    void setOutputFd(int fd);

    /**
     * @brief Stop the HTTP REST API server
     */
    void stopHttp();

    /**
     * @brief Check if the HTTP server is currently running
     */
    bool isHttpRunning() const;

    /**
     * @brief Get the configured HTTP port
     */
    int httpPort() const;

    // ---- HTTP API hardening (#984) ----
    // The HTTP API can drive EVERY tool, mutating ones included, so it is
    // loopback-only and (optionally) token-protected. Tools execute only via
    // POST /api/tools/<name>; a GET there is answered 405 and runs nothing.

    /** Shared secret for the HTTP API. Empty = no authentication (the
     *  default). When set, every /api request except the CORS preflight must
     *  carry `Authorization: Bearer <token>` or `X-Api-Key: <token>`, else 401.
     *  An explicit value wins over the env/QSettings resolution done by
     *  startHttp(). */
    void setHttpToken(const QString &token);
    QString httpToken() const;

    /** Interface the HTTP server binds. Default is loopback (127.0.0.1);
     *  pass QHostAddress::Any to expose it (e.g. inside a container with a
     *  mapped port) — then a token is strongly advised. */
    void setHttpBindAddress(const QHostAddress &address);
    QHostAddress httpBindAddress() const;

    /** Token from `QTMESH_HTTP_TOKEN`, else QSettings `mcp/httpToken`, else empty. */
    static QString resolveHttpToken();
    /** Read a token from a file (`--http-token-file`): whole content trimmed of
     *  surrounding whitespace/newlines. Empty result + `error` set when the
     *  file is missing, unreadable or blank. The secret is never placed on the
     *  command line, where every local user could read it via `ps`. */
    static QString readHttpTokenFile(const QString &path, QString *error = nullptr);
    /** Bind address from `QTMESH_HTTP_BIND` (e.g. "0.0.0.0"), else loopback. */
    static QHostAddress resolveHttpBindAddress();
    /** True when the raw request header block carries `token` as a Bearer
     *  Authorization or X-Api-Key value (header names and the Bearer scheme are
     *  case-insensitive; the comparison is constant-time). An empty `token`
     *  never authorizes. Pure — unit-tested without a socket. */
    static bool httpRequestAuthorized(const QString &headerBlock, const QString &token);

    /**
     * @brief Check if server is running
     */
    bool isRunning() const { return m_running; }

    /**
     * @brief Mark Ogre initialization as failed (for testing without GL context)
     */
    void setOgreInitFailed(bool failed) { m_ogreInitFailed = failed; }

    /// Cleared when a heavy tool starts; set by requestToolCancel().
    bool m_toolCancelRequested = false;

signals:
    void messageReceived(const QJsonObject &message);
    void errorOccurred(const QString &error);
    /// Progress of a long-running (heavy) tool, for in-app callers that drive
    /// tools synchronously — the AI agent shows it in the chat panel. `done`/
    /// `total` are units of the current stage; total <= 0 means "indeterminate".
    void toolProgress(const QString &tool, const QString &stage, int done, int total);

public:
    /// Ask the running heavy tool to stop at its next progress callback. The
    /// tool then returns a normal "cancelled" error result. Safe to call when
    /// nothing is running (the flag is cleared when the next tool starts).
    void requestToolCancel() { m_toolCancelRequested = true; }
    bool toolCancelRequested() const { return m_toolCancelRequested; }

private slots:
    void onReadyRead();
    void onHttpConnection();

private:
    using ToolHandler = QJsonObject (MCPServer::*)(const QJsonObject &);

    // Message handling
    void processMessage(const QByteArray &data);
    void sendResponse(const QJsonObject &response);
    void sendError(const QJsonValue &id, int code, const QString &message);
    void sendNotification(const QString &method, const QJsonObject &params);

    // MCP Protocol handlers
    QJsonObject handleInitialize(const QJsonObject &params);
    QJsonObject handleToolsList();
    QJsonObject handleToolsCall(const QJsonObject &params);
    QJsonObject handleResourcesList();
    QJsonObject handleResourcesRead(const QJsonObject &params);

    // Tool implementations
    QJsonObject toolCreateMaterial(const QJsonObject &args);
    QJsonObject toolModifyMaterial(const QJsonObject &args);
    QJsonObject toolGetMaterial(const QJsonObject &args);
    QJsonObject toolListMaterials(const QJsonObject &args);
    QJsonObject toolApplyMaterial(const QJsonObject &args);
    QJsonObject toolListMaterialPresets(const QJsonObject &args);
    QJsonObject toolApplyMaterialPreset(const QJsonObject &args);
    QJsonObject toolListStylizedTunables(const QJsonObject &args);
    QJsonObject toolSetStylizedTunable(const QJsonObject &args);
    QJsonObject toolSetHdrEnvironment(const QJsonObject &args);
    QJsonObject toolGetHdrEnvironment(const QJsonObject &args);
    QJsonObject toolSetTonemap(const QJsonObject &args);
    QJsonObject toolSetEnvIntensity(const QJsonObject &args);
    QJsonObject toolSetEnvTint(const QJsonObject &args);
    /// #406: LLM-assisted material from a natural-language description. Drives
    /// the local LLM synchronously and binds the generated material to the
    /// target/selected mesh. Errors gracefully when no model is loaded.
    QJsonObject toolDescribeMaterial(const QJsonObject &args);
    QJsonObject toolLoadMesh(const QJsonObject &args);
    /// Select every user scene node and frame the active viewport camera on the
    /// aggregate bounds, so a headless take_screenshot after load_mesh actually
    /// shows the mesh (frameSelection() no-ops on an empty selection). No-op
    /// when no MainWindow/viewport (headless --mcp without GUI).
    void frameSceneInActiveViewport();
    QJsonObject toolGetMeshInfo(const QJsonObject &args);
    QJsonObject toolTransformMesh(const QJsonObject &args);
    QJsonObject toolTransformSubMesh(const QJsonObject &args);
    QJsonObject toolListTextures(const QJsonObject &args);
    QJsonObject toolSetTexture(const QJsonObject &args);
    QJsonObject toolExportMesh(const QJsonObject &args);
    /// xatlas-backed automatic UV unwrap on the currently selected
    /// entity (issue #400). Writes non-overlapping UVs into the
    /// chosen channel (default 0). Skin weights survive the seam
    /// splits via xref remap.
    QJsonObject toolAutoUvUnwrap(const QJsonObject &args);
    /// Issue #465: UV channel/island/overlap info for the selected entity.
    QJsonObject toolUvInfo(const QJsonObject &args);
    /// Issue #465: headless geometric UV projection (box/cylinder/sphere/reset).
    QJsonObject toolUvProject(const QJsonObject &args);
    /// Issue #465: mark seam edges on the selected mesh.
    QJsonObject toolUvSetSeams(const QJsonObject &args);
    /// Issue #465: xatlas re-unwrap of selected triangle indices on one submesh.
    QJsonObject toolUvUnwrapSelection(const QJsonObject &args);
    /// Issue #401: triangle-pairing quad retopology on the
    /// currently selected entity. Pairs adjacent triangles into
    /// convex quads when coplanarity + shape + aspect ratio gates
    /// pass. Output is committed via the n-gon binding.
    QJsonObject toolRetopologize(const QJsonObject &args);
    QJsonObject retopologizeQuadriFlow(const QJsonObject &args);
    /// Issue #402 (+ #819): compute skin weights (geodesic-voxel
    /// default). Mesh must have a skeleton attached.
    QJsonObject toolComputeSkinWeights(const QJsonObject &args);
    /// #819 Slice D: toggle the selected entity's skinning display
    /// mode ("linear" | "dual-quaternion") via RTSS hardware
    /// skinning. Display only — exported weights are unchanged.
    QJsonObject toolSetSkinningDisplay(const QJsonObject &args);
    /// #407: native auto-rig of the selected static mesh (template embedding),
    /// optional skin chain + re-export.
    QJsonObject toolAutoRig(const QJsonObject &args);
    QJsonObject toolRemoveSkeleton(const QJsonObject &args);
    QJsonObject toolTrimAnimation(const QJsonObject &args);
    /// #889: fit the ARKit blendshape template onto the selected face mesh
    /// (NRICP + deformation transfer), attach the 52 ARKit morph targets, and
    /// optionally re-export.
    QJsonObject toolAddArkitBlendshapes(const QJsonObject &args);
    QJsonObject toolGenerateLipsync(const QJsonObject &args);
    /// Issue #403: mesh-aware (depth-conditioned) texture
    /// generation. Renders the selected entity's depth map and
    /// conditions sd.cpp on it via a ControlNet depth model, then
    /// applies the result to the active material diffuse. Async —
    /// returns immediately; progress flows through SD signals.
    QJsonObject toolGenerateMeshTexture(const QJsonObject &args);
    QJsonObject toolGeneratePbrMaps(const QJsonObject &args);
    /// Issue #405: Real-ESRGAN 2x/4x texture super-resolution. Writes
    /// <stem>_upscaled.png next to the source; model downloaded on first use.
    QJsonObject toolUpscaleTexture(const QJsonObject &args);
    QJsonObject toolPhotoDepth(const QJsonObject &args);   // #1018
    QJsonObject toolInpaintTexture(const QJsonObject &args);   // #1017
    QJsonObject toolGetSceneInfo(const QJsonObject &args);
    QJsonObject toolTakeScreenshot(const QJsonObject &args);
    QJsonObject toolCreatePrimitive(const QJsonObject &args);
    QJsonObject toolAnimate(const QJsonObject &args);
    QJsonObject toolListSkeletalAnimations(const QJsonObject &args);
    QJsonObject toolGetAnimationInfo(const QJsonObject &args);
    QJsonObject toolSetAnimationLength(const QJsonObject &args);
    QJsonObject toolSetAnimationTime(const QJsonObject &args);
    QJsonObject toolAddKeyframe(const QJsonObject &args);
    QJsonObject toolRemoveKeyframe(const QJsonObject &args);
    QJsonObject toolPlayAnimation(const QJsonObject &args);
    QJsonObject toolToggleSkeletonDebug(const QJsonObject &args);
    QJsonObject toolToggleBoneWeights(const QJsonObject &args);
    QJsonObject toolToggleNormals(const QJsonObject &args);
    QJsonObject toolSetPreviewState(const QJsonObject &args);
    QJsonObject toolGetPreviewState(const QJsonObject &args);
    QJsonObject toolSetViewportPreview(const QJsonObject &args);
    QJsonObject toolApplyPreviewPreset(const QJsonObject &args);
    QJsonObject toolClearPreviewState(const QJsonObject &args);
    QJsonObject toolToggleMeshInfo(const QJsonObject &args);
    QJsonObject toolMergeAnimations(const QJsonObject &args);
    QJsonObject toolResampleAnimation(const QJsonObject &args);
    QJsonObject toolSimplifyAnimation(const QJsonObject &args);
    QJsonObject toolAnalyzeAnimation(const QJsonObject &args);
    QJsonObject toolBakeAnimationFps(const QJsonObject &args);
    QJsonObject toolMotionInBetween(const QJsonObject &args);
    QJsonObject toolGenerateMotion(const QJsonObject &args);    // #411 text-to-motion
    QJsonObject toolGenerateMotionKimodo(const QJsonObject &args);
    QJsonObject toolGenerateMotionT2M(const QJsonObject &args);      // experimental QtMesh T2M backend   // NVIDIA Kimodo backend / saved motion files
    QJsonObject runKimodoGeneration(const QJsonObject& args, QStringList* files, QJsonObject* manifest, QString* outputDir);
    QJsonObject applyKimodoMotion(const QJsonObject& args, Ogre::Entity* entity, const QStringList& files, const QJsonObject& manifest);
    QJsonObject toolAdjustArmSpace(const QJsonObject &args);    // #854 arm-space
    QJsonObject toolPinFeet(const QJsonObject &args);           // #856 foot-contact pin
    bool applyGenericSegmentArgs(const QJsonObject& args, bool generic,
                                 MeshSegmenter::Options& opts, QString& error);
    MeshSegmenter::ProgressFn segmentProgressPump(const QString& tool);
    QJsonObject toolSegmentMesh(const QJsonObject &args);
    QJsonObject toolSplitMeshBySegments(const QJsonObject &args);
    // Lattice deformer (free-form deformation)
    QJsonObject toolLatticeBegin(const QJsonObject &args);
    QJsonObject toolLatticeGet(const QJsonObject &args);
    QJsonObject toolLatticeSetPoints(const QJsonObject &args);
    QJsonObject toolLatticeApply(const QJsonObject &args);
    QJsonObject toolLatticeCancel(const QJsonObject &args);
    QJsonObject toolLatticeDeform(const QJsonObject &args);
    QJsonObject toolWrapMesh(const QJsonObject &args);
    QJsonObject toolGenerateMeshVariants(const QJsonObject &args);
    QJsonObject toolEnhanceMesh(const QJsonObject &args);
    QJsonObject toolExplodeMeshParts(const QJsonObject &args);   // #862/#864
    QJsonObject toolJoinMeshParts(const QJsonObject &args);      // #862/#864
    QJsonObject toolGenerateMeshFromImage(const QJsonObject &args);   // #764 image-to-3D
    QJsonObject toolGenerateCharacter(const QJsonObject &args);        // character generator
    QJsonObject toolGenerateBodyFromPhoto(const QJsonObject &args);   // #1100 photo -> MHR body
    QJsonObject toolSaveScene(const QJsonObject &args);
    QJsonObject toolOpenScene(const QJsonObject &args);
    QJsonObject toolValidateMesh(const QJsonObject &args);
    QJsonObject toolGenerateLods(const QJsonObject &args);
    QJsonObject toolGenerateAutoLods(const QJsonObject &args);
    QJsonObject toolRemoveLods(const QJsonObject &args);
    QJsonObject toolGetLodInfo(const QJsonObject &args);
    QJsonObject toolGetMemoryUsage(const QJsonObject &args);
    QJsonObject toolAnalyzeDrawCalls(const QJsonObject &args);
    QJsonObject toolOptimizeVertexCache(const QJsonObject &args);
    QJsonObject toolDecimateMesh(const QJsonObject &args);
    QJsonObject toolListFiles(const QJsonObject &args);
    QJsonObject toolSearchFiles(const QJsonObject &args);
    QJsonObject toolReadFile(const QJsonObject &args);
    QJsonObject toolCameraControl(const QJsonObject &args);
    QJsonObject toolGetCameraInfo(const QJsonObject &args);
    QJsonObject toolDeleteEntity(const QJsonObject &args);
    QJsonObject toolCreateLight(const QJsonObject &args);
    QJsonObject toolDeleteLight(const QJsonObject &args);
    QJsonObject toolListLights(const QJsonObject &args);
    QJsonObject toolSetLightProperty(const QJsonObject &args);
    QJsonObject toolApplyLightRig(const QJsonObject &args);
    QJsonObject toolDuplicateEntity(const QJsonObject &args);
    QJsonObject toolSelectEntity(const QJsonObject &args);   // #1052: agent needs to target selection-based tools
    QJsonObject toolSetSnapSettings(const QJsonObject &args);
    QJsonObject toolGetSnapSettings(const QJsonObject &args);
    QJsonObject toolExportPose(const QJsonObject &args);
    QJsonObject toolGroupNodes(const QJsonObject &args);
    QJsonObject toolUngroupNode(const QJsonObject &args);
    QJsonObject toolReparentNode(const QJsonObject &args);
    QJsonObject toolSetPivotMode(const QJsonObject &args);
    QJsonObject toolGetPivotMode(const QJsonObject &args);
    /// Slice G: pack 1-4 grayscale source images into a single RGBA
    /// output texture (e.g. ORM = AO+Roughness+Metallic).
    QJsonObject toolPackTextures(const QJsonObject &args);
    /// Paint v2 Slice I (#552): repack a mesh's PBR textures into an engine
    /// channel layout (delegates to CLIPipeline::cmdPaintBake's core).
    QJsonObject toolPaintBake(const QJsonObject &args);

    // --- Paint v2 Slice J (#553): live-session paint tools ----------------
    // These drive TexturePaintController in the RUNNING editor (main thread,
    // no BlockingQueuedConnection), unlike paint_bake which is file-in/file-out.
    QJsonObject toolPaintAddLayer(const QJsonObject &args);
    QJsonObject toolPaintImportLayer(const QJsonObject &args);
    QJsonObject toolPaintDeleteLayer(const QJsonObject &args);
    QJsonObject toolPaintReorderLayer(const QJsonObject &args);
    QJsonObject toolPaintMergeDown(const QJsonObject &args);
    QJsonObject toolPaintFlatten(const QJsonObject &args);
    QJsonObject toolPaintSetActiveLayer(const QJsonObject &args);
    QJsonObject toolPaintSetActiveChannel(const QJsonObject &args);
    QJsonObject toolPaintSetBrushPreset(const QJsonObject &args);
    QJsonObject toolPaintSetColor(const QJsonObject &args);
    QJsonObject toolPaintSetGradient(const QJsonObject &args);
    QJsonObject toolPaintApplyStencil(const QJsonObject &args);
    QJsonObject toolPaintListLayers(const QJsonObject &args);
    /// Enter/leave texture-paint mode, so the 12 session tools above are
    /// reachable without a human clicking the GUI first.
    QJsonObject toolPaintSetEnabled(const QJsonObject &args);
    /// Slice H: generate a tangent-space normal map from a height/bump
    /// source via Sobel filter.
    QJsonObject toolGenerateNormalMap(const QJsonObject &args);
    /// Phase 6 slice E: pack N input textures into a single atlas image
    /// + JSON manifest of per-tile UV remaps. Shelf bin-pack, deterministic.
    QJsonObject toolPackAtlas(const QJsonObject &args);
    /// Phase 6 slice E2: consume a packed-atlas manifest — rewrite each
    /// submesh's UV0 into the matching tile's sub-rect and rebind the
    /// diffuse TUS to the atlas texture. Counterpart to pack_atlas.
    QJsonObject toolApplyAtlas(const QJsonObject &args);
    /// Phase 6 slice G: batch optimize pipeline. Runs the slice A–E
    /// optimizations end-to-end on a single asset and writes the result.
    /// Per-stage applied/summary report on success.
    QJsonObject toolOptimizeMesh(const QJsonObject &args);
    // Weld co-located duplicate vertices + unify seam skin weights on a live
    // scene entity (undoable via WeldVerticesCommand). Fix for "triangles
    // separate when animating" on generated/baked meshes.
    QJsonObject toolWeldVertices(const QJsonObject &args);
    /// #724: 8-direction isometric animated sprite grid export (file-in / file-out).
    QJsonObject toolGenerateIsometricSprites(const QJsonObject &args);
    /// Phase VAT slice 4: bake a skeletal animation to a Vertex
    /// Animation Texture + JSON sidecar. Args mirror the
    /// `qtmesh vat` CLI subcommand: file, anim, fps, encoding,
    /// target, normals, output_dir, basename.
    QJsonObject toolBakeVat(const QJsonObject &args);
    QJsonObject toolBakeBoneTexture(const QJsonObject &args);
    QJsonObject toolRetargetAnimation(const QJsonObject &args);   // #523

    /// Morph A6: list named morph targets / blend shapes on a mesh
    /// file. Args: `file` (path). Heavy — does a full mesh import.
    QJsonObject toolListMorphTargets(const QJsonObject &args);

    /// Morph A6: set a morph-target weight on the first selected
    /// entity in the editor. Args: `name`, `weight` (0..1).
    /// Light — pure state poke on a live entity.
    QJsonObject toolSetMorphWeight(const QJsonObject &args);

    /// Vertex-anim B3 (#519): import an Alembic (.abc) vertex cache into the
    /// live scene as a VAT_POSE-animated mesh. Args: `file` (path). Heavy —
    /// decodes the cache + builds an entity. Needs a build with ENABLE_ALEMBIC.
    QJsonObject toolImportAlembic(const QJsonObject &args);
    QJsonObject toolCaptureFaceFromVideo(const QJsonObject &args);
    QJsonObject toolCaptureBodyFromVideo(const QJsonObject &args);
    QJsonObject toolListCaptureDevices(const QJsonObject &args);
    QJsonObject toolStartLiveCapture(const QJsonObject &args);
    QJsonObject toolStopLiveCapture(const QJsonObject &args);
    QJsonObject toolSetCaptureChannels(const QJsonObject &args);

    /// Vertex-anim B3 (#519): enable + play a vertex-animation clip on an
    /// entity. Args: `entity`, `animation`. Light — state poke on a live entity.
    QJsonObject toolPlayVertexAnimation(const QJsonObject &args);

    /// Node-anim C6: list node-animation clips on the live scene.
    /// No args. Light — pure read.
    QJsonObject toolListNodeAnimations(const QJsonObject &args);

    /// Node-anim C6: create a new named clip on the live scene.
    /// Args: `name`, `length` (seconds). Light.
    QJsonObject toolAddNodeAnimationClip(const QJsonObject &args);

    /// Node-anim C6: write a transform keyframe on a clip+node.
    /// Args: `clip`, `node`, `time` (seconds), `translate` ([x,y,z]),
    /// `rotation` ([w,x,y,z] quaternion), `scale` ([x,y,z]). Light.
    QJsonObject toolSetNodeKeyframe(const QJsonObject &args);

    // ── Node-anim: playback + editing parity (all-anim-via-MCP) ──────
    /// Enable/disable a node clip's playback (its own Play toggle).
    /// Args: `clip`, `enabled` (bool). Light.
    QJsonObject toolSetNodeAnimationPlaying(const QJsonObject &args);
    /// Delete a node clip. Args: `clip`. Light.
    QJsonObject toolDeleteNodeAnimationClip(const QJsonObject &args);
    /// Re-time a keyframe. Args: `clip`, `node`, `old_time`, `new_time`. Light.
    QJsonObject toolMoveNodeKeyframe(const QJsonObject &args);
    /// Delete the keyframe nearest `time`. Args: `clip`, `node`, `time`. Light.
    QJsonObject toolDeleteNodeKeyframe(const QJsonObject &args);
    /// Inspect a clip: animated node names, per-node key times, length,
    /// enabled. Args: `clip`. Light.
    QJsonObject toolGetNodeAnimation(const QJsonObject &args);

    // ── Global playback controls (AnimationControlController) ─────────
    /// Set global playback speed multiplier. Args: `speed` (>0). Light.
    QJsonObject toolSetPlaybackSpeed(const QJsonObject &args);
    /// Set/clear the loop region. Args: `start`, `end` (seconds),
    /// `active` (bool). Light.
    QJsonObject toolSetLoopRegion(const QJsonObject &args);
    /// Read playback state: speed, loop region, playing, time, length,
    /// selected entity/animation/bone. No args. Light.
    QJsonObject toolGetPlaybackState(const QJsonObject &args);
    /// Select the active entity+animation for keyframe editing.
    /// Args: `entity`, `animation`. Light.
    QJsonObject toolSelectAnimation(const QJsonObject &args);
    /// Select the active bone for keyframe editing. Args: `bone`. Light.
    QJsonObject toolSelectBone(const QJsonObject &args);

    // ── Morph weight keyframing over time (MorphAnimationManager) ─────
    /// Key a morph target's weight at a time on the shared MorphAnim
    /// clip. Args: `target`, `time`, `weight`. Light.
    QJsonObject toolSetMorphWeightKeyframe(const QJsonObject &args);
    /// Remove a morph weight keyframe. Args: `target`, `time`. Light.
    QJsonObject toolClearMorphWeightKeyframe(const QJsonObject &args);

    // ── Skeletal keyframe editing + navigation (AnimationControlController) ──
    /// Write one channel value into a bone's keyframe at a time.
    /// Args: `bone`, `channel` (tx/ty/tz/rw/rx/ry/rz/sx/sy/sz),
    /// `time`, `value`. Light, undoable.
    QJsonObject toolSetKeyframeValue(const QJsonObject &args);
    /// Re-time a bone keyframe. Args: `bone`, `old_time`, `new_time`. Light.
    QJsonObject toolMoveBoneKeyframe(const QJsonObject &args);
    /// Move the playhead to the next/prev keyframe. Args: `direction`
    /// ("next"|"prev"). Light.
    QJsonObject toolStepKeyframe(const QJsonObject &args);
    /// Read a bone channel's value at every keyframe. Args: `bone`,
    /// `channel`. Light — pure read.
    QJsonObject toolGetChannelValues(const QJsonObject &args);

    /// Pose-lib D-MCP: list saved pose names on the first selected
    /// entity. Light read; returns `{ count, poses: [name…] }`.
    QJsonObject toolListPoses(const QJsonObject &args);
    // #524 procedural animation generators
    QJsonObject toolListGenerators(const QJsonObject &args);
    QJsonObject toolAddGenerator(const QJsonObject &args);
    QJsonObject toolSetGenerator(const QJsonObject &args);
    QJsonObject toolBakeGenerator(const QJsonObject &args);
    QJsonObject toolRemoveGenerator(const QJsonObject &args);
    QJsonObject toolListConstraints(const QJsonObject &args);
    QJsonObject toolGetDnaCorrectives(const QJsonObject &args);
    QJsonObject toolSetDnaCorrectives(const QJsonObject &args);
    QJsonObject toolAddConstraint(const QJsonObject &args);
    QJsonObject toolCreateIkChain(const QJsonObject &args);
    QJsonObject toolSetConstraint(const QJsonObject &args);
    QJsonObject toolMoveConstraint(const QJsonObject &args);
    QJsonObject toolRemoveConstraint(const QJsonObject &args);
    QJsonObject toolBakeConstraints(const QJsonObject &args);
    QJsonObject toolGetMotionGraph(const QJsonObject &args);
    QJsonObject toolSetMotionGraph(const QJsonObject &args);
    QJsonObject toolPlayMotionGraph(const QJsonObject &args);
    QJsonObject toolStopMotionGraph(const QJsonObject &args);
    QJsonObject toolSetMotionGraphParam(const QJsonObject &args);

    /// Pose-lib D-MCP: capture current bone-TRS on the first
    /// selected entity under `name`. Overwrites in place if the
    /// name already exists. Args: `name`.
    QJsonObject toolSavePose(const QJsonObject &args);

    /// Pose-lib D-MCP: snap the first selected entity to a saved
    /// pose. Args: `name`. Returns error when no such pose.
    QJsonObject toolApplyPose(const QJsonObject &args);

    /// Pose-lib D-MCP: drop a saved pose by name. Args: `name`.
    QJsonObject toolDeletePose(const QJsonObject &args);

    /// Pose-lib D-MCP: mirror a saved pose across the YZ plane
    /// using the _l/_r/.L/.R/Left/Right bone-name heuristic.
    /// Args: `src` (existing pose), `dst` (output pose name).
    QJsonObject toolMirrorPose(const QJsonObject &args);

    /// Pose-lib D2: blend two saved poses into a third.
    /// Args: `a`, `b` (existing poses), `weight` (0=a … 1=b,
    /// clamped), `dst` (output pose name).
    QJsonObject toolBlendPoses(const QJsonObject &args);
    /// Skel slice E (#559): which bones the naming conventions pair up, so a
    /// caller can verify a rig before relying on any mirror op. Light read.
    QJsonObject toolBonePairingReport(const QJsonObject &args);
    /// Select the counterpart of the selected bone (`Hand_l` → `Hand_r`).
    QJsonObject toolMirrorBoneSelection(const QJsonObject &args);
    /// Mirror skin weights across a plane, swapping left/right BONE pairs.
    /// Args: `plane` ("x"/"y"/"z", default x), `position_only` (bool).
    QJsonObject toolMirrorSkinWeights(const QJsonObject &args);

    // Skel slice J (#564): rig-editing tools, implemented in MCPServerRig.cpp
    // over the shared RigOps core (the same one `qtmesh rig` uses).
    QJsonObject toolRigOp(const QString &op, const QJsonObject &args);
    QJsonObject toolListBones(const QJsonObject &args);
    QJsonObject toolAddBone(const QJsonObject &args);
    QJsonObject toolRemoveBone(const QJsonObject &args);
    QJsonObject toolRenameBone(const QJsonObject &args);
    QJsonObject toolDuplicateBone(const QJsonObject &args);
    QJsonObject toolReparentBone(const QJsonObject &args);
    QJsonObject toolAttachBoneToEntity(const QJsonObject &args);
    QJsonObject toolCaptureRestPose(const QJsonObject &args);
    QJsonObject toolResetRestPose(const QJsonObject &args);
    QJsonObject toolSnapBonesToPose(const QJsonObject &args);
    QJsonObject toolNormalizeWeights(const QJsonObject &args);
    QJsonObject toolSmoothWeights(const QJsonObject &args);
    QJsonObject toolLimitWeights(const QJsonObject &args);
    QJsonObject toolPaintSkinWeight(const QJsonObject &args);
    QJsonObject toolSetBoneDisplay(const QJsonObject &args);
    QJsonObject toolAddBoneGroup(const QJsonObject &args);
    QJsonObject toolSetBoneLayer(const QJsonObject &args);
    void appendRigToolDefs(QJsonArray &tools);

    // SceneOps (#623): submesh / entity hierarchy tools (MCPServerSceneOps.cpp).
    QJsonObject toolListSubmeshes(const QJsonObject &args);
    QJsonObject toolSetSubmeshVisible(const QJsonObject &args);
    QJsonObject toolMoveSubmesh(const QJsonObject &args);
    QJsonObject toolJoinSubmeshes(const QJsonObject &args);
    // DCC parity (#821): MCPServerDcc.cpp
    QJsonObject toolBooleanMeshes(const QJsonObject &args);
    QJsonObject toolBakeMaps(const QJsonObject &args);
    QJsonObject toolEditMeshOp(const QJsonObject &args);
    QJsonObject toolSimulatePhysics(const QJsonObject &args);
    QJsonObject toolCreateLathe(const QJsonObject &args);
    QJsonObject toolCreateSweep(const QJsonObject &args);
    QJsonObject toolScatterInstances(const QJsonObject &args);
    QJsonObject toolCreateCamera(const QJsonObject &args);
    QJsonObject toolCreateText(const QJsonObject &args);
    QJsonObject toolCreateCurve(const QJsonObject &args);
    QJsonObject toolSetCurvePoints(const QJsonObject &args);
    QJsonObject toolListCurves(const QJsonObject &args);
    QJsonObject toolEditModeSet(const QJsonObject &args);
    QJsonObject toolSculptSetBrush(const QJsonObject &args);
    QJsonObject toolSculptStroke(const QJsonObject &args);
    QJsonObject toolLookThroughCamera(const QJsonObject &args);
    QJsonObject toolListCameras(const QJsonObject &args);
    QJsonObject toolRenderCameraSequence(const QJsonObject &args);
    void appendDccToolDefs(QJsonArray &tools);
    QJsonObject toolSplitSubmesh(const QJsonObject &args);
    QJsonObject toolRemoveSubmesh(const QJsonObject &args);
    QJsonObject toolMoveEntity(const QJsonObject &args);
    QJsonObject toolUndoRedo(const QJsonObject &args, bool redo);
    QJsonObject toolUndo(const QJsonObject &args) { return toolUndoRedo(args, false); }
    QJsonObject toolRedo(const QJsonObject &args) { return toolUndoRedo(args, true); }
    void appendSceneOpsToolDefs(QJsonArray &tools);

    // AI agent harness v3 (epic #1000): verification, visual QA, batch factory (MCPServerAgent.cpp).
    QJsonObject toolVerifyAsset(const QJsonObject &args);
    QJsonObject toolInspectImage(const QJsonObject &args);
    QJsonObject toolGenerateReferenceImage(const QJsonObject &args);
    QJsonObject toolAgentStatus(const QJsonObject &args);
    QJsonObject toolBatchAssets(const QJsonObject &args);
    void appendAgentToolDefs(QJsonArray &tools);

    // VertexPaint (#631): shading modes, flat-aware fills, palettes, AO / dirt bakes (MCPServerVertexPaint.cpp).
    QJsonObject toolSetFaceShadingMode(const QJsonObject &args);
    QJsonObject toolGetFaceShadingSummary(const QJsonObject &args);
    QJsonObject toolFillVertexColor(const QJsonObject &args);
    QJsonObject toolExtractPalette(const QJsonObject &args);
    QJsonObject toolQuantizeToPalette(const QJsonObject &args);
    QJsonObject toolBakeAoToVertex(const QJsonObject &args);
    QJsonObject toolBakeDirtToVertex(const QJsonObject &args);
    QJsonObject toolResetVertexAlpha(const QJsonObject &args);
    QJsonObject toolEyedropperSample(const QJsonObject &args);
    QJsonObject toolSetVertexPaintBrush(const QJsonObject &args);
    void appendVertexPaintToolDefs(QJsonArray &tools);
public:
    static QJsonObject makeErrorResultPublic(const QString &message);
    static QJsonObject makeSuccessResultPublic(const QString &message);
private:

    /// Pose-lib D-Project: write the first-selected entity's pose
    /// library to a `.poselib` sidecar JSON file. Args: `path`.
    QJsonObject toolSavePoseLibrary(const QJsonObject &args);

    /// Pose-lib D-Project: load a `.poselib` sidecar into the
    /// first-selected entity's library, replacing whatever was
    /// in memory. Args: `path`.
    QJsonObject toolLoadPoseLibrary(const QJsonObject &args);

    /// Pose-lib D5: apply a saved pose only to a subset of bones.
    /// Args: `name` (pose), `bones` (JSON array of bone-name
    /// strings). Use case: facial expression without disturbing
    /// the body pose.
    QJsonObject toolApplyPoseMasked(const QJsonObject &args);

    /// Epic #684 slice H: QtMesh Cloud account + upload tools.
    QJsonObject toolCloudStatus(const QJsonObject &args);
    QJsonObject toolCloudLimits(const QJsonObject &args);
    QJsonObject toolCloudLogin(const QJsonObject &args);
    QJsonObject toolCloudLogout(const QJsonObject &args);
    QJsonObject toolCloudListProjects(const QJsonObject &args);
    QJsonObject toolCloudDeleteProject(const QJsonObject &args);
    QJsonObject toolCloudUpload(const QJsonObject &args);

    // PS1 runtime ripper (#412) — headless drive-and-verify surface. Guarded
    // by ENABLE_PS1_RIP; each returns a structured error when the build lacks
    // the feature. All run on the MCP main thread (QSocketNotifier) and block
    // on a local QEventLoop while the worker boots/captures.
    QJsonObject toolPs1RipStart(const QJsonObject &args);
    QJsonObject toolPs1RipStop(const QJsonObject &args);
    QJsonObject toolPs1RipStatus(const QJsonObject &args);
    QJsonObject toolPs1RipRunFrames(const QJsonObject &args);
    QJsonObject toolPs1RipCapture(const QJsonObject &args);
    QJsonObject toolPs1RipStats(const QJsonObject &args);
    QJsonObject toolPs1RipClear(const QJsonObject &args);

    // Animation
    struct NodeAnimation {
        Ogre::SceneNode* node;
        float yawSpeed;   // degrees per second
        float pitchSpeed;
        float rollSpeed;
    };
    QMap<QString, NodeAnimation> m_animations;
    QTimer *m_animationTimer = nullptr;
    void onAnimationTick();

    // Skeleton entity resolution helper (shared by toggle_skeleton_debug / toggle_bone_weights)
    struct SkeletonEntityResult {
        Ogre::Entity* entity = nullptr;
        class AnimationOverlays* animWidget = nullptr;
        QJsonObject error; // populated if validation failed
    };
    SkeletonEntityResult resolveSkeletonEntity(const QString &entityName);

    // Helper methods
    static QJsonObject makeErrorResult(const QString &message);
    static QJsonObject makeSuccessResult(const QString &message);

    /**
     * @brief Run an Ogre call and translate exceptions into MCP errors.
     *
     * 33+ tool handlers wrap their work in the same try/catch shape:
     *
     *     try { ... }
     *     catch (Ogre::Exception& e) {
     *         return makeErrorResult(QString("Ogre error: %1")...);
     *     }
     *
     * Sonar flagged the bulk of those repeats as duplication. The
     * helper keeps the same surface (return a QJsonObject) so call
     * sites stay one-line conversions: `return runOgreOp([&]{ ... });`
     */
    template <typename Body>
    static QJsonObject runOgreOp(Body&& body)
    {
        try {
            return body();
        } catch (const Ogre::Exception& e) {
            return makeErrorResult(QStringLiteral("Ogre error: %1")
                .arg(QString::fromStdString(e.getFullDescription())));
        } catch (const std::runtime_error& e) {
            return makeErrorResult(QStringLiteral("Error: %1").arg(e.what()));
        }
    }
    static const QMap<QString, ToolHandler>& toolHandlers();
    static bool isHeavyTool(const QString &name);
    bool ensureOgreInitialized();
    QJsonObject buildToolDefinition(const QString &name, const QString &description,
                                     const QJsonObject &inputSchema);

    bool m_ogreInitialized = false;
    bool m_ogreInitFailed = false;

    // HTTP server
    void handleHttpRequest(QTcpSocket *socket);
    QTcpServer *m_httpServer = nullptr;
    int m_httpPort = 8080;
    QString m_httpToken;
    bool m_httpTokenExplicit = false;
    QHostAddress m_httpBindAddress = QHostAddress::LocalHost;
    bool m_httpBindExplicit = false;
    QMap<QTcpSocket*, QByteArray> m_httpBuffers;

    // Member variables
    QObject *m_mainWindow = nullptr;
    QSocketNotifier *m_stdinNotifier = nullptr;
    int m_stdinFd = -1;
    int m_stdoutFd = -1;
    bool m_running = false;
    bool m_initialized = false;
    bool m_httpBusy = false;  // Guard against re-entrant tool execution
    QByteArray m_buffer;

    // MCP Protocol version
    static constexpr const char* MCP_VERSION = "2024-11-05";
    static constexpr const char* SERVER_NAME = "QtMeshEditor";
    // 1.4.0 — added simplify_animation / analyze_animation tools
    // 1.5.0 — added bake_animation_fps tool
    // 1.6.0 — added list_material_presets / apply_material_preset (incl. PBR templates)
    static constexpr const char* SERVER_VERSION = "1.11.0";
};

#endif // MCPSERVER_H
