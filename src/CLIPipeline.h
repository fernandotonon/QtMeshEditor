#ifndef CLIPIPELINE_H
#define CLIPIPELINE_H

#include <QString>
#include <QStringList>
#include <QJsonObject>
#include <QJsonArray>
#include <Ogre.h>
#include <assimp/postprocess.h>

#include "QuadRemesh/QuadRemeshCore.h"

struct MeshInfo {
    QString file;
    unsigned int vertices = 0;
    unsigned int triangles = 0;
    unsigned int submeshes = 0;
    QStringList materials;
    QStringList textures;
    int upAxis = 1; // 1=Y-up (default/Mixamo), 2=Z-up (Unreal Engine)
    QString skeletonName;
    unsigned short boneCount = 0;
    QStringList bones;
    struct AnimInfo {
        QString name;
        float duration = 0.0f;
    };
    QList<AnimInfo> animations;
    Ogre::Vector3 bbMin = Ogre::Vector3::ZERO;
    Ogre::Vector3 bbMax = Ogre::Vector3::ZERO;

    // Per-submesh ACMR (Average Cache Miss Ratio, 32-entry post-T&L
    // cache, meshoptimizer convention). Useful for downstream tooling
    // to decide whether `qtmesh convert` would benefit from re-export
    // with the optimizer enabled. Empty list when the submesh's index
    // count is zero. Indexed by submesh index. Issue #399.
    struct SubmeshAcmr {
        int    submeshIndex   = 0;
        int    triangleCount  = 0;
        double acmr           = 0.0;
    };
    QList<SubmeshAcmr> submeshAcmr;
};

struct FixOptions {
    bool removeDegenerates = false;
    bool mergeMaterials = false;
    bool weldVertices = false;   // post-import: MeshWeldOps::apply per entity

    bool anySet() const {
        return removeDegenerates || mergeMaterials || weldVertices;
    }

    unsigned int toAssimpFlags() const {
        unsigned int flags = 0;
        if (removeDegenerates) flags |= aiProcess_FindDegenerates;
        if (mergeMaterials)    flags |= aiProcess_RemoveRedundantMaterials;
        return flags;
    }
};

class CLIPipeline {
public:
    CLIPipeline() = delete;

    /// Entry point: parse argv and dispatch to subcommand.
    /// Returns process exit code (0=success, 1=runtime error, 2=usage error).
    static int run(int argc, char* argv[]);

    /// Extract mesh info from a loaded Ogre Entity (pure data, no I/O).
    static MeshInfo extractMeshInfo(const Ogre::Entity* entity, const QString& fileName);

    /// Format MeshInfo as human-readable text.
    static QString formatMeshInfoText(const MeshInfo& info);

    /// Format MeshInfo as JSON string.
    static QString formatMeshInfoJson(const MeshInfo& info);

    static void printUsage();
    static void printVersion();

    /// Write CLI stdout (original fd before Ogre redirect). Used by headless subcommands.
    static void writeOutput(const QString& text);
    /// Write CLI stderr.
    static void writeCliError(const QString& text);

    /// Initialize Ogre in headless mode (hidden render window).
    /// Returns true on success.  Idempotent — safe to call after tryInitOgre().
    static bool initOgreHeadless();

