#pragma once
#include "../Core/Platform.h"

namespace Studio {
struct Weight {
    QString flag;
    QString filename;
    qint64 bytes = 0;
    QString url;
    QString sha256;
};

struct VideoModel {
    QString id, title, license;
    QList<Weight> weights;
    QString directory() const;
    QStringList missing() const;
};

const QList<VideoModel> &videoModels();
QString videoRuntime(const QString &renderer);
QJsonObject videoParameters(const VideoModel &model, const QJsonObject &options);
QStringList videoArguments(const VideoModel &model, const QJsonObject &options, const QString &output);
void registerVideoModels(QtMesh::Providers &providers, const QString &renderer,
                         const QtMesh::Operation &normalize);
}
