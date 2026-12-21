/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#ifndef RAGDOLL_H
#define RAGDOLL_H

// Ragdoll from a rig (epic #821, Track 4B): one capsule per significant bone,
// joints between a bone and its nearest bodied ancestor with limits taken from
// a per-role table widened by the motion range observed in the rig's own clips, and the inverse mapping from simulated bodies back to per-
// bone LOCAL poses so the bake can be written as a skeletal clip. Pure data.

#include "PhysicsSim.h"

#include <OgreQuaternion.h>
#include <OgreVector3.h>
#include <QString>
#include <vector>

namespace Ragdoll {

struct Bone {
    QString name;
    int parent = -1;                                    ///< index into the bone list (parents first), -1 = root
    Ogre::Vector3 position = Ogre::Vector3::ZERO;       ///< WORLD position in the start pose
    Ogre::Quaternion orientation = Ogre::Quaternion::IDENTITY; ///< WORLD orientation in the start pose
};

enum class Role { Root, Spine, Neck, Head, Shoulder, UpperArm, Elbow, Hand, Hip, Knee, Foot, Other };
Role roleOfBone(const QString& name);
QString roleId(Role r);

struct Config {
    float minBoneLength = 0.04f;   ///< fraction of the skeleton height; shorter bones (fingers) follow their parent
    float radiusRatio = 0.22f;     ///< capsule radius as a fraction of the bone length (clamped)
    float totalMass = 70.0f;       ///< split over the bodies by capsule volume
    float limitScale = 1.0f;       ///< multiplies every joint's swing / twist range
    /// Per bone (same order as the bone list, may be empty): the largest rotation angle (radians) of the bone's LOCAL
    /// orientation away from its rest orientation across the rig's own animation clips. A joint's range is the
    /// per-role table widened to cover 1.2x of what the artists' clips actually do, so a ragdoll never
    /// snaps a pose that the rig is known to reach (name-based roles alone guess wrong on unusual rigs).
    std::vector<float> observedAngle;
};

struct Rig {
    std::vector<PhysicsSim::Body> bodies;
    std::vector<PhysicsSim::Joint> joints;
    std::vector<int> boneOfBody;              ///< body -> bone index
    std::vector<int> bodyOfBone;              ///< bone -> body that drives it (nearest bodied ancestor or itself), -1 = none
    // Per bone: the bone's world pose expressed relative to its driving body at the start.
    std::vector<Ogre::Vector3> relPosition;
    std::vector<Ogre::Quaternion> relOrientation;
    QString error;
    bool ok() const { return error.isEmpty(); }
};

/// Build bodies + joints. A bone gets a body when it has a child bone and is at
/// least `minBoneLength` of the skeleton height long.
Rig build(const std::vector<Bone>& bones, const Config& config = Config());

struct LocalPose {
    Ogre::Vector3 position = Ogre::Vector3::ZERO;
    Ogre::Quaternion orientation = Ogre::Quaternion::IDENTITY;
};
/// Per-bone world pose for one simulated frame (positions / orientations of the BODIES).
std::vector<LocalPose> worldPoses(const Rig& rig, const std::vector<Bone>& bones, const PhysicsSim::Frame& frame);
/// World poses -> poses local to each bone's parent (the root keeps its world pose).
std::vector<LocalPose> toLocal(const std::vector<Bone>& bones, const std::vector<LocalPose>& world);

} // namespace Ragdoll

#endif
