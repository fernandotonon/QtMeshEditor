#include "LLMWorker.h"
#include <array>
#include <QFileInfo>
#include <QDebug>
#include <QThread>

LLMWorker::LLMWorker(QObject *parent)
    : QObject(parent)
{
    // Backend initialization is deferred to initBackend() which should be called
    // after the worker is moved to its thread
}

LLMWorker::~LLMWorker()
{
    unloadModel();
#ifdef ENABLE_LOCAL_LLM
    if (m_backendInitialized) {
        llama_backend_free();
        qDebug() << "LLMWorker: llama.cpp backend freed";
    }
#endif
}

void LLMWorker::initBackend()
{
#ifdef ENABLE_LOCAL_LLM
    if (!m_backendInitialized) {
        qDebug() << "LLMWorker: Initializing llama.cpp backend on thread" << QThread::currentThreadId();
        llama_backend_init();
        m_backendInitialized = true;
        qDebug() << "LLMWorker: llama.cpp backend initialized successfully";
    }
#endif
}

bool LLMWorker::loadModel(const QString &modelPath)
{
#ifdef ENABLE_LOCAL_LLM
    // Ensure backend is initialized
    if (!m_backendInitialized) {
        qDebug() << "LLMWorker: Backend not initialized, initializing now...";
        initBackend();
    }

    // LCOV_EXCL_START — requires a real GGUF model file to exercise success paths
    // Stop any ongoing generation first
    if (m_isGenerating.load()) {
        m_stopRequested.store(true);
        // Wait briefly for generation to notice the stop request
        for (int i = 0; i < 100 && m_isGenerating.load(); ++i) {
            QThread::msleep(10);
        }
    }

    bool success = false;
    bool wasModelLoaded = false;
    QString error;

    {
        QMutexLocker locker(&m_mutex);

        // Use internal unload (doesn't try to reacquire mutex, doesn't emit signals)
        if (m_model) {
            wasModelLoaded = true;
            cleanupContext();
            llama_model_free(m_model);
            m_model = nullptr;
            m_vocab = nullptr;
            m_modelPath.clear();
            m_isModelLoaded.store(false);
            qDebug() << "LLMWorker: Previous model unloaded";
        }

        qDebug() << "LLMWorker: Loading model from" << modelPath;
        qDebug() << "LLMWorker: GPU layers:" << m_settings.gpuLayers
                 << "Context size:" << m_settings.contextSize
                 << "Threads:" << m_settings.threads;

        // Model parameters
        llama_model_params model_params = llama_model_default_params();
        model_params.n_gpu_layers = m_settings.gpuLayers;

        // Load the model with error handling
        try {
            m_model = llama_model_load_from_file(modelPath.toUtf8().constData(), model_params);
        } catch (const std::exception &e) {
            error = QString("Exception loading model: %1").arg(e.what());
            qWarning() << "LLMWorker:" << error;
            m_model = nullptr;
        } catch (...) {
            error = QString("Unknown exception loading model from: %1").arg(modelPath);
            qWarning() << "LLMWorker:" << error;
            m_model = nullptr;
        }

        if (!m_model) {
            if (error.isEmpty()) {
                error = QString("Failed to load model from: %1").arg(modelPath);
            }
            qWarning() << "LLMWorker:" << error;
        } else {
            // Get the vocabulary
            m_vocab = llama_model_get_vocab(m_model);
            const char *tmpl = llama_model_chat_template(m_model, nullptr);
            m_chatTemplate = tmpl ? QString::fromUtf8(tmpl) : QString();
            qDebug() << "LLMWorker: prompt family"
                     << static_cast<int>(detectPromptFamily(m_chatTemplate));
            if (!m_vocab) {
                error = "Failed to get vocabulary from model";
                qWarning() << "LLMWorker:" << error;
                llama_model_free(m_model);
                m_model = nullptr;
            } else {
                // Initialize context with error handling
                try {
                    if (!initializeContext()) {
                        llama_model_free(m_model);
                        m_model = nullptr;
                        m_vocab = nullptr;
                        error = "Failed to initialize context";
                    } else {
                        m_modelPath = modelPath;
                        m_isModelLoaded.store(true);
                        success = true;
                        qDebug() << "LLMWorker: Model loaded successfully";
                    }
                } catch (const std::exception &e) {
                    error = QString("Exception initializing context: %1").arg(e.what());
                    qWarning() << "LLMWorker:" << error;
                    llama_model_free(m_model);
                    m_model = nullptr;
                    m_vocab = nullptr;
                } catch (...) {
                    error = "Unknown exception initializing context";
                    qWarning() << "LLMWorker:" << error;
                    llama_model_free(m_model);
                    m_model = nullptr;
                    m_vocab = nullptr;
                }
            }
        }
    }
    // Mutex released - now safe to emit signals

    if (wasModelLoaded) {
        emit modelUnloaded();
    }

    if (success) {
        emit modelLoaded(modelPath);
    } else if (!error.isEmpty()) {
        emit modelLoadError(error);
    }

    return success;
    // LCOV_EXCL_STOP
#else
    Q_UNUSED(modelPath);
    emit modelLoadError("Local LLM support is not enabled. Rebuild with ENABLE_LOCAL_LLM=ON");
    return false;
#endif
}

