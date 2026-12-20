/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "VertexPalette.h"

#include "VertexShading.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace VertexPalette {

namespace {

uint8_t to8(float v)
{
    return static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
}

struct Lab {
    double L, a, b;
};

double srgbToLinear(double c)
{
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

Lab toLab(const Swatch& s)
{
    const double r = srgbToLinear(s.r / 255.0), g = srgbToLinear(s.g / 255.0), b = srgbToLinear(s.b / 255.0);
    double x = (0.4124564 * r + 0.3575761 * g + 0.1804375 * b) / 0.95047;
    double y = (0.2126729 * r + 0.7151522 * g + 0.0721750 * b);
    double z = (0.0193339 * r + 0.1191920 * g + 0.9503041 * b) / 1.08883;
    const auto f = [](double t) { return t > 0.008856 ? std::cbrt(t) : 7.787 * t + 16.0 / 116.0; };
    x = f(x); y = f(y); z = f(z);
    return {116.0 * y - 16.0, 500.0 * (x - y), 200.0 * (y - z)};
}

double deg2rad(double d) { return d * 3.14159265358979323846 / 180.0; }
double rad2deg(double r) { return r * 180.0 / 3.14159265358979323846; }

/// CIEDE2000 (Sharma, Wu, Dalal 2005), kL = kC = kH = 1.
double ciede2000(const Lab& p, const Lab& q)
{
    const double C1 = std::hypot(p.a, p.b), C2 = std::hypot(q.a, q.b);
    const double Cm = (C1 + C2) / 2.0;
    const double G = 0.5 * (1.0 - std::sqrt(std::pow(Cm, 7) / (std::pow(Cm, 7) + std::pow(25.0, 7))));
    const double a1 = (1 + G) * p.a, a2 = (1 + G) * q.a;
    const double Cp1 = std::hypot(a1, p.b), Cp2 = std::hypot(a2, q.b);
    const auto hue = [](double b, double a) {
        if (a == 0 && b == 0) return 0.0;
        double h = rad2deg(std::atan2(b, a));
        return h < 0 ? h + 360.0 : h;
    };
    const double h1 = hue(p.b, a1), h2 = hue(q.b, a2);
    const double dL = q.L - p.L, dC = Cp2 - Cp1;
    double dh = 0;
    if (Cp1 * Cp2 != 0) {
        dh = h2 - h1;
        if (dh > 180) dh -= 360; else if (dh < -180) dh += 360;
    }
    const double dH = 2 * std::sqrt(Cp1 * Cp2) * std::sin(deg2rad(dh / 2));
    const double Lm = (p.L + q.L) / 2, Cpm = (Cp1 + Cp2) / 2;
    double hm = h1 + h2;
    if (Cp1 * Cp2 == 0) hm = h1 + h2;
    else if (std::abs(h1 - h2) <= 180) hm = (h1 + h2) / 2;
    else hm = (h1 + h2 < 360) ? (h1 + h2 + 360) / 2 : (h1 + h2 - 360) / 2;
    const double T = 1 - 0.17 * std::cos(deg2rad(hm - 30)) + 0.24 * std::cos(deg2rad(2 * hm))
                     + 0.32 * std::cos(deg2rad(3 * hm + 6)) - 0.20 * std::cos(deg2rad(4 * hm - 63));
    const double dTheta = 30 * std::exp(-std::pow((hm - 275) / 25, 2));
    const double Rc = 2 * std::sqrt(std::pow(Cpm, 7) / (std::pow(Cpm, 7) + std::pow(25.0, 7)));
    const double Sl = 1 + 0.015 * std::pow(Lm - 50, 2) / std::sqrt(20 + std::pow(Lm - 50, 2));
    const double Sc = 1 + 0.045 * Cpm, Sh = 1 + 0.015 * Cpm * T;
    const double Rt = -std::sin(deg2rad(2 * dTheta)) * Rc;
    const double a = dL / Sl, b = dC / Sc, c = dH / Sh;
    return std::sqrt(a * a + b * b + c * c + Rt * b * c);
}

struct Box {
    std::vector<WeightedColour> pts;
    int widest() const
    {
        float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
        for (const auto& p : pts) {
            const float v[3] = {p.r, p.g, p.b};
            for (int i = 0; i < 3; ++i) { mn[i] = std::min(mn[i], v[i]); mx[i] = std::max(mx[i], v[i]); }
        }
        int best = 0;
        for (int i = 1; i < 3; ++i)
            if (mx[i] - mn[i] > mx[best] - mn[best]) best = i;
        return best;
    }
    float range() const
    {
        float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
        for (const auto& p : pts) {
            const float v[3] = {p.r, p.g, p.b};
            for (int i = 0; i < 3; ++i) { mn[i] = std::min(mn[i], v[i]); mx[i] = std::max(mx[i], v[i]); }
        }
        return std::max({mx[0] - mn[0], mx[1] - mn[1], mx[2] - mn[2]});
    }
    double weight() const
    {
        double w = 0;
        for (const auto& p : pts) w += p.weight;
        return w;
    }
};

struct Centre {
    float r = 0, g = 0, b = 0;
    double weight = 0;
};

Centre average(const std::vector<WeightedColour>& pts)
{
    Centre c;
    for (const auto& p : pts) { c.r += static_cast<float>(p.r * p.weight); c.g += static_cast<float>(p.g * p.weight); c.b += static_cast<float>(p.b * p.weight); c.weight += p.weight; }
    if (c.weight > 0) { c.r /= static_cast<float>(c.weight); c.g /= static_cast<float>(c.weight); c.b /= static_cast<float>(c.weight); }
    return c;
}

std::vector<Centre> medianCut(const std::vector<WeightedColour>& colours, int count)
{
    std::vector<Box> boxes(1);
    boxes[0].pts = colours;
    while (static_cast<int>(boxes.size()) < count) {
        // Split the box with the widest range that still has two distinct colours.
        int pick = -1;
        float best = 1e-6f;
        for (size_t i = 0; i < boxes.size(); ++i) {
            if (boxes[i].pts.size() < 2) continue;
            const float r = boxes[i].range();
            if (r > best) { best = r; pick = static_cast<int>(i); }
        }
        if (pick < 0) break;
        Box& b = boxes[pick];
        const int axis = b.widest();
        std::sort(b.pts.begin(), b.pts.end(), [axis](const WeightedColour& x, const WeightedColour& y) {
            const float xv = axis == 0 ? x.r : axis == 1 ? x.g : x.b;
            const float yv = axis == 0 ? y.r : axis == 1 ? y.g : y.b;
            return xv < yv;
        });
        // Weighted median split.
        const double half = b.weight() / 2.0;
        double acc = 0;
        size_t cut = 1;
        for (size_t i = 0; i < b.pts.size(); ++i) {
            acc += b.pts[i].weight;
            if (acc >= half) { cut = std::clamp<size_t>(i + 1, 1, b.pts.size() - 1); break; }
        }
        Box hi;
        hi.pts.assign(b.pts.begin() + static_cast<long>(cut), b.pts.end());
        b.pts.resize(cut);
        boxes.push_back(std::move(hi));
    }
    std::vector<Centre> out;
    for (const auto& b : boxes) if (!b.pts.empty()) out.push_back(average(b.pts));
    return out;
}

std::vector<Centre> kmeans(const std::vector<WeightedColour>& colours, int count)
{
    std::vector<Centre> centres = medianCut(colours, count); // deterministic seeding
    for (int iter = 0; iter < 10 && !centres.empty(); ++iter) {
        std::vector<std::vector<WeightedColour>> groups(centres.size());
        for (const auto& p : colours) {
            size_t best = 0;
            double bd = 1e30;
            for (size_t k = 0; k < centres.size(); ++k) {
                const double d = std::pow(p.r - centres[k].r, 2) + std::pow(p.g - centres[k].g, 2)
                                 + std::pow(p.b - centres[k].b, 2);
                if (d < bd) { bd = d; best = k; }
            }
            groups[best].push_back(p);
        }
        for (size_t k = 0; k < centres.size(); ++k)
            if (!groups[k].empty()) centres[k] = average(groups[k]);
    }
    // Recompute final weights for ordering.
    for (auto& c : centres) c.weight = 0;
    for (const auto& p : colours) {
        size_t best = 0;
        double bd = 1e30;
        for (size_t k = 0; k < centres.size(); ++k) {
            const double d = std::pow(p.r - centres[k].r, 2) + std::pow(p.g - centres[k].g, 2)
                             + std::pow(p.b - centres[k].b, 2);
            if (d < bd) { bd = d; best = k; }
        }
        centres[best].weight += p.weight;
    }
    return centres;
}

} // namespace

bool metricFromId(const std::string& id, Metric* out)
{
    Metric m;
    if (id == "rgb" || id == "euclidean") m = Metric::Rgb;
    else if (id == "ciede2000" || id == "de2000" || id == "perceptual") m = Metric::Ciede2000;
    else return false;
    if (out) *out = m;
    return true;
}

bool algorithmFromId(const std::string& id, Algorithm* out)
{
    Algorithm a;
    if (id == "median-cut" || id == "median_cut" || id == "mediancut") a = Algorithm::MedianCut;
    else if (id == "kmeans" || id == "k-means") a = Algorithm::KMeans;
    else return false;
    if (out) *out = a;
    return true;
}

Swatch toSwatch(const Ogre::ColourValue& c)
{
    Swatch s;
    s.r = to8(c.r);
    s.g = to8(c.g);
    s.b = to8(c.b);
    return s;
}

std::vector<WeightedColour> collectMeshColours(const std::vector<EditableSubMesh>& subs)
{
    std::vector<WeightedColour> out;
    for (const auto& sub : subs) {
        const size_t nf = VertexShading::faceCount(sub);
        for (size_t f = 0; f < nf; ++f) {
            if (VertexShading::isFlatLike(VertexShading::modeOf(sub, f))) {
                const Ogre::ColourValue c = VertexShading::faceColour(sub, f);
                out.push_back({c.r, c.g, c.b, 1.0});
                continue;
            }
            for (unsigned int v : VertexShading::faceCorners(sub, f)) {
                if (v >= sub.vertices.size()) continue;
                const Ogre::ColourValue c = sub.vertices[v].hasColor ? sub.vertices[v].color : Ogre::ColourValue::White;
                out.push_back({c.r, c.g, c.b, 1.0});
            }
        }
    }
    return out;
}

std::vector<Swatch> extract(const std::vector<WeightedColour>& colours, int count, Algorithm algo)
{
    if (colours.empty() || count < 1) return {};
    // Merge identical (8-bit) colours first: the splits then act on DISTINCT colours (a box
    // holding ten copies of red must not be cut through the copies) and big meshes get cheap.
    std::map<std::array<uint8_t, 3>, double> merged;
    for (const auto& c : colours) merged[{to8(c.r), to8(c.g), to8(c.b)}] += c.weight;
    std::vector<WeightedColour> distinct;
    distinct.reserve(merged.size());
    for (const auto& [k, w] : merged) distinct.push_back({k[0] / 255.0f, k[1] / 255.0f, k[2] / 255.0f, w});
    std::vector<Centre> centres = (algo == Algorithm::KMeans) ? kmeans(distinct, count) : medianCut(distinct, count);
    std::stable_sort(centres.begin(), centres.end(), [](const Centre& a, const Centre& b) { return a.weight > b.weight; });
    std::vector<Swatch> out;
    for (const auto& c : centres) {
        Swatch s;
        s.r = to8(c.r); s.g = to8(c.g); s.b = to8(c.b);
        if (std::find(out.begin(), out.end(), s) == out.end()) out.push_back(s); // distinct
    }
    return out;
}

std::vector<Swatch> extractFromImage(const uint8_t* rgba, int width, int height, int count, Algorithm algo)
{
    if (!rgba || width <= 0 || height <= 0) return {};
    // Collapse identical 5-bit colours first: a 4k texture is 16M samples, the cube has 32k cells.
    std::vector<double> hist(32 * 32 * 32, 0.0);
    for (long i = 0; i < static_cast<long>(width) * height; ++i) {
        const uint8_t* p = rgba + i * 4;
        if (p[3] == 0) continue; // fully transparent pixels carry no colour
        ++hist[(p[0] >> 3) * 1024 + (p[1] >> 3) * 32 + (p[2] >> 3)];
    }
    std::vector<WeightedColour> pts;
    for (int i = 0; i < 32 * 32 * 32; ++i) {
        if (hist[i] <= 0) continue;
        const int r = i / 1024, g = (i / 32) % 32, b = i % 32;
        pts.push_back({(r * 8 + 4) / 255.0f, (g * 8 + 4) / 255.0f, (b * 8 + 4) / 255.0f, hist[i]});
    }
    return extract(pts, count, algo);
}

double distance(const Swatch& a, const Swatch& b, Metric metric)
{
    if (metric == Metric::Ciede2000) return ciede2000(toLab(a), toLab(b));
    const double dr = a.r - b.r, dg = a.g - b.g, db = a.b - b.b;
    return std::sqrt(dr * dr + dg * dg + db * db);
}

int nearestIndex(const std::vector<Swatch>& palette, const Swatch& c, Metric metric)
{
    int best = -1;
    double bd = 1e300;
    for (size_t i = 0; i < palette.size(); ++i) {
        const double d = distance(palette[i], c, metric);
        if (d < bd) { bd = d; best = static_cast<int>(i); }
    }
    return best;
}

QuantizeResult quantizeToPalette(std::vector<EditableSubMesh>& subs, const std::vector<Swatch>& palette, Metric metric)
{
    QuantizeResult r;
    if (palette.empty()) {
        r.ok = false;
        r.error = "palette is empty";
        return r;
    }
    const auto snap = [&](Ogre::ColourValue& c) {
        const Swatch s = palette[static_cast<size_t>(nearestIndex(palette, toSwatch(c), metric))];
        const Ogre::ColourValue n(s.r / 255.0f, s.g / 255.0f, s.b / 255.0f, c.a);
        const bool moved = std::abs(n.r - c.r) > 1e-6f || std::abs(n.g - c.g) > 1e-6f || std::abs(n.b - c.b) > 1e-6f;
        c = n;
        return moved;
    };
    for (auto& sub : subs) {
        std::vector<char> flatVertex(sub.vertices.size(), 0);
        const size_t nf = VertexShading::faceCount(sub);
        for (size_t f = 0; f < nf; ++f) {
            if (!VertexShading::isFlatLike(VertexShading::modeOf(sub, f))) continue;
            Ogre::ColourValue c = VertexShading::faceColour(sub, f);
            const Ogre::ColourValue before = c;
            snap(c);
            bool faceMoved = false;
            for (unsigned int v : VertexShading::faceCorners(sub, f)) {
                if (v >= sub.vertices.size()) continue;
                flatVertex[v] = 1;
                EditableVertex& vert = sub.vertices[v];
                const Ogre::ColourValue old = vert.hasColor ? vert.color : Ogre::ColourValue::White;
                const Ogre::ColourValue n(c.r, c.g, c.b, old.a);
                if (!vert.hasColor || std::abs(n.r - old.r) > 1e-6f || std::abs(n.g - old.g) > 1e-6f || std::abs(n.b - old.b) > 1e-6f) {
                    faceMoved = true;
                    ++r.verticesChanged;
                }
                vert.hasColor = true;
                vert.color = n;
            }
            (void)before;
            if (faceMoved) ++r.facesChanged;
        }
        for (size_t v = 0; v < sub.vertices.size(); ++v) {
            if (flatVertex[v]) continue;
            EditableVertex& vert = sub.vertices[v];
            Ogre::ColourValue c = vert.hasColor ? vert.color : Ogre::ColourValue::White;
            const bool had = vert.hasColor;
            if (snap(c) || !had) ++r.verticesChanged;
            vert.hasColor = true;
            vert.color = c;
        }
    }
    return r;
}

uint8_t ps1Quantize8(uint8_t v)
{
    const uint8_t v5 = static_cast<uint8_t>(v >> 3);
    return static_cast<uint8_t>((v5 << 3) | (v5 >> 2));
}

Ogre::ColourValue ps1Quantize(const Ogre::ColourValue& c)
{
    return Ogre::ColourValue(ps1Quantize8(to8(c.r)) / 255.0f, ps1Quantize8(to8(c.g)) / 255.0f,
                             ps1Quantize8(to8(c.b)) / 255.0f, c.a);
}

int quantizeToPs1(std::vector<EditableSubMesh>& subs)
{
    int changed = 0;
    for (auto& sub : subs)
        for (auto& v : sub.vertices) {
            const Ogre::ColourValue src = v.hasColor ? v.color : Ogre::ColourValue::White;
            const Ogre::ColourValue q = ps1Quantize(src);
            if (!v.hasColor || std::abs(q.r - src.r) > 1e-6f || std::abs(q.g - src.g) > 1e-6f || std::abs(q.b - src.b) > 1e-6f) ++changed;
            v.hasColor = true;
            v.color = q;
        }
    return changed;
}

} // namespace VertexPalette
