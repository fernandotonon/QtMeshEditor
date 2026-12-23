#include "QtMeshId.h"

#include "AppSettingsKeys.h"
#include "EditorDialogs.h"
#include <QAction>
#include <QRegularExpression>
#include "CloudCredentialStore.h"
#include "QtMeshCloudClient.h"
#include "SentryReporter.h"

#include <QGuiApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QSettings>
#include <QTimer>

QtMeshId* QtMeshId::instance()
{
    static QtMeshId* self = new QtMeshId(qApp);
    return self;
}

QtMeshId::QtMeshId(QObject* parent)
    : QObject(parent)
{
    m_expiryTimer = new QTimer(this);
    m_expiryTimer->setSingleShot(true);
    connect(m_expiryTimer, &QTimer::timeout, this, &QtMeshId::refresh);
    m_lastSnapshot = stateId(state()) + QLatin1Char('|') + displayName();
    scheduleExpiryCheck();
}

void QtMeshId::scheduleExpiryCheck()
{
    m_expiryTimer->stop();
    const CloudSession session = CloudCredentialStore::loadSession();
    if (!session.hasToken() || session.expiresAt <= 0)
        return;
    const qint64 remaining = session.expiresAt - QDateTime::currentMSecsSinceEpoch();
    if (remaining <= 0)
        return;  // already expired: state() reports it
    // QTimer takes an int: a far-off expiry re-arms itself from refresh().
    constexpr qint64 kMaxInterval = 24LL * 60 * 60 * 1000;  // one day
    m_expiryTimer->start(int(qMin(remaining + 1000, kMaxInterval)));
}

bool QtMeshId::isExpired(qint64 expiresAtMs, qint64 nowMs)
{
    return expiresAtMs > 0 && expiresAtMs <= nowMs;
}

QtMeshId::State QtMeshId::state() const
{
    if (m_connecting)
        return State::Connecting;
    const CloudSession session = CloudCredentialStore::loadSession();
    if (!session.hasToken())
        return State::SignedOut;
    if (isExpired(session.expiresAt, QDateTime::currentMSecsSinceEpoch()))
        return State::Expired;
    return State::SignedIn;
}

QString QtMeshId::stateId(State state)
{
    switch (state) {
    case State::Connecting: return QStringLiteral("connecting");
    case State::SignedIn:   return QStringLiteral("signedIn");
    case State::Expired:    return QStringLiteral("expired");
    case State::SignedOut:  break;
    }
    return QStringLiteral("signedOut");
}

QString QtMeshId::displayName() const
{
    if (!CloudCredentialStore::hasSession())
        return QString();
    QSettings settings;
    QString display = settings.value(AppSettingsKeys::cloudUserName()).toString().trimmed();
    if (display.isEmpty())
        display = settings.value(AppSettingsKeys::cloudUserSlug()).toString().trimmed();
    if (display.isEmpty())
        display = CloudCredentialStore::loadSession().email.trimmed();
    return display;
}

QString QtMeshId::initialsFromDisplayName(const QString& displayName)
{
    const QString trimmed = displayName.trimmed();
    if (trimmed.isEmpty())
        return QString();

    const QStringList parts =
        trimmed.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return QString();

    auto firstChar = [](const QString& word) {
        for (const QChar ch : word) {
            if (ch.isLetter())
                return ch.toUpper();
        }
        return QChar();
    };

    if (parts.size() == 1) {
        const QChar a = firstChar(parts.front());
        return a.isNull() ? QString() : QString(a);
    }

    const QChar first = firstChar(parts.front());
    const QChar last = firstChar(parts.back());
    if (first.isNull() && last.isNull())
        return QString();
    if (first.isNull())
        return QString(last);
    if (last.isNull())
        return QString(first);
    return QString(first) + last;
}

QString QtMeshId::initials() const
{
    return initialsFromDisplayName(displayName());
}

QUrl QtMeshId::manageAccountUrl()
{
    return QUrl(QStringLiteral("https://qtmesh.dev/#/settings"));
}

bool QtMeshId::openManageAccount(const QString& surface)
{
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
        QStringLiteral("QtMesh ID: manage account (%1)").arg(surface));
    return QDesktopServices::openUrl(manageAccountUrl());
}

void QtMeshId::refresh()
{
    scheduleExpiryCheck();
    const QString snapshot = stateId(state()) + QLatin1Char('|') + displayName();
    if (snapshot == m_lastSnapshot)
        return;
    m_lastSnapshot = snapshot;
    emit sessionChanged();
}

void QtMeshId::setConnecting(bool connecting)
{
    m_connecting = connecting;
    refresh();
}

