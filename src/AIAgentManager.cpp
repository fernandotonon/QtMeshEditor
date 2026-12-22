#include "AIAgentManager.h"

#include "AIAgentWorkflows.h"
#include "ImageTo3D/RodinPredictor.h"
#include "AIVisualInspection.h"
#include "LLMManager.h"
#include "MCPServer.h"
#include "SentryReporter.h"
#include "UndoManager.h"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUndoStack>

using namespace AIAgent;

namespace {
constexpr const char* kTrustedModeKey = "ai/agentTrustedMode";
constexpr const char* kRecommendedModel = "Qwen 3.5 4B Q4_K_M";

/// LLMManager-backed planner. Forwards LLMManager's generation signals only
/// while it has an outstanding request, so a material-generation run by
/// another component never lands in the agent.
class LlmPlannerBackend : public AgentPlannerBackend
{
public:
    explicit LlmPlannerBackend(QObject* parent) : AgentPlannerBackend(parent)
    {
        auto* llm = LLMManager::instance();
        connect(llm, &LLMManager::generationCompleted, this, [this](const QString& t) {
            if (consumeStale()) return;
            if (!m_pending) return;
            m_pending = false;
            emit completed(t);
        });
        connect(llm, &LLMManager::generationError, this, [this](const QString& e) {
            if (consumeStale()) return;
            if (!m_pending) return;
            m_pending = false;
            emit failed(e);
        });
        connect(llm, &LLMManager::generationStopped, this, [this]() {
            if (consumeStale()) return;
            if (!m_pending) return;
            m_pending = false;
            emit stopped();
        });
    }
    bool available() const override { return LLMManager::instance()->isModelLoaded(); }
    QString modelName() const override { return LLMManager::instance()->currentModelName(); }
    void request(const QString& systemPrompt, const QString& userPrompt, int maxTokens) override
    {
        m_pending = true;
        LLMManager::instance()->generateText(systemPrompt, userPrompt, maxTokens);
    }
    void stop() override
    {
        if (!m_pending) return;
        // The cancelled request still resolves later (stopped/completed/error). Generations are
        // serial, so that signal arrives BEFORE any newer request's: count it as stale so it
        // can never be attributed to the next task.
        m_pending = false;
        ++m_stale;
        LLMManager::instance()->stopGeneration();
    }
    bool pending() const override { return m_pending; }
    int contextTokens() const override
    {
        auto* llm = LLMManager::instance();
        return llm->effectiveContextSize() > 0 ? llm->effectiveContextSize() : llm->contextSize();
    }
private:
    bool consumeStale()
    {
        if (m_stale <= 0) return false;
        --m_stale;
        return true;
    }
    bool m_pending = false;
    int  m_stale = 0;   ///< cancelled requests whose terminal signal has not arrived yet
};

/// LLMManager as the lifecycle host: the chat model is the orchestrator.
class LlmLifecycleHost : public AIModelLifecycle::Host
{
public:
    bool orchestratorLoaded() const override { return LLMManager::instance()->isModelLoaded(); }
    QString orchestratorName() const override { return LLMManager::instance()->currentModelName(); }
    qint64 orchestratorMB() const override
    {
        // The GGUF size plus runtime/KV overhead is a good resident-memory estimate.
        const QString name = LLMManager::instance()->currentModelName();
        const qint64 bytes = QFileInfo(LLMManager::instance()->getModelFilePath(name)).size();
        return bytes > 0 ? bytes * 12 / 10 / (1024 * 1024) : 0;
    }
    bool unloadOrchestrator() override
    {
        // never pull the model out from under a generation another feature started
        if (LLMManager::instance()->isGenerating()) return false;
        LLMManager::instance()->unloadModel();
        return true;
    }
    bool reloadOrchestrator(const QString& name) override
    {
        auto* llm = LLMManager::instance();
        if (llm->isModelLoaded()) return true;
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        const auto c1 = QObject::connect(llm, &LLMManager::modelLoadCompleted, &loop, &QEventLoop::quit);
        const auto c2 = QObject::connect(llm, &LLMManager::modelLoadError, &loop, &QEventLoop::quit);
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        timeout.start(180000);
        llm->loadModel(name);
        if (!llm->isModelLoaded()) loop.exec();
        QObject::disconnect(c1);
        QObject::disconnect(c2);
        return llm->isModelLoaded();
    }
};
} // namespace

// ---------------------------------------------------------------------------
// McpToolExecutor

McpToolExecutor::McpToolExecutor(MCPServer* server) : m_server(server)
{
    // A heavy tool (image → 3D) runs synchronously on the main thread and
    // reports its stages as it goes; relay them to the manager so the chat
    // panel can draw a progress bar instead of looking frozen.
    if (server)
        QObject::connect(server, &MCPServer::toolProgress, AIAgentManager::instance(),
                         [](const QString&, const QString& stage, int done, int total) {
                             AIAgentManager::instance()->reportToolProgress(stage, done, total);
                         });
}
McpToolExecutor::~McpToolExecutor() = default;

QJsonArray McpToolExecutor::toolList()
{
    return m_server ? m_server->buildToolsList() : QJsonArray{};
}

void McpToolExecutor::cancelRunningTool()
{
    if (m_server) m_server->requestToolCancel();
}

QJsonObject McpToolExecutor::callTool(const QString& name, const QJsonObject& args)
{
    if (!m_server) return QJsonObject{{"isError", true},
        {"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", "Error: MCP server not available"}}}}};
    return m_server->callTool(name, args);
}

// ---------------------------------------------------------------------------

AIAgentManager* AIAgentManager::s_instance = nullptr;

AIAgentManager* AIAgentManager::instance()
{
    if (!s_instance) s_instance = new AIAgentManager();
    return s_instance;
}

AIAgentManager* AIAgentManager::qmlInstance(QQmlEngine* engine, QJSEngine* scriptEngine)
{
    Q_UNUSED(engine); Q_UNUSED(scriptEngine);
    auto* inst = instance();
    QQmlEngine::setObjectOwnership(inst, QQmlEngine::CppOwnership);
    return inst;
}

void AIAgentManager::kill()
{
    delete s_instance;
    s_instance = nullptr;
}

AIAgentManager::AIAgentManager(QObject* parent) : QObject(parent)
{
    QSettings settings;
    m_trustedMode = settings.value(QLatin1String(kTrustedModeKey), false).toBool();
}

AIAgentManager::~AIAgentManager()
{
    closeUndoGroup();
}

void AIAgentManager::setExecutor(std::shared_ptr<AgentToolExecutor> executor)
{
    m_executor = std::move(executor);
    m_registry = AICapabilityRegistry(m_executor ? m_executor->toolList() : QJsonArray{});
}

void AIAgentManager::setPlanner(AgentPlannerBackend* planner)
{
    if (m_planner) { m_planner->disconnect(this); m_planner->deleteLater(); }
    m_planner = planner;
    if (!m_planner) return;
    m_planner->setParent(this);
    connect(m_planner, &AgentPlannerBackend::completed, this, &AIAgentManager::onPlannerCompleted);
    connect(m_planner, &AgentPlannerBackend::failed,    this, &AIAgentManager::onPlannerFailed);
    connect(m_planner, &AgentPlannerBackend::stopped,   this, &AIAgentManager::onPlannerStopped);
}

void AIAgentManager::ensurePlanner()
{
    if (!m_planner) setPlanner(new LlmPlannerBackend(this));
    if (!m_lifecycleHost) {
        setLifecycleHost(std::make_unique<LlmLifecycleHost>());
        qint64 override = qEnvironmentVariableIntValue("QTMESH_AI_MEMORY_BUDGET_MB");
        if (override <= 0) override = QSettings().value(QStringLiteral("ai/memoryBudgetMB"), 0).toLongLong();
        m_lifecycle.setPolicy(AIModelLifecycle::MemoryPolicy::forPhysicalMemory(AIModelLifecycle::physicalMemoryMB(), override));
    }
}

void AIAgentManager::setLifecycleHost(std::unique_ptr<AIModelLifecycle::Host> host)
{
    m_lifecycleHost = std::move(host);
    m_lifecycle.setHost(m_lifecycleHost.get());
}

