#include "VariantsController.h"
#include "MeshWrapScene.h"
#include "ImageTo3D/MeshVariants.h"
#include "ImageTo3D/MeshGenBuilder.h"
#include "ImageTo3D/TripoSGPredictor.h"
#include "Manager.h"
#include "SelectionSet.h"
#include "SentryReporter.h"

#include <QMetaObject>
#include <QPointer>
#include <OgreEntity.h>
#include <OgreMesh.h>
#include <OgreSceneNode.h>
#include <memory>
#include <thread>

VariantsController* VariantsController::m_pSingleton = nullptr;

VariantsController* VariantsController::instance()
{
    if (!m_pSingleton) m_pSingleton = new VariantsController();
    return m_pSingleton;
}

VariantsController* VariantsController::qmlInstance(QQmlEngine*, QJSEngine*)
{
    auto* inst = instance();
    QQmlEngine::setObjectOwnership(inst, QQmlEngine::CppOwnership);
    return inst;
}

void VariantsController::kill() { delete m_pSingleton; m_pSingleton = nullptr; }

VariantsController::VariantsController() : QObject(nullptr)
{
    connect(this, &VariantsController::finished, this, [this](const QString& t, bool err) {
        m_statusText = t; m_statusIsError = err; emit statusChanged();
    });
    if (auto* sel = SelectionSet::getSingleton())
        connect(sel, &SelectionSet::selectionChanged, this, &VariantsController::selectionChanged);
}

static Ogre::Entity* selectedEntity()
{
    const auto* sel = SelectionSet::getSingleton();
    if (!sel) return nullptr;
    const QList<Ogre::Entity*> e = sel->getResolvedEntities();
    return (e.size() == 1 && e.first() && e.first()->getMesh()) ? e.first() : nullptr;
}

bool VariantsController::hasSelection() const { return selectedEntity() != nullptr; }
bool VariantsController::available() const { return TripoSGPredictor::isAvailable(); }
void VariantsController::cancel() { m_cancel = true; }
void VariantsController::clearStatus() { if (m_statusText.isEmpty()) return; m_statusText.clear(); m_statusIsError = false; emit statusChanged(); }

