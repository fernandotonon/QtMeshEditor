#pragma once
// Scene-level authoring helpers for .qmscene documents, expanded into ordinary
// per-object keys before validation and rendering. Nothing here is specific to
// a production: groups name sets of objects, tracks apply the same keys to many
// targets (optionally staggered), and presets generate common cinematic
// patterns (power failure, flicker, sequential activation, emergency lights).
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace QtMesh {
// Returns the scene with "groups", "tracks" and "presets" folded into the
// objects' materialKeys / visibility / speedKeys and the scene's lightTracks.
// The input is left untouched; unknown targets or preset types are errors.
QString expandScene(const QJsonObject &scene, QJsonObject &out);
QStringList presetTypes();

// Linear interpolation of a keyed numeric array field ("color", "emission"),
// holding the end values; keys with "step": true switch instead of blending.
bool sampleKeyedVector(const QJsonArray &keys, const char *field, double frame, double out[3]);
double sampleKeyedScalar(const QJsonArray &keys, const char *field, double frame, double fallback);
bool sampleVisibility(const QJsonArray &keys, double frame, bool fallback);
// Clip time after integrating a piecewise-linear playback speed from frame 0.
double integratedSpeed(const QJsonArray &keys, double baseSpeed, double frame, int rate);
}
