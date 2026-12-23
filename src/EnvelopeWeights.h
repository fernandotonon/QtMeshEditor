/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/

#ifndef ENVELOPEWEIGHTS_H
#define ENVELOPEWEIGHTS_H

// Radius-based envelope skinning (#563, epic #554 Slice I).
//
// Pure data: each bone is a tapered capsule (head/tail inner radii + one
// outer radius). Vertices inside the inner capsule get weight 1; outside the
// outer capsule get 0; between them a falloff curve. Results are normalised
// across bones and capped to maxInfluences. No Ogre — unit-tested headless.

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <vector>

namespace EnvelopeWeights {

inline constexpr const char* kSchema = "qtmesh-bone-envelopes-v1";

enum class Falloff : int {
    Linear = 0,
    Smooth = 1,   // smoothstep
    Bezier = 2,   // cubic ease (controls 0.4/0, 0.6/1)
};

struct BoneEnvelope {
    double headRadius = 0.05;
    double tailRadius = 0.05;
    double outerRadius = 0.15; // absolute; raised to max(inner) when smaller
    bool operator==(const BoneEnvelope& o) const
    {
        return headRadius == o.headRadius && tailRadius == o.tailRadius
            && outerRadius == o.outerRadius;
    }
};

struct BoneSegment {
    double headX = 0, headY = 0, headZ = 0;
    double tailX = 0, tailY = 0, tailZ = 0;
};

struct Document {
    QHash<QString, BoneEnvelope> bones; // missing → BoneEnvelope{}
    Falloff falloff = Falloff::Smooth;
    int maxInfluences = 4;
};

struct VertexWeights {
    int boneIndices[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    double weights[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    int count = 0;
};

QString falloffId(Falloff f);
bool falloffFromId(const QString& id, Falloff* out);
QStringList falloffIds();

BoneEnvelope boneOrDefault(const Document& doc, const QString& bone);

// Distance from point to the bone segment (axis). Returns the squared
// distance and the parametric t along the bone in [0,1].
double distSqToSegment(double px, double py, double pz,
                       const BoneSegment& seg, double* tOut = nullptr);

// Inner radius at parameter t (lerp of head→tail).
double innerRadiusAt(const BoneEnvelope& env, double t);

// Weight contribution of one bone for a vertex at distance d from the
// axis with local inner radius. 1 inside, 0 outside, falloff between.
double weightFromDistance(double distance, double innerRadius,
                          double outerRadius, Falloff falloff);

// Compute per-vertex weights. `envelopes` must align with `bones` (same
// size). Vertices with paintedMask[v] != 0 are skipped (outWeights[v]
// left empty) so a later merge can keep painted assignments.
bool computeWeights(const float* vertexPositions, int vertexCount,
                    const std::vector<BoneSegment>& bones,
                    const std::vector<BoneEnvelope>& envelopes,
                    Falloff falloff, int maxInfluences,
                    std::vector<VertexWeights>& outWeights,
                    const std::uint8_t* paintedMask = nullptr);

// Auto-fit one bone's radii from the mesh: sample vertex distances to
// the segment, use lower/upper percentiles for inner/outer. Returns
// false when no vertices are near enough to fit.
bool autoFitBone(const float* vertexPositions, int vertexCount,
                 const BoneSegment& seg, BoneEnvelope* out,
                 double nearMultiplier = 1.5);

// Fit every named bone. `boneNames` aligns with `bones`. Bones that
// cannot be fitted keep their previous document entry (or defaults).
bool autoFitDocument(const float* vertexPositions, int vertexCount,
                     const std::vector<BoneSegment>& bones,
                     const QStringList& boneNames, Document* doc);

QJsonObject toJson(const Document& doc);
bool fromJson(const QJsonObject& obj, Document* out, QString* error = nullptr);

} // namespace EnvelopeWeights

#endif
