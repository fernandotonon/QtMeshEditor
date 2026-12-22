#include "MeshySettings.h"

#include <QSettings>

#if defined(QTMESH_UNIT_TESTS)
// Unit tests must never touch the user's real credential store.
#elif defined(Q_OS_MACOS)
#include <Security/Security.h>
#elif defined(Q_OS_WIN)
#include <qt_windows.h>
#include <wincred.h>
#elif defined(Q_OS_LINUX)
#include <QProcess>
#endif

namespace {
const QString marker = QStringLiteral("ai/meshyKeyStored");
const QString pending = QStringLiteral("ai/meshyKeyPending");
const QString legacyKey = QStringLiteral("ai/meshyApiKey");
enum class Action { Save, Read, Remove };

bool credential(Action action, QByteArray& bytes)
{
#if defined(QTMESH_UNIT_TESTS)
    static QByteArray secret;
    if (action == Action::Read) bytes = secret;
    else secret = action == Action::Remove ? QByteArray{} : bytes;
    return true;
#elif defined(Q_OS_MACOS)
    auto query = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                            &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query, kSecAttrService, CFSTR("QtMeshEditor"));
    CFDictionarySetValue(query, kSecAttrAccount, CFSTR("Meshy"));
    OSStatus status;
    if (action == Action::Read) {
        CFDictionarySetValue(query, kSecReturnData, kCFBooleanTrue);
        CFDictionarySetValue(query, kSecMatchLimit, kSecMatchLimitOne);
        CFTypeRef result = nullptr;
        status = SecItemCopyMatching(query, &result);
        if (result) {
            auto data = static_cast<CFDataRef>(result);
            bytes = QByteArray(reinterpret_cast<const char*>(CFDataGetBytePtr(data)), CFDataGetLength(data));
            CFRelease(result);
        }
    } else if (action == Action::Remove) {
        status = SecItemDelete(query);
        if (status == errSecItemNotFound) status = errSecSuccess;
    } else {
        auto data = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(bytes.constData()), bytes.size());
        auto update = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                &kCFTypeDictionaryValueCallBacks);
        CFDictionarySetValue(update, kSecValueData, data);
        status = SecItemUpdate(query, update);
        if (status == errSecItemNotFound) {
            CFDictionarySetValue(query, kSecValueData, data);
            status = SecItemAdd(query, nullptr);
        }
        CFRelease(update);
        CFRelease(data);
    }
    CFRelease(query);
    return status == errSecSuccess;
#elif defined(Q_OS_WIN)
    wchar_t target[] = L"QtMeshEditor/Meshy";
    if (action == Action::Remove)
        return CredDeleteW(target, CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
    if (action == Action::Read) {
        PCREDENTIALW item = nullptr;
        if (!CredReadW(target, CRED_TYPE_GENERIC, 0, &item)) return false;
        bytes = QByteArray(reinterpret_cast<const char*>(item->CredentialBlob), item->CredentialBlobSize);
        CredFree(item);
        return true;
    }
    CREDENTIALW item{};
    item.Type = CRED_TYPE_GENERIC;
    item.TargetName = target;
    item.CredentialBlobSize = static_cast<DWORD>(bytes.size());
    item.CredentialBlob = reinterpret_cast<LPBYTE>(bytes.data());
    item.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteW(&item, 0) != FALSE;
#elif defined(Q_OS_LINUX)
    // Use a fixed system path and stdin so secrets never appear in arguments.
    QStringList args;
    if (action == Action::Save) args << "store" << "--label=QtMesh Editor Meshy";
    else args << (action == Action::Read ? "lookup" : "clear");
    args << "application" << "QtMeshEditor" << "provider" << "Meshy";
    QProcess tool;
    tool.start("/usr/bin/secret-tool", args);
    if (!tool.waitForStarted()) return false;
    if (action == Action::Save) tool.write(bytes);
    tool.closeWriteChannel();
    if (!tool.waitForFinished() || tool.exitStatus() != QProcess::NormalExit) return false;
    if (action == Action::Remove && tool.exitCode() == 1 && tool.readAllStandardError().isEmpty()) {
        // secret-tool also exits 1 for an already deleted item. Require a
        // clean lookup miss before dropping our saved-key marker.
        args[0] = "lookup";
        tool.start("/usr/bin/secret-tool", args);
        tool.closeWriteChannel();
        return tool.waitForFinished() && tool.exitStatus() == QProcess::NormalExit
            && tool.exitCode() == 1 && tool.readAllStandardError().isEmpty()
            && tool.readAllStandardOutput().isEmpty();
    }
    if (tool.exitCode() != 0) return false;
    if (action == Action::Read) bytes = tool.readAllStandardOutput().trimmed();
    return true;
#else
    return false;
#endif
}
}

namespace MeshySettings {
QString environmentKey() { return qEnvironmentVariable("MESHY_API_KEY").trimmed(); }
bool legacy() { return QSettings().contains(legacyKey); }
bool saved() { return QSettings().value(marker).toBool() || legacy() || QSettings().contains(pending); }
bool configured() { return !environmentKey().isEmpty() || QSettings().value(marker).toBool() || legacy(); }

bool save(const QString& key)
{
    QSettings settings;
    QByteArray bytes = key.trimmed().toUtf8();
    if (key.isEmpty()) {
        if ((settings.value(marker).toBool() || settings.contains(pending))
            && !credential(Action::Remove, bytes)) return false;
        settings.remove(marker);
    } else {
        if (!environmentKey().isEmpty() || bytes.isEmpty() || key.contains('\r') || key.contains('\n'))
            return false;
        // Keep removal available even after a crash between the vault and settings writes.
        settings.setValue(pending, true);
        settings.sync();
        if (settings.status() != QSettings::NoError) return false;
        if (!credential(Action::Save, bytes)) {
            settings.remove(pending);
            return false;
        }
        settings.setValue(marker, true);
    }
    settings.remove(pending);
    settings.remove(legacyKey);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

bool migrate()
{
    const auto old = QSettings().value(legacyKey).toString();
    return !old.isEmpty() && save(old);
}

QString key()
{
    const auto env = environmentKey();
    if (!env.isEmpty()) return env;
    if (!QSettings().value(marker).toBool())
        return QSettings().value(legacyKey).toString().trimmed();
    QByteArray bytes;
    return credential(Action::Read, bytes) ? QString::fromUtf8(bytes) : QString{};
}
}
