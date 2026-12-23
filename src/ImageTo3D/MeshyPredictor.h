#ifndef MESHY_PREDICTOR_H
#define MESHY_PREDICTOR_H

#include "MeshGenPredictor.h"

#include <QJsonObject>
#include <QVariantMap>

namespace MeshyPredictor {
// Body of POST /openapi/v2/image-to-3d for the (already resolved, see CloudProvider::resolve) provider options.
// Pure, so the request can be unit-tested without a network. `imageUrl` is the data URI of the input.
QJsonObject requestBody(const MeshGenPredictor::Options& opts, const QVariantMap& resolved, const QString& imageUrl);

MeshGenPredictor::Result predict(const QImage& image,
                                 const MeshGenPredictor::Options& opts,
                                 const MeshGenPredictor::ProgressFn& progress = {});
}

#endif
