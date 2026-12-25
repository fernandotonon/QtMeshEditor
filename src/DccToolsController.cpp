/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "DccToolsController.h"
#include "LatticeDeformer.h"
#include <QFile>

#include "Cinematic.h"
#include "CameraObjects.h"
#include <QTimer>
#include <QProcessEnvironment>
#include "SceneLightsIO.h"
#include <QJsonDocument>
#include "Studio/Blender.h"
#include <QProcess>
#include <QTemporaryDir>
#include <QCoreApplication>
#include <QUuid>

#include "CameraObjects.h"
#include "EditorDialogs.h"
#include "TexturePaintController.h"
#include "CurveObjects.h"
#include "MCPServer.h"
#include "Manager.h"
#include "UndoManager.h"
#include "SelectionSet.h"
#include "SentryReporter.h"

#include <OgreEntity.h>
#include <OgreSceneManager.h>
#include <OgreSceneNode.h>

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QStandardPaths>

#include <cmath>

DccToolsController* DccToolsController::s_instance = nullptr;

DccToolsController::DccToolsController(QObject* parent) : QObject(parent) {}

DccToolsController* DccToolsController::instance()
{
    if (!s_instance) s_instance = new DccToolsController();
    return s_instance;
}

DccToolsController* DccToolsController::qmlInstance(QQmlEngine*, QJSEngine*)
{
    auto* inst = instance();
    QQmlEngine::setObjectOwnership(inst, QQmlEngine::CppOwnership);
    return inst;
}

void DccToolsController::kill()
{
    delete s_instance;
    s_instance = nullptr;
}

void DccToolsController::setStatus(const QString& s, bool error)
{
    m_status = s;
    m_statusIsError = error;
    emit statusChanged();
}

QStringList DccToolsController::selectedEntities() const
{
    // Entities selected directly, then the entities attached to selected nodes (clicking a mesh in the
    // viewport or the scene tree selects its node), in selection order and without duplicates.
    QStringList out;
    auto add = [&](Ogre::Entity* e) {
        if (!e) return;
        const QString n = QString::fromStdString(e->getName());
        if (!out.contains(n)) out << n;
    };
    if (auto* sel = SelectionSet::getSingletonPtr()) {
        for (Ogre::Entity* e : sel->getEntitiesSelectionList()) add(e);
        for (Ogre::SceneNode* node : sel->getNodesSelectionList()) {
            if (!node) continue;
            for (Ogre::MovableObject* o : node->getAttachedObjects())
                if (o && o->getMovableType() == "Entity") add(static_cast<Ogre::Entity*>(o));
        }
    }
    return out;
}

QStringList DccToolsController::cameraNames() const { return CameraObjects::cameraNames(); }
QStringList DccToolsController::curveNames() const { return CurveObjects::names(); }

bool DccToolsController::run(const QString& tool, const QVariantMap& args)
{
    if (m_busy) { setStatus(QStringLiteral("Another tool is still running"), true); return false; }
    if (!m_server) { setStatus(QStringLiteral("The tool server is not available"), true); return false; }
    m_busy = true;
    emit busyChanged();
    SentryReporter::addBreadcrumb("ui.action", QStringLiteral("dcc_tools %1").arg(tool));
    m_progress = 0.0;
    m_progressLabel = tool;
    emit progressChanged();
    // Long tools (bake) report through toolProgress and pump the event loop, so the bar moves and Stop works.
    m_progressConn = connect(m_server.data(), &MCPServer::toolProgress, this,
                             [this](const QString&, const QString& stage, int done, int total) {
        m_progress = total > 0 ? std::clamp(double(done) / double(total), 0.0, 1.0) : -1.0;
        m_progressLabel = stage;
        emit progressChanged();
    });
    const QJsonObject result = m_server->callTool(tool, QJsonObject::fromVariantMap(args));
    disconnect(m_progressConn);
    m_progress = -1.0;
    m_progressLabel.clear();
    emit progressChanged();
    m_busy = false;
    emit busyChanged();

    QString text;
    const QJsonArray content = result.value("content").toArray();
    if (!content.isEmpty()) text = content.first().toObject().value("text").toString();
    const bool error = result.value("isError").toBool();
    if (tool == QLatin1String("bake_maps") && !error) {
        // Remember the images so the panel can preview them (single bake: "written"; pairs: groups[].written).
        const QJsonObject o = QJsonDocument::fromJson(text.toUtf8()).object();
        QStringList files;
        for (const QJsonValue& v : o.value("written").toArray()) files << v.toString();
        for (const QJsonValue& g : o.value("groups").toArray())
            for (const QJsonValue& v : g.toObject().value("written").toArray()) files << v.toString();
        m_bakedFiles = files;
        emit bakedFilesChanged();
    }
    if (text.size() > 600) text = text.left(600) + QStringLiteral(" ...");
    setStatus(text.isEmpty() ? (error ? QStringLiteral("Failed") : QStringLiteral("Done")) : text, error);
    return !error;
}

