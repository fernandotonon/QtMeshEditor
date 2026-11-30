#include "EnvelopeController.h"
#include "SkinWeightController.h"

#include "AnimationControlController.h"
#include "Manager.h"
#include "SelectionSet.h"
#include "SentryReporter.h"
#include "SkinWeights.h"
#include "UndoManager.h"
#include "commands/ComputeSkinWeightsCommand.h"
#include "commands/EnvelopeDocCommand.h"

#include <OgreBone.h>
#include <OgreEntity.h>
#include <OgreManualObject.h>
#include <OgreMaterialManager.h>
#include <OgreMesh.h>
#include <OgreSceneManager.h>
#include <OgreSceneNode.h>
#include <OgreSkeleton.h>
#include <OgreStringConverter.h>
#include <OgreSubMesh.h>
#include <OgreTechnique.h>

#include <QQmlEngine>

#include <algorithm>
#include <cmath>

namespace {

constexpr int kCapsuleSides = 12;
constexpr int kCapsuleRings = 4;
constexpr float kTwoPi = 6.28318530717958647692f;

Ogre::Vector3 lerp(const Ogre::Vector3& a, const Ogre::Vector3& b, float t)
{
    return a + (b - a) * t;
}

void orthoBasis(const Ogre::Vector3& axis, Ogre::Vector3& u, Ogre::Vector3& v)
{
    Ogre::Vector3 n = axis;
    if (n.squaredLength() < 1e-12f) n = Ogre::Vector3::UNIT_Y;
    n.normalise();
    Ogre::Vector3 ref = (std::abs(n.y) < 0.9f) ? Ogre::Vector3::UNIT_Y
                                               : Ogre::Vector3::UNIT_X;
    u = n.crossProduct(ref);
    u.normalise();
    v = n.crossProduct(u);
}

} // namespace

EnvelopeController* EnvelopeController::m_pSingleton = nullptr;

EnvelopeController* EnvelopeController::instance()
{
    if (!m_pSingleton)
        m_pSingleton = new EnvelopeController();
    m_pSingleton->bindSignals();
    return m_pSingleton;
}

EnvelopeController* EnvelopeController::qmlInstance(QQmlEngine* engine, QJSEngine*)
{
    auto* inst = instance();
    QQmlEngine::setObjectOwnership(inst, QQmlEngine::CppOwnership);
    Q_UNUSED(engine);
    return inst;
}

void EnvelopeController::kill()
{
    if (!m_pSingleton) return;
    m_pSingleton->destroyOverlay();
    delete m_pSingleton;
    m_pSingleton = nullptr;
}

EnvelopeController::EnvelopeController(QObject* parent)
    : QObject(parent)
{
    m_overlayTimer.setInterval(33);
    connect(&m_overlayTimer, &QTimer::timeout, this, &EnvelopeController::updateOverlay);
}

EnvelopeController::~EnvelopeController()
{
    destroyOverlay();
}

void EnvelopeController::bindSignals()
{
    if (!m_selBound) {
        if (auto* sel = SelectionSet::getSingleton()) {
            connect(sel, &SelectionSet::selectionChanged,
                    this, [this]() {
                        emit selectionChanged();
                        emit envelopeChanged();
                        if (m_enabled && m_showCapsules) rebuildOverlay();
                        else destroyOverlay();
                    });
            m_selBound = true;
        }
    }
    if (!m_mgrBound) {
        if (auto* mgr = Manager::getSingletonPtr()) {
            connect(mgr, &Manager::sceneNodeDestroyed, this,
                    [this](Ogre::SceneNode* const& node) { forgetNode(node); });
            connect(mgr, &Manager::sceneClearing, this, [this]() {
                destroyOverlay();
                m_docs.clear();
                m_painted.clear();
                emit envelopeChanged();
            });
            m_mgrBound = true;
        }
    }
    if (!m_animBound) {
        if (auto* anim = AnimationControlController::instance()) {
            connect(anim, &AnimationControlController::boneListChanged,
                    this, [this]() {
                        emit envelopeChanged();
                        if (m_enabled && m_showCapsules) rebuildOverlay();
                    });
            m_animBound = true;
        }
    }
}