    static int cmdInfo(int argc, char* argv[]);
    static int cmdFix(int argc, char* argv[]);
    static int cmdConvert(int argc, char* argv[]);
    static int cmdAnim(int argc, char* argv[]);
    // #523: retarget clips from one skeleton onto an incompatible one.
    static int cmdAnimRetarget(int argc, char* argv[]);
    static int cmdAnimGenerators(int argc, char* argv[]);
    static int cmdAnimConstraints(int argc, char* argv[]);
    static int cmdAnimGraphInfo(int argc, char* argv[]);
    // #411 text-to-motion (template-clip MVP): prompt → library clip → retarget.
    static int cmdAnimGenerate(const QString& filePath, const QString& prompt,
                               float duration, const QString& outputPath,
                               bool jsonOutput, bool useModel = false,
                               float armSpaceDeg = 0.0f, bool footPin = true,
                               int smoothFps = 12, int variantIndex = -1,
                               bool verticalDescent = true);
    static int cmdValidate(int argc, char* argv[]);
    static int cmdLod(int argc, char* argv[]);
    static int cmdPose(int argc, char* argv[]);
    /// Render a mesh turntable as PNG frame(s) or a horizontal sprite sheet (#294).
    static int cmdTurntable(int argc, char* argv[]);
    /// Render an 8-direction isometric sprite grid (rows = directions, cols = frames) (#724).
    static int cmdIsometric(int argc, char* argv[]);
    static int cmdScan(int argc, char* argv[]);
    static int cmdMaterial(int argc, char* argv[]);
    /// #403: depth-conditioned (ControlNet) mesh-aware texture generation,
    /// headless equivalent of the Material Editor's "Use selected mesh" path.
    /// Loads an SD base model, renders a front-view depth map, drives the
    /// async SDManager worker synchronously, binds the result as diffuse, and
    /// re-exports. No-op error (exit 1) when built without ENABLE_STABLE_DIFFUSION.
    static int cmdMaterialGenerateTexture(const QString& inputPath,
                                          QString outputPath,
                                          const QString& prompt,
                                          const QString& modelName,
                                          QString controlNetPath,
                                          double controlStrength,
                                          int width, int height);
    /// #404: ONNX PBR map synthesis from a diffuse texture. Produces
    /// normal/roughness/height PNGs next to the albedo; if a mesh is given,
    /// binds them into the slice-E canonical slots and re-exports. Exit 1 when
    /// built without ENABLE_ONNX.
    static int cmdMaterialGeneratePbr(const QString& albedoPath,
                                      const QString& meshPath,
                                      QString outputPath,
                                      int tileSize, bool wantNormal,
                                      bool wantRoughness, bool wantHeight);
    /// #405: Real-ESRGAN texture upscaling (2x/4x) via ONNX. Reads --texture,
    /// writes the upscaled PNG to -o (or <stem>_upscaled.png). Exit 1 when
    /// built without ENABLE_ONNX.
    /// #1018: photo -> monocular depth map (Depth-Anything-V2-Small).
    static int cmdMaterialPhotoDepth(const QString& srcPath, QString outputPath,
                                     bool letterbox);
    /// #1017: LaMa texture inpainting. Reads --texture and --mask (white =
    /// inpaint), writes the filled texture to -o (or <stem>_inpainted.png).
    /// Exit 1 when built without ENABLE_ONNX.
    static int cmdMaterialInpaint(const QString& srcPath, const QString& maskPath,
                                  QString outputPath, int maskDilatePx);
    /// Epic #610 / #617: non-destructive material preview render.
    /// `--preview-list-presets` prints the presets; `--preview-apply <id>` and/or
    /// `--preview-toggle "pass:0=off,tus:0.1=off"` apply them to every material of
    /// the model and render ONE PNG to \p outputPath. Nothing is written back to
    /// the model or its materials.
    static int cmdMaterialPreview(const QString& inputPath, const QString& outputPath,
                                  const QString& presetId, const QString& toggleSpec,
                                  bool listOnly, int width, int height);
    static int cmdMaterialUpscale(const QString& srcPath, QString outputPath,
                                  int scale);
    /// #406: LLM-assisted material authoring. Headless equivalent of the
    /// Material Editor's "Generate" prompt — loads a local GGUF model (the
    /// last-used / first available, or --model), drives LLMManager's async
    /// material generation synchronously via QEventLoop, parses the generated
    /// Ogre material script, binds it to every submesh, and re-exports. Exit 1
    /// with a clear message when no model is available (or the build has no
    /// llama.cpp). Sentry breadcrumb ai.assist.describe_material.
    static int cmdMaterialDescribe(const QString& inputPath,
                                   QString outputPath,
                                   const QString& prompt,
                                   const QString& modelName);
    /// #406 shared core (CLI + MCP): drive a loaded LLMManager to generate a
    /// material from `prompt` synchronously, strip markdown fences, parse the
    /// resulting Ogre material script, and bind the parsed material to every
    /// submesh of `entity`. Returns the bound material name on success; sets
    /// `error` and returns empty on failure (no model loaded, generation error,
    /// or unparseable script). Caller owns Ogre init + export. `modelName`
    /// empty = use last-used / first available GGUF.
    static QString llmDescribeMaterialToEntity(Ogre::Entity* entity,
                                               const QString& prompt,
                                               const QString& modelName,
                                               QString& error);
    /// Slice G: pack 1-4 grayscale source images into a single RGBA
    /// output texture. Headless / scriptable equivalent of the GUI
    /// "Pack Channels…" dialog.
    static int cmdPackTextures(int argc, char* argv[]);
    /// Slice H: generate a tangent-space normal map from a height/bump
    /// source via Sobel filter. Headless equivalent of the GUI
    /// "Generate Normal Map…" dialog.
    static int cmdNormalFromHeight(int argc, char* argv[]);
    /// Phase 6 slice E: pack N input texture files into a single atlas
    /// image + JSON manifest of per-tile UV remaps. Pure-data; no Ogre.
    /// Reduces draw-call count by consolidating many small textures into
    /// one binding.
    static int cmdAtlas(int argc, char* argv[]);
    /// Phase 6 slice E2: apply a previously-packed atlas to a mesh.
    /// Reads the manifest JSON, scales+biases UV0 of every submesh whose
    /// diffuse texture matches a tile into the tile's sub-rect, and
    /// rebinds the diffuse TUS to the atlas texture. The output is a
    /// single-binding-friendly mesh.
    static int cmdAtlasApply(int argc, char* argv[]);
    /// Phase 6 slice A: estimate GPU memory & VRAM for a mesh file
    /// (per-submesh + per-texture, optional --json, optional --budget).
    static int cmdMemory(int argc, char* argv[]);
    /// Phase 6 slice B: analyze draw calls and surface merge opportunities
    /// (per-material grouping, optional --json).
    static int cmdAnalyze(int argc, char* argv[]);
    /// Phase 6 slice C: vertex-cache (Forsyth) optimization. With -o, write
    /// the reordered mesh; without -o, analyze only.
    static int cmdVertexCache(int argc, char* argv[]);
    /// Phase 6 slice D: single-pass mesh decimation. Reduce the base mesh
    /// to a target triangle count, vertex budget, or percent reduction.
    static int cmdDecimate(int argc, char* argv[]);
    /// Phase 6 slice G: batch optimize pipeline. Runs the slice A–E
    /// optimizations end-to-end on a single asset: vertex-cache reorder,
    /// optional decimation, optional animation simplify. Emits a
    /// per-stage before/after report (text or --json).
    static int cmdOptimize(int argc, char* argv[]);

