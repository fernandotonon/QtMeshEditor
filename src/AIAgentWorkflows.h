#ifndef AIAGENTWORKFLOWS_H
#define AIAGENTWORKFLOWS_H

// Workflow recipes + benchmark suite for the AI agent (#1007, epic #1000).
//
// A recipe is a short, tool-named playbook injected into the planner prompt
// when the request matches a known multi-step shape ("create a game character
// from this idea, rig it, animate it ..."). It makes a small model follow the
// proven order (reference → 3D → validate → simplify → rig → skin → animate →
// verify → report) instead of improvising, and adapts to what is available
// (visual checks are skipped without a vision model).
//
// The benchmark is a table of task cases plus the metrics recorded per run;
// reports are JSON so two orchestrator models can be compared. Pure data
// (Qt only): the runner that drives a live AIAgentManager lives in the
// manager's `agent-bench` surface.

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace AIAgentWorkflows {

enum class Kind { None, Character, Prop };

/// Which recipe (if any) fits the request.
Kind detect(const QString& goal);
/// Planner-prompt text for `kind`; empty for None. `visionAvailable` controls
/// whether the visual-QA steps are included or marked as skipped.
QString recipe(Kind kind, bool visionAvailable);
QString hintFor(const QString& goal, bool visionAvailable);
/// Tools the recipe names — pinned into the planner's tool list so a pruned shortlist cannot hide one.
QStringList recipeTools(Kind kind, bool visionAvailable);

// ---------------------------------------------------------------- benchmark

struct Case {
    QString     id;
    QString     category;            ///< scene_edit, material, files, image_gen, image_to_3d, repair, rig, animation, workflow, failure, visual
    QString     prompt;
    QStringList expectTools;         ///< every one must appear among the executed tools
    QStringList expectCapabilities;  ///< routing: each must be in the routed set
    bool        needsVision = false;
    bool        expectFailure = false;   ///< intentional missing resource: pass = fails cleanly with an explanation
    /// Scene the case needs before it starts: "" = empty scene, "primitives" =
    /// a Sphere/Cube/Plane, "mesh" = real asset files (cases are reported as
    /// skipped where the runner cannot provide it).
    QString     fixture;
    int         minSteps = 1;
};

const QVector<Case>& cases();
QStringList categories();

struct Metrics {
    QString caseId;
    QString category;
    QString finalState;                  ///< completed | failed | cancelled | timeout | skipped
    bool    completed = false;
    bool    success = false;             ///< completed (or cleanly failed for expectFailure) AND expectations met
    int     steps = 0;
    int     invalidCalls = 0;
    int     retries = 0;
    int     replans = 0;
    qint64  wallMs = 0;
    qint64  modelSwapMs = 0;
    QString verification;                ///< worst verifier verdict seen ("" = none ran)
    bool    humanIntervention = false;   ///< a confirmation prompt was needed
    bool    visualSkipped = false;       ///< needed a VLM and there was none
    QStringList executedTools;
    QJsonObject toJson() const;
    static Metrics fromJson(const QJsonObject& o);
};

/// Decide `success` for a finished run: `completed` is the agent's own state.
bool evaluate(const Case& c, bool completed, const QStringList& executedTools, bool* visualSkipped = nullptr, bool visionAvailable = true);

struct Report {
    QString model;
    QString timestamp;
    bool    visionAvailable = false;
    QVector<Metrics> results;
    QJsonObject toJson() const;
    static Report fromJson(const QJsonObject& o);
    QJsonObject summary() const;        ///< aggregate rates / medians
};

/// Side-by-side comparison of two reports as a JSON object and as text.
QJsonObject compare(const Report& a, const Report& b);
QString compareText(const Report& a, const Report& b);

} // namespace AIAgentWorkflows

#endif // AIAGENTWORKFLOWS_H
