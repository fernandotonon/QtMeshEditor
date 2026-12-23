// Tests for the agent harness v3 pieces (epic #1000): verifier (#1006), model
// lifecycle (#1005), visual inspection (#1004), workflows + benchmark (#1007)
// and the batch asset factory (#1008). Pure-data cases need no Ogre; the
// manager cases use scripted fakes like AIAgentManager_test.cpp.
#include <gtest/gtest.h>

#include "AIAgentManager.h"
#include "AIAgentVerifier.h"
#include "AIAgentWorkflows.h"
#include "AIModelLifecycle.h"
#include "AIVisualInspection.h"
#include "AssetBatch.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTimer>
#include <QUndoStack>

using namespace AIAgentVerify;

namespace {
QJsonObject goodProbe()
{
    return {{"vertices", 3000}, {"triangles", 5000}, {"uvChannels", 1}, {"materialCount", 1}, {"hasNormals", true},
            {"hasSkeleton", false}, {"degenerateTriangles", 0}, {"missingTextures", 0}};
}
bool hasCheck(const Result& r, const QString& id, Verdict v)
{
    for (const Check& c : r.checks) if (c.id == id && c.verdict == v) return true;
    return false;
}
} // namespace

// ------------------------------------------------------------------ #1006

TEST(AgentVerifier, CleanMeshPasses)
{
    const Result r = verifyProbe(goodProbe(), Policy{});
    EXPECT_EQ(r.verdict, Verdict::Pass);
    EXPECT_TRUE(r.ok());
    EXPECT_TRUE(r.suggestedCapabilities.isEmpty());
}

TEST(AgentVerifier, OverBudgetIsRetryableAndNamesTheRepairCapability)
{
    Policy p; p.maxTriangles = 3000;
    const Result r = verifyProbe(goodProbe(), p);
    EXPECT_EQ(r.verdict, Verdict::RetryableFailure);
    EXPECT_FALSE(r.ok());
    EXPECT_TRUE(hasCheck(r, "triangle_budget", Verdict::RetryableFailure));
    EXPECT_TRUE(r.suggestedCapabilities.contains("mesh_optimize"));
    EXPECT_TRUE(r.toPromptLine().contains("fix with: mesh_optimize"));
}

TEST(AgentVerifier, MissingNormalsAndDegenerateFacesAreOnlyWarnings)
{
    QJsonObject p = goodProbe();
    p["hasNormals"] = false;
    p["degenerateTriangles"] = 400;
    const Result r = verifyProbe(p, Policy{});
    EXPECT_EQ(r.verdict, Verdict::Warning);
    EXPECT_TRUE(r.ok()) << "a warning does not fail the step";
    EXPECT_EQ(r.warnings().size(), 2);
}

TEST(AgentVerifier, NoGeometryAndNonFinitePositions)
{
    EXPECT_EQ(verifyProbe({{"vertices", 0}, {"triangles", 0}}, Policy{}).verdict, Verdict::RetryableFailure);
    QJsonObject p = goodProbe(); p["nonFinite"] = true;
    EXPECT_EQ(verifyProbe(p, Policy{}).verdict, Verdict::FatalFailure);
}

TEST(AgentVerifier, UvAndMaterialSeverityFollowThePolicy)
{
    QJsonObject p = goodProbe(); p["uvChannels"] = 0; p["materialCount"] = 0;
    EXPECT_EQ(verifyProbe(p, Policy{}, {"material"}).verdict, Verdict::Warning);
    Policy strict; strict.requireUv = true;
    const Result r = verifyProbe(p, strict, {"material"});
    EXPECT_EQ(r.verdict, Verdict::RetryableFailure);
    EXPECT_TRUE(r.suggestedCapabilities.contains("uv"));
}

TEST(AgentVerifier, RiggingAndSkinPostconditions)
{
    Policy p = effectivePolicy("auto_rig", Policy{});
    EXPECT_TRUE(p.requireSkeleton);
    EXPECT_EQ(verifyProbe(goodProbe(), p, {"rigging"}).verdict, Verdict::RetryableFailure) << "auto_rig left no skeleton";

    QJsonObject rigged = goodProbe();
    rigged["hasSkeleton"] = true; rigged["boneCount"] = 24; rigged["skinnedVertices"] = 3000; rigged["maxInfluences"] = 4;
    EXPECT_EQ(verifyProbe(rigged, effectivePolicy("compute_skin_weights", Policy{}), {"rigging"}).verdict, Verdict::Pass);

    rigged["skinnedVertices"] = 1500;
    const Result half = verifyProbe(rigged, effectivePolicy("compute_skin_weights", Policy{}), {"rigging"});
    EXPECT_EQ(half.verdict, Verdict::RetryableFailure);
    EXPECT_TRUE(hasCheck(half, "skin_coverage", Verdict::RetryableFailure));

    rigged["skinnedVertices"] = 3000; rigged["maxInfluences"] = 8;
    EXPECT_EQ(verifyProbe(rigged, Policy{}, {"rigging"}).verdict, Verdict::Warning);
}

TEST(AgentVerifier, AnimationPostconditions)
{
    QJsonObject p = goodProbe();
    Policy need = effectivePolicy("generate_motion", Policy{});
    EXPECT_EQ(need.minAnimations, 1);
    EXPECT_EQ(verifyProbe(p, need, {"animation"}).verdict, Verdict::RetryableFailure);
    p["animations"] = QJsonArray{QJsonObject{{"name", "generated_idle"}, {"duration", 2.0}}};
    EXPECT_EQ(verifyProbe(p, need, {"animation"}).verdict, Verdict::Pass);
    Policy named; named.requireAnimations = {"walk"};
    EXPECT_TRUE(hasCheck(verifyProbe(p, named, {"animation"}), "animation_named", Verdict::RetryableFailure));
    p["animations"] = QJsonArray{QJsonObject{{"name", "generated_idle"}, {"duration", 0.0}}};
    EXPECT_TRUE(hasCheck(verifyProbe(p, need, {"animation"}), "animation_duration", Verdict::RetryableFailure));
}

TEST(AgentVerifier, OnlyTheRequestedCategoriesRun)
{
    Policy p; p.maxTriangles = 10;
    EXPECT_EQ(verifyProbe(goodProbe(), p, {"material"}).verdict, Verdict::Pass) << "geometry budget not evaluated";
    EXPECT_EQ(categoriesForTool("auto_rig"), QStringList({"rigging"}));
    EXPECT_TRUE(categoriesForTool("get_scene_info").isEmpty());
}

TEST(AgentVerifier, GroupedThousandsAreNotDecimals)
{
    EXPECT_EQ(Policy::fromGoal("keep it under 20,000 triangles").maxTriangles, 20000);
    EXPECT_EQ(Policy::fromGoal("under 5.5k triangles").maxTriangles, 5500);
    EXPECT_EQ(Policy::fromGoal("max 1,250,000 faces").maxTriangles, 1250000);
    EXPECT_EQ(Policy::fromGoal("under 5k tris").maxTriangles, 5000);
}

