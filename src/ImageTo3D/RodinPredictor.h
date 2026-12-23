#pragma once

#include "MeshGenPredictor.h"

#include <QList>
#include <QPair>

class QNetworkAccessManager;
class QJsonObject;

namespace RodinPredictor {
// Resolve once, after selecting Rodin. Use this same snapshot for consent and every API call.
QByteArray resolveKey();
bool isSubmission(const QString& tool, const QJsonObject& args);
bool isTrial(const QByteArray& key);
QString modeNotice(bool personal);

// Form fields of POST /rodin for the (already resolved, see CloudProvider::resolve) provider options.
// Pure, so the request can be unit-tested without a network.
QList<QPair<QByteArray, QByteArray>> requestFields(const MeshGenPredictor::Options& opts, const QVariantMap& resolved);

// Check the destination before submitting a task. QSaveFile still handles write errors.
QString validateOutput(const QString& path);

// Validate the self-contained mesh before replacing a file or reporting Agent success.
bool validGlb(const QByteArray& glb);

// Fetch an already generated file. No image, creation request or status token.
MeshGenPredictor::Result download(const QString& taskId, const QByteArray& key,
                                  QNetworkAccessManager* transport = nullptr);

// Tests supply an in-memory transport and a shorter clock. No endpoint override.
MeshGenPredictor::Result predict(const QImage& image, const MeshGenPredictor::Options& opts,
                                 const MeshGenPredictor::ProgressFn& progress = {},
                                 QNetworkAccessManager* transport = nullptr,
                                 int pollMs = 5000, int timeoutMs = 20 * 60 * 1000);
}
