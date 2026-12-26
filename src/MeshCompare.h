#ifndef MESHCOMPARE_H
#define MESHCOMPARE_H

// Geometric comparison of two triangle meshes (Canvas "Compare meshes", `qtmesh mesh-compare`).
//
// The core is pure data (MapBaker::Mesh in, numbers out) so it is unit-tested without Ogre.
// Deviation is the exact distance from sampled surface points of one mesh to the nearest
// triangle of the other, in both directions, so an extra or missing part shows up on
// whichever side carries it. Both meshes are compared in the space they are given in.

#include "MapBaker.h"

#include <QJsonObject>
#include <QString>

namespace MeshCompare {

struct Stats {
    int vertices = 0;
    int triangles = 0;
    int submeshMaterials = 0;     ///< distinct per-triangle material ids (0 when unknown)
    double surfaceArea = 0.0;
    Ogre::Vector3 boundsMin = Ogre::Vector3::ZERO;
    Ogre::Vector3 boundsMax = Ogre::Vector3::ZERO;
    int degenerateTriangles = 0;  ///< zero-area or repeated-index triangles
    int boundaryEdges = 0;        ///< edges used by one triangle after welding by position
    int nonManifoldEdges = 0;     ///< edges used by more than two triangles after welding
    bool hasUvs = false;
    bool hasNormals = false;
    double diagonal() const { return double((boundsMax - boundsMin).length()); }
};

/// Distances from samples of one mesh to the surface of the other.
struct OneWay {
    int samples = 0;
    double mean = 0.0, rms = 0.0, max = 0.0;
};

struct Result {
    bool ok = false;
    QString error;
    Stats a, b;
    OneWay aToB, bToA;
    double normalizedBy = 0.0;    ///< diagonal of the union of both bounding boxes
    double meanPct = 0.0;         ///< symmetric mean, % of normalizedBy
    double maxPct = 0.0;          ///< Hausdorff distance, % of normalizedBy
    bool sameTopologyCounts = false;
    bool identical = false;       ///< same counts and deviation below 1e-5 of the diagonal
};

Stats statsOf(const MapBaker::Mesh& mesh);

/// Compare two meshes. `maxSamples` bounds the surface samples taken from EACH mesh.
Result compare(const MapBaker::Mesh& a, const MapBaker::Mesh& b, int maxSamples = 50000);

/// Exact distance from `p` to the nearest triangle of `mesh` (brute force; exposed for tests).
double nearestDistanceBruteForce(const MapBaker::Mesh& mesh, const Ogre::Vector3& p);

QJsonObject toJson(const Result& r);
QString toText(const Result& r);

} // namespace MeshCompare

namespace MeshCompareCLI {
/// `qtmesh mesh-compare <a> <b> [-o report.json] [--samples N] [--json]`. Returns the exit code
/// (0 = compared, 1 = failure, 2 = bad arguments). The report is JSON when -o is given or --json is set.
int run(int argc, char* argv[]);
}

#endif // MESHCOMPARE_H