TEST(AgentVerifier, RequiringSkinWithoutASkeletonFails)
{
    Policy p; p.requireSkin = true;   // requireSkeleton deliberately NOT set
    QJsonObject probe = goodProbe();
    probe["hasSkeleton"] = false; probe["boneCount"] = 0;
    const Result r = verifyProbe(probe, p);
    EXPECT_FALSE(r.ok());
    EXPECT_TRUE(r.suggestedCapabilities.contains("rigging"));
}

TEST(AgentVerifier, GoalPolicyAndJsonRoundTrip)
{
    EXPECT_EQ(Policy::fromGoal("make a low-poly ogre").maxTriangles, 20000);
    EXPECT_EQ(Policy::fromGoal("keep it under 5k triangles").maxTriangles, 5000);
    EXPECT_EQ(Policy::fromGoal("max 12000 tris please").maxTriangles, 12000);
    EXPECT_EQ(Policy::fromGoal("a red cube").maxTriangles, 0);

    Policy p; p.maxTriangles = 777; p.requireSkin = true; p.requireAnimations = {"idle"};
    const Policy q = Policy::fromJson(p.toJson());
    EXPECT_EQ(q.maxTriangles, 777); EXPECT_TRUE(q.requireSkin); EXPECT_EQ(q.requireAnimations, QStringList({"idle"}));

    Policy over; over.maxTriangles = 1;
    const Result r = verifyProbe(goodProbe(), over);
    const Result back = Result::fromJson(r.toJson());
    EXPECT_EQ(back.verdict, r.verdict);
    EXPECT_EQ(back.checks.size(), r.checks.size());
    EXPECT_EQ(back.suggestedCapabilities, r.suggestedCapabilities);
}

// ------------------------------------------------------------------ #1005

namespace {
struct FakeHost : AIModelLifecycle::Host {
    bool loaded = true; QString name = "qwen-vl-8b"; qint64 mb = 6000;
    bool reloadOk = true; QStringList log;
    bool orchestratorLoaded() const override { return loaded; }
    QString orchestratorName() const override { return name; }
    qint64 orchestratorMB() const override { return mb; }
    bool unloadOrchestrator() override { if (refuse) return false; loaded = false; log << "unload"; return true; }
    bool refuse = false;
    bool reloadOrchestrator(const QString& n) override { log << "reload:" + n; loaded = reloadOk; return reloadOk; }
};
} // namespace

TEST(ModelLifecycle, AmpleMemoryKeepsTheOrchestratorResident)
{
    FakeHost host;
    AIModelLifecycle::Coordinator c;
    c.setHost(&host);
    c.setPolicy({32000});
    EXPECT_TRUE(c.begin("generate_mesh_from_image").isEmpty());
    EXPECT_TRUE(host.log.isEmpty());
    EXPECT_TRUE(c.end());
    EXPECT_FALSE(c.plan("generate_mesh_from_image").release);
}

TEST(ModelLifecycle, LowMemoryReleasesRunsAndRestores)
{
    FakeHost host;
    AIModelLifecycle::Coordinator c;
    c.setHost(&host);
    c.setPolicy({12000});                       // 6000 chat + 9000 specialist > 12000
    const auto d = c.plan("generate_mesh_from_image");
    EXPECT_TRUE(d.release);
    const QString note = c.begin("generate_mesh_from_image");
    EXPECT_TRUE(note.contains("Temporarily releasing"));
    EXPECT_TRUE(c.released());
    EXPECT_FALSE(host.loaded);
    QString restore;
    EXPECT_TRUE(c.end(&restore));
    EXPECT_TRUE(host.loaded);
    EXPECT_EQ(host.log, QStringList({"unload", "reload:qwen-vl-8b"}));
    EXPECT_EQ(c.swapCount(), 1);
    EXPECT_TRUE(restore.contains("Restored"));
    EXPECT_TRUE(c.end()) << "end() without a release is a safe no-op (cancellation path)";
}

TEST(ModelLifecycle, ADeclinedUnloadIsNotCountedAsASwap)
{
    FakeHost host;
    host.refuse = true;
    AIModelLifecycle::Coordinator c;
    c.setHost(&host);
    c.setPolicy({12000});
    EXPECT_TRUE(c.begin("generate_mesh_from_image").isEmpty());
    EXPECT_FALSE(c.released());
    EXPECT_EQ(c.swapCount(), 0);
    EXPECT_TRUE(host.loaded);
    EXPECT_TRUE(c.end());
    EXPECT_TRUE(host.log.isEmpty()) << "nothing to reload";
}

TEST(ModelLifecycle, ReferenceImageGenerationIsBudgeted)
{
    EXPECT_GT(AIModelLifecycle::specialistMemoryMB("generate_reference_image"), 0);
}

TEST(ModelLifecycle, LightweightToolsNeverSwap)
{
    FakeHost host;
    AIModelLifecycle::Coordinator c;
    c.setHost(&host);
    c.setPolicy({100});
    EXPECT_TRUE(c.begin("get_scene_info").isEmpty());
    EXPECT_FALSE(c.released());
}

TEST(ModelLifecycle, ExternalUseVetoesTheRelease)
{
    FakeHost host;
    AIModelLifecycle::Coordinator c;
    c.setHost(&host);
    c.setPolicy({12000});
    c.holdExternal();
    const auto d = c.plan("generate_mesh_from_image");
    EXPECT_FALSE(d.release);
    EXPECT_TRUE(d.blockedByExternal);
    EXPECT_TRUE(c.begin("generate_mesh_from_image").isEmpty());
    EXPECT_TRUE(host.loaded) << "a non-agent user keeps the model";
    c.releaseExternal();
    EXPECT_TRUE(c.plan("generate_mesh_from_image").release);
}

TEST(ModelLifecycle, FailedReloadIsReportedAndDiagnosticsShowTheState)
{
    FakeHost host; host.reloadOk = false;
    AIModelLifecycle::Coordinator c;
    c.setHost(&host);
    c.setPolicy({12000});
    c.begin("auto_rig");   // 6000 + 2500 fits → nothing released
    EXPECT_FALSE(c.released());
    c.begin("generate_motion");
    EXPECT_TRUE(c.released());
    QString note;
    EXPECT_FALSE(c.end(&note));
    EXPECT_TRUE(note.contains("Could not reload"));
    const QJsonObject d = c.diagnostics();
    EXPECT_EQ(d.value("swaps").toInt(), 1);
    EXPECT_EQ(d.value("budgetMB").toDouble(), 12000.0);
}

TEST(ModelLifecycle, BudgetDefaultsAndOverride)
{
    EXPECT_EQ(AIModelLifecycle::MemoryPolicy::forPhysicalMemory(16384).budgetMB, 16384 * 65 / 100);
    EXPECT_EQ(AIModelLifecycle::MemoryPolicy::forPhysicalMemory(1000).budgetMB, 2048) << "floor";
    EXPECT_EQ(AIModelLifecycle::MemoryPolicy::forPhysicalMemory(16384, 5000).budgetMB, 5000) << "user override wins";
    EXPECT_GT(AIModelLifecycle::specialistMemoryMB("generate_mesh_from_image"), 0);
    EXPECT_EQ(AIModelLifecycle::specialistMemoryMB("create_primitive"), 0);
}

// ------------------------------------------------------------------ #1004

using namespace AIVisualInspection;

