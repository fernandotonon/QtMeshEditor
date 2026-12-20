#include "Session.h"
#include "Speech.h"
#include "Project.h"
#include <QDesktopServices>
#include <QFileInfo>

namespace Studio {
Session::Session(QObject *parent) : QObject(parent) {}
Session::~Session() { stop(); }

void Session::notify(QString text, double value)
{
    fraction = value;
    message = text;
    emit progress();
}

bool Session::open(const QUrl &url, bool create)
{
    if (busy() || !url.isLocalFile()) return false;
    const auto name = url.toLocalFile();
    if (create && QFileInfo::exists(name)) {
        notify("Choose a new filename to avoid replacing a project");
        return false;
    }
    if (name == path) return true;
    auto guard = std::make_unique<QLockFile>(name + ".lock");
    guard->setStaleLockTime(0);
    if (!guard->tryLock()) {
        notify("Project locked or folder not writable");
        return false;
    }
    auto next = project(QFileInfo(name).completeBaseName());
    const auto error = create ? save(name, next) : read(name, next);
    if (!error.isEmpty()) {
        notify(error);
        return false;
    }
    lock = std::move(guard);
    path = name;
    document = next;
    past.clear();
    future.clear();
    emit changed();
    notify("Saved locally • edits save automatically");
    return true;
}

QUrl Session::url(const QString &ref) const
{
    return QUrl::fromLocalFile(QtMesh::resolve(path, ref));
}

QString Session::reference(const QUrl &url) const
{
    return QtMesh::reference(path, url.toLocalFile());
}

void Session::reveal(const QString &ref) const
{
    const QFileInfo file(QtMesh::resolve(path, ref));
    if (file.isFile()) QDesktopServices::openUrl(QUrl::fromLocalFile(file.absolutePath()));
}

bool Session::commit(const QJsonObject &next, bool remember)
{
    if (busy() || path.isEmpty() || next == document) return false;
    const auto error = save(path, next);
    if (!error.isEmpty()) {
        notify(error);
        return false;
    }
    if (remember) {
        past.append(document);
        if (past.size() > 60) past.removeFirst();
        future.clear();
    }
    document = next;
    emit changed();
    notify("Saved locally");
    return true;
}

void Session::undo(bool redo)
{
    auto &from = redo ? future : past;
    auto &to = redo ? past : future;
    if (from.isEmpty() || busy()) return;
    const auto previous = document;
    if (commit(from.last(), false)) {
        from.removeLast();
        to.append(previous);
        emit changed();
    }
}

void Session::edit(QString collection, int index, QJsonObject patch)
{
    auto next = document;
    auto list = next[collection].toArray();
    if (!collection.isEmpty() && (index < 0 || index >= list.size())) return;
    auto item = collection.isEmpty() ? next : list.at(index).toObject();
    for (auto it = patch.begin(); it != patch.end(); ++it) item[it.key()] = it.value();
    if (collection.isEmpty()) next = item;
    else {
        list[index] = item;
        next[collection] = list;
    }
    commit(next);
}

int Session::arrange(QString action, int index)
{
    auto next = document;
    const auto key = action == "character" ? "characters" : "shots";
    auto list = next[key].toArray();
    int target = index;
    if (action == "add" || action == "character") {
        target = list.size();
        list.append(action == "add" ? shot() : character());
    } else if (index < 0 || index >= list.size()) return index;
    else if (action == "duplicate") {
        auto copy = list.at(index).toObject();
        copy["id"] = uid();
        copy["takes"] = QJsonArray{};
        copy["selected"] = "";
        list.insert(++target, copy);
    } else if (action == "delete") {
        list.removeAt(index);
        target = qMax(0, qMin(index, int(list.size()) - 1));
    } else if (action == "left" || action == "right") {
        target += action == "left" ? -1 : 1;
        if (target < 0 || target >= list.size()) return index;
        list.insert(target, list.takeAt(index));
    }
    next[key] = list;
    return commit(next) ? target : index;
}

void Session::stageImage(QString prompt)
{
    if (busy() || prompt.trimmed().isEmpty()) return;
    if (!planImage || !planImage(prompt)) notify("Canvas is busy or unavailable");
}

QVariantList Session::voices(const QString &language) const { return narratorChoices(language); }

QVariantMap Session::narrator(const QString &language) const
{
    return narratorSettings(document["tracks"].toObject(), language).toVariantMap();
}

void Session::openSample(const QUrl &file) const
{
    if (samples && file.isLocalFile() && QFileInfo(file.toLocalFile()).absolutePath() == samples->path())
        QDesktopServices::openUrl(file);
}

void Session::previewVoice(const QString &language, const QString &text)
{
    if (busy() || text.trimmed().isEmpty()) return;
    if (!samples) samples = std::make_unique<QTemporaryDir>();
    if (!samples->isValid()) {
        notify("Cannot create preview folder");
        return;
    }
    runJob(-1, {language}, text.trimmed());
}

void Session::start(int index, QStringList languages) { runJob(index, languages); }

void Session::runJob(int index, QStringList languages, QString previewText)
{
    if (busy() || path.isEmpty()) return;
    jobShot = index;
    cancelled = false;
    Request request{path, renderer, index, languages};
    const auto sample = previewText.isEmpty() ? QString() : samples->filePath(uid() + ".wav");
    thread = QThread::create([this, request, sample, previewText, snapshot = document]() mutable {
        auto execution = worker([this] { return cancelled.load(); }, [this](const QString &text, double value) {
            QMetaObject::invokeMethod(this, [this, text, value] {
                if (!cancelled) notify(text, value);
            }, Qt::QueuedConnection);
        });
        const auto providers = localProviders(request.renderer);
        const auto error = sample.isEmpty() ? produce(request, snapshot, execution, providers)
            : synthesize(narratorSettings(snapshot["tracks"].toObject(), request.languages.first()),
                         previewText, sample, execution, providers);
        QMetaObject::invokeMethod(this, [this, error, snapshot, sample] {
            const bool aborted = cancelled;
            stop();
            if (!sample.isEmpty()) {
                notify(aborted ? "Cancelled" : error.isEmpty() ? "Voice preview ready" : error);
                if (error.isEmpty() && !aborted) emit voiceReady(QUrl::fromLocalFile(sample));
                return;
            }
            if (snapshot != document) {
                document = snapshot;
                past.clear();
                future.clear();
                emit changed();
            }
            notify(!error.isEmpty() ? error : "Complete");
        }, Qt::QueuedConnection);
    });
    thread->start();
    notify(sample.isEmpty() ? "Starting local job…" : "Preparing voice preview…");
}

void Session::cancel()
{
    if (busy() && !cancelled.exchange(true)) notify("Cancelling…");
}

void Session::stop()
{
    cancelled = true;
    jobShot = -1;
    if (!thread) return;
    thread->wait();
    delete thread;
    thread = nullptr;
}
}