void EnvelopeController::forgetNode(Ogre::SceneNode* node)
{
    if (!node) return;
    bool changed = false;
    for (auto* obj : node->getAttachedObjects()) {
        if (!obj || obj->getMovableType() != "Entity") continue;
        auto* ent = static_cast<Ogre::Entity*>(obj);
        if (ent == m_overlayEntity) destroyOverlay();
        changed = m_docs.remove(ent) > 0 || changed;
        changed = m_painted.remove(ent) > 0 || changed;
    }
    if (changed) emit envelopeChanged();
}

void EnvelopeController::note(const QString& category, const QString& message) const
{
    SentryReporter::addBreadcrumb(category, message);
}

void EnvelopeController::setStatus(const QString& s)
{
    if (m_status == s) return;
    m_status = s;
    emit envelopeChanged();
}

Ogre::Entity* EnvelopeController::selectedEntity() const
{
    if (auto* anim = AnimationControlController::instance()) {
        if (Ogre::Entity* e = anim->selectedEntity())
            return e;
    }
    auto* sel = SelectionSet::getSingleton();
    if (!sel) return nullptr;
    const auto ents = sel->getResolvedEntities();
    return ents.isEmpty() ? nullptr : ents.first();
}

QString EnvelopeController::selectedBoneName() const
{
    auto* anim = AnimationControlController::instance();
    return anim ? anim->selectedBone() : QString();
}

bool EnvelopeController::hasSkinnedSelection() const
{
    Ogre::Entity* e = selectedEntity();
    return e && e->getMesh() && e->getMesh()->getSkeleton();
}

bool EnvelopeController::hasBone() const
{
    return hasSkinnedSelection() && !selectedBoneName().isEmpty();
}

EnvelopeWeights::Document EnvelopeController::documentFor(Ogre::Entity* entity) const
{
    if (!entity) return {};
    return m_docs.value(entity);
}

EnvelopeWeights::Document* EnvelopeController::mutableDoc(Ogre::Entity* entity)
{
    if (!entity) return nullptr;
    return &m_docs[entity];
}

void EnvelopeController::applyDocument(const QString& entityName,
                                       const EnvelopeWeights::Document& doc)
{
    Ogre::Entity* match = nullptr;
    if (auto* mgr = Manager::getSingletonPtr()) {
        for (Ogre::SceneNode* node : mgr->getSceneNodes()) {
            if (!node) continue;
            for (unsigned short i = 0; i < node->numAttachedObjects(); ++i) {
                auto* obj = node->getAttachedObject(i);
                if (!obj || obj->getMovableType() != "Entity") continue;
                auto* ent = static_cast<Ogre::Entity*>(obj);
                if (QString::fromStdString(ent->getName()) == entityName) {
                    match = ent;
                    break;
                }
            }
            if (match) break;
        }
    }
    if (!match) return;   // never retarget the document onto whatever is selected
    m_docs.insert(match, doc);
    emit envelopeChanged();
    if (m_enabled && m_showCapsules) rebuildOverlay();
}

void EnvelopeController::commitDoc(Ogre::Entity* entity,
                                   EnvelopeWeights::Document before,
                                   EnvelopeWeights::Document after,
                                   const QString& text)
{
    if (!entity) return;
    m_docs.insert(entity, after);
    emit envelopeChanged();
    if (m_enabled && m_showCapsules) rebuildOverlay();
    auto* cmd = new EnvelopeDocCommand(
        QString::fromStdString(entity->getName()),
        std::move(before), std::move(after), text);
    UndoManager::getSingleton()->push(cmd);
}

void EnvelopeController::setEnabled(bool on)
{
    if (m_enabled == on) return;
    m_enabled = on;
    note(QStringLiteral("scene.skel.envelope.toggle"),
         on ? QStringLiteral("enabled") : QStringLiteral("disabled"));
    if (on && m_showCapsules) {
        rebuildOverlay();
        m_overlayTimer.start();
    } else {
        destroyOverlay();
        m_overlayTimer.stop();
    }
    emit envelopeChanged();
}

void EnvelopeController::setPreservePaint(bool on)
{
    if (m_preservePaint == on) return;
    m_preservePaint = on;
    note(QStringLiteral("scene.skel.envelope.mode"),
         on ? QStringLiteral("envelope+paint") : QStringLiteral("envelope-only"));
    emit envelopeChanged();
}

