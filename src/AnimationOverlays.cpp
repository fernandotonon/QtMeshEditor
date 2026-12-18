#include "AnimationOverlays.h"
#include "Manager.h"
#include "SkinWeightController.h"

AnimationOverlays::AnimationOverlays(QObject* parent) : QObject(parent)
{
    // Clean up ALL skeleton debug/weight overlays before scene is cleared.
    // This must happen before any nodes are destroyed so that SkeletonDebug
    // timers don't fire with dangling entity pointers during teardown.
    connect(Manager::getSingleton(), &Manager::sceneClearing, this, [this]() {
        disableAllSkeletonDebug();
    });

    connect(Manager::getSingleton(), &Manager::sceneNodeDestroyed, this, [this](Ogre::SceneNode* const& node) {
        // Clean up any remaining SkeletonDebug and BoneWeightOverlay instances
        // for entities attached to this node (e.g. single-node deletion).
        QList<Ogre::Entity*> entities;
        for(auto* obj : node->getAttachedObjects())
        {
            if(obj->getMovableType() == "Entity")
                entities.append(static_cast<Ogre::Entity*>(obj));
        }
        for(auto* entity : entities)
        {
            delete mWeightOverlays.take(entity);
            delete mShowSkeleton.take(entity);
        }
    });

}

AnimationOverlays::~AnimationOverlays()
{
    // The owning panel may already be destroying its controls.
    blockSignals(true);
    disableAllSkeletonDebug();
}

bool AnimationOverlays::isSkeletonShown(Ogre::Entity * entity) const
{
    return mShowSkeleton.contains(entity) && mShowSkeleton.find(entity).value()->bonesShown();
}

bool AnimationOverlays::isSkeletonDebugActive(Ogre::Entity* entity) const
{
    // "Active" means the user-visible skeleton overlay (bones), not a
    // rest-pose ghost host that happens to share SkeletonDebug.
    return isSkeletonShown(entity);
}

bool AnimationOverlays::isBoneWeightsShown(Ogre::Entity* entity) const
{
    return mWeightOverlays.contains(entity);
}

bool AnimationOverlays::toggleSkeletonDebug(Ogre::Entity* entity, bool show)
{
    if (!entity || !entity->hasSkeleton())
        return false;

    SkeletonDebug* sd;
    if (mShowSkeleton.contains(entity))
        sd = mShowSkeleton.value(entity);
    else
    {
        sd = new SkeletonDebug(entity, Manager::getSingleton()->getSceneMgr(), 0.1f, 0.01f);
        mShowSkeleton.insert(entity, sd);
    }

    sd->showBones(show);

    if (!show && mShowSkeleton.contains(entity))
    {
        sd->showAxes(false);
        sd->showNames(false);
        // Keep the host alive when rest-pose ghost still needs it.
        if (!sd->restGhostShown()) {
            mShowSkeleton.remove(entity);
            // QMap of raw pointers doesn't own — delete explicitly. Without
            // this, the SkeletonDebug + its QTimer (which fires every tick
            // touching mBoneEntities) leaks. On the next enable, a *new*
            // SkeletonDebug attaches new visuals, the leaked one's timer
            // races with the new attachments via attachObjectToBone, and
            // touches dangling Ogre::Entity pointers → SIGSEGV at 0xf8.
            delete sd; // NOSONAR — manual delete needed since QMap doesn't own
        }
    }
    else if (show && mWeightOverlays.contains(entity))
    {
        // Reconnect to existing bone weight overlay so bone clicks update it
        auto* overlay = mWeightOverlays.value(entity);
        connect(sd, &SkeletonDebug::boneSelected, overlay, &BoneWeightOverlay::setSelectedBone);
        if (sd->selectedBoneIndex() >= 0)
            overlay->setSelectedBone(static_cast<unsigned short>(sd->selectedBoneIndex()));
    }

    emit overlaysChanged();
    return true;
}