void LLMWorker::unloadModel()
{
#ifdef ENABLE_LOCAL_LLM
    // LCOV_EXCL_START — requires a previously loaded model
    // Stop any ongoing generation first
    if (m_isGenerating.load()) {
        m_stopRequested.store(true);
        // Wait briefly for generation to notice the stop request
        for (int i = 0; i < 100 && m_isGenerating.load(); ++i) {
            QThread::msleep(10);
        }
    }

    bool wasLoaded = false;

    {
        QMutexLocker locker(&m_mutex);
        wasLoaded = (m_model != nullptr);
        unloadModelInternal();
    }
    // Mutex released - now safe to emit signals

    if (wasLoaded) {
        emit modelUnloaded();
    }
    // LCOV_EXCL_STOP
#endif
}

// LCOV_EXCL_START — requires a previously loaded model
void LLMWorker::unloadModelInternal()
{
#ifdef ENABLE_LOCAL_LLM
    // This method assumes mutex is already held by caller
    // Does NOT emit signals - caller is responsible for that after releasing mutex
    cleanupContext();
    m_prevTokens.clear(); // invalidate KV prefix cache

    if (m_model) {
        llama_model_free(m_model);
        m_model = nullptr;
        m_vocab = nullptr;
        m_chatTemplate.clear();
        qDebug() << "LLMWorker: Model unloaded";
    }

    m_modelPath.clear();
    m_isModelLoaded.store(false);
#endif
}
// LCOV_EXCL_STOP

bool LLMWorker::isModelLoaded() const
{
    // Use atomic flag for lock-free checking to avoid deadlocks
    return m_isModelLoaded.load();
}

void LLMWorker::setSettings(const LLMSettings &settings)
{
    QMutexLocker locker(&m_mutex);
    m_settings = settings;

#ifdef ENABLE_LOCAL_LLM
    // Reinitialize context if model is loaded and context size changed
    if (m_model) {
        cleanupContext();
        initializeContext();
    }
#endif
}

void LLMWorker::requestStop()
{
    m_stopRequested.store(true);
}