QString AIAgentManager::memoryStatus() const
{
    const QJsonObject d = m_lifecycle.diagnostics();
    QString s = QStringLiteral("Memory budget %1 GB").arg(d.value("budgetMB").toDouble() / 1024.0, 0, 'f', 1);
    if (d.value("orchestratorLoaded").toBool())
        s += QStringLiteral(" · chat model %1 GB resident").arg(d.value("orchestratorMB").toDouble() / 1024.0, 0, 'f', 1);
    else if (d.value("released").toBool())
        s += QStringLiteral(" · chat model released for a specialist");
    if (d.value("swaps").toInt() > 0) s += QStringLiteral(" · %1 swap(s)").arg(d.value("swaps").toInt());
    return s;
}

void AIAgentManager::refreshVisualStatus()
{
    bool avail = false;
    QString status = QStringLiteral("Visual inspection: unavailable — no vision tool in this build");
    if (m_executor && m_registry.hasTool(QStringLiteral("agent_status"))) {
        const QJsonObject res = m_executor->callTool(QStringLiteral("agent_status"), {});
        if (!res.value("isError").toBool()) {
            const QString text = res.value("content").toArray().first().toObject().value("text").toString();
            const QJsonObject o = QJsonDocument::fromJson(text.toUtf8()).object().value("visual").toObject();
            avail = o.value("available").toBool();
            status = o.value("status").toString(status);
        }
    }
    if (avail == m_visualAvailable && status == m_visualStatus) return;
    m_visualAvailable = avail;
    m_visualStatus = status;
    emit visualStatusChanged();
}

AIAgent::TaskStats AIAgentManager::stats() const
{
    TaskStats s = m_stats;
    if (!m_finalStatsFrozen) {
        // live view while the task runs
        s.wallMs = m_taskTimer.isValid() ? m_taskTimer.elapsed() : 0;
        s.replans = m_replans;
    }
    return s;
}

void AIAgentManager::setTrustedMode(bool on)
{
    if (m_trustedMode == on) return;
    m_trustedMode = on;
    QSettings settings;
    settings.setValue(QLatin1String(kTrustedModeKey), on);
    SentryReporter::addBreadcrumb("ai.agent.confirm", on ? "trusted mode ON" : "trusted mode OFF");
    emit trustedModeChanged();
}

void AIAgentManager::clearHistory()
{
    m_history.clear();
    m_touchedObjects.clear();
}

QString AIAgentManager::traceLogPath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/ai_agent");
    return dir + QStringLiteral("/last_task.log");
}

void AIAgentManager::trace(const QString& kind, const QString& text)
{
    const QString path = traceLogPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(m_traceFresh ? (QIODevice::WriteOnly | QIODevice::Truncate) : (QIODevice::WriteOnly | QIODevice::Append))) return;
    m_traceFresh = false;
    f.write(QStringLiteral("==== %1 ====\n%2\n\n").arg(kind, text.left(8000)).toUtf8());
}

// The last few turns + the objects they touched, compact enough for a small
// model: one line per turn, most recent last.
QString AIAgentManager::conversationContext() const
{
    if (m_history.isEmpty()) return {};
    QStringList lines{QStringLiteral("Previous tasks in this conversation (oldest first):")};
    const int from = qMax(0, m_history.size() - 6);
    for (int i = from; i < m_history.size(); ++i) {
        const Turn& t = m_history[i];
        QString line = QStringLiteral("- user asked: \"%1\" → %2").arg(t.request.left(160), t.outcome.left(200));
        if (!t.objects.isEmpty()) line += QStringLiteral(" [objects: %1]").arg(t.objects.mid(0, 6).join(", "));
        lines << line;
    }
    QStringList recent;
    for (int i = m_history.size() - 1; i >= 0 && recent.size() < 8; --i) {
        for (const QString& o : m_history[i].objects) {
            if (recent.size() >= 8) break;
            if (!recent.contains(o)) recent << o;
        }
    }
    if (!recent.isEmpty())
        lines << QStringLiteral("Objects from earlier turns (\"it\"/\"the model\" usually means the most recent): %1").arg(recent.join(", "));
    return lines.join('\n');
}

void AIAgentManager::noteTouchedObjects(const Step& step, const Observation& ob)
{
    static const char* const kKeys[] = {"entity_name", "mesh", "name", "node", "material", "output_path", "output", "path"};
    for (const char* k : kKeys) {
        const QString v = step.arguments[QLatin1String(k)].toString();
        if (!v.isEmpty() && !m_touchedObjects.contains(v)) m_touchedObjects << v;
    }
    for (const QString& a : ob.artifacts) if (!m_touchedObjects.contains(a)) m_touchedObjects << a;
}

bool AIAgentManager::plannerPending() const
{
    return m_planner && m_planner->pending();
}

QString AIAgentManager::recommendedModelName() const
{
    return QLatin1String(kRecommendedModel);
}

void AIAgentManager::reportToolProgress(const QString& stage, int done, int total)
{
    if (!busy()) return;   // a stray report from a non-agent tool run
    setStepProgress(stage, total > 0 ? qBound(0.0, double(done) / double(total), 1.0) : -1.0);
}

void AIAgentManager::setStepProgress(const QString& label, double fraction)
{
    if (m_stepProgressLabel == label && qFuzzyCompare(m_stepProgress + 2.0, fraction + 2.0)) return;
    m_stepProgressLabel = label;
    m_stepProgress = fraction;
    emit stepProgressChanged();
}

QString AIAgentManager::subjectFromGoal(const QString& goal)
{
    static const QStringList leading = {"create", "make", "generate", "build", "design", "model", "add", "spawn", "give",
                                        "me", "us", "a", "an", "the", "please", "new", "3d", "mesh", "of", "some"};
    static const QStringList trailing = {"scene", "model", "mesh", "please", "me", "for", "now", "3d", "object", "asset"};
    // compare words without their punctuation ("please." is still "please")
    static const QString punct = QStringLiteral(".!?,;:");
    const auto bare = [](QString w) { w = w.toLower(); while (!w.isEmpty() && punct.contains(w.back())) { w.chop(1); } return w; };
    QStringList words = goal.simplified().split(' ', Qt::SkipEmptyParts);
    while (!words.isEmpty() && leading.contains(bare(words.first()))) words.removeFirst();
    while (!words.isEmpty() && trailing.contains(bare(words.last()))) words.removeLast();
    // keep the user's punctuation out of an image prompt
    QString subject = words.join(' ');
    while (!subject.isEmpty() && punct.contains(subject.back())) subject.chop(1);
    return subject.isEmpty() ? goal.simplified() : subject;
}

QString AIAgentManager::repairMissingImageInput(AIAgent::Step& step, const QString& goal,
                                                const std::function<bool(const QString&)>& fileExists)
{
    if (step.tool != QLatin1String("generate_mesh_from_image")
        || RodinPredictor::isSubmission(step.tool, step.arguments)) return {};
    const QString image = step.arguments.value(QStringLiteral("image_path")).toString().trimmed();
    if (image.isEmpty()) return {};
    const bool exists = fileExists ? fileExists(image) : QFileInfo::exists(image);
    if (exists) return {};
    step.arguments.remove(QStringLiteral("image_path"));
    QString prompt = step.arguments.value(QStringLiteral("prompt")).toString().trimmed();
    if (prompt.isEmpty()) {
        prompt = subjectFromGoal(goal);
        step.arguments.insert(QStringLiteral("prompt"), prompt);
        return QStringLiteral("[generate_mesh_from_image] image '%1' does not exist — generating the image from the request instead: prompt \"%2\"")
            .arg(image, prompt);
    }
    return QStringLiteral("[generate_mesh_from_image] image '%1' does not exist — generating from the prompt \"%2\" alone").arg(image, prompt);
}

bool AIAgentManager::isRecommendedModelName(const QString& modelName)
{
    // Models known to hold a multi-step JSON tool protocol together: the
    // Qwen Instruct line at 4B+ (Qwen3 2507, Qwen 3.5/3.6/3.8, Qwen 4) and anything
    // 7B+/MoE. Substring match on the file/name the user loaded
    // (case-insensitive). Gemma 4 E2B/E4B are deliberately absent: small
    // edge models, not yet measured on the agent's protocol.
    static const QStringList markers = {
        "qwen3-4b-instruct", "qwen3-30b", "qwen2.5-7b", "qwen 2.5 7b", "qwen3 4b", "qwen3 30b",
        "qwen3.5-4b", "qwen 3.5 4b", "qwen3.5-9b", "qwen 3.5 9b", "qwen3.6", "qwen 3.6", "qwen3.8", "qwen 3.8", "qwen4", "qwen 4",
    };
    const QString n = modelName.toLower();
    for (const QString& m : markers) if (n.contains(m)) return true;
    // Size class 7B+: a whole number of billions, so "0.8b" is not "8b".
    static const QRegularExpression sizeRe(
        QStringLiteral("(?<![\\d.])(7|8|9|12|14|26|27|30|32|35|70)b(?![a-z])"));
    return sizeRe.match(n).hasMatch();
}

