// Shared fixtures for the VertexPaint (#631) unit tests. Header-only, Ogre-buffer-free.
#ifndef VERTEX_PAINT_TEST_FIXTURES_H
#define VERTEX_PAINT_TEST_FIXTURES_H

#include "EditableMesh.h"

namespace VertexPaintFixtures {

inline EditableVertex vert(float x, float y, float z, Ogre::ColourValue c = Ogre::ColourValue::White)
{
    EditableVertex v;
    v.position = Ogre::Vector3(x, y, z);
    v.hasColor = true;
    v.color = c;
    return v;
}

/// Unit cube centred at the origin: 8 shared vertices, 6 quad faces (+ the fan triangles).
inline EditableSubMesh quadCube()
{
    EditableSubMesh s;
    s.materialName = "Cube";
    for (int i = 0; i < 8; ++i)
        s.vertices.push_back(vert((i & 1) ? 0.5f : -0.5f, (i & 2) ? 0.5f : -0.5f, (i & 4) ? 0.5f : -0.5f));
    // Wound counter-clockwise seen from OUTSIDE, so geometric normals point out of the cube.
    const unsigned quads[6][4] = {{2, 3, 1, 0}, {5, 7, 6, 4}, {1, 5, 4, 0}, {6, 7, 3, 2}, {4, 6, 2, 0}, {3, 7, 5, 1}};
    for (const auto& q : quads) {
        EditableFace f;
        f.indices.assign(q, q + 4);
        s.faces.push_back(f);
    }
    triangulateFaces(s);
    for (const auto& v : s.vertices) s.originalPositions.push_back(v.position);
    return s;
}

/// n x n grid of unit quads in the XZ plane (triangle-only: 2 triangles per cell).
inline EditableSubMesh plane(int n)
{
    EditableSubMesh s;
    s.materialName = "Plane";
    for (int z = 0; z <= n; ++z)
        for (int x = 0; x <= n; ++x) s.vertices.push_back(vert(static_cast<float>(x), 0.0f, static_cast<float>(z)));
    const auto id = [n](int x, int z) { return static_cast<unsigned>(z * (n + 1) + x); };
    for (int z = 0; z < n; ++z)
        for (int x = 0; x < n; ++x) {
            EditableTriangle a{{id(x, z), id(x, z + 1), id(x + 1, z + 1)}};
            EditableTriangle b{{id(x, z), id(x + 1, z + 1), id(x + 1, z)}};
            s.triangles.push_back(a);
            s.triangles.push_back(b);
        }
    for (const auto& v : s.vertices) s.originalPositions.push_back(v.position);
    return s;
}

} // namespace VertexPaintFixtures

#endif
