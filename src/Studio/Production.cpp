#include "Production.h"
#include "../Core/SceneEvents.h"
#include "../Core/AudioMix.h"
#include "Blender.h"
#include "Speech.h"
#include "Project.h"
#include "VideoModels.h"
#include "../SdCliHelper.h"
#include <QDateTime>
#include <QJsonDocument>
#include <QSaveFile>
#include <QFile>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStorageInfo>

namespace Studio {
using namespace QtMesh;

MediaProgress::MediaProgress(const QStringList &arguments, Progress report)
    : report(std::move(report))
{
    cinematic = arguments.value(0) == "render-scene";
    blender = arguments.contains("--python-exit-code");
    if (arguments.value(1) == "vid_gen" && arguments.contains("--steps"))
        steps = arguments.value(arguments.indexOf("--steps") + 1).toInt();
    if (arguments.contains("-progress") && arguments.contains("-frames:v"))
        frames = arguments.value(arguments.indexOf("-frames:v") + 1).toInt();
}

void MediaProgress::consume(const QByteArray &bytes)
{
    if (bytes.isEmpty() || (!steps && !frames && !blender && !cinematic)) return;
    // The sampler rewrites one line with CR. A process read can contain
    // several updates or end in the middle of a counter.
    pending += bytes;
    pending.replace('\r', '\n');
    auto lines = pending.split('\n');
    // The live sampler prints CR before each step, with no trailing newline.
    // Consume complete sampler records immediately, even at the end of a read.
    pending = lines.takeLast().right(2048);
    if (steps) lines.append(pending);
    static const QRegularExpression tilePattern("Wan VAE temporal tile (\\d+)/(\\d+):");
    static const QRegularExpression regionPattern("processing (\\d+) tiles");
    for (const auto &line : lines) {
        if (cinematic && line.startsWith("QTMESH_TRACE_BACKEND ")) {
            device=QString::fromUtf8(line.mid(sizeof("QTMESH_TRACE_BACKEND ")-1,100)).trimmed();
            continue;
        }
        if ((cinematic || blender) && line.startsWith("QTMESH_FRAME ")) {
            const auto parts = line.split(' ');
            const int frame = parts.value(1).toInt(), total = parts.value(2).toInt();
            if (frame <= lastFrame || frame > total) continue;
            lastFrame = frame;
            const QString engine=cinematic ? (device.isEmpty() ? QString("Ogre") : "Ogre + "+device) : QString("Blender");
            report(QString("%1 • frame %2 of %3").arg(engine).arg(frame).arg(total), double(frame) / total);
            continue;
        }
        if (frames && line.startsWith("frame=")) {
            const int frame = line.mid(6).trimmed().toInt();
            if (frame <= lastFrame || frame > frames) continue;
            lastFrame = frame;
            report(QString("Encoding • frame %1 of %2").arg(frame).arg(frames), double(frame) / frames);
        }
        if (!steps) continue;
        if (line.contains(" tiles")) {
            const auto match = regionPattern.match(QString::fromLatin1(line));
            if (match.hasMatch()) regions = qMax(1, match.captured(1).toInt());
        }
        if (line.contains("Wan VAE temporal tile ")) {
            const auto match = tilePattern.match(QString::fromLatin1(line));
            const int tile = match.captured(1).toInt(), total = match.captured(2).toInt();
            if (tile == 1 && lastTile == total && region + 1 < regions) {
                ++region;
                lastTile = 0;
            }
            if (tile <= lastTile || tile > total) continue;
            lastTile = tile;
            // Wan logs the start of each temporal group within each spatial region.
            const int group = region * total + tile;
            const int count = regions * total;
            report(QString("Decoding • group %1 of %2").arg(group).arg(count), double(group - 1) / count);
            continue;
        }
        int step = 0, total = 0;
        if (lastTile || (!line.contains("s/it") && !line.contains("it/s"))) continue;
        if (!SdCliHelper::parseProgress(line, &step, &total) || total != steps || step <= lastStep || step > total)
            continue;
        lastStep = step;
        if (step == total) report("Decoding video frames…", -1);
        else report(QString("Sampling • step %1 of %2").arg(step).arg(total), double(step) / total);
    }
}

Execution worker(std::function<bool()> cancelled, Progress progress)
{
    auto run = [cancelled, progress](const QString &binary, const QStringList &arguments) -> QString {
        if (cancelled()) return "Cancelled";
        auto program = QFileInfo(binary).isAbsolute() ? binary : executable(binary);
        if (program.isEmpty()) return "Install " + binary + " and make it available on PATH";
        QProcess process;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("QTMESH_NO_TELEMETRY", "1");
        process.setProcessEnvironment(environment);
        const bool inference = arguments.value(1) == "vid_gen" || arguments.contains("--python-exit-code");
        // Unified memory pressure can consume the system disk through swap
        // even if the user stores the model and project on external disks.
        auto diskLow = [&] {
            const QStorageInfo system(QDir::homePath());
            const QStorageInfo target(QFileInfo(arguments.last()).absolutePath());
            constexpr qint64 reserve = 2LL * 1024 * 1024 * 1024;
            return (system.isReady() && system.bytesAvailable() >= 0 && system.bytesAvailable() < reserve)
                || (target.isReady() && target.bytesAvailable() >= 0 && target.bytesAvailable() < reserve);
        };
        const QString diskWarning = "Low storage. Keep 2 GiB free on the home and output volumes during inference.";
        if (inference && diskLow()) return diskWarning;
        if (inference) process.setProcessChannelMode(QProcess::MergedChannels);
        else process.setStandardOutputFile(QProcess::nullDevice());
        auto workerArgs = arguments;
        QString stopFile;
        if (arguments.value(0) == "render-scene") {
            stopFile = arguments.value(arguments.indexOf("--output")+1) + ".cancel";
            workerArgs << "--cancel-file" << stopFile;
        }
        process.start(program, workerArgs);
        if (!process.waitForStarted(5000)) return process.errorString();
        process.closeWriteChannel();
        QElapsedTimer time;
        time.start();
        QByteArray log;
        MediaProgress updates(arguments, progress);
        const auto timeout = inference ? 2 * 60 * 60 * 1000 : 30 * 60 * 1000;
        qint64 nextDiskCheck = 1000;
        while (process.state() != QProcess::NotRunning) {
            process.waitForFinished(100);
            const auto chunk = inference ? process.readAllStandardOutput() : process.readAllStandardError();
            log = (log + chunk).right(1600);
            updates.consume(chunk);
            bool low = false;
            if (inference && time.elapsed() >= nextDiskCheck && process.state() == QProcess::Running) {
                low = diskLow();
                nextDiskCheck = time.elapsed() + 1000;
            }
            if (cancelled() || low || time.elapsed() > timeout) {
                if (!stopFile.isEmpty()) {
                    QFile stop(stopFile);
                    if (stop.open(QIODevice::WriteOnly)) {
                        stop.close();
                        process.waitForFinished(3000);
                    }
                }
                if (process.state() != QProcess::NotRunning) process.kill();
                process.waitForFinished();
                return cancelled() ? QString("Cancelled") : low ? diskWarning : QString("Media process timed out");
            }
        }
        if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
            return QFileInfo(binary).fileName() + " failed " + QString::fromUtf8(log).trimmed();
        return {};
    };
    return {cancelled, [progress](const QString &text) { progress(text, -1); }, run};
}

// ISO 639-2 code a player shows for a Studio language's subtitle track.
QString subtitleLanguage(const QString &language)
{
    static const QHash<QString, QString> codes{{"en-US", "eng"}, {"pt-BR", "por"}, {"de", "ger"}, {"ru", "rus"},
        {"fr", "fre"}, {"pl", "pol"}, {"tr", "tur"}, {"es", "spa"}, {"it", "ita"}, {"ja", "jpn"}, {"zh", "chi"}};
    return codes.value(language, "und");
}

QString cueTime(qint64 ms)
{
    const qint64 seconds = ms / 1000;
    return QString("%1:%2:%3,%4").arg(seconds / 3600, 2, 10, QChar('0'))
        .arg(seconds / 60 % 60, 2, 10, QChar('0')).arg(seconds % 60, 2, 10, QChar('0'))
        .arg(ms % 1000, 3, 10, QChar('0'));
}

// A subtitle cue follows its speech: it starts with the line and stays a moment after it
// (at least 1.2 s on screen), never past the cut. Without speech it spans the shot.
// Times in milliseconds; speechStart/speechEnd are relative to the shot, -1 = no speech.
QString subtitleCue(int number, qint64 shotStart, qint64 shotLength, qint64 speechStart, qint64 speechEnd,
                    const QString &text)
{
    qint64 from = shotStart, to = shotStart + shotLength;
    if (speechStart >= 0 && speechEnd > speechStart) {
        from = shotStart + speechStart;
        to = std::min(shotStart + shotLength, std::max(shotStart + speechEnd + 400, from + 1200));
    }
    return QString::number(number) + "\n" + cueTime(from) + " --> " + cueTime(to) + "\n" + text + "\n\n";
}

namespace {
QString timestamp() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODate); }

