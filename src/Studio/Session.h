#pragma once
#include "Production.h"
#include "Story.h"
#include <QLockFile>
#include <QObject>
#include <QThread>
#include <QTemporaryDir>
#include <atomic>
#include <memory>

namespace Studio {
class Session final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap project READ data NOTIFY changed)
    Q_PROPERTY(QVariantList recentProjects READ recentProjects NOTIFY recentProjectsChanged)
    Q_PROPERTY(QString file READ file NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY progress)
    Q_PROPERTY(double stageFraction READ stageFraction NOTIFY progress)
    Q_PROPERTY(int activeShot READ activeShot NOTIFY progress)
    Q_PROPERTY(bool busy READ busy NOTIFY progress)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    Q_PROPERTY(bool canPlanImage READ canPlanImage CONSTANT)
    Q_PROPERTY(QVariantList assets READ assets NOTIFY assetsChanged)
public:
    explicit Session(QObject *parent = nullptr);
    ~Session() override;
    QString renderer;
    std::function<bool(const QString &)> planImage;
    bool canPlanImage() const { return bool(planImage); }
    Q_INVOKABLE void stageImage(QString prompt);
    std::function<QVariantList()> canvasAssets;
    QVariantList assets() const { return canvasAssets ? canvasAssets() : QVariantList{}; }
    QVariantMap data() const { return document.toVariantMap(); }
    QVariantList recentProjects() const;
    Q_SIGNAL void recentProjectsChanged();
    QString file() const { return path; }
    QString status() const { return message; }
    double stageFraction() const { return fraction; }
    int activeShot() const { return jobShot; }
    bool busy() const { return thread != nullptr; }
    bool canUndo() const { return !past.isEmpty(); }
    bool canRedo() const { return !future.isEmpty(); }
    Q_INVOKABLE bool open(const QUrl &url, bool create);
    Q_INVOKABLE QString reference(const QUrl &url) const;
    Q_INVOKABLE QStringList animationNames(const QString &ref) const;
    Q_INVOKABLE QUrl url(const QString &ref) const;
    Q_INVOKABLE void reveal(const QString &ref) const;
    Q_INVOKABLE void edit(QString collection, int index, QJsonObject patch);
    Q_INVOKABLE bool split(int index, int seconds);
    Q_INVOKABLE int arrange(QString action, int index);
    Q_INVOKABLE void undo(bool redo);
    Q_INVOKABLE void start(int index, QStringList languages);
    Q_INVOKABLE QVariantList voices(const QString &language) const;
    Q_INVOKABLE QVariantMap narrator(const QString &language) const;
    Q_INVOKABLE void openSample(const QUrl &file) const;
    Q_INVOKABLE void previewVoice(const QString &language, const QString &text, QString character = {},
                                  QString direction = {});
    // Records the language's narrator sample with the directed 1.7B voice and
    // switches that language's narrator to the cloned "Narrator sample" voice.
    Q_INVOKABLE void createNarratorSample(const QString &language, const QString &speaker, const QString &description);
    Q_INVOKABLE QString narratorSampleText(const QString &language) const;
    Q_INVOKABLE void propose(const QUrl &model, QString language, QString target, int count);
    Q_INVOKABLE bool applyDraft();
    Q_INVOKABLE void cancel();
    void stop();
    void shutdown() { stop(); lock.reset(); }
signals:
    void activateRequested();
    void changed();
    void progress();
    void assetsChanged();
    void draftReady(QVariantList rows, QString language, QString target);
    void voiceReady(const QUrl &file);
private:
    void runJob(int index, QStringList languages, QString previewText = {}, QString character = {},
                QString direction = {});
    QJsonObject draftBase;
    QJsonArray proposal;
    StoryRequest draftRequest;
    std::unique_ptr<QTemporaryDir> samples;
    bool commit(const QJsonObject &next, bool remember = true);
    void notify(QString text, double value = -1);
    double fraction = -1;
    int jobShot = -1;
    QString path, message;
    QJsonObject document;
    QList<QJsonObject> past, future;
    std::unique_ptr<QLockFile> lock;
    QThread *thread = nullptr;
    std::atomic_bool cancelled{false};
};
}