void LLMWorker::generate(const QString &systemPrompt, const QString &userPrompt, int maxTokensOverride)
{
#ifdef ENABLE_LOCAL_LLM
    if (!isModelLoaded()) {
        emit generationError("No model loaded");
        return;
    }

    // LCOV_EXCL_START — requires a loaded LLM model for generation
    m_stopRequested.store(false);
    m_isGenerating.store(true);
    emit generationStarted();

    QMutexLocker locker(&m_mutex);

    // Double-check model is still loaded after acquiring mutex
    // (model might have been unloaded while waiting for mutex)
    if (!m_model || !m_ctx || !m_vocab) {
        m_isGenerating.store(false);
        emit generationError("Model was unloaded");
        return;
    }

    // Build the prompt in the model's own chat format.
    const QString fullPrompt = buildPrompt(systemPrompt, userPrompt);

    qDebug() << "LLMWorker: Generating with prompt length:" << fullPrompt.length();

    // Tokenize input
    std::vector<llama_token> tokens = tokenize(fullPrompt, true);
    if (tokens.empty()) {
        m_isGenerating.store(false);
        emit generationError("Failed to tokenize prompt");
        return;
    }

    // Check if the prompt fits the context ACTUALLY created (the requested
    // size is clamped to the model's training limit in initializeContext —
    // checking against the setting let an oversized prompt through, and
    // llama_decode then failed with an opaque "Failed to decode prompt").
    // Whatever is left after the prompt is the generation budget: the loop
    // below is capped to it, so a full context ends generation cleanly
    // instead of hitting llama_decode's "context full" error one token late.
    const int windowTokens = m_nCtx > 0 ? m_nCtx : m_settings.contextSize;
    const int remainingCapacity = windowTokens - static_cast<int>(tokens.size());
    if (remainingCapacity <= 0) {
        m_isGenerating.store(false);
        emit generationError(QString("Prompt too long: %1 tokens, but the model's context window is %2. "
                                     "Raise 'Context size' in AI → AI Model Settings (then reload the model) "
                                     "or shorten the request.")
                                 .arg(tokens.size())
                                 .arg(windowTokens));
        return;
    }

    // KV-cache prefix reuse: if the new prompt shares a prefix with the previous
    // call's tokens, only decode the NEW suffix — the shared prefix is already in cache.
    size_t commonLen = 0;
    for (size_t i = 0; i < std::min(tokens.size(), m_prevTokens.size()); ++i) {
        if (tokens[i] == m_prevTokens[i]) ++commonLen;
        else break;
    }
    // Never reuse a prefix that covers the full previous prompt — we need at least
    // the new suffix tokens to give the model something new to respond to.
    if (commonLen >= tokens.size()) commonLen = 0;

    llama_memory_t mem = llama_get_memory(m_ctx);
    if (mem) {
        if (commonLen == 0) {
            llama_memory_clear(mem, false);                              // full reset
        } else if (!llama_memory_seq_rm(mem, 0, (llama_pos)commonLen, -1)) {
            // Hybrid/recurrent models (Qwen 3.5/3.6, Mamba-style state) cannot drop
            // just a suffix of the sequence: the trim is refused and the state is no
            // longer consistent, so decoding the suffix fails. Start over instead.
            llama_memory_clear(mem, false);
            commonLen = 0;
        }
    }
    qDebug() << "LLMWorker: KV prefix reuse" << commonLen << "/" << tokens.size()
             << "tokens cached";

    // Decode only the tokens not already in cache
    const int n_batch = 512;
    int n_tokens = static_cast<int>(tokens.size());

    for (int i = static_cast<int>(commonLen); i < n_tokens; i += n_batch) {
        if (m_stopRequested.load()) {
            m_isGenerating.store(false);
            emit generationStopped();
            return;
        }

        int n_eval = std::min(n_batch, n_tokens - i);
        llama_batch batch = llama_batch_get_one(tokens.data() + i, n_eval);

        if (llama_decode(m_ctx, batch) != 0) {
            m_isGenerating.store(false);
            // llama_decode fails when a compute/KV buffer cannot be allocated —
            // on Apple Silicon that is the GPU working-set budget (~75% of RAM),
            // so a 17 GB MoE + an 8k KV cache on a 24 GB Mac lands here even
            // though the weights loaded.
            emit generationError(QString("The model could not process the prompt (llama_decode failed at token %1 of %2, "
                                         "context window %3). This usually means the model does not fit in memory: "
                                         "try a smaller model, a smaller context size, or fewer GPU layers "
                                         "(AI → AI Model Settings). Model: %4")
                                     .arg(i).arg(n_tokens).arg(windowTokens)
                                     .arg(QFileInfo(m_modelPath).fileName()));
            return;
        }
    }

    // Save input tokens so the next call can find the common prefix
    m_prevTokens = tokens;

    // Sampling parameters
    llama_sampler *sampler = llama_sampler_chain_init(llama_sampler_chain_default_params());
    llama_sampler_chain_add(sampler, llama_sampler_init_temp(m_settings.temperature));
    llama_sampler_chain_add(sampler, llama_sampler_init_top_k(m_settings.topK));
    llama_sampler_chain_add(sampler, llama_sampler_init_top_p(m_settings.topP, 1));
    llama_sampler_chain_add(sampler, llama_sampler_init_dist(LLAMA_DEFAULT_SEED));

    // Generate tokens
    QString generatedText;
    std::vector<llama_token> generatedTokens;
    int n_cur = static_cast<int>(tokens.size());

    const int requestedMaxTokens = (maxTokensOverride > 0) ? maxTokensOverride : m_settings.maxTokens;
    const int effectiveMaxTokens = std::min(requestedMaxTokens, remainingCapacity);
    if (effectiveMaxTokens < requestedMaxTokens)
        qWarning() << "LLMWorker: reply capped to" << effectiveMaxTokens << "tokens — the prompt fills the rest of the"
                   << windowTokens << "token context";
    for (int i = 0; i < effectiveMaxTokens; ++i) {
        if (m_stopRequested.load()) {
            qDebug() << "LLMWorker: Generation stopped by user";
            emit generationStopped();
            llama_sampler_free(sampler);
            m_isGenerating.store(false);
            return;
        }

        // Sample next token
        llama_token newToken = llama_sampler_sample(sampler, m_ctx, -1);

        // Check for end of generation
        if (llama_vocab_is_eog(m_vocab, newToken)) {
            break;
        }

        generatedTokens.push_back(newToken);

        // Decode token to text
        char buf[256];
        int n = llama_token_to_piece(m_vocab, newToken, buf, sizeof(buf), 0, true);
        if (n > 0) {
            QString piece = QString::fromUtf8(buf, n);
            generatedText += piece;

            // Emit progress
            float progress = static_cast<float>(i + 1) / effectiveMaxTokens;
            emit generationProgress(stripReasoning(generatedText), progress);
        }

        // Prepare next batch
        llama_batch nextBatch = llama_batch_get_one(&newToken, 1);
        if (llama_decode(m_ctx, nextBatch) != 0) {
            llama_sampler_free(sampler);
            m_isGenerating.store(false);
            emit generationError("Failed to decode token (context full — reduce conversation length or increase context size in AI settings)");
            return;
        }

        n_cur++;
    }

    llama_sampler_free(sampler);
    m_isGenerating.store(false);

    qDebug() << "LLMWorker: Generation completed, tokens:" << generatedTokens.size();
    emit generationCompleted(stripReasoning(generatedText).trimmed());
    // LCOV_EXCL_STOP
#else
    Q_UNUSED(systemPrompt);
    Q_UNUSED(userPrompt);
    emit generationError("Local LLM support is not enabled");
#endif
}