QString writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
        file.write(bytes) != bytes.size() || !file.flush()) return file.errorString();
    return {};
}

QString ffmpeg(const Execution &exec, const QStringList &args)
{
    return exec.run("ffmpeg", QStringList{"-nostdin", "-n", "-loglevel", "error"} + args);
}

QString fit(const QJsonObject &settings)
{
    return QString("scale=%1:%2:force_original_aspect_ratio=decrease,pad=%1:%2:(ow-iw)/2:(oh-ih)/2,setsar=1")
        .arg(settings["width"].toInt()).arg(settings["height"].toInt());
}

QString clip(const QJsonObject &options, const QString &output, const Execution &exec)
{
    const auto settings = options["settings"].toObject();
    const int fps = settings["fps"].toInt(), duration = options["seconds"].toInt();
    const auto motion = options["motion"].toString();
    const bool video = options["video"].toBool();
    if (motion != "Fit" && (video || (motion != "Push in" && motion != "Pull out")))
        return "Use Fit for imported footage or choose a supported still motion";
    const auto size = QString("%1x%2").arg(settings["width"].toInt()).arg(settings["height"].toInt());
    QStringList args;
    if (options["sequence"].toBool()) args << "-framerate" << QString::number(fps);
    else if (video) args << "-ss" << QString::number(options["trim"].toInt());
    args << "-protocol_whitelist" << "file" << "-i" << options["source"].toString();
    auto filter = fit(settings);
    if (motion == "Fit") {
        filter += QString(",fps=%1,tpad=stop_mode=clone:stop_duration=%2").arg(fps).arg(duration);
    } else {
        // The user explicitly opted into a centered, 12 percent camera move.
        const auto fraction = QString("on/%1").arg(qMax(1, fps * duration - 1));
        const auto zoom = motion == "Push in" ? "1+0.12*" + fraction : "1.12-0.12*" + fraction;
        const auto intermediate = settings["width"].toInt() >= settings["height"].toInt()
            ? "3840:-2" : "-2:3840";
        filter += QString(",scale=%5,zoompan=z='%1':x='iw/2-iw/zoom/2':y='ih/2-ih/zoom/2':d=%2:s=%3:fps=%4")
                      .arg(zoom).arg(duration * fps).arg(size).arg(fps).arg(intermediate);
    }
    const auto fade = qMin(fps / 2, fps * duration / 2);
    if (fade && options["fadeIn"].toBool()) filter += QString(",fade=t=in:s=0:n=%1").arg(fade);
    if (fade && options["fadeOut"].toBool())
        filter += QString(",fade=t=out:s=%1:n=%2").arg(fps * duration - fade - 1).arg(fade);
    args << "-progress" << "pipe:2" << "-nostats" << "-stats_period" << "0.25"
         << "-vf" << filter << "-frames:v" << QString::number(duration * fps) << "-an" << "-c:v"
         << "libx264" << "-pix_fmt" << "yuv420p" << "-preset" << settings["preset"].toString("veryfast")
         << "-crf" << QString::number(settings["crf"].toInt(17)) << output;
    auto error = ffmpeg(exec, args);
    if (!error.isEmpty()) return error;
    const auto poster = options["thumbnail"].toString();
    if (!poster.isEmpty()) {
        exec.progress("Creating take preview…");
        error = ffmpeg(exec, {"-i", output, "-frames:v", "1", "-vf", "scale=480:-2", poster});
        if (error.isEmpty() && !QFileInfo(poster).size()) return "No frames at the selected trim";
    }
    return error;
}