void EnvelopeController::setShowCapsules(bool on)
{
    if (m_showCapsules == on) return;
    m_showCapsules = on;
    note(QStringLiteral("scene.skel.envelope.viz"),
         on ? QStringLiteral("show") : QStringLiteral("hide"));
    if (m_enabled && on) {
        rebuildOverlay();
        m_overlayTimer.start();
    } else {
        destroyOverlay();
        if (!m_enabled) m_overlayTimer.stop();
    }
    emit envelopeChanged();
}

int EnvelopeController::falloffIndex() const
{
    Ogre::Entity* e = selectedEntity();
    if (!e) return 1;
    const auto doc = m_docs.value(e);
    return static_cast<int>(doc.falloff);
}

int EnvelopeController::maxInfluences() const
{
    Ogre::Entity* e = selectedEntity();
    if (!e) return 4;
    return m_docs.value(e).maxInfluences;
}

double EnvelopeController::headRadius() const
{
    Ogre::Entity* e = selectedEntity();
    const QString bone = selectedBoneName();
    if (!e || bone.isEmpty()) return 0.05;
    return EnvelopeWeights::boneOrDefault(m_docs.value(e), bone).headRadius;
}

double EnvelopeController::tailRadius() const
{
    Ogre::Entity* e = selectedEntity();
    const QString bone = selectedBoneName();
    if (!e || bone.isEmpty()) return 0.05;
    return EnvelopeWeights::boneOrDefault(m_docs.value(e), bone).tailRadius;
}

double EnvelopeController::outerRadius() const
{
    Ogre::Entity* e = selectedEntity();
    const QString bone = selectedBoneName();
    if (!e || bone.isEmpty()) return 0.15;
    return EnvelopeWeights::boneOrDefault(m_docs.value(e), bone).outerRadius;
}

int EnvelopeController::paintedVertexCount() const
{
    Ogre::Entity* e = selectedEntity();
    if (!e) return 0;
    const auto it = m_painted.constFind(e);
    if (it == m_painted.constEnd()) return 0;
    int n = 0;
    for (std::uint8_t v : *it) if (v) ++n;
    return n;
}

void EnvelopeController::setFalloffIndex(int index)
{
    Ogre::Entity* e = selectedEntity();
    if (!e) return;
    auto before = m_docs.value(e);
    auto after = before;
    after.falloff = static_cast<EnvelopeWeights::Falloff>(std::clamp(index, 0, 2));
    if (after.falloff == before.falloff) return;
    note(QStringLiteral("scene.skel.envelope.falloff"),
         EnvelopeWeights::falloffId(after.falloff));
    commitDoc(e, std::move(before), std::move(after),
              QStringLiteral("Set Envelope Falloff"));
}

void EnvelopeController::setMaxInfluences(int n)
{
    Ogre::Entity* e = selectedEntity();
    if (!e) return;
    auto before = m_docs.value(e);
    auto after = before;
    after.maxInfluences = std::clamp(n, 1, 8);
    if (after.maxInfluences == before.maxInfluences) return;
    note(QStringLiteral("scene.skel.envelope.max_inf"),
         QString::number(after.maxInfluences));
    commitDoc(e, std::move(before), std::move(after),
              QStringLiteral("Set Envelope Max Influences"));
}

void EnvelopeController::setHeadRadius(double v)
{
    Ogre::Entity* e = selectedEntity();
    const QString bone = selectedBoneName();
    if (!e || bone.isEmpty()) return;
    v = std::max(0.0, v);
    auto before = m_docs.value(e);
    auto after = before;
    auto env = EnvelopeWeights::boneOrDefault(after, bone);
    if (std::abs(env.headRadius - v) < 1e-9) return;
    env.headRadius = v;
    env.outerRadius = std::max(env.outerRadius, std::max(env.headRadius, env.tailRadius));
    after.bones.insert(bone, env);
    note(QStringLiteral("scene.skel.envelope.edit"),
         QStringLiteral("head %1=%2").arg(bone).arg(v));
    commitDoc(e, std::move(before), std::move(after),
              QStringLiteral("Edit Envelope Head Radius"));
}

