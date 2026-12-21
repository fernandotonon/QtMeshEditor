/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#ifndef CLOTHSIM_H
#define CLOTHSIM_H

// Cloth simulation to baked per-frame vertex positions (epic #821, Track 4C).
// In-house XPBD (position-based dynamics with compliance): the epic allowed
// this when Bullet's softbody quality disappoints, and it keeps the cloth path
// dependency-free and deterministic. Stretch = edge distance constraints,
// bend = distance across the shared edge of two triangles, collision against
// spheres / planes / capsules, pinned vertices, optional self collision.

#include <OgreVector3.h>
#include <QString>
#include <cstdint>
#include <vector>

namespace ClothSim {

struct Collider {
    enum class Type { Sphere, Plane, Capsule } type = Type::Sphere;
    Ogre::Vector3 center = Ogre::Vector3::ZERO; ///< Sphere centre / capsule start (a)
    float radius = 0.5f;                        ///< Sphere / capsule
    Ogre::Vector3 end = Ogre::Vector3::ZERO;    ///< Capsule end (b)
    Ogre::Vector3 normal{0, 1, 0};              ///< Plane normal (unit)
    float offset = 0.0f;                        ///< Plane: dot(n, p) = offset
};

struct Cloth {
    std::vector<Ogre::Vector3> positions;
    std::vector<uint32_t> indices;       ///< 3 per triangle
    std::vector<uint32_t> pinned;        ///< vertex indices held in place
};

struct Settings {
    Ogre::Vector3 gravity{0.0f, -9.81f, 0.0f};
    Ogre::Vector3 wind = Ogre::Vector3::ZERO; ///< constant acceleration added to gravity
    float fps = 30.0f;
    int substeps = 8;
    int iterations = 4;
    int frames = 60;                     ///< output frames INCLUDING the initial pose
    float stretchCompliance = 0.0f;      ///< 0 = inextensible
    float bendCompliance = 0.002f;       ///< larger = floppier
    float damping = 0.01f;               ///< velocity loss per substep (0..1)
    float friction = 0.3f;               ///< tangential velocity loss on contact (0..1)
    float thickness = 0.01f;             ///< collision skin
    bool selfCollision = false;          ///< particles of different parts of the cloth push each other apart
    float selfDistance = 0.0f;           ///< minimum particle spacing (0 = half the mean edge length)
};

struct Result {
    std::vector<std::vector<Ogre::Vector3>> frames; ///< per frame, per ORIGINAL vertex
    QString error;
    bool ok() const { return error.isEmpty(); }
};

/// Vertices at the same position are welded into one particle for the solve (an
/// unwelded mesh would tear along its UV seams) and mapped back on output.
Result simulate(const Cloth& cloth, const std::vector<Collider>& colliders, const Settings& settings);

} // namespace ClothSim

#endif
