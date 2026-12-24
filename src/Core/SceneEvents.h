#pragma once
#include <QJsonArray>
#include <QJsonObject>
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
        for (int i = std::max(0,int(-offset)); i < 48000 && offset+i < size; ++i) {
            const double t = i/48000.;
            const double value = std::exp(-6*t)*(0.28*std::cos(6400*t)+0.19*std::cos(10643*t))
                               + std::exp(-48*t)*0.38*std::cos(1120*t);
            char *sample = pcm.data()+2*(offset+i);
            const int mixed = qFromLittleEndian<qint16>(sample)+int(32767*value);
            qToLittleEndian<qint16>(std::clamp(mixed,-32768,32767),sample);
        }
    }
    return pcm;
}
}
