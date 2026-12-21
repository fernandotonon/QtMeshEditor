#ifndef LLMMANAGER_H
#define LLMMANAGER_H

#include <QObject>
#include <QThread>
#include <QSettings>
#include <QStringList>
#include <QVariantMap>
#include <QDir>
#include <QUrl>
#include <QQmlEngine>
#include <QJSEngine>
#include "LLMWorker.h"

struct ModelInfo {
    QString name;
    QString fileName;
    QString url;
    QString description;
    qint64 size;
    bool isDownloaded;

    QVariantMap toVariantMap() const {
        return {
            {"name", name},
            {"fileName", fileName},
            {"url", url},
            {"description", description},
            {"size", size},
            {"isDownloaded", isDownloaded}
        };
    }
};

class LLMManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool modelLoaded READ isModelLoaded NOTIFY modelLoadedChanged)
    Q_PROPERTY(QString currentModelName READ currentModelName NOTIFY currentModelNameChanged)
    Q_PROPERTY(bool isGenerating READ isGenerating NOTIFY isGeneratingChanged)
    Q_PROPERTY(bool isLoading READ isLoading NOTIFY isLoadingChanged)
    Q_PROPERTY(QStringList availableModels READ availableModels NOTIFY availableModelsChanged)
    Q_PROPERTY(QString modelsDirectory READ modelsDirectory WRITE setModelsDirectory NOTIFY modelsDirectoryChanged)
    Q_PROPERTY(QUrl modelsDirectoryUrl READ modelsDirectoryUrl NOTIFY modelsDirectoryChanged)
    Q_PROPERTY(QVariantList recommendedModels READ getRecommendedModelsInfo NOTIFY availableModelsChanged)

    // Settings properties for QML binding
    Q_PROPERTY(int contextSize READ contextSize WRITE setContextSize NOTIFY settingsChanged)
    // The window the loaded model actually got (setting clamped to the model's
    // training limit); 0 while no model is loaded.
    Q_PROPERTY(int effectiveContextSize READ effectiveContextSize NOTIFY effectiveContextSizeChanged)
    Q_PROPERTY(int maxTokens READ maxTokens WRITE setMaxTokens NOTIFY settingsChanged)
    Q_PROPERTY(float temperature READ temperature WRITE setTemperature NOTIFY settingsChanged)
    Q_PROPERTY(int gpuLayers READ gpuLayers WRITE setGpuLayers NOTIFY settingsChanged)
    Q_PROPERTY(bool autoLoadModel READ autoLoadModel WRITE setAutoLoadModel NOTIFY autoLoadModelChanged)
    Q_PROPERTY(QString lastModelName READ lastModelName NOTIFY lastModelNameChanged)

public:
    static LLMManager* instance();
    static LLMManager* qmlInstance(QQmlEngine *engine, QJSEngine *scriptEngine);

    // Model management
    bool isModelLoaded() const;
    bool isLoading() const { return m_isLoading; }
    QString currentModelName() const { return m_currentModelName; }
    QString currentModelPath() const { return m_currentModelPath; }
    QStringList availableModels() const;
    QList<ModelInfo> getRecommendedModels() const;

    // Settings
    QString modelsDirectory() const { return m_modelsDirectory; }
    QUrl modelsDirectoryUrl() const { return QUrl::fromLocalFile(m_modelsDirectory); }
    void setModelsDirectory(const QString &dir);
    LLMSettings getSettings() const;
    void setSettings(const LLMSettings &settings);

    // Settings accessors for QML
    int contextSize() const { return m_settings.contextSize; }
    int effectiveContextSize() const { return m_effectiveContextSize; }
    void setContextSize(int value);
    int maxTokens() const { return m_settings.maxTokens; }
    void setMaxTokens(int value);
    float temperature() const { return m_settings.temperature; }
    void setTemperature(float value);
    int gpuLayers() const { return m_settings.gpuLayers; }
    void setGpuLayers(int value);
    bool autoLoadModel() const { return m_autoLoadModel; }
    void setAutoLoadModel(bool value);
    QString lastModelName() const { return m_lastModelName; }

    // Generation state
    bool isGenerating() const;

    // System prompt for Ogre3D materials
    static QString getOgre3DSystemPrompt();

