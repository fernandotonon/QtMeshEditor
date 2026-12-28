#ifndef MESH_GEN_PREDICTOR_H
#define MESH_GEN_PREDICTOR_H

#include "BackgroundRemover.h"
#include "MeshGenBaker.h"   // ColorSampler (shared colour bake)
#include <QByteArray>
#include <QImage>
#include <QString>
#include <QVariantMap>
#include <cstdint>
#include <functional>
#include <vector>

// TripoSR single-image → 3D mesh generation (epic #764, slice B #766).
// The FIFTH ONNX consumer, after PbrMapSynth (#404), UniRig (#408),
// MotionInbetween (#409) and MeshSegmenter (#410). Ogre-free + unit-testable:
// takes a QImage, runs the two exported TripoSR ONNX graphs, extracts the surface
// with the native marching cubes (src/MarchingCubes.*), and returns raw
// vertex/index (+ optional vertex-color) arrays. Slice C (#767) turns those into
// an Ogre::Mesh; this class does NO Ogre work.
//
// TripoSR (Tripo AI + Stability AI, "TripoSR: Fast 3D Object Reconstruction from
// a Single Image", arXiv 2403.02151 — MIT code AND MIT weights on HF
// `stabilityai/TripoSR`) reconstructs a NeRF-style triplane from one image. MIT
// code+weights is the deciding factor (redistributable via Homebrew/Snap/WinGet/
// Docker) — the same bar UniRig #408 cleared and non-commercial SF3D failed. See
// THIRD_PARTY_AI_MODELS.md and docs/IMAGE_TO_3D_SPIKE_764.md.
//
// **Two ONNX graphs** (exported by scripts/export-triposr-onnx.py; contract fixed
// by the slice-A spike):
//   * encoder.onnx: image [1,3,512,512] (RGB in [0,1], /255 only — NO mean/std)
//     → scene_codes triplane [1,3,40,64,64].
//   * decoder.onnx (per-point): scene_codes + points [1,P,3] (world coords in
//     (-radius,radius), radius=0.87) → density [1,P,1] (post density_act) and
//     color [1,P,3]. The grid is tiled through this in chunks.
// Surface = marching cubes on `density - threshold` at iso 0 (threshold 25.0),
// i.e. MarchingCubes::extract(field = density - threshold, isoLevel = 0) — our MC
// is inside-positive. (TripoSR's own inside-negative MC runs the negated field;
// same surface.)
//
// The whole file is `ENABLE_ONNX`-guarded; without it isAvailable() is false and
// predict() returns a "rebuild with -DENABLE_ONNX" Result. Models live under
// AppData/ai_models/triposr/ and download on first use; the URL is overridable via
// QSettings ai/triposrModelBaseUrl → env QTMESH_TRIPOSR_MODEL_BASE_URL → the hosted
// HF repo, and QTMESH_TRIPOSR_NO_DOWNLOAD forces the offline path.
class MeshGenPredictor {
public:
    // Encoder precision tier. The decoder is tiny and always fp32; only the ~1.7 GB
    // encoder is offered in a smaller quantized variant so users can trade a little
    // quality for a much smaller download (see scripts/export-triposr-onnx.py):
    //   Fp32  — triposr_encoder.onnx        (~1.68 GB, best)
    //   Int8  — triposr_encoder_int8.onnx   (~430 MB, slight quality loss)
    // (fp16 was dropped: TripoSR's attention block has a hardcoded Cast-to-float32
    // that the ONNX fp16 converters can't rewrite cleanly; int8 is smaller anyway.)
    enum class Quality { Fp32, Int8 };

