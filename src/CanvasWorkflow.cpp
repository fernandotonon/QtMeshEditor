#include "CanvasWorkflow.h"
#include "Cinematic.h"
#include "ImageTo3D/MeshySettings.h"
#include "ImageTo3D/RodinSettings.h"
#include "AIMotion/QtMeshT2M.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QJsonDocument>
#include <QMetaEnum>
#include <QPromise>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <cmath>
#include <optional>
#ifdef Q_OS_UNIX
#include <signal.h>
#include <unistd.h>
#endif

namespace {
void stopWorker(QProcess *job) {
#ifdef Q_OS_UNIX
    const auto pid = static_cast<pid_t>(job->processId());
    if (pid > 0 && getpgid(pid) == pid)
        ::kill(-pid, SIGKILL);
#endif
    job->kill();
}
using Type = CanvasWorkflow::ArtifactType;
QString typeName(Type type) {
    return QString::fromLatin1(QMetaEnum::fromType<Type>().valueToKey(static_cast<int>(type)));
}
struct Operation {
    QString name, category;
    std::optional<Type> input;
    Type output;
    QString command;
    QVariantMap parameters;
    QStringList flags{};
    QString suffix = "glb";
    std::optional<Type> secondary{};
};
const QStringList generators{"auto", "trellis2", "triposr", "triposg", "pixal3d", "triposplat", "rodin"};
const QVariantMap fileParameter{{"value", QVariantMap{{"type", "file"}, {"required", true}}}};
const QList<Operation> registry = {
    {"Import scene", "Source", {}, Type::Scene, "scene-import", fileParameter, {}, "qmscene"},
    {"Assign clip", "Animation", Type::Scene, Type::Scene, "scene-clip",
     {{"value", QVariantMap{{"type", "text"}, {"default", "smith:Strike"}}}}, {}, "qmscene"},
    {"Render conditioning", "Generation", Type::Scene, Type::Video, "render-scene",
     {{"value", QVariantMap{{"type", "text"}, {"default", ""}}}}, {}, "mp4"},
    {"Depth frame", "Generation", Type::Video, Type::Image, "pass-depth",
     {{"value", QVariantMap{{"type","text"},{"default","0"}}}}, {}, "png"},
    {"Normal frame", "Generation", Type::Video, Type::Image, "pass-normal",
     {{"value", QVariantMap{{"type","text"},{"default","0"}}}}, {}, "png"},
    {"Instance mask", "Generation", Type::Video, Type::Image, "pass-mask",
     {{"value", QVariantMap{{"type","text"},{"default","0"}}}}, {}, "png"},
    {"Pose and camera", "Generation", Type::Video, Type::File, "pass-pose",
     {{"value", QVariantMap{{"type","text"},{"default","0"}}}}, {}, "json"},
    {"RGB frame", "Generation", Type::Video, Type::Image, "pass-frame",
     {{"value", QVariantMap{{"type","text"},{"default","0"}}}}, {}, "png"},
    {"Render shot", "Generation", Type::Scene, Type::Video, "render-scene",
     {{"value", QVariantMap{{"type", "text"}, {"default", ""}}}}, {}, "mp4"},
    {"Import image", "Source", {}, Type::Image, {}, fileParameter},
    {"Generate mesh",
     "Generation",
     Type::Image,
     Type::Mesh,
     "generate3d",
     {{"value", QVariantMap{{"type", "enum"}, {"choices", generators}, {"default", "auto"}}}}},
    {"Import mesh", "Source", {}, Type::Mesh, "convert", fileParameter},
    {"Optimize",
     "Processing",
     Type::Mesh,
     Type::Mesh,
     "optimize",
     {{"value", QVariantMap{{"type", "number"}, {"minimum", 0.0}, {"maximum", 1.0}, {"default", 0.5}}}}},
    {"Repair mesh", "Processing", Type::Mesh, Type::Mesh, "fix", {}, {"--all"}},
    {"Fix normals",
     "Processing",
     Type::Mesh,
     Type::Mesh,
     "modeling",
     {},
     {"--op", "weighted_normals", "--submesh", "all"}},
    {"Unwrap UV", "Processing", Type::Mesh, Type::Mesh, "uv", {}, {"--unwrap"}},
    {"Retopology", "Processing", Type::Mesh, Type::Mesh, "retopo", {}},
    {"Segment mesh", "Processing", Type::Mesh, Type::Mesh, "segment", {}, {"--split-parts"}},
    {"Rig and skin", "Rigging", Type::Mesh, Type::Mesh, "rig", {}, {"--skin"}},
    {"Compute skin weights", "Rigging", Type::Mesh, Type::Mesh, "skin", {}, {"--algo", "geodesic-voxel"}},
    {"Skin weight report", "Quality", Type::Mesh, Type::File, "skin", {}, {"--evaluate", "--json"}, "json"},
    {"Generate motion",
     "Animation",
     Type::Mesh,
     Type::Mesh,
     "anim",
     {{"value", QVariantMap{{"type", "text"}, {"default", "walk forward"}}}}},
    {"QtMesh text-to-motion",
     "Animation",
     Type::Mesh,
     Type::Mesh,
     "anim",
     {{"value", QVariantMap{{"type", "text"}, {"default", "walk forward"}}}},
     {"--backend", "qtmesh_t2m"}},
    {"Normal from height", "Materials", Type::Image, Type::Image, "normal-from-height", {}, {}, "png"},
    {"Bake vertex colors", "Materials", Type::Mesh, Type::Image, "bake-vertex-colors", {}, {}, "png"},
    {"Quality report", "Quality", Type::Mesh, Type::File, "validate", {}, {"--json"}, "json"},
    {"Mesh statistics", "Quality", Type::Mesh, Type::File, "info", {}, {"--json"}, "json"},
    {"Generate image",
     "Generation",
     {},
     Type::Image,
     "generate-image",
     {{"value", QVariantMap{{"type", "text"}, {"default", "A wooden chair"}}}},
     {},
     "png"},
    {"Edit image",
     "Generation",
     Type::Image,
     Type::Image,
     "generate-image",
     {{"value", QVariantMap{{"type", "text"}, {"default", "Change the color to green"}}}},
     {},
     "png"},
    {"SAM 3D body", "Generation", Type::Image, Type::Mesh, "body", {}, {}, "obj"},
    {"Synthesize PBR maps", "Materials", Type::Image, Type::Material, "canvas-pbr", {}, {}, "json"},
    {"Upscale texture", "Materials", Type::Image, Type::Image, "material", {}, {"--upscale", "2"}, "png"},
    {"Generate texture",
     "Materials",
     Type::Mesh,
     Type::Mesh,
     "material",
     {{"value", QVariantMap{{"type", "text"}, {"default", "weathered stone"}}}}},
    {"PBR material", "Materials", Type::Mesh, Type::Mesh, "material", {}, {"--preset", "Metallic-Roughness"}},
    {"Facial rig", "Rigging", Type::Mesh, Type::Mesh, "facerig", {}},
    {"In-between motion",
     "Animation",
     Type::Mesh,
     Type::Mesh,
     "anim",
     {},
     {"--in-between", "--gap-frames", "8"}},
    {"Bake animation", "Animation", Type::Mesh, Type::Mesh, "anim", {}, {"--bake-fps", "30"}},
    {"Grip motion",
     "Animation",
     Type::Mesh,
     Type::Mesh,
     "anim",
     {{"value", QVariantMap{{"type", "text"}, {"default", "hold a handle"}}}},
     {"--hands", "grip"}},
    {"Open-hand motion",
     "Animation",
     Type::Mesh,
     Type::Mesh,
     "anim",
     {{"value", QVariantMap{{"type", "text"}, {"default", "wave hello"}}}},
     {"--hands", "open"}},
    {"Pointing motion",
     "Animation",
     Type::Mesh,
     Type::Mesh,
     "anim",
     {{"value", QVariantMap{{"type", "text"}, {"default", "point forward"}}}},
     {"--hands", "point"}},
    {"Bake VAT",
     "Baking",
     Type::Mesh,
     Type::File,
     "vat",
     {{"value", QVariantMap{{"type", "text"}, {"default", "Idle"}}}},
     {"--json"},
     "json"},
    {"Bake bone textures",
     "Baking",
     Type::Mesh,
     Type::File,
     "vat",
     {},
     {"--mode", "bone-texture", "--basename", "baked", "--json"},
     "json"},
    {"Manual edit checkpoint", "Processing", Type::Mesh, Type::Mesh, "convert", fileParameter},
    {"Memory budget",
     "Quality",
     Type::Mesh,
     Type::File,
     "memory",
     {{"value", QVariantMap{{"type", "text"}, {"default", "64MB"}}}},
     {"--no-cloud", "--json"},
     "json"},
    {"Export PlayStation TMD", "Export", Type::Mesh, Type::File, "convert", {}, {}, "tmd"},
    {"Collect animations", "Animation", Type::Mesh, Type::Mesh, "anim", {}, {}, "glb", Type::Mesh},
    {"Compare statistics", "Quality", Type::File, Type::File, "compare", {}, {}, "json", Type::File},
    {"Compare meshes", "Quality", Type::Mesh, Type::File, "mesh-compare", {}, {"--json"}, "json", Type::Mesh},
    {"Import audio", "Source", {}, Type::File, {}, fileParameter},
    {"Lip sync", "Animation", Type::Mesh, Type::Mesh, "lipsync", {}, {}, "glb", Type::File},
    {"Export FBX", "Export", Type::Mesh, Type::File, "convert", {}, {}, "fbx"},
    {"Export OBJ", "Export", Type::Mesh, Type::File, "convert", {}, {}, "obj"},
    {"Export STL", "Export", Type::Mesh, Type::File, "convert", {}, {}, "stl"},
    {"Export Ogre mesh", "Export", Type::Mesh, Type::File, "convert", {}, {}, "mesh"},
    {"Export GLB", "Export", Type::Mesh, Type::File, "convert", {}}};

// Keep operation IDs stable for saved projects, cache keys and the planner.
// The first mode is the default. Operations outside this list go under More tools.
struct Card {
    QString section, title;
    QList<QPair<QString, QString>> modes;
};
const QList<Card> library = {
    {"Start", "Image", {{"Import image", "From file"}, {"Generate image", "Generate"}, {"Edit image", "Edit"}}},
    {"Start", "Import model", {{"Import mesh", {}}}},
    {"Start", "Generate model", {{"Generate mesh", {}}}},
    {"Mesh", "Repair mesh", {{"Repair mesh", {}}, {"Fix normals", "Fix normals"}}},
    {"Mesh", "Simplify mesh", {{"Optimize", {}}}},
    {"Mesh", "Retopology", {{"Retopology", {}}}},
    {"Mesh", "Segment mesh", {{"Segment mesh", {}}}},
    {"Mesh", "Unwrap UV", {{"Unwrap UV", {}}}},
    {"Materials & motion", "Generate texture", {{"Generate texture", {}}}},
    {"Materials & motion", "PBR material", {{"PBR material", {}}}},
    {"Materials & motion", "Rigging", {{"Rig and skin", "Rig and skin"},
                                      {"Compute skin weights", "Skin weights"}, {"Facial rig", "Facial rig"}}},
    {"Materials & motion", "Generate motion", {{"Generate motion", "Kimodo · Auto"},
                                             {"Grip motion", "Kimodo · Grip"},
                                             {"Open-hand motion", "Kimodo · Open hand"},
                                             {"Pointing motion", "Kimodo · Point"},
                                             {"QtMesh text-to-motion", "QtMesh"}}},
    {"Output", "Model report", {{"Quality report", "Quality"}, {"Mesh statistics", "Statistics"},
                                {"Skin weight report", "Skin weights"}, {"Memory budget", "Memory budget"}}},
    {"Output", "Export model", {{"Export GLB", "GLB"}, {"Export FBX", "FBX"}, {"Export OBJ", "OBJ"},
                                {"Export STL", "STL"}, {"Export Ogre mesh", "Ogre mesh"},
                                {"Export PlayStation TMD", "PlayStation TMD"}}},
    {"", "Bake textures", {{"Bake VAT", "Vertex animation"}, {"Bake bone textures", "Bone textures"}}},
};

const Card *cardFor(const QString &name) {
    for (const auto &card : library)
        for (const auto &mode : card.modes)
            if (mode.first == name)
                return &card;
    return nullptr;
}
bool available(const Operation &op) {
    if (op.name == "QtMesh text-to-motion")
        return AIMotion::QtMeshT2M::buildSupported();
#ifndef ENABLE_ONNX
    if (op.command == "canvas-pbr" || op.command == "body" || op.name == "Upscale texture")
        return false;
#endif
#ifndef ENABLE_STABLE_DIFFUSION
    if (op.command == "generate-image" || op.name == "Generate texture")
        return false;
#endif
    return true;
}
QString cacheKey(const Operation &op, const QJsonObject &n, const QString &first, const QString &second,
                 const QString &executable) {
    // External glTF buffers, textures and skeletons may change independently
    // of the scene JSON. Re-evaluate rather than reusing stale footage.
    if (op.output == Type::Scene || op.input == Type::Scene || op.command.startsWith("pass-")) return {};
    const QFileInfo binary(executable);
    QJsonArray identity{op.name,
                        n.value("value"),
                        first,
                        second,
                        QCoreApplication::applicationVersion(),
                        binary.lastModified().toMSecsSinceEpoch(),
                        binary.size()};
    const bool rodin = op.command == "generate3d" && n.value("value") == "rodin";
    if (op.name == "Import image" || rodin) {
        // Editing the source in place must invalidate its cached copy.
        QFile file(rodin ? first : n.value("value").toString());
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) return {};
        identity.append(QString::fromLatin1(hash.result().toHex()));
    }
    if (!n.value("clipName").toString().isEmpty())
        identity.append(n.value("clipName"));
    if ((op.command == "generate3d" && !rodin) || op.command == "generate-image" || op.command == "body" ||
        op.command == "anim" || op.command == "material") {
        identity.append(qEnvironmentVariable("QTMESH_CANVAS_MODEL_VERSION"));
        identity.append(42); // CLI default generation seed
        for (const auto &folder : QStringList{"ai_models", "models", "sd_models"}) {
            QDir root(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/" + folder);
            QStringList dirs{root.absolutePath()};
            for (const auto &entry : root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
                dirs.append(entry.absoluteFilePath());
            for (const auto &dir : dirs)
                for (const auto &file : QDir(dir).entryInfoList(
                         {"*.onnx", "*.data", "*.gguf", "*.safetensors"}, QDir::Files, QDir::Name)) {
                    identity.append(file.absoluteFilePath());
                    identity.append(file.size());
                    identity.append(file.lastModified().toMSecsSinceEpoch());
                }
        }
    }
    return QString::fromLatin1(
        QCryptographicHash::hash(QJsonDocument(identity).toJson(QJsonDocument::Compact),
                                 QCryptographicHash::Sha256)
            .toHex());
}
QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
int operation(QString name) {
    for (int i = 0; i < registry.size(); ++i)
        if (registry[i].name == name)
            return i;
    return -1;
}
void invalidate(QJsonArray &nodes, QString id) {
    QStringList pending{id};
    QSet<QString> visited;
    while (!pending.isEmpty()) {
        const QString current = pending.takeLast();
        if (visited.contains(current))
            continue;
        visited.insert(current);
        for (int i = 0; i < nodes.size(); ++i) {
            auto n = nodes[i].toObject();
            if (n.value("parent") == current || n.value("second") == current)
                pending.append(n.value("id").toString());
            if (n.value("id") == current) {
                if (n.contains("artifact") && QFileInfo(n.value("artifact").toString()).isFile()) {
                    auto revisions = n.value("revisions").toArray();
                    if (!revisions.contains(n.value("artifact")))
                        revisions.append(n.value("artifact"));
                    n["revisions"] = revisions;
                }
                n.remove("artifact");
                n.remove("thumbnail");
                n.remove("meshyTaskId");
                n.remove("rodinTaskId");
                n.remove("stage");
                n.remove("progress");
                n.remove("status");
                nodes[i] = n;
            }
        }
    }
}
} // namespace
CanvasWorkflow::CanvasWorkflow(QObject *parent, QString program, bool available, QString directory)
    : QObject(parent), executable(program.isEmpty() ? QCoreApplication::applicationFilePath() : program),
      generatorAvailable(available),
      artifactDirectory(directory.isEmpty()
                            ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
                                  "/canvas"
                            : directory) {}

CanvasWorkflow::~CanvasWorkflow() {
    if (process) {
        process->disconnect(this);
        stopWorker(process);
        process->waitForFinished();
    }
}

class CanvasEdit : public QUndoCommand {
    CanvasWorkflow &model;
    QJsonArray before, after;

