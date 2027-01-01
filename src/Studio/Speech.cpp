#include "Speech.h"
#include <algorithm>
#include <utility>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QJsonArray>

namespace Studio {
using namespace QtMesh;

namespace {
// Studio language -> eSpeak NG voice.
const QMap<QString, QString> languages{{"en-US", "en-us"}, {"pt-BR", "pt-br"}, {"it", "it"}, {"es", "es"},
                                       {"de", "de"}, {"fr", "fr-fr"}, {"ru", "ru"}, {"pl", "pl"}, {"tr", "tr"}};
// Qwen3-TTS speaks these; Polish and Turkish fall back to Kokoro, the Mac or eSpeak NG.
bool qwenSpeaks(const QString &language) { return language != "pl" && language != "tr"; }

struct Voice {
    QString provider, language, id, label, argument;
};

// The runtime location belongs to the user, never to the project.
const QDir &kokoro()
{
    static const QDir directory(qEnvironmentVariable("QTMESH_STUDIO_KOKORO",
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/studio/tools/kokoro"));
    return directory;
}

QString python()
{
#ifdef Q_OS_WIN
    return kokoro().filePath("venv/Scripts/python.exe");
#else
    return kokoro().filePath("venv/bin/python");
#endif
}

bool kokoroInstalled()
{
    return QFileInfo(python()).isExecutable() && QFileInfo(kokoro().filePath("studio_kokoro.py")).isFile()
        && QFileInfo(kokoro().filePath("kokoro-v1.0.onnx")).size() == 325532387
        && QFileInfo(kokoro().filePath("voices-v1.0.bin")).size() == 28214398;
}

} // namespace

QString audioDirectory(const QString &id)
{
    if (id == "kokoro") return kokoro().absolutePath();
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/studio/tools/" + id;
}

QString audioPython(const QString &id)
{
#ifdef Q_OS_WIN
    return audioDirectory(id) + "/venv/Scripts/python.exe";
#else
    return audioDirectory(id) + "/venv/bin/python";
#endif
}

bool audioInstalled(const QString &id)
{
    if (id == "kokoro") return kokoroInstalled();
    const auto root = audioDirectory(id);
    if (!QFileInfo(audioPython(id)).isExecutable() || !QFileInfo(root + "/studio_audio.py").isFile()) return false;
    if (id == "whisper")
        return QFileInfo(root + "/model/model.bin").size() == 75538270
            && QFileInfo(root + "/model/tokenizer.json").size() == 2203239
            && QFileInfo(root + "/model/vocabulary.txt").size() == 459861;
#if defined(Q_OS_MACOS) && defined(Q_PROCESSOR_ARM_64)
    static const QMap<QString, qint64> qwen{{"qwen3-tts", 1006772520}, {"qwen3-tts-1.7b", 2393308931},
                                            {"qwen3-tts-1.7b-base", 2417320525}};
    if (qwen.contains(id))
        return QFileInfo(root + "/model/model.safetensors").size() == qwen.value(id)
            && QFileInfo(root + "/model/speech_tokenizer/model.safetensors").size() == 682293092;
#endif
    return false;
}

namespace {
QList<Voice> installedVoices()
{
    QList<Voice> result;
    // One voice cloned from the language's narrator sample: the same voice on every line.
    if (audioInstalled("qwen3-tts-1.7b-base"))
        for (const auto &language : languages.keys())
            if (qwenSpeaks(language))
                result.append({"qwen3-tts-1.7b-base", language, "sample", "Qwen3 1.7B · Narrator sample", "sample"});
    for (const auto &[pack, prefix] : {std::pair{"qwen3-tts-1.7b", "Qwen3 1.7B · "}, std::pair{"qwen3-tts", "Qwen3 · "}}) {
        if (!audioInstalled(pack)) continue;
        for (const auto &language : languages.keys())
            if (qwenSpeaks(language)) for (const QString &name : QStringList{"Ryan", "Aiden", "Vivian", "Serena", "Uncle_Fu",
                                                  "Eric", "Dylan", "Ono_Anna", "Sohee"})
                result.append({pack, language, name, prefix + name, name});
    }
    if (kokoroInstalled()) {
        const QMap<QString, QStringList> presets{
            {"en-US", {"af_heart", "af_bella", "af_nicole", "am_fenrir", "am_michael", "am_onyx",
                       "bf_emma", "bm_george", "bm_fable"}},
            {"pt-BR", {"pf_dora", "pm_alex", "pm_santa"}},
            {"it", {"if_sara", "im_nicola"}}, {"es", {"ef_dora", "em_alex", "em_santa"}}, {"fr", {"ff_siwis"}}
        };
        for (auto it = presets.cbegin(); it != presets.cend(); ++it) {
            for (const auto &id : it.value()) {
                auto name = id.mid(3);
                name[0] = name[0].toUpper();
                if (id.startsWith("b")) name += " (UK)";
                result.append({"kokoro-82m", it.key(), id, "Kokoro · " + name, id});
            }
        }
    }
    for (auto it = languages.cbegin(); it != languages.cend(); ++it) {
        for (const auto &variant : QStringList{"", "+m3", "+f3", "+m5", "+f5"}) {
            const auto id = it.value() + variant;
            result.append({"espeak-ng", it.key(), id, "eSpeak NG · " + id, id});
        }
    }
#ifdef Q_OS_MACOS
    // say prints localized display names. Save stable names with their locale.
    QProcess say;
    say.start("/usr/bin/say", {"-v", "?"});
    if (say.waitForFinished(2500) && say.exitCode() == 0) {
        const QRegularExpression row("^(.+?)\\s+([a-z]{2})_([A-Z]{2})\\s+#");
        for (const auto &line : QString::fromUtf8(say.readAllStandardOutput()).split('\n')) {
            const auto match = row.match(line);
            if (!match.hasMatch()) continue;
            const auto locale = match.captured(2) + "-" + match.captured(3);
            const auto language = match.captured(2) == "en" ? QString("en-US") :
                                  match.captured(2) == "pt" ? locale : match.captured(2);
            if (!languages.contains(language)) continue;
            const auto argument = match.captured(1).trimmed();
            const auto id = argument.section(" (", 0, 0) + " · " + locale;
            if (std::none_of(result.cbegin(), result.cend(), [&](const Voice &v) { return v.id == id; }))
                result.append({"macos-say", language, id, "Mac · " + id, argument});
        }
    }
#endif
    return result;
}

const QList<Voice> &catalog()
{
    static thread_local QList<Voice> result;
    static thread_local int installed = -1;
    const int current = int(kokoroInstalled()) + 2 * int(audioInstalled("qwen3-tts"))
                      + 4 * int(audioInstalled("qwen3-tts-1.7b"))
                      + 8 * int(audioInstalled("qwen3-tts-1.7b-base"));
    if (installed != current) {
        result = installedVoices();
        installed = current;
    }
    return result;
}

QString speak(const QString &provider, const QJsonObject &options, const QString &output, const Execution &exec)
{
    const auto language = options["language"].toString();
    const auto voice = options["voice"].toString(languages.value(language));
    const int speed = options["speed"].toInt(100);
    if (speed < 70 || speed > 140) return "Choose a narration speed between 70% and 140%";
    const auto &voices = catalog();
    const auto entry = std::find_if(voices.cbegin(), voices.cend(), [&](const Voice &v) {
        return v.provider == provider && v.language == language && v.id == voice;
    });
    if (entry == voices.cend()) return "Voice unavailable for " + language + ". Choose another narrator.";
    QFile script(output + ".txt");
    const auto text = options["text"].toString().toUtf8();
    if (!script.open(QIODevice::WriteOnly | QIODevice::NewOnly) || script.write(text) != text.size() ||
        !script.flush()) return script.errorString();
    script.close();
    if (provider == "qwen3-tts-1.7b-base") {
        const auto sample = options["sample"].toString();
        const auto words = options["sampleText"].toString().trimmed().toUtf8();
        if (!QFileInfo(sample).isFile() || words.isEmpty())
            return "Create or choose a narrator sample, with its transcript, for " + language;
        QFile transcript(output + ".sample.txt");
        if (!transcript.open(QIODevice::WriteOnly | QIODevice::NewOnly) || transcript.write(words) != words.size()
            || !transcript.flush()) return transcript.errorString();
        transcript.close();
        const auto raw = speed == 100 ? output : output + ".raw.wav";
        const auto error = exec.run(audioPython(provider), {"-I", audioDirectory(provider) + "/studio_audio.py",
                                    "clone", language, sample, transcript.fileName(), script.fileName(), raw});
        if (!error.isEmpty() || speed == 100) return error;
        return exec.run("ffmpeg", {"-nostdin", "-v", "error", "-i", raw, "-af",
                                   "atempo=" + QString::number(speed / 100.), output});
    }
    if (provider.startsWith("qwen3-tts")) {
        const auto raw = speed == 100 ? output : output + ".raw.wav";
        QStringList args{"-I", audioDirectory(provider) + "/studio_audio.py",
                         "speak", language, entry->argument, script.fileName(), raw};
        // Only the 1.7B model follows a delivery direction; the 0.6B one turns
        // it into erratic pitch, so it never receives one.
        const auto direction = options["direction"].toString().trimmed().toUtf8();
        if (provider == "qwen3-tts-1.7b" && !direction.isEmpty()) {
            QFile note(output + ".direction.txt");
            if (!note.open(QIODevice::WriteOnly | QIODevice::NewOnly) || note.write(direction) != direction.size()
                || !note.flush()) return note.errorString();
            args << note.fileName();
        }
        const auto error = exec.run(audioPython(provider), args);
        if (!error.isEmpty() || speed == 100) return error;
        return exec.run("ffmpeg", {"-nostdin", "-v", "error", "-i", raw, "-af",
                                   "atempo=" + QString::number(speed / 100.), output});
    }
    if (provider == "kokoro-82m") {
        if (!kokoroInstalled()) return "Kokoro files missing. Restore the local voice pack or choose another narrator.";
        return exec.run(python(), {"-I", kokoro().filePath("studio_kokoro.py"), entry->argument,
                                   QString::number(speed), script.fileName(), output});
    }
    const auto rate = QString::number(qRound(158 * speed / 100.0));
    if (provider == "macos-say")
        return exec.run("/usr/bin/say", {"-v", entry->argument, "-r", rate, "--data-format=LEI16@24000",
                                        "-o", output, "-f", script.fileName()});
    return exec.run("espeak-ng", {"-v", entry->argument, "-s", rate, "-w", output, "-f", script.fileName()});
}
}

QStringList speechLanguages() { return languages.keys(); }

QStringList voiceEffects() { return {"network", "radio", "helmet"}; }

QString voiceEffectFilter(const QString &name, QString *error)
{
    // Fixed filter graphs only: a project file never supplies FFmpeg syntax.
    if (name.isEmpty() || name == "none") return {};
    if (name == "network") // lower, slightly metallic and doubled, still intelligible
        return "aresample=48000,asetrate=45120,aresample=48000,atempo=1.0638,highpass=f=170,lowpass=f=6500,"
               "aecho=0.85:0.55:11|23:0.32|0.16,acrusher=bits=12:mode=log:aa=1:mix=0.12,"
               "vibrato=f=48:d=0.025,equalizer=f=2400:t=q:w=1.2:g=3,volume=1.25";
    if (name == "radio")
        return "aresample=48000,highpass=f=320,lowpass=f=3400,acompressor=threshold=0.1:ratio=4:attack=5:release=80,"
               "acrusher=bits=10:mode=log:aa=1:mix=0.1,volume=1.4";
    if (name == "helmet") // a light enclosed-visor resonance
        return "aresample=48000,highpass=f=110,equalizer=f=1100:t=q:w=1.4:g=3,aecho=0.9:0.4:6:0.18,volume=1.1";
    if (error) *error = "Unknown voice effect " + name;
    return {};
}

QString narratorSampleSentence(const QString &language)
{
    static const QMap<QString, QString> sentences{
        {"en-US", "Long ago, beyond the ash mountains, the clans gathered beneath one crown, and swore to stand together."},
        {"pt-BR", "Há muito tempo, além das montanhas de cinza, os clãs se reuniram sob uma só coroa e juraram ficar unidos."},
        {"es", "Hace mucho tiempo, más allá de las montañas de ceniza, los clanes se reunieron bajo una sola corona."},
        {"it", "Molto tempo fa, oltre le montagne di cenere, i clan si riunirono sotto un'unica corona."},
        {"de", "Vor langer Zeit, jenseits der Aschenberge, versammelten sich die Clans unter einer Krone und schworen, zusammenzustehen."},
        {"fr", "Il y a bien longtemps, au-delà des montagnes de cendre, les clans se réunirent sous une seule couronne et jurèrent de rester unis."},
        {"ru", "Давным-давно, за пепельными горами, кланы собрались под одной короной и поклялись стоять вместе."}};
    return sentences.value(language);
}

void resolveSample(QJsonObject &voice, const QString &document)
{
    if (voice.contains("sample")) voice["sample"] = resolve(document, voice["sample"].toString());
}

QVariantList narratorChoices(const QString &language)
{
    QVariantList choices;
    for (const auto &voice : catalog())
        if (voice.language == language)
            choices.append(QVariantMap{{"provider", voice.provider}, {"voice", voice.id}, {"label", voice.label}});
    return choices;
}

QJsonObject narratorSettings(const QJsonObject &tracks, const QString &language)
{
    auto settings = tracks["narrators"].toObject()[language].toObject();
    settings["language"] = language;
    if (settings["provider"].toString().isEmpty())
        settings["provider"] = tracks["speechProvider"].toString("espeak-ng");
    if (settings["voice"].toString().isEmpty()) settings["voice"] = languages.value(language);
    if (!settings.contains("speed")) settings["speed"] = 100;
    return settings;
}

QJsonObject speakerSettings(const QJsonObject &doc, const QString &language, const QString &character)
{
    auto voice = narratorSettings(doc["tracks"].toObject(), language);
    if (character.isEmpty()) return voice;
    for (const auto &item : doc["characters"].toArray()) {
        const auto person = item.toObject();
        if (person["id"].toString() != character) continue;
        const auto override = person["voices"].toObject()[language].toObject();
        // A cloned voice needs a sample: the character's own (with its transcript), else the
        // narrator's; with neither the character keeps the narrator voice.
        const bool ownSample = override.contains("sample") && override.contains("sampleText");
        if (override["provider"].toString() == "qwen3-tts-1.7b-base" && !ownSample && !voice.contains("sample"))
            return voice;
        if (ownSample) {
            voice["sample"] = override["sample"];
            voice["sampleText"] = override["sampleText"];
        }
        for (const auto *key : {"provider", "voice", "speed", "effect", "direction"})
            if (override.contains(key)) voice[key] = override[key];
        return voice;
    }
    return {};
}

namespace {
const QRegularExpression &pauseMark()
{
    static const QRegularExpression mark("\\[\\s*pause\\s+([0-9]*\\.?[0-9]+)\\s*s?\\s*\\]",
                                         QRegularExpression::CaseInsensitiveOption);
    return mark;
}
}

QList<SpeechPart> speechParts(const QString &text, QString *error)
{
    // Each part is spoken words followed by a silence. A part with no words
    // is a pure silence, so a pause before the first words delays them.
    QList<SpeechPart> parts;
    auto words = [&](const QString &segment) {
        if (!segment.trimmed().isEmpty()) parts.append(SpeechPart{segment.trimmed(), 0});
    };
    qsizetype from = 0;
    for (auto it = pauseMark().globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        const double seconds = m.captured(1).toDouble();
        if (seconds > 10) {
            if (error) *error = "Keep each pause at 10 seconds or less";
            return {};
        }
        words(text.mid(from, m.capturedStart() - from));
        if (parts.isEmpty()) parts.append(SpeechPart{});
        parts.last().pauseAfter += seconds;
        from = m.capturedEnd();
    }
    words(text.mid(from));
    if (parts.isEmpty()) parts.append(SpeechPart{});
    return parts;
}

QString withoutPauseMarks(const QString &text)
{
    return QString(text).replace(pauseMark(), " ").simplified();
}

QString synthesize(const QJsonObject &settings, const QString &text, const QString &file,
                   const Execution &exec, const Providers &providers)
{
    QString error;
    const auto parts = speechParts(text, &error);
    if (!error.isEmpty()) return error;
    auto voice = [&](const QString &words, const QString &output) {
        auto options = settings;
        options["text"] = words;
        return providers.execute(settings["provider"].toString(), Media::Text, Media::Speech, options, output, exec);
    };
    if (parts.size() == 1 && parts.first().pauseAfter == 0) return voice(parts.first().text, file);
    // Voice each phrase, then join them at 48 kHz with the authored silences.
    QStringList args{"-nostdin", "-v", "error"};
    QString graph;
    int inputs = 0;
    for (int i = 0; i < parts.size(); ++i) {
        if (!parts[i].text.isEmpty()) {
            const auto phrase = file + QString(".part%1.wav").arg(i);
            error = voice(parts[i].text, phrase);
            if (!error.isEmpty()) return error;
            args << "-i" << phrase;
            // Trim the engine's own lead-in and tail so the written pause is the real gap.
            graph += QString("[%1:a]aresample=48000,aformat=channel_layouts=mono,"
                             "silenceremove=start_periods=1:start_threshold=-45dB:start_silence=0.03,areverse,"
                             "silenceremove=start_periods=1:start_threshold=-45dB:start_silence=0.06,areverse[a%1];")
                         .arg(inputs);
            ++inputs;
        }
        if (parts[i].pauseAfter > 0) {
            args << "-f" << "lavfi" << "-t" << QString::number(parts[i].pauseAfter, 'f', 3)
                 << "-i" << "anullsrc=r=48000:cl=mono";
            graph += QString("[%1:a]anull[a%1];").arg(inputs);
            ++inputs;
        }
    }
    if (!inputs) return "Nothing to speak";
    for (int i = 0; i < inputs; ++i) graph += QString("[a%1]").arg(i);
    graph += QString("concat=n=%1:v=0:a=1[out]").arg(inputs);
    args << "-filter_complex" << graph << "-map" << "[out]" << file;
    return exec.run("ffmpeg", args);
}

void registerSpeech(Providers &providers)
{
    auto add = [&](const QString &id, const QString &title, const QString &tool, const QString &license) {
        providers.add({id, title, Media::Text, Media::Speech, {tool}, id.startsWith("qwen3-tts") ? "Apple Silicon (MLX)" : "CPU", license,
                       {{"languages", QJsonArray::fromStringList(languages.keys())}, {"speedDefault", 100},
                        {"speedMin", 70}, {"speedMax", 140}}},
                      [id](const QJsonObject &options, const QString &file, const Execution &exec) {
                          return speak(id, options, file, exec);
                      });
    };
    if (audioInstalled("qwen3-tts-1.7b-base"))
        add("qwen3-tts-1.7b-base", "Qwen3-TTS 1.7B Base Q8 (narrator sample)", audioPython("qwen3-tts-1.7b-base"),
            "Apache-2.0 model, external runtime");
    if (audioInstalled("qwen3-tts-1.7b"))
        add("qwen3-tts-1.7b", "Qwen3-TTS 1.7B CustomVoice Q8 (delivery directions)", audioPython("qwen3-tts-1.7b"),
            "Apache-2.0 model, external runtime");
    if (audioInstalled("qwen3-tts"))
        add("qwen3-tts", "Qwen3-TTS 0.6B CustomVoice Q4", audioPython("qwen3-tts"), "Apache-2.0 model, external runtime");
    if (kokoroInstalled()) add("kokoro-82m", "Kokoro 82M v1.0", python(), "Apache-2.0 model, external runtime");
    add("espeak-ng", "eSpeak NG", "espeak-ng", "GPL-3.0-or-later");
#ifdef Q_OS_MACOS
    add("macos-say", "macOS voices", "/usr/bin/say", "Apple system voices");
#endif
}
}
