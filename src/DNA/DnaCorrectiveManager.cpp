#include "DnaCorrectiveManager.h"

#include "DnaRigLogic.h"
#include "../PoseSpaceRbf.h"

#include "../Manager.h"
#include "../SentryReporter.h"

#include <OgreBone.h>
#include <OgreEntity.h>
#include <OgreHardwareBufferManager.h>
#include <OgreRoot.h>
#include <OgreMesh.h>
#include <OgreSkeletonInstance.h>
#include <OgreSubEntity.h>
#include <OgreSubMesh.h>

#include <QQmlEngine>

#include <chrono>

DnaCorrectiveManager* DnaCorrectiveManager::m_pSingleton = nullptr;

struct DnaCorrectiveManager::Character {
    std::shared_ptr<Dna::RigEvaluator> evaluator;
    Stats stats;
    QHash<QString, std::array<double, 4>> overrides;   // joint -> delta wxyz
    bool skipping = false;   ///< we set setSkipAnimationStateUpdate on the entity
    bool priorSkip = false;  ///< the flag's value when we took it over (PoseLibrary / mocap may own it)
    /// RigLogic's own NEUTRAL pose of every driven joint (controls at rest). The corrective is applied as a
    /// DELTA from it onto each bone's bind transform, not as an absolute pose: on a FITTED character the
    /// bones' bind transforms differ from the DNA's neutral (new proportions, re-posed limbs), and writing
    /// the original absolute pose snapped every corrective joint back to the old skeleton — broken
    /// forearms and ankles.
    QHash<int, Dna::JointPose> neutral;
    /// Generic pose-space correctives (null = RigLogic bone correctives).
    std::shared_ptr<std::vector<PoseSpace::Set>> psd;
    std::vector<std::vector<QString>> psdChannels;   ///< per set, per sample: the pose animation's name
};

namespace {

Ogre::SceneManager* sceneMgr()
{
    Manager* m = Manager::getSingletonPtr();
    return m ? m->getSceneMgr() : nullptr;
}

Ogre::Entity* entityByName(const QString& name)
{
    Ogre::SceneManager* s = sceneMgr();
    const std::string n = name.toStdString();
    return (s && s->hasEntity(n)) ? s->getEntity(n) : nullptr;
}

std::array<double, 4> toArray(const Ogre::Quaternion& q) { return {q.w, q.x, q.y, q.z}; }

}  // namespace

DnaCorrectiveManager* DnaCorrectiveManager::instance()
{
    if (!m_pSingleton) m_pSingleton = new DnaCorrectiveManager();
    return m_pSingleton;
}

DnaCorrectiveManager* DnaCorrectiveManager::qmlInstance(QQmlEngine*, QJSEngine*)
{
    DnaCorrectiveManager* m = instance();
    QQmlEngine::setObjectOwnership(m, QQmlEngine::CppOwnership);
    return m;
}

void DnaCorrectiveManager::kill()
{
    delete m_pSingleton;
    m_pSingleton = nullptr;
}

DnaCorrectiveManager::DnaCorrectiveManager() = default;

DnaCorrectiveManager::~DnaCorrectiveManager()
{
    detachListener();
}

void DnaCorrectiveManager::ensureListener()
{
    Ogre::SceneManager* s = sceneMgr();
    if (!s || s == m_listened) return;
    detachListener();
    s->addListener(this);
    m_listened = s;
}

void DnaCorrectiveManager::detachListener()
{
    if (!m_listened) return;
    if (m_listened == sceneMgr()) m_listened->removeListener(this);
    m_listened = nullptr;
}

std::array<double, 4> DnaCorrectiveManager::localDelta(const std::array<double, 4>& initial,
                                                       const std::array<double, 4>& current)
{
    const Ogre::Quaternion qi{static_cast<float>(initial[0]), static_cast<float>(initial[1]),
                              static_cast<float>(initial[2]), static_cast<float>(initial[3])};
    const Ogre::Quaternion qc{static_cast<float>(current[0]), static_cast<float>(current[1]),
                              static_cast<float>(current[2]), static_cast<float>(current[3])};
    return toArray(qi.Inverse() * qc);
}

