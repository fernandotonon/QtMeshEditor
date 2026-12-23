#include "MeshySettings.h"
#include "RodinSettings.h"
#include "RodinPredictor.h"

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
enum class Provider { Meshy, Rodin };
struct Store {
    Provider provider;
    QString marker;
    QString pending;

    bool saved() const
    {
        QSettings settings;
        return settings.value(marker).toBool() || settings.contains(pending);
    }
    bool save(const QString& key) const;
    QByteArray read() const;
};
const Store meshy{Provider::Meshy, QStringLiteral("ai/meshyKeyStored"), QStringLiteral("ai/meshyKeyPending")};
const Store rodin{Provider::Rodin, QStringLiteral("ai/rodinKeyStored"), QStringLiteral("ai/rodinKeyPending")};
const QString legacyKey = QStringLiteral("ai/meshyApiKey");
enum class Action { Save, Read, Remove };

bool credential(Provider provider, Action action, QByteArray& bytes)
{
    const bool isRodin = provider == Provider::Rodin;
#if defined(QTMESH_UNIT_TESTS)
    static QByteArray meshySecret, rodinSecret;
    auto& secret = isRodin ? rodinSecret : meshySecret;
    if (action == Action::Save && QSettings().value("test/failVaultSave").toBool()) return false;
    if (action == Action::Read) bytes = secret;
    else secret = action == Action::Remove ? QByteArray{} : bytes;
    return true;
#elif defined(Q_OS_MACOS)
    auto query = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                            &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query, kSecAttrService, CFSTR("QtMeshEditor"));
    CFDictionarySetValue(query, kSecAttrAccount, isRodin ? CFSTR("Rodin") : CFSTR("Meshy"));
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
    wchar_t meshyTarget[] = L"QtMeshEditor/Meshy";
    wchar_t rodinTarget[] = L"QtMeshEditor/Rodin";
    auto* target = isRodin ? rodinTarget : meshyTarget;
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
    const QString name = isRodin ? QStringLiteral("Rodin") : QStringLiteral("Meshy");
    if (action == Action::Save) args << "store" << ("--label=QtMesh Editor " + name);
    else args << (action == Action::Read ? "lookup" : "clear");
    args << "application" << "QtMeshEditor" << "provider" << name;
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

QByteArray Store::read() const
{
    QByteArray bytes;
    return credential(provider, Action::Read, bytes) ? bytes : QByteArray();
}

bool Store::save(const QString& key) const
{
    QSettings settings;
    QByteArray bytes = key.trimmed().toUtf8();
    if (key.isEmpty()) {
        if ((settings.value(marker).toBool() || settings.contains(pending))
            && !credential(provider, Action::Remove, bytes)) return false;
        settings.remove(marker);
    } else {
        if (bytes.isEmpty() || key.contains('\r') || key.contains('\n'))
            return false;
        // Keep removal available even after a crash between the vault and settings writes.
        const bool alreadyPending = settings.contains(pending);
        settings.setValue(pending, true);
        settings.sync();
        if (settings.status() != QSettings::NoError) return false;
        if (!credential(provider, Action::Save, bytes)) {
            if (!alreadyPending) settings.remove(pending);
            return false;
        }
        settings.setValue(marker, true);
    }
    settings.remove(pending);
    if (provider == Provider::Meshy) settings.remove(legacyKey);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

}

namespace MeshySettings {
QString environmentKey() { return qEnvironmentVariable("MESHY_API_KEY").trimmed(); }
bool legacy() { return QSettings().contains(legacyKey); }
bool saved() { return meshy.saved() || legacy(); }
bool configured() { return !environmentKey().isEmpty() || QSettings().value(meshy.marker).toBool() || legacy(); }

bool save(const QString& key)
{
    return (key.isEmpty() || environmentKey().isEmpty()) && meshy.save(key);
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
    if (!QSettings().value(meshy.marker).toBool())
        return QSettings().value(legacyKey).toString().trimmed();
    return QString::fromUtf8(meshy.read());
}
}

namespace RodinSettings {
bool environment() { return !qgetenv("RODIN_API_KEY").trimmed().isEmpty(); }
bool saved() { return rodin.saved(); }

bool personal()
{
    return environment() ? !RodinPredictor::isTrial(RodinPredictor::resolveKey()) : saved();
}

bool save(const QString& key)
{
    if (!key.isEmpty() && (environment() || RodinPredictor::isTrial(key.trimmed().toUtf8())))
        return false;
    return rodin.save(key);
}

QByteArray desktopKey()
{
    if (environment() || !saved()) return RodinPredictor::resolveKey();
    // A locked, missing or unreadable saved key must not silently become a trial.
    return rodin.read().trimmed();
}
}
