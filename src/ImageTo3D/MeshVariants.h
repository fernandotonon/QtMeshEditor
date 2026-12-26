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
    float scale = 1.0f;          // p_d = rot180Y((p - center) * scale)
};

struct Cloud {
    std::vector<float> data;     // N * 6: xyz (decoder frame) + unit normal (decoder frame)
    Normalization norm;
};

// Area-weighted surface sample of `n` points. Fails (empty data) when there is no usable surface.
Cloud sampleSurface(const std::vector<float>& positions, const std::vector<int>& indices,
                    int n, unsigned seed, float fit = 0.95f);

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
};

// Called for each finished variant (positions already in the SOURCE frame). Return false to stop.
using VariantFn = std::function<bool(int index, MeshGenPredictor::Result&& result)>;
// progress(variantIndex, variantCount, stage, done, total); return false to cancel.
using ProgressFn = std::function<bool(int, int, MeshGenPredictor::Stage, int, int)>;

// Encode once, then generate `opts.count` variants. Returns "" on success, else an error.
// `condition` (optional, may be null) feeds the DiT image conditioning when guidance > 0.
QString generate(const std::vector<float>& positions, const std::vector<int>& indices,
                 const Options& opts, const QImage& condition,
                 const VariantFn& onVariant, const ProgressFn& progress = {});

}  // namespace MeshVariants

#endif
