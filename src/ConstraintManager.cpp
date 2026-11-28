/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/

#include "ConstraintManager.h"

#include "AnimationControlController.h"
#include "Manager.h"
#include "NodeAnimationManager.h"
#include "PoseLibrary.h"
#include "SelectionSet.h"
#include "SentryReporter.h"
#include "UndoManager.h"
#include "commands/ConstraintCommands.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QQmlEngine>
#include <QSaveFile>

#include <OgreAnimation.h>
#include <OgreAnimationState.h>
#include <OgreAnimationTrack.h>
#include <OgreBone.h>
#include <OgreEntity.h>
#include <OgreKeyFrame.h>
#include <OgreSceneNode.h>
#include <OgreSkeletonInstance.h>
#include <OgreMaterialManager.h>
#include <OgreMeshManager.h>
#include <OgreTechnique.h>
#include <OgrePass.h>

#include <ProceduralSphereGenerator.h>

#include <algorithm>
#include <cmath>

using namespace AnimCon;

namespace {

constexpr const char* kDefaultNodeClip = "Constraints";

Ogre::SceneManager* sceneMgr()
{
    Manager* m = Manager::getSingletonPtr();
    return m ? m->getSceneMgr() : nullptr;
}

Ogre::Entity* entityByName(const QString& n)
{
    Ogre::SceneManager* s = sceneMgr();
    if (!s || n.isEmpty()) return nullptr;
    const std::string sn = n.toStdString();
    return s->hasEntity(sn) ? s->getEntity(sn) : nullptr;
}

Ogre::SceneNode* nodeByName(const QString& n)
{
    Ogre::SceneManager* s = sceneMgr();
    if (!s || n.isEmpty()) return nullptr;
    const std::string sn = n.toStdString();
    return s->hasSceneNode(sn) ? s->getSceneNode(sn) : nullptr;
}

Ogre::Bone* boneOf(Ogre::Entity* e, const QString& bone)
{
    if (!e || !e->hasSkeleton()) return nullptr;
    const std::string b = bone.toStdString();
    return e->getSkeleton()->hasBone(b) ? e->getSkeleton()->getBone(b) : nullptr;
}

Transform derivedOf(Ogre::Node* n)
{
    Transform t;
    if (!n) return t;
    t.position = n->_getDerivedPosition();
    t.rotation = n->_getDerivedOrientation();
    t.scale = n->_getDerivedScale();
    return t;
}

Transform localOf(Ogre::Node* n)
{
    Transform t;
    t.position = n->getPosition();
    t.rotation = n->getOrientation();
    t.scale = n->getScale();
    return t;
}

/// Ogre only flags the CHANGED node; its descendants keep stale derived
/// transforms until the next scene-graph update. A later constraint in the
/// same evaluation that reads a child (an IK chain below a look-at, a node
/// parented under a constrained one) must see the new values, so refresh the
/// subtree right away.
void refreshSubtree(Ogre::Node* n)
{
    n->_update(true, false);
}

void writeLocal(Ogre::Node* n, const Transform& t)
{
    n->setPosition(t.position);
    n->setOrientation(t.rotation);
    n->setScale(t.scale);
    refreshSubtree(n);
}

Transform entityWorld(Ogre::Entity* e)
{
    return e && e->getParentSceneNode() ? derivedOf(e->getParentSceneNode()) : Transform{};
}

/// World transform of the PARENT space a bone's local TRS lives in.
Transform boneParentWorld(Ogre::Entity* e, Ogre::Bone* b)
{
    Transform w = entityWorld(e);
    if (Ogre::Node* p = b->getParent()) w = compose(w, derivedOf(p));
    return w;
}

Transform nodeParentWorld(Ogre::SceneNode* n)
{
    Ogre::Node* p = n->getParent();
    return p ? derivedOf(p) : Transform{};
}

bool refWorld(const Ref& r, Transform* out)
{
    if (r.isEmpty()) return false;
    if (r.isBone()) {
        Ogre::Entity* e = entityByName(r.object);
        Ogre::Bone* b = boneOf(e, r.bone);
        if (!b) return false;
        *out = compose(entityWorld(e), derivedOf(b));
        return true;
    }
    Ogre::SceneNode* n = nodeByName(r.object);
    if (!n) return false;
    *out = derivedOf(n);
    return true;
}

bool sameTransform(const Transform& a, const Transform& b)
{
    return (a.position - b.position).squaredLength() < 1e-10f
        && std::abs(std::abs(a.rotation.Dot(b.rotation)) - 1.0f) < 1e-6f
        && (a.scale - b.scale).squaredLength() < 1e-10f;
}

/// `world` expressed in `parent`'s space: the exact inverse of compose()
/// (translate, then inverse rotation, THEN inverse scale). compose(inverse(p),
/// w) applies scale before rotation and is wrong for a non-uniformly scaled,
/// rotated parent.
Transform relativeTo(const Transform& parent, const Transform& world)
{
    auto div = [](const Ogre::Vector3& a, const Ogre::Vector3& b) {
        return Ogre::Vector3(b.x != 0 ? a.x / b.x : 0.0f, b.y != 0 ? a.y / b.y : 0.0f, b.z != 0 ? a.z / b.z : 0.0f);
    };
    Transform t;
    t.position = div(parent.rotation.Inverse() * (world.position - parent.position), parent.scale);
    t.rotation = parent.rotation.Inverse() * world.rotation;
    t.scale = div(world.scale, parent.scale);
    return t;
}

/// One non-IK constraint on a LOCAL transform whose parent space is
/// `parentWorld`. Returns the new local.
Transform applyLocal(const Constraint& c, const Transform& parentWorld, const Transform& local)
{
    Transform out = local;
    const Transform ownerWorld = compose(parentWorld, local);
    Transform target;
    const bool hasTarget = refWorld(c.target, &target);
    switch (c.type) {
    case Type::LookAt: {
        if (!hasTarget) return local;
        const Ogre::Quaternion w = aimRotation(ownerWorld.position, target.position, c.aimAxis, c.upAxis,
                                               Ogre::Vector3::UNIT_Y, ownerWorld.rotation);
        out.rotation = blend(local.rotation, parentWorld.rotation.Inverse() * w, c.influence);
        break;
    }
    case Type::CopyRotation:
        if (!hasTarget) return local;
        out.rotation = blend(local.rotation, parentWorld.rotation.Inverse() * target.rotation, c.influence);
        break;
    case Type::CopyPosition: {
        if (!hasTarget) return local;
        Ogre::Vector3 p = ownerWorld.position;
        if (c.useX) p.x = target.position.x;
        if (c.useY) p.y = target.position.y;
        if (c.useZ) p.z = target.position.z;
        Transform w;
        w.position = p;
        const Ogre::Vector3 lp = relativeTo(parentWorld, w).position;
        out.position = blend(local.position, lp, c.influence);
        break;
    }
    case Type::ParentOf: {
        if (!hasTarget || !c.hasOffset) return local;
        const Transform want = relativeTo(parentWorld, compose(target, c.offset));
        out.position = blend(local.position, want.position, c.influence);
        out.rotation = blend(local.rotation, want.rotation, c.influence);
        out.scale = blend(local.scale, want.scale, c.influence);
        break;
    }
    case Type::LimitRotation:
        out.rotation = blend(local.rotation, limitRotation(local.rotation, c), c.influence);
        break;
    case Type::IK:
        break;
    }
    out.rotation.normalise();
    return out;
}

std::vector<double> times(double len, int fps)
{
    std::vector<double> out;
    fps = std::clamp(fps, 1, 240);
    const int n = std::max(1, int(std::ceil(len * fps - 1e-6)));
    for (int i = 0; i <= n; ++i) out.push_back(i == n ? len : double(i) / fps);
    return out;
}

QJsonObject trsKey(double t, const Ogre::Vector3& p, const Ogre::Quaternion& r, const Ogre::Vector3& s)
{
    return QJsonObject{{QStringLiteral("t"), t},
                       {QStringLiteral("p"), QJsonArray{p.x, p.y, p.z}},
                       {QStringLiteral("r"), QJsonArray{r.w, r.x, r.y, r.z}},
                       {QStringLiteral("s"), QJsonArray{s.x, s.y, s.z}}};
}

QJsonArray readTrack(Ogre::NodeAnimationTrack* t)
{
    QJsonArray keys;
    if (!t) return keys;
    for (unsigned short i = 0; i < t->getNumKeyFrames(); ++i) {
        auto* k = t->getNodeKeyFrame(i);
        keys.append(trsKey(k->getTime(), k->getTranslate(), k->getRotation(), k->getScale()));
    }
    return keys;
}

void writeTrack(Ogre::NodeAnimationTrack* t, const QJsonArray& keys)
{
    t->removeAllKeyFrames();
    for (const QJsonValue& v : keys) {
        const QJsonObject o = v.toObject();
        const QJsonArray p = o.value(QStringLiteral("p")).toArray(), r = o.value(QStringLiteral("r")).toArray(),
                         s = o.value(QStringLiteral("s")).toArray();
        if (p.size() != 3 || r.size() != 4 || s.size() != 3) continue;
        auto* k = t->createNodeKeyFrame(float(o.value(QStringLiteral("t")).toDouble()));
        k->setTranslate(Ogre::Vector3(float(p[0].toDouble()), float(p[1].toDouble()), float(p[2].toDouble())));
        k->setRotation(Ogre::Quaternion(float(r[0].toDouble()), float(r[1].toDouble()), float(r[2].toDouble()),
                                        float(r[3].toDouble())));
        k->setScale(Ogre::Vector3(float(s[0].toDouble()), float(s[1].toDouble()), float(s[2].toDouble())));
    }
    t->_keyFrameDataChanged();
}

Ogre::NodeAnimationTrack* nodeTrackFor(Ogre::Animation* a, Ogre::Node* n)
{
    if (!a || !n) return nullptr;
    for (const auto& kv : a->_getNodeTrackList())
        if (kv.second && kv.second->getAssociatedNode() == n) return kv.second;
    return nullptr;
}

void refreshEntity(Ogre::Entity* e)
{
    if (!e) return;
    if (Ogre::AnimationStateSet* states = e->getAllAnimationStates()) states->_notifyDirty();
    if (auto* acc = AnimationControlController::instance()) acc->notifyExternalAnimationEdit();
}

void crumb(const char* op, const QString& msg)
{
    SentryReporter::addBreadcrumb(QStringLiteral("scene.anim.constraint.%1").arg(QLatin1String(op)), msg);
}

QString ownerKey(const Ref& r) { return formatRef(r); }

// ---- IK handles (#560) ------------------------------------------------------
constexpr const char* kHandleMesh = "__QtMeshEditor_IKHandle__";

std::string handleMaterial(const QString& role)
{
    const bool pole = role == QLatin1String("pole");
    const std::string name = pole ? "QtMeshEditor/IKHandle/Pole" : "QtMeshEditor/IKHandle/Target";
    auto& mm = Ogre::MaterialManager::getSingleton();
    if (!mm.resourceExists(name, Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME)) {
        Ogre::MaterialPtr mat = mm.create(name, Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);
        Ogre::Pass* pass = mat->getTechnique(0)->getPass(0);
        const Ogre::ColourValue c = pole ? Ogre::ColourValue(0.2f, 0.8f, 1.0f) : Ogre::ColourValue(1.0f, 0.55f, 0.1f);
        // Emissive only: an UNLIT pass renders white under the RTSS (it
        // ignores the material colours), so keep lighting on and let the
        // self-illumination carry a flat colour.
        pass->setDiffuse(Ogre::ColourValue::Black);
        pass->setAmbient(Ogre::ColourValue::Black);
        pass->setSpecular(Ogre::ColourValue::Black);
        pass->setSelfIllumination(c);
        // Visible through the character: a target usually sits inside a hand.
        pass->setDepthCheckEnabled(false);
        pass->setDepthWriteEnabled(false);
    }
    return name;
}

void ensureHandleMesh()
{
    if (Ogre::MeshManager::getSingleton().resourceExists(kHandleMesh,
                                                         Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME))
        return;
    Procedural::SphereGenerator().setRadius(1.0f).setNumRings(10).setNumSegments(14).realizeMesh(kHandleMesh);
}

/// Node names the constraints reference (targets and poles).
QSet<QString> referencedNodes(const std::vector<Constraint>& cs)
{
    QSet<QString> out;
    for (const auto& c : cs) {
        if (!c.owner.isEmpty() && !c.owner.isBone()) out.insert(c.owner.object);   // a handle may OWN a constraint too
        if (!c.target.isEmpty() && !c.target.isBone()) out.insert(c.target.object);
        if (!c.pole.isEmpty() && !c.pole.isBone()) out.insert(c.pole.object);
    }
    return out;
}

} // namespace

