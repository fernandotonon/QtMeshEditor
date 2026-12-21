#include "EditorDialogs.h"
#include "LLMManager.h"
#include <QJSEngine>
#include "GamificationManager.h"
#include <QCoreApplication>
#include <QStandardPaths>
#include <QDebug>
#include <QFileInfo>
#include <QUrl>
#include <QRegularExpression>
#include "AppStorage.h"

LLMManager* LLMManager::s_instance = nullptr;

LLMManager* LLMManager::instance()
{
    if (!s_instance) {
        s_instance = new LLMManager();
    }
    return s_instance;
}

LLMManager* LLMManager::qmlInstance(QQmlEngine *engine, QJSEngine *scriptEngine)
{
    Q_UNUSED(engine)
    Q_UNUSED(scriptEngine)
    // The engine owns whatever a singleton factory returns unless told
    // otherwise, and deletes it with the engine: the process-wide instance
    // would then dangle for the next engine / MainWindow (Qt 6.12 crash).
    auto* obj = instance();
    QJSEngine::setObjectOwnership(obj, QJSEngine::CppOwnership);
    return obj;
}

LLMManager::LLMManager(QObject *parent)
    : QObject(parent)
{
    m_modelsDirectory = getDefaultModelsDirectory();
    populateRecommendedModels();
    loadSettings();
    initializeWorkerThread();
    scanForModels();
    // No model is loaded at startup: a GGUF can take gigabytes of RAM/VRAM and
    // most sessions never touch the AI. The AI Chat panel loads one when it is
    // opened (AIChatManager::notifyChatOpened, gated on autoLoadModel).
}

LLMManager::~LLMManager()
{
    shutdownWorkerThread();
}

void LLMManager::initializeWorkerThread()
{
    m_workerThread = new QThread(this);
    m_worker = new LLMWorker();
    m_worker->moveToThread(m_workerThread);

    // Connect worker signals
    connect(m_worker, &LLMWorker::modelLoaded, this, &LLMManager::onWorkerModelLoaded);
    connect(m_worker, &LLMWorker::contextReady, this, &LLMManager::onWorkerContextReady);
    connect(m_worker, &LLMWorker::modelLoadError, this, &LLMManager::onWorkerModelLoadError);
    connect(m_worker, &LLMWorker::modelUnloaded, this, &LLMManager::onWorkerModelUnloaded);
    connect(m_worker, &LLMWorker::generationStarted, this, &LLMManager::onWorkerGenerationStarted);
    connect(m_worker, &LLMWorker::generationProgress, this, &LLMManager::onWorkerGenerationProgress);
    connect(m_worker, &LLMWorker::generationCompleted, this, &LLMManager::onWorkerGenerationCompleted);
    connect(m_worker, &LLMWorker::generationError, this, &LLMManager::onWorkerGenerationError);
    connect(m_worker, &LLMWorker::generationStopped, this, &LLMManager::onWorkerGenerationStopped);

    // Initialize backend on the worker thread after it starts
    connect(m_workerThread, &QThread::started, m_worker, &LLMWorker::initBackend);

    // Cleanup on thread finished
    connect(m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);

    m_workerThread->start();
    qDebug() << "LLMManager: Worker thread started";
}

void LLMManager::shutdownWorkerThread()
{
    if (m_worker) {
        m_worker->requestStop();
        // Unload model on worker thread before stopping to free Metal resources
        if (m_workerThread && m_workerThread->isRunning())
            QMetaObject::invokeMethod(m_worker, &LLMWorker::unloadModel, Qt::BlockingQueuedConnection);
    }

    if (m_workerThread) {
        m_workerThread->quit();
        m_workerThread->wait();
        qDebug() << "LLMManager: Worker thread stopped";
    }
}

QString LLMManager::getDefaultModelsDirectory() const
{
    return AppStorage::llmModelsRoot();
}

