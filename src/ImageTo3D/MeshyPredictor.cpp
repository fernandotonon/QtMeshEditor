#include "MeshyPredictor.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QTimer>
#include <QUrl>
#include <QtEndian>

#include <algorithm>
#include <utility>

namespace {

bool usableUrl(const QUrl& url, bool allowLoopback)
{
    return url.isValid() && !url.host().isEmpty() && url.userInfo().isEmpty()
        && (url.scheme() == QStringLiteral("https")
            || (allowLoopback && url.scheme() == QStringLiteral("http")
                && (url.host() == QStringLiteral("localhost")
                    || QHostAddress(url.host()).isLoopback())));
}

}

MeshGenPredictor::Result MeshyPredictor::predict(const QImage& image,
                                                const MeshGenPredictor::Options& opts,
                                                const MeshGenPredictor::ProgressFn& progress)
{
    MeshGenPredictor::Result result;
    const auto fail = [&result](const QString& error) {
        result.error = error;
        return result;
    };
    if (image.isNull())
        return fail(QStringLiteral("Meshy: input image is empty."));

    QString key = opts.meshyApiKey.trimmed();
    if (key.isEmpty()) key = qEnvironmentVariable("MESHY_API_KEY").trimmed();
    if (key.isEmpty()) key = QSettings().value(QStringLiteral("ai/meshyApiKey")).toString().trimmed();
    const QByteArray auth = key.toUtf8();
    if (auth.isEmpty())
        return fail(QStringLiteral("Meshy: set MESHY_API_KEY or ai/meshyApiKey to use this backend."));
    if (auth.contains('\r') || auth.contains('\n'))
        return fail(QStringLiteral("Meshy: invalid API key."));

    QString base = opts.meshyBaseUrl.trimmed();
    if (base.isEmpty()) base = qEnvironmentVariable("QTMESH_MESHY_API_BASE_URL").trimmed();
    if (base.isEmpty()) base = QStringLiteral("https://api.meshy.ai");
    QUrl api(base, QUrl::StrictMode);
    if (!usableUrl(api, true) || api.hasQuery() || api.hasFragment())
        return fail(QStringLiteral("Meshy: API base URL must use HTTPS (or HTTP on loopback)."));
    while (api.path().endsWith(QLatin1Char('/')))
        api.setPath(api.path().chopped(1));

    if (opts.targetTriangles != 0 && (opts.targetTriangles < 100 || opts.targetTriangles > 300000))
        return fail(QStringLiteral("Meshy: target triangle count must be between 100 and 300000."));
    if (image.width() < 32 || image.height() < 32
        || qint64(image.width()) * image.height() > 178956970)
        return fail(QStringLiteral("Meshy: input must be at least 32 px on each side and at most 178,956,970 pixels."));

    bool cancelled = false;
    const auto checkProgress = [&](int done, int total) {
        if (!cancelled && progress)
            cancelled = !progress(MeshGenPredictor::Stage::Remote, done, total);
        return !cancelled;
    };
    const QString cancelError = QStringLiteral("cancelled");
    const QString timeoutError = QStringLiteral("Meshy: generation timed out.");
    if (!checkProgress(0, 100))
        return fail(cancelError);

    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "PNG"))
        return fail(QStringLiteral("Meshy: could not encode input as PNG."));
    if (png.size() > 20 * 1024 * 1024)
        return fail(QStringLiteral("Meshy: encoded PNG exceeds 20 MB."));

    const bool textured = opts.vertexColor && opts.bakeTexture;
    QJsonObject body{
        {"ai_model", "latest"},
        {"image_url", QString::fromLatin1("data:image/png;base64," + png.toBase64())},
        {"should_texture", textured},
        {"target_formats", QJsonArray{"glb"}},
    };
    if (textured)
        body["texture_model"] = QStringLiteral("meshy-7");
    if (opts.targetTriangles > 0) {
        body["should_remesh"] = true;
        body["target_polycount"] = opts.targetTriangles;
    }

    const QString version = QCoreApplication::applicationVersion();
    QByteArray userAgent = "QtMeshEditor";
    if (!version.isEmpty()) userAgent += "/" + version.toUtf8();
#ifdef QTMESHEDITOR_VERSION
    else userAgent += "/" QTMESHEDITOR_VERSION;