QVariantList AIAgentManager::planModel() const
{
    QVariantList out;
    for (int i = 0; i < m_plan.steps.size(); ++i) {
        const Step& s = m_plan.steps[i];
        out << QVariantMap{
            {"index", i}, {"tool", s.tool}, {"why", s.why},
            {"status", Step::statusName(s.status)}, {"error", s.error}, {"attempts", s.attempts},
        };
    }
    return out;
}

void AIAgentManager::setState(State s)
{
    if (m_state == s) return;
    m_state = s;
    emit stateChanged();
}

void AIAgentManager::say(const QString& text)     { emit chatMessage(QStringLiteral("assistant"), text, false); }
void AIAgentManager::sayTool(const QString& text) { emit chatMessage(QStringLiteral("tool"), text, true); }

// ---------------------------------------------------------------------------
// control

bool AIAgentManager::startTask(const QString& request)
{
    const QString goal = request.trimmed();
    if (goal.isEmpty()) return false;
    if (busy()) { say(QStringLiteral("A task is already running — cancel it first.")); return false; }
    if (!m_executor) { say(QStringLiteral("The tool server is not available.")); return false; }
    ensurePlanner();
    if (!m_planner->available()) {
        say(QStringLiteral("No AI model is loaded (AI → AI Model Settings). Recommended for multi-step tasks: %1.")
                .arg(recommendedModelName()));
        return false;
    }
    if (m_registry.isEmpty()) m_registry = AICapabilityRegistry(m_executor->toolList());

    m_plan = Plan{};
    m_plan.goal = goal;
    m_observations.clear();
    m_failureCounts.clear();
    m_intentTerms.clear();
    const bool confident = routeGoal();
    m_currentStep = -1; m_pendingIndex = -1; m_pendingReason.clear();
    m_replans = 0; m_plannerRetries = 0; m_replanFailedIndex = -1;
    m_cancelRequested = false; m_lastSummary.clear(); m_lastError.clear();
    m_touchedObjects.clear();
    m_traceFresh = true;
    m_stats = TaskStats{};
    m_finalStatsFrozen = false;
    m_taskTimer.start();
    if (!m_policyPinned) m_policy = AIAgentVerify::Policy::fromGoal(goal);
    refreshVisualStatus();
    emit planChanged(); emit confirmationChanged();
    trace(QStringLiteral("task"), goal);

    SentryReporter::addBreadcrumb("ai.agent.plan", QStringLiteral("task started (%1 routed capabilities, %2)")
                                      .arg(m_docCapabilities.size()).arg(confident ? "confident" : "asking intent"));
    if (confident || !m_intentKeywordsEnabled) requestPlan();
    else requestIntentKeywords();
    return true;
}

bool AIAgentManager::routeGoal(const QStringList& extraTerms)
{
    m_route = m_registry.route(m_plan.goal, extraTerms);
    m_docCapabilities = m_route.capabilities;
    // A known multi-step shape (#1007): pin the recipe's tools so shortlist pruning cannot hide one.
    const AIAgentWorkflows::Kind kind = AIAgentWorkflows::detect(m_plan.goal);
    for (const QString& tool : AIAgentWorkflows::recipeTools(kind, m_visualAvailable)) {
        if (!m_registry.hasTool(tool)) continue;
        const QString cap = AICapabilityRegistry::taxonomy().value(tool);
        if (cap.isEmpty()) continue;
        if (!m_docCapabilities.contains(cap)) m_docCapabilities << cap;
        bool present = false;
        for (const auto& sc : m_route.scores) present = present || sc.name == tool;
        if (!present) m_route.scores.push_back({tool, cap, m_route.bestScore + 1.0});
    }
    QStringList top;
    for (int i = 0; i < m_route.scores.size() && i < 6; ++i)
        top << QStringLiteral("%1(%2)").arg(m_route.scores[i].name).arg(m_route.scores[i].score, 0, 'f', 1);
    trace(QStringLiteral("route"), QStringLiteral("capabilities: %1\nlexicon added: %2\nextra terms: %3\ntop tools: %4\nconfident: %5")
                                       .arg(m_docCapabilities.join(", "), m_route.expandedTerms.join(' '), extraTerms.join(' '),
                                            top.join(", "), m_route.confident ? "yes" : "no"));
    return m_route.confident;
}

// The tool docs are English; the request may be anything. One short
// generation turns "cria um dragão vermelho" into "generate mesh, prompt,
// material colour" and the lexical router does the rest.
void AIAgentManager::requestIntentKeywords()
{
    setState(State::Planning);
    m_awaiting = Awaiting::Intent;
    const QString sys = QStringLiteral(
        "You translate a user's request for a 3D mesh editor into ENGLISH keywords naming the editor operations "
        "and objects involved. Reply with 3 to 8 comma-separated English keywords and nothing else. "
        "Examples: 'generate mesh, image prompt, vehicle' / 'material, colour, apply' / 'rig, skeleton, skin weights' / "
        "'export, glb' / 'load mesh, file' / 'transform, scale' / 'animation, walk, motion' / 'scene info'.");
    const QString user = QStringLiteral("Request: %1\nKeywords:").arg(m_plan.goal);
    trace(QStringLiteral("intent request"), user);
    m_planner->request(sys, user, 40);
}

void AIAgentManager::handleIntentReply(const QString& text)
{
    QStringList terms;
    static const QRegularExpression sep(R"([,;/\n]+)");
    for (const QString& t : text.split(sep, Qt::SkipEmptyParts)) {
        const QString w = t.trimmed().toLower();
        if (!w.isEmpty() && w.size() < 40 && !terms.contains(w)) terms << w;
    }
    m_intentTerms = terms.mid(0, 8);
    SentryReporter::addBreadcrumb("ai.agent.plan", QStringLiteral("intent keywords: %1").arg(m_intentTerms.join(", ")));
    routeGoal(m_intentTerms);   // confident or not, we plan now — the planner can still ask for more
    requestPlan();
}

void AIAgentManager::cancel()
{
    if (!busy()) return;
    m_cancelRequested = true;
    SentryReporter::addBreadcrumb("ai.agent.cancel", QStringLiteral("cancelled in state %1").arg(stateName()));
    // A heavy tool (image → 3D) runs synchronously and pumps the event loop,
    // so this arrives DURING the call: tell it to stop at its next progress
    // callback, otherwise Cancel would only take effect minutes later.
    if (m_state == State::Executing && m_executor) m_executor->cancelRunningTool();
    if (m_state == State::Planning || m_state == State::Replanning) {
        m_awaiting = Awaiting::None;
        if (m_planner) m_planner->stop();
    }
    if (m_state == State::AwaitingConfirmation && m_pendingIndex >= 0 && m_pendingIndex < m_plan.steps.size()) {
        m_plan.steps[m_pendingIndex].status = Step::Skipped;
        m_pendingIndex = -1; m_pendingReason.clear(); emit confirmationChanged();
    }
    finish(State::Cancelled);
}

void AIAgentManager::confirmPendingStep(bool approve, bool alwaysAllow)
{
    if (m_state != State::AwaitingConfirmation || m_pendingIndex < 0) return;
    const int idx = m_pendingIndex;
    m_pendingIndex = -1;
    const QString reason = m_pendingReason;
    m_pendingReason.clear();
    emit confirmationChanged();
    if (alwaysAllow && !m_pendingRodin) setTrustedMode(true);
    if (approve) {
        SentryReporter::addBreadcrumb("ai.agent.confirm", QStringLiteral("approved: %1").arg(reason));
        runStep(idx);
        return;
    }
    SentryReporter::addBreadcrumb("ai.agent.confirm", QStringLiteral("denied: %1").arg(reason));
    Step& s = m_plan.steps[idx];
    s.status = Step::Skipped;
    s.error = QStringLiteral("denied by user");
    Observation ob; ob.stepIndex = idx; ob.tool = s.tool; ob.status = QStringLiteral("denied"); ob.error = s.error;
    m_observations << ob;
    sayTool(QStringLiteral("[%1] skipped — %2").arg(s.tool, reason));
    emit planChanged();
    emit stepFinished(idx, false);
    QTimer::singleShot(0, this, &AIAgentManager::executeNext);
}