void LLMManager::populateRecommendedModels()
{
    m_recommendedModels.clear();

    // Recommended GGUF models from Hugging Face — ordered by size (smallest
    // first). Every URL is a SINGLE-FILE Q4_K_M (our downloader cannot
    // reassemble -00001-of-0000N splits) that resolved when this list was
    // last verified (2026-12-04). Gemma 4 and Qwen 3.5/3.6/3.8 are hybrid
    // "thinking" models: LLMWorker::formatChatPrompt formats them in their own
    // chat template with thinking OFF, so the agent's token budget goes to
    // its JSON. Superseded entries (Gemma 3 4B/12B/27B, Llama 3.2 3B,
    // Qwen 2.5, Qwen3 2507) were dropped from the catalog; files users
    // already downloaded are still listed by scanForModels and keep working.

    m_recommendedModels.append({
        "Gemma 3 1B Q4_K_M",
        "gemma-3-1b-it-Q4_K_M.gguf",
        "https://huggingface.co/bartowski/google_gemma-3-1b-it-GGUF/resolve/main/google_gemma-3-1b-it-Q4_K_M.gguf",
        "Google's Gemma 3 1B. The smallest option: fast single-step commands on any machine, too small for multi-step agent tasks.",
        806058496, // ~0.8GB
        false
    });
    m_recommendedModels.append({
        "Qwen 3.5 4B Q4_K_M",
        "Qwen3.5-4B-Q4_K_M.gguf",
        "https://huggingface.co/unsloth/Qwen3.5-4B-GGUF/resolve/main/Qwen3.5-4B-Q4_K_M.gguf",
        "Qwen 3.5 4B. The best small model for the AI agent's multi-step tool calls; fits 8 GB machines. Apache-2.0.",
        2740937888, // ~2.7GB
        false
    });
    m_recommendedModels.append({
        "Gemma 4 E4B Q4_K_M",
        "gemma-4-E4B-it-Q4_K_M.gguf",
        "https://huggingface.co/unsloth/gemma-4-E4B-it-GGUF/resolve/main/gemma-4-E4B-it-Q4_K_M.gguf",
        "Google's Gemma 4 E4B (4B effective; the file is larger because of per-layer embeddings). Good all-rounder for 8 GB machines. Apache-2.0.",
        4977171584, // ~5.0GB
        false
    });
    m_recommendedModels.append({
        "Qwen 3.5 9B Q4_K_M",
        "Qwen3.5-9B-Q4_K_M.gguf",
        "https://huggingface.co/unsloth/Qwen3.5-9B-GGUF/resolve/main/Qwen3.5-9B-Q4_K_M.gguf",
        "Qwen 3.5 9B. Strong instruction following and tool use: the recommended AI-agent model on 16 GB machines. Apache-2.0.",
        5680522464, // ~5.7GB
        false
    });
    m_recommendedModels.append({
        "Gemma 4 12B Q4_K_M",
        "gemma-4-12b-it-Q4_K_M.gguf",
        "https://huggingface.co/unsloth/gemma-4-12b-it-GGUF/resolve/main/gemma-4-12b-it-Q4_K_M.gguf",
        "Google's Gemma 4 12B. High quality, holds up well on long chains of tool calls; needs 16 GB RAM. Apache-2.0.",
        7121861440, // ~7.1GB
        false
    });
    m_recommendedModels.append({
        "Qwen 3.8 27B Q4_K_M",
        "Qwen3.8-27B-UD-Q4_K_M.gguf",
        "https://huggingface.co/unsloth/Qwen3.8-27B-GGUF/resolve/main/Qwen3.8-27B-UD-Q4_K_M.gguf",
        "Qwen 3.8 27B dense. Top-tier local tool caller and coder; needs 24 GB RAM. Apache-2.0.",
        16564259744, // ~16.6GB
        false
    });
    m_recommendedModels.append({
        "Gemma 4 26B-A4B Q4_K_M",
        "gemma-4-26B-A4B-it-UD-Q4_K_M.gguf",
        "https://huggingface.co/unsloth/gemma-4-26B-A4B-it-GGUF/resolve/main/gemma-4-26B-A4B-it-UD-Q4_K_M.gguf",
        "Gemma 4 26B mixture-of-experts (4B active): near-27B quality at small-model speed. Needs 24 GB RAM. Apache-2.0.",
        16947541728, // ~17GB
        false
    });
    m_recommendedModels.append({
        "Qwen 3.6 35B-A3B Q4_K_M",
        "Qwen3.6-35B-A3B-UD-Q4_K_M.gguf",
        "https://huggingface.co/unsloth/Qwen3.6-35B-A3B-GGUF/resolve/main/Qwen3.6-35B-A3B-UD-Q4_K_M.gguf",
        "Qwen 3.6 35B mixture-of-experts (3B active): the strongest local model here, fast per token. Needs 32 GB RAM (the weights plus the KV cache). Apache-2.0.",
        22134528992, // ~22GB
        false
    });
}

