#include "MeshyPredictor.h"
#include "CloudProvider.h"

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
#include "MeshySettings.h"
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

class MeshyJob {
public:
    MeshyJob(const MeshGenPredictor::Options& options, const MeshGenPredictor::ProgressFn& callback)
        : opts(options), progress(callback) {}
    MeshGenPredictor::Result run(const QImage& image);

private:
    const MeshGenPredictor::Options& opts;
    const MeshGenPredictor::ProgressFn& progress;
    MeshGenPredictor::Result result;
    QNetworkAccessManager network;
    QElapsedTimer clock;
    QTimer cancelCheck;
    QUrl api;
    QByteArray auth, userAgent, response;
    QJsonObject body;
    int retryMs = 0;
    bool cancelled = false;
    const QString cancelError = QStringLiteral("cancelled");
    const QString timeoutError = QStringLiteral("Meshy: generation timed out.");

    MeshGenPredictor::Result fail(const QString& error)
    {
        result.error = error;
        return result;
    }
    bool checkProgress(int done, int total)
    {
        if (!cancelled && progress)
            cancelled = !progress(MeshGenPredictor::Stage::Remote, done, total);
        return !cancelled;
    }
    qint64 remaining() const { return std::max<qint64>(0, opts.meshyTimeoutMs - clock.elapsed()); }
    QString prepare(const QImage& image);
    QString encode(const QImage& image);
    QString request(const QUrl& url, bool authenticated, const QByteArray& payload,
                    const QString& operation, bool* rateLimited = nullptr);
    void waitForPoll();
    QString pollOnce(const QUrl& taskUrl);
    QString poll(const QUrl& taskUrl, QJsonObject& task);
    MeshGenPredictor::Result download(const QJsonObject& task);
};

QString MeshyJob::prepare(const QImage& image)
{
    if (image.isNull())
        return QStringLiteral("Meshy: input image is empty.");

    QString key = opts.meshyApiKey.trimmed();
    if (key.isEmpty()) key = MeshySettings::key();
    auth = key.toUtf8();
    if (auth.isEmpty())
        return QStringLiteral("Meshy: set MESHY_API_KEY or a key in AI Model Settings to use this backend.");
    if (auth.contains('\r') || auth.contains('\n'))
        return QStringLiteral("Meshy: invalid API key.");

    QString base = opts.meshyBaseUrl.trimmed();
    if (base.isEmpty()) base = qEnvironmentVariable("QTMESH_MESHY_API_BASE_URL").trimmed();
    if (base.isEmpty()) base = QStringLiteral("https://api.meshy.ai");
    api = QUrl(base, QUrl::StrictMode);
    if (!usableUrl(api, true) || api.hasQuery() || api.hasFragment())
        return QStringLiteral("Meshy: API base URL must use HTTPS (or HTTP on loopback).");
    while (api.path().endsWith(QLatin1Char('/')))
        api.setPath(api.path().chopped(1));

    if (opts.targetTriangles != 0 && (opts.targetTriangles < 100 || opts.targetTriangles > 300000))
        return QStringLiteral("Meshy: target triangle count must be between 100 and 300000.");
    if (image.width() < 32 || image.height() < 32
        || qint64(image.width()) * image.height() > 178956970)
        return QStringLiteral("Meshy: input must be at least 32 px on each side and at most 178,956,970 pixels.");

    return encode(image);
}

QString MeshyJob::encode(const QImage& image)
{
    if (!checkProgress(0, 100))
        return cancelError;

    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "PNG"))
        return QStringLiteral("Meshy: could not encode input as PNG.");
    if (png.size() > 20 * 1024 * 1024)
        return QStringLiteral("Meshy: encoded PNG exceeds 20 MB.");

    const CloudProvider* provider = CloudProviderRegistry::instance().find(QStringLiteral("meshy"));
    QString optionError;
    const QVariantMap resolved = provider ? provider->resolve(opts.providerOptions, &optionError) : QVariantMap();
    if (!provider) return QStringLiteral("Meshy: provider not registered.");
    if (!optionError.isEmpty()) return optionError;
    // Checked on the EFFECTIVE texture setting (--no-bake-texture / --no-color make the request mesh-only).
    if (resolved.value("ai_model").toString() == QLatin1String("meshy-6-lite") && resolved.value("texture").toBool()
        && opts.vertexColor && opts.bakeTexture && resolved.value("texture_resolution").toString() != QLatin1String("2k"))
        return QStringLiteral("Meshy: Meshy 6 Lite textures are 2K only; pick 2K or another model.");
    body = MeshyPredictor::requestBody(opts, resolved, QString::fromLatin1("data:image/png;base64," + png.toBase64()));

    const QString version = QCoreApplication::applicationVersion();
    userAgent = "QtMeshEditor";
    if (!version.isEmpty()) userAgent += "/" + version.toUtf8();
#ifdef QTMESHEDITOR_VERSION
    else userAgent += "/" QTMESHEDITOR_VERSION;
#endif
    return {};
}

QString MeshyJob::request(const QUrl& url, bool authenticated, const QByteArray& payload,
                          const QString& operation, bool* rateLimited)
{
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
}