// ---------------------------------------------------------------------------
// planning

QString AIAgentManager::sceneContext() const
{
    return m_contextProvider ? m_contextProvider() : QString();
}

QString AIAgentManager::systemPrompt(const QStringList& capabilityIds, bool withHistory, int sceneChars) const
{
    QString s = QStringLiteral(
        "You are the planner of QtMeshEditor's AI agent. You control a 3D mesh editor by choosing tool calls.\n"
        "Reply with ONE JSON object and nothing else.\n\n"
        "Capabilities (groups of tools):\n%1\n"
        "Tools you may use now (capabilities: %2):\n%3\n"
        "If the task needs a capability whose tools are NOT listed above, reply exactly:\n"
        "{\"need_capabilities\": [\"capability_id\"]}\n"
        "If the task is a question you can answer from the scene state, reply:\n"
        "{\"summary\": \"the answer\"}\n"
        "Otherwise reply with the plan:\n"
        "{\"title\": \"short task title\", \"steps\": [{\"tool\": \"tool_name\", \"arguments\": {\"param\": \"value\"}, \"why\": \"few words\"}]}\n\n"
        "Rules:\n"
        "1. Only tool names and parameter names listed above. Never invent either.\n"
        "2. 1 to %4 steps, in execution order, minimal — only what the user asked for.\n"
        "3. Up/down is +Y/-Y; forward is -Z; ground is Y=0. 'twice as large' = scale [2,2,2].\n"
        "4. Use exact object/material names from the scene state. Call get_scene_info first only when a needed name is unknown.\n"
        "5. Never repeat a step.\n"
        "6. Tools described as acting on 'the selected mesh' (auto_rig, compute_skin_weights, validate_mesh, generate_lods, auto_uv_unwrap, retopologize, remove_skeleton, ...) use the CURRENT SELECTION: call select_entity {\"name\": ...} first unless the scene state already shows it selected.\n"
        "7. Colours are [R,G,B] arrays in 0..1 (red = [1,0,0]). To recolour an object: create_material with a diffuse colour, then apply_material to the object.\n"
        "8. Never invent file paths. generate_mesh_from_image takes EITHER the user's real image in image_path OR, when the user gave no image, a description of the object in prompt (text → image → 3D). To create something that does not exist yet, use prompt.\n"
        "9. Only use Rodin when requested, with image_path and .glb output. The app collects approval. Never supply consent flags or repeat a submission.\n")
        .arg(m_registry.promptIndex(), capabilityIds.join(", "), m_registry.promptToolsFor(capabilityIds, m_route))
        .arg(m_limits.maxSteps);
    const QString workflow = AIAgentWorkflows::hintFor(m_plan.goal, m_visualAvailable);
    if (!workflow.isEmpty()) s += QStringLiteral("\n%1").arg(workflow);
    const QString history = withHistory ? conversationContext() : QString();
    if (!history.isEmpty()) s += QStringLiteral("\n%1\n").arg(history);
    QString ctx = sceneContext();
    if (sceneChars >= 0 && ctx.size() > sceneChars) ctx = ctx.left(sceneChars) + QStringLiteral("\n  ...(truncated)");
    if (!ctx.isEmpty()) s += QStringLiteral("\nScene state:\n%1\n").arg(ctx);
    return s;
}

QString AIAgentManager::systemPromptWithinBudget(const QString& userPrompt, int replyTokens)
{
    const int window = m_planner ? m_planner->contextTokens() : 0;
    QString full = systemPrompt(m_docCapabilities);
    if (window <= 0) return full;
    const int budget = window - replyTokens - estimateTokens(userPrompt) - 200;   // template + margin
    if (estimateTokens(full) <= budget) return full;

    // 1. history is the least essential context
    QString s = systemPrompt(m_docCapabilities, false);
    QString trimmed = QStringLiteral("dropped history");
    // 2. capabilities beyond the most relevant (routing order = relevance).
    //    Trim a LOCAL copy: the next round's prompt may fit again (shorter
    //    scene, no history), and the task's capability set must not shrink
    //    permanently because one prompt was oversized (review finding).
    QStringList caps = m_docCapabilities;
    for (int keep = qMin(3, static_cast<int>(caps.size())); estimateTokens(s) > budget && keep >= 1; --keep) {
        caps = caps.mid(0, keep);
        s = systemPrompt(caps, false);
        trimmed += QStringLiteral(", capabilities→%1").arg(caps.join('+'));
    }
    // 3. a long scene listing
    if (estimateTokens(s) > budget) {
        s = systemPrompt(caps, false, 1200);
        trimmed += QStringLiteral(", scene→1200 chars");
    }
    // 4. last resort: hard-cut (the model then works with partial docs)
    if (estimateTokens(s) > budget && budget > 0) {
        s = s.left(budget * 3);
        trimmed += QStringLiteral(", hard cut");
    }
    trace(QStringLiteral("prompt budget"), QStringLiteral("window %1 tokens, budget %2, full ~%3 → ~%4 (%5)")
                                               .arg(window).arg(budget).arg(estimateTokens(full)).arg(estimateTokens(s)).arg(trimmed));
    SentryReporter::addBreadcrumb("ai.agent.plan", QStringLiteral("prompt trimmed to fit %1-token window: %2").arg(window).arg(trimmed));
    return s;
}

void AIAgentManager::requestPlan(const QString& extraInstruction)
{
    setState(State::Planning);
    m_awaiting = Awaiting::Plan;
    QString user = QStringLiteral("Task: %1\n").arg(m_plan.goal);
    if (!extraInstruction.isEmpty()) user += extraInstruction + '\n';
    user += QStringLiteral("JSON:");
    const QString sys = systemPromptWithinBudget(user, 700);
    trace(QStringLiteral("plan request (system)"), sys);
    trace(QStringLiteral("plan request (user)"), user);
    m_planner->request(sys, user, 700);
}

void AIAgentManager::requestReplan(int failedIndex)
{
    setState(State::Replanning);
    m_awaiting = Awaiting::Replan;
    m_replanFailedIndex = failedIndex;
    ++m_replans;
    SentryReporter::addBreadcrumb("ai.agent.replan", QStringLiteral("replan %1 after step %2").arg(m_replans).arg(failedIndex + 1));

    QStringList obsLines;
    for (const Observation& ob : m_observations) obsLines << ob.toPromptLine();
    QJsonArray planArr;
    for (const Step& s : m_plan.steps) planArr.append(s.toJson());
    const Step& failed = m_plan.steps[failedIndex];
    // A missing file is almost always an INVENTED path — guessing another one
    // (Downloads/x.png → Downloads/x.jpg) never helps; say so explicitly.
    static const QRegularExpression missingFile(QStringLiteral("not found|does not exist|no such file"), QRegularExpression::CaseInsensitiveOption);
    const QString pathHint = missingFile.match(failed.error).hasMatch()
        ? QStringLiteral("That file does not exist — do NOT guess another path. Use a tool option that creates the input instead "
                         "(generate_mesh_from_image {\"prompt\": \"<describe the object>\"} generates the image from text), "
                         "or ask the user for the file in the summary.\n")
        : QString();
    const QString verifyHint = failed.error.startsWith(QLatin1String("verification failed")) || failed.error.startsWith(QLatin1String("visual check failed"))
        ? QStringLiteral("The tool RAN but its result failed an objective check — do NOT repeat it. Use the suggested capability to fix the result "
                         "(mesh_optimize → decimate_mesh, rigging → auto_rig/compute_skin_weights, animation → generate_motion, uv → auto_uv_unwrap, "
                         "generation_3d → generate it again with a better prompt), then verify_asset again.\n")
        : QString();
    QString user = QStringLiteral(
        "Original task: %1\n"
        "Plan so far: %2\n"
        "Observations:\n%3\n"
        "Step %4 (%5) failed: %6\n"
        "Its arguments were: %7 — fix the call (check the parameter names in the tool list above), do not resend it unchanged.\n%8"
        "Reply with ONE JSON object: {\"steps\": [remaining steps to run now, fixed], \"done\": false}\n"
        "or {\"done\": true, \"summary\": \"what was achieved / why it cannot be completed\"}.\n"
        "Do not repeat steps that already succeeded. Do not repeat the failing call unchanged.\n"
        "JSON:")
        .arg(m_plan.goal, QString::fromUtf8(QJsonDocument(planArr).toJson(QJsonDocument::Compact)),
             obsLines.join('\n'))
        .arg(failedIndex + 1).arg(failed.tool, failed.error.left(300),
             QString::fromUtf8(QJsonDocument(failed.arguments).toJson(QJsonDocument::Compact)))
        .arg(pathHint + verifyHint);
    trace(QStringLiteral("replan request (user)"), user);
    m_planner->request(systemPromptWithinBudget(user, 700), user, 700);
}

