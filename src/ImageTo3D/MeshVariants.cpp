#include "MeshVariants.h"
#include "TripoSGPredictor.h"

#include <QStringList>

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>

namespace MeshVariants {

Cloud sampleSurface(const std::vector<float>& pos, const std::vector<int>& idx, int n, unsigned seed, float fit, bool turn180)
{
    Cloud c;
    c.norm.turn180 = turn180;
    const size_t nv = pos.size() / 3, nt = idx.size() / 3;
    if (nv < 3 || nt < 1 || n < 16) return c;

    float mn[3] = {pos[0], pos[1], pos[2]}, mx[3] = {pos[0], pos[1], pos[2]};
    for (size_t i = 0; i < nv; ++i)
        for (int a = 0; a < 3; ++a) { mn[a] = std::min(mn[a], pos[i*3+a]); mx[a] = std::max(mx[a], pos[i*3+a]); }
    float ext = 0;
    for (int a = 0; a < 3; ++a) { c.norm.center[a] = 0.5f * (mn[a] + mx[a]); ext = std::max(ext, mx[a] - mn[a]); }
    if (!(ext > 0) || !std::isfinite(ext)) return c;
    c.norm.scale = 2.0f * fit / ext;   // longest side -> [-fit, fit]

    std::vector<double> cum(nt);
    std::vector<float> nrm(nt * 3);
    double total = 0;
    for (size_t t = 0; t < nt; ++t) {
        const int a = idx[t*3], b = idx[t*3+1], d = idx[t*3+2];
        if (a < 0 || b < 0 || d < 0 || size_t(a) >= nv || size_t(b) >= nv || size_t(d) >= nv) { cum[t] = total; continue; }
        const float* A = &pos[size_t(a)*3]; const float* B = &pos[size_t(b)*3]; const float* D = &pos[size_t(d)*3];
        const float e1[3] = {B[0]-A[0], B[1]-A[1], B[2]-A[2]}, e2[3] = {D[0]-A[0], D[1]-A[1], D[2]-A[2]};
        float cx = e1[1]*e2[2]-e1[2]*e2[1], cy = e1[2]*e2[0]-e1[0]*e2[2], cz = e1[0]*e2[1]-e1[1]*e2[0];
        const double area = 0.5 * std::sqrt(double(cx)*cx + double(cy)*cy + double(cz)*cz);
        const float len = std::sqrt(cx*cx + cy*cy + cz*cz);
        if (area > 0 && std::isfinite(area) && len > 0) {
            nrm[t*3] = cx/len; nrm[t*3+1] = cy/len; nrm[t*3+2] = cz/len;
            total += area;
        }
        cum[t] = total;
    }
    if (!(total > 0)) return c;

    std::mt19937 rng(seed);   // NOSONAR - reproducible sampling, not security
    std::uniform_real_distribution<double> U(0.0, 1.0);
    c.data.resize(size_t(n) * 6);
    for (int i = 0; i < n; ++i) {
        const size_t t = size_t(std::lower_bound(cum.begin(), cum.end(), U(rng) * total) - cum.begin());
        const size_t tt = std::min(t, nt - 1);
        float u = float(U(rng)), v = float(U(rng));
        if (u + v > 1) { u = 1 - u; v = 1 - v; }
        const float w = 1 - u - v;
        const float* A = &pos[size_t(idx[tt*3])*3]; const float* B = &pos[size_t(idx[tt*3+1])*3]; const float* D = &pos[size_t(idx[tt*3+2])*3];
        float p[3], q[3];
        for (int a = 0; a < 3; ++a) p[a] = (w*A[a] + u*B[a] + v*D[a] - c.norm.center[a]) * c.norm.scale;
        // 180 degrees about Y: editor frame (front -Z) -> model frame (front +Z)
        if (turn180) { q[0] = -p[0]; q[1] = p[1]; q[2] = -p[2]; } else { q[0] = p[0]; q[1] = p[1]; q[2] = p[2]; }
        float* o = &c.data[size_t(i)*6];
        o[0] = q[0]; o[1] = q[1]; o[2] = q[2];
        if (turn180) { o[3] = -nrm[tt*3]; o[4] = nrm[tt*3+1]; o[5] = -nrm[tt*3+2]; }
        else         { o[3] = nrm[tt*3];  o[4] = nrm[tt*3+1];  o[5] = nrm[tt*3+2]; }
    }
    return c;
}

std::vector<float> selectQueries(const Cloud& cloud, int count, unsigned seed)
{
    const size_t n = cloud.data.size() / 6;
    if (n == 0 || count <= 0) return {};
    std::mt19937 rng(seed);   // NOSONAR
    const size_t pool = size_t(count) * 4;
    std::vector<size_t> rows(pool);
    std::uniform_int_distribution<size_t> pick(0, n - 1);
    for (auto& r : rows) r = pick(rng);

    std::vector<float> out(size_t(count) * 6);
    std::vector<float> dist(pool, std::numeric_limits<float>::infinity());
    size_t cur = 0;
    for (int k = 0; k < count; ++k) {
        const float* p = &cloud.data[rows[cur] * 6];
        std::copy(p, p + 6, &out[size_t(k) * 6]);
        size_t best = 0; float bestD = -1;
        for (size_t j = 0; j < pool; ++j) {
            const float* q = &cloud.data[rows[j] * 6];
            const float dx = q[0]-p[0], dy = q[1]-p[1], dz = q[2]-p[2];
            dist[j] = std::min(dist[j], dx*dx + dy*dy + dz*dz);
            if (dist[j] > bestD) { bestD = dist[j]; best = j; }
        }
        cur = best;
    }
    return out;
}

int startStep(float strength, int steps)
{
    const float s = std::clamp(strength, 0.0f, 1.0f);
    return std::clamp(int(std::lround(float(steps) * (1.0f - s))), 0, std::max(0, steps - 1));
}

void toSourceFrame(std::vector<float>& p, const Normalization& n)
{
    const float inv = n.scale != 0 ? 1.0f / n.scale : 1.0f;
    for (size_t v = 0; v + 2 < p.size(); v += 3) {
        const float sg = n.turn180 ? -1.0f : 1.0f;
        const float x = sg * p[v], y = p[v+1], z = sg * p[v+2];   // undo the 180 degree turn (when there was one)
        p[v]   = x * inv + n.center[0];
        p[v+1] = y * inv + n.center[1];
        p[v+2] = z * inv + n.center[2];
    }
}

std::vector<float> pinMaskForRegion(const std::vector<float>& queries, const Normalization& norm,
                                    const std::vector<float>& box, float margin)
{
    const size_t n = queries.size() / 6;
    std::vector<float> pin(n, 0.0f);
    if (box.size() != 6) return pin;
    const float dx = box[3] - box[0], dy = box[4] - box[1], dz = box[5] - box[2];
    const float m = std::max(0.0f, margin) * std::sqrt(dx*dx + dy*dy + dz*dz);
    const float inv = norm.scale != 0 ? 1.0f / norm.scale : 1.0f;
    for (size_t i = 0; i < n; ++i) {
        // decoder frame -> source frame (undo the 180 degree turn about Y, the scale and the centre)
        const float sg = norm.turn180 ? -1.0f : 1.0f;
        const float p[3] = {sg * queries[i*6] * inv + norm.center[0], queries[i*6+1] * inv + norm.center[1],
                            sg * queries[i*6+2] * inv + norm.center[2]};
        bool inside = true;
        for (int a = 0; a < 3; ++a) inside = inside && p[a] >= box[a] - m && p[a] <= box[a+3] + m;
        pin[i] = inside ? 0.0f : 1.0f;
    }
    return pin;
}

QString parseRegion(const QString& spec, const std::vector<float>& pos, std::vector<float>& box)
{
    box.clear();
    if (pos.size() < 9) return QStringLiteral("the source mesh has no vertices");
    float mn[3] = {pos[0], pos[1], pos[2]}, mx[3] = {pos[0], pos[1], pos[2]};
    for (size_t i = 0; i + 2 < pos.size(); i += 3)
        for (int a = 0; a < 3; ++a) { mn[a] = std::min(mn[a], pos[i+a]); mx[a] = std::max(mx[a], pos[i+a]); }
    const QString s = spec.trimmed();
    const QStringList nums = s.split(',', Qt::SkipEmptyParts);
    if (nums.size() == 6) {
        std::vector<float> b;
        for (const QString& n : nums) { bool ok = false; const float v = n.trimmed().toFloat(&ok); if (!ok || !std::isfinite(v)) return QStringLiteral("bad number in region: %1").arg(n); b.push_back(v); }
        for (int a = 0; a < 3; ++a) if (b[a] >= b[a+3]) return QStringLiteral("region min must be below max on every axis");
        box = b;
        return {};
    }
    const QStringList parts = s.split(':');
    const QString side = parts[0].toLower();
    float frac = 0.3f;
    if (parts.size() > 2) return QStringLiteral("region has too many ':' parts (use side or side:fraction)");
    if (parts.size() == 2) { bool ok = false; frac = parts[1].toFloat(&ok); if (!ok) return QStringLiteral("bad fraction in region: %1").arg(parts[1]); }
    if (!(frac > 0.0f && frac <= 1.0f)) return QStringLiteral("region fraction must be in (0, 1]");
    box = {mn[0], mn[1], mn[2], mx[0], mx[1], mx[2]};
    int axis = 1; bool high = true;
    if (side == "top") { axis = 1; high = true; } else if (side == "bottom") { axis = 1; high = false; }
    else if (side == "right") { axis = 0; high = true; } else if (side == "left") { axis = 0; high = false; }
    else if (side == "back") { axis = 2; high = true; } else if (side == "front") { axis = 2; high = false; }
    else { box.clear(); return QStringLiteral("region must be 6 numbers (minx,miny,minz,maxx,maxy,maxz) or top|bottom|left|right|front|back[:fraction]"); }
    const float ext = mx[axis] - mn[axis];
    if (high) box[axis] = mx[axis] - ext * frac; else box[axis+3] = mn[axis] + ext * frac;
    return {};
}

QString generate(const std::vector<float>& positions, const std::vector<int>& indices,
                 const Options& opts, const QImage& condition,
                 const VariantFn& onVariant, const ProgressFn& progress)
{
    using Stage = MeshGenPredictor::Stage;
    // Option validation first: it must not depend on the build or on which models are installed.
    if (opts.count < 1 || opts.count > 64) return QStringLiteral("count must be 1..64");
    if (!(opts.strength > 0.0f && opts.strength <= 1.0f)) return QStringLiteral("strength must be in (0, 1]");
    if (!opts.regionBox.empty() && opts.regionBox.size() != 6)
        return QStringLiteral("region must be 6 numbers: min xyz then max xyz");
    if (!TripoSGPredictor::isAvailable())
        return QStringLiteral("Mesh variants need an ONNX build (rebuild with -DENABLE_ONNX=ON).");
    if (!TripoSGPredictor::modelsPresent(false) || !TripoSGPredictor::encoderPresent())
        return QStringLiteral("TripoSG models (including triposg_vae_encoder.onnx) are not installed. "
                              "They download on first use; if the encoder is not hosted yet, export it with "
                              "scripts/export-triposg-encoder-onnx.py and drop it in ai_models/triposg/.");

    Cloud cloud = sampleSurface(positions, indices, opts.cloudPoints, opts.seed, 0.95f, !opts.facesPlusZ);
    if (cloud.data.empty()) return QStringLiteral("the source mesh has no usable surface");
    const std::vector<float> queries = selectQueries(cloud, 2048, opts.seed + 1);

    std::vector<float> z;
    QString err;
    if (progress && !progress(0, opts.count, Stage::Encode, 0, 1)) return QStringLiteral("cancelled");
    if (!TripoSGPredictor::encodeCloud(cloud.data, queries, z, &err)) return err;

    std::vector<float> pin;
    if (!opts.regionBox.empty()) {
        if (opts.regionBox.size() != 6) return QStringLiteral("region must be 6 numbers: min xyz then max xyz");
        pin = pinMaskForRegion(queries, cloud.norm, opts.regionBox, opts.regionMargin);
        size_t free = 0;
        for (float f : pin) free += f < 0.5f;
        if (free == 0) return QStringLiteral("the region contains no part of the mesh");
    }

    for (int k = 0; k < opts.count; ++k) {
        TripoSGPredictor::Options o;
        o.pinMask = pin;
        o.sdfResolution = opts.resolution;
        o.flowSteps = opts.steps;
        o.guidanceScale = condition.isNull() ? 0.0f : opts.guidance;
        o.seed = opts.seed + unsigned(k) * 7919u;
        o.smoothMesh = opts.smooth;
        o.refineSurface = opts.refine;
        o.initLatent = z;
        o.initStrength = opts.strength;
        MeshGenPredictor::Result r = TripoSGPredictor::predict(
            condition, o, [&](Stage st, int done, int total) {
                return !progress || progress(k, opts.count, st, done, total);
            });
        if (!r.ok) return r.error.isEmpty() ? QStringLiteral("variant generation failed") : r.error;
        toSourceFrame(r.positions, cloud.norm);
        if (onVariant && !onVariant(k, std::move(r))) return QStringLiteral("cancelled");
    }
    return {};
}

std::vector<float> sampleLatent(const std::vector<float>& mean, const std::vector<float>& logvar, unsigned seed)
{
    std::vector<float> z = mean;
    if (logvar.size() != mean.size()) return z;
    std::mt19937 rng(seed);   // NOSONAR - reproducible sampling, not security
    std::normal_distribution<float> gauss(0.0f, 1.0f);
    for (size_t i = 0; i < z.size(); ++i) {
        // DiagonalGaussianDistribution clamps logvar to [-30, 20]
        const float lv = std::clamp(logvar[i], -30.0f, 20.0f);
        z[i] = mean[i] + std::exp(0.5f * lv) * gauss(rng);
    }
    return z;
}

QString enhance(const std::vector<float>& positions, const std::vector<int>& indices,
                const EnhanceOptions& opts, const QImage& condition,
                MeshGenPredictor::Result& out, const ProgressFn& progress)
{
    using Stage = MeshGenPredictor::Stage;
    // Option validation first: independent of the build and of which models are installed.
    if (condition.isNull()) return QStringLiteral("Enhance needs a reference image (a photo, or a render of the mesh from the front).");
    if (opts.steps < 1 || opts.steps > 100) return QStringLiteral("steps must be 1..100");
    if (!TripoSGPredictor::isAvailable())
        return QStringLiteral("Enhance needs an ONNX build (rebuild with -DENABLE_ONNX=ON).");
    if (!TripoSGPredictor::detailModelsPresent())
        return QStringLiteral("DetailGen3D models are not installed (ai_models/detailgen3d/). They download on first use; "
                              "if they are not hosted yet, export them with scripts/export-detailgen3d-onnx.py.");

    Cloud cloud = sampleSurface(positions, indices, opts.cloudPoints, opts.seed, 0.95f, !opts.facesPlusZ);
    if (cloud.data.empty()) return QStringLiteral("the source mesh has no usable surface");
    const std::vector<float> queries = selectQueries(cloud, 2048, opts.seed + 1);

    std::vector<float> mean, logvar;
    QString err;
    if (progress && !progress(0, 1, Stage::Encode, 0, 1)) return QStringLiteral("cancelled");
    if (!TripoSGPredictor::encodeCloud(cloud.data, queries, mean, &err, /*detail=*/true, &logvar)) return err;

    TripoSGPredictor::Options o;
    o.detailGen = true;
    o.sdfResolution = opts.resolution;
    o.flowSteps = opts.steps;
    o.guidanceScale = opts.guidance;
    o.seed = opts.seed;
    o.smoothMesh = opts.smooth;
    o.refineSurface = opts.refine;
    o.initLatent = sampleLatent(mean, logvar, opts.seed + 2);
    out = TripoSGPredictor::predict(condition, o, [&](Stage st, int done, int total) {
        return !progress || progress(0, 1, st, done, total);
    });
    if (!out.ok) return out.error.isEmpty() ? QStringLiteral("enhance failed") : out.error;
    toSourceFrame(out.positions, cloud.norm);
    return {};
}

}  // namespace MeshVariants
