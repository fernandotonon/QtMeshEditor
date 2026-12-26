#pragma once
#include <algorithm>
#include <cmath>

namespace Cinematic {
// Coordinates are relative to the bounding box, with Y up and Z out of the cloth.
// Evaluate from rest, even when seeking backwards or sampling a shutter interval.
inline float bannerOffset(float x, float y, float seconds, float strength)
{
    auto smooth = [](float t) {
        t = std::clamp(t, 0.f, 1.f);
        return t*t*(3-2*t);
    };
    const float mask = smooth((.75f-y)*4) * smooth((std::abs(x)-.035f)*12) * smooth((y-.08f)*6);
    const float phase = seconds*4 + x*5 - y*3;
    return strength*.042f*mask*(std::sin(phase)+.18f*std::sin(phase*2.4f+y*5));
}
}
