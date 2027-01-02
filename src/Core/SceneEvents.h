#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace QtMesh {
// Event frames use the authored frame rate. Re-sample once for a delivery rate.
inline int eventFrame(int key, int rate, int fps)
{
    return qRound(double(key) * fps / rate);
}

inline QJsonArray orderedEvents(const QJsonObject &scene)
{
    auto events = scene["events"].toArray().toVariantList();
    std::stable_sort(events.begin(), events.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap()["frame"].toInt() < b.toMap()["frame"].toInt();
    });
    return QJsonArray::fromVariantList(events);
}

// What an impact strikes. Each material has its own sound and debris;
// "metal" (the default) is the original ringing anvil hit with sparks.
inline const QStringList &impactMaterials()
{
    static const QStringList names{"metal","flesh","wood","stone","earth"};
    return names;
}

inline QString impactMaterial(const QJsonObject &event)
{
    return event["material"].toString("metal");
}

// One hit, t seconds after contact. noise is a seeded white-noise source;
// low is a running one-pole low-pass of it (the caller owns the state).
inline double impactSample(const QString &material, double t, double noise, double &low)
{
    constexpr double tau = 6.283185307179586;
    if (material == "flesh") {
        // Dull body blow: a short low thump and a muffled slap, no ring.
        low += .12*(noise-low);
        return std::exp(-28*t)*.5*std::sin(tau*82*t*(1-.35*t))
             + std::exp(-70*t)*.9*low;
    }
    if (material == "wood") {
        // Hollow knock: two damped body modes and a crack of noise.
        low += .45*(noise-low);
        return std::exp(-32*t)*(.3*std::sin(tau*190*t)+.18*std::sin(tau*470*t))
             + std::exp(-140*t)*.55*low;
    }
    if (material == "stone") {
        // Pick on rock: a bright click and a gritty crunch that settles.
        low += .3*(noise-low);
        return std::exp(-260*t)*.5*noise
             + std::exp(-22*t)*.45*low
             + std::exp(-40*t)*.16*std::sin(tau*150*t);
    }
    if (material == "earth") {
        // Heavy ground blow: low boom under a rumble of falling dirt.
        low += .05*(noise-low);
        return std::exp(-7*t)*.42*std::sin(tau*48*t*(1-.2*t))
             + std::exp(-5*t)*1.4*low;
    }
    return std::exp(-6*t)*(0.28*std::cos(6400*t)+0.19*std::cos(10643*t))
         + std::exp(-48*t)*0.38*std::cos(1120*t);
}

// Mono signed 16-bit, 48 kHz. Render directly into the requested range,
// including the tail of a hit before the in-point.
inline QByteArray impactAudio(const QJsonObject& scene, int first, int count, int fps)
{
    const int rate = scene["fps"].toInt(24);
    QByteArray pcm;
    if (fps <= 0 || rate <= 0 || count <= 0 || double(count)/fps > 600) return pcm;
    const int size = qRound(double(count)*48000/fps);
    for (auto entry : orderedEvents(scene)) {
        const auto event = entry.toObject();
        if (event["type"] != "impact" || !event["sound"].toBool(true)) continue;
        const auto at = eventFrame(event["frame"].toInt(),rate,fps);
        const auto offset = qRound64((double(at)-first)*48000/fps);
        if (offset >= size || offset <= -48000) continue;
        if (pcm.isEmpty()) pcm = QByteArray(size*2,0);
        const auto material = impactMaterial(event);
        const double gain = std::clamp(event["volume"].toDouble(1), 0., 2.);
        // Noise is generated from the start of the hit, so a cut in the middle
        // of a tail renders the same samples as the full hit.
        quint32 state = quint32(event["seed"].toInt(event["frame"].toInt()))*2654435761u + 1u;
        double low = 0;
        for (int i = 0; i < 48000 && offset+i < size; ++i) {
            state = state*1664525u + 1013904223u;
            const double noise = double(state >> 8)/8388608. - 1.;
            const double value = gain*impactSample(material, i/48000., noise, low);
            if (offset+i < 0) continue;
            char *sample = pcm.data()+2*(offset+i);
            const int mixed = qFromLittleEndian<qint16>(sample)+int(32767*value);
            qToLittleEndian<qint16>(std::clamp(mixed,-32768,32767),sample);
        }
    }
    return pcm;
}
}
