#include "StudioModelLibrary.h"
#include "Studio/VideoModels.h"
#include "Studio/Blender.h"
#include "ModelDownloader.h"
#include "LLMManager.h"
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QStorageInfo>
#include <QTimer>

StudioModelLibrary::StudioModelLibrary(QObject *parent) : QObject(parent)
{
    auto *downloads = ModelDownloader::instance();
    connect(downloads, &ModelDownloader::downloadProgressUpdated, this,
            [this](const QString &name, qint64 bytes, qint64 total) {
        if (active.isEmpty() || active != name || total <= 0) return;
        const auto text = name + QString(" • %1%").arg(100 * bytes / total);
        if (message == text) return;
        message = text;
        emit changed();
    });
    connect(downloads, &ModelDownloader::downloadCompleted, this, [this](const QString &name) {
        if (downloading() && active == name)
            QTimer::singleShot(0, this, &StudioModelLibrary::next);
    });
    connect(downloads, &ModelDownloader::downloadError, this, [this](const QString &name, const QString &why) {
        if (downloading() && active == name) finish(why);
    });
    connect(downloads, &ModelDownloader::downloadCanceled, this, [this](const QString &name) {
        if (downloading() && active == name) finish(tr("Download cancelled"));
    });
}

QVariantList StudioModelLibrary::models() const
{
    QVariantList result;
    const bool runtime = !Studio::videoRuntime({}).isEmpty();
    for (const auto &model : Studio::videoModels()) {
        const auto missing = model.missing();
        result.append(QVariantMap{{"id", model.id}, {"title", model.title}, {"license", model.license},
            {"runtime", runtime}, {"missing", missing}, {"available", runtime && missing.isEmpty()}});
    }
    return result;
}

QVariantList StudioModelLibrary::presets(const QString &id, int width, int height) const
{
    QVariantList presets;
    for (const auto &model : Studio::videoModels()) {
        if (model.id != id) continue;
        for (int size : {384, 640, 832}) {
            if (size == 832 && id != "wan2.2-5b") continue;
            const auto params = Studio::videoParameters(model, {
                {"generation", QJsonObject{{"size", size}}},
                {"settings", QJsonObject{{"width", width}, {"height", height}}}});
            presets.append(params.toVariantMap());
        }
    }
    return presets;
}

QVariantList StudioModelLibrary::writers() const
{
    QVariantList list;
    const QDir root(LLMManager::instance()->modelsDirectory());
    for (const auto &file : root.entryInfoList({"*.gguf"}, QDir::Files | QDir::Readable))
        list.append(QVariantMap{{"title", file.completeBaseName()}, {"url", QUrl::fromLocalFile(file.absoluteFilePath())}});
    return list;
}

bool StudioModelLibrary::hasBlender() const { return !Studio::blenderExecutable().isEmpty(); }

void StudioModelLibrary::refresh() { emit changed(); }

void StudioModelLibrary::folder(const QString &id)
{
    for (const auto &model : Studio::videoModels()) {
        if (id != model.id) continue;
        if (QDir().mkpath(model.directory()))
            QDesktopServices::openUrl(QUrl::fromLocalFile(model.directory()));
    }
}

void StudioModelLibrary::finish(const QString &text)
{
    active.clear();
    message = text;
    emit changed();
}

void StudioModelLibrary::installWan()
{
    if (downloading()) return;
    const auto &model = Studio::videoModels().first();
    if (!QDir().mkpath(model.directory())) return finish(tr("Cannot create model folder"));
    qint64 required = 0;
    for (const auto &weight : model.weights) {
        const QFileInfo file(QDir(model.directory()).filePath(weight.filename));
        if (file.exists() && file.size() != weight.bytes)
            return finish(tr("Move the incomplete file out of the model folder first • ") + weight.filename);
        if (!file.exists()) required += weight.bytes;
    }
    const QStorageInfo disk(model.directory());
    if (disk.isValid() && disk.bytesAvailable() < required + 1024LL * 1024 * 1024)
        return finish(tr("Not enough free disk space for Wan and working files"));
    next();
}

void StudioModelLibrary::next()
{
    auto *downloads = ModelDownloader::instance();
    if (downloads->isDownloading()) return finish(tr("Another model download is active"));
    const auto &model = Studio::videoModels().first();
    for (const auto &weight : model.weights) {
        const auto file = QDir(model.directory()).filePath(weight.filename);
        if (QFileInfo(file).size() == weight.bytes) continue;
        active = "Wan • " + weight.filename;
        message = active;
        emit changed();
        downloads->startDownload(weight.url, file, active, weight.sha256);
        return;
    }
    finish(tr("Wan files installed"));
}

void StudioModelLibrary::cancel()
{
    auto *downloads = ModelDownloader::instance();
    if (downloading() && downloads->currentModelName() == active) downloads->cancelDownload();
}