void VariantsController::generate(int count, double strength, int seed, int steps, int resolution, const QString& region)
{
    if (m_busy) return;
    Ogre::Entity* src = selectedEntity();
    if (!src) { emit finished(tr("Select exactly one mesh."), true); return; }
    if (!TripoSGPredictor::isAvailable()) { emit finished(tr("Variants need an ONNX build."), true); return; }

    auto job = std::make_shared<MeshWrapScene::Job>();
    QString err;
    if (!MeshWrapScene::prepareSource(src, *job, &err)) { emit finished(err, true); return; }
    // Model downloads need the main thread (ModelDownloader lives here) and pump events, so mark the
    // controller busy first (a second click must not start another run) and use only copied source data
    // afterwards (the entity can be deleted while a download runs).
    const QString baseName = QString::fromStdString(job->sourceName);
    m_cancel = false; m_busy = true; m_fraction = 0; m_label = tr("Preparing models…");
    emit busyChanged();
    auto abort = [&](const QString& msg) {
        m_busy = false; m_label.clear(); emit busyChanged(); emit finished(msg, true);
    };
    const auto cancelled = [this]() { return m_cancel.load(); };   // Cancel must reach the downloads too
    if (!TripoSGPredictor::encoderPresent()) TripoSGPredictor::ensureEncoderBlocking(cancelled);
    if (!TripoSGPredictor::modelsPresent(false)) TripoSGPredictor::ensureModelBlocking(false, cancelled);
    if (m_cancel) { abort(tr("Cancelled.")); return; }
    if (!TripoSGPredictor::encoderPresent() || !TripoSGPredictor::modelsPresent(false)) {
        abort(tr("TripoSG models (including the VAE encoder) are not installed."));
        return;
    }

    MeshVariants::Options mo;
    mo.count = qBound(1, count, 16);
    mo.strength = float(qBound(0.05, strength, 1.0));
    mo.seed = unsigned(seed);
    mo.steps = qBound(2, steps, 100);
    mo.resolution = qBound(64, resolution, 384);
    if (!region.isEmpty()) {
        const QString re = MeshVariants::parseRegion(region, job->srcV, mo.regionBox);
        if (!re.isEmpty()) { abort(re); return; }
    }

    float minX = 1e30f, maxX = -1e30f;
    for (size_t i = 0; i + 2 < job->srcV.size(); i += 3) { minX = std::min(minX, job->srcV[i]); maxX = std::max(maxX, job->srcV[i]); }
    const float pitch = std::max(0.01f, (maxX - minX) * 1.25f);

    m_label = tr("Encoding mesh…");
    emit busyChanged();
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
        QStringLiteral("Variants count=%1 strength=%2").arg(mo.count).arg(mo.strength));

    QPointer<VariantsController> self(this);
    std::thread([self, job, mo, baseName, pitch]() {
        auto made = std::make_shared<int>(0);
        const QString e = MeshVariants::generate(
            job->srcV, job->srcF, mo, QImage(),
            [&](int k, MeshGenPredictor::Result&& r) {
                if (!self) return false;
                for (size_t v = 0; v + 2 < r.positions.size(); v += 3) { r.positions[v] = -r.positions[v]; r.positions[v+2] = -r.positions[v+2]; }
                r.bakeTripoSROrientation = false;
                r.nodeScale = 1.0f;
                auto res = std::make_shared<MeshGenPredictor::Result>(std::move(r));
                QMetaObject::invokeMethod(self, [self, res, baseName, k, pitch, made]() {
                    if (!self) return;
                    Ogre::SceneNode* node = MeshGenBuilder::buildSceneNode(
                        *res, QStringLiteral("%1_var%2").arg(baseName).arg(k + 1, 2, 10, QChar('0')), {});
                    if (node) { node->translate(Ogre::Vector3(pitch * float(k + 1), 0, 0)); ++*made; }
                }, Qt::QueuedConnection);
                return true;
            },
            [&](int k, int n, MeshGenPredictor::Stage st, int done, int total) {
                if (!self) return false;
                const double f = (double(k) + double(done) / std::max(1, total)) / std::max(1, n);
                const QString label = QObject::tr("Variant %1 of %2").arg(k + 1).arg(n);
                QMetaObject::invokeMethod(self, [self, f, label]() {
                    if (!self) return;
                    self->m_fraction = f; self->m_label = label; emit self->busyChanged(); }, Qt::QueuedConnection);
                return !self->m_cancel.load();
            });
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, e, made, mo]() {
            if (!self) return;
            self->m_busy = false; self->m_label.clear(); emit self->busyChanged();
            if (!e.isEmpty()) emit self->finished(e == QLatin1String("cancelled") ? tr("Cancelled.") : e, e != QLatin1String("cancelled"));
            else emit self->finished(tr("Added %1 variant(s) next to the original. Use Wrap to Target to give one the original's rig.").arg(mo.count), false);
        }, Qt::QueuedConnection);
    }).detach();
}