// ---------------------------------------------------------------------------
// Singleton
// ---------------------------------------------------------------------------

ConstraintManager* ConstraintManager::m_pSingleton = nullptr;

ConstraintManager* ConstraintManager::instance()
{
    if (!m_pSingleton) m_pSingleton = new ConstraintManager();
    return m_pSingleton;
}

ConstraintManager* ConstraintManager::qmlInstance(QQmlEngine*, QJSEngine*)
{
    ConstraintManager* m = instance();
    QQmlEngine::setObjectOwnership(m, QQmlEngine::CppOwnership);
    return m;
}

void ConstraintManager::kill()
{
    delete m_pSingleton;
    m_pSingleton = nullptr;
}

ConstraintManager::ConstraintManager()
{
    ensureSceneHook();
}

ConstraintManager::~ConstraintManager()
{
    detachListener();
}

void ConstraintManager::setStatus(const QString& text, bool ok)
{
    m_status = text;
    m_lastOk = ok;
    emit statusChanged();
}

const Constraint* ConstraintManager::find(const QString& id) const
{
    for (const auto& c : m_cons) if (c.id == id) return &c;
    return nullptr;
}

int ConstraintManager::activeCount() const
{
    int n = 0;
    for (const auto& c : m_cons) if (c.enabled && c.influence > 0.0) ++n;
    return n;
}

void ConstraintManager::ensureSceneHook()
{
    Manager* mgr = Manager::getSingletonPtr();
    if (!mgr || m_hookedManager == mgr) return;
    m_hookedManager = mgr;
    connect(mgr, &Manager::sceneClearing, this, &ConstraintManager::discardForSceneClear);
}

void ConstraintManager::discardForSceneClear()
{
    // Every owner is about to be destroyed: drop state, restore nothing.
    detachListener();
    const bool had = !m_cons.empty();
    m_cons.clear();
    m_handles.clear();   // the scene destroys the nodes
    m_nodeStates.clear();
    m_skippingEntities.clear();
    if (had) {
        emit constraintsChanged();
        crumb("clear", QStringLiteral("scene replaced"));
    }
}

void ConstraintManager::ensureListener()
{
    Ogre::SceneManager* s = sceneMgr();
    if (!s || s == m_listened) return;
    detachListener();
    s->addListener(this);
    m_listened = s;
}

void ConstraintManager::detachListener()
{
    if (!m_listened) return;
    // The scene manager may already be gone (teardown): only detach from the
    // live one.
    if (m_listened == sceneMgr()) m_listened->removeListener(this);
    m_listened = nullptr;
}

void ConstraintManager::preUpdateSceneGraph(Ogre::SceneManager* source, Ogre::Camera*)
{
    if (source != m_listened) return;
    evaluate();
}

// ---------------------------------------------------------------------------
// Evaluation
// ---------------------------------------------------------------------------

namespace {
using Stacks = QHash<QString, std::vector<const Constraint*>>;

QString boneKey(const QString& entity, const Ogre::Node* bone)
{
    return QStringLiteral("bone:%1/%2").arg(entity, QString::fromStdString(bone->getName()));
}

// Joint limits (#560): a limit-rotation on an IK chain's root or middle joint
// is DEFERRED until after the solve (the IK overrides whatever ran before it),
// so a fractional limit blends exactly once. These are the deferred keys.
QSet<QString> ikJointKeys(Ogre::Entity* e, const QString& entity, const QStringList& keys, const Stacks& stacks)
{
    QSet<QString> out;
    for (const QString& k : keys) {
        const auto& stack = stacks[k];
        const bool hasIk = std::any_of(stack.begin(), stack.end(), [](const Constraint* c) { return c->type == Type::IK; });
        const Ogre::Bone* end = hasIk ? boneOf(e, stack.front()->owner.bone) : nullptr;
        const Ogre::Node* mid = end ? end->getParent() : nullptr;
        const Ogre::Node* root = mid ? mid->getParent() : nullptr;
        if (!root) continue;
        out.insert(boneKey(entity, mid));
        out.insert(boneKey(entity, root));
    }
    return out;
}

// Apply the deferred limit-rotation constraints of `bones` once each.
void applyDeferredLimits(Ogre::Entity* e, const QString& entity, std::initializer_list<Ogre::Bone*> bones,
                         const Stacks& stacks, QSet<QString>* applied)
{
    for (Ogre::Bone* jb : bones) {
        const QString key = boneKey(entity, jb);
        const auto js = stacks.constFind(key);
        if (!jb || js == stacks.constEnd() || applied->contains(key)) continue;
        applied->insert(key);
        for (auto lit = js->rbegin(); lit != js->rend(); ++lit)
            if ((*lit)->type == Type::LimitRotation)
                writeLocal(jb, applyLocal(**lit, boneParentWorld(e, jb), localOf(jb)));
    }
}
} // namespace

