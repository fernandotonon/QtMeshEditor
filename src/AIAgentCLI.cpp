#include "AIAgentCLI.h"

#include "AIAgentManager.h"
#include "AIAgentWorkflows.h"
#include "AIVisualInspection.h"
#include "AssetBatch.h"
#include "CLIPipeline.h"
#include "LLMManager.h"
#include "Manager.h"
#include "MCPServer.h"
#include "SelectionSet.h"
#include "SentryReporter.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTimer>

namespace {

void out(const QString& s) { CLIPipeline::writeOutput(s); }
void errLine(const QString& s) { out(QStringLiteral("Error: %1\n").arg(s)); }
QString json(const QJsonObject& o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Indented)); }

bool readJsonFile(const QString& path, QJsonObject* o, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { *error = QStringLiteral("cannot read %1").arg(path); return false; }
    const QJsonDocument d = QJsonDocument::fromJson(f.readAll());
    if (!d.isObject()) { *error = QStringLiteral("%1 is not a JSON object").arg(path); return false; }
    *o = d.object();
    return true;
}

bool writeFile(const QString& path, const QByteArray& data)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(data);
    return f.commit();
}

// ------------------------------------------------------------ agent-bench

const char* kBenchUsage =
    "Usage:\n"
    "  qtmesh agent-bench --list [--category C] [--json]\n"
    "  qtmesh agent-bench --compare report_a.json report_b.json [--json]\n"
    "  qtmesh agent-bench --run [--model NAME] [--cases id,id | --category C] [--report out.json] [--timeout SEC]\n"
    "\n"
    "Benchmark suite for local orchestrator models: runs the agent on a fixed set of tasks and records\n"
    "completion, steps, invalid tool calls, retries, replans, wall time, model-swap time, verification\n"
    "outcome and whether a confirmation was needed. Cases that need real asset files are reported as\n"
    "skipped when the runner cannot provide them. Compare two reports to pick a model.\n";

bool loadModel(const QString& requested, QString* error)
{
    LLMManager* llm = LLMManager::instance();
    llm->scanForModels();
    QString chosen = requested;
    if (chosen.isEmpty()) chosen = llm->lastModelName();
    if (chosen.isEmpty() && !llm->availableModels().isEmpty()) chosen = llm->availableModels().first();
    if (chosen.isEmpty()) { *error = QStringLiteral("no LLM model found in %1 (pass --model)").arg(llm->modelsDirectory()); return false; }
    if (llm->isModelLoaded() && llm->currentModelName() == chosen) return true;
    QEventLoop loop;
    bool done = false, ok = false;
    QString why;
    QObject::connect(llm, &LLMManager::modelLoadCompleted, &loop, [&](const QString&) { done = ok = true; loop.quit(); });
    QObject::connect(llm, &LLMManager::modelLoadError, &loop, [&](const QString& e) { done = true; why = e; loop.quit(); });
    llm->loadModel(chosen);
    if (!done) {
        QTimer::singleShot(180000, &loop, [&] { why = QStringLiteral("timed out"); loop.quit(); });
        loop.exec();
    }
    if (!ok || !llm->isModelLoaded()) { *error = QStringLiteral("failed to load '%1': %2").arg(chosen, why); return false; }
    return true;
}

void prepareScene(MCPServer& srv, const AIAgentWorkflows::Case& c)
{
    // every case starts from a clean scene + selection, so results do not depend on case order
    SelectionSet::getSingleton()->clear();
    Manager::getSingleton()->destroyAllUserRootNodes();
    // build the fixture
    if (c.fixture == QLatin1String("primitives")) {
        srv.callTool(QStringLiteral("create_primitive"), {{"type", "sphere"}, {"name", "Sphere"}});
        srv.callTool(QStringLiteral("create_primitive"), {{"type", "cube"}, {"name", "Cube"}});
        srv.callTool(QStringLiteral("create_primitive"), {{"type", "plane"}, {"name", "Plane"}});
    }
}