void EnvelopeController::setTailRadius(double v)
{
    Ogre::Entity* e = selectedEntity();
    const QString bone = selectedBoneName();
    if (!e || bone.isEmpty()) return;
    v = std::max(0.0, v);
    auto before = m_docs.value(e);
    auto after = before;
    auto env = EnvelopeWeights::boneOrDefault(after, bone);
    if (std::abs(env.tailRadius - v) < 1e-9) return;
    env.tailRadius = v;
    env.outerRadius = std::max(env.outerRadius, std::max(env.headRadius, env.tailRadius));
    after.bones.insert(bone, env);
    note(QStringLiteral("scene.skel.envelope.edit"),
         QStringLiteral("tail %1=%2").arg(bone).arg(v));
    commitDoc(e, std::move(before), std::move(after),
              QStringLiteral("Edit Envelope Tail Radius"));
}

void EnvelopeController::setOuterRadius(double v)
{
    Ogre::Entity* e = selectedEntity();
    const QString bone = selectedBoneName();
    if (!e || bone.isEmpty()) return;
    v = std::max(0.0, v);
    auto before = m_docs.value(e);
    auto after = before;
    auto env = EnvelopeWeights::boneOrDefault(after, bone);
    if (std::abs(env.outerRadius - v) < 1e-9) return;
    env.outerRadius = std::max(v, std::max(env.headRadius, env.tailRadius));
    after.bones.insert(bone, env);
    note(QStringLiteral("scene.skel.envelope.edit"),
         QStringLiteral("outer %1=%2").arg(bone).arg(env.outerRadius));
    commitDoc(e, std::move(before), std::move(after),
              QStringLiteral("Edit Envelope Outer Radius"));
}

bool EnvelopeController::extractMeshLocals(
    Ogre::Entity* entity,
    std::vector<float>* positions,
    std::vector<EnvelopeWeights::BoneSegment>* bones,
    QStringList* boneNames,
    QString* error) const
{
    if (!entity || !positions || !bones || !boneNames) {
        if (error) *error = QStringLiteral("null args");
        return false;
    }
    SkinWeightsOptions opts;
    opts.skipUnweightedBones = false;
    SkinWeights::ComputeJob job;
    QString err;
    if (!SkinWeights::prepareJob(entity, opts, SkinWeights::Algorithm::Envelope,
                                 job, &err)) {
        if (error) *error = err;
        return false;
    }
    *positions = std::move(job.positions);
    bones->clear();
    bones->reserve(job.bones.size());
    for (const auto& b : job.bones) {
        bones->push_back({ b.headX, b.headY, b.headZ, b.tailX, b.tailY, b.tailZ });
    }
    *boneNames = job.boneNames;
    return true;
}

bool EnvelopeController::autoFitSelected()
{
    Ogre::Entity* e = selectedEntity();
    if (!e) {
        emit error(QStringLiteral("No skinned mesh selected."));
        return false;
    }
    std::vector<float> positions;
    std::vector<EnvelopeWeights::BoneSegment> bones;
    QStringList boneNames;
    QString err;
    if (!extractMeshLocals(e, &positions, &bones, &boneNames, &err)) {
        emit error(err);
        setStatus(err);
        return false;
    }
    auto before = m_docs.value(e);
    auto after = before;
    const int vertCount = static_cast<int>(positions.size() / 3);
    if (!EnvelopeWeights::autoFitDocument(positions.data(), vertCount,
                                          bones, boneNames, &after)) {
        const auto msg = QStringLiteral("Auto-fit found no nearby vertices.");
        emit error(msg);
        setStatus(msg);
        return false;
    }
    note(QStringLiteral("scene.skel.envelope.autofit"),
         QStringLiteral("bones=%1 verts=%2").arg(boneNames.size()).arg(vertCount));
    commitDoc(e, std::move(before), std::move(after),
              QStringLiteral("Auto-Fit Bone Envelopes"));
    setStatus(QStringLiteral("Auto-fit %1 bones.").arg(boneNames.size()));
    return true;
}

void EnvelopeController::ensurePaintedMask(Ogre::Entity* entity, int vertexCount)
{
    if (!entity || vertexCount < 1) return;
    auto& mask = m_painted[entity];
    if (static_cast<int>(mask.size()) != vertexCount)
        mask.assign(static_cast<size_t>(vertexCount), 0);
}