bool DnaCorrectiveManager::attach(const QString& entityName, std::shared_ptr<Dna::RigEvaluator> evaluator)
{
    if (!evaluator || evaluator->driverJoints().isEmpty() || evaluator->drivenJoints().empty())
        return false;
    auto c = std::make_shared<Character>();
    c->evaluator = std::move(evaluator);
    c->evaluator->resetControls();
    c->evaluator->calculate();
    for (const Dna::JointPose& p : c->evaluator->drivenPoses()) c->neutral.insert(p.joint, p);
    c->evaluator->resetControls();
    m_chars.insert(entityName, c);
    ensureListener();
    SentryReporter::addBreadcrumb(
        QStringLiteral("scene.anim.dna_correctives"),
        QStringLiteral("attach: %1 drivers, %2 driven joints, %3 RBF solvers")
            .arg(c->evaluator->driverJoints().size()).arg(c->evaluator->drivenJoints().size())
            .arg(c->evaluator->rbfSolverCount()));
    emit changed();
    return true;
}

bool DnaCorrectiveManager::attachPoseSpace(const QString& entityName, std::shared_ptr<std::vector<PoseSpace::Set>> sets,
                                           std::shared_ptr<Dna::RigEvaluator> evaluator)
{
    if (!sets || sets->empty()) return false;
    auto c = std::make_shared<Character>();
    c->evaluator = std::move(evaluator);
    c->psd = std::move(sets);
    for (const PoseSpace::Set& s : *c->psd) {
        std::vector<QString> names;
        for (size_t i = 0; i < s.samples.size(); ++i) names.push_back(PoseSpace::channelName(s.name, i));
        c->psdChannels.push_back(std::move(names));
    }
    c->stats.poseSpaceSets = int(c->psd->size());
    m_chars.insert(entityName, c);
    ensureListener();
    SentryReporter::addBreadcrumb(QStringLiteral("scene.anim.dna_correctives"),
                                  QStringLiteral("attach pose-space: %1 sets").arg(c->psd->size()));
    emit changed();
    return true;
}

void DnaCorrectiveManager::detach(const QString& entityName)
{
    if (m_chars.contains(entityName)) {
        restorePlain(entityName);   // before the record (and its prior-skip state) is dropped
        m_chars.remove(entityName);
        emit changed();
    }
}

void DnaCorrectiveManager::clear()
{
    if (m_chars.isEmpty()) return;
    // A live entity must get plain skinning and its skip flag back: once the
    // records are gone nothing would ever restore it.
    for (auto it = m_chars.cbegin(); it != m_chars.cend(); ++it)
        restorePlain(it.key());
    m_chars.clear();
    emit changed();
}

bool DnaCorrectiveManager::isAttached(const QString& entityName) const
{
    return m_chars.contains(entityName);
}

void DnaCorrectiveManager::setEnabled(bool on)
{
    if (m_enabled == on) return;
    m_enabled = on;
    SentryReporter::addBreadcrumb(QStringLiteral("scene.anim.dna_correctives"),
                                  on ? QStringLiteral("enable") : QStringLiteral("disable"));
    if (!on) {
        for (auto it = m_chars.cbegin(); it != m_chars.cend(); ++it)
            restorePlain(it.key());
    } else {
        evaluateNow();
    }
    if (!on) { evaluateNow(); }   // re-apply a held preview pose without correctives
    emit changed();
}

void DnaCorrectiveManager::restorePlain(const QString& name)
{
    Ogre::Entity* e = entityByName(name);
    auto it = m_chars.constFind(name);
    if (e && it != m_chars.constEnd() && it.value()->psd) {
        // pose-space correctives: switch every channel off (plain skinning)
        if (Ogre::AnimationStateSet* states = e->getAllAnimationStates())
            for (const auto& names : it.value()->psdChannels)
                for (const QString& n : names) {
                    const std::string cn = n.toStdString();
                    if (states->hasAnimationState(cn) && states->getAnimationState(cn)->getEnabled())
                        states->getAnimationState(cn)->setEnabled(false);
                }
    }
    // Only undo what we actually did: a character that was attached but never
    // evaluated never took the skip flag, so another subsystem's hold (PoseLibrary,
    // mocap) must be left exactly as it is.
    const bool tookControl = it != m_chars.constEnd() && it.value()->skipping;
    if (!tookControl) return;
    it.value()->skipping = false;
    if (!e || !e->hasSkeleton()) return;
    // Hand sampling back to Ogre and re-pose from the clips: with nothing
    // playing, no later frame would overwrite the last corrected pose.
    // Give the flag back as we found it: another subsystem may have been holding a pose.
    const bool prior = it != m_chars.constEnd() ? it.value()->priorSkip : false;
    e->setSkipAnimationStateUpdate(prior);
    if (Ogre::AnimationStateSet* states = e->getAllAnimationStates()) {
        e->getSkeleton()->setAnimationState(*states);
        states->_notifyDirty();
    } else {
        e->getSkeleton()->reset(false);
    }
}