QString DccToolsController::pickFolder(const QString& title, const QString& initial) const
{
    const QString chosen = EditorDialogs::pick(nullptr, EditorDialogs::Selection::Folder, title, initial);
    return chosen.isEmpty() ? initial : chosen;
}

void DccToolsController::cancelRunning()
{
    if (m_server && m_busy) m_server->requestToolCancel();
}

bool DccToolsController::importBakedAsPaintLayer(const QString& path)
{
    QString err;
    const int idx = TexturePaintController::instance()->importImageAsLayer(path, QString(), &err);
    setStatus(idx >= 0 ? tr("Imported %1 as paint layer %2").arg(QFileInfo(path).fileName()).arg(idx)
                       : tr("Could not import: %1").arg(err), idx < 0);
    return idx >= 0;
}

QVariantMap DccToolsController::frameSelection() const
{
    QVariantMap out;
    auto* sel = SelectionSet::getSingletonPtr();
    if (!sel) return out;
    const auto ents = sel->getEntitiesSelectionList();
    Ogre::Entity* first = ents.isEmpty() ? nullptr : ents.first();
    if (!first) {
        const QStringList names = selectedEntities();
        if (names.isEmpty() || !Manager::getSingletonPtr()) return out;
        for (Ogre::MovableObject* o : Manager::getSingleton()->getEntities())
            if (o && o->getMovableType() == "Entity" && QString::fromStdString(o->getName()) == names.first()) first = static_cast<Ogre::Entity*>(o);
    }
    if (!first) return out;
    const Ogre::AxisAlignedBox box = first->getWorldBoundingBox(true);
    if (box.isNull() || box.isInfinite()) return out;
    const Ogre::Vector3 c = box.getCenter();
    const float r = std::max(0.05f, box.getHalfSize().length());
    // 45 degree lens: a distance of ~2.4 radii keeps the bounding sphere in frame with some margin
    const Ogre::Vector3 p = c + Ogre::Vector3(0.45f, 0.3f, 1.0f).normalisedCopy() * (r * 2.4f);
    out["position"] = QVariantList{double(p.x), double(p.y), double(p.z)};
    out["target"] = QVariantList{double(c.x), double(c.y), double(c.z)};
    return out;
}

namespace {
QString uniqueName(const QString& base, const QStringList& taken)
{
    for (int i = 1;; ++i) {
        const QString n = base + QString::number(i);
        if (!taken.contains(n)) return n;
    }
}
} // namespace

bool DccToolsController::createCameraFramingSelection()
{
    const QVariantMap f = frameSelection();
    QVariantMap a{{"name", uniqueName(QStringLiteral("Camera"), cameraNames())}};
    if (f.contains("position")) {
        a["position"] = f.value("position");
        a["target"] = f.value("target");
    } else {
        a["position"] = QVariantList{0.0, 3.0, 8.0};
        a["target"] = QVariantList{0.0, 0.0, 0.0};
    }
    return run(QStringLiteral("create_camera"), a);
}

bool DccToolsController::createDefaultCurve()
{
    return run(QStringLiteral("create_curve"),
               {{"name", uniqueName(QStringLiteral("Curve"), curveNames())},
                {"points", parsePoints(QStringLiteral("0,0,0; 2,1,0; 4,0,2; 6,1,0"))}});
}

bool DccToolsController::appendCurvePoint(const QString& curveName)
{
    Manager* m = Manager::getSingletonPtr();
    if (!m || !m->hasSceneNode(curveName)) return false;
    Ogre::SceneNode* node = m->getSceneMgr()->getSceneNode(curveName.toStdString());
    CurveObjects::Curve before, after;
    if (!CurveObjects::get(node, &before) || before.points.empty()) return false;
    after = before;
    Ogre::Vector3 step(1, 0, 0);
    if (before.points.size() >= 2) step = before.points.back() - before.points[before.points.size() - 2];
    if (step.squaredLength() < 1e-8f) step = Ogre::Vector3(1, 0, 0);
    after.points.push_back(before.points.back() + step);
    if (!CurveObjects::validate(after, nullptr)) return false;   // e.g. the point cap: do not push a no-op undo step
    UndoManager::getSingleton()->push(new CurveObjects::EditCommand(curveName, before, after));
    emit statusChanged();
    return true;
}

