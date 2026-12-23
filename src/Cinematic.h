#pragma once
#include <QJsonObject>
#include <QString>

namespace Cinematic {
// Assets resolve against the document, never the worker's current directory.
QString validate(const QJsonObject &scene, const QString &path, bool checkFiles = true);
QString read(const QString &path, QJsonObject &scene);
QString save(const QString &path, const QJsonObject &scene);
double clipTime(double seconds, double offset, double length, bool loop);
}