// The multitrack export: dialogue keys the ducking of music and ambience,
// every bus is mixed sample-accurately in QtMesh::Audio and the result is
// normalized to the project's loudness target before AAC encoding.
QString multitrack(const QJsonObject &doc, const QString &document, const QDir &folder, const QString &language,
                   const Execution &exec, const QString &voicePcm, const QByteArray &impacts, const QString &subtitles,
                   const QtMesh::Audio::Track sceneSounds[3], int seconds, const QJsonObject &narrator,
                   const QJsonArray &speakers, QJsonObject &movie)
{
    using namespace QtMesh::Audio;
    exec.progress("Mixing " + language);
    const auto base = folder.filePath(language);
    const auto tracks = doc["tracks"].toObject();
    const auto audio = doc["audio"].toObject();
    std::vector<Track> mixTracks;
    Track voice;
    voice.id = "dialogue";
    voice.dialogue = true;
    voice.gain = qBound(0, tracks["volume"].toInt(100), 200) / 100.0 * audio["dialogueVolume"].toDouble(1);
    QFile pcm(voicePcm);
    if (!pcm.open(QIODevice::ReadOnly)) return pcm.errorString();
    voice.clips.push_back(Clip{std::make_shared<Buffer>(fromS16(pcm.readAll(), 1))});
    mixTracks.push_back(voice);
    for (const auto &key : QStringList{"soundtrack", "effects"}) {
        const auto file = resolve(document, tracks[key].toString());
        if (file.isEmpty()) continue;
        QString error;
        auto data = decodeFile(file, &error, exec.cancelled);
        if (!data) return error.isEmpty() ? "Missing " + key : error;
        Track legacy;
        legacy.id = key;
        legacy.duck = key == "soundtrack" && tracks["duck"].toBool();
        legacy.gain = qBound(0, tracks[key + "Volume"].toInt(60), 200) / 100.0;
        legacy.clips.push_back(Clip{data});
        mixTracks.push_back(legacy);
    }
    const double effectsGain = qBound(0, tracks["effectsVolume"].toInt(60), 200) / 100.0;
    if (!impacts.isEmpty()) {
        Track hits;
        hits.id = "impacts";
        hits.gain = effectsGain;
        hits.clips.push_back(Clip{std::make_shared<Buffer>(fromS16(impacts, 1))});
        mixTracks.push_back(hits);
    }
    const auto busGain = audio["sceneVolume"].toObject();
    const char *names[] = {"effects", "ambience", "foley"};
    for (int k = 0; k < 3; ++k) {
        if (sceneSounds[k].clips.empty()) continue;
        Track bus = sceneSounds[k];
        bus.id = QString("scene-") + names[k];
        bus.duck = k == 1;
        bus.gain = busGain[names[k]].toDouble(1.0);
        mixTracks.push_back(bus);
    }
    const auto load = [&](const QString &file, QString *error) {
        return decodeFile(resolve(document, file), error, exec.cancelled);
    };
    for (const auto &entry : audio["tracks"].toArray()) {
        const auto json = entry.toObject();
        // Per-language variants: a track may be limited to some languages.
        const auto only = json["languages"].toArray();
        if (!only.isEmpty() && !only.contains(language)) continue;
        Track track;
        if (const auto error = parseTrack(json, load, track); !error.isEmpty()) return error;
        mixTracks.push_back(track);
    }
    // Solo: when any track is soloed, only soloed tracks and dialogue play.
    // Only tracks that play in this language count: a soloed en-US track must not
    // mute everything in the pt-BR export.
    QStringList soloed;
    for (const auto &entry : audio["tracks"].toArray()) {
        const auto json = entry.toObject();
        const auto only = json["languages"].toArray();
        if (json["solo"].toBool() && (only.isEmpty() || only.contains(language))) soloed << json["id"].toString();
    }
    if (!soloed.isEmpty())
        for (auto &t : mixTracks) if (!t.dialogue && !soloed.contains(t.id)) t.mute = true;
    Ducking ducking;
    const auto duck = audio["ducking"].toObject();
    ducking.depth = duck["depth"].toDouble(ducking.depth);
    ducking.attack = duck["attack"].toDouble(ducking.attack);
    ducking.release = duck["release"].toDouble(ducking.release);
    ducking.threshold = duck["threshold"].toDouble(ducking.threshold);
    Master master;
    const auto m = audio["master"].toObject();
    master.gain = m["volume"].toDouble(1);
    master.normalize = m["normalize"].toBool(true);
    master.loudness = m["loudness"].toDouble(-16);
    // AAC encoding overshoots the limited PCM by up to ~0.7 dB, so the limiter aims below
    // the target by a codec headroom (measured on the delivered files, not the PCM).
    master.truePeak = m["truePeak"].toDouble(-1) - m["codecHeadroom"].toDouble(1.0);
    Report report;
    const auto mixed = mix(mixTracks, seconds, ducking, master, &report);
    if (exec.cancelled()) return "Cancelled";
    QSaveFile file(base + "-mix.f32");
    const auto bytes = toF32Stereo(mixed);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) return file.errorString();
    QStringList args{"-i", folder.filePath("master.mp4"), "-f", "f32le", "-ar", "48000", "-ac", "2", "-i", base + "-mix.f32"};
    if (!subtitles.isEmpty()) {
        auto error = writeFile(base + ".srt", subtitles.toUtf8());
        if (!error.isEmpty()) return error;
        args << "-i" << base + ".srt";
    }
    args << "-map" << "0:v:0" << "-map" << "1:a:0";
    if (!subtitles.isEmpty()) args << "-map" << "2:s:0" << "-c:s" << "mov_text"
                                    << "-metadata:s:s:0" << "language=" + subtitleLanguage(language);
    const int bitrate = doc["settings"].toObject()["audioBitrate"].toInt(256);
    args << "-c:v" << "copy" << "-c:a" << "aac" << "-b:a" << QString::number(bitrate) + "k" << "-ar" << "48000"
         << "-movflags" << "+faststart" << base + ".mp4";
    exec.progress(QString("Muxing %1 • %2 LUFS, %3 dBTP").arg(language)
                  .arg(report.loudness, 0, 'f', 1).arg(report.truePeak, 0, 'f', 1));
    movie = {{"language", language}, {"speechProvider", narrator["provider"]}, {"file", base + ".mp4"},
             {"voice", narrator["voice"]}, {"speed", narrator["speed"]}, {"speakers", speakers},
             {"mix", QJsonObject{{"tracks", report.tracks}, {"clips", report.clips},
                                 {"loudness", report.loudness}, {"truePeak", report.truePeak}}}};
    return ffmpeg(exec, args);
}

