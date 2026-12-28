#include "StudioModelLibrary.h"
#include "SentryReporter.h"
#ifdef Q_OS_UNIX
#include <signal.h>
#include <unistd.h>
#elif defined(Q_OS_WIN)
#include <qt_windows.h>
#endif
#include "Studio/Speech.h"
#include <QProcess>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QFile>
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
        emit statusChanged();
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
        const auto defaults = Studio::videoParameters(model, {});
        qint64 bytes = 0;
        for (const auto &weight : model.weights)
            if (missing.contains(weight.filename)) bytes += weight.bytes;
        const auto size = tr("%1 GB").arg(bytes / 1e9, 0, 'f', 1);
        result.append(QVariantMap{{"downloadSize", size}, {"directory", model.directory()},
            {"defaultSize", defaults["size"].toInt()}, {"defaultSteps", defaults["steps"].toInt()},
            {"id", model.id}, {"title", model.title}, {"license", model.license},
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

void StudioModelLibrary::finish(const QString &text, const QString &installedId)
{
    active.clear();
    packageId.clear();
    message = text;
    emit statusChanged();
    emit changed();
    emit installFinished(installedId);
}

static const Studio::VideoModel *findVideoPackage(const QString &id)
{
    for (const auto &model : Studio::videoModels())
        if (model.id == id) return &model;
    return nullptr;
}

void StudioModelLibrary::install(const QString &id)
{
    if (downloading()) return;
    const auto *model = findVideoPackage(id);
    if (!model) return finish(tr("Unknown video model"));
    if (!QDir().mkpath(model->directory())) return finish(tr("Cannot create model folder"));
    qint64 required = 0;
    for (const auto &weight : model->weights) {
        if (weight.bytes <= 0 || weight.sha256.size() != 64 || !weight.url.startsWith("https://"))
            return finish(tr("Missing verified download information"));
        const QFileInfo file(QDir(model->directory()).filePath(weight.filename));
        if (file.exists()) {
            if (!file.isFile() || !file.isReadable() || file.size() != weight.bytes)
                return finish(tr("Move the incomplete file out of the model folder first • ") + weight.filename);
            continue;
        }
        const auto partial = QFileInfo(file.filePath() + ".part").size();
        required += weight.bytes - (partial < weight.bytes ? partial : 0);
    }
    const QStorageInfo disk(model->directory());
    if (required && disk.isValid() && disk.bytesAvailable() < required + 1024LL * 1024 * 1024)
        return finish(tr("Not enough free disk space for %1 and working files").arg(model->title));
    packageId = id;
    next();
}

void StudioModelLibrary::next()
{
    const auto *model = findVideoPackage(packageId);
    if (!model) return;
    auto *downloads = ModelDownloader::instance();
    for (const auto &weight : model->weights) {
        const auto file = QDir(model->directory()).filePath(weight.filename);
        if (QFileInfo(file).size() == weight.bytes) continue;
        if (downloads->isDownloading()) return finish(tr("Another model download is active"));
        active = model->title + " • " + weight.filename;
        message = active;
        emit statusChanged();
        emit changed();
        downloads->startDownload(weight.url, file, active, weight.sha256);
        return;
    }
    finish(tr("%1 files installed").arg(model->title), model->id);
}

void StudioModelLibrary::recordAction(const QString &action)
{
    static const QStringList actions{"subtitle.apply","recent.open","scene.edit","scene.conditioning","scene.frames","narrator.sample","narrator.sample_play","narrator.sample_recording"};
    if (actions.contains(action)) SentryReporter::addBreadcrumb("ui.action","studio."+action);
}

void StudioModelLibrary::cancel()
{
    if (audioProcess) {
        SentryReporter::addBreadcrumb("ui.action","studio.audio.cancel");
#ifdef Q_OS_UNIX
        const auto pid=static_cast<pid_t>(audioProcess->processId());
        if (pid>0 && getpgid(pid)==pid) ::kill(-pid,SIGKILL);
#endif
        audioProcess->kill();
        return;
    }
    auto *downloads = ModelDownloader::instance();
    if (!downloading()) return;
    if (downloads->isDownloading() && downloads->currentModelName() == active) downloads->cancelDownload();
    else finish(tr("Download cancelled"));
}

QVariantList StudioModelLibrary::audioPacks() const
{
    QVariantList packs;
    auto add = [&](const QString &id, const QString &title, bool supported = true) {
        packs.append(QVariantMap{{"id", id}, {"title", title}, {"supported", supported},
                                 {"installed", Studio::audioInstalled(id)}});
    };
    add("kokoro", tr("Kokoro 82M · voices · 354 MB · Apache 2.0"));
#if defined(Q_OS_MACOS) && defined(Q_PROCESSOR_ARM_64)
    constexpr bool mlx = true;
#else
    constexpr bool mlx = false;
#endif
    add("qwen3-tts", tr("Qwen3-TTS · Apple Silicon · 1.7 GB · Apache 2.0"), mlx);
    add("qwen3-tts-1.7b", tr("Qwen3-TTS 1.7B · delivery directions · Apple Silicon · 3.1 GB · Apache 2.0"), mlx);
    add("qwen3-tts-1.7b-base", tr("Qwen3-TTS 1.7B Base · narrator sample voice · Apple Silicon · 3.1 GB · Apache 2.0"), mlx);
    add("whisper", tr("Whisper Tiny · subtitles · 78 MB · MIT"));
    return packs;
}

void StudioModelLibrary::installAudio(const QString &id)
{
    if (downloading()) return;
    for (const auto &item : audioPacks()) {
        const auto pack = item.toMap();
        if (pack["id"] != id || !pack["supported"].toBool() || pack["installed"].toBool()) continue;
        SentryReporter::addBreadcrumb("ui.action","studio.audio.install."+id);
        QStringList prefix;
#ifdef Q_OS_WIN
        auto python=QStandardPaths::findExecutable("python3.12.exe");
        if (python.isEmpty()) python=QStandardPaths::findExecutable("python.exe");
        prefix << "-X" << "qtmesh_wait_for_job";
#else
        const auto python = QStandardPaths::findExecutable("python3.12",
            QProcessEnvironment::systemEnvironment().value("PATH").split(QDir::listSeparator())
            + QStringList{"/opt/homebrew/bin", "/usr/local/bin"});
#endif
        if (python.isEmpty()) return finish(tr("Install Python 3.12 and add it to PATH first"));
        auto files = new QTemporaryDir;
        for (const auto &file : QDir(":/studio-audio").entryList(QDir::Files)) {
            if (!files->isValid() || !QFile::copy(":/studio-audio/" + file, files->filePath(file))) {
                delete files;
                return finish(tr("Cannot prepare audio installer"));
            }
        }
        runAudio(python, prefix + QStringList{"-I", files->filePath("studio_audio_install.py"), id, Studio::audioDirectory(id)}, true);
        connect(audioProcess, &QObject::destroyed, [files] { delete files; });
        return;
    }
}

void StudioModelLibrary::transcribe(const QUrl &source, const QString &language)
{
    if (downloading()) return;
    if (!source.isLocalFile() || !QFileInfo(source.toLocalFile()).isFile() ||
        !Studio::audioInstalled("whisper") || !Studio::speechLanguages().contains(language))
        return finish(tr("Select a local recording and install Whisper Tiny first"));
    SentryReporter::addBreadcrumb("ui.action","studio.audio.transcribe");
    runAudio(Studio::audioPython("whisper"), {"-I", Studio::audioDirectory("whisper") + "/studio_audio.py",
                                             "transcribe", language, source.toLocalFile()}, false);
}

void StudioModelLibrary::runAudio(const QString &program, const QStringList &args, bool installing)
{
    auto *job = audioProcess = new QProcess(this);
    active = message = installing ? tr("Installing audio pack…") : tr("Transcribing locally…");
    emit statusChanged();
    emit changed();
    if (installing) connect(job, &QProcess::readyReadStandardOutput, this, [this, job] {
        message = QString::fromUtf8(job->readAllStandardOutput()).trimmed().section('\n', -1).left(110);
        emit statusChanged();
    });
    connect(job, &QProcess::errorOccurred, this, [this, job](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        audioProcess = nullptr;
        job->deleteLater();
        finish(job->errorString());
    });
    connect(job, &QProcess::finished, this, [this, job, installing](int code, QProcess::ExitStatus status) {
        audioProcess = nullptr;
        job->deleteLater();
#ifdef Q_OS_WIN
        if (auto group=reinterpret_cast<HANDLE>(job->property("audioJob").toULongLong())) {
            TerminateJobObject(group,1);
        }
#endif
        if (status != QProcess::NormalExit) return finish(tr("Audio task interrupted"));
        if (code) return finish(QString::fromUtf8(job->readAllStandardError()).trimmed().right(400));
        if (installing) return finish(tr("Audio pack installed"));
        const auto text = QString::fromUtf8(job->readAllStandardOutput()).trimmed();
        if (text.isEmpty()) return finish(tr("No speech detected"));
        finish(tr("Review transcript"));
        emit transcript(text);
    });
#ifdef Q_OS_UNIX
    job->setChildProcessModifier([job] {
        if (setpgid(0,0)!=0) job->failChildProcessModifier("setpgid",errno);
    });
#elif defined(Q_OS_WIN)
    // Hold the Python installer at stdin until its launcher and all future
    // descendants are in a kill-on-close job. A failed assignment must not run pip.
    if (installing) {
        connect(job,&QProcess::started,job,[job] {
            HANDLE group=CreateJobObjectW(nullptr,nullptr);
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
            limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            HANDLE process=OpenProcess(PROCESS_SET_QUOTA|PROCESS_TERMINATE,FALSE,DWORD(job->processId()));
            const bool ready=group && process && SetInformationJobObject(group,JobObjectExtendedLimitInformation,
                &limits,sizeof(limits)) && AssignProcessToJobObject(group,process);
            if (process) CloseHandle(process);
            if (!ready) {
                if (group) CloseHandle(group);
                job->kill();
                return;
            }
            job->setProperty("audioJob",qulonglong(reinterpret_cast<quintptr>(group)));
            QObject::connect(job,&QObject::destroyed,[group] { CloseHandle(group); });
            job->write("start\n");
            job->closeWriteChannel();
        });
    }
#endif
    job->start(program,args);
}