// LCOV_EXCL_START — requires a loaded LLM model
#ifdef ENABLE_LOCAL_LLM
bool LLMWorker::initializeContext()
{
    if (!m_model) {
        qWarning() << "LLMWorker: Cannot initialize context - no model loaded";
        return false;
    }

    // Get model's maximum context size
    int modelMaxCtx = llama_model_n_ctx_train(m_model);
    int requestedCtx = m_settings.contextSize;
    
    // Clamp context size to model's limit
    if (requestedCtx > modelMaxCtx) {
        qWarning() << "LLMWorker: Requested context size" << requestedCtx 
                   << "exceeds model max" << modelMaxCtx << "- clamping";
        requestedCtx = modelMaxCtx;
    }

    llama_context_params ctx_params = llama_context_default_params();
    ctx_params.n_ctx = requestedCtx;
    ctx_params.n_batch = 512;
    ctx_params.n_threads = m_settings.threads > 0 ? m_settings.threads : QThread::idealThreadCount();
    ctx_params.n_threads_batch = ctx_params.n_threads;
    
    // Limit threads to reasonable number
    if (ctx_params.n_threads > 16) {
        ctx_params.n_threads = 16;
        ctx_params.n_threads_batch = 16;
    }

    qDebug() << "LLMWorker: Creating context with" << requestedCtx << "tokens,"
             << ctx_params.n_threads << "threads";

    m_ctx = llama_init_from_model(m_model, ctx_params);
    if (!m_ctx) {
        qWarning() << "LLMWorker: Failed to create context";
        return false;
    }

    m_nCtx = static_cast<int>(llama_n_ctx(m_ctx));
    qDebug() << "LLMWorker: Context initialized successfully, n_ctx =" << m_nCtx;
    emit contextReady(m_nCtx);
    return true;
}

void LLMWorker::cleanupContext()
{
    m_nCtx = 0;
    if (m_ctx) {
        llama_free(m_ctx);
        m_ctx = nullptr;
    }
}