bool LLMManager::isModelLoaded() const
{
    return m_worker && m_worker->isModelLoaded();
}

QStringList LLMManager::availableModels() const
{
    return m_availableModels;
}

QList<ModelInfo> LLMManager::getRecommendedModels() const
{
    return m_recommendedModels;
}

void LLMManager::setModelsDirectory(const QString &dir)
{
    if (m_modelsDirectory != dir) {
        m_modelsDirectory = dir;
        QDir().mkpath(dir);
        scanForModels();
        saveSettings();
        emit modelsDirectoryChanged();
    }
}

LLMSettings LLMManager::getSettings() const
{
    return m_settings;
}

void LLMManager::setSettings(const LLMSettings &settings)
{
    m_settings = settings;
    if (m_worker) {
        QMetaObject::invokeMethod(m_worker, [this, settings]() {
            m_worker->setSettings(settings);
        }, Qt::QueuedConnection);
    }
    saveSettings();
}

bool LLMManager::isGenerating() const
{
    return m_worker && m_worker->isGenerating();
}

QString LLMManager::getOgre3DSystemPrompt()
{
    return R"(You generate Ogre3D material scripts. Output ONLY the material script, nothing else.

RULES:
1. Output ONLY the material script - no markdown, no explanations
2. Keep the same material name if modifying an existing material
3. All color values must be NUMBERS between 0.0 and 1.0
4. When the material needs a realistic look (e.g., wood, metal, stone, fabric) AND available textures are listed below, add a texture_unit with a descriptive filename like "oak_wood.png" or "rusty_metal.png"
5. Do NOT add texture_unit if no available textures are listed — the system may not support texture generation
6. For simple color changes, only modify ambient/diffuse/specular/emissive values

BASIC STRUCTURE:
material NAME
{
    technique
    {
        pass
        {
            ambient R G B
            diffuse R G B
            specular R G B SHININESS
            emissive R G B
        }
    }
}

COMMON COLORS (R G B values):
- red: 1.0 0.0 0.0
- green: 0.0 1.0 0.0
- blue: 0.0 0.0 1.0
- yellow: 1.0 1.0 0.0
- white: 1.0 1.0 1.0
- black: 0.0 0.0 0.0
- orange: 1.0 0.5 0.0
- purple: 0.5 0.0 1.0
- cyan: 0.0 1.0 1.0

EXAMPLE - Green shiny material:
material MyMaterial
{
    technique
    {
        pass
        {
            ambient 0.0 0.2 0.0
            diffuse 0.0 0.8 0.0
            specular 0.5 1.0 0.5 64
            emissive 0.0 0.0 0.0
        }
    }
}

ADVANCED (only use when requested):
- scene_blend add|alpha_blend : For transparency/glow
- depth_write off : For transparent materials
- lighting off : Disable dynamic lighting
- texture_unit { texture <file> } : Only if textures requested)";
}

void LLMManager::loadModel(const QString &modelName)
{
    QString modelPath = getModelFilePath(modelName);
    if (modelPath.isEmpty() || !QFileInfo::exists(modelPath)) {
        emit modelLoadError(QString("Model file not found: %1").arg(modelName));
        return;
    }

    // LCOV_EXCL_START — requires a real GGUF model file
    m_isLoading = true;
    emit isLoadingChanged();
    emit modelLoadStarted(modelName);
    m_currentModelName = modelName;

    QMetaObject::invokeMethod(m_worker, [this, modelPath]() {
        m_worker->setSettings(m_settings);
        m_worker->loadModel(modelPath);
    }, Qt::QueuedConnection);
    // LCOV_EXCL_STOP
}

// Settings setters for QML
void LLMManager::setContextSize(int value)
{
    if (m_settings.contextSize != value) {
        m_settings.contextSize = value;
        saveSettings();
        emit settingsChanged();
    }
}

void LLMManager::setMaxTokens(int value)
{
    if (m_settings.maxTokens != value) {
        m_settings.maxTokens = value;
        saveSettings();
        emit settingsChanged();
    }
}

void LLMManager::setTemperature(float value)
{
    if (m_settings.temperature != value) {
        m_settings.temperature = value;
        saveSettings();
        emit settingsChanged();
    }
}

void LLMManager::setGpuLayers(int value)
{
    if (m_settings.gpuLayers != value) {
        m_settings.gpuLayers = value;
        saveSettings();
        emit settingsChanged();
    }
}