QString localize(const QJsonObject &doc, const QString &document, const QDir &folder, const QString &language,
                 const Execution &exec, const Providers &providers, QJsonObject &movie)
{
    const auto base = folder.filePath(language);
    const auto tracks = doc["tracks"].toObject();
    const auto volume = qBound(0, tracks["volume"].toInt(100), 200) / 100.0;
    const auto narrator = narratorSettings(tracks, language);
    QFile audio(base + ".pcm");
    if (!audio.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return audio.errorString();
    int index = 0, time = 0, cue = 0;
    QByteArray impacts;
    QString subtitles;
    QJsonArray speakers;
    QtMesh::Audio::Track sceneSounds[3]; // effects, ambience, foley cues from cinematic takes
    for (const auto &v : doc["shots"].toArray()) {
        if (exec.cancelled()) return "Cancelled";
        const auto shot = v.toObject();
        if (!shot["enabled"].toBool(true)) continue;
        const auto line = shot["lines"].toObject()[language].toObject();
        const int seconds = shot["seconds"].toInt();
        const auto narration = line["narration"].toString().trimmed();
        const auto dialogue = line["dialogue"].toString().trimmed();
        auto text = line["subtitle"].toString().trimmed();
        if (text.isEmpty()) text = withoutPauseMarks(narration + " " + dialogue);
        text.replace('\r', ' ').replace('\n', ' ');
        const bool subtitled = !text.isEmpty() && tracks["subtitles"].toBool();
        const qint64 shotStart = qint64(time) * 1000;
        const auto take = selectedTake(shot);
        if (take["provider"] == "qtmesh.cinematic") {
            const auto meta = take["generation"].toObject();
            const int rate = take["settings"].toObject()["fps"].toInt(24);
            auto sound = QtMesh::impactAudio(meta["scene"].toObject(),
                meta["firstFrame"].toInt() + take["clipIn"].toInt()*rate, seconds*rate, rate);
            if (!sound.isEmpty()) {
                impacts.append(QByteArray(qsizetype(time)*96000-impacts.size(), 0));
                impacts.append(sound);
            }
            // Renderer cue sheet: footsteps, clip markers and scene sounds for this take.
            QFile sheet(QDir(resolve(document, meta["frames"].toString())).filePath("cues.json"));
            if (!meta["frames"].toString().isEmpty() && sheet.open(QIODevice::ReadOnly)) {
                const auto cues = QJsonDocument::fromJson(sheet.readAll()).object()["cues"].toArray();
                const double first = double(meta["firstFrame"].toInt() + take["clipIn"].toInt()*rate)/rate;
                static const QStringList kinds{"effects", "ambience", "foley"};
                for (int k = 0; k < 3; ++k) {
                    QJsonArray mine;
                    for (const auto &c : cues)
                        if (c.toObject()["kind"].toString("effects") == kinds[k] ||
                            (k == 0 && !kinds.contains(c.toObject()["kind"].toString("effects")))) mine.append(c);
                    QtMesh::Audio::Track part;
                    QString failure;
                    if (!QtMesh::Audio::cueTrack(mine, first, seconds, part, &failure)) return failure;
                    for (auto clip : part.clips) {
                        // Shift onto the movie timeline and end at the cut.
                        const double room = seconds - clip.start;
                        const double natural = clip.duration >= 0 ? clip.duration
                            : clip.data ? (clip.data->seconds() - clip.in)/clip.pitch : 0;
                        // A loop without its own length runs to the cut; any clip ends at the cut.
                        const double wanted = clip.loop && clip.duration < 0 ? room : natural;
                        if (wanted > room || (clip.loop && clip.duration < 0)) {
                            clip.duration = room;
                            clip.fadeOut = std::max(clip.fadeOut, std::min(0.06, room/2));
                        }
                        clip.start += time;
                        for (auto &k2 : clip.keys) k2.time += time;
                        for (auto &k2 : clip.panKeys) k2.time += time;
                        sceneSounds[k].clips.push_back(clip);
                    }
                }
            }
        }
        time += seconds;
        ++index;
        QByteArray samples;
        qint64 speechStart = -1;
        if (tracks["speech"].toBool()) {
            const auto delay = qBound(0, line["delayMs"].toInt(), seconds * 1000);
            samples.append(QByteArray(delay * 96, '\0'));
            speechStart = delay;
            const auto recording = resolve(document, line["recording"].toString());
            for (int part = 0; part < 2; ++part) {
                const auto script = part ? dialogue : narration;
                if (recording.isEmpty() && script.isEmpty()) continue;
                const auto stem = base + "-" + QString::number(index) + (part ? "-dialogue" : "");
                auto input = recording;
                if (recording.isEmpty()) {
                    const auto speaker = part ? line["speaker"].toString() : QString();
                    auto voice = speakerSettings(doc, language, speaker);
                    const auto direction = line[part ? "dialogueDirection" : "direction"].toString().trimmed();
                    if (!voice.isEmpty() && !direction.isEmpty()) voice["direction"] = direction;

                    if (voice.isEmpty()) return QString("Unknown speaker in shot %1").arg(index);
                    exec.progress(QString("%1 • %2 %3").arg(language, part ? "Dialogue" : "Narration").arg(index));
                    input = stem + ".wav";
                    auto spoken = voice;
                    resolveSample(spoken, document);
                    const auto error = synthesize(spoken, script, input, exec, providers);
                    if (!error.isEmpty()) return error;
                    if (const auto failure = applyVoiceEffect(voice, input, exec); !failure.isEmpty()) return failure;
                    speakers.append(QJsonObject{{"shot", shot["id"]}, {"speaker", speaker}, {"voice", voice}});
                    if (part && !narration.isEmpty()) samples.append(QByteArray(24000, '\0'));
                } else if (!QFileInfo(input).isFile()) {
                    return QString("Missing recording in shot %1").arg(index);
                }
                // Decode past the longest overrun that may be fitted, so a longer line
                // is still measured whole and rejected instead of silently cut.
                const auto error = ffmpeg(exec, {"-protocol_whitelist", "file", "-i", input, "-t",
                    QString::number(seconds * 1.15 + 1, 'f', 3), "-ac", "1", "-ar", "48000", "-f", "s16le",
                    stem + ".pcm"});
                if (!error.isEmpty()) return error;
                QFile pcm(stem + ".pcm");
                if (!pcm.open(QIODevice::ReadOnly)) return pcm.errorString();
                const qint64 room = qint64(seconds) * 96000 - samples.size();
                if (pcm.size() > room && room > 0 && pcm.size() <= room * 115 / 100) {
                    // Expressive voices vary in length from take to take. A small
                    // overrun is tempo-fitted (pitch kept) instead of failing.
                    // Aim slightly short of the room (at most 0.1 s, never more than a tenth of it).
                    const qint64 margin = std::min<qint64>(9600, room / 10) & ~qint64(1);
                    const double tempo = double(pcm.size()) / double(room - margin);
                    exec.progress(QString("%1 • fitting line %2 to the shot (%3% faster)")
                                  .arg(language).arg(index).arg(qRound((tempo - 1) * 100)));
                    pcm.close();
                    const auto fitted = stem + "-fit.pcm";
                    const auto error = ffmpeg(exec, {"-f", "s16le", "-ar", "48000", "-ac", "1", "-i", stem + ".pcm",
                        "-af", "atempo=" + QString::number(tempo, 'f', 4), "-f", "s16le", "-ar", "48000", "-ac", "1", fitted});
                    if (!error.isEmpty()) return error;
                    pcm.setFileName(fitted);
                    if (!pcm.open(QIODevice::ReadOnly)) return pcm.errorString();
                    // The tempo filter may pad a few milliseconds; that tail is silence.
                    if (pcm.size() > room && pcm.size() <= room + margin + 9600) {
                        samples += pcm.read(room & ~qint64(1));
                        if (!recording.isEmpty()) break;
                        continue;
                    }
                }
                if (pcm.size() + samples.size() > seconds * 96000)
                    return QString("%1 speech exceeds shot %2. Shorten the line or extend the shot.").arg(language).arg(index);
                samples += pcm.readAll();
                if (!recording.isEmpty()) break;
            }
        }
        const qint64 speechEnd = speechStart >= 0 ? samples.size() / 96 : -1;
        if (subtitled)
            subtitles += subtitleCue(++cue, shotStart, qint64(seconds) * 1000, speechStart, speechEnd, text);
        samples.append(QByteArray(seconds * 96000 - samples.size(), '\0'));
        if (audio.write(samples) != samples.size()) return audio.errorString();
    }
    if (!audio.flush()) return audio.errorString();
    audio.close();
    bool cueSounds = false;
    for (const auto &t : sceneSounds) cueSounds |= !t.clips.empty();
    if (doc.contains("audio") || cueSounds)
        return multitrack(doc, document, folder, language, exec, audio.fileName(), impacts, subtitles,
                          sceneSounds, time, narrator, speakers, movie);
    QStringList args{"-i", folder.filePath("master.mp4"), "-f", "s16le", "-ar", "48000", "-ac", "1", "-i", audio.fileName()};
    int streams = 1;
    QString graph = QString("[1:a]volume=%1,pan=stereo|c0=c0|c1=c0[voice];").arg(volume);
    QString inputs = "[voice]";
    for (const auto &key : QStringList{"soundtrack", "effects"}) {
        const auto file = resolve(document, tracks[key].toString());
        if (file.isEmpty()) continue;
        if (!QFileInfo(file).isFile()) return "Missing " + key + ". Relink or remove it under Output.";
        args << "-protocol_whitelist" << "file" << "-i" << file;
        const auto gain = qBound(0, tracks[key + "Volume"].toInt(60), 200) / 100.0;
        graph += QString("[%1:a]volume=%2").arg(++streams).arg(gain);
        if (key == "soundtrack" && tracks["duck"].toBool()) {
            graph += "[music];[voice]asplit=2[spoken][control];"
                     "[music][control]sidechaincompress=threshold=0.03:ratio=5:attack=15:release=350";
            inputs = "[spoken]";
        }
        graph += "[" + key + "];";
        inputs += "[" + key + "]";
    }
    if (!impacts.isEmpty()) {
        const auto path = base + "-impact.pcm";
        const auto error = writeFile(path, impacts);
        if (!error.isEmpty()) return error;
        args << "-f" << "s16le" << "-ar" << "48000" << "-ac" << "1" << "-i" << path;
        const auto gain = qBound(0, tracks["effectsVolume"].toInt(60), 200)/100.;
        graph += QString("[%1:a]volume=%2,pan=stereo|c0=c0|c1=c0[impact];").arg(++streams).arg(gain);
        inputs += "[impact]";
    }
    if (!subtitles.isEmpty()) {
        auto error = writeFile(base + ".srt", subtitles.toUtf8());
        if (!error.isEmpty()) return error;
        args << "-i" << base + ".srt";
    }
    exec.progress("Muxing " + language);
    args << "-map" << "0:v:0";
    if (streams == 1) {
        args << "-map" << "1:a:0" << "-af" << ("volume=" + QString::number(volume));
    } else {
        graph += inputs + QString("amix=inputs=%1:duration=first:normalize=0,"
                                  "alimiter=limit=0.95:level=false:latency=true[mix]").arg(streams);
        args << "-filter_complex" << graph << "-map" << "[mix]";
    }
    // The project's bitrate applies to every export path, not only the multitrack mix.
    args << "-b:a" << QString::number(qBound(32, doc["settings"].toObject()["audioBitrate"].toInt(256), 512)) + "k";
    if (!subtitles.isEmpty()) args << "-map" << QString::number(streams + 1) + ":s:0" << "-c:s" << "mov_text"
                                    << "-metadata:s:s:0" << "language=" + subtitleLanguage(language);
    args << "-c:v" << "copy" << "-c:a" << "aac" << "-movflags" << "+faststart" << base + ".mp4";
    movie = {{"language", language}, {"speechProvider", narrator["provider"]}, {"file", base + ".mp4"},
             {"voice", narrator["voice"]}, {"speed", narrator["speed"]}, {"speakers", speakers}};
    return ffmpeg(exec, args);
}
}