void ConstraintManager::evaluate()
{
    if (m_evaluating) return;
    m_evaluating = true;
    m_touchedBones.clear();

    // Owners in first-appearance order, each with its stack (list order =
    // top first).
    QStringList owners;
    QHash<QString, std::vector<const Constraint*>> stacks;
    for (const auto& c : m_cons) {
        if (!c.enabled || c.influence <= 0.0) continue;
        const QString k = ownerKey(c.owner);
        if (!stacks.contains(k)) owners << k;
        stacks[k].push_back(&c);
    }

    // ---- node owners ----
    for (const QString& k : owners) {
        const auto& stack = stacks[k];
        const Ref& owner = stack.front()->owner;
        if (owner.isBone()) continue;
        Ogre::SceneNode* node = nodeByName(owner.object);
        if (!node) continue;
        NodeState& st = m_nodeStates[owner.object];
        const Transform cur = localOf(node);
        if (!(st.written && sameTransform(cur, st.lastWritten))) st.base = cur; // animated or moved by the user
        Transform local = st.base;
        const Transform parentWorld = nodeParentWorld(node);
        for (auto it = stack.rbegin(); it != stack.rend(); ++it) // bottom → top: the top wins
            local = applyLocal(**it, parentWorld, local);
        writeLocal(node, local);
        st.lastWritten = local;
        st.written = true;
    }

    // ---- bone owners, per entity ----
    QHash<QString, QStringList> byEntity;
    for (const QString& k : owners) {
        const Ref& owner = stacks[k].front()->owner;
        if (owner.isBone()) byEntity[owner.object] << k;
    }
    for (auto it = byEntity.cbegin(); it != byEntity.cend(); ++it) {
        Ogre::Entity* e = entityByName(it.key());
        if (!e || !e->hasSkeleton()) continue;
        Ogre::SkeletonInstance* skel = e->getSkeleton();
        // Pose the skeleton from its clips HERE, then stop Ogre re-sampling
        // over our writes this frame.
        if (Ogre::AnimationStateSet* states = e->getAllAnimationStates()) skel->setAnimationState(*states);
        else skel->reset(false);
        e->setSkipAnimationStateUpdate(true);
        m_skippingEntities.insert(it.key());

        // Parents before children.
        QStringList keys = it.value();
        auto depth = [&](const QString& key) {
            Ogre::Bone* b = boneOf(e, stacks[key].front()->owner.bone);
            int d = 0;
            for (Ogre::Node* p = b ? b->getParent() : nullptr; p; p = p->getParent()) ++d;
            return d;
        };
        std::stable_sort(keys.begin(), keys.end(), [&](const QString& a, const QString& b) { return depth(a) < depth(b); });
        const QSet<QString> deferredLimits = ikJointKeys(e, it.key(), keys, stacks);
        QSet<QString> limitsApplied;

        for (const QString& k : keys) {
            const auto& stack = stacks[k];
            Ogre::Bone* bone = boneOf(e, stack.front()->owner.bone);
            if (!bone) continue;
            for (auto cit = stack.rbegin(); cit != stack.rend(); ++cit) {
                const Constraint& c = **cit;
                if (c.type == Type::LimitRotation && deferredLimits.contains(k)) continue;   // after the IK
                if (c.type != Type::IK) {
                    const Transform out = applyLocal(c, boneParentWorld(e, bone), localOf(bone));
                    writeLocal(bone, out);
                    m_touchedBones.insert(it.key() + QLatin1Char('/') + QString::fromStdString(bone->getName()));
                    continue;
                }
                // 2-bone IK: the owner is the END bone; rotate its parent and
                // grandparent so it reaches the target.
                auto* mid = dynamic_cast<Ogre::Bone*>(bone->getParent());
                auto* root = mid ? dynamic_cast<Ogre::Bone*>(mid->getParent()) : nullptr;
                Transform target, pole;
                if (!mid || !root || !refWorld(c.target, &target)) continue;
                const bool hasPole = refWorld(c.pole, &pole);
                const Transform ew = entityWorld(e);
                const Transform wa = compose(ew, derivedOf(root)), wb = compose(ew, derivedOf(mid)),
                                wc = compose(ew, derivedOf(bone));
                const IkSolution s = solveTwoBone(wa.position, wb.position, wc.position, target.position,
                                                  pole.position, hasPole);
                if (!s.valid) continue;
                const Transform rootParent = boneParentWorld(e, root);
                const Ogre::Quaternion rootLocal = rootParent.rotation.Inverse() * (s.rootDelta * wa.rotation);
                root->setOrientation(blend(root->getOrientation(), rootLocal, c.influence));
                const Ogre::Quaternion midWorld = s.midDelta * s.rootDelta * wb.rotation;
                const Transform midParent = boneParentWorld(e, mid); // the root, already updated
                const Ogre::Quaternion midLocal = midParent.rotation.Inverse() * midWorld;
                mid->setOrientation(blend(mid->getOrientation(), midLocal, c.influence));
                refreshSubtree(root);
                applyDeferredLimits(e, it.key(), {root, mid}, stacks, &limitsApplied);
                m_touchedBones.insert(it.key() + QLatin1Char('/') + QString::fromStdString(root->getName()));
                m_touchedBones.insert(it.key() + QLatin1Char('/') + QString::fromStdString(mid->getName()));
            }
        }
        // Deferred limits whose IK did not run (no target this frame).
        for (const QString& k : deferredLimits)
            if (stacks.contains(k))
                applyDeferredLimits(e, it.key(), {boneOf(e, stacks[k].front()->owner.bone)}, stacks, &limitsApplied);
        // Entity::_updateAnimation only re-reads the skeleton when the state
        // set is dirty — without this a paused clip would never show the
        // constrained pose.
        if (Ogre::AnimationStateSet* states = e->getAllAnimationStates()) states->_notifyDirty();
    }
    m_evaluating = false;
}

void ConstraintManager::syncOwners()
{
    QSet<QString> boneEntities, nodes;
    for (const auto& c : m_cons) {
        if (!c.enabled || c.influence <= 0.0) continue;
        if (c.owner.isBone()) boneEntities.insert(c.owner.object);
        else nodes.insert(c.owner.object);
    }
    for (const QString& name : QSet<QString>(m_skippingEntities)) {
        if (boneEntities.contains(name)) continue;
        if (Ogre::Entity* e = entityByName(name)) {
            // Hand sampling back to Ogre — unless a pose-library hold owns it.
            const PoseLibrary* lib = PoseLibrary::instance();
            e->setSkipAnimationStateUpdate(lib && lib->hasHeldBones(e));
            // Re-pose from the clips now: with no clip playing nothing would
            // ever overwrite the last constrained pose. Manual (held) bones
            // are left alone by the reset.
            if (e->hasSkeleton()) {
                if (Ogre::AnimationStateSet* states = e->getAllAnimationStates())
                    e->getSkeleton()->setAnimationState(*states);
                else
                    e->getSkeleton()->reset(false);
            }
            refreshEntity(e);
        }
        m_skippingEntities.remove(name);
    }
    for (auto it = m_nodeStates.begin(); it != m_nodeStates.end();) {
        if (nodes.contains(it.key())) { ++it; continue; }
        // A node we no longer drive goes back to its base, unless something
        // else moved it since our last write.
        if (Ogre::SceneNode* n = nodeByName(it.key()))
            if (it->written && sameTransform(localOf(n), it->lastWritten)) writeLocal(n, it->base);
        it = m_nodeStates.erase(it);
    }
    if (activeCount() > 0) ensureListener();
    else detachListener();
}

// ---------------------------------------------------------------------------
// Mutations
// ---------------------------------------------------------------------------

bool ConstraintManager::validate(Constraint* c, QString* error) const
{
    auto fail = [&](const QString& m) { if (error) { *error = m; } return false; };
    if (c->owner.isEmpty()) return fail(QStringLiteral("a constraint needs an owner (node:Name or bone:Entity/Bone)"));
    if (c->owner.isBone()) {
        Ogre::Entity* e = entityByName(c->owner.object);
        if (!e) return fail(QStringLiteral("no entity named '%1'").arg(c->owner.object));
        if (!boneOf(e, c->owner.bone)) return fail(QStringLiteral("'%1' has no bone '%2'").arg(c->owner.object, c->owner.bone));
        if (c->type == Type::IK) {
            Ogre::Bone* b = boneOf(e, c->owner.bone);
            auto* mid = dynamic_cast<Ogre::Bone*>(b->getParent());
            if (!mid || !dynamic_cast<Ogre::Bone*>(mid->getParent()))
                return fail(QStringLiteral("IK needs the END bone of a 2-bone chain: '%1' has no parent and grandparent bone")
                                .arg(c->owner.bone));
        }
    } else {
        if (!nodeByName(c->owner.object)) return fail(QStringLiteral("no scene node named '%1'").arg(c->owner.object));
        if (!nodeCanOwn(c->type))
            return fail(QStringLiteral("%1 needs a bone chain: pick a bone owner (the END bone, e.g. a hand)").arg(AnimCon::typeLabel(c->type)));
    }
    if (needsTarget(c->type)) {
        Transform t;
        if (c->target.isEmpty()) return fail(QStringLiteral("%1 needs a target").arg(AnimCon::typeLabel(c->type)));
        if (!refWorld(c->target, &t)) return fail(QStringLiteral("target '%1' not found").arg(formatRef(c->target)));
        if (c->target == c->owner) return fail(QStringLiteral("a constraint cannot target its own owner"));
    }
    if (!c->pole.isEmpty()) {
        Transform t;
        if (!refWorld(c->pole, &t)) return fail(QStringLiteral("pole '%1' not found").arg(formatRef(c->pole)));
    }
    if (c->type == Type::ParentOf && !c->hasOffset) {
        // Keep the owner exactly where it is when the constraint is added.
        Transform owner, target;
        if (c->owner.isBone()) {
            Ogre::Entity* e = entityByName(c->owner.object);
            owner = compose(entityWorld(e), derivedOf(boneOf(e, c->owner.bone)));
        } else {
            owner = derivedOf(nodeByName(c->owner.object));
        }
        refWorld(c->target, &target);
        c->offset = relativeTo(target, owner);
        c->hasOffset = true;
    }
    return true;
}

ConstraintManager::Result ConstraintManager::commit(const std::vector<Constraint>& next, const QString& label,
                                                   const QString& id, bool undoable)
{
    Result r;
    r.id = id;
    const QJsonObject before = document();
    m_cons = next;
    dropUnreferencedHandles();
    syncOwners();
    const QJsonObject after = document();
    if (undoable)
        if (UndoManager* um = UndoManager::getSingleton())
            um->push(new ConstraintDocCommand(label, before, after));
    emit constraintsChanged();
    r.ok = true;
    setStatus(label, true);
    return r;
}

bool ConstraintManager::applyDocument(const QJsonObject& doc, QString* error)
{
    std::vector<Constraint> next;
    if (!fromDocument(doc, &next, error)) return false;
    m_cons = std::move(next);
    if (doc.contains(QStringLiteral("handles"))) reconcileHandles(doc.value(QStringLiteral("handles")).toArray(), true);
    else dropUnreferencedHandles();
    syncOwners();
    emit constraintsChanged();
    return true;
}

void ConstraintManager::clear()
{
    m_cons.clear();
    dropUnreferencedHandles();
    syncOwners();
    emit constraintsChanged();
}

ConstraintManager::Result ConstraintManager::add(Constraint c, bool undoable)
{
    ensureSceneHook();
    Result r;
    QString err;
    if (!validate(&c, &err)) { r.error = err; setStatus(err, false); crumb("error", err); return r; }
    if (c.id.isEmpty() || find(c.id)) c.id = uniqueId(m_cons);
    std::vector<Constraint> next = m_cons;
    // Insert at the TOP of the owner's stack (just before its first entry).
    auto pos = std::find_if(next.begin(), next.end(), [&](const Constraint& x) { return x.owner == c.owner; });
    next.insert(pos, c);
    r = commit(next, QStringLiteral("Add %1 constraint").arg(AnimCon::typeLabel(c.type)), c.id, undoable);
    crumb("add", typeId(c.type) + QStringLiteral(" ") + formatRef(c.owner) + QStringLiteral(" → ") + formatRef(c.target));
    return r;
}

ConstraintManager::Result ConstraintManager::remove(const QString& id, bool undoable)
{
    Result r;
    r.id = id;
    if (!find(id)) { r.error = QStringLiteral("no constraint '%1'").arg(id); setStatus(r.error, false); return r; }
    std::vector<Constraint> next = m_cons;
    next.erase(std::remove_if(next.begin(), next.end(), [&](const Constraint& c) { return c.id == id; }), next.end());
    r = commit(next, QStringLiteral("Remove constraint"), id, undoable);
    crumb("remove", id);
    return r;
}

