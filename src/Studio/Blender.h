#pragma once
#include "../Core/Platform.h"

namespace Studio {
QString blenderExecutable();
QStringList gltfClips(const QString &path);
void registerBlender(QtMesh::Providers &providers, const QtMesh::Operation &normalize);
}
