/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#ifndef PHYSICSSIM_H
#define PHYSICSSIM_H

// Rigid-body simulation to BAKED frames (epic #821, Track 4). Pure data on top
// of Bullet (zlib): bodies + joints in, a per-frame transform table out. There
// is no runtime physics in the editor — a simulation is run once, baked, and
// the bake is written to node-animation / skeletal clips. Fixed timestep and no
// randomness, so a bake is reproducible (CI can assert on it with a tolerance).

#include <OgreQuaternion.h>
#include <OgreVector3.h>
#include <QString>
#include <cstdint>
#include <vector>

namespace PhysicsSim {

enum class BodyType { Static, Dynamic, Kinematic };
enum class ShapeType { Box, Sphere, Capsule, ConvexHull, TriMesh };

QString shapeId(ShapeType t);
bool shapeFromId(const QString& id, ShapeType* out);
QString bodyTypeId(BodyType t);
bool bodyTypeFromId(const QString& id, BodyType* out);

struct Body {
    QString name;
    BodyType type = BodyType::Dynamic;
    ShapeType shape = ShapeType::Box;
    Ogre::Vector3 halfExtents{0.5f, 0.5f, 0.5f}; ///< Box
    float radius = 0.5f;                         ///< Sphere / Capsule
    float height = 1.0f;                         ///< Capsule: length of the cylinder part, along local Y
    std::vector<Ogre::Vector3> points;           ///< ConvexHull points / TriMesh vertices, body-local
    std::vector<uint32_t> indices;               ///< TriMesh triangles (static only)
    Ogre::Vector3 position = Ogre::Vector3::ZERO;
    Ogre::Quaternion orientation = Ogre::Quaternion::IDENTITY;
    Ogre::Vector3 shapeOffset = Ogre::Vector3::ZERO; ///< shape centre relative to the body origin
    float mass = 1.0f;
    float friction = 0.6f;
    float restitution = 0.0f;
    float linearDamping = 0.02f;
    float angularDamping = 0.05f;
};

enum class JointType { Point, Hinge, ConeTwist, Fixed };

struct Joint {
    QString name;
    JointType type = JointType::ConeTwist;
    int a = -1, b = -1;                       ///< body indices
    Ogre::Vector3 anchor = Ogre::Vector3::ZERO; ///< WORLD position at the start pose
    Ogre::Vector3 axis{0, 1, 0};              ///< WORLD hinge axis / twist axis
    float swing1 = 0.7f, swing2 = 0.7f, twist = 0.5f; ///< ConeTwist limits (radians)
    float low = -1.5f, high = 1.5f;           ///< Hinge limits (radians)
};

struct Settings {
    Ogre::Vector3 gravity{0.0f, -9.81f, 0.0f};
    float fps = 30.0f;
    int substeps = 8;     ///< fixed physics steps per output frame
    int frames = 60;      ///< output frames INCLUDING the initial pose (frame 0)
};

struct Frame {
    std::vector<Ogre::Vector3> position;
    std::vector<Ogre::Quaternion> orientation;
};

struct Result {
    std::vector<Frame> frames;
    QString error;
    bool ok() const { return error.isEmpty(); }
};

/// False in a build without -DENABLE_BULLET.
bool available();

/// Simulate and bake. Body/joint validation errors are reported in Result::error.
Result simulate(const std::vector<Body>& bodies, const std::vector<Joint>& joints, const Settings& settings);

} // namespace PhysicsSim

#endif