Providers localProviders(const QString &renderer)
{
    Providers providers;
    for (auto type : {Media::Image, Media::Clip}) {
        const bool video = type == Media::Clip;
        providers.add({video ? "ffmpeg.trim" : "ffmpeg.motion", video ? "Trim clip" : "Still motion",
                       type, Media::Clip, {"ffmpeg"}, "CPU", "External FFmpeg with libx264",
                       {{"motion", video ? QJsonArray{"Fit"} : QJsonArray{"Fit","Push in","Pull out"}}}}, clip);
    }
    registerVideoModels(providers, renderer, clip);
    registerSpeech(providers);
    registerBlender(providers, clip);
    if (!renderer.isEmpty()) {
        providers.add({"qtmesh.cinematic", "QtMesh Cinematic (Ogre3D)", Media::Scene, Media::Clip,
                       {"QtMeshEditor", "ffmpeg"}, "Ogre", "Host renderer", {{"format", "qmscene"},
                        {"passes",QJsonArray{"RGB","depth","normal","mask","pose","camera"}}}},
            [renderer](const QJsonObject &options, const QString &output, const Execution &exec) -> QString {
                const auto settings = options["settings"].toObject();
                const auto generation = options["generation"].toObject();
                const int fps = settings["fps"].toInt();
                const int first = generation["firstFrame"].toInt();
                if (first < 0 || first > 10000000) return "Invalid first frame";
                const auto camera = generation["sceneCamera"].toString().trimmed();
                QStringList args{"render-scene", options["source"].toString(),
                    "--start", QString::number(first), "--end", QString::number(first + fps * options["seconds"].toInt()),
                    "--fps", QString::number(fps), "--resolution",
                    QString("%1x%2").arg(settings["width"].toInt()).arg(settings["height"].toInt()),
                    "--output", output};
                if (!camera.isEmpty()) args << "--camera" << camera;
                if (!options["assetRoot"].toString().isEmpty()) args << "--asset-root" << options["assetRoot"].toString();
                if (generation["conditioning"].toBool()) args << "--passes" << "all";
                if (settings.contains("crf")) args << "--crf" << QString::number(settings["crf"].toInt());
                if (settings.contains("preset")) args << "--preset" << settings["preset"].toString();
                if (settings["supersample"].toInt(1) > 1) args << "--supersample" << QString::number(settings["supersample"].toInt());
                auto error = exec.run(renderer, args);
                if (!error.isEmpty() || options["thumbnail"].toString().isEmpty()) return error;
                return ffmpeg(exec, {"-i", output, "-frames:v", "1", "-vf", "scale=480:-2", options["thumbnail"].toString()});
            });
        providers.add({"qtmesh.orbit", "Ogre turntable", Media::Model, Media::Clip,
                       {"QtMeshEditor", "ffmpeg"}, "Ogre", "Host renderer", {{"maxFrames", 240}}},
            [renderer](const QJsonObject &options, const QString &output, const Execution &exec) -> QString {
                const auto settings = options["settings"].toObject();
                const auto camera = options["camera"].toObject();
                const auto count = options["seconds"].toInt() * settings["fps"].toInt();
                const auto w = settings["width"].toInt(), h = settings["height"].toInt();
                if (count > 240 || w * h > 1920 * 1080)
                    return "Turntable takes support up to 240 frames at up to 1920 × 1080";
                const auto folder = output + ".frames";
                if (!QDir().mkpath(folder)) return "Cannot create render folder";
                const auto sequence = folder + "/render-%04d.png";
                exec.progress(QString("Ogre • rendering %1 frames").arg(count));
                auto error = exec.run(renderer, {"turntable", options["source"].toString(), "-o", sequence,
                    "--frames", QString::number(count), "--size", QString("%1x%2").arg(w).arg(h),
                    "--elevation", QString::number(camera["elevation"].toInt(12))});
                if (!error.isEmpty()) return error;
                auto converted = options;
                converted["source"] = sequence;
                converted["video"] = true;
                converted["sequence"] = true;
                converted["motion"] = "Fit";
                return clip(converted, output, exec);
            });
        providers.add({"qtmesh.ogre", "Ogre still", Media::Model, Media::Image, {"QtMeshEditor"}, "Ogre",
                       "Host renderer", {{"camera", QJsonArray{"azimuth","elevation"}}}},
            [renderer](const QJsonObject &options, const QString &output, const Execution &exec) {
                const auto camera = options["camera"].toObject();
                return exec.run(renderer, {"isometric", options["source"].toString(), "-o", output,
                    "--directions", "1", "--frames", "1", "--size", "1280x720", "--padding", "1.1",
                    "--elevation", QString::number(camera["elevation"].toInt(12)),
                    "--start-azimuth", QString::number(camera["azimuth"].toInt(25))});
            });
    }
    return providers;
}