ConstraintManager::Result ConstraintManager::setParams(const QString& id, const QList<QPair<QString, QString>>& params,
                                                      const bool* enabled, bool undoable)
{
    Result r;
    r.id = id;
    std::vector<Constraint> next = m_cons;
    Constraint* c = nullptr;
    for (auto& x : next) if (x.id == id) c = &x;
    if (!c) { r.error = QStringLiteral("no constraint '%1'").arg(id); setStatus(r.error, false); return r; }
    for (const auto& p : params) {
        QString err;
        if (!applyParam(c, p.first, p.second, &err)) { r.error = err; setStatus(err, false); return r; }
    }
    if (enabled) c->enabled = *enabled;
    QString err;
    if (!params.isEmpty() && !validate(c, &err)) { r.error = err; setStatus(err, false); return r; }
    r = commit(next, params.isEmpty() ? (c->enabled ? QStringLiteral("Enable constraint") : QStringLiteral("Mute constraint"))
                                      : QStringLiteral("Edit constraint"),
               id, undoable);
    crumb(params.isEmpty() ? "enable" : "edit", id);
    return r;
}

ConstraintManager::Result ConstraintManager::move(const QString& id, int direction, bool undoable)
{
    Result r;
    r.id = id;
    std::vector<Constraint> next = m_cons;
    int i = -1;
    for (int k = 0; k < int(next.size()); ++k) if (next[size_t(k)].id == id) i = k;
    if (i < 0) { r.error = QStringLiteral("no constraint '%1'").arg(id); setStatus(r.error, false); return r; }
    // Swap with the neighbour in the SAME owner's stack.
    const Ref owner = next[size_t(i)].owner;
    int j = i + (direction < 0 ? -1 : 1);
    while (j >= 0 && j < int(next.size()) && !(next[size_t(j)].owner == owner)) j += (direction < 0 ? -1 : 1);
    if (j < 0 || j >= int(next.size())) {
        r.error = direction < 0 ? QStringLiteral("already at the top") : QStringLiteral("already at the bottom");
        setStatus(r.error, false);
        return r;
    }
    std::swap(next[size_t(i)], next[size_t(j)]);
    r = commit(next, QStringLiteral("Reorder constraints"), id, undoable);
    crumb("reorder", QStringLiteral("%1 %2").arg(id, direction < 0 ? QStringLiteral("up") : QStringLiteral("down")));
    return r;
}

// ---------------------------------------------------------------------------
// Bake
// ---------------------------------------------------------------------------

void ConstraintManager::restoreTracks(const QJsonArray& snapshots)
{
    Ogre::SceneManager* s = sceneMgr();
    for (const QJsonValue& v : snapshots) {
        const QJsonObject o = v.toObject();
        const QString kind = o.value(QStringLiteral("kind")).toString();
        if (kind == QLatin1String("bone")) {
            Ogre::Entity* e = entityByName(o.value(QStringLiteral("entity")).toString());
            Ogre::Bone* b = boneOf(e, o.value(QStringLiteral("bone")).toString());
            const std::string clip = o.value(QStringLiteral("clip")).toString().toStdString();
            if (!b || !e->getSkeleton()->hasAnimation(clip)) continue;
            Ogre::Animation* a = e->getSkeleton()->getAnimation(clip);
            const unsigned short h = b->getHandle();
            if (!o.value(QStringLiteral("hadTrack")).toBool()) {
                if (a->hasNodeTrack(h)) a->destroyNodeTrack(h);
            } else {
                writeTrack(a->hasNodeTrack(h) ? a->getNodeTrack(h) : a->createNodeTrack(h, b),
                           o.value(QStringLiteral("keys")).toArray());
            }
            refreshEntity(e);
        } else if (kind == QLatin1String("node") && s) {
            const QString clip = o.value(QStringLiteral("clip")).toString();
            Ogre::SceneNode* n = nodeByName(o.value(QStringLiteral("node")).toString());
            const bool existed = o.value(QStringLiteral("clipExisted")).toBool();
            if (!existed) {
                if (s->hasAnimation(clip.toStdString())) NodeAnimationManager::instance()->deleteClip(clip);
                continue;
            }
            if (!s->hasAnimation(clip.toStdString())) {
                NodeAnimationManager::instance()->createClip(clip, o.value(QStringLiteral("length")).toDouble(1.0));
                NodeAnimationManager::instance()->setClipEnabled(clip, true);
            }
            Ogre::Animation* a = s->getAnimation(clip.toStdString());
            a->setLength(float(o.value(QStringLiteral("length")).toDouble(a->getLength())));
            if (s->hasAnimationState(clip.toStdString())) s->getAnimationState(clip.toStdString())->setLength(a->getLength());
            Ogre::NodeAnimationTrack* t = nodeTrackFor(a, n);
            if (!o.value(QStringLiteral("hadTrack")).toBool()) {
                if (t) a->destroyNodeTrack(t->getHandle());
            } else if (n) {
                if (!t) {
                    NodeAnimationManager::instance()->addKeyframe(clip, QString::fromStdString(n->getName()), 0.0,
                                                                  n->getPosition(), n->getOrientation(), n->getScale());
                    t = nodeTrackFor(a, n);
                }
                if (t) writeTrack(t, o.value(QStringLiteral("keys")).toArray());
            }
            emit NodeAnimationManager::instance()->keyframesChanged(clip);
            emit NodeAnimationManager::instance()->clipsChanged();
        }
    }
}