TEST(VisualInspection, ModelCapabilitiesFromNames)
{
    const auto vl = ModelCapabilities::fromModelName("Qwen3-VL-8B-Instruct-Q4_K_M.gguf");
    EXPECT_TRUE(vl.vision);
    EXPECT_TRUE(vl.toolCalling);
    EXPECT_GT(vl.estimatedMemoryMB, 4000);
    const auto text = ModelCapabilities::fromModelName("Qwen 3.5 4B Q4_K_M");
    EXPECT_FALSE(text.vision);
    EXPECT_TRUE(text.toolCalling);
    EXPECT_FALSE(ModelCapabilities::fromModelName("gemma-3-1b-it-q4.gguf").vision) << "1B Gemma 3 is text-only";
    EXPECT_TRUE(ModelCapabilities::fromModelName("gemma-3-4b-it-q4.gguf").vision);
    EXPECT_TRUE(ModelCapabilities::fromModelName("SmolVLM-500M-Instruct").vision);
    EXPECT_FALSE(ModelCapabilities::fromModelName("").vision);
}

TEST(VisualInspection, CheckIdsAndConstrainedPrompts)
{
    for (const QString& id : allCheckIds()) {
        VisualCheck c;
        ASSERT_TRUE(checkFromId(id, &c)) << id.toStdString();
        EXPECT_EQ(checkId(c), id);
        EXPECT_TRUE(checkPrompt(c).contains("\"pass\"")) << "every prompt demands the JSON verdict";
    }
    VisualCheck c;
    EXPECT_FALSE(checkFromId("nonsense", &c));
    EXPECT_TRUE(checkPrompt(VisualCheck::Composition, "a forest").contains("a forest"));
}

TEST(VisualInspection, ParsesJsonYesNoAndRejectsGarbage)
{
    auto o = parseOutcome(VisualCheck::SubjectVisible, "Sure: {\"pass\": false, \"issues\": [\"feet cropped\"]} done");
    EXPECT_TRUE(o.answered); EXPECT_FALSE(o.pass); EXPECT_EQ(o.issues, QStringList({"feet cropped"}));
    o = parseOutcome(VisualCheck::SubjectVisible, "{\"pass\": true, \"issues\": []}");
    EXPECT_TRUE(o.answered); EXPECT_TRUE(o.pass);
    o = parseOutcome(VisualCheck::SubjectVisible, "{\"pass\": \"true\"}");
    EXPECT_TRUE(o.pass);
    o = parseOutcome(VisualCheck::PlainBackground, "No, there is a crowd behind it.");
    EXPECT_TRUE(o.answered); EXPECT_FALSE(o.pass);
    o = parseOutcome(VisualCheck::PlainBackground, "Yes.");
    EXPECT_TRUE(o.pass);
    o = parseOutcome(VisualCheck::PlainBackground, "the image shows a cat");
    EXPECT_FALSE(o.answered);
}

TEST(VisualInspection, InspectorUnavailableSkipsAndOutcomesMapToVerifierResults)
{
    CaptionerInspector off([](const QString&, const QString&) { return QString("{\"pass\":true}"); }, false);
    EXPECT_FALSE(off.available());
    EXPECT_TRUE(off.status().contains("unavailable"));
    EXPECT_TRUE(inspect(off, "x.png", {VisualCheck::SubjectVisible}).isEmpty()) << "no VLM → visual step skipped";

    int asked = 0;
    CaptionerInspector on([&](const QString& img, const QString&) {
        ++asked;
        return img == "bad.png" ? QString("{\"pass\": false, \"issues\": [\"cropped\"]}") : QString("{\"pass\": true, \"issues\": []}");
    }, true);
    EXPECT_TRUE(on.status().contains("available"));
    const auto bad = inspect(on, "bad.png", {VisualCheck::SubjectVisible, VisualCheck::PlainBackground});
    EXPECT_EQ(asked, 2);
    const Result blocking = toVerifyResult(bad, true);
    EXPECT_EQ(blocking.verdict, Verdict::RetryableFailure) << "a reference image is regenerated";
    EXPECT_EQ(toVerifyResult(bad, false).verdict, Verdict::Warning) << "a render opinion never fails a task";
    EXPECT_EQ(toVerifyResult(inspect(on, "good.png", {VisualCheck::RenderDefects}), true).verdict, Verdict::Pass);
    EXPECT_EQ(toVerifyResult({parseOutcome(VisualCheck::Composition, "???")}, true).verdict, Verdict::Pass) << "unanswered ignored";
}

// ------------------------------------------------------------------ #1007

using namespace AIAgentWorkflows;

TEST(AgentWorkflows, DetectsKnownShapes)
{
    EXPECT_EQ(detect("Create a cartoon armored ogre suitable for a game, rig and skin it, apply an idle animation"), Kind::Character);
    EXPECT_EQ(detect("make a goblin character and animate it"), Kind::Character);
    EXPECT_EQ(detect("make a game-ready wooden crate prop and export it"), Kind::Prop);
    EXPECT_EQ(detect("make the cube red"), Kind::None);
    EXPECT_EQ(detect("rig the selected mesh"), Kind::None) << "no creation verb";
}

TEST(AgentWorkflows, RecipeAdaptsToVisionAvailability)
{
    const QString v = recipe(Kind::Character, true);
    const QString t = recipe(Kind::Character, false);
    EXPECT_TRUE(v.contains("generate_reference_image"));
    EXPECT_TRUE(v.contains("reference_suitability"));
    EXPECT_FALSE(t.contains("inspect_image"));
    EXPECT_TRUE(t.contains("no vision model"));
    EXPECT_TRUE(t.contains("verify_asset"));
    EXPECT_TRUE(recipe(Kind::None, true).isEmpty());
    EXPECT_TRUE(recipeTools(Kind::Character, true).contains("inspect_image"));
    EXPECT_FALSE(recipeTools(Kind::Character, false).contains("inspect_image"));
}

TEST(AgentBenchmark, SuiteCoversTheRequiredCategories)
{
    const auto& all = cases();
    EXPECT_GE(all.size(), 20);
    EXPECT_LE(all.size(), 30);
    QSet<QString> ids;
    for (const Case& c : all) {
        EXPECT_FALSE(ids.contains(c.id)) << "duplicate " << c.id.toStdString();
        ids.insert(c.id);
        EXPECT_FALSE(c.prompt.isEmpty());
    }
    for (const char* cat : {"scene_edit", "material", "files", "image_gen", "image_to_3d", "repair", "rig", "animation", "workflow", "failure", "visual"})
        EXPECT_TRUE(categories().contains(cat)) << cat;
}

TEST(AgentBenchmark, EvaluateRespectsExpectationsAndDegradation)
{
    Case c; c.expectTools = {"auto_rig", "generate_motion"}; c.minSteps = 2;
    EXPECT_TRUE(evaluate(c, true, {"auto_rig", "generate_motion"}));
    EXPECT_FALSE(evaluate(c, true, {"auto_rig"}));
    EXPECT_FALSE(evaluate(c, false, {"auto_rig", "generate_motion"}));

    Case v; v.needsVision = true; v.expectTools = {"take_screenshot", "inspect_image"};
    bool skipped = false;
    EXPECT_TRUE(evaluate(v, true, {"take_screenshot"}, &skipped, false)) << "text-only mode degrades";
    EXPECT_TRUE(skipped);
    EXPECT_FALSE(evaluate(v, true, {"take_screenshot"}, &skipped, true));

    Case f; f.expectFailure = true; f.expectTools = {"load_mesh"};
    EXPECT_TRUE(evaluate(f, false, {"load_mesh"})) << "clean failure after trying the right tool";
    EXPECT_FALSE(evaluate(f, true, {"load_mesh"})) << "claiming success on a missing file is wrong";
    EXPECT_FALSE(evaluate(f, false, {}));
}

