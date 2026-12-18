#ifndef ANIMATIONWIDGET_H
#define ANIMATIONWIDGET_H

#include <QWidget>
#include "AnimationOverlays.h"
#include <QMap>
#include <QScopedPointer>
#include <QTimer>
#include "SkeletonDebug.h"
#include "BoneWeightOverlay.h"
#include "ui_animationwidget.h"

namespace Ogre{
    class AnimationState;
}

class AnimationWidget : public QWidget
{
    Q_OBJECT

public:
    explicit AnimationWidget(QWidget *parent = nullptr);
    ~AnimationWidget() override;
    bool isSkeletonShown(Ogre::Entity*entity) const { return overlays.isSkeletonShown(entity); }
    bool isSkeletonDebugActive(Ogre::Entity* entity) const { return overlays.isSkeletonDebugActive(entity); }
    bool isBoneWeightsShown(Ogre::Entity* entity) const { return overlays.isBoneWeightsShown(entity); }
    bool toggleSkeletonDebug(Ogre::Entity* entity, bool show) { return overlays.toggleSkeletonDebug(entity, show); }
    bool toggleBoneWeights(Ogre::Entity* entity, bool show) { return overlays.toggleBoneWeights(entity, show); }
    /// Recreate skeleton/weight overlays after rig structure edits
    /// (entity->_initialise invalidates TagPoint attachments).
    void rebuildSkeletonOverlays(Ogre::Entity* entity) { return overlays.rebuildSkeletonOverlays(entity); }
    /// Rest-pose ghost overlay on all active SkeletonDebug instances (#557).
    void setRestPoseGhostVisible(bool show) { return overlays.setRestPoseGhostVisible(show); }
    SkeletonDebug* getSkeletonDebug(Ogre::Entity* entity) const { return overlays.getSkeletonDebug(entity); }
    BoneWeightOverlay* getBoneWeightOverlay(Ogre::Entity* entity) const { return overlays.getBoneWeightOverlay(entity); }

    AnimationOverlays overlays{this};
private:
    void setAnimationState(bool playing);
    void disableAllSelectedAnimations();
    void disableAllSkeletonDebug() { overlays.disableAllSkeletonDebug(); }
    void disableEntityAnimations(Ogre::Entity* entity);

private slots:
    void updateAnimationTable();
    void updateSkeletonTable();
    void on_PlayPauseButton_toggled(bool checked);
    void on_animTable_cellDoubleClicked(int row, int column);
    void on_animTable_clicked(const QModelIndex &index) const;
    void on_skeletonTable_clicked(const QModelIndex &index);

    void pollAnimationState();

signals:
    void changeAnimationState(bool playing);
    void changeAnimationName(const std::string &newName);

private:
    QScopedPointer<Ui::AnimationWidget> ui { new Ui::AnimationWidget };
    QTimer* m_pollTimer = nullptr;
};

#endif // ANIMATIONWIDGET_H