namespace {
// First balanced {...} in `t`, honouring braces inside JSON strings.
QString firstBalancedObject(const QString& t)
{
    const qsizetype start = t.indexOf('{');
    if (start < 0) return {};
    int depth = 0;
    bool inString = false;
    bool escaped = false;
    for (qsizetype i = start; i < t.size(); ++i) {
        const QChar c = t[i];
        if (inString) {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') inString = false;
            continue;
        }
        if (c == '"') inString = true;
        else if (c == '{') ++depth;
        else if (c == '}') {
            --depth;
            if (depth == 0) return t.mid(start, i - start + 1);
        }
    }
    return {};
}
} // namespace

QString AIAgentManager::extractJsonObject(const QString& text)
{
    // Tolerate a missing opening brace (models primed with "{" sometimes
    // omit it) by trying the prefixed variant second.
    QString block = firstBalancedObject(text);
    if (block.isEmpty()) block = firstBalancedObject('{' + text.trimmed());
    return block;
}

namespace {

// The JSON object of a planner reply, or false with `error` set.
bool parseReplyObject(const QString& text, QJsonObject* out, QString* error)
{
    const QString block = AIAgentManager::extractJsonObject(text);
    QJsonParseError perr;
    const QJsonDocument doc = QJsonDocument::fromJson(block.toUtf8(), &perr);
    if (block.isEmpty() || perr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("reply is not a JSON object");
        return false;
    }
    *out = doc.object();
    return true;
}

// One planned step; accepts the v1 field names (command/args) too.
Step stepFromJson(const QJsonObject& so)
{
    Step s;
    s.tool = so["tool"].toString();
    if (s.tool.isEmpty()) s.tool = so["command"].toString();
    s.tool = s.tool.trimmed();
    s.arguments = so["arguments"].toObject();
    if (s.arguments.isEmpty()) s.arguments = so["args"].toObject();
    s.why = so["why"].toString().simplified();
    return s;
}

void setError(QString* error, const QString& text)
{
    if (error) *error = text;
}

} // namespace

bool AIAgentManager::parsePlanReply(const QString& text, Plan* out, QStringList* needCapabilities,
                                    QString* answer, QString* error)
{
    QJsonObject o;
    if (!parseReplyObject(text, &o, error)) return false;
    if (o.contains("need_capabilities")) {
        QStringList ids;
        for (const QJsonValue& v : o["need_capabilities"].toArray()) ids << v.toString();
        if (ids.isEmpty() && o["need_capabilities"].isString()) ids << o["need_capabilities"].toString();
        if (needCapabilities) *needCapabilities = ids;
        return true;
    }
    const QJsonArray steps = o["steps"].toArray();
    if (steps.isEmpty()) {
        QString summary = o["summary"].toString();
        if (summary.isEmpty()) summary = o["response"].toString();
        if (summary.isEmpty()) {
            setError(error, QStringLiteral("plan has no steps"));
            return false;
        }
        if (answer) *answer = summary;
        return true;
    }
    Plan p;
    p.title = o["title"].toString().simplified();
    for (const QJsonValue& v : steps) {
        const Step s = stepFromJson(v.toObject());
        if (s.tool.isEmpty()) {
            setError(error, QStringLiteral("a step has no tool name"));
            return false;
        }
        p.steps.push_back(s);
    }
    if (out) *out = p;
    return true;
}

bool AIAgentManager::parseReplanReply(const QString& text, QVector<Step>* steps, bool* done,
                                      QString* summary, QString* error)
{
    QJsonObject o;
    if (!parseReplyObject(text, &o, error)) return false;
    const bool isDone = o["done"].toBool(false);
    QVector<Step> out;
    for (const QJsonValue& v : o["steps"].toArray()) {
        const Step s = stepFromJson(v.toObject());
        if (!s.tool.isEmpty()) out.push_back(s);
    }
    if (!isDone && out.isEmpty()) {
        setError(error, QStringLiteral("replan has no steps and is not done"));
        return false;
    }
    if (steps) *steps = out;
    if (done) *done = isDone;
    if (summary) *summary = o["summary"].toString();
    return true;
}

void AIAgentManager::onPlannerCompleted(const QString& text)
{
    if (m_awaiting == Awaiting::None) return;
    const Awaiting what = m_awaiting;
    m_awaiting = Awaiting::None;
    trace(what == Awaiting::Plan ? QStringLiteral("plan reply") : (what == Awaiting::Intent ? QStringLiteral("intent reply") : QStringLiteral("replan reply")), text);
    if (m_cancelRequested) return;
    if (what == Awaiting::Intent) handleIntentReply(text);
    else if (what == Awaiting::Plan) handlePlanReply(text);
    else handleReplanReply(text);
}

// Dynamic discovery: the planner asked for docs it did not have. Returns
// false when nothing new could be added; `alreadyHad` / `unknown` say why
// (a 14B model asked for generation_3d twice although the second prompt
// already carried its docs — that must be a nudge, not a failure).
bool AIAgentManager::expandCapabilities(const QStringList& need, QStringList* alreadyHad, QStringList* unknown)
{
    QStringList added;
    for (const QString& id : need) {
        if (!m_registry.capability(id)) { if (unknown) { *unknown << id; } continue; }
        if (m_docCapabilities.contains(id)) { if (alreadyHad) { *alreadyHad << id; } continue; }
        m_docCapabilities << id;
        added << id;
        // explicitly requested → show it whole (drop any partial scoring so
        // shortlist() falls back to "all tools")
        for (int i = m_route.scores.size() - 1; i >= 0; --i)
            if (m_route.scores[i].capability == id) m_route.scores.removeAt(i);
    }
    if (added.isEmpty()) return false;
    SentryReporter::addBreadcrumb("ai.agent.plan", QStringLiteral("expanded capabilities: %1").arg(added.join(", ")));
    return true;
}

void AIAgentManager::handlePlanReply(const QString& text)
{
    Plan plan;
    QStringList need;
    QString answer;
    QString err;
    if (!parsePlanReply(text, &plan, &need, &answer, &err)) {
        ++m_plannerRetries;
        if (m_plannerRetries <= m_limits.maxPlannerRetries) {
            SentryReporter::addBreadcrumb("ai.agent.plan", QStringLiteral("malformed plan, retry %1").arg(m_plannerRetries));
            requestPlan(QStringLiteral("Your previous reply was not valid: %1. Reply with the JSON object only.").arg(err));
            return;
        }
        m_lastError = QStringLiteral("the model could not produce a valid plan (%1)").arg(err);
        say(QStringLiteral("I could not turn that into a plan: %1.").arg(err));
        finish(State::Failed);
        return;
    }
    if (!need.isEmpty()) {
        ++m_plannerRetries;
        QStringList alreadyHad;
        QStringList unknown;
        const bool expanded = expandCapabilities(need, &alreadyHad, &unknown);
        if (m_plannerRetries > m_limits.maxPlannerRetries + 1) {
            m_lastError = QStringLiteral("the model kept asking for tool docs instead of planning (%1)").arg(need.join(", "));
            say(QStringLiteral("I could not get a plan out of the model — it kept asking for %1 instead of using it.").arg(need.join(", ")));
            finish(State::Failed);
            return;
        }
        if (expanded) { requestPlan(); return; }
        if (!alreadyHad.isEmpty()) {
            // It already has those docs: nudge it to plan with them.
            SentryReporter::addBreadcrumb("ai.agent.plan", QStringLiteral("re-asked for provided capabilities: %1").arg(alreadyHad.join(", ")));
            requestPlan(QStringLiteral("The tools of %1 are ALREADY listed under \"Tools you may use now\" — do not ask for them again. Plan with those tools now (or answer with a summary).").arg(alreadyHad.join(", ")));
            return;
        }
        m_lastError = QStringLiteral("this build has no tools for: %1").arg(unknown.join(", "));
        say(QStringLiteral("This build has no tools for: %1.").arg(unknown.join(", ")));
        finish(State::Failed);
        return;
    }
    if (!answer.isEmpty()) {
        // A question answered from context — no tools needed.
        m_plan.title = QStringLiteral("AI: answer");
        finish(State::Completed, answer);
        return;
    }
    plan.goal = m_plan.goal;
    plan.capabilities = m_docCapabilities;
    if (plan.title.isEmpty()) plan.title = plan.goal.left(48);
    if (!plan.title.startsWith(QLatin1String("AI:"))) plan.title = QStringLiteral("AI: ") + plan.title;
    if (plan.steps.size() > m_limits.maxSteps) plan.steps.resize(m_limits.maxSteps);
    adoptPlan(std::move(plan));
}