TEST(AgentBenchmark, ReportRoundTripAndComparison)
{
    Report a; a.model = "qwen3-4b";
    Report b; b.model = "qwen3-vl-8b";
    for (int i = 0; i < 4; ++i) {
        Metrics m; m.caseId = QString("c%1").arg(i); m.success = i < 2; m.steps = 3; m.wallMs = 1000 * (i + 1);
        a.results << m;
        m.success = i < 3; m.invalidCalls = i == 0;
        b.results << m;
    }
    const Report back = Report::fromJson(a.toJson());
    EXPECT_EQ(back.model, "qwen3-4b");
    EXPECT_EQ(back.results.size(), 4);
    EXPECT_DOUBLE_EQ(a.summary().value("successRate").toDouble(), 0.5);
    EXPECT_DOUBLE_EQ(b.summary().value("successRate").toDouble(), 0.75);
    const QString text = compareText(a, b);
    EXPECT_TRUE(text.contains("success rate"));
    EXPECT_TRUE(text.contains("differs: c2"));
    EXPECT_EQ(compare(a, b).value("cases").toArray().size(), 4);
}

// ------------------------------------------------------------------ #1008

using namespace AssetBatch;

TEST(AssetBatchTest, ClassifiesByFolderThenFileNameAndAdmitsUncertainty)
{
    EXPECT_EQ(classifyPath("characters/teacher.jpg").type, AssetType::Character);
    EXPECT_EQ(classifyPath("monsters/slime.png").type, AssetType::Creature);
    EXPECT_EQ(classifyPath("props/crate_01.png").type, AssetType::Prop);
    EXPECT_EQ(classifyPath("env/tree.png").type, AssetType::Environment) << "file name keyword (tree) when the folder says nothing";
    EXPECT_EQ(classifyPath("misc/IMG_2043.jpg").type, AssetType::Uncertain);
    EXPECT_LT(classifyPath("misc/IMG_2043.jpg").confidence, 0.6);
    EXPECT_GT(classifyPath("characters/x.png").confidence, classifyPath("x_hero.png").confidence) << "folders outrank file names";
    EXPECT_EQ(classifyText("a knight in bronze armor").type, AssetType::Character);
    EXPECT_EQ(classifyText("a wooden barrel").type, AssetType::Prop);
}

TEST(AssetBatchTest, PipelinesDifferByType)
{
    Requirements r;
    QStringList ch, pr;
    for (const StageDef& s : pipelineFor(AssetType::Character, r)) ch << s.id;
    for (const StageDef& s : pipelineFor(AssetType::Prop, r)) pr << s.id;
    EXPECT_EQ(ch, QStringList({"generate", "simplify", "validate", "rig", "animate_idle", "animate_walk", "animate_run",
                               "validate_rig", "render", "visual_qa", "export"}));
    EXPECT_EQ(pr, QStringList({"generate", "simplify", "validate", "uv", "render", "visual_qa", "export"}));
    r.visualQa = false; r.maxTriangles = 0; r.rig = false;
    QStringList plain;
    for (const StageDef& s : pipelineFor(AssetType::Character, r)) plain << s.id;
    EXPECT_EQ(plain, QStringList({"generate", "validate", "render", "export"}));
}

namespace {
void writeFile(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path); ASSERT_TRUE(f.open(QIODevice::WriteOnly)); f.write(data);
}

struct ScriptedRunner : StageRunner {
    QStringList calls;
    QHash<QString, int> failTimes;          // stage id → fail this many times
    QSet<QString> fatal;
    QHash<QString, Result> verdict;         // stage id → verification
    QString dir;
    void prepareAsset(const Asset& a) override { calls << "prepare:" + a.name; }
    StageResult run(const Asset& a, const StageDef& st, const QString& out) override
    {
        calls << a.name + ":" + st.id;
        StageResult r;
        if (failTimes.value(st.id) > 0) {
            --failTimes[st.id];
            r.message = "boom"; r.fatal = fatal.contains(st.id);
            return r;
        }
        r.ok = true;
        const QString file = QDir(out).filePath(a.name + "_" + st.id + ".bin");
        writeFile(file, "x");
        r.artifacts[st.id] = file;
        if (verdict.contains(st.id)) { r.hasVerification = true; r.verification = verdict.value(st.id); }
        return r;
    }
};

Result failing(const QString& msg)
{
    Result r; Check c; c.id = "x"; c.category = "geometry"; c.verdict = Verdict::RetryableFailure; c.message = msg; r.add(c); return r;
}
Result warning(const QString& msg)
{
    Result r; Check c; c.id = "w"; c.category = "visual"; c.verdict = Verdict::Warning; c.message = msg; r.add(c); return r;
}
} // namespace

TEST(AssetBatchTest, ScansHashesAndFindsDuplicates)
{
    QTemporaryDir src, out;
    ASSERT_TRUE(src.isValid());
    writeFile(src.filePath("characters/hero.png"), "AAA");
    writeFile(src.filePath("characters/hero_copy.png"), "AAA");
    writeFile(src.filePath("props/crate.jpg"), "BBB");
    writeFile(src.filePath("props/notes.txt"), "not an image");
    const Manifest m = buildManifest(src.path(), out.path(), Requirements{});
    ASSERT_EQ(m.assets.size(), 3);
    EXPECT_EQ(m.assets[0].source, "characters/hero.png");
    EXPECT_EQ(m.assets[1].duplicateOf, "characters/hero.png");
    EXPECT_TRUE(m.assets[2].duplicateOf.isEmpty());
    EXPECT_EQ(m.assets[0].type, AssetType::Character);
    EXPECT_EQ(m.assets[0].name, "characters_hero");
}

TEST(AssetBatchTest, RunsEveryStageSkipsDuplicatesAndPersists)
{
    QTemporaryDir src, out;
    writeFile(src.filePath("props/crate.png"), "BBB");
    writeFile(src.filePath("props/crate2.png"), "BBB");
    Manifest m = buildManifest(src.path(), out.path(), Requirements{});
    ScriptedRunner runner;
    RunOptions opt;
    int checkpoints = 0;
    opt.checkpoint = [&](const Manifest&) { ++checkpoints; };
    const QJsonObject s = run(m, runner, opt);
    EXPECT_EQ(s.value("completed").toInt(), 1);
    EXPECT_EQ(s.value("duplicates").toInt(), 1);
    EXPECT_EQ(m.assets[0].status, "completed");
    EXPECT_EQ(m.assets[1].status, "skipped");
    EXPECT_GE(checkpoints, 7);
    EXPECT_FALSE(runner.calls.contains("props_crate2:generate"));
    EXPECT_FALSE(m.assets[0].artifacts.isEmpty());

    const QString path = out.filePath("m.json");
    QString err;
    ASSERT_TRUE(m.save(path, &err)) << err.toStdString();
    Manifest loaded;
    ASSERT_TRUE(Manifest::load(path, &loaded, &err));
    EXPECT_EQ(loaded.assets.size(), 2);
    EXPECT_EQ(loaded.assets[0].status, "completed");
    EXPECT_EQ(loaded.assets[0].stages.size(), m.assets[0].stages.size());
    EXPECT_FALSE(Manifest::load(out.filePath("missing.json"), &loaded, &err));
}

