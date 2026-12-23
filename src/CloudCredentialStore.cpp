#include "CloudCredentialStore.h"
#include "AppSettingsKeys.h"

#include <QSettings>

#include <optional>

// Session secrets are stored in QSettings (the same per-user backing store used
// for every other app preference). An earlier implementation kept the bearer
// token in the OS secret store (macOS Keychain / Windows Credential Manager /
// libsecret); on macOS every Keychain read raised a confirmation dialog, and
// the account control reads the session several times at startup — so the user
// was prompted repeatedly on every launch. QSettings does not prompt. The token
// is a short-lived cloud session bearer, not a high-value credential, so the
// platform-preference store is an acceptable home for it. (The one-time
// migration from that old store was removed: the QSettings backend has shipped
// for long enough that no install still depends on it.)

namespace {

// In-process cache so the account control's 3-4 startup reads collapse into a
// single backing-store read. Invalidated on save/clear so it never goes stale.
std::optional<CloudSession> g_sessionCache;
bool g_cacheValid = false;

void invalidateCache()
{
    g_sessionCache.reset();
    g_cacheValid = false;
}

CloudSession readFromSettings()
{
    QSettings settings;
    CloudSession session;
    session.token = settings.value(AppSettingsKeys::cloudToken()).toString();
    // No token → no session. Don't hydrate email/expiry from stray keys, or
    // loadSession() would return a partial session and surface stale identity
    // data in UI fallbacks that read loadSession().email.
    if (session.token.isEmpty())
        return {};
    session.expiresAt = settings.value(AppSettingsKeys::cloudTokenExpiresAt()).toLongLong();
    session.email = settings.value(AppSettingsKeys::cloudUserEmail()).toString();
    return session;
}

// Returns false if QSettings reported a write/sync error so callers can tell
// the user the login wasn't persisted instead of silently dropping it.
bool writeToSettings(const CloudSession& session)
{
    QSettings settings;
    settings.setValue(AppSettingsKeys::cloudToken(), session.token);
    settings.setValue(AppSettingsKeys::cloudTokenExpiresAt(), session.expiresAt);
    if (session.email.isEmpty())
        settings.remove(AppSettingsKeys::cloudUserEmail());
    else
        settings.setValue(AppSettingsKeys::cloudUserEmail(), session.email);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

void eraseFromSettings()
{
    QSettings settings;
    settings.remove(AppSettingsKeys::cloudToken());
    settings.remove(AppSettingsKeys::cloudTokenExpiresAt());
    settings.remove(AppSettingsKeys::cloudUserEmail());
    settings.sync();
}

} // namespace

bool CloudCredentialStore::saveSession(const CloudSession& session)
{
    if (!session.hasToken())
        return false;
    if (!writeToSettings(session)) {
        // The write didn't persist (permissions / disk). Don't claim success or
        // prime the cache, so the caller can surface the failure.
        invalidateCache();
        return false;
    }
    g_sessionCache = session;
    g_cacheValid = true;
    return true;
}

CloudSession CloudCredentialStore::loadSession()
{
    if (g_cacheValid)
        return g_sessionCache.value_or(CloudSession());

    CloudSession session = readFromSettings();
    g_sessionCache = session;
    g_cacheValid = true;
    return session;
}

void CloudCredentialStore::clearSession()
{
    eraseFromSettings();
    g_sessionCache = CloudSession();
    g_cacheValid = true;
}

bool CloudCredentialStore::hasSession()
{
    return loadSession().hasToken();
}

void CloudCredentialStore::resetCacheForTesting()
{
    invalidateCache();
}

void CloudCredentialStore::setLastUploadAt(const qint64 epochMs)
{
    QSettings settings;
    settings.setValue(AppSettingsKeys::cloudLastUploadAt(), epochMs);
    settings.sync();
}

qint64 CloudCredentialStore::lastUploadAt()
{
    QSettings settings;
    return settings.value(AppSettingsKeys::cloudLastUploadAt()).toLongLong();
}