void LLMManager::setAutoLoadModel(bool value)
{
    if (m_autoLoadModel != value) {
        m_autoLoadModel = value;
        saveSettings();
        emit autoLoadModelChanged();
    }
}

void LLMManager::tryAutoLoadModel()
{
    if (!m_autoLoadModel || m_lastModelName.isEmpty() || isModelLoaded() || m_isLoading) {
        return;
    }

    // Check if the model file exists
    if (!modelFileExists(m_lastModelName)) {
        qDebug() << "LLMManager: Auto-load model not found:" << m_lastModelName;
        return;
    }

    // LCOV_EXCL_START — requires a downloaded model file
    qDebug() << "LLMManager: Auto-loading model:" << m_lastModelName;
    loadModel(m_lastModelName);
    // LCOV_EXCL_STOP
}

void LLMManager::loadModelFromPath(const QString &filePath)
{
    if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
        emit modelLoadError(QString("File not found: %1").arg(filePath));
        return;
    }

    // LCOV_EXCL_START — requires a real GGUF model file
    QFileInfo info(filePath);
    m_currentModelName = info.completeBaseName();
    m_isLoading = true;
    emit isLoadingChanged();
    emit modelLoadStarted(m_currentModelName);

    QMetaObject::invokeMethod(m_worker, [this, filePath]() {
        m_worker->setSettings(m_settings);
        m_worker->loadModel(filePath);
    }, Qt::QueuedConnection);
    // LCOV_EXCL_STOP
}

void LLMManager::setModelsDirectoryFromUrl(const QUrl &url)
{
    setModelsDirectory(url.toLocalFile());
}

void LLMManager::browseForModelsDirectory()
{
    QString dir = EditorDialogs::pick(nullptr, EditorDialogs::Selection::Folder,
        "Select Models Directory",
        m_modelsDirectory);
    if (!dir.isEmpty())
        setModelsDirectory(dir);
}

void LLMManager::browseForModelFile()
{
    QString file = EditorDialogs::pick(nullptr, EditorDialogs::Selection::Open,
        "Load AI Model",
        m_modelsDirectory,
        "GGUF models (*.gguf);;Binary models (*.bin);;All files (*)"
    );
    if (!file.isEmpty())
        loadModelFromPath(file);
}

bool LLMManager::deleteModelFile(const QString &fileName)
{
    const QString name = QFileInfo(fileName).fileName();   // strip any directory part
    if (name.isEmpty() || name != fileName.trimmed() || name.contains(QLatin1String(".."))) {
        qWarning() << "LLMManager: refusing to delete a path outside the models directory:" << fileName;
        return false;
    }
    const QString path = QDir(m_modelsDirectory).filePath(name);
    const bool exists = QFileInfo::exists(path) || QFileInfo::exists(path + QLatin1String(".part"));
    if (!exists) return false;
    if (isActiveModelFile(name)) {
        // The worker still maps this file until its queued unloadModel() ran;
        // delete it from onWorkerModelUnloaded instead of racing the mapping.
        m_pendingDeletions << path;
        unloadModel();
        qDebug() << "LLMManager: model file deletion deferred until the model is unloaded" << path;
        return true;
    }
    const bool removed = removeModelFileNow(path);
    if (removed) scanForModels();
    return removed;
}

int LLMManager::deleteAllModelFiles()
{
    int count = 0;
    QDir dir(m_modelsDirectory);
    if (!dir.exists()) return 0;
    // the same set scanForModels() lists (.gguf AND .bin), plus their partials
    for (const QFileInfo& fi : dir.entryInfoList({"*.gguf", "*.gguf.part", "*.bin", "*.bin.part"}, QDir::Files)) {
        if (isActiveModelFile(fi.fileName())) { m_pendingDeletions << fi.absoluteFilePath(); ++count; continue; }
        if (QFile::remove(fi.absoluteFilePath())) ++count;
    }
    if (!m_pendingDeletions.isEmpty()) unloadModel();
    if (count) scanForModels();
    return count;
}

bool LLMManager::isActiveModelFile(const QString& fileName) const
{
    if (!isModelLoaded() || m_currentModelName.isEmpty()) return false;
    QString stem = fileName;
    if (stem.endsWith(QLatin1String(".part"))) stem.chop(5);
    return m_currentModelName == stem || m_currentModelName == QFileInfo(stem).completeBaseName();
}