ConstraintManager::Result ConstraintManager::bake(const BakeOptions& opts, bool undoable)
{
    Result r;
    Ogre::SceneManager* scene = sceneMgr();
    auto active = [](const Constraint& c) { return c.enabled && c.influence > 0.0; };

    // A bake works on whole owner STACKS, and on every owner whose bone it
    // keys: baking one constraint of a stack while a sibling stays live — or
    // keying an IK's parent/grandparent while a constraint OWNED by them stays
    // live — would apply that live constraint twice (once in the keys, once
    // at playback). Grow the owner set to a fixed point.
    QSet<QString> bakedOwners;
    for (const auto& c : m_cons)
        if (active(c) && (opts.ids.isEmpty() || opts.ids.contains(c.id))) bakedOwners.insert(ownerKey(c.owner));
    QSet<QString> bakedBones; // "entity/bone" whose keys the bake writes
    std::vector<Constraint> selected;
    for (bool grew = true; grew;) {
        grew = false;
        selected.clear();
        bakedBones.clear();
        for (const auto& c : m_cons) {
            if (!active(c) || !bakedOwners.contains(ownerKey(c.owner))) continue;
            selected.push_back(c);
            if (!c.owner.isBone()) continue;
            bakedBones.insert(c.owner.object + QLatin1Char('/') + c.owner.bone);
            Ogre::Bone* b = boneOf(entityByName(c.owner.object), c.owner.bone);
            if (c.type != Type::IK || !b) continue;
            Ogre::Node* mid = b->getParent();
            Ogre::Node* root = mid ? mid->getParent() : nullptr;
            for (Ogre::Node* n : {mid, root}) {
                if (!n) continue;
                const QString name = QString::fromStdString(n->getName());
                bakedBones.insert(c.owner.object + QLatin1Char('/') + name);
                const QString key = ownerKey(Ref{c.owner.object, name});
                if (bakedOwners.contains(key)) continue;
                for (const auto& x : m_cons)
                    if (active(x) && ownerKey(x.owner) == key) { bakedOwners.insert(key); grew = true; break; }
            }
        }
    }
    if (selected.empty() || !scene) {
        r.error = QStringLiteral("nothing to bake: no enabled constraint selected");
        setStatus(r.error, false);
        return r;
    }

    // Resolve every entity's target clip BEFORE touching anything, so a bake
    // that cannot complete changes nothing.
    QSet<QString> entities;
    for (const auto& c : selected) if (c.owner.isBone()) entities.insert(c.owner.object);
    QHash<QString, QString> clipFor;
    for (const QString& ename : entities) {
        Ogre::Entity* e = entityByName(ename);
        if (!e || !e->hasSkeleton()) continue;
        Ogre::SkeletonInstance* skel = e->getSkeleton();
        Ogre::AnimationStateSet* states = e->getAllAnimationStates();
        QString clip = opts.clip;
        if (clip.isEmpty() || !skel->hasAnimation(clip.toStdString())) {
            clip.clear();
            if (states)
                for (const auto& [n, st] : states->getAnimationStates())
                    if (st->getEnabled() && skel->hasAnimation(n)) { clip = QString::fromStdString(n); break; }
            auto* acc = AnimationControlController::instance();
            if (clip.isEmpty() && acc && acc->selectedEntityName() == ename && skel->hasAnimation(acc->selectedAnimation().toStdString()))
                clip = acc->selectedAnimation();
            if (clip.isEmpty() && skel->getNumAnimations() > 0) clip = QString::fromStdString(skel->getAnimation(0)->getName());
        }
        if (clip.isEmpty() || !states || !states->hasAnimationState(clip.toStdString())) {
            r.error = QStringLiteral("'%1' has no skeletal clip to bake into").arg(ename);
            setStatus(r.error, false);
            crumb("error", r.error);
            return r;
        }
        clipFor.insert(ename, clip);
    }

    // ---------------------------------------------------------------------
    // Phase 1 — SAMPLE everything with the scene untouched: every active
    // constraint live, original tracks in place. Nothing is written until
    // every owner has been sampled, so no owner ever reads another owner's
    // freshly baked track while that owner's constraint is still live.
    // ---------------------------------------------------------------------
    const int fps = std::clamp(opts.fps, 1, 240);
    struct SceneStateSave { std::string name; float time; };
    std::vector<SceneStateSave> sceneStates;
    for (const auto& [name, st] : scene->getAnimationStates()) sceneStates.push_back({name, st->getTimePosition()});
    auto setSceneTime = [&](double t) {
        for (const auto& [name, st] : scene->getAnimationStates())
            if (st->getEnabled()) st->setTimePosition(float(std::fmod(t, std::max(1e-3f, st->getLength()))));
        scene->_applySceneAnimations();
    };

    struct BoneBake { QString entity; QString clip; QMap<QString, QJsonArray> samples; };
    std::vector<BoneBake> boneBakes;
    for (auto cit = clipFor.cbegin(); cit != clipFor.cend(); ++cit) {
        BoneBake bb{cit.key(), cit.value(), {}};
        Ogre::Entity* e = entityByName(bb.entity);
        Ogre::AnimationStateSet* states = e->getAllAnimationStates();
        Ogre::Animation* anim = e->getSkeleton()->getAnimation(bb.clip.toStdString());
        // Play only the target clip while sampling; restore afterwards.
        struct Save { std::string name; bool enabled; float time; float weight; };
        std::vector<Save> saves;
        for (const auto& [n, st] : states->getAnimationStates()) {
            saves.push_back({n, st->getEnabled(), st->getTimePosition(), st->getWeight()});
            st->setEnabled(n == bb.clip.toStdString());
        }
        Ogre::AnimationState* state = states->getAnimationState(bb.clip.toStdString());
        state->setWeight(1.0f);
        const QString prefix = bb.entity + QLatin1Char('/');
        for (double t : times(anim->getLength(), fps)) {
            state->setTimePosition(float(t));
            setSceneTime(t);
            evaluate();
            for (const QString& tb : m_touchedBones) {
                if (!tb.startsWith(prefix) || !bakedBones.contains(tb)) continue;
                Ogre::Bone* b = boneOf(e, tb.mid(prefix.size()));
                if (!b) continue;
                const Ogre::Quaternion rot = b->getInitialOrientation().Inverse() * b->getOrientation();
                const Ogre::Vector3 pos = b->getPosition() - b->getInitialPosition();
                const Ogre::Vector3 sc = b->getScale() / b->getInitialScale();
                bb.samples[tb.mid(prefix.size())].append(trsKey(t, pos, rot, sc));
            }
        }
        for (const auto& sv : saves) {
            Ogre::AnimationState* st = states->getAnimationState(sv.name);
            st->setEnabled(sv.enabled);
            st->setTimePosition(sv.time);
            st->setWeight(sv.weight);
        }
        boneBakes.push_back(std::move(bb));
    }

    // Node owners: pick each node's clip and its length now; whether a clip
    // existed is recorded once per clip (two nodes may share a new one).
    double defaultLen = opts.nodeLength;
    if (defaultLen <= 0.0) {
        for (const QString& cl : NodeAnimationManager::instance()->listClips())
            defaultLen = std::max(defaultLen, NodeAnimationManager::instance()->clipLength(cl));
        if (defaultLen <= 0.0) defaultLen = 1.0;
    }
    struct NodeBake { QString node; QString clip; bool clipExisted; double length; QJsonArray keys; };
    std::vector<NodeBake> nodeBakes;
    QSet<QString> nodes;
    for (const auto& c : selected) if (!c.owner.isBone()) nodes.insert(c.owner.object);
    for (const QString& nname : nodes) {
        Ogre::SceneNode* node = nodeByName(nname);
        if (!node) continue;
        QString clip = opts.nodeClip;
        if (clip.isEmpty())
            for (const QString& cl : NodeAnimationManager::instance()->listClips())
                if (NodeAnimationManager::instance()->animatedNodes(cl).contains(nname)) { clip = cl; break; }
        if (clip.isEmpty()) clip = QString::fromLatin1(kDefaultNodeClip);
        const bool existed = scene->hasAnimation(clip.toStdString());
        NodeBake nb{nname, clip, existed, existed ? double(scene->getAnimation(clip.toStdString())->getLength()) : defaultLen, {}};
        for (double t : times(nb.length, fps)) {
            setSceneTime(t);
            evaluate();
            nb.keys.append(trsKey(t, node->getPosition(), node->getOrientation(), node->getScale()));
        }
        nodeBakes.push_back(std::move(nb));
    }
    for (const auto& sv : sceneStates)
        if (scene->hasAnimationState(sv.name)) scene->getAnimationState(sv.name)->setTimePosition(sv.time);

    // ---------------------------------------------------------------------
    // Phase 2 — WRITE the collected keys, snapshotting what they replace.
    // ---------------------------------------------------------------------
    QJsonArray before, after;
    int bakedKeys = 0;
    QStringList places;
    for (const BoneBake& bb : boneBakes) {
        Ogre::Entity* e = entityByName(bb.entity);
        Ogre::Animation* anim = e->getSkeleton()->getAnimation(bb.clip.toStdString());
        for (auto it = bb.samples.cbegin(); it != bb.samples.cend(); ++it) {
            Ogre::Bone* b = boneOf(e, it.key());
            const unsigned short h = b->getHandle();
            const bool had = anim->hasNodeTrack(h);
            QJsonObject snap{{QStringLiteral("kind"), QStringLiteral("bone")}, {QStringLiteral("entity"), bb.entity},
                             {QStringLiteral("bone"), it.key()}, {QStringLiteral("clip"), bb.clip}};
            QJsonObject b0 = snap, b1 = snap;
            b0[QStringLiteral("hadTrack")] = had;
            b0[QStringLiteral("keys")] = had ? readTrack(anim->getNodeTrack(h)) : QJsonArray{};
            writeTrack(had ? anim->getNodeTrack(h) : anim->createNodeTrack(h, b), it.value());
            b1[QStringLiteral("hadTrack")] = true;
            b1[QStringLiteral("keys")] = it.value();
            before.append(b0);
            after.append(b1);
            bakedKeys += int(it.value().size());
        }
        places << QStringLiteral("'%1' of %2 (%3 bones)").arg(bb.clip, bb.entity).arg(bb.samples.size());
        refreshEntity(e);
    }
    QSet<QString> touchedClips;
    for (const NodeBake& nb : nodeBakes) {
        Ogre::SceneNode* node = nodeByName(nb.node);
        if (!scene->hasAnimation(nb.clip.toStdString())) {
            NodeAnimationManager::instance()->createClip(nb.clip, nb.length);
            NodeAnimationManager::instance()->setClipEnabled(nb.clip, true);
        }
        Ogre::Animation* anim = scene->getAnimation(nb.clip.toStdString());
        Ogre::NodeAnimationTrack* track = nodeTrackFor(anim, node);
        QJsonObject snap{{QStringLiteral("kind"), QStringLiteral("node")}, {QStringLiteral("node"), nb.node},
                         {QStringLiteral("clip"), nb.clip}};
        QJsonObject b0 = snap, b1 = snap;
        b0[QStringLiteral("clipExisted")] = nb.clipExisted;
        b0[QStringLiteral("length")] = double(anim->getLength());
        b0[QStringLiteral("hadTrack")] = track != nullptr;
        b0[QStringLiteral("keys")] = readTrack(track);
        if (!track) {
            NodeAnimationManager::instance()->addKeyframe(nb.clip, nb.node, 0.0, node->getPosition(),
                                                          node->getOrientation(), node->getScale());
            track = nodeTrackFor(anim, node);
        }
        if (track) writeTrack(track, nb.keys);
        b1[QStringLiteral("clipExisted")] = true;
        b1[QStringLiteral("length")] = double(anim->getLength());
        b1[QStringLiteral("hadTrack")] = true;
        b1[QStringLiteral("keys")] = nb.keys;
        before.append(b0);
        after.append(b1);
        bakedKeys += int(nb.keys.size());
        places << QStringLiteral("node clip '%1' (%2)").arg(nb.clip, nb.node);
        touchedClips.insert(nb.clip);
    }
    for (const QString& clip : touchedClips) emit NodeAnimationManager::instance()->keyframesChanged(clip);
    if (!touchedClips.isEmpty()) emit NodeAnimationManager::instance()->clipsChanged();

    // Mute what was baked (the keys now carry the motion).
    const QJsonObject docBefore = document();
    for (auto& c : m_cons)
        for (const auto& sc : selected) if (c.id == sc.id) c.enabled = false;
    syncOwners();
    const QJsonObject docAfter = document();
    if (undoable)
        if (UndoManager* um = UndoManager::getSingleton())
            um->push(new ConstraintDocCommand(QStringLiteral("Bake constraints"), docBefore, docAfter, before, after));
    emit constraintsChanged();
    r.ok = true;
    setStatus(QStringLiteral("Baked %1 keyframes into %2; the baked constraints are muted.").arg(bakedKeys).arg(places.join(QStringLiteral(", "))), true);
    crumb("bake", QStringLiteral("%1 constraints, %2 keys").arg(selected.size()).arg(bakedKeys));
    return r;
}

// ---------------------------------------------------------------------------
// Sidecar
// ---------------------------------------------------------------------------

QString ConstraintManager::sidecarPath(const QString& assetPath)
{
    const QFileInfo fi(assetPath);
    return fi.dir().filePath(fi.completeBaseName() + QStringLiteral(".constraints.json"));
}

QJsonObject ConstraintManager::sidecarMeta(const QString& assetPath)
{
    QFile f(sidecarPath(assetPath));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("meta")).toObject();
}

bool ConstraintManager::writeSidecar(const QString& assetPath, const QStringList& objects, const QJsonObject& meta) const
{
    const QString path = sidecarPath(assetPath);
    std::vector<Constraint> keep;
    for (const auto& c : m_cons)
        if (objects.isEmpty() || objects.contains(c.owner.object)) keep.push_back(c);
    if (keep.empty()) {
        if (QFile::exists(path)) QFile::remove(path);
        return false;
    }
    QJsonObject doc = toDocument(keep);
    const QJsonArray handles = handlesJson(keep);
    if (!handles.isEmpty()) doc[QStringLiteral("handles")] = handles;
    if (!meta.isEmpty()) doc[QStringLiteral("meta")] = meta;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(doc).toJson(QJsonDocument::Indented));
    crumb("save", QStringLiteral("%1 constraints").arg(keep.size()));
    return f.commit();
}