bool DccToolsController::removeLastCurvePoint(const QString& curveName)
{
    Manager* m = Manager::getSingletonPtr();
    if (!m || !m->hasSceneNode(curveName)) return false;
    Ogre::SceneNode* node = m->getSceneMgr()->getSceneNode(curveName.toStdString());
    CurveObjects::Curve before, after;
    if (!CurveObjects::get(node, &before) || before.points.size() <= 2) return false;
    after = before;
    after.points.pop_back();
    if (!CurveObjects::validate(after, nullptr)) return false;   // e.g. a closed curve needs 3 points
    UndoManager::getSingleton()->push(new CurveObjects::EditCommand(curveName, before, after));
    emit statusChanged();
    return true;
}

QVariantList DccToolsController::circleProfile(double radius, int segments) const
{
    QVariantList out;
    const int n = std::clamp(segments, 3, 64);
    const double r = radius > 0.0 ? radius : 0.1;
    for (int i = 0; i < n; ++i) {
        const double a = 6.283185307179586 * double(i) / double(n);
        out.append(QVariant(QVariantList{r * std::cos(a), r * std::sin(a)})); // QVariant(): append(QList) would splice the pair in flat
    }
    return out;
}

QVariantList DccToolsController::parsePoints(const QString& text) const
{
    QVariantList out;
    for (const QString& item : text.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const QStringList c = item.split(QLatin1Char(','));
        if (c.size() != 3) return {};
        QVariantList p;
        for (const QString& v : c) {
            bool ok = false;
            const double d = v.trimmed().toDouble(&ok);
            if (!ok || !std::isfinite(d)) return {};
            p.append(d);
        }
        out.append(QVariant(p));
    }
    return out;
}

QStringList DccToolsController::splitList(const QString& text) const
{
    QStringList out;
    for (const QString& t : text.split(QLatin1Char(','), Qt::SkipEmptyParts))
        if (!t.trimmed().isEmpty()) out << t.trimmed();
    return out;
}

QString DccToolsController::defaultOutputDir(const QString& leaf) const
{
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QDir(docs.isEmpty() ? QDir::homePath() : docs).filePath(leaf);
}

QVariantMap DccToolsController::cinematicLights() const
{
    const auto lights = SceneLightsIO::captureFromScene();
    return QJsonDocument::fromJson(SceneLightsIO::documentToJson(lights)).object().toVariantMap();
}

QStringList DccToolsController::sceneClips(const QUrl& file, const QString& asset) const
{
    const auto url = QUrl(asset);
    return Studio::gltfClips(url.isLocalFile() ? url.toLocalFile()
        : QFileInfo(file.toLocalFile()).absoluteDir().absoluteFilePath(asset));
}

void DccToolsController::editScene(const QUrl& file)
{
    EditorDialogs::open(nullptr, "CinematicEditor", {{"initialFile", file}});
}

namespace {
QJsonObject resolveObjects(const QJsonObject& doc, const QDir& base, bool relative)
{
    auto result = doc;
    QJsonArray objects;
    for (auto entry : doc["objects"].toArray()) {
        auto o = entry.toObject();
        for (const auto& key : Cinematic::assetKeys()) {
            auto asset = o.value(key).toString();  // operator[] would insert a null field
            if (QUrl(asset).isLocalFile()) asset = QUrl(asset).toLocalFile();
            if (!asset.isEmpty())
                o[key] = relative ? base.relativeFilePath(asset) : base.absoluteFilePath(asset);
        }
        objects.append(o);
    }
    result["objects"] = objects;
    return result;
}
}

QVariantMap DccToolsController::loadLatticeGrid(const QUrl& file) const
{
    QFile source(file.toLocalFile());
    if (!file.isLocalFile() || !source.open(QIODevice::ReadOnly) || source.size()>1024*1024)
        return {{"error",tr("Choose a readable local lattice file up to 1 MB.")}};
    const auto document=QJsonDocument::fromJson(source.read(1024*1024));
    Lattice::Grid grid;
    QString error;
    if (!Lattice::Grid::fromJson(document.object(),grid,&error))
        return {{"error",error}};
    return {{"grid",grid.toJson()}};
}