bool LLMManager::removeModelFileNow(const QString& path)
{
    bool removed = false;
    if (QFileInfo::exists(path)) removed = QFile::remove(path);
    if (QFileInfo::exists(path + QLatin1String(".part"))) removed = QFile::remove(path + QLatin1String(".part")) || removed;
    if (removed) qDebug() << "LLMManager: deleted model file" << path;
    return removed;
}

void LLMManager::unloadModel()
{
    if (m_worker) {
        QMetaObject::invokeMethod(m_worker, [this]() {
            m_worker->unloadModel();
        }, Qt::QueuedConnection);
    }
}

void LLMManager::scanForModels()
{
    m_availableModels.clear();

    QDir modelsDir(m_modelsDirectory);
    if (!modelsDir.exists()) {
        modelsDir.mkpath(".");
    }

    QStringList filters;
    filters << "*.gguf" << "*.bin";
    QFileInfoList files = modelsDir.entryInfoList(filters, QDir::Files);

    for (const QFileInfo &file : files) {
        m_availableModels.append(file.completeBaseName());
    }

    // Update recommended models download status
    for (int i = 0; i < m_recommendedModels.size(); ++i) {
        QString filePath = modelsDir.filePath(m_recommendedModels[i].fileName);
        m_recommendedModels[i].isDownloaded = QFileInfo::exists(filePath);
    }

    qDebug() << "LLMManager: Found" << m_availableModels.size() << "models in" << m_modelsDirectory;
    emit availableModelsChanged();
}

void LLMManager::generateText(const QString &systemPrompt, const QString &userPrompt, int maxTokensOverride)
{
    if (!isModelLoaded()) {
        emit generationError("No model loaded. Please load a model first.");
        return;
    }
    m_rawTextMode = true;
    QMetaObject::invokeMethod(m_worker, [this, systemPrompt, userPrompt, maxTokensOverride]() {
        m_worker->generate(systemPrompt, userPrompt, maxTokensOverride);
    }, Qt::QueuedConnection);
}

void LLMManager::generateMaterial(const QString &prompt, const QString &currentMaterial, const QStringList &availableTextures)
{
    if (!isModelLoaded()) {
        emit generationError("No model loaded. Please load a model first.");
        return;
    }

    GamificationManager::noteFeature(QStringLiteral("ai_assist"));

    // LCOV_EXCL_START — requires a loaded LLM model
    // Store for potential retry
    m_pendingPrompt = prompt;
    m_pendingCurrentMaterial = currentMaterial;
    m_pendingAvailableTextures = availableTextures;
    m_retryCount = 0;

    QString userPrompt = buildUserPrompt(prompt, currentMaterial, availableTextures);

    QMetaObject::invokeMethod(m_worker, [this, userPrompt]() {
        m_worker->generate(getOgre3DSystemPrompt(), userPrompt);
    }, Qt::QueuedConnection);
    // LCOV_EXCL_STOP
}

QString LLMManager::buildUserPrompt(const QString &prompt, const QString &currentMaterial, const QStringList &availableTextures) const
{
    QString userPrompt;
    QString lowerPrompt = prompt.toLower();

    // Only include textures if the user's prompt mentions texture-related keywords
    bool needsTextures = lowerPrompt.contains("texture") ||
                         lowerPrompt.contains("image") ||
                         lowerPrompt.contains("picture") ||
                         lowerPrompt.contains("map") ||
                         lowerPrompt.contains("bitmap") ||
                         lowerPrompt.contains(".png") ||
                         lowerPrompt.contains(".jpg") ||
                         lowerPrompt.contains(".dds");

    QString texturesSection;
    if (needsTextures && !availableTextures.isEmpty()) {
        // Filter to only include image-like textures (exclude internal Ogre textures)
        QStringList filteredTextures;
        for (const QString &tex : availableTextures) {
            // Skip internal Ogre textures and non-image resources
            if (!tex.startsWith("Ogre/") &&
                !tex.startsWith("RTT") &&
                !tex.startsWith("__") &&
                !tex.contains("RenderTarget") &&
                (tex.endsWith(".png", Qt::CaseInsensitive) ||
                 tex.endsWith(".jpg", Qt::CaseInsensitive) ||
                 tex.endsWith(".jpeg", Qt::CaseInsensitive) ||
                 tex.endsWith(".dds", Qt::CaseInsensitive) ||
                 tex.endsWith(".tga", Qt::CaseInsensitive) ||
                 tex.endsWith(".bmp", Qt::CaseInsensitive))) {
                filteredTextures.append(tex);
            }
        }

        if (!filteredTextures.isEmpty()) {
            // Limit to reasonable number to avoid prompt bloat
            int maxTextures = qMin(filteredTextures.size(), 30);
            QStringList limitedTextures = filteredTextures.mid(0, maxTextures);

            texturesSection = QString("\nAVAILABLE TEXTURES (use ONLY from this list):\n%1\n")
                                  .arg(limitedTextures.join(", "));
        }
    }

    if (!currentMaterial.isEmpty()) {
        userPrompt = QString("Current material (keep the same name):\n%1\n%2\nRequest: %3")
                         .arg(currentMaterial)
                         .arg(texturesSection)
                         .arg(prompt);
    } else {
        userPrompt = QString("%1Create: %2")
                         .arg(texturesSection)
                         .arg(prompt);
    }

    return userPrompt;
}