    /// Phase 7 paint: bake EditableMesh vertex colors into a UV-space
    /// PNG texture with configurable resolution and seam dilation.
    /// Surfaces VertexColorBaker via the CLI for headless asset pipelines.
    static int cmdBakeVertexColors(int argc, char* argv[]);
    /// Paint v2 Slice I (#552): repack a mesh's existing PBR textures into an
    /// engine channel layout. Headless, so there is no live layer stack —
    /// channels come from the material's bound texture slots.
    static int cmdPaintBake(int argc, char* argv[]);

    /// Paint v2 Slice J (#553): `qtmesh paint` — headless paint queries, the
    /// bake (aliasing paint-bake), and stencil projection with an explicit
    /// camera.
    ///
    /// Layer MUTATION (`--layer add/merge-down/flatten`) is deliberately absent:
    /// paint layers are a live in-memory session and are never persisted to a
    /// mesh file, so a headless `--layer add` would create a layer, write
    /// nothing, and exit — a command that appears to work and does nothing.
    /// `--layer list` IS supported (it reports the live/derived stack) and
    /// baking is how painted pixels reach disk. See docs/PAINT_V2_CLI_MCP.md.
    static int cmdPaint(int argc, char* argv[]);

    /// Shared core behind `qtmesh paint-bake` and MCP `paint_bake`.
    ///
    /// Imports `inputPath`, reads its bound PBR slots, builds the engine layout
    /// and writes the textures (+ .tres / sidecar) into `outputDir`. Kept as one
    /// function so the CLI and MCP surfaces cannot drift apart.
    ///
    /// Returns true on success; on failure `errorOut` explains why and nothing
    /// is written. `writtenOut` receives the absolute paths written.
    static bool paintBakeToDirectory(const QString& inputPath,
                                     const QString& targetId,
                                     const QString& outputDir,
                                     int resolution,
                                     const QString& namePrefix,
                                     bool writeSidecar,
                                     QStringList& writtenOut,
                                     QStringList& inputChannelsOut,
                                     QString& errorOut);

