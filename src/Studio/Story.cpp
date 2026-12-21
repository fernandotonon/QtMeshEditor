#include "Story.h"
#include "Speech.h"
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>

namespace Studio {
QString parseStory(const QByteArray &response, const StoryRequest &request, QJsonArray &draft)
{
    auto json = response.trimmed();
    if (json.startsWith("```") && json.endsWith("```")) {
        const auto newline = json.indexOf('\n');
        if (newline > 0) json = json.mid(newline + 1, json.size() - newline - 4);
    }
    const auto rows = QJsonDocument::fromJson(json).object()["shots"].toArray();
    if (rows.size() != request.count || rows.isEmpty()) return "Expected a JSON proposal with the requested shot count";
    QJsonArray result;
    for (const auto &row : rows) {
        const auto item = row.toObject();
        const auto text = item["narration"].toString().trimmed();
        if (!item["narration"].isString() || text.size() > 500 || text.contains(QChar::Null))
            return "Invalid narration in the proposed script";
        QJsonObject clean{{"narration", text}};
        if (request.target.isEmpty()) {
            const auto description = item["description"].toString().trimmed();
            const auto prompt = item["prompt"].toString().trimmed();
            const int seconds = item["seconds"].toInt();
            if (description.isEmpty() || description.size() > 500 || prompt.isEmpty() || prompt.size() > 1500
                || seconds < 1 || seconds > 6) return "Expected a description, visual prompt and 1–6 seconds per shot";
            clean["description"] = description;
            clean["prompt"] = prompt;
            clean["seconds"] = seconds;
        } else {
            const auto subtitle = item["subtitle"].toString().trimmed();
            if (!item["subtitle"].isString() || subtitle.size() > 500 || item["number"].toInt() != result.size() + 1)
                return "Invalid translation or shot order";
            clean["subtitle"] = subtitle;
            if (item.contains("dialogue")) {
                if (!item["dialogue"].isString() || item["dialogue"].toString().size() > 500)
                    return "Invalid dialogue translation";
                clean["dialogue"] = item["dialogue"].toString().trimmed();
            }
        }
        result.append(clean);
    }
    draft = result;
    return {};
}

QJsonObject withDraft(QJsonObject doc, const StoryRequest &request, const QJsonArray &draft)
{
    auto shots = doc["shots"].toArray();
    const auto translate = !request.target.isEmpty();
    const auto language = translate ? request.target : request.language;
    if (translate && draft.size() != shots.size()) return doc;
    for (int i = 0; i < draft.size(); ++i) {
        const auto entry = draft.at(i).toObject();
        auto item = translate ? shots.at(i).toObject() : shot();
        if (!translate)
            for (const auto key : {"description", "seconds", "prompt"}) item[key] = entry[key];
        auto lines = item["lines"].toObject();
        auto line = lines[language].toObject();
        line["narration"] = entry["narration"];
        line["subtitle"] = translate ? entry["subtitle"] : entry["narration"];
        if (translate && entry.contains("dialogue")) {
            const auto source = lines[request.language].toObject();
            line["dialogue"] = entry["dialogue"];
            if (source.contains("speaker")) line["speaker"] = source["speaker"];
        }
        lines[language] = line;
        item["lines"] = lines;
        if (translate) shots[i] = item;
        else shots.append(item);
    }
    auto languages = doc["languages"].toArray();
    if (!languages.contains(language)) languages.append(language);
    doc["languages"] = languages;
    doc["shots"] = shots;
    return doc;
}

QString draftStory(const QString &host, const QString &model, const QJsonObject &doc,
                   const StoryRequest &request, const QtMesh::Execution &exec, QJsonArray &draft)
{
    if (host.isEmpty() || !QFileInfo(model).isFile() || QFileInfo(model).suffix().toLower() != "gguf")
        return "Choose a local GGUF language model";
    if (request.count < 1 || request.count > 12 || !speechLanguages().contains(request.language))
        return "Use 1–12 shots and a supported language";
    QString system;
    QJsonObject input;
    if (request.target.isEmpty()) {
        if (doc["story"].toString().trimmed().isEmpty()) return "Write a story or campaign brief first";
        input["story"] = doc["story"];
        QJsonArray cast;
        for (const auto &c : doc["characters"].toArray()) {
            const auto person = c.toObject();
            cast.append(QJsonObject{{"name", person["name"]}, {"description", person["description"]}});
        }
        input["cast"] = cast;
        system = QString("Write exactly %1 cinematic shots using the supplied brief and cast. "
            "Write descriptions and narration in %2. Use 1 to 6 whole seconds per shot and at most two "
            "spoken words per second. Each visual prompt in English specifies one action and a camera move. "
            "Only return JSON of the form {\"shots\":[{\"description\":\"...\",\"prompt\":\"...\","
            "\"narration\":\"...\",\"seconds\":5}]}").arg(request.count).arg(request.language);
    } else {
        if (!speechLanguages().contains(request.target) || request.language == request.target)
            return "Choose a different translation language";
        QJsonArray lines;
        for (const auto &s : doc["shots"].toArray()) {
            const auto line = s.toObject()["lines"].toObject()[request.language].toObject();
            lines.append(QJsonObject{{"number", lines.size()+1}, {"narration", line["narration"].toString()},
                                     {"subtitle", line["subtitle"].toString()}, {"dialogue", line["dialogue"].toString()}});
        }
        input["shots"] = lines;
        system = QString("Translate the narration, dialogue and subtitle fields from %1 into %2. Preserve empty strings, "
            "names and shot numbers. Only return JSON of the form {\"shots\":[{\"number\":1,"
            "\"narration\":\"...\",\"dialogue\":\"...\",\"subtitle\":\"...\"}]}").arg(request.language, request.target);
    }
    const auto message = QJsonDocument(input).toJson(QJsonDocument::Compact);
    if (message.size() > 12000) return "Shorten the brief or cast biographies for this local request";
    const QJsonObject settings{{"contextSize", 8192}, {"maxTokens", 3072}, {"temperature", 0.35}};
    const auto payload = QJsonDocument(QJsonObject{{"system", system}, {"user", QString::fromUtf8(message)},
                                                  {"settings", settings}}).toJson();
    QProcess worker;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("QTMESH_NO_TELEMETRY", "1");
    worker.setProcessEnvironment(env);
    exec.progress("Writing with " + QFileInfo(model).fileName());
    worker.start(host, {"canvas-plan", model});
    if (!worker.waitForStarted(5000)) return worker.errorString();
    worker.write(payload);
    worker.closeWriteChannel();
    QElapsedTimer timer;
    timer.start();
    while (!worker.waitForFinished(100) && worker.state() != QProcess::NotRunning) {
        if (exec.cancelled() || timer.elapsed() > 600000) {
            worker.kill();
            worker.waitForFinished();
            return exec.cancelled() ? "Cancelled" : "Local writer timed out";
        }
    }
    if (worker.exitStatus() != QProcess::NormalExit || worker.exitCode() != 0)
        return "Local model failed. " + QString::fromUtf8(worker.readAllStandardError()).right(480);
    return parseStory(worker.readAllStandardOutput(), request, draft);
}
}
