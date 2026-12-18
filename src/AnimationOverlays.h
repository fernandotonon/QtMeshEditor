#pragma once

#include "SkeletonDebug.h"
#include "BoneWeightOverlay.h"
#include <QObject>
#include <QMap>

// Ogre geometry belongs to the scene, independent of any animation panel.
class AnimationOverlays : public QObject
{
    Q_OBJECT
public:
    explicit AnimationOverlays(QObject* parent);
    ~AnimationOverlays() override;
    bool isSkeletonShown(Ogre::Entity*entity) const;
    bool isSkeletonDebugActive(Ogre::Entity* entity) const;
    bool isBoneWeightsShown(Ogre::Entity* entity) const;
    bool toggleSkeletonDebug(Ogre::Entity* entity, bool show);
    bool toggleBoneWeights(Ogre::Entity* entity, bool show);
    /// Recreate skeleton/weight overlays after rig structure edits
    /// (entity->_initialise invalidates TagPoint attachments).
    void rebuildSkeletonOverlays(Ogre::Entity* entity);
    /// Rest-pose ghost overlay on all active SkeletonDebug instances (#557).
    void setRestPoseGhostVisible(bool show);
    SkeletonDebug* getSkeletonDebug(Ogre::Entity* entity) const;
    BoneWeightOverlay* getBoneWeightOverlay(Ogre::Entity* entity) const;

    void disableAllSkeletonDebug();

signals:
    void overlaysChanged();
    void animationsChanged();

private:
    QMap<Ogre::Entity*, SkeletonDebug*> mShowSkeleton;
    QMap<Ogre::Entity*, BoneWeightOverlay*> mWeightOverlays;
};