bool DnaCorrectiveManager::applyTo(const QString& name, Character& c, bool correctives)
{
    Ogre::Entity* e = entityByName(name);
    if (!e || !e->hasSkeleton()) return false;
    Ogre::SkeletonInstance* skel = e->getSkeleton();

    // Pose from the clips here (resetting every bone, corrective joints
    // included, to its neutral), then stop Ogre re-sampling over our writes.
    if (Ogre::AnimationStateSet* states = e->getAllAnimationStates()) skel->setAnimationState(*states);
    else skel->reset(false);
    if (!c.skipping) c.priorSkip = e->getSkipAnimationStateUpdate();   // remember it once, on first takeover
    e->setSkipAnimationStateUpdate(true);
    c.skipping = true;

    // Preview poses: neutral * delta, applied before the drivers are read.
    for (auto o = c.overrides.cbegin(); o != c.overrides.cend(); ++o) {
        const std::string bn = o.key().toStdString();
        if (!skel->hasBone(bn)) continue;
        Ogre::Bone* b = skel->getBone(bn);
        const auto& q = o.value();
        b->setOrientation(b->getInitialOrientation() * Ogre::Quaternion(float(q[0]), float(q[1]), float(q[2]), float(q[3])));
    }

    if (c.psd) {
        // Pose-space correctives: blend weights from the drivers' rotations, written to the pose animation
        // states. Skinning stays plain (the bone correctives are baked into the sets).
        const auto tp = std::chrono::steady_clock::now();
        int active = 0;
        Ogre::AnimationStateSet* states = e->getAllAnimationStates();
        for (size_t si = 0; si < c.psd->size() && states; ++si) {
            const PoseSpace::Set& set = (*c.psd)[si];
            std::vector<double> w(set.samples.size(), 0.0);
            if (correctives) {
                std::vector<PoseSpace::Quat> q;
                for (const QString& d : set.drivers) {
                    PoseSpace::Quat id{1, 0, 0, 0};
                    const std::string bn = d.toStdString();
                    if (skel->hasBone(bn)) {
                        Ogre::Bone* b = skel->getBone(bn);
                        id = localDelta(toArray(b->getInitialOrientation()), toArray(b->getOrientation()));
                    }
                    q.push_back(id);
                }
                w = set.weights(q);
            }
            for (size_t i = 0; i < w.size() && i < c.psdChannels[si].size(); ++i) {
                const std::string cn = c.psdChannels[si][i].toStdString();
                if (!states->hasAnimationState(cn)) continue;
                Ogre::AnimationState* st = states->getAnimationState(cn);
                if (std::abs(w[i]) < 1e-3) { if (st->getEnabled()) { st->setEnabled(false); } continue; }
                st->setTimePosition(0.0f);
                st->setWeight(float(w[i]));
                if (!st->getEnabled()) st->setEnabled(true);
                ++active;
            }
        }
        for (Ogre::Bone* b : skel->getBones())
            if (b && !b->getParent()) b->_update(true, false);
        if (states) states->_notifyDirty();
        c.stats.poseSpaceSets = int(c.psd->size());
        c.stats.poseSpaceActive = active;
        c.stats.calcMs = 0.0;
        c.stats.applyMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tp).count();
        return true;
    }
    if (!c.evaluator) return false;
    Dna::RigEvaluator& ev = *c.evaluator;

    if (!correctives) {
        // Plain skinning with the preview pose only: corrective bones stay at
        // neutral (the reset above), nothing is evaluated.
        for (Ogre::Bone* b : skel->getBones())
            if (b && !b->getParent()) b->_update(true, false);
        if (Ogre::AnimationStateSet* states = e->getAllAnimationStates()) states->_notifyDirty();
        c.stats.calcMs = 0.0;
        c.stats.applyMs = 0.0;
        return true;
    }

    const auto t0 = std::chrono::steady_clock::now();
    ev.resetControls();
    int drivers = 0;
    for (const QString& joint : ev.driverJoints()) {
        const std::string bn = joint.toStdString();
        if (!skel->hasBone(bn)) continue;
        Ogre::Bone* b = skel->getBone(bn);
        ev.setDriverRotation(joint, localDelta(toArray(b->getInitialOrientation()), toArray(b->getOrientation())));
        ++drivers;
    }
    c.stats.calcMs = ev.calculate();

    int driven = 0, missing = 0;
    for (const Dna::JointPose& p : ev.drivenPoses()) {
        const std::string bn = ev.jointName(p.joint).toStdString();
        if (!skel->hasBone(bn)) { ++missing; continue; }
        Ogre::Bone* b = skel->getBone(bn);
        const auto nit = c.neutral.constFind(p.joint);
        if (nit == c.neutral.constEnd()) {   // no neutral recorded: fall back to the absolute pose
            b->setPosition(Ogre::Vector3(float(p.translation[0]), float(p.translation[1]), float(p.translation[2])));
            b->setOrientation(Ogre::Quaternion(float(p.orientation[0]), float(p.orientation[1]),
                                               float(p.orientation[2]), float(p.orientation[3])));
            b->setScale(Ogre::Vector3(float(p.scale[0]), float(p.scale[1]), float(p.scale[2])));
        } else {
            const Dna::JointPose& n = nit.value();
            // bind + (pose - neutral), in the bone's own parent frame
            b->setPosition(b->getInitialPosition() + Ogre::Vector3(float(p.translation[0] - n.translation[0]),
                                                                  float(p.translation[1] - n.translation[1]),
                                                                  float(p.translation[2] - n.translation[2])));
            const Ogre::Quaternion qn(float(n.orientation[0]), float(n.orientation[1]), float(n.orientation[2]), float(n.orientation[3]));
            const Ogre::Quaternion qp(float(p.orientation[0]), float(p.orientation[1]), float(p.orientation[2]), float(p.orientation[3]));
            b->setOrientation(b->getInitialOrientation() * (qn.Inverse() * qp));
            auto ratio = [](double a, double b2) { return std::abs(b2) > 1e-9 ? float(a / b2) : 1.0f; };
            b->setScale(b->getInitialScale() * Ogre::Vector3(ratio(p.scale[0], n.scale[0]), ratio(p.scale[1], n.scale[1]), ratio(p.scale[2], n.scale[2])));
        }
        ++driven;
    }
    // Ogre flags only the changed node: descendants keep stale derived
    // transforms until the next graph update, so refresh every root's subtree.
    for (Ogre::Bone* b : skel->getBones())
        if (b && !b->getParent()) b->_update(true, false);
    if (Ogre::AnimationStateSet* states = e->getAllAnimationStates()) states->_notifyDirty();

    c.stats.drivers = drivers;
    c.stats.driven = driven;
    c.stats.missingDriven = missing;
    c.stats.applyMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count()
                      - c.stats.calcMs;
    return true;
}