// Replace the remaining pending steps with the repaired tail. Only steps
// that RAN (or will run) count toward the cap — skipped ones are dead
// entries kept for the transcript. A repair that does not fit is a
// failure, never a silent "completed" (review finding on #1052).
void AIAgentManager::appendRepairedTail(const QVector<Step>& steps)
{
    int retained = 0;
    for (Step& s : m_plan.steps) {
        if (s.status == Step::Pending) s.status = Step::Skipped;
        if (s.status != Step::Skipped) ++retained;
    }
    const int room = m_limits.maxSteps - retained;
    if (room <= 0 || steps.size() > room) {
        m_lastError = QStringLiteral("step limit (%1) reached — the repaired plan needs %2 more step(s) but only %3 fit")
                          .arg(m_limits.maxSteps).arg(steps.size()).arg(qMax(0, room));
        emit planChanged();
        finish(State::Failed);
        return;
    }
    const bool failedIndexValid = m_replanFailedIndex >= 0 && m_replanFailedIndex < m_plan.steps.size();
    if (failedIndexValid && m_plan.steps[m_replanFailedIndex].status == Step::Failed) {
        m_plan.steps[m_replanFailedIndex].status = Step::Repaired;   // the tail takes over
    }
    for (const Step& s : steps) { m_plan.steps.push_back(s); }
    emit planChanged();
    say(QStringLiteral("Adjusted the plan: %1 new step(s).").arg(steps.size()));
    QTimer::singleShot(0, this, &AIAgentManager::executeNext);
}

void AIAgentManager::handleReplanReply(const QString& text)
{
    QVector<Step> steps;
    bool done = false;
    QString summary;
    QString err;
    if (!parseReplanReply(text, &steps, &done, &summary, &err)) {
        ++m_plannerRetries;
        if (m_plannerRetries <= m_limits.maxPlannerRetries) {
            requestReplan(m_replanFailedIndex);
            --m_replans;   // a retry of the same replan round does not count
            return;
        }
        m_lastError = QStringLiteral("the model could not repair the plan (%1)").arg(err);
        finish(State::Failed);
        return;
    }
    if (done) {
        const bool complete = steps.isEmpty() && m_plan.allDone();
        finish(complete ? State::Completed : State::Failed, summary);
        return;
    }
    appendRepairedTail(steps);
}

void AIAgentManager::onPlannerFailed(const QString& error)
{
    if (m_awaiting == Awaiting::None) return;
    if (m_awaiting == Awaiting::Intent) {
        // The keyword step is an optimisation: plan with the lexical route.
        m_awaiting = Awaiting::None;
        trace(QStringLiteral("intent failed"), error);
        requestPlan();
        return;
    }
    m_awaiting = Awaiting::None;
    m_lastError = QStringLiteral("planner error: %1").arg(error);
    say(QStringLiteral("The AI model failed: %1").arg(error));
    finish(State::Failed);
}

void AIAgentManager::onPlannerStopped()
{
    if (m_awaiting == Awaiting::None) return;
    m_awaiting = Awaiting::None;
    if (!AIAgent::isTerminal(m_state)) finish(State::Cancelled);
}

void AIAgentManager::adoptPlan(Plan plan)
{
    m_plan = std::move(plan);
    emit planChanged();
    QStringList lines{QStringLiteral("Plan — %1").arg(m_plan.title.mid(4))};
    for (int i = 0; i < m_plan.steps.size(); ++i) {
        const Step& s = m_plan.steps[i];
        lines << QStringLiteral("%1. %2%3").arg(i + 1).arg(s.tool, s.why.isEmpty() ? QString() : QStringLiteral(" — %1").arg(s.why));
    }
    emit chatMessage(QStringLiteral("plan"), lines.join('\n'), false);
    SentryReporter::addBreadcrumb("ai.agent.plan", QStringLiteral("%1 steps: %2").arg(m_plan.steps.size()).arg(m_plan.title));
    QTimer::singleShot(0, this, &AIAgentManager::executeNext);
}

// ---------------------------------------------------------------------------
// execution

void AIAgentManager::executeNext()
{
    if (AIAgent::isTerminal(m_state)) return;
    if (m_cancelRequested) { finish(State::Cancelled); return; }
    const int idx = m_plan.nextPendingIndex();
    if (idx < 0) {
        setState(State::Verifying);
        // An unrepaired FAILED step is a failed task; user-denied (Skipped)
        // steps are intentional and do not count against completion.
        bool anyFailed = false;
        for (const Step& s : m_plan.steps) if (s.status == Step::Failed) anyFailed = true;
        if (anyFailed) {
            if (m_lastError.isEmpty()) m_lastError = QStringLiteral("a step failed and could not be repaired");
            finish(State::Failed);
            return;
        }
        SentryReporter::addBreadcrumb("ai.agent.verify", QStringLiteral("all %1 steps done").arg(m_plan.steps.size()));
        finish(State::Completed);
        return;
    }
    // Cap on steps that actually RUN (skipped entries are dead transcript
    // rows) — the same rule the replan capacity check uses.
    int retainedBefore = 0;
    for (int i = 0; i < idx; ++i) if (m_plan.steps[i].status != Step::Skipped) ++retainedBefore;
    if (retainedBefore >= m_limits.maxSteps) {
        m_lastError = QStringLiteral("step limit (%1) reached").arg(m_limits.maxSteps);
        finish(State::Failed);
        return;
    }
    Step& s = m_plan.steps[idx];
    m_currentStep = idx;

    // ---- constrained protocol: validate before the call ever reaches the server ----
    QJsonObject coerced; QString err; QStringList warnings;
    // Authorization belongs to the operator, never to a generated plan.
    s.arguments.remove("confirm_rodin_upload");
    s.arguments.remove("allow_rodin_charges");
    if (!m_registry.validateArguments(s.tool, s.arguments, &coerced, &err, &warnings)) {
        Observation ob; ob.stepIndex = idx; ob.tool = s.tool;
        ob.status = QStringLiteral("invalid_arguments"); ob.error = err;
        m_observations << ob;
        ++m_stats.invalidCalls;
        s.attempts++; s.status = Step::Failed; s.error = err;
        sayTool(QStringLiteral("[%1] rejected before running: %2").arg(s.tool, err));
        emit planChanged();
        emit stepFinished(idx, false);
        handleStepFailure(idx, ob);
        return;
    }
    s.arguments = coerced;
    if (const QString note = repairMissingImageInput(s, m_plan.goal); !note.isEmpty()) {
        sayTool(note);
        trace(QStringLiteral("harness repair"), note);
        SentryReporter::addBreadcrumb("ai.agent.step", QStringLiteral("harness repair: %1").arg(note));
        emit planChanged();
    }

    // ---- safety rail: destructive steps need a confirmation unless trusted ----
    QString reason = AICapabilityRegistry::destructiveReason(s.tool, s.arguments);
    m_pendingRodin = RodinPredictor::isSubmission(s.tool, s.arguments);
    if (m_pendingRodin) {
        m_pendingPersonal = !RodinPredictor::isTrial(RodinPredictor::resolveKey());
        const auto image = s.arguments.value("image_path").toString();
        const auto output = s.arguments.value("output").toString().trimmed();
        if (!QFileInfo(image).isFile() || !RodinPredictor::validateOutput(output).isEmpty()) {
            s.status = Step::Failed;
            s.error = m_lastError = QStringLiteral("Rodin requires an existing image and writable .glb output.");
            emit planChanged();
            finish(State::Failed);
            return;
        }
        reason = QStringLiteral("uploads this image to Hyper3D once.\n%1\nImage: %2\nOutput: %3")
            .arg(RodinPredictor::modeNotice(m_pendingPersonal), QFileInfo(image).absoluteFilePath(),
                 QFileInfo(output).absoluteFilePath()) + (reason.isEmpty() ? QString() : "\n" + reason);
    }
    if (m_pendingRodin || (!reason.isEmpty() && !m_trustedMode)) {
        m_pendingIndex = idx;
        m_pendingReason = QStringLiteral("Step %1 (%2) %3").arg(idx + 1).arg(s.tool, reason);
        ++m_stats.confirmations;
        setState(State::AwaitingConfirmation);
        emit confirmationChanged();
        SentryReporter::addBreadcrumb("ai.agent.confirm", QStringLiteral("waiting: %1").arg(m_pendingReason));
        return;
    }
    runStep(idx);
}