namespace {
QString generate(const Request &request, QJsonObject &doc, int index, const Execution &exec,
                 const Providers &providers, const QDir &folder)
{
    auto shots = doc["shots"].toArray();
    auto shot = shots.at(index).toObject();
    const auto generation = shot["generation"].toObject();
    const auto choice = generation["provider"].toString();
    const bool textOnly = choice.endsWith(".t2v");
    auto source = textOnly ? QString() : resolve(request.document, shot["source"].toString());
    const QFileInfo file(source);
    if (!textOnly && !file.isFile()) return QString("Missing source for shot %1").arg(index + 1);
    const auto suffix = file.suffix().toLower();
    const bool scene = suffix == "qmscene";
    const bool video = QStringList{"mp4","mov","mkv"}.contains(suffix);
    const bool blender = choice == "blender.cycles";
    const bool model = QStringList{"glb","gltf","obj","mesh"}.contains(suffix) || (blender && suffix == "blend");
    if (blender && !model) return "Choose a Blender scene or model";
    if (!scene && !textOnly && !video && !model && !QStringList{"png","jpg","jpeg","webp"}.contains(suffix))
        return "Use a supported local image, clip or mesh";
    exec.progress(QString("Generating shot %1").arg(index + 1));
    const auto base = folder.filePath("take-" + QString::number(index + 1));
    const bool orbit = model && choice.isEmpty() && shot["motion"] == "Orbit";
    const auto input = scene ? Media::Scene : (orbit || blender) ? Media::Model : textOnly ? Media::Text : video ? Media::Clip : Media::Image;
    const auto provider = providers.select(input, Media::Clip, orbit ? QStringLiteral("qtmesh.orbit") : choice);
    if (provider.isEmpty()) return "No compatible video provider for this source";
    QString renderer;
    if (model && !orbit && !blender) {
        renderer = providers.select(Media::Model, Media::Image);
        if (renderer.isEmpty()) return "A mesh requires the QtMesh renderer";
        auto error = providers.execute(renderer, Media::Model, Media::Image,
            {{"source", source}, {"camera", shot["camera"]}}, base + ".png", exec);
        if (!error.isEmpty()) return error;
        source = base + ".png";
    }
    const auto output = base + ".mp4", thumbnail = base + "-preview.png";
    auto options = QJsonObject{{"source", source}, {"settings", doc["settings"]}, {"seconds", shot["seconds"]}, {"camera", shot["camera"]},
        {"prompt", shot["prompt"]}, {"negativePrompt", shot["negativePrompt"]}, {"generation", generation},
        {"motion", shot["motion"]}, {"video", video}, {"trim", shot["trim"]}, {"thumbnail", thumbnail}};
    QJsonObject revision;
    if (scene) {
        QFile document(source);
        if (!document.open(QIODevice::ReadOnly)) return document.errorString();
        revision = QJsonDocument::fromJson(document.readAll()).object();
        if (revision.isEmpty()) return "Invalid scene document";
        QFile snapshot(base+".qmscene");
        const auto bytes=QJsonDocument(revision).toJson(QJsonDocument::Compact);
        if (!snapshot.open(QIODevice::NewOnly|QIODevice::WriteOnly) || snapshot.write(bytes)!=bytes.size() ||
            !snapshot.flush()) return snapshot.errorString();
        snapshot.close();
        options["source"]=snapshot.fileName();
        options["assetRoot"]=file.absolutePath();
    }
    auto error = providers.execute(provider, input, Media::Clip, options, output, exec);
    if (!error.isEmpty()) return error;
    if (!QFileInfo(output).size()) return "Missing output from video provider";
    const auto id = uid();
    auto takes = shot["takes"].toArray();
    auto provenance = generation;
    if (scene) {
        renderer = "qtmesh.cinematic";
        provenance["scene"] = revision;
        provenance["frames"] = reference(request.document, output + ".frames");
    }
    if (blender) {
        renderer = "blender.cycles";
        provenance["frames"] = reference(request.document, output + ".frames");
    }
    for (const auto &profile : videoModels()) {
        if (provider.startsWith(profile.id + ".")) provenance = videoParameters(profile, options);
    }
    takes.append(QJsonObject{{"id", id}, {"file", reference(request.document, output)},
        {"thumbnail", reference(request.document, thumbnail)},
        {"source", textOnly ? QJsonValue("") : shot["source"]},
        {"motion", choice.isEmpty() ? shot["motion"] : QJsonValue("Generated")},
        {"generation", provenance},
        {"negativePrompt", provenance.value("negativePrompt").toString(shot["negativePrompt"].toString())},
        {"provider", provider}, {"renderer", renderer}, {"canvas", shot["canvas"]}, {"prompt", shot["prompt"]}, {"camera", shot["camera"]},
        {"trim", shot["trim"]}, {"settings", doc["settings"]}, {"seconds", shot["seconds"]},
        {"sourceModified", file.lastModified().toUTC().toString(Qt::ISODate)}, {"created", timestamp()}});
    shot["takes"] = takes;
    if (request.approveMissing) shot["selected"] = id;
    shots[index] = shot;
    doc["shots"] = shots;
    return {};
}

QString compose(const Request &request, QJsonObject &doc, const Execution &exec,
                const Providers &providers, const QDir &folder)
{
    auto shots = doc["shots"].toArray();
    auto settings = doc["settings"].toObject();
    const auto normalizer = providers.select(Media::Clip, Media::Clip);
    QByteArray list;
    QJsonArray timeline;
    for (int i = 0; i < shots.size(); ++i) {
        const auto shot = shots.at(i).toObject(), take = selectedTake(shot);
        if (!shot["enabled"].toBool(true)) continue; // e.g. a title card left out for in-game playback
        if (take.isEmpty() || take["seconds"] != shot["seconds"])
            return QString("Approve a matching take for shot %1").arg(i+1);
        const auto file = resolve(request.document, take["file"].toString());
        if (!QFileInfo(file).isFile() || QFileInfo(file).suffix() != "mp4") return "Missing video take";
        const auto part = "part-" + QString::number(i) + ".mp4";
        exec.progress(QString("Composing %1 of %2").arg(i+1).arg(shots.size()));
        const auto error = providers.execute(normalizer, Media::Clip, Media::Clip,
            {{"source", file}, {"video", true}, {"motion", "Fit"}, {"settings", settings}, {"seconds", shot["seconds"]},
             {"trim", take["clipIn"].toInt()}, {"fadeIn", shot["fadeIn"]}, {"fadeOut", shot["fadeOut"]}},
            folder.filePath(part), exec);
        if (!error.isEmpty()) return error;
        list += "file " + part.toUtf8() + "\n";
        timeline.append(QJsonObject{{"shot", shot["id"]}, {"take", take["id"]}, {"lines", shot["lines"]},
                                    {"clipIn", take["clipIn"].toInt()}, {"seconds", shot["seconds"]},
                                    {"fadeIn", shot["fadeIn"]}, {"fadeOut", shot["fadeOut"]}});
    }
    auto error = writeFile(folder.filePath("parts.txt"), list);
    if (!error.isEmpty()) return error;
    const auto master = folder.filePath("master.mp4");
    error = ffmpeg(exec, {"-f", "concat", "-safe", "1", "-i", folder.filePath("parts.txt"), "-c", "copy", master});
    if (!error.isEmpty()) return error;
    QJsonArray movies;
    for (const auto &language : request.languages) {
        QJsonObject movie;
        error = localize(doc, request.document, folder, language, exec, providers, movie);
        if (!error.isEmpty()) return error;
        movie["file"] = reference(request.document, movie["file"].toString());
        movies.append(movie);
    }
    auto exports = doc["exports"].toArray();
    exports.append(QJsonObject{{"created", timestamp()}, {"master", reference(request.document, master)},
        {"movies", movies}, {"settings", settings}, {"tracks", doc["tracks"]}, {"timeline", timeline}});
    doc["exports"] = exports;
    return {};
}
}

