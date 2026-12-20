#ifndef ASSETBATCH_H
#define ASSETBATCH_H

// Batch asset factory (#1008, epic #1000): a folder of source images → a
// validated pack of 3D assets, resumable and reviewable.
//
//   scan folder → classify each image → per-asset pipeline (stages) →
//   run stages (cached by input hash) → verify → auto-accept or needs_review
//   → batch summary
//
// The batch is driven by a DETERMINISTIC stage table (the LLM is not asked to
// re-plan 40 identical pipelines); only uncertain classification may consult a
// VLM through the injected classifier. State lives in a manifest JSON beside
// the outputs, written atomically after every stage, so a crash resumes
// exactly where it stopped and finished stages are never recomputed unless the
// image or the requirements changed. Pure data (Qt only); the stage runner is
// injected (production: MCP tool calls).

#include "AIAgentVerifier.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

namespace AssetBatch {

enum class AssetType { Character, Creature, Prop, Environment, Uncertain };
QString typeName(AssetType t);
AssetType typeFromName(const QString& s);
inline bool isCharacterLike(AssetType t) { return t == AssetType::Character || t == AssetType::Creature; }

struct Requirements {
    int         maxTriangles = 20000;
    bool        rig = true;                       ///< characters/creatures only
    QStringList animations = {"idle", "walk", "run"};
    QString     exportFormat = QStringLiteral("glb");
    bool        visualQa = true;
    QString     skeletonTemplate;                 ///< "" = by type (humanoid / quadruped)
    QJsonObject toJson() const;
    static Requirements fromJson(const QJsonObject& o);
};

/// {type, confidence 0..1} from the relative path alone (folder and file name
/// words). Confidence < 0.6 means "ask the VLM / mark for review".
struct Classification { AssetType type = AssetType::Uncertain; double confidence = 0.0; QString why; };
Classification classifyPath(const QString& relativePath);
/// Same decision from free text (a VLM caption): keywords → type.
Classification classifyText(const QString& text);

/// A stage of the pipeline and the MCP tool call that implements it.
struct StageDef {
    QString id;      ///< generate | validate | simplify | rig | animate_<name> | render | visual_qa | export
    QString tool;
    QString label;
};
QVector<StageDef> pipelineFor(AssetType type, const Requirements& req);

struct StageState {
    QString     id;
    QString     status = QStringLiteral("pending");   ///< pending | completed | failed | skipped
    QString     inputHash;
    QJsonObject artifacts;                            ///< name → path
    QString     message;
    int         attempts = 0;
    QString     runToken;                             ///< changes every time the stage actually runs (downstream cache key)
    QStringList reviewReasons;                        ///< review reasons this stage raised (replayed when the stage is reused)
    QJsonObject toJson() const;
    static StageState fromJson(const QJsonObject& o);
};

struct Asset {
    QString      source;         ///< relative to the source folder
    QString      name;           ///< output stem
    AssetType    type = AssetType::Uncertain;
    double       typeConfidence = 0.0;
    QString      status = QStringLiteral("pending");  ///< pending | running | completed | needs_review | failed
    QString      contentHash;    ///< SHA-1 of the image bytes
    QString      duplicateOf;    ///< source of the first identical image
    Requirements requirements;
    QVector<StageState> stages;
    QJsonObject  artifacts;
    QStringList  warnings;
    QStringList  reviewReasons;
    QJsonObject toJson() const;
    static Asset fromJson(const QJsonObject& o);
    StageState* stage(const QString& id);
    const StageState* stage(const QString& id) const;
};

struct Manifest {
    QString project;
    QString sourceFolder;
    QString outputFolder;
    QVector<Asset> assets;
    QJsonObject toJson() const;
    static Manifest fromJson(const QJsonObject& o);
    static bool load(const QString& path, Manifest* out, QString* error);
    bool save(const QString& path, QString* error) const;   ///< atomic (QSaveFile)
    QJsonObject summary() const;
    Asset* find(const QString& source);
};

QStringList supportedImageExtensions();
/// Image files below `folder` (recursive), sorted by relative path.
QStringList scanImages(const QString& folder);
/// A new manifest for `folder`: scanned, hashed, classified; identical images
/// marked `duplicateOf`. Existing manifest entries are kept by `source`
/// (resume); an entry whose image changed is reset.
Manifest buildManifest(const QString& sourceFolder, const QString& outputFolder, const Requirements& defaults,
                       const Manifest* previous = nullptr);

// ------------------------------------------------------------- execution

struct StageResult {
    bool        ok = false;
    QJsonObject artifacts;
    QStringList warnings;
    QString     message;
    /// Verdict of a verification stage (validate / visual_qa); empty = n/a.
    AIAgentVerify::Result verification;
    bool        hasVerification = false;
    /// Retrying will not help (resource missing): stop retrying this stage.
    bool        fatal = false;
};

class StageRunner {
public:
    virtual ~StageRunner() = default;
    virtual void prepareAsset(const Asset&) {}                       ///< e.g. clear the scene
    /// Resume: bring the scene back to the state a completed stage left it in
    /// (`checkpoint` is the artifact that stage recorded under "checkpoint").
    /// False = it cannot be restored, so the pipeline re-runs from the start.
    virtual bool restoreCheckpoint(const Asset&, const QString& checkpoint) { Q_UNUSED(checkpoint); return true; }
    virtual StageResult run(const Asset& asset, const StageDef& stage, const QString& outputFolder) = 0;
};

struct RunOptions {
    int  maxAttempts = 2;                          ///< per stage
    bool dryRun = false;                           ///< plan only
    std::function<bool()> cancelled;
    std::function<void(const QString& asset, const QString& stage, int done, int total)> progress;
    std::function<void(const Manifest&)> checkpoint;   ///< after every stage (persist the manifest)
};

/// Stage input hash: image bytes + requirements + stage id + upstream outputs.
QString stageInputHash(const Asset& asset, const QString& stageId);
/// True when a stored completed stage can be reused as-is.
bool stageReusable(const Asset& asset, const StageState& st, const QString& inputHash);

/// Run (or resume) every asset. Returns the manifest summary.
QJsonObject run(Manifest& manifest, StageRunner& runner, const RunOptions& opt);

} // namespace AssetBatch

#endif // ASSETBATCH_H