TEST(AssetBatchTest, ResumeReusesFinishedStagesAndOnlyRerunsWhatChanged)
{
    QTemporaryDir src, out;
    writeFile(src.filePath("props/crate.png"), "BBB");
    Manifest m = buildManifest(src.path(), out.path(), Requirements{});
    ScriptedRunner first;
    first.failTimes["export"] = 99;             // crash-like: everything up to export done, export fails
    first.fatal << "export";
    run(m, first, RunOptions{});
    EXPECT_EQ(m.assets[0].status, "failed");
    ASSERT_NE(m.assets[0].stage("validate"), nullptr);
    EXPECT_EQ(m.assets[0].stage("validate")->status, "completed");

    // resume from the saved manifest: only export runs again
    Manifest resumed = buildManifest(src.path(), out.path(), Requirements{}, &m);
    ScriptedRunner second;
    const QJsonObject s = run(resumed, second, RunOptions{});
    EXPECT_EQ(s.value("completed").toInt(), 1);
    QStringList stageCalls;
    for (const QString& c : second.calls) if (c.contains(':') && !c.startsWith("prepare")) stageCalls << c.section(':', 1);
    EXPECT_EQ(stageCalls, QStringList({"export"})) << second.calls.join(",").toStdString();

    // changing a requirement invalidates the cache of every stage
    Manifest changed = resumed;
    changed.assets[0].requirements.maxTriangles = 5000;
    changed.assets[0].status = "pending";
    ScriptedRunner third;
    run(changed, third, RunOptions{});
    EXPECT_GE(third.calls.size(), 6);

    // a changed source image discards the old results
    writeFile(src.filePath("props/crate.png"), "CCC");
    Manifest reimaged = buildManifest(src.path(), out.path(), Requirements{}, &resumed);
    EXPECT_TRUE(reimaged.assets[0].warnings.join(" ").contains("changed"));
    EXPECT_TRUE(reimaged.assets[0].stages.isEmpty());
}

TEST(AssetBatchTest, CancellationLeavesTheAssetUnfinishedNotCompleted)
{
    QTemporaryDir src, out;
    writeFile(src.filePath("props/crate.png"), "BBB");
    Manifest m = buildManifest(src.path(), out.path(), Requirements{});
    ScriptedRunner r;
    RunOptions opt;
    int checks = 0;
    opt.cancelled = [&] { return ++checks > 2; };   // interrupted after a couple of stages
    run(m, r, opt);
    EXPECT_EQ(m.assets[0].status, "pending");
    EXPECT_NE(m.assets[0].status, "completed");
}

TEST(AssetBatchTest, StageHashFollowsPipelineOrderNotRecordOrder)
{
    QTemporaryDir src, out;
    writeFile(src.filePath("props/crate.png"), "BBB");
    Manifest m = buildManifest(src.path(), out.path(), Requirements{});
    ScriptedRunner r;
    run(m, r, RunOptions{});
    Asset a = m.assets[0];
    const QString stage = a.stages.at(1).id;
    const QString before = stageInputHash(a, stage);
    std::reverse(a.stages.begin(), a.stages.end());   // records appended in another order
    EXPECT_EQ(stageInputHash(a, stage), before);
}

TEST(AssetBatchTest, SameStemDifferentExtensionGetsDistinctNames)
{
    QTemporaryDir src, out;
    writeFile(src.filePath("props/crate.png"), "AAA");
    writeFile(src.filePath("props/crate.jpg"), "BBB");
    const Manifest m = buildManifest(src.path(), out.path(), Requirements{});
    ASSERT_EQ(m.assets.size(), 2);
    EXPECT_NE(m.assets[0].name, m.assets[1].name);
}

TEST(AssetBatchTest, DuplicateLinkIsRecomputedFromTheCurrentScan)
{
    QTemporaryDir src, out;
    writeFile(src.filePath("a.png"), "SAME");
    writeFile(src.filePath("b.png"), "SAME");
    Manifest first = buildManifest(src.path(), out.path(), Requirements{});
    ASSERT_EQ(first.assets[1].duplicateOf, "a.png");
    first.assets[1].status = "skipped";
    QFile::remove(src.filePath("a.png"));
    const Manifest second = buildManifest(src.path(), out.path(), Requirements{}, &first);
    ASSERT_EQ(second.assets.size(), 1);
    EXPECT_TRUE(second.assets[0].duplicateOf.isEmpty());
    EXPECT_NE(second.assets[0].status, "skipped");
}

TEST(AssetBatchTest, RerunningAnUpstreamStageInvalidatesDownstreamCaches)
{
    QTemporaryDir src, out;
    writeFile(src.filePath("props/crate.png"), "BBB");
    Manifest m = buildManifest(src.path(), out.path(), Requirements{});
    ScriptedRunner first;
    run(m, first, RunOptions{});
    Manifest again = m;
    again.assets[0].status = "pending";
    again.assets[0].stage("generate")->status = "pending";   // only generate must redo...
    ScriptedRunner second;
    run(again, second, RunOptions{});
    QStringList stages;
    for (const QString& c : second.calls) if (c.contains(':') && !c.startsWith("prepare")) stages << c.section(':', 1);
    EXPECT_TRUE(stages.contains("generate"));
    EXPECT_TRUE(stages.contains("simplify")) << "...and everything built on its output with it";
    EXPECT_TRUE(stages.contains("export"));
}

TEST(AssetBatchTest, ResumeKeepsVisualReviewReasons)
{
    QTemporaryDir src, out;
    writeFile(src.filePath("props/crate.png"), "BBB");
    Manifest m = buildManifest(src.path(), out.path(), Requirements{});
    ScriptedRunner first;
    first.verdict["visual_qa"] = failing("floating artifacts");
    run(m, first, RunOptions{});
    ASSERT_EQ(m.assets[0].status, "needs_review");
    Manifest resumed = buildManifest(src.path(), out.path(), Requirements{}, &m);
    ScriptedRunner second;
    run(resumed, second, RunOptions{});
    EXPECT_EQ(resumed.assets[0].status, "needs_review") << "must not silently become completed";
    EXPECT_TRUE(resumed.assets[0].reviewReasons.join(" ").contains("floating"));
}

namespace {
struct CheckpointRunner : ScriptedRunner {
    QStringList restored; bool restoreOk = true;
    StageResult run(const Asset& a, const StageDef& st, const QString& out) override
    {
        StageResult r = ScriptedRunner::run(a, st, out);
        if (r.ok && (st.id == "generate" || st.id == "simplify")) r.artifacts["checkpoint"] = r.artifacts.value(st.id);
        return r;
    }
    bool restoreCheckpoint(const Asset&, const QString& cp) override { restored << cp; return restoreOk; }
};
} // namespace

