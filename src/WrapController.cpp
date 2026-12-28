#include "WrapController.h"
#include "MeshWrapScene.h"
#include "Manager.h"
#include "SelectionSet.h"
#include "SentryReporter.h"

#include <QPointer>
#include <QMetaObject>
#include <OgreEntity.h>
#include <OgreMesh.h>
#include <memory>
#include <thread>

WrapController* WrapController::m_pSingleton = nullptr;

WrapController* WrapController::instance()
{
    if (!m_pSingleton) m_pSingleton = new WrapController();
    return m_pSingleton;
}

WrapController* WrapController::qmlInstance(QQmlEngine*, QJSEngine*)
{
    auto* inst = instance();
    QQmlEngine::setObjectOwnership(inst, QQmlEngine::CppOwnership);
    return inst;
}

void WrapController::kill() { delete m_pSingleton; m_pSingleton = nullptr; }

WrapController::WrapController() : QObject(nullptr)
{
    connect(this, &WrapController::wrapFinished, this, [this](const QString& t, bool err) {
        m_statusText = t; m_statusIsError = err; emit statusChanged();
    });
    if (auto* sel = SelectionSet::getSingleton())
        connect(sel, &SelectionSet::selectionChanged, this, &WrapController::selectionChanged);
    if (auto* mgr = Manager::getSingletonPtr()) {
        connect(mgr, &Manager::entityCreated, this, &WrapController::selectionChanged);
        connect(mgr, &Manager::sceneNodeDestroyed, this, &WrapController::selectionChanged);
    }
}

static Ogre::Entity* selectedEntity()
{
    const auto* sel = SelectionSet::getSingleton();
    if (!sel) return nullptr;
    const QList<Ogre::Entity*> e = sel->getResolvedEntities();
    return (e.size() == 1 && e.first() && e.first()->getMesh()) ? e.first() : nullptr;
}

bool WrapController::hasSelection() const { return selectedEntity() != nullptr; }

QStringList WrapController::targetCandidates() const
{
    QStringList out;
    Manager* mgr = Manager::getSingletonPtr();
    Ogre::Entity* self = selectedEntity();
    if (!mgr || !self) return out;
    for (Ogre::Entity* e : mgr->getEntities()) {
        if (!e || e == self || e->getMovableType() != "Entity" || !e->getMesh()) continue;
        const QString n = QString::fromStdString(e->getName());
        if (n.startsWith(QLatin1String("Unnamed_")) || n.startsWith(QLatin1String("__"))) continue;   // editor helpers
        out << n;
    }
    return out;
}

void WrapController::cancel() { m_cancel = true; }
void WrapController::clearStatus() { if (m_statusText.isEmpty()) return; m_statusText.clear(); m_statusIsError = false; emit statusChanged(); }

void WrapController::wrapSelected(const QString& targetName, int steps, bool rigidAlign)
{
    if (m_busy) return;
    Ogre::Entity* src = selectedEntity();
    if (!src) { emit wrapFinished(tr("Select exactly one mesh to wrap."), true); return; }
    Ogre::Entity* tgt = nullptr;
    for (Ogre::Entity* e : Manager::getSingletonPtr()->getEntities())
        if (e && e != src && e->getMovableType() == "Entity" && QString::fromStdString(e->getName()) == targetName) tgt = e;
    if (!tgt) { emit wrapFinished(tr("Pick a target mesh."), true); return; }

    auto job = std::make_shared<MeshWrapScene::Job>();
    QString err;
    if (!MeshWrapScene::prepare(src, tgt, *job, &err)) { emit wrapFinished(err, true); return; }

    MeshWrap::Options opts;
    opts.stiffnessSteps = qBound(1, steps, 20);
    opts.rigidAlign = rigidAlign;
    m_cancel = false; m_busy = true; m_progress = 0; m_total = opts.stiffnessSteps;
    emit busyChanged();
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"), QStringLiteral("Wrap to target"));

    const std::string srcName = src->getName();
    QPointer<WrapController> self(this);
    opts.progress = [self, this](int level, int count) {
        if (self) QMetaObject::invokeMethod(self, [self, level, count]() {
            if (!self) return;
            self->m_progress = level; self->m_total = count; emit self->busyChanged(); }, Qt::QueuedConnection);
        return !m_cancel.load();
    };
    std::thread([self, job, opts, srcName]() {
        auto result = std::make_shared<MeshWrap::Result>(MeshWrapScene::compute(*job, opts));
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, job, result, srcName]() {
            if (!self) return;
            self->m_busy = false; emit self->busyChanged();
            if (self->m_cancel) { emit self->wrapFinished(tr("Wrap cancelled."), true); return; }
            Ogre::Entity* s = nullptr;
            for (Ogre::Entity* e : Manager::getSingletonPtr()->getEntities())
                if (e && e->getMovableType() == "Entity" && e->getName() == srcName) s = e;
            MeshWrapScene::Report rep; QString e;
            if (!MeshWrapScene::commit(s, *job, *result, /*undoable=*/true, &rep, &e)) { emit self->wrapFinished(e, true); return; }
            emit self->wrapFinished(tr("Wrapped %1 vertices (mean residual %2%, max %3%). Ctrl+Z to undo.")
                                        .arg(rep.vertices).arg(rep.meanResidualPct, 0, 'f', 2).arg(rep.maxResidualPct, 0, 'f', 2), false);
        }, Qt::QueuedConnection);
    }).detach();
}