void LLMManager::stopGeneration()
{
    if (m_worker) {
        m_worker->requestStop();
    }
}

void LLMManager::saveSettings()
{
    QSettings settings;
    settings.beginGroup("LLM");
    settings.setValue("modelsDirectory", m_modelsDirectory);
    settings.setValue("contextSize", m_settings.contextSize);
    settings.setValue("maxTokens", m_settings.maxTokens);
    settings.setValue("temperature", static_cast<double>(m_settings.temperature));
    settings.setValue("gpuLayers", m_settings.gpuLayers);
    settings.setValue("threads", m_settings.threads);
    settings.setValue("topP", static_cast<double>(m_settings.topP));
    settings.setValue("topK", m_settings.topK);
    settings.setValue("repeatPenalty", static_cast<double>(m_settings.repeatPenalty));
    // "autoLoadOnChatOpen" replaced the old "autoLoadModel" (load at app startup,
    // default off): loading now happens when the AI Chat opens, default on.
    settings.setValue("autoLoadOnChatOpen", m_autoLoadModel);
    // Save last model name when a model is loaded
    if (!m_currentModelName.isEmpty()) {
        settings.setValue("lastModel", m_currentModelName);
    }
    settings.endGroup();
}

void LLMManager::loadSettings()
{
    QSettings settings;
    settings.beginGroup("LLM");
    m_modelsDirectory = settings.value("modelsDirectory", getDefaultModelsDirectory()).toString();
    m_settings.contextSize = settings.value("contextSize", 8192).toInt();
    m_settings.maxTokens = settings.value("maxTokens", 2048).toInt();
    m_settings.temperature = settings.value("temperature", 0.7).toFloat();
    m_settings.gpuLayers = settings.value("gpuLayers", 99).toInt();
    m_settings.threads = settings.value("threads", 0).toInt();
    m_settings.topP = settings.value("topP", 0.9).toFloat();
    m_settings.topK = settings.value("topK", 40).toInt();
    m_settings.repeatPenalty = settings.value("repeatPenalty", 1.1).toFloat();
    m_autoLoadModel = settings.value("autoLoadOnChatOpen", true).toBool();
    m_lastModelName = settings.value("lastModel", "").toString();
    settings.endGroup();
}

QString LLMManager::getModelFilePath(const QString &modelName) const
{
    QDir modelsDir(m_modelsDirectory);

    // First check if it's a full filename with extension
    QString directPath = modelsDir.filePath(modelName);
    if (QFileInfo::exists(directPath)) {
        return directPath;
    }

    // Try with .gguf extension
    QString ggufPath = modelsDir.filePath(modelName + ".gguf");
    if (QFileInfo::exists(ggufPath)) {
        return ggufPath;
    }

    // Try with .bin extension
    QString binPath = modelsDir.filePath(modelName + ".bin");
    if (QFileInfo::exists(binPath)) {
        return binPath;
    }

    // Check in recommended models
    for (const ModelInfo &info : m_recommendedModels) {
        if (info.name == modelName) {
            QString path = modelsDir.filePath(info.fileName);
            if (QFileInfo::exists(path)) {
                return path;
            }
        }
    }

    return QString();
}

bool LLMManager::modelFileExists(const QString &modelName) const
{
    return !getModelFilePath(modelName).isEmpty();
}