TEST(AssetBatchTest, ResumeReloadsTheSavedMeshBeforeContinuing)
{
    QTemporaryDir src, out;
    writeFile(src.filePath("props/crate.png"), "BBB");
    Manifest m = buildManifest(src.path(), out.path(), Requirements{});
    CheckpointRunner first;
    first.failTimes["validate"] = 99; first.fatal << "validate";
    run(m, first, RunOptions{});
    ASSERT_EQ(m.assets[0].status, "failed");

    Manifest resumed = buildManifest(src.path(), out.path(), Requirements{}, &m);
    CheckpointRunner second;
    run(resumed, second, RunOptions{});
    ASSERT_EQ(second.restored.size(), 1);
    EXPECT_TRUE(second.restored[0].contains("simplify")) << "the LAST checkpoint, not the first";
    EXPECT_FALSE(second.calls.contains("props_crate:generate"));

    // when the mesh cannot be reloaded the producing stages run again instead of continuing on an empty scene
    Manifest broken = buildManifest(src.path(), out.path(), Requirements{}, &m);
    CheckpointRunner third;
    third.restoreOk = false;
    run(broken, third, RunOptions{});
    EXPECT_TRUE(third.calls.contains("props_crate:generate"));
    EXPECT_TRUE(third.calls.contains("props_crate:simplify"));
}

TEST(AssetBatchTest, StageRetriesThenFailsWithAReviewReason)
{
    QTemporaryDir src, out;
    writeFile(src.filePath("props/crate.png"), "BBB");
    Manifest m = buildManifest(src.path(), out.path(), Requirements{});
    ScriptedRunner r;
    r.failTimes["generate"] = 1;               // transient: second attempt passes
    run(m, r, RunOptions{});
    EXPECT_EQ(m.assets[0].status, "completed");
    EXPECT_EQ(m.assets[0].stage("generate")->attempts, 2);

    Manifest m2 = buildManifest(src.path(), out.path(), Requirements{});
    ScriptedRunner r2;
    r2.failTimes["rig"] = 0; r2.failTimes["generate"] = 5;
    run(m2, r2, RunOptions{});
    EXPECT_EQ(m2.assets[0].status, "failed");
    EXPECT_EQ(m2.assets[0].stage("generate")->attempts, 2) << "bounded attempts";
    EXPECT_FALSE(m2.assets[0].reviewReasons.isEmpty());
    EXPECT_EQ(m2.summary().value("failed").toInt(), 1);
}

TEST(AssetBatchTest, ConfidenceAndVerificationGates)
{
    QTemporaryDir src, out;
    writeFile(src.filePath("misc/IMG_1.png"), "AAA");        // uncertain type
    writeFile(src.filePath("props/crate.png"), "BBB");
    writeFile(src.filePath("props/barrel.png"), "DDD");
    Manifest m = buildManifest(src.path(), out.path(), Requirements{});
    ScriptedRunner r;
    r.verdict["visual_qa"] = warning("render looks stretched");   // a VLM opinion never fails the asset
    r.verdict["validate"] = Result{};
    run(m, r, RunOptions{});
    Asset* uncertain = m.find("misc/IMG_1.png");
    ASSERT_NE(uncertain, nullptr);
    EXPECT_EQ(uncertain->status, "needs_review");
    EXPECT_TRUE(uncertain->reviewReasons.join(" ").contains("uncertain"));
    Asset* crate = m.find("props/crate.png");
    EXPECT_EQ(crate->status, "completed");
    EXPECT_TRUE(crate->warnings.join(" ").contains("stretched"));

    Manifest m2 = buildManifest(src.path(), out.path(), Requirements{});
    ScriptedRunner bad;
    bad.verdict["validate"] = failing("58000 triangles exceeds the budget");
    run(m2, bad, RunOptions{});
    EXPECT_EQ(m2.find("props/crate.png")->status, "failed") << "an objective failure fails the asset";
    EXPECT_TRUE(m2.find("props/crate.png")->reviewReasons.join(" ").contains("58000"));
}

TEST(AssetBatchTest, DryRunAndCancelRunNothing)
{
    QTemporaryDir src, out;
    writeFile(src.filePath("props/crate.png"), "BBB");
    Manifest m = buildManifest(src.path(), out.path(), Requirements{});
    ScriptedRunner r;
    RunOptions dry; dry.dryRun = true;
    run(m, r, dry);
    EXPECT_TRUE(r.calls.isEmpty());
    EXPECT_FALSE(m.assets[0].stages.isEmpty()) << "the plan is recorded";

    Manifest m2 = buildManifest(src.path(), out.path(), Requirements{});
    RunOptions stop; stop.cancelled = [] { return true; };
    ScriptedRunner r2;
    run(m2, r2, stop);
    EXPECT_TRUE(r2.calls.isEmpty());
}

// -------------------------------------------------- manager integration

namespace {

QJsonObject okText(const QString& t) { return {{"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", t}}}}}; }
QJsonObject errText(const QString& t) { return {{"isError", true}, {"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", t}}}}}; }
QJsonObject toolDef(const char* name, const char* desc, QJsonObject props = {}, QJsonArray req = {})
{
    QJsonObject schema{{"type", "object"}, {"properties", props}};
    if (!req.isEmpty()) schema["required"] = req;
    return {{"name", name}, {"description", desc}, {"inputSchema", schema}};
}
QJsonObject sprop(const char* d) { return {{"type", "string"}, {"description", d}}; }
QJsonObject nprop(const char* d) { return {{"type", "number"}, {"description", d}}; }
QJsonObject oprop(const char* d) { return {{"type", "object"}, {"description", d}}; }
QJsonObject aprop() { return {{"type", "array"}, {"items", QJsonObject{{"type", "string"}}}}; }
QJsonObject bprop() { return {{"type", "boolean"}}; }

QString verdictJson(const Result& r) { return QString::fromUtf8(QJsonDocument(r.toJson()).toJson(QJsonDocument::Compact)); }

class V3Executor : public AgentToolExecutor
{
public:
    QJsonArray toolList() override
    {
        return {
            toolDef("get_scene_info", "Scene info."),
            toolDef("generate_mesh_from_image", "Image or prompt to 3D mesh.", {{"image_path", sprop("img")}, {"prompt", sprop("text")}}),
            toolDef("generate_reference_image", "Generate a reference image from text.", {{"prompt", sprop("text")}}, {"prompt"}),
            toolDef("decimate_mesh", "Reduce triangles.", {{"target_tris", nprop("n")}, {"entity_name", sprop("which mesh")}}),
            toolDef("auto_rig", "Rig the selected mesh.", {{"template", sprop("t")}}),
            toolDef("verify_asset", "Verify the asset.", {{"policy", oprop("p")}, {"categories", aprop()}}),
            toolDef("inspect_image", "Visual QA.", {{"image_path", sprop("i")}, {"checks", aprop()}, {"blocking", bprop()}}),
            toolDef("agent_status", "Agent status."),
        };
    }
    QJsonObject callTool(const QString& name, const QJsonObject& args) override
    {
        calls << name; callArgs << args;
        if (onCall) onCall(name);
        auto& q = scripted[name];
        if (!q.isEmpty()) return q.takeFirst();
        if (name == "verify_asset") return okText(verdictJson(Result{}));
        if (name == "agent_status")
            return okText(QString("{\"visual\":{\"available\":%1,\"status\":\"Visual inspection: test\"}}").arg(vision ? "true" : "false"));
        if (name == "generate_reference_image") return okText("Generated reference image: /tmp/ref_" + QString::number(calls.size()) + ".png");
        return okText("ok");
    }
    QStringList calls;
    QList<QJsonObject> callArgs;
    QHash<QString, QList<QJsonObject>> scripted;
    std::function<void(const QString&)> onCall;
    bool vision = false;
};

