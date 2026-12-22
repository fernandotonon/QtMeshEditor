#ifndef MESHY_PREDICTOR_H
#define MESHY_PREDICTOR_H

#include "MeshGenPredictor.h"

namespace MeshyPredictor {
MeshGenPredictor::Result predict(const QImage& image,
                                 const MeshGenPredictor::Options& opts,
                                 const MeshGenPredictor::ProgressFn& progress = {});
}

#endif
