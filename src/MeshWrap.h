#ifndef MESHWRAP_H
#define MESHWRAP_H

// MeshWrap (epic #845, Slice D #849): non-rigid "shrink-wrap" of a SOURCE mesh
// onto a TARGET surface. The output has the source's exact topology (so UVs,
// materials, skin weights and rig survive) with the target's shape. Pure data,
// Ogre-free: reuses the Amberg optimal-step NRICP of the face auto-rig.
//
// Seam handling: meshes exported to GPU form duplicate vertices along UV/normal
// seams. NRICP couples vertices through the triangle graph, so duplicates would
// drift apart and crack the surface. wrap() welds by position for the fit and
// writes the fitted position back to every duplicate.

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace MeshWrap {

struct Landmark {
    int sourceVertex = -1;                 // index into the caller's source vertex array
    std::array<float, 3> target{0, 0, 0};  // where it must land (target space)
};

struct Options {
    int stiffnessSteps = 6;       // annealing levels (high -> low stiffness)
    double startStiffness = 50.0;
    double endStiffness = 0.5;
    int itersPerLevel = 3;
    bool rigidAlign = true;       // centroid + bbox-scale pre-align (false: source already aligned)
    double landmarkWeight = 30.0;
    std::vector<Landmark> landmarks;
    // Returns false to cancel. (level, levelCount)
    std::function<bool(int, int)> progress;
};

struct Result {
    bool ok = false;
    std::string error;
    std::vector<float> positions;  // sourceVertexCount * 3, target space
    double meanResidualPct = 0.0;  // of the target bbox diagonal
    double maxResidualPct = 0.0;
    int weldedVertices = 0;        // unique positions actually fitted
    int divergedVertices = 0;      // fits that came back non-finite and were filled from neighbours
};

// srcV/tgtV: xyz interleaved; srcF/tgtF: triangle index triples.
Result wrap(const std::vector<float>& srcV, const std::vector<int>& srcF,
            const std::vector<float>& tgtV, const std::vector<int>& tgtF,
            const Options& opts = {});

// Anchor file: [{"source":<vertexIndex>,"target":[x,y,z]}, ...]. Returns false + error on bad input.
bool parseLandmarksJson(const std::string& json, std::vector<Landmark>& out, std::string& error);

}  // namespace MeshWrap

#endif