public slots:
    // Model operations
    Q_INVOKABLE void loadModel(const QString &modelName);
    Q_INVOKABLE void loadModelFromPath(const QString &filePath);
    Q_INVOKABLE void setModelsDirectoryFromUrl(const QUrl &url);
    Q_INVOKABLE void browseForModelsDirectory();
    Q_INVOKABLE void browseForModelFile();
    Q_INVOKABLE void unloadModel();
    /// Delete one downloaded GGUF (by file name, inside modelsDirectory only —
    /// paths are refused) plus any `.part`; unloads it first if it is the
    /// loaded model. Returns false when nothing was removed.
    Q_INVOKABLE bool deleteModelFile(const QString &fileName);
    /// Delete every *.gguf (+ .part) in modelsDirectory. Returns the count.
    Q_INVOKABLE int deleteAllModelFiles();
    /// True while a file deletion waits for the worker to release the model.
    bool hasPendingDeletions() const { return !m_pendingDeletions.isEmpty(); }
    Q_INVOKABLE void scanForModels();
    Q_INVOKABLE void tryAutoLoadModel();

    // Generation
    Q_INVOKABLE void generateMaterial(const QString &prompt, const QString &currentMaterial = QString(), const QStringList &availableTextures = QStringList());
    Q_INVOKABLE void generateText(const QString &systemPrompt, const QString &userPrompt, int maxTokensOverride = 0);
    Q_INVOKABLE void stopGeneration();

    // Settings
    Q_INVOKABLE void saveSettings();
    Q_INVOKABLE void loadSettings();

    // Utility
    Q_INVOKABLE QString getModelFilePath(const QString &modelName) const;
    Q_INVOKABLE bool modelFileExists(const QString &modelName) const;
    Q_INVOKABLE QVariantList getAvailableModelsInfo() const;
    Q_INVOKABLE QVariantList getRecommendedModelsInfo() const;

public:
    // Script validation (internal use - cannot be slots due to reference parameter)
    bool validateMaterialScript(const QString &script, QString &errorMessage) const;
    QString cleanupGeneratedScript(const QString &script) const;

signals:
    void modelLoadedChanged();
    void currentModelNameChanged();
    void isGeneratingChanged();
    void isLoadingChanged();
    void availableModelsChanged();
    void modelsDirectoryChanged();
    void settingsChanged();
    void effectiveContextSizeChanged();
    void autoLoadModelChanged();
    void lastModelNameChanged();

    void modelLoadStarted(const QString &modelName);
    void modelLoadProgress(float progress);
    void modelLoadCompleted(const QString &modelName);
    void modelLoadError(const QString &error);
    void modelUnloaded();
    /// A DEFERRED deletion finished (the file belonged to the loaded model, so
    /// it could only be removed once the worker released it). `removed` names
    /// the files actually gone, `failed` the ones that could not be removed —
    /// deleteModelFile/deleteAllModelFiles return before this, so UI that
    /// reports an outcome must wait for this signal.
    void deferredDeletionFinished(const QStringList &removed, const QStringList &failed);

    void generationStarted();
    void generationProgress(const QString &partialText, float progress);
    void generationCompleted(const QString &generatedText);
    void generationError(const QString &error);
    void generationStopped();

public:
    void shutdownWorkerThread();

private:
    explicit LLMManager(QObject *parent = nullptr);
    ~LLMManager();

    void initializeWorkerThread();
    QString getDefaultModelsDirectory() const;
    void populateRecommendedModels();
    QString buildUserPrompt(const QString &prompt, const QString &currentMaterial, const QStringList &availableTextures) const;

private slots:
    void onWorkerModelLoaded(const QString &modelPath);
    void onWorkerModelLoadError(const QString &error);
    void onWorkerModelUnloaded();
    void onWorkerContextReady(int nCtx);
    void onWorkerGenerationStarted();
    void onWorkerGenerationProgress(const QString &partialText, float progress);
    void onWorkerGenerationCompleted(const QString &fullText);
    void onWorkerGenerationError(const QString &error);
    void onWorkerGenerationStopped();

private:
    bool isActiveModelFile(const QString& fileName) const;
    bool removeModelFileNow(const QString& path);
    static LLMManager* s_instance;

    QThread *m_workerThread = nullptr;
    LLMWorker *m_worker = nullptr;

    QString m_modelsDirectory;
    QString m_currentModelName;
    QString m_currentModelPath;
    QString m_lastModelName;
    QStringList m_availableModels;
    QList<ModelInfo> m_recommendedModels;
    LLMSettings m_settings;
    bool m_isLoading = false;
    // Files whose deletion waits for the worker to release the loaded model
    // (unload is queued to the worker thread; the mapping may still hold the
    // file — QFile::remove fails on Windows while it does). Flushed in
    // onWorkerModelUnloaded.
    QStringList m_pendingDeletions;
    int  m_effectiveContextSize = 0;
    bool m_autoLoadModel = true;   // load a model when the AI Chat opens (never at app startup)
    bool m_rawTextMode = false;  // bypass material cleanup/validation when generateText() is active

    // Retry logic for invalid scripts
    QString m_pendingPrompt;
    QString m_pendingCurrentMaterial;
    QStringList m_pendingAvailableTextures;
    int m_retryCount = 0;
    static const int MAX_RETRIES = 2;
};

#endif // LLMMANAGER_H