void AIAgentManager::openUndoGroupIfNeeded(const QString& tool)
{
    if (m_macroOpen || AICapabilityRegistry::isReadOnly(tool)) return;
    QUndoStack* stack = m_undoStack ? m_undoStack : UndoManager::getSingleton()->stack();
    if (!stack) return;
    stack->beginMacro(m_plan.title);
    m_macroOpen = true;
}

void AIAgentManager::closeUndoGroup()
{
    if (!m_macroOpen) return;
    m_macroOpen = false;
    QUndoStack* stack = m_undoStack ? m_undoStack : UndoManager::getSingleton()->stack();
    if (stack) stack->endMacro();
}

void AIAgentManager::runStep(int idx)
{
    Step& s = m_plan.steps[idx];
    s.status = Step::Running;
    s.attempts++;
    setState(State::Executing);
    emit planChanged();
    SentryReporter::addBreadcrumb("ai.agent.step", QStringLiteral("%1/%2 %3 (attempt %4)").arg(idx + 1).arg(m_plan.steps.size()).arg(s.tool).arg(s.attempts));

    openUndoGroupIfNeeded(s.tool);
    setStepProgress(QString(), -1.0);
    if (s.attempts == 1) ++m_stats.steps; else ++m_stats.retries;

    // #1005: make room for a memory-heavy specialist (chat model released only
    // when it cannot coexist; always restored below, also after a cancel).
    QElapsedTimer swapTimer;
    swapTimer.start();
    const QString swapNote = m_lifecycle.begin(s.tool);
    if (!swapNote.isEmpty()) {
        ++m_stats.modelSwaps;
        sayTool(swapNote + QStringLiteral("…"));
        SentryReporter::addBreadcrumb("ai.agent.step", swapNote);
    }
    const qint64 releaseMs = swapNote.isEmpty() ? 0 : swapTimer.elapsed();
    m_stats.attemptedTools << s.tool;   // before the call: cancel / a failed restore must still count it
    const bool rodin = RodinPredictor::isSubmission(s.tool, s.arguments);
    auto args = s.arguments;
    if (rodin) {
        // MCP checks that this approved mode still matches the current key.
        args["confirm_rodin_upload"] = true;
        args["allow_rodin_charges"] = m_pendingPersonal;
    }
    const QJsonObject result = m_executor->callTool(s.tool, args);
    setStepProgress(QString(), -1.0);   // the tool returned — no bar between steps
    if (m_lifecycle.released()) {
        swapTimer.restart();
        QString restoreNote;
        const bool restored = m_lifecycle.end(&restoreNote);
        m_stats.modelSwapMs += releaseMs + swapTimer.elapsed();
        sayTool(restoreNote);
        if (!restored) {
            m_lastError = restoreNote;
            s.status = Step::Failed;
            s.error = restoreNote;
            emit planChanged();
            finish(State::Failed);
            return;
        }
    }

    // Cancel may have been requested from inside the tool call (GUI event
    // processing runs during a long tool) — cancel() already finished the
    // task, so do not resurrect it by observing the late result.
    if (m_cancelRequested || AIAgent::isTerminal(m_state)) return;
    setState(State::Observing);
    Observation ob = observationFromToolResult(idx, s.tool, result);
    if (rodin && ob.status == "success") {
        // This backend writes a file only. Never verify the current scene entity.
        QFile file(result.value("meshPath").toString());
        const QFileInfo expected(args.value("output").toString().trimmed());
        if (QFileInfo(file) != expected || !file.open(QIODevice::ReadOnly)
            || !RodinPredictor::validGlb(file.readAll())) {
            ob.status = "error";
            ob.error = QStringLiteral("Cannot verify the saved Rodin GLB.");
        } else {
            ob.artifacts = QStringList{expected.absoluteFilePath()};
        }
    }
    if (rodin && ob.status != "success" && !result.value("rodinTaskId").toString().isEmpty())
        ob.error += QStringLiteral(" Rodin task: ") + result.value("rodinTaskId").toString();
    m_observations << ob;
    trace(QStringLiteral("tool %1 %2").arg(s.tool, ob.status), s.signature() + QStringLiteral("\n--- result ---\n") + ob.raw);
    noteTouchedObjects(s, ob);

    if (ob.status == QLatin1String("success")) {
        s.status = Step::Succeeded;
        s.error.clear();
        m_stats.executedTools << s.tool;
        QString line = ob.raw.section('\n', 0, 0).trimmed();
        if (line.size() > 160) line = line.left(157) + QLatin1String("...");
        sayTool(QStringLiteral("[%1] %2").arg(s.tool, line.isEmpty() ? QStringLiteral("ok") : line));
        if (!rodin && !verifyStep(idx)) return;   // the result failed its postconditions → replan path
        emit planChanged();
        emit stepFinished(idx, true);
        QTimer::singleShot(0, this, &AIAgentManager::executeNext);
        return;
    }

    s.error = ob.error;
    sayTool(QStringLiteral("[%1] failed: %2").arg(s.tool, ob.error.left(200)));
    SentryReporter::addBreadcrumb("ai.agent.step", QStringLiteral("%1 failed: %2").arg(s.tool, ob.error.left(120)), "error");

    if (rodin) {
        // Even an ambiguous transport failure may follow a billable submission.
        // End this plan, including its retry and automatic replan paths.
        s.status = Step::Failed;
        m_lastError = ob.error;
        emit planChanged();
        emit stepFinished(idx, false);
        finish(State::Failed);
        return;
    }
    const bool fatal = ob.error.contains(QLatin1String("Unknown tool"), Qt::CaseInsensitive)
                    || ob.error.contains(QLatin1String("could not be initialized"), Qt::CaseInsensitive);
    if (!fatal && s.attempts < m_limits.maxAttemptsPerStep) {
        // Recoverable: try the same call once more (transient failures).
        s.status = Step::Pending;
        SentryReporter::addBreadcrumb("ai.agent.retry", QStringLiteral("%1 retry").arg(s.tool));
        emit planChanged();
        QTimer::singleShot(0, this, &AIAgentManager::executeNext);
        return;
    }
    s.status = Step::Failed;
    emit planChanged();
    emit stepFinished(idx, false);
    handleStepFailure(idx, ob);
}

namespace {
QString imageArtifact(const AIAgent::Observation& ob)
{
    static const QStringList exts = {"png", "jpg", "jpeg", "webp"};
    for (const QString& a : ob.artifacts)
        if (exts.contains(QFileInfo(a).suffix().toLower())) return a;
    return {};
}

QJsonObject toolJson(const QJsonObject& toolResult)
{
    const QString text = toolResult.value("content").toArray().first().toObject().value("text").toString();
    return QJsonDocument::fromJson(text.toUtf8()).object();
}
} // namespace

// Objective postconditions of a step's output (#1006) and, for images, the
// optional visual check (#1004). A failing verdict turns the step into a
// failure so the planner repairs it with the suggested capability.
namespace {
// Target the entity the step acted on (not whatever happens to be selected).
QJsonObject verifyArgsFor(const AIAgent::Step& s, const AIAgentVerify::Policy& pol, const QStringList& cats)
{
    QJsonObject a{{"policy", pol.toJson()}, {"categories", QJsonArray::fromStringList(cats)}};
    for (const char* key : {"entity_name", "mesh", "entity", "name"}) {
        const QString v = s.arguments.value(QLatin1String(key)).toString();
        if (!v.isEmpty()) { a["entity_name"] = v; break; }
    }
    return a;
}
} // namespace