void VariantsController::enhance(int seed, int steps, int resolution)
{
    if (m_busy) return;
    Ogre::Entity* src = selectedEntity();
    if (!src) { emit finished(tr("Select exactly one mesh."), true); return; }
    if (!TripoSGPredictor::isAvailable()) { emit finished(tr("Enhance needs an ONNX build."), true); return; }

    auto job = std::make_shared<MeshWrapScene::Job>();
    QString err;
    if (!MeshWrapScene::prepareSource(src, *job, &err)) { emit finished(err, true); return; }
    // The reference render and the model downloads both need the main thread. Downloads pump events,
    // so mark busy first and use only copied source data afterwards.
    const QImage ref = MeshWrapScene::renderFrontView(src, 512, &err);
    if (ref.isNull()) { emit finished(tr("Could not render a reference image: %1").arg(err), true); return; }
    const QString baseName = QString::fromStdString(job->sourceName);
    m_cancel = false; m_busy = true; m_fraction = 0; m_label = tr("Preparing models…");
    emit busyChanged();
    if (!TripoSGPredictor::detailModelsPresent()) TripoSGPredictor::ensureDetailModelsBlocking([this]() { return m_cancel.load(); });
    if (m_cancel) { m_busy = false; m_label.clear(); emit busyChanged(); emit finished(tr("Cancelled."), false); return; }
    if (!TripoSGPredictor::detailModelsPresent()) {
        m_busy = false; m_label.clear(); emit busyChanged();
        emit finished(tr("The DetailGen3D models are not installed (they download on first use, about 3.6 GB)."), true);
        return;
    }

    MeshVariants::EnhanceOptions eo;
    eo.seed = unsigned(seed);
    eo.steps = qBound(1, steps, 100);
    eo.resolution = qBound(64, resolution, 512);

    float minX = 1e30f, maxX = -1e30f;
    for (size_t i = 0; i + 2 < job->srcV.size(); i += 3) { minX = std::min(minX, job->srcV[i]); maxX = std::max(maxX, job->srcV[i]); }
    const float pitch = std::max(0.01f, (maxX - minX) * 1.25f);

    m_label = tr("Encoding mesh…");
    emit busyChanged();
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"), QStringLiteral("Enhance steps=%1").arg(eo.steps));

    QPointer<VariantsController> self(this);
    std::thread([self, job, eo, baseName, pitch, ref]() {
        auto res = std::make_shared<MeshGenPredictor::Result>();
        const QString e = MeshVariants::enhance(
            job->srcV, job->srcF, eo, ref, *res,
            [&](int, int, MeshGenPredictor::Stage st, int done, int total) {
                if (!self) return false;
                const char* name = st == MeshGenPredictor::Stage::Encode ? "Encoding" : st == MeshGenPredictor::Stage::Denoise ? "Adding detail"
                                 : st == MeshGenPredictor::Stage::Decode ? "Extracting surface" : "Refining";
                const double f = double(done) / std::max(1, total);
                const QString label = QObject::tr(name);
                QMetaObject::invokeMethod(self, [self, f, label]() {
                    if (!self) return;
                    self->m_fraction = f; self->m_label = label; emit self->busyChanged(); }, Qt::QueuedConnection);
                return !self->m_cancel.load();
            });
        if (!self) return;
        if (e.isEmpty()) {
            for (size_t v = 0; v + 2 < res->positions.size(); v += 3) { res->positions[v] = -res->positions[v]; res->positions[v+2] = -res->positions[v+2]; }
            res->bakeTripoSROrientation = false;
            res->nodeScale = 1.0f;
        }
        QMetaObject::invokeMethod(self, [self, e, res, baseName, pitch]() {
            if (!self) return;
            self->m_busy = false; self->m_label.clear(); emit self->busyChanged();
            if (!e.isEmpty()) { emit self->finished(e == QLatin1String("cancelled") ? tr("Cancelled.") : e, e != QLatin1String("cancelled")); return; }
            if (self->m_cancel) { emit self->finished(tr("Cancelled."), false); return; }   // cancelled during the last chunk
            Ogre::SceneNode* node = MeshGenBuilder::buildSceneNode(*res, baseName + QStringLiteral("_enhanced"), {});
            if (!node) { emit self->finished(tr("Could not build the enhanced mesh."), true); return; }
            node->translate(Ogre::Vector3(pitch, 0, 0));
            emit self->finished(tr("Added the enhanced mesh next to the original (geometry only)."), false);
        }, Qt::QueuedConnection);
    }).detach();
}