QString produce(const Request &request, QJsonObject &project, const Execution &exec, const Providers &providers)
{
    auto error = validate(project);
    if (!error.isEmpty()) return error;
    const auto shots = project["shots"].toArray();
    if (shots.isEmpty() || request.shotIndex >= shots.size()) return "Select a shot";
    if (request.shotIndex < 0 && request.languages.isEmpty()) return "Select an export language";
    for (const auto &language : request.languages)
        if (!speechLanguages().contains(language)) return "Unsupported language";
    if (exec.cancelled()) return "Cancelled";
    const auto id = uid();
    const QDir folder(request.document + ".media/" + id);
    if (!QDir().mkpath(folder.absolutePath())) return "Cannot create production folder";
    auto next = project;
    auto jobs = next["jobs"].toArray();
    QJsonObject job{{"id", id}, {"started", timestamp()}, {"folder", reference(request.document, folder.path())},
                    {"shotIndex", request.shotIndex}, {"languages", QJsonArray::fromStringList(request.languages)}};
    auto checkpoint = [&](const QString &state) {
        job["status"] = state;
        auto records = jobs;
        records.append(job);
        next["jobs"] = records;
        const auto failure = save(request.document, next);
        if (failure.isEmpty()) project = next;
        return failure;
    };
    error = checkpoint("Running");
    if (!error.isEmpty()) return error;
    for (int i = 0; i < shots.size(); ++i) {
        if (i != request.shotIndex && !(request.approveMissing && selectedTake(shots.at(i).toObject()).isEmpty()))
            continue;
        if (i != request.shotIndex && !shots.at(i).toObject()["enabled"].toBool(true)) continue;
        error = generate(request, next, i, exec, providers, folder);
        if (!error.isEmpty()) break;
        error = checkpoint("Running");
        if (!error.isEmpty()) return error;
    }
    if (error.isEmpty() && request.shotIndex < 0) error = compose(request, next, exec, providers, folder);
    job["finished"] = timestamp();
    if (!error.isEmpty()) job["error"] = error;
    auto failure = checkpoint(error.isEmpty() ? "Complete" : exec.cancelled() ? "Cancelled" : "Failed");
    return failure.isEmpty() ? error : failure;
}

QString applyVoiceEffect(const QJsonObject &voice, QString &path, const QtMesh::Execution &exec)
{
    QString unknown;
    const auto filter = voiceEffectFilter(voice["effect"].toString(), &unknown);
    if (!unknown.isEmpty()) return unknown;
    if (filter.isEmpty()) return {};
    const QFileInfo info(path);
    const auto processed = info.dir().filePath(info.completeBaseName() + "-fx.wav");
    QFile::remove(processed);
    const auto failure = ffmpeg(exec, {"-protocol_whitelist", "file", "-i", path, "-af", filter, processed});
    if (!failure.isEmpty()) return failure;
    path = processed;
    return {};
}
}
