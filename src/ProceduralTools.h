/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#ifndef PROCEDURALTOOLS_H
#define PROCEDURALTOOLS_H

// Curves / lathe / scatter (epic #821, Track 6c + 6e), pure data.

#include "EditableMesh.h"
#include "ModelingOps.h"

#include <OgreQuaternion.h>
#include <OgreVector2.h>
#include <OgreVector3.h>
#include <QString>
#include <cstdint>
#include <vector>

namespace ProceduralTools {

struct MeshResult {
    EditableSubMesh mesh;
    QString error;
    bool ok() const { return error.isEmpty(); }
};

/// Revolve a profile (x = distance from the axis >= 0, y = height; bottom to top) about
/// the Y axis. `angleDeg` 360 closes the ring. UVs: u around, v along the profile.
MeshResult lathe(const std::vector<Ogre::Vector2>& profile, int segments = 32, float angleDeg = 360.0f);

/// Extrude a 2D profile along a 3D path with parallel-transport frames (no twist).
/// `closedProfile` joins the profile's last point to its first; `closedPath` joins the
/// path's ends (a torus-like loop). `scale` ramps the profile size start -> end.
MeshResult sweep(const std::vector<Ogre::Vector2>& profile, const std::vector<Ogre::Vector3>& path,
                 bool closedProfile = true, bool closedPath = false, float startScale = 1.0f, float endScale = 1.0f);

/// Sample a Catmull-Rom curve through `controlPoints` (`samplesPerSpan` points per segment).
std::vector<Ogre::Vector3> sampleCurve(const std::vector<Ogre::Vector3>& controlPoints, int samplesPerSpan = 8, bool closed = false);

struct Placement {
    Ogre::Vector3 position;
    Ogre::Quaternion orientation = Ogre::Quaternion::IDENTITY;
    float scale = 1.0f;
};
struct ScatterOptions {
    int count = 100;
    uint32_t seed = 1;
    float minScale = 0.8f, maxScale = 1.2f;
    bool alignToNormal = true;     ///< instance +Y follows the surface normal
    float tiltJitterDeg = 0.0f;    ///< random lean away from the normal
    float yawJitterDeg = 360.0f;   ///< random spin about the up axis
    float minDistance = 0.0f;      ///< reject points closer than this to an accepted one (Poisson-ish)
    std::vector<uint32_t> faces;   ///< restrict to these triangles (empty = all), e.g. a segmentation part
};
/// Area-weighted random points on the surface. Deterministic for a given seed.
std::vector<Placement> scatter(const EditableSubMesh& surface, const ScatterOptions& opt);

} // namespace ProceduralTools

#endif
