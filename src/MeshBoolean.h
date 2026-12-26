/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#ifndef MESHBOOLEAN_H
#define MESHBOOLEAN_H

// Mesh booleans (epic #821, Track 2) on top of Manifold (Apache-2.0). Pure data
// (no Ogre scene): triangles with a per-triangle material group + per-vertex UV.
// Materials survive through Manifold's run/originalID mechanism, so the faces
// created by a cut take the material of the operand they came from.

#include <OgreVector2.h>
#include <OgreVector3.h>
#include <QString>
#include <cstdint>
#include <vector>

namespace MeshBoolean {

enum class Op { Union, Difference, Intersect };

QString opId(Op op);
bool opFromId(const QString& id, Op* out); ///< union|add, difference|subtract, intersect|intersection

struct Mesh {
    std::vector<Ogre::Vector3> positions;
    std::vector<Ogre::Vector2> uvs;   ///< per vertex, optional (empty = none)
    std::vector<uint32_t> indices;    ///< 3 per triangle
    std::vector<int> triGroup;        ///< per triangle material group (optional)
    std::vector<uint8_t> triOperand;  ///< RESULT only: 0 = from A, 1 = from B
};

struct Result {
    Mesh mesh;
    QString error;
    bool ok() const { return error.isEmpty(); }
};

/// False in a build without -DENABLE_MANIFOLD.
bool available();

/// Boolean of `a` and `b`. Inputs are welded by position first (seam-split
/// exports are open otherwise); a still non-manifold input fails with a message
/// naming which operand ("A"/"B") — never a crash.
Result run(const Mesh& a, const Mesh& b, Op op);

} // namespace MeshBoolean

#endif
