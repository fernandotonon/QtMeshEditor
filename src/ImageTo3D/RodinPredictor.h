#pragma once

#include "MeshGenPredictor.h"

class QNetworkAccessManager;

namespace RodinPredictor {
// Resolve once, after selecting Rodin. Use this same snapshot for consent and every API call.
QByteArray resolveKey();
bool isTrial(const QByteArray& key);
QString modeNotice(bool personal);

// Check the destination before submitting a task. QSaveFile still handles write errors.
QString validateOutput(const QString& path);

// Tests supply an in-memory transport and a shorter clock. No endpoint override.
MeshGenPredictor::Result predict(const QImage& image, const MeshGenPredictor::Options& opts,
                                 const MeshGenPredictor::ProgressFn& progress = {},
                                 QNetworkAccessManager* transport = nullptr,
                                 int pollMs = 5000, int timeoutMs = 20 * 60 * 1000);
}