QString LLMWorker::buildPrompt(const QString &systemPrompt, const QString &userPrompt) const
{
    if (QString prompt = formatChatPrompt(detectPromptFamily(m_chatTemplate), m_chatTemplate,
                                          systemPrompt, userPrompt);
        !prompt.isEmpty())
        return prompt;

    // Another family: llama.cpp's built-in formatter recognises dozens of
    // non-Jinja templates (Mistral, Phi, DeepSeek, …) from the same string.
    if (!m_chatTemplate.isEmpty()) {
        const QByteArray tmpl = m_chatTemplate.toUtf8();
        const QByteArray sys = systemPrompt.toUtf8();
        const QByteArray usr = userPrompt.toUtf8();
        std::vector<llama_chat_message> msgs;
        if (!sys.isEmpty()) msgs.push_back({"system", sys.constData()});
        msgs.push_back({"user", usr.constData()});
        std::vector<char> buf(static_cast<size_t>(sys.size() + usr.size()) * 2 + 1024);
        int n = llama_chat_apply_template(tmpl.constData(), msgs.data(), msgs.size(), true,
                                          buf.data(), static_cast<int32_t>(buf.size()));
        if (n > static_cast<int>(buf.size())) {
            buf.resize(static_cast<size_t>(n) + 1);
            n = llama_chat_apply_template(tmpl.constData(), msgs.data(), msgs.size(), true,
                                          buf.data(), static_cast<int32_t>(buf.size()));
        }
        if (n > 0)
            return QString::fromUtf8(buf.data(), n);
    }

    // Last resort (no or unrecognised template): the generic format this
    // worker always used.
    if (!systemPrompt.isEmpty())
        return QString("<|system|>\n%1\n<|user|>\n%2\n<|assistant|>\n").arg(systemPrompt, userPrompt);
    return QString("<|user|>\n%1\n<|assistant|>\n").arg(userPrompt);
}

std::vector<llama_token> LLMWorker::tokenize(const QString &text, bool addBos)
{
    if (!m_vocab) {
        return {};
    }

    QByteArray utf8 = text.toUtf8();
    int n_tokens = utf8.length() + (addBos ? 1 : 0);
    std::vector<llama_token> tokens(n_tokens);

    n_tokens = llama_tokenize(m_vocab, utf8.constData(), utf8.length(),
                              tokens.data(), static_cast<int>(tokens.size()),
                              addBos, true);

    if (n_tokens < 0) {
        tokens.resize(-n_tokens);
        n_tokens = llama_tokenize(m_vocab, utf8.constData(), utf8.length(),
                                  tokens.data(), static_cast<int>(tokens.size()),
                                  addBos, true);
    }

    if (n_tokens >= 0) {
        tokens.resize(n_tokens);
    } else {
        tokens.clear();
    }

    return tokens;
}

QString LLMWorker::detokenize(const std::vector<llama_token> &tokens)
{
    if (!m_vocab || tokens.empty()) {
        return QString();
    }

    QString result;
    char buf[256];

    for (llama_token token : tokens) {
        int n = llama_token_to_piece(m_vocab, token, buf, sizeof(buf), 0, true);
        if (n > 0) {
            result += QString::fromUtf8(buf, n);
        }
    }

    return result;
}
#endif
// LCOV_EXCL_STOP

// ---- Chat formats (pure — unit-tested without a model) ----

LLMWorker::PromptFamily LLMWorker::detectPromptFamily(const QString &t)
{
    if (t.isEmpty()) return PromptFamily::Unknown;
    // Gemma 4 first: its template also mentions roles a looser check could misread.
    if (t.contains(QLatin1String("<|turn>"))) return PromptFamily::Gemma4;
    // Qwen 4 is ChatML-shaped but opens every conversation with a system turn
    // "Reasoning effort is set to <off|low|high|xhigh>." — plain ChatML would
    // leave the effort at its default (high) and the agent's token budget would
    // go to thinking.
    if (t.contains(QLatin1String("Reasoning effort is set to"))) return PromptFamily::Qwen4;
    if (t.contains(QLatin1String("<|im_start|>"))) return PromptFamily::ChatML;
    if (t.contains(QLatin1String("<start_of_turn>"))) return PromptFamily::Gemma;
    if (t.contains(QLatin1String("<|start_header_id|>"))) return PromptFamily::Llama3;
    return PromptFamily::Unknown;
}

