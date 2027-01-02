#include "Project.h"
#include "../Core/AudioMix.h"
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QStringList>
#include <QUuid>

namespace Studio {
QString uid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

QJsonObject character()
{
    return {{"id", uid()}, {"name", "New character"}, {"description", ""}, {"role", ""},
            {"personality", ""}, {"image", ""}, {"mesh", ""}, {"variants", QJsonArray{}},
            {"voices", QJsonObject{}}, {"generation", QJsonObject{}}};
}

QJsonObject shot()
{
    return {{"id", uid()}, {"description", "New shot"}, {"characterIds", QJsonArray{}},
            {"locationId", ""}, {"source", ""}, {"motion", "Fit"}, {"seconds", 5}, {"trim", 0},
            {"camera", QJsonObject{{"azimuth", 25}, {"elevation", 12}}},
            {"prompt", ""}, {"negativePrompt", ""}, {"generation", QJsonObject{}},
            {"lines", QJsonObject{}}, {"takes", QJsonArray{}}, {"selected", ""}};
}

QJsonObject project(const QString &title)
{
    return {{"version", 1}, {"id", uid()}, {"title", title}, {"story", ""},
            {"settings", QJsonObject{{"width", 640}, {"height", 360}, {"fps", 24}}},
            {"assets", QJsonArray{}}, {"characters", QJsonArray{}}, {"locations", QJsonArray{}},
            {"episodes", QJsonArray{}}, {"scenes", QJsonArray{}}, {"shots", QJsonArray{shot()}},
            {"languages", QJsonArray{"en-US", "pt-BR"}}, {"tracks", QJsonObject{
                {"speech", true}, {"subtitles", true}, {"volume", 100}}},
            {"jobs", QJsonArray{}}, {"exports", QJsonArray{}}};
}

QJsonObject selectedTake(const QJsonObject &shot)
{
    for (const auto &v : shot["takes"].toArray())
        if (v.toObject()["id"] == shot["selected"]) return v.toObject();
    return {};
}

QString validate(const QJsonObject &doc)
{
    if (doc["version"].toInt() != 1 || doc["id"].toString().isEmpty())
        return "Unsupported Studio project or version";
    const auto settings = doc["settings"].toObject();
    const int w = settings["width"].toInt(), h = settings["height"].toInt(), fps = settings["fps"].toInt();
    if (w < 64 || h < 64 || w > 3840 || h > 3840 || w % 2 || h % 2 || fps < 1 || fps > 60)
        return "Use even dimensions from 64 to 3840 and 1–60 fps";
    if (settings.contains("crf") && (settings["crf"].toInt(-1) < 0 || settings["crf"].toInt() > 40))
        return "Use an encoding quality (CRF) from 0 to 40";
    if (settings.contains("preset") && !QStringList{"ultrafast","veryfast","fast","medium","slow","slower","veryslow"}
                                            .contains(settings["preset"].toString()))
        return "Unknown encoding preset";
    if (settings.contains("supersample") && (settings["supersample"].toInt() < 1 || settings["supersample"].toInt() > 2))
        return "Supersampling is 1 or 2";
    if (settings.contains("audioBitrate") && (settings["audioBitrate"].toInt() < 64 || settings["audioBitrate"].toInt() > 512))
        return "Use an audio bitrate from 64 to 512 kbps";
    if (doc.contains("audio")) {
        if (!doc["audio"].isObject()) return "Invalid audio tracks";
        if (const auto error = QtMesh::Audio::validateAudio(doc["audio"].toObject()); !error.isEmpty()) return error;
    }
    for (const auto key : {"characters", "shots", "languages", "jobs", "exports"})
        if (!doc[key].isArray()) return QString("Invalid project field %1").arg(key);
    if (doc["languages"].toArray().isEmpty() || !doc["tracks"].isObject()) return "Missing production tracks";
    QSet<QString> ids;
    auto unique = [&ids](const QJsonValue &value) {
        const auto id = value.toObject()["id"].toString();
        if (id.isEmpty() || ids.contains(id)) return false;
        ids.insert(id);
        return true;
    };
    for (const auto &c : doc["characters"].toArray())
        if (!unique(c)) return "Missing or duplicate character ID";
    for (const auto &value : doc["shots"].toArray()) {
        auto s = value.toObject();
        if (!unique(value) || !s["takes"].isArray() || !s["lines"].isObject()) return "Invalid shot";
        if (s["seconds"].toInt() < 1 || s["seconds"].toInt() > 60 ||
            s["trim"].toInt() < 0 || s["trim"].toInt() > 86400) return "Invalid shot duration or trim";
        for (const auto &t : s["takes"].toArray())
            if (!unique(t) || t.toObject()["file"].toString().isEmpty()) return "Invalid take";
        if (!s["selected"].toString().isEmpty() && selectedTake(s).isEmpty()) return "Unknown take";
        if (s.contains("enabled") && !s["enabled"].isBool()) return "Shot enabled must be a boolean";
    }
    return {};
}

QString read(const QString &path, QJsonObject &document)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return file.errorString();
    if (file.size() > 32 * 1024 * 1024) return "Project exceeds 32 MiB";
    QJsonParseError error;
    auto doc = QJsonDocument::fromJson(file.readAll(), &error).object();
    if (error.error) return error.errorString();
    auto failure = validate(doc);
    if (failure.isEmpty()) document = doc;
    return failure;
}

QString save(const QString &path, const QJsonObject &document)
{
    auto failure = validate(document);
    if (!failure.isEmpty()) return failure;
    auto bytes = QJsonDocument(document).toJson();
    if (bytes.size() > 32 * 1024 * 1024) return "Project exceeds 32 MiB";
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return file.errorString();
    return {};
}
}
