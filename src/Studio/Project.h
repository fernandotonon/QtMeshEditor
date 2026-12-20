#pragma once
#include <QJsonArray>
#include <QJsonObject>

namespace Studio {
inline bool isProjectPath(const QString &path) { return path.endsWith(".qtstudio", Qt::CaseInsensitive); }
QString uid();
QJsonObject project(const QString &title);
QJsonObject shot();
QJsonObject character();
QJsonObject selectedTake(const QJsonObject &shot);
QString validate(const QJsonObject &document);
QString read(const QString &path, QJsonObject &document);
QString save(const QString &path, const QJsonObject &document);
}
