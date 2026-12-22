#pragma once

#include <QSettings>

namespace MeshySettings {
inline const QString setting = QStringLiteral("ai/meshyApiKey");

inline QString environmentKey()
{
    return qEnvironmentVariable("MESHY_API_KEY").trimmed();
}

inline QString key()
{
    const QString env = environmentKey();
    return env.isEmpty() ? QSettings().value(setting).toString().trimmed() : env;
}
}
