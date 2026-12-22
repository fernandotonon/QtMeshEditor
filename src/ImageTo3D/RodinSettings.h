#pragma once

#include <QByteArray>
#include <QString>

namespace RodinSettings {
bool environment();
bool saved();
// Mode for the confirmation prompt. Does not open the credential store.
bool personal();
bool save(const QString& key);
// Editor and CLI only. MCP never reads the desktop credential store.
QByteArray desktopKey();
}