    // Generation backend. TripoSR = the fast single-pass LRM;
    // TripoSG = the 1.5B rectified-flow model (higher-fidelity geometry,
    // slower, geometry-only — see TripoSGPredictor). Both MIT code+weights.
    // Trellis2 = Microsoft TRELLIS.2 (MIT code+weights) via the out-of-process
    // Python sidecar (ai/trellis2/, Linux + NVIDIA GPU) — the highest-quality
    // tier and the DEFAULT whenever its runtime is installed (see
    // Trellis2Predictor + defaultBackend()); mesh cleanup/UVs/PBR baking are
    // done natively by Trellis2Bake, deliberately without NVIDIA
    // nvdiffrast/nvdiffrec (docs/trellis2-dependencies.md).
    // Pixal3D = TencentARC Pixal3D (SIGGRAPH 2026, MIT code+weights), run
    // through the SAME trellis-cli runtime as Trellis2 — it is a fork of
    // TRELLIS.2 that swaps the global DINOv3 cross-attention for view-aligned
    // PROJECTION conditioning (`out = cross_attn(x, global) + proj_linear(proj)`),
    // as an alternative conditioning path. Same samplers and byte-identical
    // decoders; only the four flow models differ, so one model directory serves
    // both families (flow weights take a `pixal3d_` prefix, decoders are shared).
    // TripoSplat = VAST-AI TripoSplat (MIT code+weights): generates 3D
    // Gaussians natively over ONNX; TripoSplatPredictor + SplatToMesh turn
    // them into a closed mesh, and the splat colours are baked into the
    // diffuse texture. Can also write the raw splats as a 3DGS .ply.
    enum class Backend { TripoSR, TripoSG, Trellis2, Pixal3D, TripoSplat, Meshy, Rodin };

    static QString backendName(Backend backend)
    {
        switch (backend) {
        case Backend::Rodin: return QStringLiteral("rodin");
        case Backend::Meshy: return QStringLiteral("meshy");
        case Backend::TripoSplat: return QStringLiteral("triposplat");
        case Backend::Pixal3D: return QStringLiteral("pixal3d");
        case Backend::Trellis2: return QStringLiteral("trellis2");
        case Backend::TripoSG: return QStringLiteral("triposg");
        case Backend::TripoSR: return QStringLiteral("triposr");
        }
        return {};
    }

    // True for the backends served by the trellis-cli runtime. Both share the
    // Trellis2Predictor path, the game-ready pass and the native PBR bake —
    // they differ only in which flow weights are loaded.
    static bool isTrellisRuntime(Backend b)
    { return b == Backend::Trellis2 || b == Backend::Pixal3D; }

    // The backend a surface should preselect when the user didn't choose one:
    // Trellis2 when its runtime is available on this machine, else TripoSR.
    static Backend defaultBackend();

    // Parses a UV layout name ("parts" / "xatlas", case-insensitive) into
    // Options::partUvIslands. Returns false (and leaves *partIslands alone)
    // for anything else. Shared by the CLI --uv-layout and MCP uv_layout.
    static bool parseUvLayout(const QString& name, bool* partIslands);

    struct Options {
        Options();                    // out-of-line (same idiom as UniRig::Options)
        int     sdfResolution = 256;  // marching-cubes grid resolution (128 = fast)
        float   threshold     = 25.0f;// TripoSR density iso threshold
        bool    vertexColor   = true; // run the extra color pass on the vertices
        Quality quality       = Quality::Fp32;  // encoder precision tier
        // Run U²-Net background removal on the input first (TripoSR needs an
        // isolated subject). Uses BackgroundRemover; if the model/ONNX is absent
        // the image is used as-is. Recommended for photos; harmless for
        // already-segmented inputs.
        bool  removeBackground = false;
        // #1016: matting tier used when removeBackground is on. Best =
        // BiRefNet 1024² (MIT, ~930 MB, ~3x crisper edges) is the default for
        // GUI / CLI / MCP generation; Fast = U²-Net 320² is the opt-out
        // (`--matting fast` / uncheck). Best degrades to Fast when its model
        // is not available.
        BackgroundRemover::Quality mattingQuality =
            BackgroundRemover::Quality::Best;
        // Decoder query-point chunk size (points per decoder Run). Bounds memory
        // on the resolution^3 grid; 0 → one shot (only for tiny grids).
        int   chunkPoints   = 262144;

