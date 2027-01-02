#pragma once
#include "../Core/Platform.h"

namespace Studio {
struct Request {
    QString document;
    QString renderer;
    int shotIndex = -1; // -1 exports selected takes
    QStringList languages;
    bool approveMissing = false; // explicit batch action only
};
QtMesh::Providers localProviders(const QString &renderer);
// One SRT cue timed to its speech (milliseconds; speech times relative to the shot, -1 = none).
QString subtitleCue(int number, qint64 shotStart, qint64 shotLength, qint64 speechStart, qint64 speechEnd,
                    const QString &text);
QString produce(const Request &request, QJsonObject &project, const QtMesh::Execution &execution,
                const QtMesh::Providers &providers);
// The fraction describes the current stage. Negative means the tool reports no count.
using Progress = std::function<void(const QString &, double)>;
QtMesh::Execution worker(std::function<bool()> cancelled, Progress progress);
// Runs the voice's effect ("radio", "network", "helmet"; none = unchanged) on a spoken
// WAV. `path` becomes the processed file. Export and the dialogue preview share it.
QString applyVoiceEffect(const QJsonObject &voice, QString &path, const QtMesh::Execution &exec);

class MediaProgress {
public:
    MediaProgress(const QStringList &arguments, Progress report);
    void consume(const QByteArray &bytes);
private:
    Progress report;
    QByteArray pending;
    QString device;
    bool blender = false, cinematic = false;
    int steps = 0, frames = 0, lastStep = 0, lastTile = 0, lastFrame = 0;
    int regions = 1, region = 0;
};
}
