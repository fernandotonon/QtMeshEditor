/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#ifndef TEXTMESH_H
#define TEXTMESH_H

// Text -> 3D mesh (epic #821, Track 6c).
//
// Glyph outlines come from Qt's own font engine (QPainterPath::addText, so there is no
// FreeType dependency and every installed font works); everything after that is pure
// geometry: group the contours into outer shapes + holes by nesting, triangulate each
// shape with hole bridging + ear clipping, and extrude it into a closed solid.

#include "EditableMesh.h"

#include <OgreVector2.h>
#include <QString>
#include <cstdint>
#include <vector>

namespace TextMesh {

using Contour = std::vector<Ogre::Vector2>;

/// Flattened outlines of `text` (Y up, baseline of the first line at y = 0, x from 0, one em = `size`).
/// '\n' starts a new line. Empty + error on an unknown font / empty text / text with no outlines.
struct Outlines {
    std::vector<Contour> contours;
    QString error;
    bool ok() const { return error.isEmpty() && !contours.empty(); }
};
Outlines outlinesFromText(const QString& text, const QString& family, float size);

struct Triangulation {
    std::vector<Ogre::Vector2> points;   ///< input points (hole-bridge duplicates share positions)
    std::vector<uint32_t> indices;       ///< triangles, counter-clockwise, 3 per triangle
    int shapes = 0;                      ///< outer contours found
    int holes = 0;
    QString error;
    bool ok() const { return error.isEmpty() && !indices.empty(); }
};
/// Triangulate even-odd nested contours (outer, hole inside it, island inside the hole, ...) in any
/// winding. Degenerate contours (< 3 distinct points, zero area) are ignored.
Triangulation triangulate(const std::vector<Contour>& contours);

struct ExtrudeOptions {
    float depth = 0.2f;        ///< total thickness (z from +depth/2 to -depth/2)
    bool center = false;       ///< centre the text on x/y
    float smoothAngleDeg = 50.0f; ///< side-wall normals are averaged across corners flatter than this
    float bevel = 0.0f;        ///< 45-degree chamfer width on the front and back edges (0 = square; clamped below depth/2)
};
struct MeshResult {
    EditableSubMesh mesh;
    QString error;
    bool ok() const { return error.isEmpty(); }
};
/// Closed solid: front cap (+Z), back cap (-Z) and side walls. Normals are set (do NOT recompute them).
MeshResult extrude(const std::vector<Contour>& contours, const ExtrudeOptions& options = {});

/// Convenience: outlinesFromText + extrude.
MeshResult textToMesh(const QString& text, const QString& family, float size, const ExtrudeOptions& options = {});

/// Bend a text mesh (reading along +X, up +Y, thickness +Z) along a polyline: x becomes the arc length from the
/// path start (+ `startOffset`), y the "up" offset (+Y projected perpendicular to the tangent) and z the offset along
/// tangent x up (the text front). Past either end the path continues straight. Normals are rotated with the frame.
/// False + error when the path has fewer than 2 distinct points.
bool bendAlongPath(EditableSubMesh& mesh, const std::vector<Ogre::Vector3>& path, float startOffset, QString* error);

/// Signed area (positive = counter-clockwise).
float signedArea(const Contour& c);

} // namespace TextMesh

#endif