        // ---- Quality pass (post-extraction polish; defaults ON) --------------
        // Taubin λ|μ smoothing removes the marching-cubes stair-stepping
        // without shrinking the model (see MeshRefine). 0 iterations disables.
        bool smoothMesh       = true;
        int  smoothIterations = 6;
        // After smoothing, run one Newton projection step per vertex back onto
        // the network's true iso-surface (field + gradient sampled from the
        // decoder at the smoothed positions) — recovers detail the MC grid
        // quantized away and undoes any residual smoothing drift.
        bool refineSurface = true;
        // Bake a real diffuse TEXTURE via xatlas unwrap + per-texel decoder
        // colour queries (MeshGenBaker) instead of per-vertex colours. Colour
        // sharpness then scales with textureSize, not with vertex density.
        // Requires vertexColor-style colour output on the decoder; falls back
        // to vertex colours (Result::warning set) if the unwrap/bake fails.
        bool bakeTexture = true;
        int  textureSize = 1024;
        // UV layout of the baked texture. true: part-based islands
        // (PartUnwrap — regions by colour, cut to discs, area-preserving
        // flattening), so the texture reads as face / hands / clothes and can
        // be painted on; false: plain xatlas charts (hundreds of near-planar
        // scraps, ~10 % tighter packing). Applies wherever a texture is baked
        // (TRELLIS.2, Pixal3D, TripoSR, TripoSplat, TripoSG's GUI colour
        // bake); no effect when nothing is baked (TripoSG on CLI/MCP is
        // geometry-only). Falls back to xatlas on its own when the unwrap
        // cannot handle a mesh.
        bool partUvIslands = true;
        // #1017: after baking, AI-fill the texels no chart covered (the atlas
        // gutter) with LaMa, so bilinear filtering and MIPs pull continued
        // texture across UV seams instead of the dilation pass's smeared
        // border colour. OFF by default: the model is a ~200 MB first-use
        // download and several CPU-seconds, which a caller should opt into
        // rather than discover. Falls back silently to the dilated bake when
        // the model is unavailable — a seam fill is a refinement, never a
        // reason to fail a generation.
        bool inpaintSeams = false;

        // ---- Final topology clean-up (every backend) --------------------------
        // Drop zero-area / repeated-index / duplicate triangles from the
        // finished mesh (MeshGenCleanup::removeDegenerates). ON by default:
        // nothing it removes is visible geometry.
        bool removeDegenerates = true;
        // Quad topology is NOT part of generation: run Quad Retopology
        // (triangle pairing or the QuadriFlow remesh) on the result — CLI
        // `qtmesh retopo`, MCP `retopologize`, GUI dialog. Both operate on
        // exactly what this pipeline outputs (simplified + baked).

        // ---- Backend selection ------------------------------------------------
        // TripoSG ignores the colour/bake options (geometry-only model) and
        // maps Quality::Int8 onto its int8 DiT tier. flowSteps/guidanceScale
        // only apply to TripoSG.
        Backend backend = Backend::TripoSR;
        int   flowSteps = 25;
        float guidanceScale = 7.0f;

        // ---- TripoSplat-only options (Backend::TripoSplat) -------------------
        // Its own sampler defaults (the TripoSG ones above do not fit it):
        // 20 Euler steps with guidance 3 is the reference setting. Guidance
        // must stay > 1 — without it some seeds come out as fragments.
        int   splatFlowSteps = 20;
        float splatGuidance  = 3.0f;
        int   numGaussians   = 262144;   // 32768..262144
        // When set, the generated Gaussians are also written here as a
        // standard 3DGS .ply (opens in SuperSplat / SparkJS).
        QString splatPlyPath;