namespace {
// How a constraint uses a node: its owner, target or pole slot.
enum class Slot { Owner, Target, Pole };
const Ref& refIn(const Constraint& c, Slot s)
{
    return s == Slot::Owner ? c.owner : s == Slot::Target ? c.target : c.pole;
}
struct HandleUse {
    QString owner;   // the constraint's owner (after the import rename)
    Type type;
    Slot slot;
};

// A handle hung from a node that the import renamed (it collided with an
// existing one) goes back under the RENAMED node, not the other character's.
QJsonObject withRenamedParent(QJsonObject entry, const std::function<Ref(Ref)>& rename)
{
    const QString parent = entry.value(QStringLiteral("parent")).toString();
    if (parent.isEmpty()) return entry;
    Ref r;
    r.object = parent;
    entry[QStringLiteral("parent")] = rename(r).object;
    return entry;
}

// The live handle an already-loaded copy of the same chain uses, if any.
QString existingHandleForChain(const std::vector<Constraint>& cons, const QList<HandleUse>& uses)
{
    // The same chain is already in the scene when a constraint with the same
    // owner and type uses a live handle in the same slot — whatever that
    // handle is called now (an earlier import may have renamed it).
    for (const HandleUse& u : uses)
        for (const auto& c : cons) {
            const Ref& r = refIn(c, u.slot);
            if (c.type != u.type || formatRef(c.owner) != u.owner || r.isEmpty() || r.isBone()) continue;
            if (const Ogre::SceneNode* n = nodeByName(r.object); n && ConstraintManager::isHandleNode(n)) return r.object;
        }
    return {};
}
} // namespace

QHash<QString, QString> ConstraintManager::importSidecarHandles(const QJsonArray& handles,
                                                                const std::vector<Constraint>& incoming,
                                                                const std::function<Ref(Ref)>& rename)
{
    QHash<QString, QList<HandleUse>> uses;   // file handle name -> how the file's constraints use it
    ClipImport clips;
    for (const auto& c : incoming) {
        const Ref owner = rename(c.owner);
        for (Slot s : {Slot::Owner, Slot::Target, Slot::Pole}) {
            const Ref& r = refIn(c, s);
            if (!r.isEmpty() && !r.isBone()) uses[r.object].append({formatRef(owner), c.type, s});
        }
        // The chain's own nodes: a same-named clip that animates them is OURS.
        clips.nodes.insert(owner.object);
        if (const Ogre::Entity* e = owner.isBone() ? entityByName(owner.object) : nullptr; e && e->getParentSceneNode())
            clips.nodes.insert(QString::fromStdString(e->getParentSceneNode()->getName()));
    }
    QHash<QString, QString> out;
    for (const QJsonValue& v : handles) {
        const QJsonObject o = v.toObject();
        const QString name = o.value(QStringLiteral("name")).toString();
        if (name.isEmpty()) continue;
        // Reload of a chain that is already here: reuse its handle. Anything
        // else (e.g. another character with the same bone names) gets its own.
        QString actual = existingHandleForChain(m_cons, uses.value(name));
        if (!actual.isEmpty())
            m_handles.insert(actual, o.value(QStringLiteral("role")).toString(QStringLiteral("target")));
        else
            actual = createHandleFromJson(withRenamedParent(o, rename), name, &clips);   // suffixes a taken name
        if (!actual.isEmpty() && actual != name) out.insert(name, actual);
    }
    return out;
}

int ConstraintManager::loadSidecar(const QString& assetPath, const QHash<QString, QString>& rename, QString* error)
{
    QFile f(sidecarPath(assetPath));
    if (!f.exists()) return 0;
    if (!f.open(QIODevice::ReadOnly)) { if (error) { *error = f.errorString(); } return -1; }
    std::vector<Constraint> file;
    const QJsonObject fileDoc = QJsonDocument::fromJson(f.readAll()).object();
    if (!fromDocument(fileDoc, &file, error)) return -1;
    ensureSceneHook();
    auto ren = [&](Ref r) { if (rename.contains(r.object)) { r.object = rename.value(r.object); } return r; };
    // IK handles (#560) are not part of the mesh file: recreate the ones the
    // sidecar lists, remapping their names when they collide.
    const QHash<QString, QString> handleRename =
        importSidecarHandles(fileDoc.value(QStringLiteral("handles")).toArray(), file, ren);
    auto renHandle = [&](Ref r) {
        if (!r.isBone() && handleRename.contains(r.object)) r.object = handleRename.value(r.object);
        return r;
    };
    std::vector<Constraint> next = m_cons;
    QSet<QString> taken;
    for (const auto& c : next) taken.insert(c.id);
    QSet<QString> reserved = taken;
    for (const auto& c : file) reserved.insert(c.id);
    // Same content (ignoring the id) on the same owner = already loaded:
    // re-importing an asset must not stack a second copy of its constraints.
    auto sameContent = [](const Constraint& a, const Constraint& b) {
        QJsonObject ja = toJson(a), jb = toJson(b);
        ja.remove(QStringLiteral("id"));
        jb.remove(QStringLiteral("id"));
        return ja == jb;
    };
    int added = 0;
    for (Constraint c : file) {
        c.owner = renHandle(ren(c.owner));
        c.target = renHandle(ren(c.target));
        c.pole = renHandle(ren(c.pole));
        if (std::any_of(next.begin(), next.end(), [&](const Constraint& x) { return sameContent(x, c); })) continue;
        ++added;
        if (taken.contains(c.id)) {
            int n = 1;
            QString id;
            do { id = QStringLiteral("con_%1").arg(n++); } while (reserved.contains(id) || taken.contains(id));
            c.id = id;
        }
        taken.insert(c.id);
        next.push_back(c);
    }
    m_cons = std::move(next);
    syncOwners();
    emit constraintsChanged();
    crumb("load", QStringLiteral("%1 constraints (%2 new)").arg(file.size()).arg(added));
    return added;
}

// ---------------------------------------------------------------------------
// QML helpers
// ---------------------------------------------------------------------------

namespace {
QVariantMap rowOf(const Constraint& c, bool bound)
{
    QVariantMap m;
    m[QStringLiteral("id")] = c.id;
    m[QStringLiteral("name")] = displayName(c);
    m[QStringLiteral("type")] = typeId(c.type);
    m[QStringLiteral("typeLabel")] = AnimCon::typeLabel(c.type);
    m[QStringLiteral("owner")] = formatRef(c.owner);
    m[QStringLiteral("target")] = formatRef(c.target);
    m[QStringLiteral("enabled")] = c.enabled;
    m[QStringLiteral("influence")] = c.influence;
    m[QStringLiteral("bound")] = bound;
    return m;
}
bool isBound(const Constraint& c)
{
    Transform t;
    const bool ownerOk = c.owner.isBone() ? boneOf(entityByName(c.owner.object), c.owner.bone) != nullptr
                                          : nodeByName(c.owner.object) != nullptr;
    return ownerOk && (!needsTarget(c.type) || refWorld(c.target, &t));
}
} // namespace

QVariantList ConstraintManager::constraintRows() const
{
    QVariantList rows;
    for (const auto& c : m_cons) rows << rowOf(c, isBound(c));
    return rows;
}

QVariantList ConstraintManager::rowsFor(const QString& owner) const
{
    Ref o;
    parseRef(owner, &o);
    QVariantList rows;
    for (const auto& c : m_cons) if (c.owner == o) rows << rowOf(c, isBound(c));
    return rows;
}

QVariantMap ConstraintManager::details(const QString& id) const
{
    const Constraint* c = find(id);
    if (!c) return {};
    QVariantMap m = toJson(*c).toVariantMap();
    m[QStringLiteral("typeLabel")] = AnimCon::typeLabel(c->type);
    m[QStringLiteral("aim")] = axisId(c->aimAxis);
    m[QStringLiteral("up")] = axisId(c->upAxis);
    m[QStringLiteral("x")] = c->useX; m[QStringLiteral("y")] = c->useY; m[QStringLiteral("z")] = c->useZ;
    m[QStringLiteral("limit_x")] = c->limitX; m[QStringLiteral("limit_y")] = c->limitY; m[QStringLiteral("limit_z")] = c->limitZ;
    m[QStringLiteral("min_x")] = c->minDeg.x; m[QStringLiteral("min_y")] = c->minDeg.y; m[QStringLiteral("min_z")] = c->minDeg.z;
    m[QStringLiteral("max_x")] = c->maxDeg.x; m[QStringLiteral("max_y")] = c->maxDeg.y; m[QStringLiteral("max_z")] = c->maxDeg.z;
    return m;
}

QString ConstraintManager::typeLabel(const QString& id) const
{
    Type t;
    return typeFromId(id, &t) ? AnimCon::typeLabel(t) : id;
}

QString ConstraintManager::ownerFromSelection() const
{
    // Pointer-membership checks against Ogre's registries before any
    // dereference (the selection can briefly hold destroyed objects).
    SelectionSet* sel = SelectionSet::getSingletonPtr();
    Ogre::SceneManager* scene = sceneMgr();
    if (!sel || !scene) return {};
    Ogre::Entity* ent = nullptr;
    const auto& entities = scene->getMovableObjects("Entity");
    for (Ogre::Entity* e : sel->getResolvedEntities())
        for (const auto& kv : entities) if (kv.second == e) { ent = e; break; }
    if (ent && ent->hasSkeleton()) {
        auto* acc = AnimationControlController::instance();
        if (acc && acc->selectedEntityName() == QString::fromStdString(ent->getName()) && !acc->selectedBone().isEmpty()
            && boneOf(ent, acc->selectedBone()))
            return QStringLiteral("bone:%1/%2").arg(QString::fromStdString(ent->getName()), acc->selectedBone());
    }
    std::function<bool(Ogre::Node*, Ogre::Node*)> live = [&](Ogre::Node* root, Ogre::Node* want) {
        if (root == want) return true;
        for (Ogre::Node* c : root->getChildren()) if (live(c, want)) return true;
        return false;
    };
    for (Ogre::SceneNode* n : sel->getNodesSelectionList()) {
        if (!n || !live(scene->getRootSceneNode(), n)) continue;
        const QString name = QString::fromStdString(n->getName());
        // A selected IK handle stands for the chain it drives (#560).
        if (m_handles.contains(name))
            if (const QString chain = chainOwnerOfHandle(name); !chain.isEmpty()) return chain;
        return QStringLiteral("node:%1").arg(name);
    }
    if (ent && ent->getParentSceneNode() && live(scene->getRootSceneNode(), ent->getParentSceneNode()))
        return QStringLiteral("node:%1").arg(QString::fromStdString(ent->getParentSceneNode()->getName()));
    return {};
}

QString ConstraintManager::chainOwnerOfHandle(const QString& handle) const
{
    const auto it = std::find_if(m_cons.begin(), m_cons.end(), [&](const Constraint& c) {
        return c.type == Type::IK
            && ((!c.target.isBone() && c.target.object == handle) || (!c.pole.isBone() && c.pole.object == handle));
    });
    return it == m_cons.end() ? QString() : formatRef(it->owner);
}