const std::uint8_t* EnvelopeController::paintedMaskFor(Ogre::Entity* entity,
                                                       int vertexCount)
{
    if (!m_preservePaint || !entity) return nullptr;
    ensurePaintedMask(entity, vertexCount);
    const auto it = m_painted.constFind(entity);
    if (it == m_painted.constEnd() || it->empty()) return nullptr;
    bool any = false;
    for (std::uint8_t v : *it) {
        if (v) { any = true; break; }
    }
    if (!any) return nullptr;
    m_applyMaskScratch = *it;
    return m_applyMaskScratch.data();
}

void EnvelopeController::markPaintedNear(Ogre::Entity* entity,
                                         const double center[3],
                                         double radius)
{
    if (!entity || !center || radius <= 0.0 || !m_preservePaint) return;
    std::vector<float> positions;
    std::vector<EnvelopeWeights::BoneSegment> bones;
    QStringList boneNames;
    QString err;
    if (!extractMeshLocals(entity, &positions, &bones, &boneNames, &err))
        return;
    const int n = static_cast<int>(positions.size() / 3);
    ensurePaintedMask(entity, n);
    auto& mask = m_painted[entity];
    const double r2 = radius * radius;
    int marked = 0;
    for (int i = 0; i < n; ++i) {
        const float* p = positions.data() + 3 * i;
        const double dx = p[0] - center[0];
        const double dy = p[1] - center[1];
        const double dz = p[2] - center[2];
        if (dx * dx + dy * dy + dz * dz <= r2) {
            if (!mask[static_cast<size_t>(i)]) ++marked;
            mask[static_cast<size_t>(i)] = 1;
        }
    }
    if (marked > 0) emit envelopeChanged();
}

void EnvelopeController::markPaintedIndices(Ogre::Entity* entity,
                                            const std::vector<int>& indices, int vertexCount)
{
    if (!entity || !m_preservePaint || indices.empty()) return;
    ensurePaintedMask(entity, vertexCount);
    auto& mask = m_painted[entity];
    bool changed = false;
    for (const int i : indices)
        if (i >= 0 && i < vertexCount && !mask[static_cast<size_t>(i)]) { mask[static_cast<size_t>(i)] = 1; changed = true; }
    if (changed) emit envelopeChanged();
}

std::vector<std::uint8_t> EnvelopeController::paintedSnapshot(Ogre::Entity* entity) const
{
    const auto it = m_painted.constFind(entity);
    return it == m_painted.constEnd() ? std::vector<std::uint8_t>() : *it;
}

void EnvelopeController::applyPaintedMask(const QString& entityName,
                                          const std::vector<std::uint8_t>& mask)
{
    Ogre::Entity* match = nullptr;
    if (auto* mgr = Manager::getSingletonPtr()) {
        for (Ogre::SceneNode* node : mgr->getSceneNodes()) {
            if (!node) continue;
            for (unsigned short i = 0; i < node->numAttachedObjects(); ++i) {
                auto* obj = node->getAttachedObject(i);
                if (obj && obj->getMovableType() == "Entity"
                    && QString::fromStdString(obj->getName()) == entityName)
                    match = static_cast<Ogre::Entity*>(obj);
            }
        }
    }
    if (!match) return;
    if (mask.empty()) m_painted.remove(match); else m_painted.insert(match, mask);
    emit envelopeChanged();
}

void EnvelopeController::clearPaintedMask()
{
    Ogre::Entity* e = selectedEntity();
    if (!e) return;
    if (m_painted.remove(e) > 0) {
        note(QStringLiteral("scene.skel.envelope.paint_clear"),
             QString::fromStdString(e->getName()));
        emit envelopeChanged();
        setStatus(QStringLiteral("Cleared painted overrides."));
    }
}