        // ---- TRELLIS.2-only options (Backend::Trellis2) -----------------------
        unsigned seed = 42;                 // deterministic generation seed
        QString  trellis2Preset =           // fast | balanced | high
            QStringLiteral("balanced");
        // Game-ready simplification target (Phase 8 presets: Low ~10k /
        // Medium ~25k / High ~50k). 0 = keep the original TRELLIS.2 density.
        int  targetTriangles = 0;
        // targetTriangles is a hard ceiling (platform upload limit) rather
        // than a budget — set by the Roblox game-ready presets
        // (GameReadyPresets.h). Ignored when targetTriangles == 0.
        bool targetTrianglesStrict = false;
        // Platform texture cap in pixels (0 = none) — the Roblox presets set
        // 1024. textureSize is only the bake REQUEST: xatlas treats it as a
        // hint (PackOptions::resolution seeds a texelsPerUnit estimate, so a
        // 64 request measured 140x143), and callers may upscale afterwards.
        // This is enforced on the FINAL images: predict() downscales every
        // map in the Result to fit, and the upscale sites skip a 2x that
        // would exceed it.
        int  maxTextureSize = 0;
        // Bake a tangent-space normal map carrying the full-res source detail
        // (only meaningful when the target was simplified; needs bakeTexture).
        bool bakeNormalMap = true;
        // TRELLIS.2 only. 2 = 2x2 subsamples per baked texel; the extra
        // samples average out the single-point sampling speckle that shows up
        // on small atlases, at ~4x the bake cost.
        int  textureSupersample = 1;
        // TRELLIS.2 only. Texture-volume resolution passed to trellis-cli
        // (--tex-res): 0 keeps the sidecar's own default, 512 or 1024 pick it
        // explicitly. A simple prop does not need the larger volume.
        int  texVolumeRes = 0;
        // Pixal3D only: horizontal FOV of the input image in degrees (0 =
        // trellis-cli's own default of 49.13, Pixal3D's training value), and
        // an opt-out for the NAF guided upsampler.
        float pixal3dFovDeg = 0.0f;
        bool  pixal3dNoNaf  = false;
        // Test hook: drive the sidecar's --mock synthetic generation (no GPU,
        // no TRELLIS.2 models) — used by the plumbing e2e tests.
        bool trellis2Mock = false;
        // Phase 9: where to persist the raw generation (QTM3D interchange) so
        // textures/LODs can be re-baked later without re-running inference.
        // Empty = don't keep. The kept path lands in Result::sourceInterchangePath.
        QString trellis2SourceKeepDir;
        QString trellis2SourceKeepBaseName;
        // Shape guide (TRELLIS.2 / Pixal3D) — see Trellis2Predictor::Options and
        // ShapeGuide.h. Editor-frame mesh; empty = none.
        std::vector<float>    guidePositions;
        std::vector<uint32_t> guideIndices;
        float   guideStrength = 0.33f;
        bool    bakeOntoGuide = false;
        float   guideRayReach = 0.08f;
        bool    guideKeepPlacement = true;
        QString guideEncoderPath;
        // Localized edit (TRELLIS.2, trellis.cpp runtime): the guide mesh is the SOURCE, only this
        // region is regenerated from the image. See Trellis2Predictor::Options::editRegion.
        QString editRegion;
        float   editMargin = 0.0f;
        // TRELLIS.2 / Pixal3D: build the guide with TripoSG from the same image
        // first (ShapeGuide::kTripoSGGuideId; overrides guidePositions/Indices).
        // Needs ENABLE_ONNX and the TripoSG models already on disk (callers run
        // TripoSGPredictor::ensureModelBlocking on a thread with an event loop).
        // Resolution 384, not TripoSG's 256: see ShapeGuide::kTripoSGGuideResolution.
        // The guide is simplified to targetTriangles (or
        // ShapeGuide::kTripoSGGuideDefaultTriangles when that is 0).
        bool    guideFromTripoSG = false;
        int     guideTripoSGResolution = 384;
        /// Cloud providers (Meshy, Rodin): user-selected settings, validated by CloudProvider::resolve (see CloudProvider.h).
        /// Empty = every default, so existing callers behave exactly as before.
        QVariantMap providerOptions;
        std::function<void(const QString&)> rodinTaskCreated;
        QByteArray rodinApiKey;
        std::function<void(const QString&)> meshyTaskCreated;
        QString meshyApiKey;
        QString meshyBaseUrl;
        int meshyPollIntervalMs = 5000;
        int meshyTimeoutMs = 10 * 60 * 1000;
    };