QStringList ConstraintManager::nodeNames() const
{
    QStringList out;
    if (Manager* m = Manager::getSingletonPtr())
        for (Ogre::SceneNode* n : m->getSceneNodes()) if (n) out << QString::fromStdString(n->getName());
    return out;
}

QStringList ConstraintManager::skinnedEntities() const
{
    QStringList out;
    if (Manager* m = Manager::getSingletonPtr())
        for (Ogre::Entity* e : m->getEntities()) if (e && e->hasSkeleton()) out << QString::fromStdString(e->getName());
    return out;
}

QStringList ConstraintManager::bonesOf(const QString& entity) const
{
    QStringList out;
    Ogre::Entity* e = entityByName(entity);
    if (e && e->hasSkeleton())
        for (unsigned short i = 0; i < e->getSkeleton()->getNumBones(); ++i)
            out << QString::fromStdString(e->getSkeleton()->getBone(i)->getName());
    return out;
}

QStringList ConstraintManager::clipsOf(const QString& entity) const
{
    QStringList out;
    Ogre::Entity* e = entityByName(entity);
    if (e && e->hasSkeleton())
        for (unsigned short i = 0; i < e->getSkeleton()->getNumAnimations(); ++i)
            out << QString::fromStdString(e->getSkeleton()->getAnimation(i)->getName());
    return out;
}

bool ConstraintManager::addFromUi(const QString& typeStr, const QString& owner, const QString& target, const QString& pole)
{
    Constraint c;
    QString err;
    if (!typeFromId(typeStr, &c.type)) { setStatus(QStringLiteral("unknown constraint type '%1'").arg(typeStr), false); return false; }
    if (!parseRef(owner, &c.owner, &err) || !parseRef(target, &c.target, &err) || !parseRef(pole, &c.pole, &err)) {
        setStatus(err, false);
        return false;
    }
    if (!needsTarget(c.type)) c.target = Ref{};
    if (c.type != Type::IK) c.pole = Ref{};
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"), QStringLiteral("Constraints: add %1").arg(typeStr));
    return add(c).ok;
}

bool ConstraintManager::createIkChainFromUi(const QString& owner, bool withPole)
{
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"), QStringLiteral("Constraints: create IK chain"));
    return createIkChain(owner, withPole).ok;
}

bool ConstraintManager::removeFromUi(const QString& id) { return remove(id).ok; }
bool ConstraintManager::setEnabledFromUi(const QString& id, bool enabled) { return setParams(id, {}, &enabled).ok; }
bool ConstraintManager::setParamFromUi(const QString& id, const QString& key, const QString& value)
{
    return setParams(id, {{key, value}}, nullptr).ok;
}
bool ConstraintManager::moveFromUi(const QString& id, int direction) { return move(id, direction).ok; }

bool ConstraintManager::bakeFromUi(const QString& owner, const QString& clip, int fps)
{
    BakeOptions o;
    Ref r;
    parseRef(owner, &r);
    for (const auto& c : m_cons) if (c.enabled && (r.isEmpty() || c.owner == r)) o.ids << c.id;
    o.clip = clip;
    o.fps = fps > 0 ? fps : 30;
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"), QStringLiteral("Constraints: bake"));
    return bake(o).ok;
}

// ---------------------------------------------------------------------------
// IK chains + handles (#560)
// ---------------------------------------------------------------------------

QJsonObject ConstraintManager::document() const
{
    QJsonObject d = toDocument(m_cons);
    d[QStringLiteral("handles")] = handlesJson(m_cons);
    return d;
}

bool ConstraintManager::isHandleEntity(const Ogre::MovableObject* obj)
{
    const auto* e = dynamic_cast<const Ogre::Entity*>(obj);
    return e && e->getMesh() && e->getMesh()->getName() == kHandleMesh;
}

bool ConstraintManager::isHandleNode(const Ogre::SceneNode* node)
{
    if (!node) return false;
    for (const Ogre::MovableObject* o : node->getAttachedObjects())
        if (isHandleEntity(o)) return true;
    return false;
}

QStringList ConstraintManager::handleNames() const
{
    QStringList out = m_handles.keys();
    out.sort();
    return out;
}

namespace {
QString parentNameOf(const Ogre::SceneNode* n);
} // namespace

QJsonArray ConstraintManager::handlesJson(const std::vector<Constraint>& only) const
{
    QJsonArray arr;
    QStringList names = referencedNodes(only).values();
    names.sort();   // stable sidecars
    for (const QString& name : names) {
        if (!m_handles.contains(name)) continue;
        Ogre::SceneNode* n = nodeByName(name);
        if (!n) continue;
        const Ogre::Vector3 p = n->_getDerivedPosition();
        arr.append(QJsonObject{{QStringLiteral("name"), name},
                               {QStringLiteral("role"), m_handles.value(name)},
                               {QStringLiteral("position"), QJsonArray{p.x, p.y, p.z}},
                               {QStringLiteral("radius"), double(n->getScale().x)},
                               {QStringLiteral("parent"), parentNameOf(n)},
                               {QStringLiteral("tracks"), handleTracksJson(n)}});
    }
    return arr;
}

QJsonArray ConstraintManager::handleTracksJson(const Ogre::SceneNode* node)
{
    QJsonArray out;
    Manager* mgr = Manager::getSingletonPtr();
    Ogre::SceneManager* scene = mgr ? mgr->getSceneMgr() : nullptr;
    if (!scene || !node) return out;
    for (unsigned short ai = 0; ai < scene->getNumAnimations(); ++ai) {
        Ogre::Animation* anim = scene->getAnimation(ai);
        if (!anim) continue;
        for (const auto& [handle, track] : anim->_getNodeTrackList()) {
            if (!track || track->getAssociatedNode() != node) continue;
            QJsonArray keys;
            for (unsigned short k = 0; k < track->getNumKeyFrames(); ++k) {
                const Ogre::TransformKeyFrame* kf = track->getNodeKeyFrame(k);
                const Ogre::Vector3& t = kf->getTranslate();
                const Ogre::Quaternion& q = kf->getRotation();
                const Ogre::Vector3& sc = kf->getScale();
                keys.append(QJsonObject{{QStringLiteral("time"), double(kf->getTime())},
                                        {QStringLiteral("t"), QJsonArray{t.x, t.y, t.z}},
                                        {QStringLiteral("r"), QJsonArray{q.w, q.x, q.y, q.z}},
                                        {QStringLiteral("s"), QJsonArray{sc.x, sc.y, sc.z}}});
            }
            const bool enabled = scene->hasAnimationState(anim->getName())
                && scene->getAnimationState(anim->getName())->getEnabled();
            out.append(QJsonObject{{QStringLiteral("clip"), QString::fromStdString(anim->getName())},
                                   {QStringLiteral("length"), double(anim->getLength())},
                                   {QStringLiteral("enabled"), enabled},
                                   {QStringLiteral("keys"), keys}});
        }
    }
    return out;
}

namespace {
// The parent a handle hangs from, "" for the scene root.
QString parentNameOf(const Ogre::SceneNode* n)
{
    const Ogre::Node* p = n ? n->getParent() : nullptr;
    Manager* mgr = Manager::getSingletonPtr();
    if (!p || !mgr || p == mgr->getSceneMgr()->getRootSceneNode()) return {};
    return QString::fromStdString(p->getName());
}

bool readFiniteVec(const QJsonValue& v, float def, Ogre::Vector3* out)
{
    const QJsonArray a = v.toArray();
    for (int i = 0; i < 3; ++i) {
        const double d = a.at(i).toDouble(def);
        if (!std::isfinite(float(d))) return false;   // also rejects 1e300 (inf as a float)
        (*out)[i] = float(d);
    }
    return true;
}

// Which clip a restored track goes into. Undo/redo (no import context) puts
// it back in the clip it came from. A sidecar import puts it in the clip of
// that name only when the clip already animates THIS chain (Open Scene
// rebuilt it from the file); an unrelated clip of the same name — another
// character's — gets a fresh, separate clip so both keep their own playback.
QString clipForImport(const QString& clip, ConstraintManager::ClipImport* ctx, Ogre::SceneManager* scene)
{
    if (!ctx) return clip;
    if (auto it = ctx->rename.constFind(clip); it != ctx->rename.constEnd()) return *it;
    QString target = clip;
    if (scene->hasAnimation(clip.toStdString())) {
        const QStringList animated = NodeAnimationManager::instance()->animatedNodes(clip);
        const bool ours = std::any_of(animated.begin(), animated.end(), [&](const QString& n) { return ctx->nodes.contains(n); });
        for (int n = 1; !ours && scene->hasAnimation(target.toStdString()); ++n) target = clip + QString::number(n);
    }
    ctx->rename.insert(clip, target);
    return target;
}
} // namespace

void ConstraintManager::restoreHandleTracks(const QString& nodeName, const QJsonArray& tracks, ClipImport* ctx)
{
    Manager* mgr = Manager::getSingletonPtr();
    Ogre::SceneManager* scene = mgr ? mgr->getSceneMgr() : nullptr;
    NodeAnimationManager* nam = NodeAnimationManager::instance();
    if (!scene || !nam) return;
    for (const QJsonValue& tv : tracks) {
        const QJsonObject t = tv.toObject();
        const QString clip = clipForImport(t.value(QStringLiteral("clip")).toString(), ctx, scene);
        const double length = t.value(QStringLiteral("length")).toDouble(1.0);
        if (clip.isEmpty() || !(length > 0) || !std::isfinite(float(length))) continue;
        if (!scene->hasAnimation(clip.toStdString())) {
            if (!nam->createClip(clip, length)) continue;
        } else if (Ogre::Animation* a = scene->getAnimation(clip.toStdString()); a->getLength() < length) {
            // The clip was rebuilt shorter without this node: extend it AND its
            // state, or playback wraps before the handle's later keys.
            a->setLength(float(length));
            if (scene->hasAnimationState(clip.toStdString()))
                scene->getAnimationState(clip.toStdString())->setLength(float(length));
        }
        for (const QJsonValue& kv : t.value(QStringLiteral("keys")).toArray()) {
            const QJsonObject k = kv.toObject();
            Ogre::Vector3 pos, sc;
            const QJsonArray r = k.value(QStringLiteral("r")).toArray();
            const Ogre::Quaternion q(float(r.at(0).toDouble(1)), float(r.at(1).toDouble()),
                                     float(r.at(2).toDouble()), float(r.at(3).toDouble()));
            if (!readFiniteVec(k.value(QStringLiteral("t")), 0.0f, &pos) || !readFiniteVec(k.value(QStringLiteral("s")), 1.0f, &sc)
                || q.isNaN())
                continue;
            nam->addKeyframe(clip, nodeName, k.value(QStringLiteral("time")).toDouble(), pos, q, sc);
        }
        // Playing stays playing, also in a clip something else rebuilt; a
        // stopped saved clip never stops a clip that is running.
        if (t.value(QStringLiteral("enabled")).toBool(false)) { nam->setClipEnabled(clip, true); }
        emit nam->keyframesChanged(clip);
    }
    if (!tracks.isEmpty()) emit nam->clipsChanged();
}