#endif
    QNetworkAccessManager network;
    QElapsedTimer clock;
    clock.start();
    const auto remaining = [&] { return std::max<qint64>(0, opts.meshyTimeoutMs - clock.elapsed()); };
    QTimer cancelCheck;
    cancelCheck.setInterval(100);
    const auto request = [&](const QUrl& url, bool authenticated, const QByteArray& payload,
                             const QString& operation, QByteArray& response, int& retryMs, bool* rateLimited = nullptr) -> QString {
        if (!checkProgress(0, 0)) return cancelError;
        if (!remaining()) return timeoutError;
        QNetworkRequest req(url);
        req.setRawHeader("User-Agent", userAgent);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, authenticated
            ? QNetworkRequest::ManualRedirectPolicy : QNetworkRequest::NoLessSafeRedirectPolicy);
        if (authenticated)
            req.setRawHeader("Authorization", "Bearer " + auth);
        if (!payload.isEmpty())
            req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));

        QNetworkReply* reply = payload.isEmpty() ? network.get(req) : network.post(req, payload);
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QTimer deadline;
        deadline.setSingleShot(true);
        QObject::connect(&deadline, &QTimer::timeout, reply, &QNetworkReply::abort);
        const auto connection = QObject::connect(&cancelCheck, &QTimer::timeout, reply, [&] {
            if (!checkProgress(0, 0)) reply->abort();
        });
        deadline.start(int(remaining()));
        if (progress) cancelCheck.start();
        if (!reply->isFinished()) loop.exec();
        cancelCheck.stop();
        QObject::disconnect(connection);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto networkError = reply->error();
        bool validDelay = false;
        const int retrySeconds = reply->rawHeader("Retry-After").toInt(&validDelay);
        retryMs = validDelay && retrySeconds >= 0
            ? int(std::min<qint64>(qint64(retrySeconds) * 1000, remaining()))
            : std::max(0, opts.meshyPollIntervalMs);
        if (networkError == QNetworkReply::NoError && status >= 200 && status < 300)
            response = reply->readAll();
        reply->deleteLater();
        if (cancelled) return cancelError;
        if (!remaining() || !deadline.isActive()) return timeoutError;
        // Only an idempotent status GET may retry. Never replay a paid POST.
        if (status == 429 && rateLimited) {
            *rateLimited = true;
            if (retryMs <= 0) retryMs = 1000;
            return {};
        }
        if (status && (status < 200 || status >= 300))
            return QStringLiteral("Meshy: %1 returned HTTP %2.").arg(operation).arg(status);
        if (networkError != QNetworkReply::NoError || !status)
            return QStringLiteral("Meshy: network error while %1 (%2).").arg(operation).arg(int(networkError));
        return {};
    };

    const auto endpoint = [&api](const QString& path) {
        QUrl url = api;
        url.setPath(api.path() + path);
        return url;
    };
    int retryMs = 0;
    QByteArray response;
    QString error = request(endpoint(QStringLiteral("/openapi/v2/image-to-3d")), true,
                            QJsonDocument(body).toJson(QJsonDocument::Compact),
                            QStringLiteral("creating the task"), response, retryMs);
    if (!error.isEmpty()) return fail(error);
    auto task = QJsonDocument::fromJson(response).object();
    const QString id = task.value("id").toString();
    if (id.isEmpty() || id == QStringLiteral(".") || id == QStringLiteral("..")
        || id.contains(QLatin1Char('/')) || id.contains(QLatin1Char('\\')))
        return fail(QStringLiteral("Meshy: create response did not contain a valid task ID."));
    result.meshyTaskId = id;
    if (opts.meshyTaskCreated) opts.meshyTaskCreated(id);
    const QUrl taskUrl = endpoint(QStringLiteral("/openapi/v2/tasks/") + id);
    for (;;) {
        const QString status = task.value("status").toString();
        if (status == QStringLiteral("SUCCEEDED"))
            break;
        if (status == QStringLiteral("FAILED"))
            return fail(QStringLiteral("Meshy: task failed (FAILED)."));
        if (status == QStringLiteral("CANCELED"))
            return fail(QStringLiteral("Meshy: task was canceled (CANCELED)."));
        if (status != QStringLiteral("PENDING") && status != QStringLiteral("IN_PROGRESS"))
            return fail(QStringLiteral("Meshy: task response did not contain a recognized status."));
        if (!checkProgress(std::clamp(task.value("progress").toInt(), 0, 100), 100))
            return fail(cancelError);
        bool rateLimited;
        do {
            if (!remaining()) return fail(timeoutError);
            if (retryMs > 0) {
                QEventLoop loop;
                QTimer::singleShot(int(std::min<qint64>(retryMs, remaining())), Qt::PreciseTimer, &loop, &QEventLoop::quit);
                const auto connection = QObject::connect(&cancelCheck, &QTimer::timeout, &loop, [&] {
                    if (!checkProgress(0, 0)) loop.quit();
                });
                if (progress) cancelCheck.start();
                loop.exec();
                cancelCheck.stop();
                QObject::disconnect(connection);
            }
            rateLimited = false;
            error = request(taskUrl, true, {}, QStringLiteral("polling the task"), response, retryMs, &rateLimited);
            if (!error.isEmpty()) return fail(error);
        } while (rateLimited);
        task = QJsonDocument::fromJson(response).object();
    }

    const QUrl glb(task.value("output").toObject().value("model_urls").toObject()
                       .value("glb").toString(), QUrl::StrictMode);
    if (!usableUrl(glb, api.scheme() == QStringLiteral("http")))
        return fail(QStringLiteral("Meshy: successful task did not return a valid GLB URL."));
    error = request(glb, false, {}, QStringLiteral("downloading the GLB"), response, retryMs);
    if (!error.isEmpty()) return fail(error);
    if (response.size() < 12 || !response.startsWith("glTF")
        || qFromLittleEndian<quint32>(response.constData() + 4) != 2
        || qFromLittleEndian<quint32>(response.constData() + 8) != quint64(response.size()))
        return fail(QStringLiteral("Meshy: downloaded file is not a valid GLB."));
    if (!checkProgress(100, 100))
        return fail(cancelError);
    result.glbData = std::move(response);
    result.ok = true;
    return result;
}