bool AIAgentManager::verifyStep(int idx)
{
    if (!m_verifyEnabled || !m_executor) return true;
    Step& s = m_plan.steps[idx];
    Observation& ob = m_observations.last();
    const QStringList cats = AIAgentVerify::categoriesForTool(s.tool);
    if (!cats.isEmpty() && m_registry.hasTool(QStringLiteral("verify_asset"))) {
        const AIAgentVerify::Policy pol = AIAgentVerify::effectivePolicy(s.tool, m_policy);
        const QJsonObject res = m_executor->callTool(QStringLiteral("verify_asset"),
            verifyArgsFor(s, pol, cats));
        const QJsonObject json = toolJson(res);
        if (res.value("isError").toBool() || !json.contains("verdict")) {
            // an objective check that could not run is not a pass
            ++m_stats.verifyFailures;
            const QString msg = QStringLiteral("verification failed: verify_asset did not return a verdict (%1)")
                                    .arg(res.value("isError").toBool() ? QStringLiteral("tool error") : QStringLiteral("malformed result"));
            sayTool(QStringLiteral("[verify] %1").arg(msg));
            SentryReporter::addBreadcrumb("ai.agent.verify", QStringLiteral("%1: verify_asset unusable").arg(s.tool), "warning");
            s.status = Step::Failed;
            s.error = msg;
            ob.warnings << msg;
            emit planChanged();
            emit stepFinished(idx, false);
            handleStepFailure(idx, ob);
            return false;
        }
        {
            const AIAgentVerify::Result r = AIAgentVerify::Result::fromJson(json);
            ++m_stats.verifications;
            ob.facts["verification"] = r.toJson();
            trace(QStringLiteral("verify %1").arg(s.tool), r.toPromptLine());
            using AIAgentVerify::Verdict;
            if (static_cast<int>(r.verdict) > static_cast<int>(AIAgentVerify::verdictFromName(m_stats.worstVerdict.isEmpty() ? QStringLiteral("pass") : m_stats.worstVerdict)))
                m_stats.worstVerdict = AIAgentVerify::verdictName(r.verdict);
            else if (m_stats.worstVerdict.isEmpty()) m_stats.worstVerdict = AIAgentVerify::verdictName(r.verdict);
            for (const QString& w : r.warnings()) { ob.warnings << w; ++m_stats.verifyWarnings; }
            if (r.verdict == Verdict::Warning) sayTool(QStringLiteral("[verify] %1").arg(r.toPromptLine()));
            if (!r.ok()) {
                ++m_stats.verifyFailures;
                const QString msg = QStringLiteral("verification failed: %1").arg(r.toPromptLine());
                sayTool(QStringLiteral("[verify] %1").arg(r.toPromptLine()));
                SentryReporter::addBreadcrumb("ai.agent.verify", QStringLiteral("%1: %2").arg(s.tool, AIAgentVerify::verdictName(r.verdict)), "warning");
                s.status = Step::Failed;
                s.error = msg;
                ob.warnings << msg;
                emit planChanged();
                emit stepFinished(idx, false);
                handleStepFailure(idx, ob);
                return false;
            }
        }
    }
    return runVisualCheck(idx, s.tool, ob);
}

bool AIAgentManager::runVisualCheck(int idx, const QString& tool, const Observation& ob)
{
    const bool reference = tool == QLatin1String("generate_reference_image");
    const bool render = tool == QLatin1String("take_screenshot");
    if (!reference && !render) return true;
    if (!m_visualAvailable || !m_registry.hasTool(QStringLiteral("inspect_image"))) {
        ++m_stats.visualSkipped;
        return true;   // degrade: no vision model, objective checks only
    }
    const QString image = imageArtifact(ob);
    if (image.isEmpty()) return true;
    ++m_stats.visualChecks;
    const QStringList checks = reference ? QStringList{QStringLiteral("reference_suitability")} : QStringList{QStringLiteral("render_defects")};
    const QJsonObject res = m_executor->callTool(QStringLiteral("inspect_image"),
        {{"image_path", image}, {"checks", QJsonArray::fromStringList(checks)}, {"blocking", reference}});
    const QJsonObject json = toolJson(res);
    if (res.value("isError").toBool() || !json.value("available").toBool()) return true;
    const AIAgentVerify::Result r = AIAgentVerify::Result::fromJson(json.value("verification").toObject());
    trace(QStringLiteral("visual %1").arg(tool), r.toPromptLine());
    Step& s = m_plan.steps[idx];
    if (r.ok()) {
        for (const QString& w : r.warnings()) { m_observations.last().warnings << QStringLiteral("visual: %1").arg(w); ++m_stats.verifyWarnings; }
        return true;
    }
    ++m_stats.verifyFailures;
    const QString msg = QStringLiteral("visual check failed: %1 — regenerate the reference with a corrected prompt (full body, centred, plain background)")
                            .arg(r.failures().join(QStringLiteral("; ")));
    sayTool(QStringLiteral("[inspect] %1").arg(msg));
    SentryReporter::addBreadcrumb("ai.agent.verify", QStringLiteral("visual check failed on %1").arg(tool), "warning");
    s.status = Step::Failed;
    s.error = msg;
    emit planChanged();
    emit stepFinished(idx, false);
    handleStepFailure(idx, m_observations.last());
    return false;
}

void AIAgentManager::handleStepFailure(int idx, const Observation& ob)
{
    Q_UNUSED(ob);
    const Step& s = m_plan.steps[idx];
    const int n = ++m_failureCounts[s.signature()];
    if (n >= m_limits.maxRepeatedFailures) {
        m_lastError = QStringLiteral("the same action failed %1 times: %2 — %3").arg(n).arg(s.tool, s.error.left(160));
        say(QStringLiteral("Stopping: %1").arg(m_lastError));
        finish(State::Failed);
        return;
    }
    if (m_cancelRequested) { finish(State::Cancelled); return; }
    if (m_replans >= m_limits.maxReplans) {
        m_lastError = QStringLiteral("step %1 (%2) failed and the replan budget is spent: %3").arg(idx + 1).arg(s.tool, s.error.left(160));
        finish(State::Failed);
        return;
    }
    m_plannerRetries = 0;
    requestReplan(idx);
}

void AIAgentManager::finish(State terminal, const QString& plannerSummary)
{
    if (AIAgent::isTerminal(m_state)) return;   // idempotent: one taskFinished, one summary
    closeUndoGroup();
    m_awaiting = Awaiting::None;
    m_currentStep = -1;
    m_stats.wallMs = m_taskTimer.isValid() ? m_taskTimer.elapsed() : 0;
    m_stats.replans = m_replans;
    m_finalStatsFrozen = true;
    QString summary;
    if (!m_plan.steps.isEmpty()) summary = summarize(m_plan, m_observations, terminal);
    if (!plannerSummary.isEmpty()) summary = summary.isEmpty() ? plannerSummary : plannerSummary + '\n' + summary;
    if (summary.isEmpty()) {
        switch (terminal) {
        case State::Cancelled: summary = QStringLiteral("Cancelled."); break;
        case State::Failed:    summary = m_lastError.isEmpty() ? QStringLiteral("The task could not be completed.") : m_lastError; break;
        default:               summary = QStringLiteral("Done."); break;
        }
    } else if (terminal == State::Failed && !m_lastError.isEmpty() && !summary.contains(m_lastError)) {
        summary += '\n' + m_lastError;
    }
    m_lastSummary = summary;
    if (!m_plan.goal.isEmpty()) {
        Turn turn;
        turn.request = m_plan.goal;
        turn.outcome = summary.section('\n', 0, 0);
        turn.objects = m_touchedObjects;
        m_history.push_back(turn);
        if (m_history.size() > 12) m_history.remove(0, m_history.size() - 12);
    }
    trace(QStringLiteral("finished %1").arg(AIAgent::stateName(terminal)), summary);
    setState(terminal);
    const char* crumb = "ai.agent.fail";
    if (terminal == State::Completed) crumb = "ai.agent.done";
    else if (terminal == State::Cancelled) crumb = "ai.agent.cancel";
    SentryReporter::addBreadcrumb(crumb,
                                  QStringLiteral("%1 steps, %2 replans").arg(m_plan.steps.size()).arg(m_replans),
                                  terminal == State::Failed ? "error" : "info");
    say(summary);
    emit planChanged();
    emit taskFinished(terminal == State::Completed, summary);
}