int benchRun(const QStringList& args)
{
    using namespace AIAgentWorkflows;
    QString model, report, category;
    QStringList only;
    int timeoutSec = 300;
    for (int i = 0; i < args.size(); ++i) {
        if (args[i] == "--model" && i + 1 < args.size()) model = args[++i];
        else if (args[i] == "--report" && i + 1 < args.size()) report = args[++i];
        else if (args[i] == "--category" && i + 1 < args.size()) category = args[++i];
        else if (args[i] == "--cases" && i + 1 < args.size()) only = args[++i].split(',', Qt::SkipEmptyParts);
        else if (args[i] == "--timeout" && i + 1 < args.size()) timeoutSec = args[++i].toInt();
    }
    QString error;
    // scene cases call create_primitive/get_scene_info, which need a live Ogre scene
    if (!CLIPipeline::initOgreHeadless()) { errLine(QStringLiteral("cannot initialise the headless renderer")); return 1; }
    if (!loadModel(model, &error)) { errLine(error); return 1; }
    MCPServer server;
    AIAgentManager::kill();
    AIAgentManager* agent = AIAgentManager::instance();
    agent->setExecutor(std::make_shared<McpToolExecutor>(&server));
    agent->setTrustedModeTransient(true);   // a benchmark cannot answer prompts; confirmations are still counted; NOT persisted
    agent->refreshVisualStatus();

    Report rep;
    rep.model = LLMManager::instance()->currentModelName();
    rep.timestamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    rep.visionAvailable = agent->visualInspectionAvailable();
    for (const Case& c : cases()) {
        if (!only.isEmpty() && !only.contains(c.id)) continue;
        if (!category.isEmpty() && c.category != category) continue;
        Metrics m;
        m.caseId = c.id; m.category = c.category;
        if (c.fixture == QLatin1String("mesh")) {
            m.finalState = QStringLiteral("skipped");
            rep.results << m;
            out(QStringLiteral("  %1: skipped (needs asset files)\n").arg(c.id));
            continue;
        }
        prepareScene(server, c);
        agent->clearHistory();
        QElapsedTimer t; t.start();
        bool finished = false, ok = false;
        const QMetaObject::Connection conn = QObject::connect(agent, &AIAgentManager::taskFinished, [&](bool success, const QString&) { finished = true; ok = success; });
        if (!agent->startTask(c.prompt)) {
            QObject::disconnect(conn);
            m.finalState = QStringLiteral("failed");
            rep.results << m;
            continue;
        }
        // The deadline is a timer, not a loop condition: a synchronous specialist call pumps events
        // from inside the tool, so only a timer can cancel it at the deadline.
        bool timedOut = false;
        QTimer deadline;
        deadline.setSingleShot(true);
        QObject::connect(&deadline, &QTimer::timeout, [&] { timedOut = true; agent->cancel(); });
        deadline.start(int(timeoutSec * 1000LL));
        while (!finished) QCoreApplication::processEvents(QEventLoop::AllEvents, 50);   // cancel() finishes the task
        deadline.stop();
        QObject::disconnect(conn);
        if (timedOut) m.finalState = QStringLiteral("timeout");
        else m.finalState = AIAgent::stateName(agent->state());
        const AIAgent::TaskStats st = agent->stats();
        m.completed = finished && ok && !timedOut;
        m.steps = st.steps; m.invalidCalls = st.invalidCalls; m.retries = st.retries; m.replans = st.replans;
        m.wallMs = t.elapsed(); m.modelSwapMs = st.modelSwapMs; m.verification = st.worstVerdict;
        m.humanIntervention = st.confirmations > 0; m.executedTools = st.executedTools;
        m.success = evaluate(c, m.completed, c.expectFailure ? st.attemptedTools : m.executedTools, &m.visualSkipped, rep.visionAvailable)
                    && (!c.expectFailure || !timedOut);   // a timeout is not a clean expected failure
        rep.results << m;
        out(QStringLiteral("  %1: %2 (%3 steps, %4 ms)%5\n").arg(c.id, m.success ? "ok" : "FAIL").arg(m.steps).arg(m.wallMs).arg(m.visualSkipped ? " [visual skipped]" : ""));
        SentryReporter::addBreadcrumb("ai.agent.bench", QStringLiteral("%1 %2").arg(c.id, m.success ? "ok" : "fail"));
    }
    AIAgentManager::kill();
    const QJsonObject doc = rep.toJson();
    if (!report.isEmpty() && !writeFile(report, QJsonDocument(doc).toJson(QJsonDocument::Indented))) { errLine(QStringLiteral("cannot write %1").arg(report)); return 1; }
    out(json(rep.summary()));
    return 0;
}

} // namespace

