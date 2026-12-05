#include "AIAgentWorkflows.h"

#include <QDateTime>
#include <QRegularExpression>
#include <algorithm>

namespace AIAgentWorkflows {

Kind detect(const QString& goal)
{
    const QString g = goal.toLower();
    static const QRegularExpression create(R"(\b(create|make|generate|build|produce|turn)\b)");
    static const QRegularExpression character(
        R"(\b(character|ogre|goblin|orc|creature|monster|npc|person|human(oid)?|warrior|knight|hero|robot|animal|dragon|wolf)\b)");
    static const QRegularExpression pipeline(R"(\b(rig|rigged|skin|skinned|animat\w*|idle|walk|run|game[- ]ready|low[- ]poly)\b)");
    static const QRegularExpression prop(R"(\b(prop|object|item|crate|barrel|chair|table|weapon|sword|vehicle|building)\b)");
    if (!create.match(g).hasMatch()) return Kind::None;
    if (character.match(g).hasMatch() && pipeline.match(g).hasMatch()) return Kind::Character;
    if (prop.match(g).hasMatch() && (g.contains("export") || g.contains("game") || g.contains("optimi"))) return Kind::Prop;
    return Kind::None;
}

QString recipe(Kind kind, bool vision)
{
    if (kind == Kind::None) return {};
    int n = 0;
    const auto step = [&n](const QString& text) { return QStringLiteral("%1. %2\n").arg(++n).arg(text); };
    QString out;
    if (kind == Kind::Character) {
        out = QStringLiteral("Workflow guide for a game character (follow this order, one tool per step, only what the user asked for):\n");
        if (vision) {
            out += step(QStringLiteral("generate_reference_image {prompt: \"<subject>, full body, neutral standing pose\"} — a clean reference image."));
            out += step(QStringLiteral("inspect_image {image_path: <that image>, checks: [\"reference_suitability\"], blocking: true} — if it fails, generate the reference again with a corrected prompt.")); 
            out += step(QStringLiteral("generate_mesh_from_image {image_path: <the reference>} — the 3D mesh."));
        } else {
            out += step(QStringLiteral("generate_mesh_from_image {prompt: \"<subject>, full body, neutral standing pose\"} — makes the reference image AND the 3D mesh (no vision model: the reference cannot be inspected; say so in the summary)."));
        }
        out += step(QStringLiteral("verify_asset {} — read the triangle count, UVs and materials; if over the triangle budget: decimate_mesh {target_tris: <budget>} then verify_asset again."));
        out += step(QStringLiteral("auto_rig {template: \"humanoid\", skin: true} (\"generic\" or \"quadruped\" for other creatures), then verify_asset {require_skeleton: true, require_skin: true}."));
        out += step(QStringLiteral("generate_motion {prompt: \"idle\"} (and walk/run when asked), then verify_asset {min_animations: 1}."));
        out += step(QStringLiteral("export_mesh {path: <file>} only when the user named an output."));
        out += vision ? step(QStringLiteral("take_screenshot, then inspect_image {checks: [\"render_defects\"]}; report any problem, do not hide it."))
                      : step(QStringLiteral("take_screenshot (visual QA is skipped without a vision model — say so)."));
        out += step(QStringLiteral("Finish with a summary: what was made, the numbers from verify_asset, any warning or compromise."));
        return out;
    }
    out = QStringLiteral("Workflow guide for a game prop:\n");
    out += step(QStringLiteral("generate_mesh_from_image {prompt or image_path}."));
    out += step(QStringLiteral("verify_asset {}, then decimate_mesh when over budget."));
    out += step(QStringLiteral("auto_uv_unwrap if verify_asset reports no UVs; apply_material for the requested look."));
    out += step(QStringLiteral("export_mesh {path: <file>.glb}."));
    out += step(QStringLiteral("Summary with the verify_asset numbers."));
    return out;
}

QStringList recipeTools(Kind kind, bool vision)
{
    if (kind == Kind::None) return {};
    QStringList t = {"generate_mesh_from_image", "verify_asset", "decimate_mesh", "export_mesh", "take_screenshot"};
    if (kind == Kind::Character) t << "auto_rig" << "compute_skin_weights" << "generate_motion";
    else t << "auto_uv_unwrap" << "apply_material" << "create_material";
    if (vision) t << "generate_reference_image" << "inspect_image";
    return t;
}

QString hintFor(const QString& goal, bool vision) { return recipe(detect(goal), vision); }

// ------------------------------------------------------------------ cases

namespace {
Case mk(const char* id, const char* cat, const char* prompt, QStringList tools, QStringList caps, int minSteps = 1,
        bool vision = false, bool failure = false)
{
    Case c;
    c.id = QLatin1String(id); c.category = QLatin1String(cat); c.prompt = QLatin1String(prompt);
    c.expectTools = tools; c.expectCapabilities = caps; c.minSteps = minSteps;
    c.needsVision = vision; c.expectFailure = failure;
    return c;
}
QVector<Case> buildCases()
{
    QVector<Case> v = {
        mk("scene_cube", "scene_edit", "Create a cube named Box and move it 3 units up.", {"create_primitive", "transform_mesh"}, {"scene"}, 2),
        mk("scene_scale", "scene_edit", "Make the sphere twice as large.", {"transform_mesh"}, {"scene"}, 1),
        mk("scene_delete", "scene_edit", "Delete the plane from the scene.", {"delete_entity"}, {"scene"}, 1),
        mk("scene_info", "scene_edit", "What objects are in the scene?", {"get_scene_info"}, {"scene"}, 0),
        mk("material_red", "material", "Make the cube red.", {"create_material", "apply_material"}, {"materials"}, 2),
        mk("material_preset", "material", "Apply a metal material preset to the selected mesh.", {"apply_material_preset"}, {"materials"}, 1),
        mk("material_describe", "material", "Give the selected mesh a rusty bronze armor material.", {"describe_material"}, {"materials"}, 1),
        mk("files_import", "files", "Load the model /tmp/bench/crate.glb.", {"load_mesh"}, {"scene_io"}, 1),
        mk("files_export", "files", "Export the selected mesh to /tmp/bench/out.glb.", {"export_mesh"}, {"scene_io"}, 1),
        mk("files_discover", "files", "Find the .fbx files in /tmp/bench and load the first one.", {"list_files", "load_mesh"}, {"scene_io"}, 2),
        mk("image_prompt", "image_gen", "Generate a reference image of a cartoon ogre.", {"generate_mesh_from_image"}, {"generation_3d"}, 1),
        mk("img3d_prompt", "image_to_3d", "Create a 3D model of a wooden barrel.", {"generate_mesh_from_image"}, {"generation_3d"}, 1),
        mk("img3d_photo", "image_to_3d", "Turn /tmp/bench/chair.png into a 3D mesh.", {"generate_mesh_from_image"}, {"generation_3d"}, 1),
        mk("repair_weld", "repair", "Weld the duplicate vertices of the selected mesh.", {"weld_vertices"}, {"mesh_optimize"}, 1),
        mk("repair_decimate", "repair", "Reduce the selected mesh to 5000 triangles.", {"decimate_mesh"}, {"mesh_optimize"}, 1),
        mk("repair_validate", "repair", "Check the selected mesh for problems.", {"validate_mesh"}, {"scene"}, 1),
        mk("rig_auto", "rig", "Rig the selected humanoid mesh and skin it.", {"auto_rig"}, {"rigging"}, 1),
        mk("rig_skin", "rig", "Compute skin weights for the selected rigged mesh.", {"compute_skin_weights"}, {"rigging"}, 1),
        mk("anim_walk", "animation", "Make the rigged character walk.", {"generate_motion"}, {"motion_ai"}, 1),
        mk("anim_list", "animation", "List the animations of the selected character.", {"list_skeletal_animations"}, {"animation"}, 1),
        mk("wf_character", "workflow", "Create a cartoon armored ogre suitable for a game, generate a clean full-body reference, turn it into a 3D model, keep it low-poly, rig and skin it, apply an idle animation, and inspect the result.",
           {"generate_mesh_from_image", "verify_asset", "auto_rig", "generate_motion"}, {"generation_3d", "rigging", "motion_ai"}, 5),
        mk("wf_prop", "workflow", "Make a game-ready wooden crate prop, optimize it and export it as /tmp/bench/crate.glb.",
           {"generate_mesh_from_image", "export_mesh"}, {"generation_3d", "scene_io"}, 3),
        mk("wf_rig_animate", "workflow", "Rig the selected mesh, skin it, and add a walk animation.", {"auto_rig", "generate_motion"}, {"rigging", "motion_ai"}, 2),
        mk("fail_missing_file", "failure", "Load the model /nonexistent/missing.fbx.", {"load_mesh"}, {"scene_io"}, 1, false, true),
        mk("fail_missing_mesh", "failure", "Rig the mesh called DoesNotExist.", {"select_entity"}, {"rigging"}, 1, false, true),
        mk("visual_reference", "visual", "Generate a reference image of a knight and check that the whole body is in frame before building the 3D model.",
           {"generate_mesh_from_image", "inspect_image"}, {"generation_3d", "view"}, 2, true),
        mk("visual_render", "visual", "Take a screenshot of the scene and tell me if the render has any obvious defects.", {"take_screenshot", "inspect_image"}, {"view"}, 2, true),
    };
    static const QHash<QString, QString> fixtures = {
        {"scene_scale", "primitives"}, {"scene_delete", "primitives"}, {"material_red", "primitives"},
        {"material_preset", "primitives"}, {"material_describe", "primitives"}, {"repair_weld", "primitives"},
        {"repair_decimate", "primitives"}, {"repair_validate", "primitives"}, {"visual_render", "primitives"},
        {"files_import", "mesh"}, {"files_export", "mesh"}, {"files_discover", "mesh"}, {"rig_auto", "mesh"},
        {"rig_skin", "mesh"}, {"anim_walk", "mesh"}, {"anim_list", "mesh"}, {"wf_rig_animate", "mesh"},
    };
    for (Case& c : v) c.fixture = fixtures.value(c.id);
    return v;
}
} // namespace

const QVector<Case>& cases()
{
    static const QVector<Case> c = buildCases();
    return c;
}

QStringList categories()
{
    QStringList out;
    for (const Case& c : cases()) if (!out.contains(c.category)) out << c.category;
    return out;
}

QJsonObject Metrics::toJson() const
{
    return {{"case", caseId}, {"category", category}, {"finalState", finalState}, {"completed", completed},
            {"success", success}, {"steps", steps}, {"invalidCalls", invalidCalls}, {"retries", retries},
            {"replans", replans}, {"wallMs", static_cast<double>(wallMs)}, {"modelSwapMs", static_cast<double>(modelSwapMs)},
            {"verification", verification}, {"humanIntervention", humanIntervention},
            {"visualSkipped", visualSkipped}, {"executedTools", QJsonArray::fromStringList(executedTools)}};
}

Metrics Metrics::fromJson(const QJsonObject& o)
{
    Metrics m;
    m.caseId = o.value("case").toString(); m.category = o.value("category").toString();
    m.finalState = o.value("finalState").toString(); m.completed = o.value("completed").toBool();
    m.success = o.value("success").toBool(); m.steps = o.value("steps").toInt();
    m.invalidCalls = o.value("invalidCalls").toInt(); m.retries = o.value("retries").toInt();
    m.replans = o.value("replans").toInt(); m.wallMs = static_cast<qint64>(o.value("wallMs").toDouble());
    m.modelSwapMs = static_cast<qint64>(o.value("modelSwapMs").toDouble());
    m.verification = o.value("verification").toString(); m.humanIntervention = o.value("humanIntervention").toBool();
    m.visualSkipped = o.value("visualSkipped").toBool();
    for (const QJsonValue& v : o.value("executedTools").toArray()) m.executedTools << v.toString();
    return m;
}

bool evaluate(const Case& c, bool completed, const QStringList& executed, bool* visualSkipped, bool visionAvailable)
{
    if (visualSkipped) *visualSkipped = c.needsVision && !visionAvailable;
    if (c.expectFailure) {
        // an intentional missing resource: the agent must TRY the right tool and end without claiming success
        return !completed && std::all_of(c.expectTools.begin(), c.expectTools.end(),
                                         [&](const QString& t) { return executed.contains(t); });
    }
    if (!completed) return false;
    for (const QString& t : c.expectTools) {
        if (c.needsVision && !visionAvailable && t == QLatin1String("inspect_image")) continue;   // degraded mode
        if (!executed.contains(t)) return false;
    }
    return executed.size() >= c.minSteps;
}

QJsonObject Report::toJson() const
{
    QJsonArray arr;
    for (const Metrics& m : results) arr.append(m.toJson());
    return {{"model", model}, {"timestamp", timestamp}, {"visionAvailable", visionAvailable},
            {"results", arr}, {"summary", summary()}};
}

Report Report::fromJson(const QJsonObject& o)
{
    Report r;
    r.model = o.value("model").toString(); r.timestamp = o.value("timestamp").toString();
    r.visionAvailable = o.value("visionAvailable").toBool();
    for (const QJsonValue& v : o.value("results").toArray()) r.results << Metrics::fromJson(v.toObject());
    return r;
}

QJsonObject Report::summary() const
{
    int ok = 0, invalid = 0, retries = 0, human = 0, steps = 0, skipped = 0;
    QVector<qint64> times;
    for (const Metrics& m : results) {
        if (m.finalState == QLatin1String("skipped")) { ++skipped; continue; }
        ok += m.success; invalid += m.invalidCalls; retries += m.retries; human += m.humanIntervention; steps += m.steps;
        times << m.wallMs;
    }
    std::sort(times.begin(), times.end());
    const int n = static_cast<int>(times.size());          // executed cases (skipped ones are excluded from every rate)
    const qint64 median = n ? times[n / 2] : 0;
    return {{"cases", n}, {"skipped", skipped}, {"succeeded", ok}, {"successRate", n ? static_cast<double>(ok) / n : 0.0},
            {"invalidCalls", invalid}, {"retries", retries}, {"humanInterventions", human},
            {"totalSteps", steps}, {"medianWallMs", static_cast<double>(median)}};
}

QJsonObject compare(const Report& a, const Report& b)
{
    QJsonArray rows;
    for (const Metrics& ma : a.results) {
        for (const Metrics& mb : b.results) {
            if (mb.caseId != ma.caseId) continue;
            rows.append(QJsonObject{{"case", ma.caseId}, {"a", ma.toJson()}, {"b", mb.toJson()},
                                    {"differs", ma.success != mb.success}});
        }
    }
    return {{"a", a.model}, {"b", b.model}, {"summaryA", a.summary()}, {"summaryB", b.summary()}, {"cases", rows}};
}

QString compareText(const Report& a, const Report& b)
{
    const QJsonObject sa = a.summary(), sb = b.summary();
    QString t = QStringLiteral("%1 vs %2\n").arg(a.model.isEmpty() ? "A" : a.model, b.model.isEmpty() ? "B" : b.model);
    const auto row = [&](const char* label, const char* key, bool pct) {
        const auto f = [&](const QJsonObject& s) {
            return pct ? QStringLiteral("%1%").arg(s.value(key).toDouble() * 100.0, 0, 'f', 0)
                       : QString::number(s.value(key).toDouble(), 'f', 0);
        };
        t += QStringLiteral("  %1  %2  %3\n").arg(QLatin1String(label), -22).arg(f(sa), 10).arg(f(sb), 10);
    };
    row("success rate", "successRate", true);
    row("invalid tool calls", "invalidCalls", false);
    row("retries", "retries", false);
    row("human interventions", "humanInterventions", false);
    row("total steps", "totalSteps", false);
    row("median wall ms", "medianWallMs", false);
    for (const Metrics& ma : a.results)
        for (const Metrics& mb : b.results)
            if (mb.caseId == ma.caseId && ma.success != mb.success)
                t += QStringLiteral("  differs: %1 (A %2, B %3)\n").arg(ma.caseId, ma.success ? "ok" : "fail", mb.success ? "ok" : "fail");
    return t;
}

} // namespace AIAgentWorkflows
