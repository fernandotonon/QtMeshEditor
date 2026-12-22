#include "RodinPredictor.h"

#include <QBuffer>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>
#include <QUuid>
#include <QtEndian>

#include <algorithm>

namespace {
using Predictor = MeshGenPredictor;
constexpr char trialKey[] = "vibecoding";

class Job {
public:
    Job(QNetworkAccessManager& manager, const Predictor::Options& options,
        const Predictor::ProgressFn& callback, int timeoutMs)
        : network(manager), opts(options), progress(callback), deadline(timeoutMs, Qt::PreciseTimer) {}

    Predictor::Result run(const QImage& image, int pollMs);

private:
    QNetworkAccessManager& network;
    const Predictor::Options& opts;
    const Predictor::ProgressFn& progress;
    QDeadlineTimer deadline;
    Predictor::Result result;
    int retryMs = 0;

    bool check(int done = 0, int total = 0);
    bool wait(int delayMs, QNetworkReply* reply = nullptr);
    QByteArray receive(QNetworkReply* reply, bool polling);
    QJsonObject post(const QString& endpoint, const QJsonObject& body, QHttpMultiPart* form = nullptr);
    Predictor::Result fail(const QString& message)
    {
        if (result.error.isEmpty()) result.error = QStringLiteral("Rodin: ") + message;
        return result;
    }
};

bool Job::check(int done, int total)
{
    if (progress && !progress(Predictor::Stage::Remote, done, total))
        result.error = QStringLiteral("cancelled");
    else if (deadline.hasExpired())
        result.error = QStringLiteral("Rodin: generation timed out.");
    return result.error.isEmpty();
}

// Both network I/O and backoff consume the same deadline and stay cancellable.
bool Job::wait(int delayMs, QNetworkReply* reply)
{
    QEventLoop loop;
    QTimer timer, cancel;
    timer.setSingleShot(true);
    timer.setTimerType(Qt::PreciseTimer);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    if (reply) QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    if (progress) {
        QObject::connect(&cancel, &QTimer::timeout, &loop, [&] {
            if (!check()) loop.quit();
        });
        cancel.start(100);
    }
    timer.start(int(std::min<qint64>(delayMs, deadline.remainingTime())));
    if (!reply || !reply->isFinished()) loop.exec();
    if (reply && !reply->isFinished()) {
        reply->abort();
        if (result.error.isEmpty()) result.error = QStringLiteral("Rodin: request timed out.");
    }
    return check();
}

QByteArray Job::receive(QNetworkReply* reply, bool polling)
{
    retryMs = 0;
    const bool finished = wait(int(deadline.remainingTime()), reply);
    reply->deleteLater();
    if (!finished) return {};
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    // Only repeat a read-only status query. Never replay a billable submission.
    if (polling && status == 429) {
        const int seconds = reply->rawHeader("Retry-After").toInt();
        retryMs = int(std::min<qint64>(1000LL * std::max(1, seconds), deadline.remainingTime()));
        return {};
    }
    if (status && (status < 200 || status >= 300))
        result.error = QStringLiteral("Rodin: HTTP %1.").arg(status);
    else if (!status || reply->error() != QNetworkReply::NoError)
        result.error = QStringLiteral("Rodin: network request failed.");
    else
        return reply->readAll();
    return {};
}

QJsonObject Job::post(const QString& endpoint, const QJsonObject& body, QHttpMultiPart* form)
{
    if (!check()) return {};
    QNetworkRequest req(QUrl(QStringLiteral("https://api.hyper3d.com/api/v2/") + endpoint));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setRawHeader("Authorization", "Bearer " + opts.rodinApiKey);
    if (!form) req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    auto* reply = form ? network.post(req, form)
                       : network.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    const auto data = receive(reply, endpoint == "status");
    if (retryMs || !result.error.isEmpty()) return {};
    const auto obj = QJsonDocument::fromJson(data).object();
    // Even HTTP 201 can contain an API error. Never echo response bodies or signed URLs.
    const auto error = obj.value("error");
    if (obj.isEmpty() || !(error.isUndefined() || (error.isString() && error.toString().isEmpty())))
        result.error = QStringLiteral("Rodin: invalid or rejected %1 response.").arg(endpoint);
    return obj;
}

Predictor::Result Job::run(const QImage& image, int pollMs)
{
    if (opts.backend != Predictor::Backend::Rodin || opts.rodinApiKey.trimmed().isEmpty()
        || opts.rodinApiKey.contains('\r') || opts.rodinApiKey.contains('\n'))
        return fail("invalid Rodin selection or RODIN_API_KEY.");
    if (opts.targetTriangles && (opts.targetTriangles < 500 || opts.targetTriangles > 1000000))
        return fail("target triangle count must be between 500 and 1000000.");
    if (!check(0, 100)) return result;

    QBuffer png;
    png.open(QIODevice::WriteOnly);
    if (image.isNull() || !image.save(&png, "PNG")) return fail("could not encode the image.");
    QHttpMultiPart form(QHttpMultiPart::FormDataType);
    QHttpPart file;
    file.setRawHeader("Content-Disposition", "form-data; name=\"images\"; filename=\"input.png\"");
    file.setRawHeader("Content-Type", "image/png");
    file.setBody(png.data());
    form.append(file);
    auto field = [&form](const QByteArray& name, const QByteArray& value) {
        QHttpPart part;
        part.setRawHeader("Content-Disposition", "form-data; name=\"" + name + "\"");
        part.setBody(value);
        form.append(part);
    };
    field("tier", "Gen-2.5-Low");
    field("geometry_file_format", "glb");
    field("mesh_mode", "Raw");
    field("material", opts.vertexColor && opts.bakeTexture ? "PBR" : "None");
    if (opts.targetTriangles) field("quality_override", QByteArray::number(opts.targetTriangles));

    const auto created = post("rodin", {}, &form);
    const QString id = created.value("uuid").toString();
    if (!result.error.isEmpty()) return result;
    if (QUuid(id).isNull() || id.size() != 36) return fail("missing or invalid task UUID.");
    result.rodinTaskId = id;
    if (opts.rodinTaskCreated) opts.rodinTaskCreated(id);
    const QString key = created.value("jobs").toObject().value("subscription_key").toString();
    if (key.trimmed().isEmpty()) return fail("missing subscription key.");

    int delay = pollMs;
    for (;;) {
        if (!wait(std::max(delay, retryMs))) return result;
        const auto status = post("status", {{"subscription_key", key}});
        delay = std::min(30000, delay + pollMs);
        if (retryMs) continue;
        const auto jobs = status.value("jobs").toArray();
        if (!result.error.isEmpty() || jobs.isEmpty()) return fail("missing job status.");
        int done = 0;
        for (const auto& job : jobs) {
            const QString state = job.toObject().value("status").toString();
            if (state == "Failed") return fail("generation failed.");
            if (state == "Done") ++done;
            else if (state != "Waiting" && state != "Generating")
                return fail("invalid job status.");
        }
        if (!check(done, int(jobs.size()))) return result;
        if (done == jobs.size()) break;
    }

    const auto files = post("download", {{"task_uuid", id}}).value("list").toArray();
    if (!check()) return result;
    for (const auto& item : files) {
        const auto asset = item.toObject();
        if (!asset.value("name").toString().endsWith(".glb", Qt::CaseInsensitive)) continue;
        const QUrl url(asset.value("url").toString(), QUrl::StrictMode);
        if (!url.isValid() || url.scheme() != "https" || url.host().isEmpty() || !url.userInfo().isEmpty())
            return fail("invalid GLB URL.");
        QNetworkRequest req(url); // Signed URL: no API authorization.
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        const auto glb = receive(network.get(req), false);
        if (glb.size() < 20 || !glb.startsWith("glTF")
            || qFromLittleEndian<quint32>(glb.constData() + 4) != 2
            || qFromLittleEndian<quint32>(glb.constData() + 8) != quint64(glb.size()))
            return fail("invalid GLB download.");
        result.glbData = glb;
        result.ok = true;
        return result;
    }
    return fail("no GLB in download list.");
}
} // namespace

