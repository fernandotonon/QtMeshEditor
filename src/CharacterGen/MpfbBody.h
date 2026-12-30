#ifndef CHARACTERGEN_MPFBBODY_H
#define CHARACTERGEN_MPFBBODY_H

// Character generator, MPFB / MakeHuman body backend (epic #1232): a parametric human body built from the CC0 data of the
// MPFB project (base mesh hm08, 1258 `.target` files, macro sliders, rigs and skin weights), packed by
// scripts/build-mpfb-assets.py into one `.qmcb`. Only the CC0 DATA is used: the MPFB code is GPLv3 and is not part of this.
//
// Pure data (no Ogre): `buildRig` makes a `Dna::Rig` that the existing DNA scene importer turns into a skinned entity, like the
// MHR backend. The body is the base mesh with the macro targets (gender / age / muscle / weight / height / proportions / race)
// and any named detail targets added; the skeleton's joints are placed from the shaped mesh's helper joint cubes, so it follows
// every body shape.

#include "../DNA/DnaReader.h"
#include "QmcBundle.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace CharacterGen {
namespace Mpfb {

/// The eight macro sliders of MPFB (0..1; 0.5 = the middle) plus the race mix. cup size / firmness are not used yet.
struct Macros {
    float gender = 0.5f;        ///< 0 female .. 1 male
    float age = 0.5f;           ///< 0 baby, 0.1875 child, 0.5 young adult, 1 old
    float muscle = 0.5f;
    float weight = 0.5f;
    float height = 0.5f;
    float proportions = 0.5f;
    std::array<float, 3> race{1.0f / 3.0f, 1.0f / 3.0f, 1.0f / 3.0f};   ///< asian, caucasian, african (weights, need not sum to 1)
    void clamp();               ///< every value to 0..1
};

struct Params {
    Macros macros;
    /// Extra target weights by target name, e.g. {"nose/nose-scale-horiz-incr", 0.6} (see Data::targetNames).
    std::vector<std::pair<QString, float>> details;
    std::array<float, 3> skin{0.80f, 0.60f, 0.48f};
    bool facePlusZ = false;     ///< false = the editor's -Z facing (a turn of 180 degrees about Y); MakeHuman faces +Z
};

struct Data {
    std::vector<float> basePositions;     ///< V*3, decimetres (MakeHuman units), +Y up, +Z front; ALL vertices incl. the helper cubes
    std::vector<float> texcoords;         ///< T*2
    std::vector<int32_t> faceSize, faceVertex, faceUv;   ///< body faces (concatenated corners)
    QStringList groupNames;
    std::vector<int32_t> groupStart, groupRanges;       ///< vertex groups as inclusive ranges (pairs)
    QStringList targetNames;
    std::vector<int32_t> targetStart, targetIndex;
    std::vector<float> targetDelta;       ///< 3 per entry, decimetres
    QJsonObject macro;                    ///< macro.json "macrotargets"
    QJsonObject rig;                      ///< bone -> {parent, head, tail}
    QJsonObject weights;                  ///< bone -> [[vertex, weight], ...]
    int bodyVertices = 0;                 ///< vertices 0..bodyVertices-1 are the body; the rest are helpers
    QString rigName;

    int targetIndexOf(const QString& name) const;
    bool valid() const { return !basePositions.empty() && bodyVertices > 0 && !targetNames.isEmpty(); }
};

/// Parse the bundle; validates every size against the others. False + `error` on anything inconsistent.
bool loadData(const QmcBundle& bundle, Data& out, QString* error = nullptr);
bool loadDataFromFile(const QString& path, Data& out, QString* error = nullptr);

struct MacroTarget { QString name; float weight = 0.0f; };

/// The target stack of the macro sliders: per axis the two neighbouring named targets with linear weights, combined by product
/// (race x gender x age; and gender x age x muscle x weight [x height | x proportions]). Weights under `cutoff` are dropped.
std::vector<MacroTarget> macroTargets(const QJsonObject& macro, const Macros& macros, float cutoff = 0.01f);

/// Base positions (decimetres, every vertex) with the macro targets and `params.details` applied. Names missing from the data
/// are listed in `missing` (not an error: a slider combination may reference a target the pack does not have).
std::vector<float> shapedPositions(const Data& data, const Params& params, QStringList* missing = nullptr);

struct BuildReport {
    int bodyVertices = 0, bodyTriangles = 0, joints = 0, targetsApplied = 0;
    float heightMetres = 0.0f;
    QStringList meshNames;
    QStringList warnings;
};

/// Build the skinned body: one mesh "body" (metres), the skeleton of the rig (identity bone orientations, parents first).
Dna::Rig buildRig(const Data& data, const Params& params, BuildReport* report = nullptr, QString* error = nullptr);

/// Where the bundle lives: QTMESH_MPFB_BUNDLE, else <character assets dir>/mpfb_body.qmcb.
QString bundlePath();

}  // namespace Mpfb
}  // namespace CharacterGen

#endif