QString LLMWorker::formatChatPrompt(PromptFamily family, const QString &embeddedTemplate,
                                    const QString &systemPrompt, const QString &userPrompt)
{
    // BOS is NOT written here: tokenize(…, addBos=true) adds it when the
    // vocabulary wants one, and a literal "<bos>" would double it.
    QString p;
    switch (family) {
    case PromptFamily::ChatML:
        if (!systemPrompt.isEmpty())
            p += QStringLiteral("<|im_start|>system\n") + systemPrompt + QStringLiteral("<|im_end|>\n");
        p += QStringLiteral("<|im_start|>user\n") + userPrompt + QStringLiteral("<|im_end|>\n");
        p += QStringLiteral("<|im_start|>assistant\n");
        // Hybrid thinking models (Qwen3, Qwen 3.5/3.6) honour enable_thinking=false
        // by starting the reply with an empty think block — the template's own
        // switch. Instruct-only models (Qwen 2.5, Qwen3 2507) have no <think>.
        if (embeddedTemplate.contains(QLatin1String("enable_thinking")))
            p += QStringLiteral("<think>\n\n</think>\n\n");
        return p;
    case PromptFamily::Qwen4:
        // The template's own "no thinking" rendering: effort off in the leading
        // system turn, the caller's system prompt as a second system turn, and
        // an assistant turn that opens with an already-closed think block.
        p += QStringLiteral("<|im_start|>system\nReasoning effort is set to off.<|im_end|>\n");
        if (!systemPrompt.isEmpty())
            p += QStringLiteral("<|im_start|>system\n") + systemPrompt + QStringLiteral("<|im_end|>\n");
        p += QStringLiteral("<|im_start|>user\n") + userPrompt + QStringLiteral("<|im_end|>\n");
        p += QStringLiteral("<|im_start|>assistant\n<think></think>");
        return p;
    case PromptFamily::Gemma4:
        // Thinking is off unless <|think|> opens the system turn.
        if (!systemPrompt.isEmpty())
            p += QStringLiteral("<|turn>system\n") + systemPrompt.trimmed() + QStringLiteral("<turn|>\n");
        p += QStringLiteral("<|turn>user\n") + userPrompt + QStringLiteral("<turn|>\n");
        p += QStringLiteral("<|turn>model\n");
        // The larger Gemma 4 models (12B, 26B-A4B, 31B) also open an EMPTY
        // thought channel when thinking is off; E2B/E4B do not. Follow the
        // template: the Jinja source spells the newline as a literal "\n".
        if (embeddedTemplate.contains(QLatin1String("<|channel>thought\\n<channel|>"))
            || embeddedTemplate.contains(QLatin1String("<|channel>thought\n<channel|>")))
            p += QStringLiteral("<|channel>thought\n<channel|>");
        return p;
    case PromptFamily::Gemma: {
        // Gemma 2/3 have no system role: the template prepends it to the first user turn.
        const QString user = systemPrompt.isEmpty() ? userPrompt
                                                    : systemPrompt + QStringLiteral("\n\n") + userPrompt;
        return QStringLiteral("<start_of_turn>user\n") + user
             + QStringLiteral("<end_of_turn>\n<start_of_turn>model\n");
    }
    case PromptFamily::Llama3:
        if (!systemPrompt.isEmpty())
            p += QStringLiteral("<|start_header_id|>system<|end_header_id|>\n\n") + systemPrompt
               + QStringLiteral("<|eot_id|>");
        p += QStringLiteral("<|start_header_id|>user<|end_header_id|>\n\n") + userPrompt
           + QStringLiteral("<|eot_id|><|start_header_id|>assistant<|end_header_id|>\n\n");
        return p;
    case PromptFamily::Unknown:
        break;
    }
    return QString();
}

QString LLMWorker::stripReasoning(const QString &text)
{
    // Reasoning comes BEFORE the answer, so only leading blocks are removed —
    // a "<think>" inside the answer (e.g. a JSON string value) is content.
    QString out = text;
    struct Block { const char *open; const char *close; };
    static constexpr std::array<Block, 2> blocks{{
        {"<think>", "</think>"},
        {"<|channel>thought", "<channel|>"},
    }};
    bool removed = true;
    while (removed) {
        removed = false;
        qsizetype lead = 0;
        while (lead < out.size() && out.at(lead).isSpace()) ++lead;
        for (const auto &b : blocks) {
            const QString open = QString::fromLatin1(b.open);
            const QString close = QString::fromLatin1(b.close);
            if (!QStringView(out).mid(lead).startsWith(open)) continue;
            const qsizetype end = out.indexOf(close, lead + open.size());
            if (end < 0) return QString();   // ran into the token limit mid-thought: no answer yet
            out.remove(0, end + close.size());
            removed = true;
            break;
        }
    }
    return out;
}