void MeshyJob::waitForPoll()
{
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

QString MeshyJob::pollOnce(const QUrl& taskUrl)
{
    bool rateLimited;
    do {
        if (!remaining()) return timeoutError;
        if (retryMs > 0) waitForPoll();
        rateLimited = false;
        const auto error = request(taskUrl, true, {}, QStringLiteral("polling the task"), &rateLimited);
        if (!error.isEmpty()) return error;
    } while (rateLimited);
    return {};
}

QString MeshyJob::poll(const QUrl& taskUrl, QJsonObject& task)
{
    for (;;) {
        const QString status = task.value("status").toString();
        if (status == QStringLiteral("SUCCEEDED"))
            break;
        if (status == QStringLiteral("FAILED"))
            return QStringLiteral("Meshy: task failed (FAILED).");
        if (status == QStringLiteral("CANCELED"))
            return QStringLiteral("Meshy: task was canceled (CANCELED).");
        if (status != QStringLiteral("PENDING") && status != QStringLiteral("IN_PROGRESS"))
            return QStringLiteral("Meshy: task response did not contain a recognized status.");
        if (!checkProgress(std::clamp(task.value("progress").toInt(), 0, 100), 100))
            return cancelError;
        const auto error = pollOnce(taskUrl);
        if (!error.isEmpty()) return error;
        task = QJsonDocument::fromJson(response).object();
    }
    return {};
}

MeshGenPredictor::Result MeshyJob::run(const QImage& image)
{
    const auto preparation = prepare(image);
    if (!preparation.isEmpty()) return fail(preparation);
    clock.start();
    cancelCheck.setInterval(100);
    const auto endpoint = [this](const QString& path) {
        QUrl url = api;
        url.setPath(api.path() + path);
        return url;
    };
    QString error = request(endpoint(QStringLiteral("/openapi/v2/image-to-3d")), true,
                            QJsonDocument(body).toJson(QJsonDocument::Compact),
                            QStringLiteral("creating the task"));
    if (!error.isEmpty()) return fail(error);
    auto task = QJsonDocument::fromJson(response).object();
    const QString id = task.value("id").toString();
    if (id.isEmpty() || id == QStringLiteral(".") || id == QStringLiteral("..")
        || id.contains(QLatin1Char('/')) || id.contains(QLatin1Char('\\')))
        return fail(QStringLiteral("Meshy: create response did not contain a valid task ID."));
    result.meshyTaskId = id;
    if (opts.meshyTaskCreated) opts.meshyTaskCreated(id);
    const QUrl taskUrl = endpoint(QStringLiteral("/openapi/v2/tasks/") + id);
    error = poll(taskUrl, task);
    if (!error.isEmpty()) return fail(error);
    return download(task);
}

MeshGenPredictor::Result MeshyJob::download(const QJsonObject& task)
{
    const QUrl glb(task.value("output").toObject().value("model_urls").toObject()
                       .value("glb").toString(), QUrl::StrictMode);
    if (!usableUrl(glb, api.scheme() == QStringLiteral("http")))
        return fail(QStringLiteral("Meshy: successful task did not return a valid GLB URL."));
    const auto error = request(glb, false, {}, QStringLiteral("downloading the GLB"));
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
} // namespace

MeshGenPredictor::Result MeshyPredictor::predict(const QImage& image,
                                                const MeshGenPredictor::Options& opts,
                                                const MeshGenPredictor::ProgressFn& progress)
{
    return MeshyJob(opts, progress).run(image);
}

QJsonObject MeshyPredictor::requestBody(const MeshGenPredictor::Options& opts, const QVariantMap& r, const QString& imageUrl)
{
    auto str = [&r](const char* k) { return r.value(QString::fromLatin1(k)).toString(); };
    const bool textured = r.value(QStringLiteral("texture")).toBool() && opts.vertexColor && opts.bakeTexture;
    const QString model = str("ai_model");
    QJsonObject body{
        {"ai_model", model},
        {"image_url", imageUrl},
        {"should_texture", textured},
        {"target_formats", QJsonArray{"glb"}},
    };
    if (textured) {
        // Meshy 6 Lite brings its own texture model; the others use Meshy 7 textures.
        if (model != QLatin1String("meshy-6-lite")) body["texture_model"] = QStringLiteral("meshy-7");
        if (r.value(QStringLiteral("pbr")).toBool()) body["enable_pbr"] = true;
        if (str("texture_resolution") != QLatin1String("2k") && model != QLatin1String("meshy-6-lite"))
            body["texture_resolution"] = str("texture_resolution");
    }
    if (str("geometry_resolution") != QLatin1String("standard")) body["geometry_resolution"] = str("geometry_resolution");
    // The explicit option wins; --target-tris / MCP target_tris stay honoured when it is unset.
    const int polygons = r.value(QStringLiteral("polygon_budget")).toInt() > 0 ? r.value(QStringLiteral("polygon_budget")).toInt()
                                                                                 : opts.targetTriangles;
    if (polygons > 0) {
        body["should_remesh"] = true;
        body["target_polycount"] = polygons;
        if (str("topology") == QLatin1String("quad")) body["topology"] = QStringLiteral("quad");
    }
    if (str("pose_mode") != QLatin1String("none")) body["pose_mode"] = str("pose_mode");
    return body;
}