    struct Result {
        bool ok = false;
        QString error;                 // populated when !ok
        QString warning;               // non-fatal (e.g. bake fell back to vertex colours)
        QString guideNote;             // what the shape guide did (empty = no guide)
        int  uvCharts = 0;             // UV islands of the baked atlas (0 = no bake)
        bool partUvIslands = false;    // islands came from PartUnwrap (else plain xatlas)
        std::vector<float>    positions; // Nx3, world space
        std::vector<uint32_t> indices;   // Mx3
        std::vector<float>    colors;    // Nx3 in [0,1], empty if not generated
        // Baked-texture path (Options::bakeTexture): UV0 per vertex + the baked
        // diffuse image. Both empty/null when the bake was disabled or fell back.
        std::vector<float>    uvs;       // Nx2 in [0,1]
        // Optional precomputed smooth shading normals (Nx3). When present,
        // MeshGenBuilder uses them instead of recomputing from the (possibly
        // seam-split) index buffer — the TRELLIS.2 bake provides
        // position-welded ones so chart seams stay smooth.
        std::vector<float>    normals;
        QImage                texture;
        int degeneratesRemoved = 0;
        int vertexCount   = 0;
        int triangleCount = 0;
        bool usedModel    = false;     // true iff the ONNX path ran
        // TripoSR's reconstruction frame lies on its back + faces 90° off, so
        // MeshGenBuilder bakes a fixed -90°X/+90°Y into the vertex data.
        // TripoSG's field is already +Y-up (upstream exports the marching-cubes
        // trimesh as-is), so its dispatch sets this false to skip the bake.
        bool bakeTripoSROrientation = true;

        // PIXAL3D ONLY: it needs a further -90° about X on top of the
        // 180°-Y flip, because the fork reconstructs on its back (the
        // goblin's height landed on Z while Y held only its depth — measured
        // 1.02 / 0.26 / 0.69 on the exported bbox). TRELLIS.2 proper is
        // already placed correctly by the 180° turn alone; rotating it too
        // OVER-rotates every generation, so this stays false for it.
        //   -90°X: (x, y, z) -> (x, z, -y)   (a proper rotation, det +1, so
        //   triangle winding and normals are unaffected).
        bool bakeTrellisUprightX = false;
        // Scale MeshGenBuilder puts on the scene node. Generations come out in
        // a unit-ish box and get x2 to arrive at a workable size; a result
        // already in its own units (a baked shape guide handed back at the
        // guide's size, a blockout put into the scene) must keep 1.
        float nodeScale = 2.0f;

        // ---- TRELLIS.2 extras (empty/null for the other backends) -------------
        // Real baked PBR maps from the sparse attribute volume (Trellis2Bake).
        // When present, MeshGenBuilder binds them into the canonical
        // normal_map/roughness/metallic slots and SKIPS the #404 PbrMapSynth
        // guess-from-albedo chain.
        QImage normalMap;      // tangent-space, OpenGL +Y up
        QImage roughnessMap;   // grayscale
        QImage metallicMap;    // grayscale
        // Phase 9: the preserved full-resolution generation (QTM3D interchange)
        // so textures/LODs can be re-baked later without re-running inference.
        QString sourceInterchangePath;
        // False = MeshGenBuilder must NOT guess normal/roughness maps from
        // the baked diffuse (#404 PbrMapSynth). The guess runs on the UV
        // atlas, and the atlas of a dense marching-cubes mesh is thousands
        // of tiny charts: the model reads every chart border as an edge and
        // draws a ridge there, which renders as dark speckle along every UV
        // seam (measured on TripoSplat goblins at 512^3). Real baked maps
        // (normalMap & co.) are still bound.
        bool synthesizePbrMaps = true;
        // TripoSplat: the .ply written for Options::splatPlyPath (empty if
        // none was requested or the write failed — see warning).
        QString splatPlyPath;
        QByteArray glbData;
        QString meshyTaskId;
        QString rodinTaskId;
    };

    // True only when built with ENABLE_ONNX. (Model presence is checked per call.)
    static bool isAvailable();

    // AppData/ai_models/triposr/ paths for the two graphs. The encoder path
    // depends on the quality tier; the no-arg overloads default to Fp32 for
    // existing callers.
    static QString encoderModelPath(Quality q = Quality::Fp32);
    static QString decoderModelPath();
    static QString modelPath();             // == encoderModelPath(Fp32) (convenience)
    // Bare filename of the encoder for a tier (for download labels / AI Settings).
    static QString encoderFileName(Quality q);

