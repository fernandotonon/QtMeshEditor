#ifndef MESH_GEN_CONTROLLER_H
#define MESH_GEN_CONTROLLER_H

#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QVariantMap>

#include "MeshGenPredictor.h"   // MeshGenPredictor::Quality

#include <atomic>

// QML controller for image-to-3D (epic #764): drives MeshGenPredictor on a WORKER
// thread so the UI stays responsive, reports staged progress, and supports cancel.
// Lives in the Object-mode "Mode Tools" panel (qml/PropertiesPanel.qml).
//
// Threading contract (important — Ogre is main-thread-only):
//   * The heavy work — U²-Net background removal + the TripoSR encoder/decoder
//     ONNX inference + marching cubes — is pure data (QImage in, float arrays out)
//     and runs on a worker thread.
//   * Mesh CONSTRUCTION (MeshGenBuilder → Ogre::Mesh/Entity/SceneNode) then runs
//     back on the MAIN thread (marshalled via a queued signal), because it touches
//     the Ogre scene.
// Progress is emitted from the predictor's per-chunk ProgressFn, marshalled to the
// GUI thread; cancel flips a shared atomic the ProgressFn checks.
class MeshGenController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool available READ available NOTIFY meshyConfigChanged)
    Q_PROPERTY(bool localAvailable READ localAvailable CONSTANT)
    Q_PROPERTY(bool meshyConfigured READ meshyConfigured NOTIFY meshyConfigChanged)
    Q_PROPERTY(bool meshyEnvironment READ meshyEnvironment CONSTANT)
    Q_PROPERTY(bool meshyLegacy READ meshyLegacy NOTIFY meshyConfigChanged)
    Q_PROPERTY(bool meshySaved READ meshySaved NOTIFY meshyConfigChanged)
    Q_PROPERTY(bool rodinEnvironment READ rodinEnvironment CONSTANT)
    Q_PROPERTY(bool rodinSaved READ rodinSaved NOTIFY rodinConfigChanged)
    Q_PROPERTY(bool rodinPersonal READ rodinPersonal NOTIFY rodinConfigChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // Strength from which baking onto the shape guide is offered
    // (ShapeGuide::kBakeOnGuideMinStrength; the slider marks it).
    Q_PROPERTY(double bakeOnGuideMinStrength READ bakeOnGuideMinStrength CONSTANT)
    // The currently-selected source image (empty until the user picks one). The
    // panel's "Generate" button binds its enabled state to this being non-empty.
    Q_PROPERTY(QString selectedImagePath READ selectedImagePath NOTIFY selectedImageChanged)
    // The same path as a proper file URL (QUrl::fromLocalFile) for QML Image
    // sources — hand-building "file:///" strings breaks on Windows paths.
    Q_PROPERTY(QString selectedImageUrl READ selectedImageUrl NOTIFY selectedImageChanged)
    // A small preview thumbnail of the selected image as a data:image/png;base64
    // URL the QML Image element can show directly (same idiom as the texture
    // packer previews). Empty when no image is selected.
    Q_PROPERTY(QString previewSource READ previewSource NOTIFY selectedImageChanged)
    // Auto-generated caption of the selected image (SmolVLM), computed on a
    // WORKER thread the moment an image is picked so it's ready by the time the
    // (slow) mesh generation finishes — the AI texture pass reuses it instead
    // of blocking the UI to caption. The panel shows it under the thumbnail.
    // Empty until captioning completes (or if the captioner is unavailable).
    Q_PROPERTY(QString caption READ caption NOTIFY captionChanged)
    Q_PROPERTY(bool captioning READ captioning NOTIFY captionChanged)

public:
    ~MeshGenController() override;
    static MeshGenController* instance();
    static MeshGenController* create(QQmlEngine*, QJSEngine*);
    static void kill();

    bool available() const;
    bool localAvailable() const;
    bool meshyConfigured() const;
    bool meshyEnvironment() const;
    bool meshySaved() const;
    bool meshyLegacy() const;
    Q_INVOKABLE bool migrateMeshyKey();
    Q_INVOKABLE bool saveMeshyKey(const QString& key);
    bool rodinEnvironment() const;
    bool rodinSaved() const;
    bool rodinPersonal() const;
    Q_INVOKABLE bool saveRodinKey(const QString& key);
    /// Cloud providers and their user-selectable options, for the Inspector: [{id, name, options:[{id,label,help,type,
    /// default,choices,min,max,group}]}]. Registry-driven: a newly registered provider shows up with no QML change.
    Q_INVOKABLE QVariantList cloudProviders() const;
    /// Validation message ("" = valid) and cost hint for a provider + chosen options, to show next to the button.
    Q_INVOKABLE QString cloudOptionsError(const QString& providerId, const QVariantMap& options) const;
    Q_INVOKABLE QString cloudCostHint(const QString& providerId, const QVariantMap& options) const;
    static bool confirmRodinUpload(const QString& path, bool personal, const QString& source = {});
    bool busy() const { return m_busy; }
    double bakeOnGuideMinStrength() const;
    QString selectedImagePath() const { return m_selectedImage; }
    QString selectedImageUrl() const;
    QString previewSource() const { return m_previewSource; }
    QString caption() const { return m_caption; }
    bool captioning() const { return m_captioning; }

    // Open a native file dialog to pick a source image; stores it as the selected
    // image and builds the preview thumbnail (does NOT start generation). Returns
    // immediately.
    Q_INVOKABLE void selectImage();

    // Generate from the currently-selected image (selectImage() first). No-op if
    // nothing selected or already busy. Emits progress → (completed | error).
    // `quality` is the encoder tier: 0=fp32 (best), 1=int8 (smallest).
    //
    // `options` are the user-selectable pipeline stages (all optional; defaults
    // in braces): {"smooth": true, "refine": true, "bake_texture": true,
    // "upscale_texture": false, "generate_pbr": true, "texture_size": 1024}.
    // The QML panel exposes them as checkboxes next to "Remove background".
    Q_INVOKABLE void generateSelected(int resolution = 256,
                                      bool removeBackground = true,
                                      int quality = 0,
                                      const QVariantMap& options = {});

    // Open a native file dialog to pick an image and start generation immediately.
    // Convenience one-shot (kept for callers/tests). Returns immediately.
    Q_INVOKABLE void pickImageAndGenerate(int resolution = 256,
                                          bool removeBackground = true,
                                          int quality = 0,
                                          const QVariantMap& options = {});

    // Start generation from an explicit image path on the worker thread. No-op if
    // already busy. Emits progress → (completed | error). Returns immediately.
    Q_INVOKABLE void generate(const QString& imagePath, int resolution = 256,
                              bool removeBackground = true, int quality = 0,
                              const QVariantMap& options = {});

    // Request cancellation of the in-flight run (flips the atomic the predictor's
    // progress callback checks). The run ends with meshGenError("cancelled").
    Q_INVOKABLE void cancel();

    // ── Pre-download support (AI Settings modal) ────────────────────────────
    // Whether the decoder + the given tier's encoder are already on disk.
    // TRELLIS.2 sidecar runtime probe (the backend combo preselects TRELLIS.2
    // and enables its option rows only when this is true) + the install hint
    // shown when it isn't. Invokables (not properties): the runtime can be
    // installed while the app runs, so QML re-queries on section open.
    Q_INVOKABLE bool trellis2Available() const;
    Q_INVOKABLE QString trellis2RuntimeHint() const;

    // ── Game-ready presets (GameReadyPresets.h) ─────────────────────────────
    // The Inspector "Mesh" picker is built from this list so it shows the
    // SAME entries as `qtmesh generate3d --list-game-presets` and the MCP
    // `game_preset` enum. Each entry: {id, label, tris, strict, maxTexture,
    // note}. generateSelected() accepts the chosen id as options["game_preset"]
    // and applies the budget + the platform texture cap itself.
    Q_INVOKABLE QVariantList gameReadyPresets() const;
    Q_INVOKABLE int gameReadyDefaultIndex() const;

    // ── Shape guide (TRELLIS.2 / Pixal3D, ShapeGuide.h) ─────────────────────
    // Preset blockouts: [{id, label, category, hint}]. generateSelected()
    // takes options {"guide": <preset id | "selected" | mesh file>,
    // "guide_strength": 0..1 (0.33), "bake_onto_guide": bool,
    // "guide_reach": 0..1 (0.08)}.
    Q_INVOKABLE QVariantList guidePresets() const;
    // Puts a preset into the scene as an ordinary editable mesh and selects
    // it, so it can be reshaped (Edit Mode) and then used as "selected".
    // Returns the new node's name ("" on failure).
    Q_INVOKABLE QString insertGuidePreset(const QString& id);
    // Name of the selected mesh entity ("" when none) — the "Selected mesh"
    // guide source.
    Q_INVOKABLE QString selectedMeshName() const;
    // File dialog for a guide mesh (.obj/.glb/.fbx/...). "" when cancelled.
    Q_INVOKABLE QString pickGuideFile();

    // ── Prompt-to-3D: generate the source image from a TEXT PROMPT instead
    // of importing one (FLUX.2-klein-4B via stable-diffusion.cpp; falls back
    // to whatever SD checkpoint the user has). generateSourceImage is async —
    // it loads the model if needed, generates a 1024² image, then selects it
    // exactly as selectImage() would (preview + caption + Generate enabled).
    // Progress/result arrive via imageGenStatus.
    Q_INVOKABLE bool imageGenAvailable() const;
    Q_INVOKABLE QString imageGenModelName() const;
    /// When an image is already selected, generateSourceImage EDITS it
    /// (FLUX.2 kontext-style — the prompt describes the change); with no
    /// image it generates from scratch. clearSelectedImage removes the
    /// selection (the preview's 🗑 button) so the next prompt starts fresh.
    Q_INVOKABLE void generateSourceImage(const QString& prompt);
    Q_INVOKABLE void clearSelectedImage();

    /// Copy the selected/generated source image to `destPath` (a plain path
    /// or a file:// URL, as QML's FileDialog hands back). The generated
    /// image otherwise lives only in AppData under a timestamped name and is
    /// effectively disposable — saving it makes prompt-to-image useful on
    /// its own, not just as a step of image-to-3D. Returns false and emits
    /// `error` when there is nothing selected or the copy fails.
    Q_INVOKABLE bool saveSelectedImageAs(const QString& destPath);
    /// Ask for a destination with a native Save dialog and copy the image
    /// there. Returns the saved path, or empty when cancelled/failed. The
    /// panel calls this — the file dialog lives here rather than in QML to
    /// match the project's existing openFileDialog convention.
    Q_INVOKABLE QString saveSelectedImageInteractive();

private:
    /// Native generation resolution for a checkpoint: klein and SDXL train
    /// at 1024², SD 1.x at 512².
    static int imageGenSizeForModel(const QString& model);
    /// file:// → path, and default a missing suffix to .png. Shared so the
    /// path returned by the interactive save is the one actually written.
    static QString normalisedSavePath(const QString& destPath);
public:
    /// A sensible default filename for the save dialog, derived from the
    /// caption/prompt when there is one so saved images are identifiable.
    Q_INVOKABLE QString suggestedImageFileName() const;

    Q_INVOKABLE bool modelsPresent(int quality = 0) const;
    // Download the decoder + the given tier's encoder (blocks on the caller's
    // event loop, driven by ModelDownloader → its progress bar updates in the
    // dialog). No-op if already present. Emits modelDownloadFinished(ok) and sets
    // busy while running. For pre-fetching from the AI Settings modal.
    Q_INVOKABLE void downloadModels(int quality = 0);

signals:
    void meshyConfigChanged();
    void rodinConfigChanged();
    void busyChanged();
    void selectedImageChanged();
    // stage: "prep" | "background" | "encode" | "decode" | "surface" | "build"
    void progress(const QString& stage, int done, int total);
    void statusMessage(const QString& message);
    void completed(QVariantMap result);   // {vertexCount, triangleCount}
    void error(const QString& message);
    void modelDownloadFinished(bool ok);  // pre-download from AI Settings
    void captionChanged();                 // caption / captioning state updated
    void imageGenStatus(const QString& message, bool isError);  // prompt-to-3D
    void imageGenProgress(int step, int total);                 // sampling ticks

private slots:
    // Prompt-to-3D chain (SDManager signal handlers; gated on m_imageGenActive
    // so an unrelated texture generation never hijacks the selection).
    void onImageGenModelLoaded();
    void onImageGenCompleted(const QString& outputPath);
    void onImageGenError(const QString& message);

private:
    explicit MeshGenController(QObject* parent = nullptr);

    // Store `path` as the selected source image: preview thumbnail, breadcrumb,
    // signals, background caption. Shared by selectImage() and the prompt path.
    void applySelectedImage(const QString& path);

    // Kick off SmolVLM captioning of `path` on a detached worker thread; the
    // result is marshalled back to the main thread (setCaptionResult).
    void startCaptioning(const QString& path);
    Q_INVOKABLE void setCaptionResult(const QString& caption, const QString& forPath);

    // Runs on the MAIN thread (queued from the worker) to build + attach the mesh.
    Q_INVOKABLE void buildOnMainThread();

    void setBusy(bool b);
    bool ensureMatteModels(bool wantBest);

    bool m_busy = false;
    bool m_imageGenActive = false;   // prompt-to-3D image generation in flight
    QString m_imageGenPrompt;        // the (suffixed) prompt being generated
    QString m_imageGenFileName;      // expected output file (signal correlation)
    QString m_imageGenRef;           // edit mode: image being edited (else empty)
    bool m_imageGenWired = false;    // SDManager signal wiring done once
    int m_imageGenSize = 1024;       // 1024 for FLUX.2, 512 for SD checkpoints
    std::atomic<bool> m_cancel{false};
    QString m_selectedImage;    // currently-selected source image path
    QString m_previewSource;    // data:image/png;base64 thumbnail of it
    QString m_caption;          // auto-caption of the selected image
    bool    m_captioning = false;
    // Guards against a stale caption landing after the image changed again:
    // startCaptioning stamps the path, setCaptionResult drops mismatches.
    QString m_captionForPath;
    MeshGenPredictor::Quality m_quality = MeshGenPredictor::Quality::Fp32;
    // Parsed pipeline options for the in-flight run (see generateSelected doc).
    bool m_generatePbr = true;          // consumed by buildOnMainThread
    bool m_upscaleTexture = false;      // consumed by the worker (post-predict)
    QString m_upscaleModelPath;         // ensured on the main thread pre-worker
    static MeshGenController* s_instance;

    // Map a QML int (0/1/2) to the encoder tier.
    static MeshGenPredictor::Quality qualityFromInt(int q);

    // Worker→main handoff: the predicted arrays live in a pimpl-ish holder so this
    // header stays free of MeshGenPredictor.
    struct Pending;
    Pending* m_pending = nullptr;
};

#endif // MESH_GEN_CONTROLLER_H
