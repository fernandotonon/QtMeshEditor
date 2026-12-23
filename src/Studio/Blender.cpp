#include "Blender.h"
#include <QDir>
#include <QFile>
#include <QtEndian>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStorageInfo>
#include <QTemporaryDir>

namespace Studio {
using namespace QtMesh;

// Read only the metadata chunk. Large embedded buffers stay on disk.
QStringList gltfClips(const QString &path)
{
    const QFileInfo info(path);
    const auto suffix = info.suffix().toLower();
    if ((suffix != "glb" && suffix != "gltf") || !info.isFile()) return {};
    QFile source(path);
    if (!source.open(QIODevice::ReadOnly)) return {};
    auto length = source.size();
    if (suffix == "glb") {
        const auto header = source.read(20);
        if (header.size() != 20 || !header.startsWith("glTF") || !header.endsWith("JSON")
            || qFromLittleEndian<quint32>(header.constData() + 4) != 2) return {};
        length = qFromLittleEndian<quint32>(header.constData() + 12);
        if (length > source.size() - 20) return {};
    }
    if (length <= 0 || length > 4 * 1024 * 1024) return {};
    const auto animations = QJsonDocument::fromJson(source.read(length)).object()["animations"].toArray();
    QStringList names;
    for (const auto &clip : animations) {
        const auto name = clip.toObject()["name"].toString();
        if (!name.isEmpty()) names.append(name);
    }
    names.removeDuplicates();
    return names;
}

QString blenderExecutable()
{
    const auto overridePath = qEnvironmentVariable("QTMESH_BLENDER");
    QStringList candidates;
    if (!overridePath.isEmpty()) {
        candidates << overridePath;
    } else {
        candidates << executable("blender");
#ifdef Q_OS_MACOS
        candidates << "/Applications/Blender.app/Contents/MacOS/Blender"
                   << QDir::homePath() + "/Applications/Blender.app/Contents/MacOS/Blender";
#elif defined(Q_OS_WIN)
        const QDir root(qEnvironmentVariable("ProgramFiles") + "/Blender Foundation");
        for (const auto &name : root.entryList({"Blender *"}, QDir::Dirs, QDir::Name | QDir::Reversed))
            candidates << root.filePath(name + "/blender.exe");
#endif
    }
    for (const auto &candidate : candidates) {
        const QFileInfo file(candidate);
        if (file.isAbsolute() && file.isFile() && file.isExecutable()) return file.absoluteFilePath();
    }
    return {};
}

void registerBlender(Providers &providers, const Operation &normalize)
{
    providers.add({"blender.cycles", "Blender Cycles", Media::Model, Media::Clip,
        {"blender", "ffmpeg"}, "Local CPU or supported GPU", "External Blender",
        {{"sources", QJsonArray{"blend", "glb", "gltf", "obj"}}, {"samples", QJsonArray{4, 8, 16, 32, 64}},
         {"camera", QJsonArray{"still", "orbit", "push", "pull", "arc"}},
         {"lighting", QJsonArray{"studio", "fire", "moon"}}}},
        [normalize](const QJsonObject &options, const QString &output, const Execution &exec) -> QString {
            const auto binary = blenderExecutable();
            if (binary.isEmpty()) return "Blender unavailable. Install Blender or set QTMESH_BLENDER.";
            const QFileInfo source(options["source"].toString());
            if (!source.isFile() || !QStringList{"blend", "glb", "gltf", "obj"}.contains(source.suffix().toLower()))
                return "Choose a local .blend scene, glTF, GLB or OBJ model";
            const auto settings = options["settings"].toObject();
            const auto params = options["generation"].toObject()["blender"].toObject();
            const auto samples = params["samples"].toInt(8);
            const auto count = qint64(options["seconds"].toInt()) * settings["fps"].toInt();
            const qint64 area = qint64(settings["width"].toInt()) * settings["height"].toInt();
            if (!QList<int>{4,8,16,32,64}.contains(samples) || count < 1 || count > 3600 || area <= 0)
                return "Invalid Blender render settings";
            const QStorageInfo storage(QFileInfo(output).absolutePath());
            if (storage.isReady() && storage.bytesAvailable() >= 0 &&
                storage.bytesAvailable() < area * count * 3 + 512LL * 1024 * 1024)
                return "Insufficient space for the Blender frames. Use a shorter or smaller shot.";
            const auto frames = output + ".frames";
            if (!QDir().mkpath(frames)) return "Cannot create Blender frame folder";
            // Never run a script or an executable selected by a project.
            QTemporaryDir temp;
            if (!temp.isValid()) return temp.errorString();
            const auto script = temp.filePath("render.py");
            if (!QFile::copy(":/studio/blender_worker.py", script)) return "Cannot prepare Blender worker";
            const QJsonObject job{{"source", source.absoluteFilePath()}, {"settings", settings},
                {"output", QDir(frames).absolutePath()}, {"frames", count}, {"camera", options["camera"].toObject()}, {"params", params}};
            QFile config(frames + "/render.json");
            const auto bytes = QJsonDocument(job).toJson();
            if (!config.open(QIODevice::WriteOnly | QIODevice::NewOnly) || config.write(bytes) != bytes.size()
                || !config.flush()) return config.errorString();
            config.close();
            // Keep the frame manifest for provenance, but run from the private
            // job directory so the worker never opens an argument-supplied path.
            QFile input(temp.filePath("render.json"));
            if (!input.open(QIODevice::WriteOnly | QIODevice::NewOnly) || input.write(bytes) != bytes.size()
                || !input.flush()) return input.errorString();
            input.close();
            exec.progress("Loading Blender scene…");
            const auto error = exec.run(binary, {"--background", "--factory-startup", "--disable-autoexec",
                "--python-exit-code", "1", "--python", script});
            if (!error.isEmpty()) return error;
            for (int i = 0; i < count; ++i)
                if (QFileInfo(frames + QString("/render-%1.png").arg(i, 4, 10, QChar('0'))).size() <= 0)
                    return "Incomplete Blender frame sequence";
            exec.progress("Encoding Blender take…");
            auto converted = options;
            converted["source"] = frames + "/render-%04d.png";
            converted["sequence"] = true;
            converted["video"] = true;
            converted["trim"] = 0;
            converted["motion"] = "Fit";
            return normalize(converted, output, exec);
        });
}
}