    // True when the decoder AND the given tier's encoder already exist on disk.
    static bool modelsPresent(Quality q = Quality::Fp32);

    // Ensure the decoder + the given tier's encoder exist, downloading whichever
    // is missing on first use (blocks via a local event loop, like
    // UniRigPredictor::ensureModelBlocking). Returns the encoder path when both are
    // present, else empty (offline / disabled / download failed / not-yet-hosted).
    // Honours QTMESH_TRIPOSR_NO_DOWNLOAD + the base-URL override.
    static QString ensureModelBlocking(Quality q = Quality::Fp32);

    // Pipeline stage identifiers for the progress callback — one per
    // user-visible step of predict() (the GUI shows a per-step progress list).
    enum class Stage {
        Encode,   // image encoder run (single blocking call: 0/1 → 1/1)
        Denoise,  // TripoSG rectified-flow Euler loop (per-step)
        Decode,   // res³ grid decode (per-chunk; the long one)
        Refine,   // iso-surface reprojection probes (per-chunk)
        Bake,     // texture bake colour queries (per-chunk, baker-reported)
        Color,    // per-vertex colour fallback pass (per-chunk)
        Remote,   // Cloud task progress (0–100)
    };

    // Progress/cancel callback. Invoked per unit of work with
    // (stage, done, total); return false to CANCEL (predict then returns
    // ok=false, error="cancelled"). May also be invoked with total <= 0 as a
    // pure CANCELLATION CHECK — treat that as "no bar update".
    using ProgressFn = std::function<bool(Stage stage, int done, int total)>;

    // Run TripoSR against the two .onnx files. `image` is the input photo (any
    // format; converted to RGB and resized to the encoder's 512² internally).
    // Returns vertex/index (+ color) arrays in a centred, roughly unit-scale
    // space, or ok=false with a reason (missing/failed model, ONNX-disabled build,
    // empty surface, cancelled). Never throws.
    static Result predict(const QImage& image,
                          const QString& encoderModelPath,
                          const QString& decoderModelPath,
                          const Options& opts = {},
                          const ProgressFn& progress = {});

    // Downscale every image in `r` (diffuse + the TRELLIS PBR maps) so no
    // side exceeds maxSize (0 = no-op), preserving aspect. predict() applies
    // it with Options::maxTextureSize; exposed for the post-predict paths
    // (upscale) and for tests.
    static void capResultTextures(Result& r, int maxSize);
    // Final topology pass applied by predict() to every backend's Result:
    // Options::removeDegenerates (MeshGenCleanup).
    // Exposed so the pure-data tests can drive it without a model.
    static void finalizeTopology(Result& r, const Options& opts);

    // ---- Pure-data helpers (no ONNX / no Ogre — unit-testable) ----------------

    // Build the resolution^3 query-point grid TripoSR expects: points in
    // (-radius, radius) laid out to match the density-grid indexing predict()
    // uses when it calls MarchingCubes (x fastest, matching row-major
    // field[z*n*n + y*n + x]). Returned tightly packed xyz (3 floats/point),
    // count = res^3. Exposed for tests + so slice B's grid fill and the MC layout
    // provably agree.
    static std::vector<float> buildGridPoints(int resolution, float radius);

private:
    // Colour bake + detail normal shared by the colour-field backends
    // (TripoSR, TripoSplat). Returns false only when cancelled.
    static bool bakeTextureAndDetail(Result& out,
                                     const MeshGenBaker::ColorSampler& sampler,
                                     const Options& opts,
                                     const ProgressFn& progress,
                                     int chunkPoints,
                                     bool gameReady,
                                     const std::vector<float>& srcPos,
                                     const std::vector<uint32_t>& srcIdx);
    static Result predictTripoSplat(const QImage& image, const Options& opts,
                                    const ProgressFn& progress);
    // The per-backend implementation; predict() wraps it with the
    // Options::maxTextureSize cap so every backend's images obey it.
    static Result predictImpl(const QImage& image,
                              const QString& encoderModelPath,
                              const QString& decoderModelPath,
                              const Options& opts,
                              const ProgressFn& progress);
};

#endif // MESH_GEN_PREDICTOR_H