QVariantMap EnvelopeController::applyToWeights()
{
    QVariantMap result;
    Ogre::Entity* e = selectedEntity();
    if (!e || !e->getMesh() || !e->getMesh()->getSkeleton()) {
        const auto msg = QStringLiteral("No skinned mesh selected.");
        emit error(msg);
        result[QStringLiteral("applied")] = false;
        result[QStringLiteral("error")] = msg;
        return result;
    }

    std::vector<float> positions;
    std::vector<EnvelopeWeights::BoneSegment> bones;
    QStringList boneNames;
    QString err;
    if (!extractMeshLocals(e, &positions, &bones, &boneNames, &err)) {
        emit error(err);
        result[QStringLiteral("applied")] = false;
        result[QStringLiteral("error")] = err;
        return result;
    }

    const auto doc = m_docs.value(e);
    SkinWeightsOptions opts;
    opts.maxInfluencesPerVertex = doc.maxInfluences;
    // Replace unpainted verts; paintedMask (when set) restores + locks
    // brushed verts inside runJob's Envelope branch.
    opts.replaceExisting = true;
    opts.smoothIterations = 0; // envelopes are already smooth; don't blur paint locks
    opts.envelopeFalloff = static_cast<int>(doc.falloff);
    opts.envelopes.resize(bones.size());
    for (size_t i = 0; i < bones.size(); ++i) {
        const auto env = EnvelopeWeights::boneOrDefault(
            doc, boneNames.at(static_cast<int>(i)));
        opts.envelopes[i] = { env.headRadius, env.tailRadius, env.outerRadius };
    }
    const int vertCount = static_cast<int>(positions.size() / 3);
    opts.paintedMask = paintedMaskFor(e, vertCount);

    note(QStringLiteral("scene.skel.envelope.apply"),
         QStringLiteral("entity=%1 bones=%2 painted=%3 falloff=%4")
             .arg(QString::fromStdString(e->getName()))
             .arg(boneNames.size())
             .arg(opts.paintedMask ? paintedVertexCount() : 0)
             .arg(EnvelopeWeights::falloffId(doc.falloff)));

    SkinWeightsReport report;
    try {
        auto* cmd = new ComputeSkinWeightsCommand(
            e->getName(), opts, SkinWeights::Algorithm::Envelope);
        UndoManager::getSingleton()->push(cmd);
        report = cmd->report();
    } catch (const Ogre::Exception& ex) {
        const auto msg = QString::fromStdString(ex.getFullDescription());
        emit error(msg);
        result[QStringLiteral("applied")] = false;
        result[QStringLiteral("error")] = msg;
        return result;
    }

    result[QStringLiteral("applied")] = report.applied;
    result[QStringLiteral("totalVerticesProcessed")] = report.totalVerticesProcessed;
    result[QStringLiteral("totalAssignmentsAfter")] = report.totalAssignmentsAfter;
    result[QStringLiteral("algorithmUsed")] = report.algorithmUsed;
    if (report.applied) {
        // The command rewrote the weights; drop the brush controller's cached copy.
        if (auto* wc = SkinWeightController::instance()) wc->invalidateSession();
        setStatus(QStringLiteral("Applied envelopes (%1 verts, %2 assignments).")
                      .arg(report.totalVerticesProcessed)
                      .arg(report.totalAssignmentsAfter));
        note(QStringLiteral("scene.skel.envelope.apply.done"),
             QStringLiteral("verts=%1").arg(report.totalVerticesProcessed));
    } else {
        const QString msg = report.error.isEmpty()
            ? QStringLiteral("Envelope apply failed")
            : report.error;
        emit error(msg);
        result[QStringLiteral("error")] = msg;
        setStatus(msg);
    }
    return result;
}

bool EnvelopeController::fillSkinOptions(Ogre::Entity* e, SkinWeightsOptions& opts)
{
    std::vector<float> positions;
    std::vector<EnvelopeWeights::BoneSegment> bones;
    QStringList boneNames;
    QString err;
    if (!e || !extractMeshLocals(e, &positions, &bones, &boneNames, &err)) return false;
    const auto doc = m_docs.value(e);
    opts.maxInfluencesPerVertex = doc.maxInfluences;
    opts.smoothIterations = 0;
    opts.envelopeFalloff = static_cast<int>(doc.falloff);
    opts.envelopes.resize(bones.size());
    for (size_t i = 0; i < bones.size(); ++i) {
        const auto env = EnvelopeWeights::boneOrDefault(doc, boneNames.at(static_cast<int>(i)));
        opts.envelopes[i] = { env.headRadius, env.tailRadius, env.outerRadius };
    }
    opts.paintedMask = paintedMaskFor(e, static_cast<int>(positions.size() / 3));
    return true;
}