QByteArray RodinPredictor::resolveKey()
{
    const QByteArray configured = qgetenv("RODIN_API_KEY").trimmed();
    return configured.isEmpty() ? QByteArray(trialKey) : configured;
}

bool RodinPredictor::isTrial(const QByteArray& key)
{
    return key == trialKey;
}

QString RodinPredictor::modeNotice(bool personal)
{
    return !personal
        ? QStringLiteral("Rodin public trial (usage and rate limits apply, availability not guaranteed).")
        : QStringLiteral("Rodin personal key (may spend account credits).");
}

QString RodinPredictor::validateOutput(const QString& path)
{
    const QFileInfo file(path);
    if (file.suffix().compare(QStringLiteral("glb"), Qt::CaseInsensitive) != 0)
        return QStringLiteral("Rodin requires a .glb output.");
    const QFileInfo parent(file.absolutePath());
    if (!parent.isDir() || !parent.isWritable() || file.isDir() || (file.exists() && !file.isWritable()))
        return QStringLiteral("Rodin requires a writable GLB destination.");
    return {};
}

MeshGenPredictor::Result RodinPredictor::predict(const QImage& image, const MeshGenPredictor::Options& opts,
                                                 const MeshGenPredictor::ProgressFn& progress,
                                                 QNetworkAccessManager* transport, int pollMs, int timeoutMs)
{
    QNetworkAccessManager network;
    auto result = Job(transport ? *transport : network, opts, progress, timeoutMs).run(image, pollMs);
    if (!result.ok && opts.backend == Predictor::Backend::Rodin
        && isTrial(opts.rodinApiKey) && result.error != QStringLiteral("cancelled")) {
        result.error += QStringLiteral(" Public trial unavailable or failed. Check any existing task before "
                                       "retrying. You can set a personal RODIN_API_KEY and approve charges "
                                       "for a new attempt.");
    }
    return result;
}
