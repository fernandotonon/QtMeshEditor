#pragma once

#include <QString>

namespace MeshySettings {
QString environmentKey();
bool saved();
bool legacy();
bool configured();
bool save(const QString& key);
bool migrate();
// Only read the OS secret when a request needs it. Keychain can prompt.
QString key();
}
