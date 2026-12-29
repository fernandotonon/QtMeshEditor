#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace RenderCore {
// Denoising of traced frames. Pure data: no Ogre, no Qt, so it runs headless
// and in unit tests. Every method takes the same guide buffers the tracer
// already produces per pixel (first-hit normal, distance, surface id, albedo).
struct DenoisePixel {
    float color[3]={0,0,0};   // traced radiance (linear)
    float albedo[3]={0,0,0};  // first-hit base colour; zero = unknown
    float normal[3]={0,0,0};  // first-hit shading normal
    float distance=0;         // first-hit ray distance
    int surface=-1;           // material id, -1 = no hit (never filtered)
    bool filter=true;         // false: a deterministic ray, keep it sharp
};

enum class DenoiseMethod {
    Off,        // leave the samples as traced
    Bilateral,  // small joint bilateral filter (the historic default)
    Atrous,     // edge-avoiding a-trous wavelet filter, albedo demodulated
    Oidn,       // Intel Open Image Denoise when compiled in, else Atrous
};

// "off" | "filter" | "atrous" | "oidn" | "auto". Unknown ids return false.
// "auto" picks Oidn when it is available and Atrous otherwise.
bool parseDenoiseMethod(const std::string &id, DenoiseMethod &out);
const char *denoiseMethodId(DenoiseMethod m);
bool oidnAvailable();

struct DenoiseOptions {
    int iterations=5;          // a-trous passes; footprint 2^iterations+1 pixels
    float colorSigma=4.f;      // luminance edge stop, in local standard deviations
    float normalPower=64.f;    // normal edge stop exponent
    float depthSigma=.025f;    // relative distance edge stop
};

struct DenoiseReport {
    DenoiseMethod used=DenoiseMethod::Off;  // what actually ran
    std::string note;                       // why a request fell back, if it did
};

// Filters `pixels` in place (row-major, width*height). Returns false only when
// `cancelled` asked to stop; the buffer is then partially filtered.
bool denoise(std::vector<DenoisePixel> &pixels, int width, int height, DenoiseMethod method,
             const DenoiseOptions &options, const std::function<bool()> &cancelled,
             DenoiseReport *report=nullptr);
}