QVariantList LLMManager::getAvailableModelsInfo() const
{
    QVariantList result;
    QDir modelsDir(m_modelsDirectory);

    for (const QString &modelName : m_availableModels) {
        QFileInfo fileInfo(modelsDir.filePath(modelName + ".gguf"));
        if (!fileInfo.exists()) {
            fileInfo = QFileInfo(modelsDir.filePath(modelName + ".bin"));
        }

        QVariantMap info;
        info["name"] = modelName;
        info["fileName"] = fileInfo.fileName();
        info["size"] = fileInfo.size();
        info["isDownloaded"] = true;
        result.append(info);
    }

    return result;
}

QVariantList LLMManager::getRecommendedModelsInfo() const
{
    QVariantList result;
    for (const ModelInfo &info : m_recommendedModels) {
        result.append(info.toVariantMap());
    }
    return result;
}

// LCOV_EXCL_START — worker signal handlers require a loaded/running LLM model
void LLMManager::onWorkerModelLoaded(const QString &modelPath)
{
    qDebug() << "LLMManager: Model loaded:" << modelPath;
    m_currentModelPath = modelPath;
    m_isLoading = false;
    emit isLoadingChanged();
    emit modelLoadCompleted(m_currentModelName);
    emit modelLoadedChanged();
    emit currentModelNameChanged();
    saveSettings(); // Save last loaded model
    if (m_lastModelName != m_currentModelName) {
        m_lastModelName = m_currentModelName;
        emit lastModelNameChanged();
    }
}

void LLMManager::onWorkerContextReady(int nCtx)
{
    if (m_effectiveContextSize == nCtx) return;
    m_effectiveContextSize = nCtx;
    emit effectiveContextSizeChanged();
}

void LLMManager::onWorkerModelLoadError(const QString &error)
{
    qWarning() << "LLMManager: Model load error:" << error;
    m_currentModelPath.clear();
    m_isLoading = false;
    emit isLoadingChanged();
    m_currentModelName.clear();
    emit modelLoadError(error);
    emit modelLoadedChanged();
    emit currentModelNameChanged();
}

void LLMManager::onWorkerModelUnloaded()
{
    if (m_effectiveContextSize != 0) {
        m_effectiveContextSize = 0;
        emit effectiveContextSizeChanged();
    }
    qDebug() << "LLMManager: Model unloaded";
    m_currentModelPath.clear();
    // Don't clear the model name if we're loading a new model (switching models)
    if (!m_isLoading) {
        m_currentModelName.clear();
        emit currentModelNameChanged();
    }
    if (!m_pendingDeletions.isEmpty()) {
        // the worker released the mapping — now the deferred deletes are safe
        const QStringList pending = m_pendingDeletions;
        m_pendingDeletions.clear();
        QStringList removed, failed;
        for (const QString& path : pending) {
            if (removeModelFileNow(path)) removed << QFileInfo(path).fileName();
            else                          failed  << QFileInfo(path).fileName();
        }
        if (!removed.isEmpty()) scanForModels();
        // The callers returned optimistically (the removal had not happened
        // yet) — this is the only place that knows what actually went.
        emit deferredDeletionFinished(removed, failed);
    }
    emit modelUnloaded();
    emit modelLoadedChanged();
}

void LLMManager::onWorkerGenerationStarted()
{
    emit generationStarted();
    emit isGeneratingChanged();
}

void LLMManager::onWorkerGenerationProgress(const QString &partialText, float progress)
{
    emit generationProgress(partialText, progress);
}

void LLMManager::onWorkerGenerationCompleted(const QString &fullText)
{
    // Raw text mode (e.g. AI Chat) — skip material cleanup/validation entirely
    if (m_rawTextMode) {
        m_rawTextMode = false;
        m_retryCount = 0;
        emit generationCompleted(fullText);
        emit isGeneratingChanged();
        return;
    }

    // Clean up the generated script
    QString cleanedScript = cleanupGeneratedScript(fullText);

    // Validate the script
    QString errorMessage;
    if (validateMaterialScript(cleanedScript, errorMessage)) {
        // Valid script - emit and reset
        m_retryCount = 0;
        emit generationCompleted(cleanedScript);
        emit isGeneratingChanged();
    } else {
        // Invalid script - retry if we haven't exceeded max retries
        m_retryCount++;
        qDebug() << "LLMManager: Invalid script generated (" << errorMessage << "), retry" << m_retryCount << "of" << MAX_RETRIES;

        if (m_retryCount <= MAX_RETRIES) {
            // Build a correction prompt with the error information
            QString basePrompt = buildUserPrompt(m_pendingPrompt, m_pendingCurrentMaterial, m_pendingAvailableTextures);
            QString correctionPrompt = QString(
                "The previous output was invalid: %1\n\n"
                "IMPORTANT: Output ONLY a valid Ogre3D material script with:\n"
                "- Proper numeric values (0.0 to 1.0 for colors)\n"
                "- Balanced braces (every { must have a matching })\n"
                "- No markdown or explanations\n\n%2")
                .arg(errorMessage)
                .arg(basePrompt);

            QMetaObject::invokeMethod(m_worker, [this, correctionPrompt]() {
                m_worker->generate(getOgre3DSystemPrompt(), correctionPrompt);
            }, Qt::QueuedConnection);
        } else {
            // Max retries exceeded - emit what we have with a warning
            m_retryCount = 0;
            qWarning() << "LLMManager: Max retries exceeded, returning potentially invalid script";
            emit generationCompleted(cleanedScript);
            emit isGeneratingChanged();
        }
    }
}

