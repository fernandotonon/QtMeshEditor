#pragma once
#include <QObject>
#include <QUrl>
class QProcess;
#include <QVariantList>

// Adapter for the application's shared, integrity-checking model downloader.
class StudioModelLibrary final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList audioPacks READ audioPacks NOTIFY changed)
    Q_PROPERTY(bool hasBlender READ hasBlender NOTIFY changed)
    Q_PROPERTY(QVariantList models READ models NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool downloading READ downloading NOTIFY changed)
public:
    explicit StudioModelLibrary(QObject *parent);
    QVariantList models() const;
    bool hasBlender() const;
    QString status() const { return message; }
    bool downloading() const { return !active.isEmpty(); }
    Q_INVOKABLE QVariantList writers() const;
    Q_INVOKABLE QVariantList presets(const QString &id, int width, int height) const;
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void folder(const QString &id);
    Q_INVOKABLE void install(const QString &id);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void recordAction(const QString &action);
    QVariantList audioPacks() const;
    Q_INVOKABLE void installAudio(const QString &id);
    Q_INVOKABLE void transcribe(const QUrl &source, const QString &language);
signals:
    void transcript(const QString &text);
    void changed();
    void statusChanged();
    void installFinished(const QString &id);
private:
    QProcess *audioProcess = nullptr;
    void runAudio(const QString &program, const QStringList &args, bool installing);
    void next();
    void finish(const QString &text, const QString &installedId = {});
    QString active, message, packageId;
};
