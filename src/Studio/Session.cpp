#include "Session.h"
#include "Blender.h"
#include "Speech.h"
#include "Project.h"
#include <QDesktopServices>
#include <QFileInfo>
#include <QSettings>
#include <QDir>

namespace Studio {
Session::Session(QObject *parent) : QObject(parent) {}
Session::~Session() { stop(); }

void Session::notify(QString text, double value)
{
    fraction = value;
    message = text;
    emit progress();
}

namespace {
constexpr auto recentKey = "Studio/recentProjects";
}

QVariantList Session::recentProjects() const
{
    QVariantList result;
    const auto files = QSettings().value(recentKey).toStringList();
    for (const auto &file : files) {
        const QFileInfo info(file);
        if (!info.isFile()) continue;
        result.append(QVariantMap{{"label", info.fileName() + "  ·  " + QDir::toNativeSeparators(info.absolutePath())},
                                  {"url", QUrl::fromLocalFile(file)}});
        if (result.size() == 10) break;
    }
    return result;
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
    const auto absolute = QFileInfo(name).absoluteFilePath();
    QStringList recent{absolute};
    for (const auto &item : recentProjects()) {
        const auto old = item.toMap()["url"].toUrl().toLocalFile();
        if (!recent.contains(old)) recent.append(old);
        if (recent.size() == 10) break;
    }
    QSettings().setValue(recentKey, recent);
    emit recentProjectsChanged();
    draftBase = {};
    proposal = {};
    document = next;
    past.clear();
    future.clear();
    emit changed();
    notify("Saved locally • edits save automatically");
    return true;
}

QStringList Session::animationNames(const QString &ref) const
{
    return gltfClips(url(ref).toLocalFile());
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

bool Session::split(int index, int seconds)
{
    auto next = document;
    auto list = next["shots"].toArray();
    if (busy() || index < 0 || index >= list.size()) return false;
    const auto original = list.at(index).toObject();
    const auto take = selectedTake(original);
    const int duration = original["seconds"].toInt();
    if (seconds <= 0 || seconds >= duration || take["seconds"].toInt() != duration) return false;

    // Both cuts reference the same immutable media. Retain the complete take in the first card.
    auto slice = [&](int offset, int length) {
        auto item = original;
        auto clip = take;
        clip["derivedFrom"] = take["id"];
        clip["id"] = uid();
        clip["clipIn"] = take["clipIn"].toInt() + offset;
        clip["seconds"] = length;
        auto takes = offset ? QJsonArray{} : original["takes"].toArray();
        takes.append(clip);
        item["seconds"] = length;
        item["selected"] = clip["id"];
        item["takes"] = takes;
        if (offset) {
            item["id"] = uid();
            item["lines"] = QJsonObject{};
            item["fadeIn"] = false;
            if (take["provider"] == "ffmpeg.trim") item["trim"] = original["trim"].toInt() + offset;
        } else item["fadeOut"] = false;
        return item;
    };
    list[index] = slice(0, seconds);
    const auto tail = slice(seconds, duration - seconds);
    list.insert(index + 1, tail);
    next["shots"] = list;
    auto scenes = next["scenes"].toArray();
    for (int i = 0; i < scenes.size(); ++i) {
        auto scene = scenes.at(i).toObject();
        auto refs = scene["shots"].toArray();
        for (int n = 0; n < refs.size(); ++n) {
            if (refs.at(n) != original["id"]) continue;
            refs.insert(n + 1, tail["id"]);
            scene["shots"] = refs;
            scenes[i] = scene;
            break;
        }
    }
    next["scenes"] = scenes;
    return commit(next);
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
    if (!file.isLocalFile()) return;
    const QFileInfo info(file.toLocalFile());
    const auto folder = info.absoluteDir().canonicalPath();
    bool allowed = samples && info.absolutePath() == samples->path();
    // Narrator samples: the project's voices folder, or a recording a narrator uses.
    if (!allowed && !path.isEmpty())
        allowed = info.isFile() && folder == QDir(path + ".media/voices").canonicalPath();
    if (!allowed && info.isFile()) {
        const auto narrators = document["tracks"].toObject()["narrators"].toObject();
        for (const auto &value : narrators) {
            const auto sample = value.toObject()["sample"].toString();
            if (!sample.isEmpty() && QFileInfo(QtMesh::resolve(path, sample)).canonicalFilePath()
                                         == info.canonicalFilePath()) allowed = true;
        }
    }
    if (allowed) QDesktopServices::openUrl(file);
}

void Session::previewVoice(const QString &language, const QString &text, QString character, QString direction)
{
    if (busy() || text.trimmed().isEmpty()) return;
    if (!samples) samples = std::make_unique<QTemporaryDir>();
    if (!samples->isValid()) {
        notify("Cannot create preview folder");
        return;
    }
    runJob(-1, {language}, text.trimmed(), character, direction.trimmed());
}

void Session::start(int index, QStringList languages) { runJob(index, languages); }

QString Session::narratorSampleText(const QString &language) const { return narratorSampleSentence(language); }

void Session::createNarratorSample(const QString &language, const QString &speaker, const QString &description)
{
    const auto sentence = narratorSampleSentence(language);
    if (busy() || path.isEmpty() || sentence.isEmpty() || speaker.trimmed().isEmpty()) return;
    if (!audioInstalled("qwen3-tts-1.7b")) {
        notify("Install Qwen3-TTS 1.7B to create a narrator sample");
        return;
    }
    const QDir folder(path + ".media/voices");
    if (!QDir().mkpath(folder.absolutePath())) {
        notify("Cannot create the voices folder");
        return;
    }
    const auto file = folder.filePath(QString("narrator-%1-%2.wav").arg(language, uid()));
    cancelled = false;
    thread = QThread::create([this, language, speaker, description, sentence, file, renderer = renderer]() {
        auto execution = worker([this] { return cancelled.load(); }, [this](const QString &text, double value) {
            QMetaObject::invokeMethod(this, [this, text, value] {
                if (!cancelled) notify(text, value);
            }, Qt::QueuedConnection);
        });
        // Qwen's speakers are English or Chinese: ask for native pronunciation, or every
        // cloned line inherits the accent of the sample.
        static const QMap<QString, QString> native{{"pt-BR", "Brazilian Portuguese"}, {"es", "Spanish"},
            {"it", "Italian"}, {"de", "German"}, {"fr", "French"}, {"ru", "Russian"}};
        auto direction = description.trimmed();
        if (native.contains(language))
            direction = QString("Native %1 speaker with a standard %1 accent. ").arg(native.value(language)) + direction;
        const QJsonObject voice{{"provider", "qwen3-tts-1.7b"}, {"voice", speaker}, {"language", language},
                                {"speed", 100}, {"direction", direction}};
        const auto error = synthesize(voice, sentence, file, execution, localProviders(renderer));
        QMetaObject::invokeMethod(this, [this, error, language, speaker, description, sentence, file] {
            const bool aborted = cancelled;
            stop();
            if (aborted || !error.isEmpty()) {
                notify(aborted ? "Cancelled" : error);
                return;
            }
            auto tracks = document["tracks"].toObject();
            auto narrators = tracks["narrators"].toObject();
            auto narrator = narrators[language].toObject();
            narrator["provider"] = "qwen3-tts-1.7b-base";
            narrator["voice"] = "sample";
            narrator["sample"] = QtMesh::reference(path, file);
            narrator["sampleText"] = sentence;
            narrator["sampleSpeaker"] = speaker;
            narrator["sampleDirection"] = description.trimmed();
            narrators[language] = narrator;
            tracks["narrators"] = narrators;
            auto next = document;
            next["tracks"] = tracks;
            if (!commit(next)) return; // commit() already reported why the project was not saved
            notify("Narrator sample ready");
            emit voiceReady(QUrl::fromLocalFile(file));
        }, Qt::QueuedConnection);
    });
    thread->start();
    notify("Recording narrator sample…");
}

void Session::runJob(int index, QStringList languages, QString previewText, QString character, QString direction)
{
    if (busy() || path.isEmpty()) return;
    jobShot = index;
    cancelled = false;
    Request request{path, renderer, index, languages};
    const auto sample = previewText.isEmpty() ? QString() : samples->filePath(uid() + ".wav");
    thread = QThread::create([this, request, sample, previewText, character, direction, snapshot = document]() mutable {
        auto execution = worker([this] { return cancelled.load(); }, [this](const QString &text, double value) {
            QMetaObject::invokeMethod(this, [this, text, value] {
                if (!cancelled) notify(text, value);
            }, Qt::QueuedConnection);
        });
        const auto providers = localProviders(request.renderer);
        const auto error = sample.isEmpty() ? produce(request, snapshot, execution, providers)
            : [&] {
                auto voice = speakerSettings(snapshot, request.languages.first(), character);
                if (!voice.isEmpty() && !direction.isEmpty()) voice["direction"] = direction;
                resolveSample(voice, request.document);
                if (auto failure = synthesize(voice, previewText, sample, execution, providers); !failure.isEmpty())
                    return failure;
                // The preview plays what the export will: with the speaker's voice effect.
                QString processed = sample;
                if (auto failure = applyVoiceEffect(voice, processed, execution); !failure.isEmpty()) return failure;
                if (processed != sample && !(QFile::remove(sample) && QFile::rename(processed, sample)))
                    return QString("Cannot write the voice preview");
                return QString();
            }();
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

void Session::propose(const QUrl &model, QString language, QString target, int count)
{
    if (busy() || path.isEmpty() || !model.isLocalFile()) return;
    cancelled = false;
    proposal = {};
    draftBase = document;
    if (!target.isEmpty()) count = int(document["shots"].toArray().size());
    draftRequest = {language, target, count};
    thread = QThread::create([this, host = renderer, file = model.toLocalFile()] {
        auto execution = worker([this] { return cancelled.load(); }, [this](const QString &text, double) {
            QMetaObject::invokeMethod(this, [this, text] { if (!cancelled) notify(text); }, Qt::QueuedConnection);
        });
        QJsonArray rows;
        const auto error = draftStory(host, file, draftBase, draftRequest, execution, rows);
        QMetaObject::invokeMethod(this, [this, rows, error] {
            const bool aborted = cancelled;
            stop();
            if (aborted || !error.isEmpty()) return notify(aborted ? "Cancelled" : error);
            proposal = rows;
            notify("Review the proposed text");
            emit draftReady(rows.toVariantList(), draftRequest.language, draftRequest.target);
        }, Qt::QueuedConnection);
    });
    thread->start();
    notify("Starting local writer…");
}

bool Session::applyDraft()
{
    if (busy() || proposal.isEmpty()) return false;
    if (document != draftBase) {
        notify("Storyboard changed. Request a fresh proposal.");
        return false;
    }
    const auto next = withDraft(document, draftRequest, proposal);
    if (document != next && !commit(next)) return false;
    proposal = {};
    draftBase = {};
    return true;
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
