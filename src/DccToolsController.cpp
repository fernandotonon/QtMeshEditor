/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "DccToolsController.h"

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