void LLMManager::onWorkerGenerationError(const QString &error)
{
    m_rawTextMode = false;
    emit generationError(error);
    emit isGeneratingChanged();
}

void LLMManager::onWorkerGenerationStopped()
{
    m_rawTextMode = false;
    m_retryCount = 0;
    emit generationStopped();
    emit isGeneratingChanged();
}
// LCOV_EXCL_STOP

QString LLMManager::cleanupGeneratedScript(const QString &script) const
{
    QString cleaned = script.trimmed();

    // Remove markdown code blocks if present
    if (cleaned.startsWith("```")) {
        int firstNewline = cleaned.indexOf('\n');
        if (firstNewline != -1) {
            cleaned = cleaned.mid(firstNewline + 1);
        }
    }
    if (cleaned.endsWith("```")) {
        cleaned = cleaned.left(cleaned.length() - 3).trimmed();
    }

    // Find the material block - look for "material " at start of a line
    QRegularExpression materialStart("^material\\s+", QRegularExpression::MultilineOption);
    QRegularExpressionMatch match = materialStart.match(cleaned);
    if (match.hasMatch()) {
        cleaned = cleaned.mid(match.capturedStart());
    }

    // Remove any text after the last closing brace that ends the material
    int braceCount = 0;
    int materialEnd = -1;
    bool inMaterial = false;

    for (int i = 0; i < cleaned.length(); ++i) {
        QChar c = cleaned[i];
        if (c == '{') {
            braceCount++;
            inMaterial = true;
        } else if (c == '}') {
            braceCount--;
            if (inMaterial && braceCount == 0) {
                materialEnd = i;
                break;
            }
        }
    }

    if (materialEnd != -1) {
        cleaned = cleaned.left(materialEnd + 1);
    }

    return cleaned.trimmed();
}

bool LLMManager::validateMaterialScript(const QString &script, QString &errorMessage) const
{
    QString cleaned = script.trimmed();

    // Check basic structure
    if (!cleaned.startsWith("material ")) {
        errorMessage = "Script must start with 'material'";
        return false;
    }

    // Check for balanced braces
    int braceCount = 0;
    for (QChar c : cleaned) {
        if (c == '{') braceCount++;
        if (c == '}') braceCount--;
        if (braceCount < 0) {
            errorMessage = "Unbalanced braces (extra closing brace)";
            return false;
        }
    }
    if (braceCount != 0) {
        errorMessage = "Unbalanced braces (missing closing brace)";
        return false;
    }

    // Check for required sections
    if (!cleaned.contains("technique")) {
        errorMessage = "Missing 'technique' block";
        return false;
    }
    if (!cleaned.contains("pass")) {
        errorMessage = "Missing 'pass' block";
        return false;
    }

    // Check for common errors - invalid values in property lines
    QStringList lines = cleaned.split('\n');
    QRegularExpression propertyPattern("^\\s*(ambient|diffuse|specular|emissive)\\s+(.+)$");

    for (const QString &line : lines) {
        QRegularExpressionMatch match = propertyPattern.match(line);
        if (match.hasMatch()) {
            QString values = match.captured(2).trimmed();
            // Check if values contain non-numeric words (except for valid keywords)
            QStringList parts = values.split(QRegularExpression("\\s+"));
            for (const QString &part : parts) {
                // Skip if it's a number
                bool isNumber = false;
                part.toFloat(&isNumber);
                if (isNumber) continue;

                // Invalid word in property value
                errorMessage = QString("Invalid value '%1' in %2 property").arg(part).arg(match.captured(1));
                return false;
            }
        }
    }

    return true;
}