    /// Bake a skeletal animation into a Vertex Animation Texture (VAT)
    /// + JSON sidecar. Surfaces `VATBaker::bake()` over the CLI for
    /// headless asset pipelines. Slice 1: engine-agnostic / RGBA8 /
    /// positions only.
    static int cmdVat(int argc, char* argv[]);
    /// `qtmesh vat <file> --mode bone-texture …` (#1166): bone texture
    /// animation bake (per-frame skinning matrices, see BoneTextureBaker).
    static int cmdVatBoneTexture(int argc, char* argv[]);

    /// xatlas-backed automatic UV unwrap. `qtmesh uv mesh.fbx
    /// --unwrap [--resolution N] [--padding P] [--channel C] -o
    /// out.fbx` writes non-overlapping UVs into the chosen channel
    /// (default 0) and exports. `--info [--json]` reports current
    /// UV channels without mutating. Issue #400.
    static int cmdUv(int argc, char* argv[]);

    /// Slice F (#472): list bundled HDRIs and download optional CC0 packs.
    static int cmdHdri(int argc, char* argv[]);

    /// Quad retopology via triangle pairing. Walks every interior edge
    /// whose two adjacent faces are triangles and scores the merge by
    /// coplanarity + quad shape + aspect ratio; takes the best pairs
    /// greedily. Output is committed via the n-gon binding so quads
    /// round-trip through the FBX / glTF exporter. Issue #401.
    static int cmdRetopo(int argc, char* argv[]);
    // `retopo --algo quadriflow`: remesh `entity`, swap it in, export.
    static int retopoQuadriFlow(Ogre::Entity* entity, QuadRemesh::Options opts, int targetFaces,
                                const QString& outputPath, bool jsonOutput);

    /// Compute skin weights for a mesh + skeleton via inverse-
    /// distance heuristic. Issue #402.
    static int cmdSkin(int argc, char* argv[]);

    /// Native auto-rig: embed a skeleton template (humanoid / biped /
    /// quadruped / generic) into an unrigged mesh, optionally chain
    /// skin weights (--skin), and export. Issue #407.
    static int cmdRig(int argc, char* argv[]);

    /// Face auto-rig (#889): fit the ARKit blendshape template onto a user
    /// face mesh (NRICP + deformation transfer) and attach the 52 ARKit
    /// morph targets, then export. `facerig <file> [-o out] [--max-shapes N]
    /// [--max-residual PCT] [--json]`.
    static int cmdFaceRig(int argc, char* argv[]);

    /// AI mesh part segmentation (#410): predict per-vertex/face part labels
    /// (head/torso/arm/leg) and emit a label map. `segment <file> [--json]
    /// [--no-model] [--up-axis x|y|z]`. Text lists per-part vertex/face counts;
    /// --json emits the full vertex/face → label arrays.
    static int cmdSegment(int argc, char* argv[]);
    /// `qtmesh lattice <file> --apply <lattice.json> -o <out>` / `--info` (LatticeDeformer).
    static int cmdLattice(int argc, char* argv[]);
    static int cmdWrap(int argc, char* argv[]);
    static int cmdVariants(int argc, char* argv[]);
    static int cmdEnhance(int argc, char* argv[]);
    static int cmdSubmesh(int argc, char* argv[]);

