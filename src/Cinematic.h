#pragma once
#include <QJsonObject>
#include <QDir>
#include <QString>
#include <QStringList>

namespace RenderCore { struct VolumeGrid; }
namespace Cinematic {
// Assets resolve against the document, never the worker's current directory.
QString validate(const QJsonObject &scene, const QString &path, bool checkFiles = true);
/// Validates look.traceVolume and, when `grid` is given, builds its density grid.
QString parseTraceVolume(const QJsonValue &value, RenderCore::VolumeGrid *grid);
QString read(const QString &path, QJsonObject &scene);
QString save(const QString &path, const QJsonObject &scene);
/// Object fields that hold a file path relative to the scene file.
inline QStringList assetKeys() { return {"asset", "heightMap", "latticeMask"}; }
/// Rewrite every relative object file path so a scene moved from `from` to `to`
/// still names the same files.
void rebaseAssets(QJsonObject &scene, const QDir &from, const QDir &to);
double clipTime(double seconds, double offset, double length, bool loop);
}