bool AnimationOverlays::toggleBoneWeights(Ogre::Entity* entity, bool show)
{
    if (!entity)
        return false;
    // Showing needs a skeleton; HIDING must work without one — after
    // RemoveSkeletonCommand the entity has no skeleton but its overlay (and
    // weight-paint session) still exist and must be torn down.
    if (show && !entity->hasSkeleton())
        return false;

    if (show)
    {
        if (mWeightOverlays.contains(entity))
            return true; // already shown

        auto* overlay = new BoneWeightOverlay(entity, Manager::getSingleton()->getSceneMgr());
        mWeightOverlays.insert(entity, overlay);

        if (mShowSkeleton.contains(entity))
        {
            auto* sd = mShowSkeleton.value(entity);
            connect(sd, &SkeletonDebug::boneSelected, overlay, &BoneWeightOverlay::setSelectedBone);
            if (sd->selectedBoneIndex() >= 0)
                overlay->setSelectedBone(static_cast<unsigned short>(sd->selectedBoneIndex()));
        }

        // Adopt the CURRENT weight-paint state. Paint mode may already be on
        // (the user can enable painting before switching the heat map on), and a
        // brand-new overlay defaults to no dots — so without this the dots never
        // appear for that ordering, which is exactly how it was first reported.
        overlay->setShowVertices(SkinWeightController::instance()->weightPaintEnabled());

        overlay->setVisible(true);
    }
    else
    {
        if (mWeightOverlays.contains(entity))
        {
            delete mWeightOverlays.value(entity);
            mWeightOverlays.remove(entity);
        }

        // Weight painting is meaningless without the heat map — the user would
        // be editing weights with no feedback at all — so hiding the overlay
        // leaves paint mode too. Enforced HERE rather than at each caller
        // because every path (Inspector checkbox, MCP, and the selection /
        // mode-change cleanups in PropertiesPanelController) funnels through
        // this one method.
        auto* weights = SkinWeightController::instance();
        if (weights && weights->weightPaintEnabled())
            weights->setWeightPaintEnabled(false);
    }

    emit overlaysChanged();
    return true;
}

void AnimationOverlays::rebuildSkeletonOverlays(Ogre::Entity* entity)
{
    if (!entity)
        return;
    if (!entity->hasSkeleton()) {
        // The skeleton was REMOVED (RemoveSkeletonCommand) — any live overlay
        // for this entity holds pointers into the destroyed SkeletonInstance
        // and its per-tick update would dereference them. Tear both down;
        // toggleBoneWeights(false) also exits weight-paint mode (the funnel).
        toggleBoneWeights(entity, false);
        if (mShowSkeleton.contains(entity)) {
            delete mShowSkeleton.value(entity); // NOSONAR — QMap doesn't own
            mShowSkeleton.remove(entity);
        }
        emit overlaysChanged();
        // The skeletal clips died with the skeleton — rebuild the animation
        // table too, or the poll timer keeps asking the entity for states
        // that no longer exist.
        emit animationsChanged();
        return;
    }

    if (mShowSkeleton.contains(entity))
        mShowSkeleton.value(entity)->rebuildVisuals();
    if (mWeightOverlays.contains(entity))
        mWeightOverlays.value(entity)->rebuildVisuals();

    emit overlaysChanged();
}

void AnimationOverlays::setRestPoseGhostVisible(bool show)
{
    auto* mgr = Manager::getSingletonPtr();
    if (!mgr) return;

    if (show) {
        // Create a SkeletonDebug host when needed, but do NOT enable bone
        // visuals — rest ghost is independent of the Skeleton checkbox.
        for (Ogre::Entity* ent : mgr->getEntities()) {
            if (!ent || ent->getMovableType() != "Entity" || !ent->hasSkeleton())
                continue;
            // Skip rest-pose ghost mesh entities (name suffix from SkeletonDebug).
            if (QString::fromStdString(ent->getName()).endsWith(QStringLiteral("_restGhostMesh")))
                continue;
            SkeletonDebug* sd = nullptr;
            if (mShowSkeleton.contains(ent)) {
                sd = mShowSkeleton.value(ent);
            } else {
                sd = new SkeletonDebug(ent, mgr->getSceneMgr(), 0.1f, 0.01f);
                mShowSkeleton.insert(ent, sd);
            }
            sd->showRestGhost(true);
        }
        return;
    }

    // Hide ghost only. Destroy hosts that exist solely for the ghost
    // (bones never shown) so we don't leave invisible SkeletonDebug timers.
    QList<Ogre::Entity*> toRemove;
    for (auto it = mShowSkeleton.begin(); it != mShowSkeleton.end(); ++it) {
        SkeletonDebug* sd = it.value();
        if (!sd) continue;
        sd->showRestGhost(false);
        if (!sd->bonesShown())
            toRemove.append(it.key());
    }
    for (Ogre::Entity* ent : toRemove) {
        SkeletonDebug* sd = mShowSkeleton.take(ent);
        delete sd; // NOSONAR — QMap doesn't own
    }
}

SkeletonDebug* AnimationOverlays::getSkeletonDebug(Ogre::Entity* entity) const
{
    if (mShowSkeleton.contains(entity))
        return mShowSkeleton.value(entity);
    return nullptr;
}

BoneWeightOverlay* AnimationOverlays::getBoneWeightOverlay(Ogre::Entity* entity) const
{
    if (mWeightOverlays.contains(entity))
        return mWeightOverlays.value(entity);
    return nullptr;
}

void AnimationOverlays::disableAllSkeletonDebug()
{
    for(BoneWeightOverlay *overlay : mWeightOverlays.values())
    {
        delete overlay;
    }
    mWeightOverlays.clear();

    for(SkeletonDebug *sd : mShowSkeleton.values())
    {
        sd->showAxes(false);
        sd->showBones(false);
        delete sd;
    }

    mShowSkeleton.clear();
    emit overlaysChanged();
}
