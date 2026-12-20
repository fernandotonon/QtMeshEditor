#ifndef AIAGENTVERIFIER_H
#define AIAGENTVERIFIER_H

// Typed postcondition checks for the AI agent harness (#1006, epic #1000).
//
// The agent must not trust an LLM (or a tool's cheerful "done") to know
// whether a step produced a usable asset. A *probe* — plain facts the
// application computes exactly (triangle count, UV channels, skin coverage,
// animation list ...) — is evaluated against a *policy* (game-ready budget,
// rig/animation requirements) and yields a typed Result:
//
//   pass | warning | retryable_failure | fatal_failure
//
// plus the capability categories that could repair it ("mesh_optimize" for
// an over-budget mesh) so the planner's replan gets a concrete suggestion.
// Pure data (Qt only, no Ogre): the probe is built by the `verify_asset` MCP
// tool; a VLM verdict maps into the same Result (AIVisualInspection) but is
// never needed for the deterministic checks.

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace AIAgentVerify {

enum class Verdict { Pass = 0, Warning = 1, RetryableFailure = 2, FatalFailure = 3 };

QString verdictName(Verdict v);
Verdict verdictFromName(const QString& name, bool* ok = nullptr);
inline Verdict worst(Verdict a, Verdict b) { return static_cast<int>(a) >= static_cast<int>(b) ? a : b; }

struct Policy {
    int    maxTriangles = 0;            ///< 0 = no budget
    int    maxInfluences = 4;           ///< per-vertex skin influences
    double minSkinCoverage = 0.98;      ///< fraction of vertices with a weight
    double maxDegenerateFraction = 0.01;
    bool   requireUv = false;
    bool   requireMaterial = false;
    bool   requireSkeleton = false;
    bool   requireSkin = false;
    int    minAnimations = 0;
    QStringList requireAnimations;      ///< names that must exist

    QJsonObject toJson() const;
    static Policy fromJson(const QJsonObject& o);
    /// Budget words in the user's request: "low-poly", "game-ready",
    /// "under 20k triangles", "max 5000 tris" ...
    static Policy fromGoal(const QString& goal);
};

struct Check {
    QString     id;          ///< "triangle_budget"
    QString     category;    ///< geometry | material | rigging | animation | visual
    Verdict     verdict = Verdict::Pass;
    QString     message;
    QStringList suggest;     ///< capability ids that could repair it
    QJsonObject toJson() const;
};

struct Result {
    Verdict         verdict = Verdict::Pass;
    QVector<Check>  checks;
    QStringList     suggestedCapabilities;
    QJsonObject     facts;

    void add(const Check& c);
    bool ok() const { return verdict == Verdict::Pass || verdict == Verdict::Warning; }
    QStringList warnings() const;       ///< messages of Warning checks
    QStringList failures() const;       ///< messages of (Retryable|Fatal) checks
    QJsonObject toJson() const;
    /// One compact line for the replan prompt / transcript.
    QString toPromptLine() const;
    static Result fromJson(const QJsonObject& o);
};

/// Which check categories a tool's output must satisfy ("postconditions").
QStringList categoriesForTool(const QString& tool);
/// The policy a tool step implies on top of the task policy (auto_rig must
/// leave a skeleton, generate_motion at least one clip ...).
Policy effectivePolicy(const QString& tool, Policy base);

/// Evaluate `probe` (see verify_asset for the schema) against `policy`,
/// running only `categories` (empty = all).
Result verifyProbe(const QJsonObject& probe, const Policy& policy, const QStringList& categories = {});

} // namespace AIAgentVerify

#endif // AIAGENTVERIFIER_H