class V3Planner : public AgentPlannerBackend
{
public:
    using AgentPlannerBackend::AgentPlannerBackend;
    bool available() const override { return true; }
    void request(const QString& sys, const QString& user, int) override
    {
        systemPrompts << sys; userPrompts << user; pendingFlag = true;
        const QString r = replies.isEmpty() ? QString() : replies.takeFirst();
        QTimer::singleShot(0, this, [this, r]() { pendingFlag = false; if (r.isEmpty()) emit failed("no reply"); else emit completed(r); });
    }
    void stop() override { QTimer::singleShot(0, this, [this]() { pendingFlag = false; emit stopped(); }); }
    bool pending() const override { return pendingFlag; }
    bool pendingFlag = false;
    QStringList replies, systemPrompts, userPrompts;
};

QString plan(const QList<QPair<QString, QJsonObject>>& steps)
{
    QJsonArray arr;
    for (const auto& s : steps) arr.append(QJsonObject{{"tool", s.first}, {"arguments", s.second}, {"why", "w"}});
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"title", "t"}, {"steps", arr}}).toJson(QJsonDocument::Compact));
}
QString replan(const QList<QPair<QString, QJsonObject>>& steps)
{
    QJsonArray arr;
    for (const auto& s : steps) arr.append(QJsonObject{{"tool", s.first}, {"arguments", s.second}});
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"steps", arr}, {"done", false}}).toJson(QJsonDocument::Compact));
}

bool pump(AIAgentManager* m)
{
    QElapsedTimer t; t.start();
    while (t.elapsed() < 4000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        if (AIAgent::isTerminal(m->state())) return true;
    }
    return false;
}

struct V3Fixture : ::testing::Test {
    AIAgentManager* m = nullptr;
    std::shared_ptr<V3Executor> exec;
    V3Planner* planner = nullptr;
    QUndoStack undo;
    void SetUp() override
    {
        AIAgentManager::kill();
        m = AIAgentManager::instance();
        exec = std::make_shared<V3Executor>();
        m->setExecutor(exec);
        planner = new V3Planner();
        m->setPlanner(planner);
        m->setUndoStack(&undo);
        m->setTrustedMode(true);
        m->setIntentKeywordsEnabled(false);
    }
    void TearDown() override { AIAgentManager::kill(); }
};

} // namespace

TEST_F(V3Fixture, FailedPostconditionTurnsASucceededStepIntoARepairableFailure)
{
    Policy over; over.maxTriangles = 100;
    exec->scripted["verify_asset"] << okText(verdictJson(verifyProbe(goodProbe(), over)))      // after generate: 5000 > 100
                                   << okText(verdictJson(Result{}));                           // after decimate: pass
    planner->replies << plan({{"generate_mesh_from_image", {{"prompt", "ogre"}}}})
                     << replan({{"decimate_mesh", {{"target_tris", 100}}}});
    ASSERT_TRUE(m->startTask("make an ogre under 100 triangles"));
    ASSERT_TRUE(pump(m));
    EXPECT_EQ(m->state(), AIAgent::State::Completed) << m->lastSummary().toStdString();
    EXPECT_EQ(exec->calls, QStringList({"agent_status", "generate_mesh_from_image", "verify_asset", "decimate_mesh", "verify_asset"}));
    EXPECT_EQ(m->plan().steps[0].status, AIAgent::Step::Repaired);
    EXPECT_TRUE(planner->userPrompts.last().contains("failed an objective check"));
    EXPECT_TRUE(planner->userPrompts.last().contains("triangle_budget"));
    const AIAgent::TaskStats st = m->stats();
    EXPECT_EQ(st.verifications, 2);
    EXPECT_EQ(st.verifyFailures, 1);
    EXPECT_EQ(st.worstVerdict, "retryable_failure");
    EXPECT_EQ(st.replans, 1);
    EXPECT_EQ(st.executedTools.size(), 2) << "only the decimate and the first generate succeeded";
    // the policy asked of the tool came from the request text
    EXPECT_EQ(exec->callArgs[2].value("policy").toObject().value("maxTriangles").toInt(), 100);
}

TEST_F(V3Fixture, AToolErrorFromTheVerifierIsNotAPass)
{
    exec->scripted["verify_asset"] << errText("verify blew up") << okText(verdictJson(Result{}));
    planner->replies << plan({{"generate_mesh_from_image", {{"prompt", "ogre"}}}})
                     << replan({{"generate_mesh_from_image", {{"prompt", "ogre 2"}}}});
    ASSERT_TRUE(m->startTask("make an ogre"));
    ASSERT_TRUE(pump(m));
    EXPECT_GE(m->stats().verifyFailures, 1);
    EXPECT_EQ(m->plan().steps[0].status, AIAgent::Step::Repaired);
}

TEST_F(V3Fixture, VerifyTargetsTheEntityTheStepActedOn)
{
    planner->replies << plan({{"decimate_mesh", {{"target_tris", 100}, {"entity_name", "Goblin"}}}});
    ASSERT_TRUE(m->startTask("decimate the goblin"));
    ASSERT_TRUE(pump(m));
    int verifyIdx = exec->calls.indexOf("verify_asset");
    ASSERT_GE(verifyIdx, 0);
    EXPECT_EQ(exec->callArgs[verifyIdx].value("entity_name").toString(), "Goblin");
}

TEST_F(V3Fixture, AFailedAttemptIsStillRecordedAsAttempted)
{
    exec->scripted["decimate_mesh"] << errText("Error: not found") << errText("Error: not found");
    planner->replies << plan({{"decimate_mesh", {{"target_tris", 100}}}}) << replan({});
    m->startTask("decimate it");
    pump(m);
    EXPECT_TRUE(m->stats().attemptedTools.contains("decimate_mesh"));
    EXPECT_FALSE(m->stats().executedTools.contains("decimate_mesh"));
}

TEST_F(V3Fixture, WarningsAnnotateTheObservationButNeverFailTheStep)
{
    QJsonObject probe = goodProbe(); probe["hasNormals"] = false;
    exec->scripted["verify_asset"] << okText(verdictJson(verifyProbe(probe, Policy{})));
    planner->replies << plan({{"generate_mesh_from_image", {{"prompt", "crate"}}}});
    ASSERT_TRUE(m->startTask("make a crate"));
    ASSERT_TRUE(pump(m));
    EXPECT_EQ(m->state(), AIAgent::State::Completed);
    EXPECT_FALSE(m->observations()[0].warnings.isEmpty());
    EXPECT_EQ(m->stats().verifyWarnings, 1);
}

