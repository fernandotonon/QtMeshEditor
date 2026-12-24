#include "Speech.h"
#include <algorithm>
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
const QMap<QString, QString> languages{{"en-US", "en-us"}, {"pt-BR", "pt-br"}, {"it", "it"}, {"es", "es"}};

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
    if (id == "qwen3-tts")
        return QFileInfo(root + "/model/model.safetensors").size() == 1006772520
            && QFileInfo(root + "/model/speech_tokenizer/model.safetensors").size() == 682293092;
#endif
    return false;
}

namespace {
QList<Voice> installedVoices()
{
    QList<Voice> result;
    if (audioInstalled("qwen3-tts")) {
        for (const auto &language : languages.keys())
            for (const QString &name : QStringList{"Ryan", "Aiden", "Vivian", "Serena", "Uncle_Fu",
                                                  "Eric", "Dylan", "Ono_Anna", "Sohee"})
                result.append({"qwen3-tts", language, name, "Qwen3 · " + name, name});
    }
    if (kokoroInstalled()) {
        const QMap<QString, QStringList> presets{
            {"en-US", {"af_heart", "af_bella", "af_nicole", "am_fenrir", "am_michael", "am_onyx",
                       "bf_emma", "bm_george", "bm_fable"}},
            {"pt-BR", {"pf_dora", "pm_alex", "pm_santa"}},
            {"it", {"if_sara", "im_nicola"}}, {"es", {"ef_dora", "em_alex", "em_santa"}}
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
    const int current = int(kokoroInstalled()) + 2 * int(audioInstalled("qwen3-tts"));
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
    if (provider == "qwen3-tts") {
        const auto raw = speed == 100 ? output : output + ".raw.wav";
        const auto error = exec.run(audioPython(provider), {"-I", audioDirectory(provider) + "/studio_audio.py",
                                    "speak", language, entry->argument, script.fileName(), raw});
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
        for (const auto *key : {"provider", "voice", "speed"})
            if (override.contains(key)) voice[key] = override[key];
        return voice;
    }
    return {};
}

QString synthesize(const QJsonObject &settings, const QString &text, const QString &file,
                   const Execution &exec, const Providers &providers)
{
    auto options = settings;
    options["text"] = text;
    return providers.execute(settings["provider"].toString(), Media::Text, Media::Speech, options, file, exec);
}

void registerSpeech(Providers &providers)
{
    auto add = [&](const QString &id, const QString &title, const QString &tool, const QString &license) {
        providers.add({id, title, Media::Text, Media::Speech, {tool}, id == "qwen3-tts" ? "Apple Silicon (MLX)" : "CPU", license,
                       {{"languages", QJsonArray::fromStringList(languages.keys())}, {"speedDefault", 100},
                        {"speedMin", 70}, {"speedMax", 140}}},
                      [id](const QJsonObject &options, const QString &file, const Execution &exec) {
                          return speak(id, options, file, exec);
                      });
    };
    if (audioInstalled("qwen3-tts"))
        add("qwen3-tts", "Qwen3-TTS 0.6B CustomVoice Q4", audioPython("qwen3-tts"), "Apache-2.0 model, external runtime");
    if (kokoroInstalled()) add("kokoro-82m", "Kokoro 82M v1.0", python(), "Apache-2.0 model, external runtime");
    add("espeak-ng", "eSpeak NG", "espeak-ng", "GPL-3.0-or-later");
#ifdef Q_OS_MACOS
    add("macos-say", "macOS voices", "/usr/bin/say", "Apple system voices");
#endif
}
}