  public:
    CanvasEdit(CanvasWorkflow &m, QJsonArray next) : model(m), before(m.graph), after(next) {}
    void undo() override {
        model.graph = before;
        emit model.changed();
    }
    void redo() override {
        model.graph = after;
        emit model.changed();
    }
};
void CanvasWorkflow::commit(QJsonArray next) {
    if (!running && next != graph)
        history.push(new CanvasEdit(*this, next));
}
QVariantList CanvasWorkflow::operations() const {
    QVariantList result;
    for (const auto &op : registry) {
        auto parameters = op.parameters;
        if (op.command == "generate3d" && MeshySettings::configured()) {
            auto param = parameters.value("value").toMap();
            param["choices"] = generators + QStringList{"meshy"};
            parameters["value"] = param;
        }
        result.append(QVariantMap{{"name", op.name},
                                  {"available", available(op)},
                                  {"input", op.input ? typeName(*op.input) : QString()},
                                  {"output", typeName(op.output)},
                                  {"secondary", op.secondary ? typeName(*op.secondary) : QString()},
                                  {"category", op.category},
                                  {"parameters", parameters}});
    }
    return result;
}
QVariantList CanvasWorkflow::cards() const {
    QVariantList result;
    for (const auto &card : library) {
        QVariantList modes;
        for (const auto &[name, label] : card.modes)
            modes.append(QVariantMap{{"name", name}, {"label", label}});
        result.append(QVariantMap{{"section", card.section}, {"title", card.title}, {"modes", modes}});
    }
    for (const auto &op : registry) {
        if (!cardFor(op.name))
            result.append(QVariantMap{{"section", QString()}, {"title", op.name},
                                      {"modes", QVariantList{QVariantMap{{"name", op.name}, {"label", QString()}}}}});
    }
    return result;
}
QString CanvasWorkflow::thumbnail(QString id) const {
    const int i = index(id);
    if (i < 0)
        return {};
    const auto node = graph.at(i).toObject();
    const auto cached = node.value("thumbnail").toString();
    if (!cached.isEmpty() && QFileInfo(QUrl(cached).toLocalFile()).isFile())
        return cached;
    if (node.value("op") == "Import image") {
        const QFileInfo input(node.value("value").toString());
        if (input.isFile())
            return QUrl::fromLocalFile(input.absoluteFilePath()).toString();
    }
    return {};
}

QVariantMap CanvasWorkflow::artifact(QString id) const {
    const int i = index(id);
    if (i < 0)
        return {};
    const auto n = graph.at(i).toObject();
    const auto path = n.value("artifact").toString();
    if (path.isEmpty())
        return {};
    const auto &op = registry[operation(n.value("op").toString())];
    return {{"type", typeName(op.output)},
            {"version", QFileInfo(path).dir().dirName()},
            {"path", path},
            {"thumbnail", n.value("thumbnail").toString()}};
}
QVariantList CanvasWorkflow::validate() const {
    QVariantList problems;
    for (const auto &entry : graph) {
        const auto node = entry.toObject();
        const auto &op = registry[operation(node.value("op").toString())];
        QString reason;
        if (op.input.has_value() && !node.contains("parent"))
            reason = tr("Connect a %1 input.").arg(typeName(*op.input));
        else if (op.secondary && !node.contains("second"))
            reason = tr("Connect the second input.");
        else if (!op.input && op.command != "generate-image" &&
                 !QFileInfo(node.value("value").toString()).isFile() &&
                 !QFileInfo(node.value("artifact").toString()).isFile())
            reason = tr("Choose an existing source file.");
        else if (op.command == "generate3d" && node.value("value").toString() == "meshy") {
            if (!MeshySettings::configured())
                reason = tr("Configure Meshy in AI Model Settings.");
        } else if ((op.command == "generate3d" && !generatorAvailable && node.value("value") != "rodin")
                   || !available(op))
            reason = tr("Backend unavailable in this build.");
        else if (op.command == "generate3d" && !node.value("value").toString().isEmpty() &&
                 !generators.contains(node.value("value").toString()))
            reason = tr("Unknown generator backend.");
        else if (op.command.startsWith("pass-")) {
            bool ok=false;
            const int frame=node["value"].toString().toInt(&ok);
            const int parent=index(node["parent"].toString());
            if (!ok || frame<0 || frame>=10000) reason=tr("Enter a zero-based frame number.");
            else if (op.command!="pass-frame" && (parent<0 || graph[parent].toObject()["op"]!="Render conditioning"))
                reason=tr("Connect Render conditioning to produce this pass.");
        }
        else if (op.name == "Bake VAT" &&
                 (node.value("value").toString().isEmpty() || node.value("value").toString().contains('/') ||
                  node.value("value").toString().contains('\\') ||
                  node.value("value").toString().contains("..")))
            reason = tr("Choose a clip name without path components.");
        else if (op.command == "optimize") {
            bool valid = false;
            const double reduction = node.value("value").toString().toDouble(&valid);
            if (!valid || !(reduction >= 0 && reduction <= 1))
                reason = tr("Reduction must be between 0 and 1.");
        }
        if (!reason.isEmpty())
            problems.append(QVariantMap{{"id", node.value("id").toString()}, {"message", reason}});
    }
    return problems;
}
int CanvasWorkflow::index(QString id) const {
    for (int i = 0; i < graph.size(); ++i)
        if (graph[i].toObject()["id"] == id)
            return i;
    return -1;
}
QString CanvasWorkflow::add(QString op, double x, double y, QString source) {
    const int key = operation(op);
    if (running || key < 0)
        return {};
    const auto &definition = registry[key];
    auto id = uuid();
    QJsonObject node{
        {"id", id},
        {"op", op},
        {"x", x},
        {"y", y},
        {"value", definition.parameters.value("value").toMap().value("default").toString()}};
    if (!source.isEmpty()) {
        const int i = index(source);
        if (i < 0)
            return {};
        const auto type = registry[operation(graph[i].toObject()["op"].toString())].output;
        const bool secondary = definition.input != type;
        if (secondary && definition.secondary != type)
            return {};
        node[secondary ? "second" : "parent"] = source;
        node[secondary ? "secondEdge" : "edge"] = uuid();
    }
    auto next = graph;
    next.append(node);
    commit(next);
    return id;
}
bool CanvasWorkflow::changeMode(QString id, QString op) {
    const int i = index(id), key = operation(op);
    if (running || i < 0 || key < 0)
        return false;
    auto node = graph[i].toObject();
    const auto &before = registry[operation(node["op"].toString())];
    const auto &after = registry[key];
    const auto *card = cardFor(op);
    if (!card || card != cardFor(before.name) || before.output != after.output ||
        before.secondary != after.secondary || !available(after))
        return false;
    if (before.name == op)
        return true;
    if (before.input != after.input) {
        node.remove("parent");
        node.remove("edge");
    }
    // Carry a custom prompt across presets, never a file path or a different setting.
    const auto previous = before.parameters.value("value").toMap();
    const auto parameter = after.parameters.value("value").toMap();
    if (previous.value("type") != "text" || parameter.value("type") != "text" ||
        node["value"].toString() == previous.value("default").toString())
        node["value"] = parameter.value("default").toString();
    node.remove("clipName");
    node["op"] = op;
    auto next = graph;
    next[i] = node;
    invalidate(next, id);
    commit(next);
    return true;
}
bool CanvasWorkflow::link(QString source, QString target, bool secondary) {
    int a = index(source), b = index(target);
    if (running || a < 0 || b < 0)
        return false;
    auto n = graph[b].toObject();
    const auto &op = registry[operation(n.value("op").toString())];
    if (registry[operation(graph[a].toObject()["op"].toString())].output !=
        (secondary ? op.secondary : op.input))
        return false;
    QSet<QString> seen;
    QStringList stack{source};
    while (!stack.isEmpty()) {
        const auto id = stack.takeLast();
        if (id == target)
            return false;
        if (id.isEmpty() || seen.contains(id))
            continue;
        seen.insert(id);
        const auto node = graph[index(id)].toObject();
        stack << node.value("parent").toString() << node.value("second").toString();
    }
    auto next = graph;
    n[secondary ? "second" : "parent"] = source;
    n[secondary ? "secondEdge" : "edge"] = uuid();
    next[b] = n;
    invalidate(next, target);
    commit(next);
    return true;
}
bool CanvasWorkflow::unlink(QString target, bool secondary) {
    const int i = index(target);
    if (running || i < 0)
        return false;
    auto node = graph[i].toObject();
    const auto parentKey = secondary ? "second" : "parent";
    if (!node.contains(parentKey))
        return false;
    node.remove(parentKey);
    node.remove(secondary ? "secondEdge" : "edge");
    auto next = graph;
    next[i] = node;
    invalidate(next, target);
    commit(next);
    return true;
}
void CanvasWorkflow::edit(QString id, QString value) {
    int i = index(id);
    if (i < 0 || running)
        return;
    auto next = graph;
    auto n = next[i].toObject();
    if (n.value("value") == value)
        return;
    n["value"] = value;
    next[i] = n;
    invalidate(next, id);
    commit(next);
}
void CanvasWorkflow::move(QString id, double x, double y) {
    int i = index(id);
    if (i < 0)
        return;
    auto next = graph;
    auto n = next[i].toObject();
    n["x"] = x;
    n["y"] = y;
    next[i] = n;
    commit(next);
}
void CanvasWorkflow::translate(QStringList ids, double dx, double dy) {
    auto next = graph;
    for (int i = 0; i < next.size(); ++i) {
        auto n = next[i].toObject();
        if (!ids.contains(n.value("id").toString()))
            continue;
        n["x"] = n.value("x").toDouble() + dx;
        n["y"] = n.value("y").toDouble() + dy;
        next[i] = n;
    }
    commit(next);
}
void CanvasWorkflow::autoLayout(double columnSpacing, double rowSpacing) {
    if (running || !std::isfinite(columnSpacing) || !std::isfinite(rowSpacing) ||
        columnSpacing <= 0 || rowSpacing <= 0)
        return;

    QHash<QString, QList<QString>> children;
    QHash<QString, int> incoming, depth;
    QStringList ready;
    for (const auto &entry : graph) {
        const auto node = entry.toObject();
        const auto id = node["id"].toString();
        for (const auto *port : {"parent", "second"}) {
            const auto parent = node[port].toString();
            if (!parent.isEmpty()) {
                children[parent].append(id);
                ++incoming[id];
            }
        }
        if (!incoming.contains(id))
            ready.append(id);
    }
    for (qsizetype i = 0; i < ready.size(); ++i) {
        const QString id = ready[i];
        for (const auto &child : children.value(id)) {
            depth[child] = qMax(depth.value(child), depth.value(id) + 1);
            if (--incoming[child] == 0)
                ready.append(child);
        }
    }

    QHash<int, int> rows;
    QJsonArray next;
    for (const auto &entry : graph) {
        auto node = entry.toObject();
        const int column = depth.value(node["id"].toString());
        node["x"] = column * columnSpacing;
        node["y"] = rows[column]++ * rowSpacing;
        next.append(node);
    }
    commit(next);
}
void CanvasWorkflow::group(QStringList ids, bool together) {
    if (running || ids.isEmpty())
        return;
    auto next = graph;
    const auto groupId = uuid();
    for (const auto &id : ids) {
        const int i = index(id);
        if (i < 0)
            continue;
        auto n = next[i].toObject();
        if (together)
            n["group"] = groupId;
        else
            n.remove("group");
        next[i] = n;
    }
    commit(next);
}
void CanvasWorkflow::remove(QString id) {
    int i = index(id);
    if (i < 0)
        return;
    auto next = graph;
    invalidate(next, id);
    next.removeAt(i);
    for (int j = 0; j < next.size(); ++j) {
        auto n = next[j].toObject();
        if (n.value("second") == id) {
            n.remove("second");
            n.remove("secondEdge");
            next[j] = n;
        }
        if (n.value("parent") == id) {
            n.remove("parent");
            n.remove("edge");
            next[j] = n;
        }
    }
    commit(next);
}
QString CanvasWorkflow::applyPlan(const QByteArray &json, bool approve) {
    if (running)
        return tr("A workflow is running.");
    const auto edits = QJsonDocument::fromJson(json).object().value("edits").toArray();
    if (edits.isEmpty() || edits.size() > 128)
        return tr("Expected 1–128 edits.");
    CanvasWorkflow draft(nullptr, executable, generatorAvailable, artifactDirectory);
    draft.graph = graph;
    QHash<QString, QString> refs;
    for (const auto &entry : graph) {
        const auto id = entry.toObject().value("id").toString();
        refs.insert(id, id);
    }
    for (const auto &entry : edits) {
        const auto edit = entry.toObject();
        const auto action = edit.value("action").toString();
        const auto ref = edit.value("id").toString();
        if (action == "add") {
            const auto name = edit.value("op").toString();
            if (ref.isEmpty() || refs.contains(ref) || operation(name) < 0)
                return tr("Invalid operation or duplicate ID.");
            refs.insert(ref, draft.add(name, draft.graph.size() * 290, 40));
        } else if (action == "connect") {
            if (!draft.link(refs.value(edit.value("from").toString()),
                            refs.value(edit.value("to").toString()), edit.value("secondary").toBool()))
                return tr("Invalid connection, port type or cycle.");
        } else if (action == "remove") {
            if (!refs.contains(ref))
                return tr("Unknown node.");
            draft.remove(refs.take(ref));
        } else if (action == "set") {
            const auto id = refs.value(ref);
            if (id.isEmpty())
                return tr("Unknown node.");
            const auto &op = registry[operation(draft.graph[draft.index(id)].toObject()["op"].toString())];
            if (op.parameters.value("value").toMap().value("type") == "file" || op.parameters.isEmpty())
                return tr("Choose source files in the editor.");
            if (!edit.value("value").isString())
                return tr("Expected a string parameter.");
            draft.edit(id, edit.value("value").toString());
        } else
            return tr("Unknown edit.");
    }
    // Allow incremental repairs to an unfinished workflow and defer source file selection.
    const auto existingIssues = validate();
    for (const auto &v : draft.validate()) {
        if (existingIssues.contains(v))
            continue;
        const auto issue = v.toMap();
        const auto node = draft.graph[draft.index(issue["id"].toString())].toObject();
        if (registry[operation(node["op"].toString())].input)
            return issue["message"].toString();
    }
    if (approve)
        commit(draft.graph);
    return {};
}

bool CanvasWorkflow::batch(const QString &sourceId, const QStringList &files) {
    const int source = index(sourceId);
    if (running || source < 0 || files.isEmpty() ||
        registry[operation(graph[source].toObject()["op"].toString())].input)
        return false;
    auto next = graph;
    QSet<QString> branch{sourceId};
    bool grew = true;
    while (grew) {
        auto previous = branch.size();
        for (const auto &v : graph) {
            const auto n = v.toObject();
            if (branch.contains(n["parent"].toString()) || branch.contains(n["second"].toString()))
                branch.insert(n["id"].toString());
        }
        grew = branch.size() != previous;
    }
    double minY = graph[source].toObject()["y"].toDouble(), bottom = minY;
    for (auto v : graph) {
        auto y = v.toObject()["y"].toDouble();
        minY = qMin(minY, y);
        bottom = qMax(bottom, y);
    }
    for (int row = 0; row < files.size(); ++row) {
        QHash<QString, QString> ids;
        for (const auto &id : branch)
            ids.insert(id, uuid());
        for (const auto &v : graph) {
            auto n = v.toObject();
            const auto id = n.value("id").toString();
            if (!branch.contains(id))
                continue;
            for (auto key : {"artifact", "status", "stage", "thumbnail", "progress", "meshyTaskId", "rodinTaskId"})
                n.remove(key);
            n.remove("revisions");
            n["id"] = ids.value(id);
            n["y"] = n.value("y").toDouble() + (row + 1) * (bottom - minY + 206);
            if (id == sourceId)
                n["value"] = files[row];
            else {
                for (auto key : {"parent", "second"})
                    if (n.contains(key)) {
                        const auto ref = n.value(key).toString();
                        n[key] = ids.value(ref, ref);
                        n[QString(key) == "parent" ? "edge" : "secondEdge"] = uuid();
                    }
            }
            next.append(n);
        }
    }
    commit(next);
    return true;
}

QJsonArray CanvasWorkflow::persistentNodes(bool portableTemplate) const {
    QJsonArray nodes;
    for (auto v : graph) {
        const auto n = v.toObject();
        QJsonObject stored;
        for (const auto *key : {"id", "op", "x", "y", "value", "parent", "edge", "artifact", "group",
                                "second", "secondEdge", "clipName", "revisions", "cacheKey"}) {
            if (n.contains(key))
                stored[key] = n.value(key);
        }
        if (portableTemplate) {
            stored.remove("artifact");
            stored.remove("revisions");
            stored.remove("cacheKey");
            const auto &op = registry[operation(n["op"].toString())];
            if (op.parameters.value("value").toMap().value("type") == "file")
                stored["value"] = "";
        }
        nodes.append(stored);
    }
    return nodes;
}

bool CanvasWorkflow::save(QString path, bool portableTemplate) {
    const auto nodes = persistentNodes(portableTemplate);
    // Preserve the previous successful save before replacing an existing project.
    if (QFileInfo(path).isFile()) {
        const auto directory = path + ".revisions";
        if (!QDir().mkpath(directory) ||
            !QFile::copy(path, QDir(directory).filePath(
                                   QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmsszzz") + "-" +
                                   uuid() + ".qmcanvas")))
            return false;
    }
    QSaveFile file(path);
    auto data = QJsonDocument(QJsonObject{{"version", 1}, {"nodes", nodes}}).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return false;
    if (!portableTemplate)
        savedNodes = nodes;
    return true;
}
bool CanvasWorkflow::load(QString path) {
    QFile file(path);
    if (running || !file.open(QIODevice::ReadOnly))
        return false;
    auto doc = QJsonDocument::fromJson(file.readAll()).object();
    if (doc.value("version").toInt() != 1 || !doc.value("nodes").isArray())
        return false;
    CanvasWorkflow test;
    auto nodes = doc.value("nodes").toArray();
    for (auto v : nodes) {
        auto n = v.toObject();
        auto id = n.value("id").toString();
        if (id.isEmpty() || test.index(id) >= 0 || operation(n.value("op").toString()) < 0)
            return false;
        if (n.contains("clipName")) {
            const auto clip = n.value("clipName").toString();
            const auto &op = registry[operation(n.value("op").toString())];
            if (op.command != "anim" || op.parameters.isEmpty() || clip.trimmed().isEmpty() ||
                clip.size() > 128 || clip.startsWith('-') || clip.contains('/') || clip.contains('\\') ||
                clip.contains(QChar::Null))
                return false;
        }
        n.remove("parent");
        n.remove("second");
        n.remove("status");
        n.remove("meshyTaskId");
        n.remove("artifact");
        test.graph.append(n);
    }
    QSet<QString> edges;
    for (auto v : nodes) {
        const auto n = v.toObject();
        if (n.contains("second") || n.contains("secondEdge")) {
            auto edge = n.value("secondEdge").toString();
            if (edge.isEmpty() || edges.contains(edge) ||
                !test.link(n.value("second").toString(), n.value("id").toString(), true))
                return false;
            edges.insert(edge);
        }
        if (!n.contains("parent")) {
            if (n.contains("edge"))
                return false;
            continue;
        }
        const auto edge = n.value("edge").toString();
        if (edge.isEmpty() || edges.contains(edge) ||
            !test.link(n.value("parent").toString(), n.value("id").toString()))
            return false;
        edges.insert(edge);
    }
    const QString cache = QFileInfo(artifactDirectory).canonicalFilePath();
    for (int i = 0; i < nodes.size(); ++i) {
        auto n = nodes[i].toObject();
        n.remove("rodinTaskId");
        QJsonArray revisions;
        for (auto ref : n.value("revisions").toArray()) {
            const QFileInfo previous(ref.toString());
            if (!cache.isEmpty() && previous.isFile() && previous.canonicalFilePath().startsWith(cache + '/'))
                revisions.append(previous.canonicalFilePath());
        }
        if (revisions.isEmpty())
            n.remove("revisions");
        else
            n["revisions"] = revisions;
        nodes[i] = n;
        const QFileInfo artifact(n.value("artifact").toString());
        if (cache.isEmpty() || !artifact.isFile() || !artifact.canonicalFilePath().startsWith(cache + '/')) {
            n.remove("artifact");
            nodes[i] = n;
            invalidate(nodes, n.value("id").toString());
        } else {
            const QString preview = registry[operation(n.value("op").toString())].output == Type::Image
                                        ? artifact.absoluteFilePath()
                                        : artifact.absolutePath() + "/preview.png";
            n["thumbnail"] = QFileInfo::exists(preview) ? QUrl::fromLocalFile(preview).toString() : QString();
            n["status"] = "Ready";
            nodes[i] = n;
        }
    }
    commit(nodes);
    savedNodes = persistentNodes();
    return true;
}
void CanvasWorkflow::newWorkflow() {
    if (running)
        return;
    clear();
    history.clear();
    savedNodes = {};
}
void CanvasWorkflow::run(QString id, bool force) {
    if (running || (!id.isEmpty() && index(id) < 0))
        return;
    if (force && !id.isEmpty())
        invalidate(graph, id);
    QSet<QString> seen;
    for (auto v : graph) {
        QString cur = v.toObject()["id"].toString();
        if (!id.isEmpty() && cur != id)
            continue;
        // Iterative postorder handles shared ancestors without recursion.
        QList<QPair<QString, bool>> stack{{cur, false}};
        while (!stack.isEmpty()) {
            const auto [node, expanded] = stack.takeLast();
            if (node.isEmpty() || seen.contains(node))
                continue;
            if (expanded) {
                seen.insert(node);
                queue << node;
                continue;
            }
            const auto def = graph[index(node)].toObject();
            stack.append({node, true});
            // Extract from the existing take until the user explicitly rerenders
            // it. Running the whole graph still rereads external scene assets.
            if (!id.isEmpty() && registry[operation(def["op"].toString())].command.startsWith("pass-")) {
                const auto movie=artifact(def["parent"].toString())["path"].toString();
                if (QFileInfo(movie).isFile() && QDir(movie+".frames").exists()) continue;
            }
            stack.append({def.value("second").toString(), false});
            stack.append({def.value("parent").toString(), false});
        }
    }
    cancelled = false;
    running = true;
    emit changed();
    advance();
}
void CanvasWorkflow::cancel() {
    if (!running || cancelled)
        return;
    cancelled = true;
    queue.clear();
    emit changed();
    if (!process)
        return;
    const auto cancelFile = process->processEnvironment().value("QTMESH_CANVAS_CANCEL_FILE");
    if (!cancelFile.isEmpty()) {
        QFile flag(cancelFile);
        if (flag.open(QIODevice::WriteOnly)) {
            // Give the generator time to stop any sidecar before killing a blocked inference.
            auto *job = process;
            QTimer::singleShot(9000, job, [job] {
                if (job->state() != QProcess::NotRunning)
                    stopWorker(job);
            });
            return;
        }
    }
    stopWorker(process);
}
void CanvasWorkflow::advance() {
    if (queue.isEmpty()) {
        running = false;
        emit changed();
        return;
    }
    int i = index(queue.takeFirst());
    auto n = graph[i].toObject();
    auto op = registry[operation(n.value("op").toString())];
    const auto signature =
        cacheKey(op, n, artifact(n.value("parent").toString()).value("path").toString(),
                 artifact(n.value("second").toString()).value("path").toString(), executable);
    if (!signature.isEmpty() && n.value("cacheKey") == signature && QFileInfo(n.value("artifact").toString()).isFile()) {
        QTimer::singleShot(0, this, &CanvasWorkflow::advance);
        return;
    }
    invalidate(graph, n.value("id").toString());
    n = graph[i].toObject();
    auto value = n.value("value").toString();
    int parent = index(n.value("parent").toString());
    QString input = !op.input    ? value
                    : parent < 0 ? QString()
                                 : graph[parent].toObject()["artifact"].toString();
    if (op.name == "Manual edit checkpoint" && !value.isEmpty())
        input = value;
    QString dir = QDir(artifactDirectory).filePath(uuid());
    QString output = dir + "/result." + (op.command.isEmpty() ? QFileInfo(input).suffix() : op.suffix);
    auto finish = [this, i, output, op, signature](QString message) {
        auto node = graph[i].toObject();
        node.remove("stage");
        node.remove("progress");
        if (message.isEmpty()) {
            node["cacheKey"] = signature;
            node["artifact"] = output;
            node["status"] = "Ready";
            const QString preview =
                op.output == Type::Image ? output : QFileInfo(output).absolutePath() + "/preview.png";
            if (QFileInfo::exists(preview))
                node["thumbnail"] = QUrl::fromLocalFile(preview).toString();
        } else {
            node["status"] = message;
            queue.clear();
        }
        graph[i] = node;
        emit changed();
        QTimer::singleShot(0, this, &CanvasWorkflow::advance);
    };
    for (const auto &issue : validate()) {
        const auto problem = issue.toMap();
        if (problem.value("id").toString() == n.value("id").toString()) {
            finish(problem.value("message").toString());
            return;
        }
    }
    if ((op.name != "Generate image" && !QFileInfo(input).isFile()) || !QDir().mkpath(dir)) {
        finish(tr("Missing input or artifact directory"));
        return;
    }
    const auto secondaryId = n.value("second").toString();
    const auto secondary = artifact(secondaryId).value("path").toString();
    if (op.secondary && !QFileInfo(secondary).isFile()) {
        finish(tr("Missing second input"));
        return;
    }
    if (op.command == "compare") {
        QFile left(input), right(secondary);
        if (!left.open(QIODevice::ReadOnly) || !right.open(QIODevice::ReadOnly) ||
            left.size() > 4 * 1024 * 1024 || right.size() > 4 * 1024 * 1024) {
            finish(tr("Select two small JSON reports."));
            return;
        }
        const auto l = QJsonDocument::fromJson(left.readAll()), r = QJsonDocument::fromJson(right.readAll());
        if (l.isNull() || r.isNull()) {
            finish(tr("Both inputs must be JSON reports."));
            return;
        }
        QVariantMap diff;
        const auto first = l.toVariant().toMap(), second = r.toVariant().toMap();
        for (auto it = first.begin(); it != first.end(); ++it)
            if (second.contains(it.key()) && it.value() != second[it.key()])
                diff[it.key()] = QVariantList{it.value(), second[it.key()]};
        QSaveFile dest(output);
        auto bytes = QJsonDocument::fromVariant(QVariantMap{{"identical", l == r},
                                                            {"changed", diff},
                                                            {"before", l.toVariant()},
                                                            {"after", r.toVariant()}})
                         .toJson();
        finish(dest.open(QIODevice::WriteOnly) && dest.write(bytes) == bytes.size() && dest.commit()
                   ? QString()
                   : tr("Cannot write comparison"));
        return;
    }
    if (op.command.startsWith("pass-")) {
        const auto name=op.command.mid(5)+"_"+QString("%1").arg(value.toInt(),6,10,QChar('0'))+"."+op.suffix;
        const auto source=QDir(input+".frames").filePath(name);
        if (!QFileInfo(source).isFile()) return finish(tr("Missing pass. Check frame range and render again."));
        return finish(QFile::copy(source,output) ? QString() : tr("Cannot copy conditioning pass"));
    }
    if (op.output == Type::Scene) {
        QJsonObject scene;
        const auto error = Cinematic::read(input, scene);
        if (!error.isEmpty()) { finish(error); return; }
        const auto base = QFileInfo(input).absoluteDir();
        const auto target = QFileInfo(output).absoluteDir();
        const auto split = value.indexOf(':');
        bool matched = false;
        QJsonArray objects;
        for (auto entry : scene["objects"].toArray()) {
            auto object = entry.toObject();
            const auto path = base.absoluteFilePath(object["asset"].toString());
            object["asset"] = target.relativeFilePath(path);
            if (op.command == "scene-clip" && split > 0 && object["id"] == value.left(split).trimmed()) {
                object["clip"] = value.mid(split+1).trimmed();
                matched = true;
            }
            objects.append(object);
        }
        if (op.command == "scene-clip" && !matched) {
            finish(tr("Enter an existing object ID and clip as object:clip"));
            return;
        }
        scene["objects"] = objects;
        finish(Cinematic::save(output, scene));
        return;
    }
    if (op.command.isEmpty()) {
        auto *watcher = new QFutureWatcher<bool>(this);
        connect(watcher, &QFutureWatcher<bool>::finished, this, [this, watcher, finish] {
            finish(cancelled           ? tr("Cancelled")
                   : watcher->result() ? QString()
                                       : tr("Unsupported or unreadable image"));
            watcher->deleteLater();
        });
        n["status"] = "Running";
        graph[i] = n;
        emit changed();
        QPromise<bool> promise;
        watcher->setFuture(promise.future());
        QThreadPool::globalInstance()->start(
            [input, output, image = op.output == Type::Image, job = std::move(promise)]() mutable {
                job.start();
                job.addResult((!image || QImageReader(input).canRead()) && QFile::copy(input, output));
                job.finish();
            });
        return;
    }
    QStringList args{op.command, QFileInfo(input).absoluteFilePath(), "-o", output};
    if (op.name == "Render conditioning") args << "--passes" << "all";
    if (op.command == "render-scene" && !value.trimmed().isEmpty())
        args << "--camera" << value.trimmed();
    if (op.name == "Collect animations")
        args << "--merge" << secondary;
    if (op.command == "lipsync")
        args = {op.command, secondary, "--mesh", input, "-o", output};
    if (op.command == "generate-image") {
        args = {op.command, "--prompt", value, "-o", output};
        if (op.input)
            args << "--reference" << input;
    }
    if (op.command == "normal-from-height")
        args.insert(1, "--src");
    if (op.command == "anim" && !op.parameters.isEmpty()) {
        args << "--generate" << value;
        const auto clipName = n.value("clipName").toString();
        if (!clipName.isEmpty())
            args << "--name" << clipName;
        if (!op.flags.contains("--backend"))
            args << "--backend" << "kimodo";
    }
    if (op.name == "Upscale texture")
        args.insert(1, "--texture");
    if (op.name == "Generate texture")
        args << "--generate-texture" << value;
    const bool bundle = op.command == "vat";
    if (bundle) {
        args = {op.command, input, "-o", dir};
        if (op.name == "Bake VAT")
            args << "--anim" << value;
    }
    const bool report =
        op.suffix == "json" && !bundle && op.command != "canvas-pbr" && op.command != "compare";
    if (report)
        args = {op.command, QFileInfo(input).absoluteFilePath()};
    if (op.command == "mesh-compare")
        args << secondary;
    args.append(op.flags);
    if (op.command == "memory")
        args << "--budget" << value;
    if (op.command == "generate3d" && !value.isEmpty() && value != "auto")
        args << "--backend" << value;
    if (op.command == "optimize")
        args << "--reduction" << value;
    // Cache hits returned above. Never persist consent or pass a key on the command line.
    if (op.command == "generate3d" && value == "rodin") {
        const bool personal = RodinSettings::personal();
        const auto source = graph.at(parent).toObject();
        const QString original = source.value("op") == "Import image" ? source.value("value").toString() : QString();
        if (!confirmRodinUpload || !confirmRodinUpload(input, personal, original) || cancelled) {
            finish(tr("Rodin upload cancelled"));
            return;
        }
        args << "--confirm-rodin-upload";
        if (personal) args << "--allow-rodin-charges";
    }
    if (op.command == "generate3d" && value == "meshy") {
        if (!confirmMeshyUpload || !confirmMeshyUpload(input) || cancelled) {
            finish(tr("Meshy upload cancelled"));
            return;
        }
        if (!MeshySettings::configured()) {
            finish(tr("Configure Meshy in AI Model Settings."));
            return;
        }
    }
    process = new QProcess(this);
    auto *job = process;
#ifdef Q_OS_UNIX
    job->setChildProcessModifier([] { setpgid(0, 0); });
#endif
    auto environment = QProcessEnvironment::systemEnvironment();
    if (op.command != "generate3d" || value != "rodin")
        environment.remove("RODIN_API_KEY");
    if (op.command == "generate3d" || op.command == "render-scene") {
        if (op.command == "render-scene") args << "--cancel-file" << QDir(dir).filePath("cancel");
        environment.insert("QTMESH_CANVAS_PROGRESS", "1");
        environment.insert("QTMESH_CANVAS_CANCEL_FILE", QDir(dir).filePath("cancel"));
        connect(job, &QProcess::readyReadStandardOutput, this, [this, job, i] {
            while (job->canReadLine()) {
                const auto line = job->readLine().trimmed();
                if (line.startsWith("Rodin task: ")) {
                    auto node = graph[i].toObject();
                    node["rodinTaskId"] = QString::fromUtf8(line.mid(sizeof("Rodin task: ") - 1));
                    graph[i] = node;
                    emit changed();
                    continue;
                }
                if (line.startsWith("Meshy task: ")) {
                    auto node = graph[i].toObject();
                    node["meshyTaskId"] = QString::fromUtf8(line.mid(sizeof("Meshy task: ") - 1));
                    graph[i] = node;
                    emit changed();
                    continue;
                }
                if (!line.startsWith("canvas-progress "))
                    continue;
                const auto fields = line.split(' ');
                if (fields.size() != 4 || fields[3].toInt() <= 0)
                    continue;
                const auto stage = QString::fromLatin1(fields[1]);
                const int percent = qBound(0, qRound(100.0 * fields[2].toInt() / fields[3].toInt()), 100);
                auto n = graph[i].toObject();
                if (n.value("stage") == stage && n.value("progress").toInt() == percent)
                    continue;
                n["stage"] = stage;
                n["progress"] = percent;
                graph[i] = n;
                emit changed();
            }
        });
    } else
        job->setStandardOutputFile((report || bundle) ? output : QProcess::nullDevice());
    job->setProcessEnvironment(environment);
    auto complete = [this, job, finish, output, op, rodin = op.command == "generate3d" && value == "rodin"](bool ok) {
        if (process != job)
            return;
        process = nullptr;
        QString detail = QString::fromLocal8Bit(job->readAllStandardError()).trimmed().right(1200);
        if (ok && (!cancelled || rodin) && QFileInfo(output).size() > 0) {
            if (op.output != Type::Mesh || cancelled) {
                finish({});
                job->deleteLater();
                return;
            }
            auto *preview = new QProcess(this);
            process = preview;
            auto done = [this, preview, finish, rodin] {
                if (process != preview)
                    return;
                process = nullptr;
                // The cloud asset was committed before this optional preview.
                finish(cancelled && !rodin ? tr("Cancelled") : QString());
                preview->deleteLater();
            };
            connect(preview, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
                    [done] { done(); });
            connect(preview, &QProcess::errorOccurred, this, [done](QProcess::ProcessError e) {
                if (e == QProcess::FailedToStart)
                    done();
            });
            auto previewEnvironment = QProcessEnvironment::systemEnvironment();
            previewEnvironment.remove("RODIN_API_KEY");
            preview->setProcessEnvironment(previewEnvironment);
            preview->start(executable,
                           {"turntable", output, "-o", QFileInfo(output).absolutePath() + "/preview.png",
                            "--frames", "1", "--size", "512x512"});
        } else
            finish(cancelled          ? tr("Cancelled")
                   : detail.isEmpty() ? tr("Backend unavailable or failed")
                                      : detail);
        job->deleteLater();
    };
    connect(job, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [complete, report, output](int code, QProcess::ExitStatus status) {
                QFile result(output);
                bool validReport = report && code == 1 && result.open(QIODevice::ReadOnly) &&
                                   QJsonDocument::fromJson(result.readAll()).isArray();
                complete((code == 0 || validReport) && status == QProcess::NormalExit);
            });
    connect(job, &QProcess::errorOccurred, this, [complete](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            complete(false);
    });
    n["status"] = "Running";
    graph[i] = n;
    job->start(executable, args);
    emit changed();
}