bool DnaCorrectiveManager::evaluateNow()
{
    // A deleted entity must be forgotten even while correctives are off, or the
    // panel and the MCP status would keep reporting a character that is gone.
    bool pruned = false;
    for (auto it = m_chars.begin(); it != m_chars.end();) {
        if (!entityByName(it.key())) { it = m_chars.erase(it); pruned = true; }
        else ++it;
    }
    if (pruned) emit changed();
    if (m_evaluating || m_chars.isEmpty() || (!m_enabled && !anyOverrides())) return false;
    m_evaluating = true;
    bool any = false;
    QStringList dead;
    for (auto it = m_chars.begin(); it != m_chars.end(); ++it) {
        // Disabled = plain skinning, but a held preview pose still applies.
        if (!m_enabled && it.value()->overrides.isEmpty()) continue;
        if (applyTo(it.key(), *it.value(), m_enabled)) any = true;
        else dead << it.key();       // entity destroyed (scene cleared / node deleted)
    }
    for (const QString& n : dead) m_chars.remove(n);
    m_evaluating = false;
    if (any) emit statsChanged();
    if (!dead.isEmpty()) emit changed();
    return any;
}

bool DnaCorrectiveManager::anyOverrides() const
{
    for (auto it = m_chars.cbegin(); it != m_chars.cend(); ++it)
        if (!it.value()->overrides.isEmpty()) return true;
    return false;
}

void DnaCorrectiveManager::preUpdateSceneGraph(Ogre::SceneManager* source, Ogre::Camera*)
{
    if (source != m_listened) return;
    evaluateNow();
}

bool DnaCorrectiveManager::setPoseOverride(const QString& entityName, const QString& joint,
                                           const std::array<double, 4>& delta)
{
    const auto it = m_chars.constFind(entityName);
    Ogre::Entity* e = entityByName(entityName);
    if (it == m_chars.constEnd() || !e || !e->hasSkeleton()
        || !e->getSkeleton()->hasBone(joint.toStdString()))
        return false;
    it.value()->overrides.insert(joint, delta);
    return true;
}