TEST_F(V3Fixture, VerificationCanBeSwitchedOff)
{
    m->setVerificationEnabled(false);
    planner->replies << plan({{"generate_mesh_from_image", {{"prompt", "crate"}}}});
    ASSERT_TRUE(m->startTask("make a crate"));
    ASSERT_TRUE(pump(m));
    EXPECT_FALSE(exec->calls.contains("verify_asset"));
}

TEST_F(V3Fixture, LowMemoryReleasesTheChatModelAroundTheSpecialistAndKeepsTaskState)
{
    auto host = std::make_unique<FakeHost>();
    FakeHost* h = host.get();
    m->setLifecycleHost(std::move(host));
    m->lifecycle().setPolicy({12000});
    exec->onCall = [&](const QString& name) {
        if (name == "generate_mesh_from_image") EXPECT_FALSE(h->loaded) << "released before the specialist runs";
        if (name == "decimate_mesh") EXPECT_TRUE(h->loaded) << "restored before the next step plans/runs";
    };
    planner->replies << plan({{"generate_mesh_from_image", {{"prompt", "ogre"}}}, {"decimate_mesh", {{"target_tris", 5000}}}});
    ASSERT_TRUE(m->startTask("make an ogre then reduce it"));
    ASSERT_TRUE(pump(m));
    EXPECT_EQ(m->state(), AIAgent::State::Completed);
    EXPECT_EQ(h->log, QStringList({"unload", "reload:qwen-vl-8b"}));
    EXPECT_EQ(m->stats().modelSwaps, 1);
    EXPECT_EQ(m->plan().steps.size(), 2) << "the plan survived the swap";
    EXPECT_EQ(m->plan().steps[1].status, AIAgent::Step::Succeeded);
    EXPECT_TRUE(m->memoryStatus().contains("Memory budget"));
}

TEST_F(V3Fixture, ReloadFailureFailsTheTaskWithAClearMessage)
{
    auto host = std::make_unique<FakeHost>();
    host->reloadOk = false;
    m->setLifecycleHost(std::move(host));
    m->lifecycle().setPolicy({12000});
    planner->replies << plan({{"generate_mesh_from_image", {{"prompt", "ogre"}}}});
    ASSERT_TRUE(m->startTask("make an ogre"));
    ASSERT_TRUE(pump(m));
    EXPECT_EQ(m->state(), AIAgent::State::Failed);
    EXPECT_TRUE(m->lastError().contains("Could not reload"));
}

TEST_F(V3Fixture, AmpleMemoryNeverSwaps)
{
    auto host = std::make_unique<FakeHost>();
    FakeHost* h = host.get();
    m->setLifecycleHost(std::move(host));
    m->lifecycle().setPolicy({64000});
    planner->replies << plan({{"generate_mesh_from_image", {{"prompt", "ogre"}}}});
    ASSERT_TRUE(m->startTask("make an ogre"));
    ASSERT_TRUE(pump(m));
    EXPECT_TRUE(h->log.isEmpty());
    EXPECT_EQ(m->stats().modelSwaps, 0);
}

TEST_F(V3Fixture, VisionRejectsAnUnsuitableReferenceAndTheTaskRegeneratesIt)
{
    exec->vision = true;
    exec->scripted["inspect_image"]
        << okText(QString("{\"available\":true,\"verification\":%1}").arg(verdictJson(AIVisualInspection::toVerifyResult({AIVisualInspection::parseOutcome(AIVisualInspection::VisualCheck::ReferenceSuitability, "{\"pass\":false,\"issues\":[\"feet cropped\"]}")}, true))))
        << okText(QString("{\"available\":true,\"verification\":%1}").arg(verdictJson(AIVisualInspection::toVerifyResult({AIVisualInspection::parseOutcome(AIVisualInspection::VisualCheck::ReferenceSuitability, "{\"pass\":true}")}, true))));
    planner->replies << plan({{"generate_reference_image", {{"prompt", "ogre"}}}})
                     << replan({{"generate_reference_image", {{"prompt", "ogre, full body, feet visible"}}}});
    ASSERT_TRUE(m->startTask("generate a reference image of an ogre"));
    ASSERT_TRUE(pump(m));
    EXPECT_TRUE(m->visualInspectionAvailable());
    EXPECT_EQ(m->state(), AIAgent::State::Completed) << m->lastSummary().toStdString();
    EXPECT_EQ(exec->calls.count("inspect_image"), 2);
    EXPECT_EQ(m->stats().visualChecks, 2);
    EXPECT_EQ(m->stats().verifyFailures, 1);
    EXPECT_TRUE(planner->userPrompts.last().contains("visual check failed"));
    EXPECT_TRUE(planner->userPrompts.last().contains("feet cropped"));
}

TEST_F(V3Fixture, WithoutAVisionModelTheVisualStepIsSkippedNotFailed)
{
    exec->vision = false;
    planner->replies << plan({{"generate_reference_image", {{"prompt", "ogre"}}}});
    ASSERT_TRUE(m->startTask("generate a reference image of an ogre"));
    ASSERT_TRUE(pump(m));
    EXPECT_FALSE(m->visualInspectionAvailable());
    EXPECT_TRUE(m->visualInspectionStatus().contains("test"));
    EXPECT_EQ(m->state(), AIAgent::State::Completed);
    EXPECT_FALSE(exec->calls.contains("inspect_image"));
    EXPECT_EQ(m->stats().visualSkipped, 1);
}

TEST_F(V3Fixture, CharacterRecipeIsInjectedAndAdaptsToVision)
{
    exec->vision = true;
    planner->replies << plan({{"get_scene_info", {}}});
    ASSERT_TRUE(m->startTask("Create a cartoon ogre character for a game, rig it and add an idle animation"));
    ASSERT_TRUE(pump(m));
    ASSERT_FALSE(planner->systemPrompts.isEmpty());
    EXPECT_TRUE(planner->systemPrompts.first().contains("Workflow guide for a game character"));
    EXPECT_TRUE(planner->systemPrompts.first().contains("reference_suitability"));
    EXPECT_TRUE(planner->systemPrompts.first().contains("generate_reference_image")) << "recipe tools are pinned into the tool list";

    AIAgentManager::kill();
    SetUp();
    exec->vision = false;
    planner->replies << plan({{"get_scene_info", {}}});
    ASSERT_TRUE(m->startTask("Create a cartoon ogre character for a game, rig it and add an idle animation"));
    ASSERT_TRUE(pump(m));
    EXPECT_FALSE(planner->systemPrompts.first().contains("reference_suitability"));
    EXPECT_TRUE(planner->systemPrompts.first().contains("no vision model"));
}

TEST_F(V3Fixture, StatsCountInvalidCallsAndRetries)
{
    exec->scripted["auto_rig"] << errText("transient failure") << okText("ok");
    planner->replies << plan({{"auto_rig", {{"nope", 1}}}, {"decimate_mesh", {{"target_tris", "abc"}}}})
                     << replan({{"decimate_mesh", {{"target_tris", 1000}}}});
    ASSERT_TRUE(m->startTask("rig it and reduce it"));
    ASSERT_TRUE(pump(m));
    const AIAgent::TaskStats st = m->stats();
    EXPECT_GE(st.invalidCalls, 1);
    EXPECT_GE(st.steps, 1);
    EXPECT_TRUE(st.toJson().contains("wallMs"));
}