QVariantMap DccToolsController::loadScene(const QUrl& file)
{
    QJsonObject doc;
    const QString error = Cinematic::read(file.toLocalFile(), doc);
    // Preserve the source directory through Save As, including when assets
    // are missing and the user is opening the document to relink them.
    if (doc["objects"].isArray())
        doc = resolveObjects(doc, QFileInfo(file.toLocalFile()).absoluteDir(), false);
    return {{"document", doc}, {"error", error}};
}

QString DccToolsController::storeScene(const QUrl& file, const QJsonObject& doc)
{
    const auto path = file.toLocalFile();
    return Cinematic::save(path, resolveObjects(doc, QFileInfo(path).absoluteDir(), true));
}

void DccToolsController::previewScene(const QUrl& file, const QJsonObject& doc, int frame, int fps, QJSValue callback)
{
    const auto done = [callback](const QUrl &image, const QString &error) {
        if (callback.isCallable()) callback.call({image.toString(),error});
    };
    static QTemporaryDir previews;
    if (!previews.isValid()) { done({}, previews.errorString()); return; }
    // Keep a bounded playback cache. Never delete the current worker's directory.
    const auto old=QDir(previews.path()).entryInfoList(QDir::Dirs|QDir::NoDotAndDotDot,QDir::Time);
    for (int i=3;i<old.size();++i)
        if (!QFileInfo::exists(old[i].absoluteFilePath()+".qmscene"))
            QDir(old[i].absoluteFilePath()).removeRecursively();
    const auto path = previews.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
    const auto snapshot = path + ".qmscene";
    auto draft=doc;
    const int count=std::clamp(draft.take("_previewCount").toInt(1),1,240);
    const auto session=draft.take("_previewSession").toString();
    const auto error = Cinematic::save(snapshot, resolveObjects(draft, QFileInfo(file.toLocalFile()).absoluteDir(), false));
    if (!error.isEmpty()) { done({}, error); return; }
    auto *worker = new QProcess(this);
    connect(worker, &QProcess::errorOccurred, this, [done, worker](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        done({}, worker->errorString());
        worker->deleteLater();
    });
    if (count>1) {
        // stopPreview() finds buffering playback workers by name.
        worker->setObjectName(QStringLiteral("cinematicPlayback"));
        worker->setProperty("previewSession", session);
        worker->setReadChannel(QProcess::StandardError);
        connect(worker,&QProcess::readyReadStandardError,worker,[worker,callback,frame,path] {
            while (worker->canReadLine()) {
                const auto line=worker->readLine().trimmed();
                if (!line.startsWith("QTMESH_FRAME ")) {
                    worker->setProperty("lastWarning",QString::fromUtf8(line.right(500)));
                    continue;
                }
                const int current=frame+line.split(' ').value(1).toInt()-1;
                const auto png=QDir(path).filePath(QString("frame_%1.png").arg(current,6,10,QChar('0')));
                if (!callback.isCallable() || !callback.call({QUrl::fromLocalFile(png).toString(),"",current}).toBool()) {
                    worker->kill();
                    break;
                }
            }
        });
    }
    connect(worker, &QProcess::finished, this, [done, worker, frame, path, snapshot,count](int code, QProcess::ExitStatus status) {
        QFile::remove(snapshot);
        const auto result = QDir(path).filePath(QString("frame_%1.png").arg(frame, 6, 10, QChar('0')));
        if (count>1) {
            done({},code || status!=QProcess::NormalExit ?
                tr("Playback interrupted. ")+worker->property("lastWarning").toString() : QString());
        } else if (code || status != QProcess::NormalExit || !QFileInfo::exists(result))
            done({}, tr("Preview failed: ") + QString::fromUtf8(worker->readAllStandardError().right(500)));
        else done(QUrl::fromLocalFile(result), {});
        worker->deleteLater();
    });
    worker->setStandardOutputFile(QProcess::nullDevice());
    auto renderer=QCoreApplication::applicationFilePath();
#ifdef QTMESH_UNIT_TESTS
    renderer=qEnvironmentVariable("QTMESH_CANVAS_TEST_EDITOR",renderer);
#endif
    worker->start(renderer, {"render-scene", snapshot,
        "--fps", QString::number(fps), "--start", QString::number(frame), "--end", QString::number(frame+count),
        "--resolution", count>1 ? "640x360" : "800x450", "-o", path});
}

