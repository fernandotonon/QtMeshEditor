#ifndef MESHVARIANTS_H
#define MESHVARIANTS_H

// Mesh variants (epic #845, Slice B #847): "give me N variations of this mesh" by 3D img2img.
// The source mesh is encoded into TripoSG's vecset latent with the VAE encoder, partially re-noised
// (x = (1-σ)·z + σ·ε) and the existing flow loop resumes at the matching step — strength = σ.
//
// Frame: the model works in a [-1,1] box with front at +Z; the editor faces -Z, so the decoder frame is
// the source normalised into the box and turned 180 degrees about Y. Everything below that touches a
// frame goes through Normalization so a variant lands back at the source's size and position.

#include "MeshGenPredictor.h"

#include <functional>
#include <vector>

namespace MeshVariants {

struct Normalization {
    float center[3] = {0, 0, 0};
    float scale = 1.0f;          // p_d = rot180Y((p - center) * scale)   (identity instead of rot180Y when !turn180)
    bool turn180 = true;         // false for a subject that already faces +Z (Mixamo / glTF convention)
};

struct Cloud {
    std::vector<float> data;     // N * 6: xyz (decoder frame) + unit normal (decoder frame)
    Normalization norm;
};

// Area-weighted surface sample of `n` points. Fails (empty data) when there is no usable surface.
Cloud sampleSurface(const std::vector<float>& positions, const std::vector<int>& indices,
                    int n, unsigned seed, float fit = 0.95f, bool turn180 = true);

// Upstream's query selection: random pool of 4*count rows, then greedy farthest-point sampling.
// Returns count*6 floats (rows of `cloud`).
std::vector<float> selectQueries(const Cloud& cloud, int count, unsigned seed);

// First Euler step for a strength σ on an N-step schedule (σ_i = 1 - i/N).
int startStep(float strength, int steps);

// Decoder-frame positions -> source world frame, in place.
void toSourceFrame(std::vector<float>& positions, const Normalization& n);

struct Options {
    int count = 4;
    float strength = 0.4f;       // 0.3 subtle .. 0.7 wild
    unsigned seed = 42;
    int steps = 25;
    int resolution = 256;
    float guidance = 0.0f;       // 0 = unconditional (no render needed). >0 needs `condition`.
    int cloudPoints = 32768;
    bool smooth = true;
    bool refine = true;
    // Localized edit (Slice H): only regenerate what lies inside this box (SOURCE frame: world positions of
    // the source mesh, min then max). Latent tokens whose sample point is outside the box expanded by
    // `regionMargin` * (box diagonal) are pinned to the source. Empty = the whole mesh (plain variants).
    std::vector<float> regionBox;   // {minx,miny,minz,maxx,maxy,maxz}
    float regionMargin = 0.15f;
    // The model sees the subject from +Z. The editor's own convention (generated meshes) faces -Z, which is
    // the default (the source is turned 180 degrees); set true for a subject that faces +Z (Mixamo, most glTF)
    // so a conditioning image of its front matches.
    bool facesPlusZ = false;
};

// 1 = pin, 0 = regenerate, one flag per query token. `queries` are decoder-frame rows (xyz + normal).
std::vector<float> pinMaskForRegion(const std::vector<float>& queries, const Normalization& norm,
                                    const std::vector<float>& regionBox, float margin);

// "minx,miny,minz,maxx,maxy,maxz" or "top|bottom|left|right|front|back[:fraction]" (default 0.3 of that extent,
// Y up, left/right = -X/+X, front/back = -Z/+Z) -> `box` in the source's own coordinates. Returns "" or an error.
QString parseRegion(const QString& spec, const std::vector<float>& positions, std::vector<float>& box);

// Called for each finished variant (positions already in the SOURCE frame). Return false to stop.
using VariantFn = std::function<bool(int index, MeshGenPredictor::Result&& result)>;
// progress(variantIndex, variantCount, stage, done, total); return false to cancel.
using ProgressFn = std::function<bool(int, int, MeshGenPredictor::Stage, int, int)>;

// Encode once, then generate `opts.count` variants. Returns "" on success, else an error.
// `condition` (optional, may be null) feeds the DiT image conditioning when guidance > 0.
QString generate(const std::vector<float>& positions, const std::vector<int>& indices,
                 const Options& opts, const QImage& condition,
                 const VariantFn& onVariant, const ProgressFn& progress = {});

// ---- Slice G (#852): DetailGen3D "Enhance" -------------------------------------------------------------
// Coarse mesh + a reference image -> a detail-enhanced mesh. The coarse mesh is encoded with
// DetailGen3D's own VAE encoder, sampled (mean + exp(0.5 logvar) * eps) and the flow starts FROM THAT
// LATENT (data-dependent flow, no noise); the 10-step DiT is conditioned on the image.
struct EnhanceOptions {
    int steps = 10;
    float guidance = 4.0f;       // upstream default
    unsigned seed = 42;          // different seeds = detail variants
    int resolution = 256;
    int cloudPoints = 20480;     // upstream samples 20480 points
    bool smooth = false;         // the output is already detailed: do not blur it by default
    bool refine = true;
    bool facesPlusZ = false;     // see Options::facesPlusZ
};

// `condition` is required (a photo or a render of the mesh seen from the front). Positions come back in
// the SOURCE frame. Returns "" on success, else an error.
QString enhance(const std::vector<float>& positions, const std::vector<int>& indices,
                const EnhanceOptions& opts, const QImage& condition,
                MeshGenPredictor::Result& out, const ProgressFn& progress = {});

// latent = mean + exp(0.5 * logvar) * eps, eps ~ N(0,1) from `seed` (upstream latent_dist.sample()).
std::vector<float> sampleLatent(const std::vector<float>& mean, const std::vector<float>& logvar, unsigned seed);

}  // namespace MeshVariants

#endif
