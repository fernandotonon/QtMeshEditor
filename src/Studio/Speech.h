#pragma once
#include "../Core/Platform.h"

namespace Studio {
QString audioDirectory(const QString &id);
QString audioPython(const QString &id);
bool audioInstalled(const QString &id);
void registerSpeech(QtMesh::Providers &providers);
QStringList speechLanguages();
// A neutral sentence for recording a language's narrator sample.
QString narratorSampleSentence(const QString &language);
// Narrator settings store the sample relative to the project; resolve it for synthesis.
void resolveSample(QJsonObject &voice, const QString &document);
QVariantList narratorChoices(const QString &language);
QJsonObject narratorSettings(const QJsonObject &tracks, const QString &language);
QJsonObject speakerSettings(const QJsonObject &doc, const QString &language, const QString &character);
// Spoken text split at [pause N] markers (N seconds, up to 10). Each part
// is voiced on its own and the parts are joined with exact silences.
struct SpeechPart { QString text; double pauseAfter = 0; };
QList<SpeechPart> speechParts(const QString &text, QString *error = nullptr);
QString withoutPauseMarks(const QString &text);
// Named post-processing for a voice ("network", "radio", "helmet"). Empty for
// none; an unknown name returns an error string through `error`.
QString voiceEffectFilter(const QString &name, QString *error = nullptr);
QStringList voiceEffects();
QString synthesize(const QJsonObject &settings, const QString &text, const QString &file,
                   const QtMesh::Execution &execution, const QtMesh::Providers &providers);
}