QVariantMap EnvelopeController::resetPaintedToEnvelope()
{
    // ONE undo step: the mask clear + the re-bake.
    Ogre::Entity* e = selectedEntity();
    const std::vector<std::uint8_t> before = paintedSnapshot(e);
    auto* stack = UndoManager::getSingleton()->stack();
    stack->beginMacro(QStringLiteral("Reset painted weights to envelope"));
    if (e && !before.empty())
        UndoManager::getSingleton()->push(new EnvelopePaintMaskCommand(
            QString::fromStdString(e->getName()), before, {}, QStringLiteral("Clear painted mask")));
    clearPaintedMask();
    // Temporarily force envelope-only fill of everything.
    const bool prev = m_preservePaint;
    m_preservePaint = false;
    auto result = applyToWeights();
    m_preservePaint = prev;
    stack->endMacro();
    note(QStringLiteral("scene.skel.envelope.reset"),
         QStringLiteral("reset painted to envelope"));
    return result;
}

// ── Capsule overlay ──────────────────────────────────────────────────

void EnvelopeController::ensureMaterials()
{
    auto ensure = [](const Ogre::String& name, float r, float g, float b, float a) {
        auto mat = Ogre::MaterialManager::getSingleton().getByName(
            name, Ogre::ResourceGroupManager::INTERNAL_RESOURCE_GROUP_NAME);
        if (mat) return;
        mat = Ogre::MaterialManager::getSingleton().create(
            name, Ogre::ResourceGroupManager::INTERNAL_RESOURCE_GROUP_NAME);
        Ogre::Pass* p = mat->getTechnique(0)->getPass(0);
        p->setLightingEnabled(false);
        p->setSceneBlending(Ogre::SBT_TRANSPARENT_ALPHA);
        p->setDepthWriteEnabled(false);
        p->setCullingMode(Ogre::CULL_NONE);
        p->setDiffuse(r, g, b, a);
        p->setAmbient(r, g, b);
        p->setSelfIllumination(r, g, b);
        p->setVertexColourTracking(Ogre::TVC_NONE);
    };
    ensure("QME/EnvelopeInner", 0.25f, 0.85f, 1.0f, 0.35f);
    ensure("QME/EnvelopeOuter", 1.0f, 0.55f, 0.15f, 0.18f);
}

void EnvelopeController::drawCapsule(Ogre::ManualObject* mo,
                                     const EnvelopeWeights::BoneSegment& seg,
                                     double headR, double tailR, double outerR,
                                     bool outerPass) const
{
    const Ogre::Vector3 head(static_cast<float>(seg.headX),
                             static_cast<float>(seg.headY),
                             static_cast<float>(seg.headZ));
    const Ogre::Vector3 tail(static_cast<float>(seg.tailX),
                             static_cast<float>(seg.tailY),
                             static_cast<float>(seg.tailZ));
    Ogre::Vector3 axis = tail - head;
    float len = axis.length();
    if (len < 1e-5f) {
        // Degenerate leaf — draw a sphere at the joint.
        axis = Ogre::Vector3::UNIT_Y;
        len = 1e-4f;
    }
    Ogre::Vector3 u, v;
    orthoBasis(axis, u, v);
    const float headRadius = static_cast<float>(outerPass ? outerR : headR);
    const float tailRadius = static_cast<float>(outerPass ? outerR : tailR);

    const Ogre::String mat = outerPass ? "QME/EnvelopeOuter" : "QME/EnvelopeInner";
    mo->begin(mat, Ogre::RenderOperation::OT_LINE_LIST);

    // Longitudinal rings along the bone.
    for (int ring = 0; ring <= kCapsuleRings; ++ring) {
        const float t = static_cast<float>(ring) / kCapsuleRings;
        const Ogre::Vector3 c = lerp(head, tail, t);
        const float radius = headRadius * (1.f - t) + tailRadius * t;
        Ogre::Vector3 prev;
        for (int s = 0; s <= kCapsuleSides; ++s) {
            const float a = static_cast<float>(s) / kCapsuleSides * kTwoPi;
            const Ogre::Vector3 p = c + (u * std::cos(a) + v * std::sin(a)) * radius;
            if (s > 0) {
                mo->position(prev);
                mo->position(p);
            }
            prev = p;
        }
    }
    // Spine lines connecting head→tail around the capsule.
    for (int s = 0; s < kCapsuleSides; s += 2) {
        const float a = static_cast<float>(s) / kCapsuleSides * kTwoPi;
        const Ogre::Vector3 dir = u * std::cos(a) + v * std::sin(a);
        mo->position(head + dir * headRadius);
        mo->position(tail + dir * tailRadius);
    }
    mo->end();
}

