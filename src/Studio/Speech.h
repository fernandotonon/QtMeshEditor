#pragma once
#include "../Core/Platform.h"

namespace Studio {
QString audioDirectory(const QString &id);
QString audioPython(const QString &id);
bool audioInstalled(const QString &id);
void registerSpeech(QtMesh::Providers &providers);
QStringList speechLanguages();
QVariantList narratorChoices(const QString &language);
QJsonObject narratorSettings(const QJsonObject &tracks, const QString &language);
QJsonObject speakerSettings(const QJsonObject &doc, const QString &language, const QString &character);
QString synthesize(const QJsonObject &settings, const QString &text, const QString &file,
                   const QtMesh::Execution &execution, const QtMesh::Providers &providers);
}