QString ConstraintManager::createHandleFromJson(const QJsonObject& o, const QString& name, ClipImport* ctx)
{
    const QString role = o.value(QStringLiteral("role")).toString(QStringLiteral("target"));
    Ogre::Vector3 pos;
    const double r = o.value(QStringLiteral("radius")).toDouble(0.05);
    if (!readFiniteVec(o.value(QStringLiteral("position")), 0.0f, &pos) || !std::isfinite(float(r))) {
        setStatus(QStringLiteral("IK handle '%1' has an invalid position or radius; skipped").arg(name), false);
        return {};
    }
    const QString actual = createHandle(name, role, pos, float(r > 0 ? r : 0.05));
    if (actual.isEmpty()) return actual;
    // Back under the node it hung from (world position kept), so its LOCAL
    // keys drive the same trajectory as before.
    const QString parent = o.value(QStringLiteral("parent")).toString();
    if (Ogre::SceneNode* pn = parent.isEmpty() ? nullptr : nodeByName(parent))
        if (Manager* mgr = Manager::getSingletonPtr()) mgr->reparentNode(nodeByName(actual), pn);
    if (ctx) ctx->nodes.insert(actual);
    restoreHandleTracks(actual, o.value(QStringLiteral("tracks")).toArray(), ctx);
    return actual;
}

QString ConstraintManager::createHandle(const QString& name, const QString& role, const Ogre::Vector3& pos, float radius)
{
    Manager* mgr = Manager::getSingletonPtr();
    if (!mgr || !mgr->getSceneMgr()) return {};
    ensureHandleMesh();
    Ogre::SceneNode* node = mgr->addSceneNode(name);   // suffixes the name when taken
    node->setPosition(pos);
    node->setScale(Ogre::Vector3(radius));
    Ogre::Entity* ent = mgr->createEntity(node, Ogre::MeshManager::getSingleton().getByName(
                                                   kHandleMesh, Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME));
    ent->setMaterialName(handleMaterial(role));
    ent->setCastShadows(false);
    ent->setRenderQueueGroup(Ogre::RENDER_QUEUE_OVERLAY - 1);
    const QString actual = QString::fromStdString(node->getName());
    m_handles.insert(actual, role);
    SentryReporter::addBreadcrumb(QStringLiteral("scene.skel.ik.handle"), QStringLiteral("create %1 %2").arg(role, actual));
    return actual;
}

void ConstraintManager::destroyHandle(const QString& name)
{
    m_handles.remove(name);
    m_nodeStates.remove(name);
    Manager* mgr = Manager::getSingletonPtr();
    Ogre::SceneNode* n = nodeByName(name);
    if (!mgr || !n || !isHandleNode(n)) return;   // never destroy a node the user owns
    if (SelectionSet* sel = SelectionSet::getSingletonPtr()) {
        // Only what dies with the handle leaves the selection.
        sel->removeOne(n);
        for (Ogre::MovableObject* o : n->getAttachedObjects())
            if (auto* ent = dynamic_cast<Ogre::Entity*>(o)) sel->removeOne(ent);
    }
    // A prop the user parented under the handle outlives it (world transform
    // kept): it moves up to the handle's parent instead of being destroyed.
    std::vector<Ogre::SceneNode*> children;
    for (Ogre::Node* c : n->getChildren())
        if (auto* sn = dynamic_cast<Ogre::SceneNode*>(c)) children.push_back(sn);
    auto* up = static_cast<Ogre::SceneNode*>(n->getParent());
    for (Ogre::SceneNode* c : children) mgr->reparentNode(c, up ? up : mgr->getSceneMgr()->getRootSceneNode());
    mgr->destroySceneNode(n);
    SentryReporter::addBreadcrumb(QStringLiteral("scene.skel.ik.handle"), QStringLiteral("destroy %1").arg(name));
}

void ConstraintManager::dropUnreferencedHandles()
{
    const QSet<QString> used = referencedNodes(m_cons);
    for (const QString& name : m_handles.keys())
        if (!used.contains(name)) destroyHandle(name);
}

void ConstraintManager::reconcileHandles(const QJsonArray& wanted, bool destroyUnlisted)
{
    QSet<QString> listed;
    for (const QJsonValue& v : wanted) {
        const QJsonObject o = v.toObject();
        const QString name = o.value(QStringLiteral("name")).toString();
        if (name.isEmpty()) continue;
        listed.insert(name);
        const QString role = o.value(QStringLiteral("role")).toString(QStringLiteral("target"));
        if (Ogre::SceneNode* existing = nodeByName(name)) {
            // Keep it where the user left it; adopt a handle we lost track of.
            if (isHandleNode(existing)) m_handles.insert(name, role);
            continue;
        }
        createHandleFromJson(o, name, nullptr);
    }
    if (destroyUnlisted)
        for (const QString& name : m_handles.keys())
            if (!listed.contains(name)) destroyHandle(name);
}

ConstraintManager::IkChainResult ConstraintManager::createIkChain(const QString& ownerRef, bool withPole, bool undoable,
                                                                 const std::optional<Ogre::Vector3>& targetPos,
                                                                 const std::optional<Ogre::Vector3>& polePos)
{
    ensureSceneHook();
    IkChainResult r;
    auto fail = [&](const QString& m) {
        r.error = m;
        setStatus(m, false);
        SentryReporter::addBreadcrumb(QStringLiteral("scene.skel.ik.error"), m);
        return r;
    };
    Ref owner;
    QString err;
    if (!parseRef(ownerRef, &owner, &err)) return fail(err);
    if (!owner.isBone())
        return fail(QStringLiteral("an IK chain needs a bone owner: the END bone (a hand or a foot), as bone:Entity/Bone"));
    Ogre::Entity* e = entityByName(owner.object);
    Ogre::Bone* end = boneOf(e, owner.bone);
    if (!end) return fail(QStringLiteral("'%1' has no bone '%2'").arg(owner.object, owner.bone));
    auto* mid = dynamic_cast<Ogre::Bone*>(end->getParent());
    auto* root = mid ? dynamic_cast<Ogre::Bone*>(mid->getParent()) : nullptr;
    if (!root)
        return fail(QStringLiteral("IK needs the END bone of a 2-bone chain: '%1' has no parent and grandparent bone")
                        .arg(owner.bone));

    // Place the handles on the pose that is on screen right now.
    evaluate();
    const Transform ew = entityWorld(e);
    const Ogre::Vector3 A = compose(ew, derivedOf(root)).position;
    const Ogre::Vector3 B = compose(ew, derivedOf(mid)).position;
    const Ogre::Vector3 C = compose(ew, derivedOf(end)).position;
    const float chain = (B - A).length() + (C - B).length();
    if ((B - A).length() < 1e-6f || (C - B).length() < 1e-6f)
        return fail(QStringLiteral("the chain ending at '%1' has a zero-length segment: IK cannot bend it").arg(owner.bone));
    const float radius = chain * 0.06f;

    for (const auto* v : {&targetPos, &polePos})
        if (*v && (v->value().isNaN() || !std::isfinite(v->value().x) || !std::isfinite(v->value().y)
                   || !std::isfinite(v->value().z)))
            return fail(QStringLiteral("handle positions must be finite numbers"));
    const QJsonObject before = document();
    const QString base = QStringLiteral("IK_%1").arg(owner.bone);
    r.target = createHandle(base + QStringLiteral("_target"), QStringLiteral("target"), targetPos.value_or(C), radius);
    if (r.target.isEmpty()) return fail(QStringLiteral("no scene to create the IK handles in"));
    if (withPole) {
        const Ogre::Vector3 P = defaultPolePosition(A, B, C, ew.rotation * Ogre::Vector3::UNIT_Z,
                                                    ew.rotation * Ogre::Vector3::UNIT_Y, chain * 0.5f);
        r.pole = createHandle(base + QStringLiteral("_pole"), QStringLiteral("pole"), polePos.value_or(P), radius * 0.75f);
    }

    Constraint c;
    c.type = Type::IK;
    c.owner = owner;
    c.target.object = r.target;
    if (withPole) c.pole.object = r.pole;
    const Result added = add(c, /*undoable=*/false);
    if (!added.ok) {
        destroyHandle(r.target);
        if (!r.pole.isEmpty()) destroyHandle(r.pole);
        return fail(added.error);
    }
    r.id = added.id;
    r.ok = true;
    if (undoable)
        if (UndoManager* um = UndoManager::getSingleton())
            um->push(new ConstraintDocCommand(QStringLiteral("Create IK chain (%1)").arg(owner.bone), before, document()));
    // Ready to drag: select the target handle.
    if (SelectionSet* sel = SelectionSet::getSingletonPtr())
        if (Ogre::SceneNode* t = nodeByName(r.target)) sel->selectOne(t);
    SentryReporter::addBreadcrumb(QStringLiteral("scene.skel.ik.create"),
                                  QStringLiteral("%1 pole=%2").arg(formatRef(owner), withPole ? QStringLiteral("yes") : QStringLiteral("no")));
    setStatus(QStringLiteral("IK chain on %1: move the target handle%2").arg(owner.bone,
              withPole ? QStringLiteral(" (the pole sets the bend direction)") : QString()), true);
    return r;
}
