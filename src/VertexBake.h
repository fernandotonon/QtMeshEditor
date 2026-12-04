/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#ifndef VERTEX_BAKE_H
#define VERTEX_BAKE_H

#include "EditableMesh.h"

#include <string>
#include <vector>

/**
 * Bake-to-vertex tools (epic #631, Slice F #637): ambient occlusion and a
 * cavity-driven dirt mask written into vertex colour, plus alpha reset. Pure
 * data over the editable submeshes (CPU only, deterministic), so the results
 * are unit-testable on small known geometry.
 *
 * Flat-like faces own their corners, so a bake that produces different values
 * per corner is collapsed back to the face mean afterwards — a flat face stays
 * one colour.
 */
namespace VertexBake {

enum class AoTarget { Rgb = 0, Alpha = 1, Both = 2 };
bool aoTargetFromId(const std::string& id, AoTarget* out); ///< "rgb" | "alpha" | "both"

struct AoOptions {
    int samples = 16;               ///< cosine-weighted hemisphere rays per vertex
    float distanceFraction = 0.05f; ///< ray length as a fraction of the mesh AABB diagonal
    AoTarget target = AoTarget::Both;
    bool multiply = true;           ///< multiply the existing colour; false = replace
};

struct BakeResult {
    bool ok = true;
    std::string error;
    int verticesBaked = 0;
    float minValue = 1.0f; ///< smallest occlusion / strongest cavity written (diagnostics)
    float maxValue = 0.0f;
};

/// Per-vertex ambient occlusion (1 = fully open, 0 = fully occluded) for
/// every vertex of every submesh (outer index = submesh).
std::vector<std::vector<float>> computeAo(const std::vector<EditableSubMesh>& subs, int samples,
                                          float distanceFraction);
BakeResult bakeAo(std::vector<EditableSubMesh>& subs, const AoOptions& opt);

struct DirtOptions {
    Ogre::ColourValue colour = Ogre::ColourValue(0.165f, 0.102f, 0.039f, 1.0f); ///< #2a1a0a
    float strength = 0.5f;  ///< 0..1
    float threshold = 0.3f; ///< 0..1: cavity below it gets no dirt
};

/// Per-vertex cavity 0..1: how far the surrounding vertices sit ABOVE the
/// vertex's tangent plane (concave = positive). Flat and convex regions are 0.
std::vector<std::vector<float>> computeCavity(const std::vector<EditableSubMesh>& subs);
BakeResult bakeDirt(std::vector<EditableSubMesh>& subs, const DirtOptions& opt);

/// Set the alpha of every vertex (RGB untouched). Returns the count changed.
int resetAlpha(std::vector<EditableSubMesh>& subs, float alpha = 1.0f);
/// True when any vertex carries alpha below 1 (drives the "enable alpha blending" prompt).
bool hasVertexAlpha(const std::vector<EditableSubMesh>& subs);

} // namespace VertexBake

#endif // VERTEX_BAKE_H
