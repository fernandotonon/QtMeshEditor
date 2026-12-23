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
    // stage: "prep" | "background" | "encode" | "decode" | "surface" | "build"
    void progress(const QString& stage, int done, int total);
    void statusMessage(const QString& message);
    void completed(QVariantMap result);   // {vertexCount, triangleCount}
    void error(const QString& message);
    void modelDownloadFinished(bool ok);  // pre-download from AI Settings

private:
    explicit MeshGenController(QObject* parent = nullptr);

    // Runs on the MAIN thread (queued from the worker) to build + attach the mesh.
    Q_INVOKABLE void buildOnMainThread();

    void setBusy(bool b);
    bool ensureMatteModels(bool wantBest);

    bool m_busy = false;
    std::atomic<bool> m_cancel{false};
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