void DnaCorrectiveManager::clearPoseOverrides(const QString& entityName)
{
    // Collect first: evaluateNow() may erase dead characters, which must not
    // happen while a hash iterator is live.
    QStringList touched;
    for (auto it = m_chars.begin(); it != m_chars.end(); ++it)
        if (entityName.isEmpty() || it.key() == entityName) {
            it.value()->overrides.clear();
            touched << it.key();
        }
    if (touched.isEmpty()) return;
    if (m_enabled) {
        evaluateNow();
    } else {
        for (const QString& n : touched) restorePlain(n);
    }
}

std::vector<float> DnaCorrectiveManager::skinnedPositions(Ogre::Entity* entity)
{
    std::vector<float> out;
    if (!entity) return out;
    entity->addSoftwareAnimationRequest(false);
    // Headless callers never render a frame, so Ogre's frame counter would never
    // advance and the bone matrices would stay cached from the first read (the
    // VATBaker lesson): mark the state set dirty and bump the counter by hand.
    if (Ogre::AnimationStateSet* states = entity->getAllAnimationStates()) states->_notifyDirty();
    Ogre::FrameEvent ev{};
    Ogre::Root::getSingleton()._fireFrameRenderingQueued(ev);
    entity->_updateAnimation();
    const Ogre::MeshPtr mesh = entity->getMesh();
    for (unsigned int si = 0; si < mesh->getNumSubMeshes(); ++si) {
        Ogre::SubMesh* sm = mesh->getSubMesh(si);
        Ogre::VertexData* vd = sm->useSharedVertices ? entity->_getSkelAnimVertexData()
                                                     : entity->getSubEntity(si)->_getSkelAnimVertexData();
        if (!vd) vd = sm->useSharedVertices ? mesh->sharedVertexData : sm->vertexData;
        if (!vd) continue;
        const Ogre::VertexElement* pe = vd->vertexDeclaration->findElementBySemantic(Ogre::VES_POSITION);
        if (!pe) continue;
        Ogre::HardwareVertexBufferSharedPtr vb = vd->vertexBufferBinding->getBuffer(pe->getSource());
        const size_t stride = vb->getVertexSize();
        auto* base = static_cast<unsigned char*>(vb->lock(Ogre::HardwareBuffer::HBL_READ_ONLY));
        for (size_t v = 0; v < vd->vertexCount; ++v) {
            float* p = nullptr;
            pe->baseVertexPointerToElement(base + v * stride, &p);
            out.push_back(p[0]); out.push_back(p[1]); out.push_back(p[2]);
        }
        vb->unlock();
    }
    entity->removeSoftwareAnimationRequest(false);
    return out;
}

DnaCorrectiveManager::Stats DnaCorrectiveManager::statsFor(const QString& entityName) const
{
    const auto it = m_chars.constFind(entityName);
    return it == m_chars.constEnd() ? Stats() : it.value()->stats;
}

QVariantMap DnaCorrectiveManager::statsMap(const QString& entityName) const
{
    QVariantMap out;
    out.insert(QStringLiteral("enabled"), m_enabled);
    out.insert(QStringLiteral("characters"), m_chars.size());
    const QString key = !entityName.isEmpty() ? entityName
                        : (m_chars.isEmpty() ? QString() : m_chars.cbegin().key());
    const auto it = m_chars.constFind(key);
    if (it != m_chars.constEnd()) {
        const Stats& s = it.value()->stats;
        out.insert(QStringLiteral("entity"), key);
        out.insert(QStringLiteral("driverBones"), s.drivers);
        out.insert(QStringLiteral("correctiveBones"), s.driven);
        out.insert(QStringLiteral("correctiveJointsMissing"), s.missingDriven);
        out.insert(QStringLiteral("rigLogicMs"), s.calcMs);
        out.insert(QStringLiteral("applyMs"), s.applyMs);
        if (it.value()->evaluator) {
            out.insert(QStringLiteral("rbfSolvers"), it.value()->evaluator->rbfSolverCount());
            out.insert(QStringLiteral("rbfPoses"), it.value()->evaluator->rbfPoseCount());
        }
        out.insert(QStringLiteral("poseSpaceSets"), s.poseSpaceSets);
        out.insert(QStringLiteral("poseSpaceActiveSamples"), s.poseSpaceActive);
    }
    return out;
}

QString DnaCorrectiveManager::summary() const
{
    if (m_chars.isEmpty()) return QStringLiteral("No DNA character");
    const Stats s = m_chars.cbegin().value()->stats;
    QString t = QStringLiteral("%1 corrective joints, %2 drivers, %3 ms")
                    .arg(s.driven).arg(s.drivers).arg(s.calcMs + s.applyMs, 0, 'f', 2);
    if (s.missingDriven > 0)
        t += QStringLiteral(" · %1 not in skeleton").arg(s.missingDriven);
    return t;
}