void DccToolsController::stopPreview(const QString& session)
{
    // A traced frame can take far longer than the gap between frame notices,
    // so Stop must not wait for the next one: end the playback worker now.
    // Only the requesting editor's worker: other editor windows keep playing.
    if (session.isEmpty()) return;
    for (auto *worker : findChildren<QProcess*>(QStringLiteral("cinematicPlayback"), Qt::FindDirectChildrenOnly))
        if (worker->property("previewSession").toString() == session && worker->state() != QProcess::NotRunning)
            worker->kill();
}

// Use the existing isolated GGUF worker. Only the relevant stage controls are
// sent to the model. It never receives a file operation or render tool.
void DccToolsController::proposeDirection(const QUrl& model, const QString& brief,
                                          const QJsonObject& context, QJSValue callback)
{
    const auto done = [callback](const QString &json, const QString &error) {
        if (callback.isCallable()) callback.call({json,error});
    };
    const QFileInfo file(model.toLocalFile());
    if (!file.isFile() || file.suffix().toLower() != "gguf" || brief.trimmed().isEmpty()) {
        done({},tr("Enter a brief and choose a local GGUF language model."));
        return;
    }
    const auto message = QJsonDocument(QJsonObject{{"brief",brief},{"stage",context}}).toJson(QJsonDocument::Compact);
    if (message.size() > 12000) { done({},tr("Shorten the brief or camera path.")); return; }
    const QString system = QStringLiteral(
        "Direct the selected actor and active camera. Return only a JSON object with these keys: "
        "position (three numbers), clip (a name from clips, or empty if none), offset (seconds), "
        "frames (integer duration), path (camera keys in seconds, e.g. 0:2,2,5>0,1,0;3:1,2,3>0,1,0). "
        "Path timestamps MUST be seconds from 0 to durationSeconds, never frame numbers. "
        "For a 120 frame shot at 24 fps the maximum path timestamp is 5. Keep the character in frame. "
        "Optional actors array: {id,position,clip,offset} for OTHER supplied actors only, using their own clips. "
        "Optional cuts array: {frame,camera} using existing camera IDs. Optional events array: "
        "{frame,type,position,emitter} using impact,fire,smoke,sparks,dust or embers. Omit emitter for world space. "
        "Frames are zero based integers within duration. Do not invent assets or IDs. /no_think");
    const QJsonObject settings{{"contextSize",8192},{"maxTokens",1024},{"temperature",.35}};
    const auto payload = QJsonDocument(QJsonObject{{"system",system},{"user",QString::fromUtf8(message)},
                                                   {"settings",settings}}).toJson();
    auto *worker = new QProcess(this);
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("QTMESH_NO_TELEMETRY","1");
    worker->setProcessEnvironment(env);
    connect(worker,&QProcess::errorOccurred,worker,[worker,done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            done({},worker->errorString());
            worker->deleteLater();
        }
    });
    connect(worker,&QProcess::finished,worker,[worker,done](int code, QProcess::ExitStatus status) {
        if (code || status != QProcess::NormalExit)
            done({},tr("Local direction failed. ") + QString::fromUtf8(worker->readAllStandardError().right(480)));
        else done(QString::fromUtf8(worker->readAllStandardOutput()).trimmed(),{});
        worker->deleteLater();
    });
    QTimer::singleShot(600000,worker,[worker] { if (worker->state()!=QProcess::NotRunning) worker->kill(); });
    // The optional inference executable is a host setting, never a project field.
    const auto executable=qEnvironmentVariable("QTMESH_DIRECTOR_EXECUTABLE",QCoreApplication::applicationFilePath());
    worker->start(executable,{"canvas-plan",file.absoluteFilePath()});
    worker->write(payload);
    worker->closeWriteChannel();
}

QString DccToolsController::checkDirection(const QJsonObject& scene) const
{
    const auto error=Cinematic::validate(scene,{},false);
    if (!error.isEmpty()) return error;
    const double seconds=scene["frames"].toInt(120)/double(scene["fps"].toInt(24));
    for (auto entry : scene["cameras"].toArray()) {
        auto camera=entry.toObject();
        if (camera["id"]!=scene["camera"]) continue;
        CameraObjects::Path path;
        QString reason;
        if (!CameraObjects::parsePath(camera["path"].toString(),&path,&reason)) return reason;
        if (path.keys.front().time<0 || path.keys.back().time>seconds+.0001)
            return tr("Camera times are seconds. Use a path between 0 and %1 seconds.").arg(seconds);
    }
    return {};
}

void DccToolsController::setServer(MCPServer* server)
{
    m_server = server;
}