void EnvelopeController::destroyOverlay()
{
    if (!m_overlay && !m_overlayNode) {
        m_overlayEntity = nullptr;
        return;
    }
    auto* mgr = Manager::getSingletonPtr();
    Ogre::SceneManager* scene = mgr ? mgr->getSceneMgr() : nullptr;
    if (scene) {
        if (m_overlay) {
            if (m_overlayNode) m_overlayNode->detachObject(m_overlay);
            scene->destroyManualObject(m_overlay);
        }
        if (m_overlayNode) {
            if (m_overlayNode->getParent())
                m_overlayNode->getParent()->removeChild(m_overlayNode);
            scene->destroySceneNode(m_overlayNode);
        }
    }
    m_overlay = nullptr;
    m_overlayNode = nullptr;
    m_overlayEntity = nullptr;
}

void EnvelopeController::rebuildOverlay()
{
    destroyOverlay();
    if (!m_enabled || !m_showCapsules) return;
    Ogre::Entity* e = selectedEntity();
    if (!e || !e->getParentSceneNode()) return;
    auto* mgr = Manager::getSingletonPtr();
    Ogre::SceneManager* scene = mgr ? mgr->getSceneMgr() : nullptr;
    if (!scene) return;

    ensureMaterials();

    std::vector<float> positions;
    std::vector<EnvelopeWeights::BoneSegment> bones;
    QStringList boneNames;
    QString err;
    if (!extractMeshLocals(e, &positions, &bones, &boneNames, &err))
        return;

    const auto doc = m_docs.value(e);
    const QString selected = selectedBoneName();

    static int s_id = 0;
    const Ogre::String moName = "QME_EnvelopeOverlay_" + Ogre::StringConverter::toString(++s_id);
    m_overlay = scene->createManualObject(moName);
    m_overlay->setDynamic(true);
    m_overlay->setCastShadows(false);
    m_overlay->setRenderQueueGroup(Ogre::RENDER_QUEUE_OVERLAY);

    for (size_t i = 0; i < bones.size(); ++i) {
        const QString name = boneNames.at(static_cast<int>(i));
        // When a bone is selected, draw only that bone's capsules to keep
        // the viewport readable on dense humanoid rigs.
        if (!selected.isEmpty() && name != selected) continue;
        const auto env = EnvelopeWeights::boneOrDefault(doc, name);
        drawCapsule(m_overlay, bones[i], env.headRadius, env.tailRadius,
                    env.outerRadius, /*outerPass=*/true);
        drawCapsule(m_overlay, bones[i], env.headRadius, env.tailRadius,
                    env.outerRadius, /*outerPass=*/false);
    }

    m_overlayNode = scene->createSceneNode(moName + "_node");
    // Bone segments are entity-local; parent the overlay to the entity's node so
    // it follows the node's position/rotation/scale.
    if (Ogre::SceneNode* host = e->getParentSceneNode()) host->addChild(m_overlayNode);
    else scene->getRootSceneNode()->addChild(m_overlayNode);
    m_overlayNode->attachObject(m_overlay);
    m_overlayEntity = e;
    if (!m_overlayTimer.isActive()) m_overlayTimer.start();
}

void EnvelopeController::updateOverlay()
{
    if (!m_enabled || !m_showCapsules) {
        destroyOverlay();
        m_overlayTimer.stop();
        return;
    }
    Ogre::Entity* e = selectedEntity();
    if (!e) {
        destroyOverlay();
        return;
    }
    // Rebuild when the entity changes or the overlay was torn down;
    // bone motion during playback needs a refresh too (bind-pose
    // segments are static, but selecting a different bone should
    // refilter).
    if (e != m_overlayEntity || !m_overlay)
        rebuildOverlay();
}