namespace AIAgentCLI {

int runBench(int argc, char* argv[])
{
    using namespace AIAgentWorkflows;
    QStringList args;
    for (int i = 2; i < argc; ++i) args << QString::fromUtf8(argv[i]);
    if (args.isEmpty() || args.contains("--help") || args.contains("-h")) { out(QString::fromLatin1(kBenchUsage)); return args.isEmpty() ? 2 : 0; }
    const bool asJson = args.contains("--json");

    if (args.contains("--list")) {
        QString category;
        const int ci = args.indexOf("--category");
        if (ci >= 0 && ci + 1 < args.size()) category = args[ci + 1];
        QJsonArray arr;
        for (const Case& c : cases()) {
            if (!category.isEmpty() && c.category != category) continue;
            if (asJson) arr.append(QJsonObject{{"id", c.id}, {"category", c.category}, {"prompt", c.prompt}, {"needsVision", c.needsVision},
                                               {"expectFailure", c.expectFailure}, {"fixture", c.fixture},
                                               {"expectTools", QJsonArray::fromStringList(c.expectTools)}});
            else out(QStringLiteral("%1\t%2\t%3%4\n").arg(c.id, c.category, c.prompt, c.needsVision ? "  [vision]" : ""));
        }
        if (asJson) out(json(QJsonObject{{"cases", arr}}));
        return 0;
    }
    const int cmp = args.indexOf("--compare");
    if (cmp >= 0) {
        if (cmp + 2 >= args.size()) { errLine("--compare needs two report files"); return 2; }
        QJsonObject a, b;
        QString err;
        if (!readJsonFile(args[cmp + 1], &a, &err) || !readJsonFile(args[cmp + 2], &b, &err)) { errLine(err); return 1; }
        const Report ra = Report::fromJson(a), rb = Report::fromJson(b);
        out(asJson ? json(compare(ra, rb)) : compareText(ra, rb));
        return 0;
    }
    if (args.contains("--run")) return benchRun(args);
    errLine("expected --list, --compare or --run");
    return 2;
}

// ------------------------------------------------------------ batch-assets

namespace {
const char* kBatchUsage =
    "Usage:\n"
    "  qtmesh batch-assets <source_folder> -o <output_folder> --plan [--max-triangles N] [--animations idle,walk,run] [--no-rig] [--format glb|fbx] [--json]\n"
    "  qtmesh batch-assets --status <manifest.json> [--json]\n"
    "\n"
    "Scans a folder of source images, classifies each (character / creature / prop / environment / uncertain), detects\n"
    "duplicates, and writes the resumable batch manifest with the per-asset pipeline. --status summarises a manifest\n"
    "(completed / needs_review / failed). Execution needs the editor's scene and models: run it from the GUI or the MCP\n"
    "server with the `batch_assets` tool, which reuses and updates this same manifest.\n";
} // namespace

int runBatch(int argc, char* argv[])
{
    using namespace AssetBatch;
    QStringList args;
    for (int i = 2; i < argc; ++i) args << QString::fromUtf8(argv[i]);
    if (args.isEmpty() || args.contains("--help") || args.contains("-h")) { out(QString::fromLatin1(kBatchUsage)); return args.isEmpty() ? 2 : 0; }
    const bool asJson = args.contains("--json");

    const int st = args.indexOf("--status");
    if (st >= 0) {
        if (st + 1 >= args.size()) { errLine("--status needs a manifest path"); return 2; }
        Manifest m;
        QString err;
        if (!Manifest::load(args[st + 1], &m, &err)) { errLine(err); return 1; }
        const QJsonObject s = m.summary();
        if (asJson) { out(json(s)); return 0; }
        out(QStringLiteral("%1: %2 assets — %3 completed, %4 needs review, %5 failed, %6 pending, %7 duplicates\n")
                .arg(m.project).arg(s.value("total").toInt()).arg(s.value("completed").toInt()).arg(s.value("needsReview").toInt())
                .arg(s.value("failed").toInt()).arg(s.value("pending").toInt()).arg(s.value("duplicates").toInt()));
        for (const QJsonValue& v : s.value("review").toArray())
            out(QStringLiteral("  review: %1 — %2\n").arg(v.toObject().value("source").toString(), v.toObject().value("reasons").toArray().first().toString()));
        for (const QJsonValue& v : s.value("failures").toArray())
            out(QStringLiteral("  failed: %1 — %2\n").arg(v.toObject().value("source").toString(), v.toObject().value("reasons").toArray().first().toString()));
        return 0;
    }

    QString src, outDir;
    Requirements req;
    for (int i = 0; i < args.size(); ++i) {
        if ((args[i] == "-o" || args[i] == "--output") && i + 1 < args.size()) outDir = args[++i];
        else if (args[i] == "--max-triangles" && i + 1 < args.size()) req.maxTriangles = args[++i].toInt();
        else if (args[i] == "--animations" && i + 1 < args.size()) req.animations = args[++i].split(',', Qt::SkipEmptyParts);
        else if (args[i] == "--format" && i + 1 < args.size()) req.exportFormat = args[++i];
        else if (args[i] == "--no-rig") req.rig = false;
        else if (args[i] == "--no-visual-qa") req.visualQa = false;
        else if (!args[i].startsWith('-') && src.isEmpty()) src = args[i];
    }
    if (src.isEmpty() || !QDir(src).exists()) { errLine(QStringLiteral("source folder not found: %1").arg(src)); return 2; }
    if (outDir.isEmpty()) { errLine("-o <output_folder> is required"); return 2; }
    if (!args.contains("--plan")) { errLine("the CLI only plans (--plan); run the batch from the editor via the batch_assets MCP tool"); return 2; }

    const QString manifestPath = QDir(outDir).filePath("batch_manifest.json");
    Manifest previous;
    QString err;
    const bool havePrev = QFileInfo::exists(manifestPath) && Manifest::load(manifestPath, &previous, &err);
    Manifest m = buildManifest(src, outDir, req, havePrev ? &previous : nullptr);
    struct NullRunner : StageRunner { StageResult run(const Asset&, const StageDef&, const QString&) override { return {}; } } runner;
    RunOptions opt;
    opt.dryRun = true;
    const QJsonObject summary = AssetBatch::run(m, runner, opt);
    if (!m.save(manifestPath, &err)) { errLine(err); return 1; }
    if (asJson) { QJsonObject o = m.toJson(); o["summary"] = summary; out(json(o)); return 0; }
    out(QStringLiteral("%1 asset(s) planned → %2\n").arg(m.assets.size()).arg(manifestPath));
    for (const Asset& a : m.assets) {
        QStringList stages;
        for (const StageState& s : a.stages) stages << s.id;
        out(QStringLiteral("  %1  [%2 %3%]%4  %5\n").arg(a.source, typeName(a.type)).arg(qRound(a.typeConfidence * 100))
                .arg(a.duplicateOf.isEmpty() ? QString() : QStringLiteral("  duplicate of %1").arg(a.duplicateOf), stages.join(" → ")));
    }
    return 0;
}

} // namespace AIAgentCLI