bool QtMeshId::signIn(QObject* /*parent*/)
{
    if (m_connecting)
        return false;

    SentryReporter::addBreadcrumb(QStringLiteral("cloud.auth"),
                                  QStringLiteral("QtMesh ID sign-in started"));
    setConnecting(true);

    const auto code = QtMeshCloudClient::requestDeviceCode();
    if (!code.ok) {
        setConnecting(false);
        EditorDialogs::notify(nullptr, tr("Sign in with QtMesh ID"),
                             tr("Could not start sign in.\n\n%1").arg(code.errorString));
        return false;
    }

    QAction copyButton, openButton;
    std::unique_ptr<QQuickWindow> dialog(EditorDialogs::window(nullptr, "EditorSignIn", {
        {"userCode", code.userCode},
        {"copyAction", QVariant::fromValue(&copyButton)},
        {"openAction", QVariant::fromValue(&openButton)}
    }));
    if (!dialog) {
        setConnecting(false);
        return false;
    }
    auto& prompt = *dialog;
    QTimer pollTimer(&prompt);
    bool signedIn = false;
    // pollDeviceToken() waits in a nested event loop, so Cancel (or Esc) can
    // close the prompt, and the poll timer can fire again, while a request is
    // still out. A late token must not be saved after the user cancelled.
    bool cancelled = false;
    bool pollInFlight = false;
    connect(&prompt, &QWindow::visibleChanged, &prompt, [&](bool visible) {
        if (!visible) {
            cancelled = true;
            pollTimer.stop();
        }
    });
    int intervalMs = qMax(1, code.intervalSeconds) * 1000;
    const int maxAttempts = qMax(1, code.expiresInSeconds / qMax(1, code.intervalSeconds) + 2);
    int attempts = 0;

    const auto applyToken = [&](const QtMeshCloudClient::DeviceTokenResult& token) -> bool {
        CloudSession session;
        session.token = token.token;
        session.expiresAt = token.expiresAt;
        session.email = token.user.value(QStringLiteral("email")).toString();
        if (!CloudCredentialStore::saveSession(session)) {
            EditorDialogs::notify(nullptr, tr("Sign in with QtMesh ID"),
                                 tr("Signed in, but the session could not be saved securely."));
            return false;
        }
        QSettings settings;
        settings.setValue(AppSettingsKeys::cloudUserName(),
                          token.user.value(QStringLiteral("name")).toString());
        settings.setValue(AppSettingsKeys::cloudUserSlug(),
                          token.user.value(QStringLiteral("slug")).toString());
        // NB: do NOT remove the cloudToken / cloudTokenExpiresAt / cloudUserEmail
        // keys here. CloudCredentialStore persists the session in exactly those
        // QSettings keys, so removing them would log the user out next launch.
        settings.sync();
        return true;
    };

    const auto failSignIn = [&](const QString& message) {
        pollTimer.stop();
        if (!prompt.isVisible())
            return;
        EditorDialogs::notify(nullptr, tr("Sign in with QtMesh ID"), message);
        prompt.close();
    };

    const auto pollOnce = [&]() {
        // In-flight guard first: a tick during a pending request must neither
        // start a second one nor expire the sign-in under it.
        if (pollInFlight || cancelled)
            return;
        if (attempts >= maxAttempts) {
            failSignIn(tr("The sign-in request expired. Start sign in again."));
            return;
        }
        ++attempts;

        pollInFlight = true;
        const auto token = QtMeshCloudClient::pollDeviceToken(code.deviceCode);
        pollInFlight = false;
        if (cancelled || !prompt.isVisible())
            return;
        if (token.ok) {
            pollTimer.stop();
            if (applyToken(token)) {
                signedIn = true;
                prompt.setProperty("choice", 0);
                prompt.close();
            } else {
                prompt.close();
            }
            return;
        }

        if (token.errorCode == QStringLiteral("authorization_pending")) {
            prompt.setProperty("statusText", tr("Waiting for approval…"));
            return;
        }
        if (token.errorCode == QStringLiteral("slow_down")) {
            intervalMs = qMax(intervalMs + 2000, qMax(1, token.intervalSeconds) * 1000);
            pollTimer.setInterval(intervalMs);
            prompt.setProperty("statusText", tr("Waiting for approval…"));
            return;
        }
        if (token.errorCode == QStringLiteral("access_denied")) {
            failSignIn(tr("Sign in was denied in the browser."));
            return;
        }
        if (token.errorCode == QStringLiteral("expired_token")) {
            failSignIn(tr("The sign-in code expired. Start sign in again."));
            return;
        }
        failSignIn(tr("Sign in failed.\n\n%1").arg(token.errorString));
    };

    connect(&copyButton, &QAction::triggered, &prompt, [userCode = code.userCode]() {
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                      QStringLiteral("QtMesh ID sign-in: Copy Code"));
        if (QGuiApplication::clipboard())
            QGuiApplication::clipboard()->setText(userCode);
    });
    connect(&openButton, &QAction::triggered, &prompt,
            [&prompt, verificationUri = code.verificationUriComplete]() {
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                      QStringLiteral("QtMesh ID sign-in: Open Browser"));
        if (!QDesktopServices::openUrl(QUrl(verificationUri))) {
            SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                          QStringLiteral("QtMesh ID sign-in: Open Browser failed"));
            EditorDialogs::notify(nullptr, tr("QtMesh ID"),
                                 tr("Could not open qtmesh.dev in your browser."));
            return;
        }
        prompt.setProperty("statusText", tr("Complete sign-in in your browser…"));
    });
    connect(&pollTimer, &QTimer::timeout, &prompt, pollOnce);

    pollTimer.start(intervalMs);
    QTimer::singleShot(0, &prompt, pollOnce);
    EditorDialogs::exec(&prompt);
    pollTimer.stop();

    setConnecting(false);
    SentryReporter::addBreadcrumb(QStringLiteral("cloud.auth"),
        signedIn ? QStringLiteral("QtMesh ID sign-in completed")
                 : QStringLiteral("QtMesh ID sign-in not completed"));
    return signedIn;
}

void QtMeshId::signOut()
{
    const QString token = CloudCredentialStore::loadSession().token;
    if (!token.isEmpty())
        QtMeshCloudClient::logout(token, /*timeoutMs=*/10000);

    CloudCredentialStore::clearSession();

    QSettings settings;
    settings.remove(AppSettingsKeys::cloudToken());
    settings.remove(AppSettingsKeys::cloudTokenExpiresAt());
    settings.remove(AppSettingsKeys::cloudUserName());
    settings.remove(AppSettingsKeys::cloudUserEmail());
    settings.remove(AppSettingsKeys::cloudUserSlug());
    settings.sync();
    SentryReporter::addBreadcrumb(QStringLiteral("cloud.auth"),
                                  QStringLiteral("QtMesh ID signed out"));
    refresh();
}