    /// AI image-to-3D (epic #764, TripoSR via ONNX): generate a mesh from a
    /// single image. `generate3d <image> [-o out.glb] [--resolution 16..1024]
    /// [--no-color] [--remove-bg] [--quality fp32|int8] [--no-smooth]
    /// [--no-refine] [--no-bake-texture] [--texture-size 64..8192]
    /// [--upscale-texture] [--no-pbr]`. The quality pass (Taubin smoothing +
    /// iso-surface reprojection + xatlas diffuse-texture bake + #404 PBR
    /// normal/roughness synthesis bound into the material, all ON by default)
    /// is opt-out via the --no-* flags; --upscale-texture additionally runs
    /// Real-ESRGAN 2x (#405) on the baked diffuse (model downloads on
    /// demand). Default output = <image>.glb; the baked texture and PBR maps
    /// are written as `*_diffuse/_normal/_roughness.png` sidecars next to
    /// it. Requires an ENABLE_ONNX build + the
    /// TripoSR model (downloads on first use / clear message when not
    /// hosted). There is no non-model fallback (generative feature), so
    /// `--no-model` is rejected.
    static int cmdGenerate3d(int argc, char* argv[]);
    /// Prompt-to-3D: synchronously generate the SOURCE image from text via
    /// stable-diffusion.cpp (FLUX.2-klein-4B preferred, any SD checkpoint via
    /// modelOverride) into outPng. Returns 0 on success (CLI exit code).
    /// refImagePath (optional): FLUX.2 kontext-style EDIT — the prompt
    /// describes a change to that image instead of a scene from scratch.
    static int generateSourceImageFromPrompt(const QString& prompt,
                                             const QString& modelOverride,
                                             const QString& outPng,
                                             const QString& refImagePath = {});

    /// List the morph targets / blend shapes on a mesh file. Slice A1
    /// surfaces a `--list` mode only; subsequent slices add `--set`,
    /// `--add`, `--delete` once the in-memory authoring path lands.
    static int cmdMorph(int argc, char* argv[]);

    /// Inspect node-animation clips on a scene file. Slice C-CLI
    /// initial surface: `--list [--json]` lists clips that have at
    /// least one NodeAnimationTrack (typically created via
    /// in-editor authoring or the C6 MCP tools and round-tripped
    /// through the scene exporter). Authoring on the CLI side
    /// (`--add-clip`, `--add-keyframe`, `-o out.gltf`) needs the
    /// glTF/FBX exporter round-trip from C5 first.
    static int cmdNodeAnim(int argc, char* argv[]);

    /// Headless PS1 runtime ripper (#431). Sub-actions:
    ///   qtmesh ps1 capture <iso> --bios <bios> [--frames N | --scene Ns]
    ///                            [--script input.json] [--auto-input]
    ///                            [--tracked-only] [--smooth] [--drop-slivers]
    ///                            [--dedupe-strict] [-o out.gltf] [--json]
    ///   qtmesh ps1 dump-vram <iso> --bios <bios> [--frames N] -o vram.png [--json]
    /// Boots the disc through PS1RipManager on its worker thread, pumps the
    /// event loop (the CLI has no exec() loop), drives capture/scene, then
    /// exports the reconstructed scene via MeshImporterExporter. Requires Xvfb
    /// on Linux for the libretro core's GL context. ENABLE_PS1_RIP-guarded —
    /// prints a build-flag message and returns 1 when compiled out.
    static int cmdPs1(int argc, char* argv[]);

    /// Map file extension to MeshImporterExporter format string.
    static QString formatForExtension(const QString& path);
};

#endif // CLIPIPELINE_H
