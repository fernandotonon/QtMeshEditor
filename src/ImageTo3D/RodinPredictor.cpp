#include "RodinPredictor.h"
#include "CloudProvider.h"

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
#include <QSet>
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
    Predictor::Result download(const QString& id);
    bool suggestPersonalKey() const { return trialHint; }

private:
    QNetworkAccessManager& network;
    const Predictor::Options& opts;
    const Predictor::ProgressFn& progress;
    QDeadlineTimer deadline;
    Predictor::Result result;
    int backoffMs = 1000;
    bool trialHint = false;

    bool check(int done = 0, int total = 0);
    bool wait(int delayMs, QNetworkReply* reply = nullptr);
    QByteArray request(const QNetworkRequest& req, const QByteArray& body,
                       QHttpMultiPart* form, bool download = false);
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

// The multipart POST creates a new task even for the same image. Only retry
// reads, including the two JSON POSTs, under the original deadline.
QByteArray Job::request(const QNetworkRequest& req, const QByteArray& body,
                        QHttpMultiPart* form, bool download)
{
    for (int attempt = 0; check(); ++attempt) {
        auto* reply = form ? network.post(req, form)
                           : download ? network.get(req) : network.post(req, body);
        const bool active = wait(int(deadline.remainingTime()), reply);
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto error = reply->error();
        if (status >= 200 && status < 300 && error == QNetworkReply::NoError) {
            // Cancellation can race an already delivered receipt. Parse it
            // for the ID even though no further requests may be issued.
            if (active || (form && reply->isFinished())) return reply->readAll();
        }
        if (!active) break;
        const bool transient = status == 429 || (status >= 500 && status < 600)
            || error == QNetworkReply::TimeoutError || error == QNetworkReply::RemoteHostClosedError
            || error == QNetworkReply::TemporaryNetworkFailureError;
        if (!form && transient && attempt < 2) {
            const int seconds = reply->rawHeader("Retry-After").toInt();
            const qint64 delay = std::max<qint64>(backoffMs << attempt, 1000LL * seconds);
            if (!wait(int(std::min(delay, deadline.remainingTime())))) break;
            continue;
        }
        trialHint = !download && (status == 401 || status == 403 || status == 429 || status >= 500);
        result.error = status == 429 ? QStringLiteral("Rodin: rate limited (HTTP 429).")
            : status && (status < 200 || status >= 300) ? QStringLiteral("Rodin: HTTP %1.").arg(status)
            : QStringLiteral("Rodin: network request failed.");
        if (form && (!status || status >= 500 || (status >= 200 && status < 300)))
            result.error += QStringLiteral(" Submission status unknown. Check before submitting again.");
        break;
    }
    return {};
}

QJsonObject Job::post(const QString& endpoint, const QJsonObject& body, QHttpMultiPart* form)
{
    QNetworkRequest req(QUrl(QStringLiteral("https://api.hyper3d.com/api/v2/") + endpoint));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setRawHeader("Authorization", "Bearer " + opts.rodinApiKey);
    if (!form) req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    const auto data = request(req, QJsonDocument(body).toJson(QJsonDocument::Compact), form);
    if (data.isEmpty() && !result.error.isEmpty()) return {};
    const auto obj = QJsonDocument::fromJson(data).object();
    // Even HTTP 201 can carry a business error. Never echo the raw response.
    const auto error = obj.value("error");
    if (!obj.isEmpty() && (error.isUndefined() || (error.isString() && error.toString().isEmpty())))
        return obj;
    if (!result.error.isEmpty()) return {};
    const auto code = error.toString();
    if (code == "API_INSUFFICIENT_FUNDS" || code == "API_NO_ACTIVE_SUBSCRIPTION") {
        trialHint = true;
        result.error = code == "API_INSUFFICIENT_FUNDS" ? QStringLiteral("Rodin: insufficient credits.")
                                                        : QStringLiteral("Rodin: no active API subscription.");
    } else if (code == "IMAGE_CONTENT_VIOLATION")
        result.error = QStringLiteral("Rodin: image rejected by content moderation. Choose another image.");
    else if (code == "INVALID_REQUEST")
        result.error = QStringLiteral("Rodin: invalid request. Check the input and options.");
    else if (code == "NO_SUCH_TASK")
        result.error = QStringLiteral("Rodin: task unavailable for this account.");
    else {
        trialHint = !code.isEmpty();
        result.error = QStringLiteral("Rodin: invalid or rejected %1 response.").arg(endpoint);
        if (form && code.isEmpty()) result.error += QStringLiteral(" Submission status unknown.");
    }
    return {};
}

Predictor::Result Job::run(const QImage& image, int pollMs)
{
    if (opts.backend != Predictor::Backend::Rodin || opts.rodinApiKey.trimmed().isEmpty()
        || opts.rodinApiKey.contains('\r') || opts.rodinApiKey.contains('\n'))
        return fail("invalid Rodin selection or RODIN_API_KEY.");
    if (opts.targetTriangles && (opts.targetTriangles < 500 || opts.targetTriangles > 1000000))
        return fail("target triangle count must be between 500 and 1000000.");
    const CloudProvider* provider = CloudProviderRegistry::instance().find(QStringLiteral("rodin"));
    QString optionError;
    const QVariantMap resolved = provider ? provider->resolve(opts.providerOptions, &optionError) : QVariantMap();
    if (!provider || !optionError.isEmpty()) return fail(provider ? optionError : QStringLiteral("provider not registered."));
    // The legacy --target-tris fallback is the effective budget when neither a budget nor a preset is chosen.
    if (resolved.value("mesh_mode").toString() == QLatin1String("Quad") && resolved.value("polygon_budget").toInt() == 0
        && resolved.value("quality").toString() == QLatin1String("auto") && opts.targetTriangles > 200000)
        return fail("Quad meshes are limited to 200,000 faces; lower the target triangle count.");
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
    for (const auto& f : RodinPredictor::requestFields(opts, resolved)) field(f.first, f.second);

    backoffMs = std::clamp(pollMs, 1, 1000);
    const auto created = post("rodin", {}, &form);
    const QString id = created.value("uuid").toString();
    if (QUuid(id).isNull() || id.size() != 36)
        return fail("missing or invalid task UUID. Submission status unknown.");
    result.rodinTaskId = id;
    if (opts.rodinTaskCreated) opts.rodinTaskCreated(id);
    if (!result.error.isEmpty()) return result;
    const auto receipt = created.value("jobs").toObject();
    QSet<QString> expected;
    for (const auto& job : receipt.value("uuids").toArray()) {
        if (job.toString().isEmpty()) return fail("invalid job ID.");
        expected.insert(job.toString());
    }
    const QString key = receipt.value("subscription_key").toString();
    if (key.trimmed().isEmpty()) return fail("missing subscription key.");

    int delay = pollMs;
    for (;;) {
        if (!wait(delay)) return result;
        const auto status = post("status", {{"subscription_key", key}});
        delay = std::min(30000, delay + pollMs);
        const auto jobs = status.value("jobs").toArray();
        if (!result.error.isEmpty() || jobs.isEmpty()) return fail("missing job status.");
        auto missing = expected;
        int done = 0;
        for (const auto& job : jobs) {
            const QString state = job.toObject().value("status").toString();
            if (state == "Failed") {
                trialHint = true;
                return fail("generation failed.");
            }
            missing.remove(job.toObject().value("uuid").toString());
            if (state == "Done") ++done;
            else if (state != "Waiting" && state != "Generating")
                return fail("invalid job status.");
        }
        if (!check(done, int(jobs.size()))) return result;
        if (done == jobs.size() && missing.isEmpty()) break;
    }

    return download(id);
}

Predictor::Result Job::download(const QString& id)
{
    if (QUuid(id).isNull() || id.size() != 36) return fail("invalid task UUID.");
    if (opts.rodinApiKey.trimmed().isEmpty() || opts.rodinApiKey.contains('\r') || opts.rodinApiKey.contains('\n'))
        return fail("credentials unavailable.");
    result.rodinTaskId = id;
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
        const auto glb = request(req, {}, nullptr, true);
        if (!RodinPredictor::validGlb(glb))
            return fail("invalid GLB download.");
        result.glbData = glb;
        result.ok = true;
        return result;
    }
    return fail("no GLB in download list.");
}
} // namespace

MeshGenPredictor::Result RodinPredictor::download(const QString& taskId, const QByteArray& key,
                                                   QNetworkAccessManager* transport)
{
    QNetworkAccessManager network;
    Predictor::Options opts;
    opts.rodinApiKey = key;
    const Predictor::ProgressFn progress;
    return Job(transport ? *transport : network, opts, progress, 120000).download(taskId);
}

bool RodinPredictor::isSubmission(const QString& tool, const QJsonObject& args)
{
    return tool == "generate_mesh_from_image" && args.value("backend").toString().toLower() == "rodin";
}

QByteArray RodinPredictor::resolveKey()
{
    const QByteArray configured = qgetenv("RODIN_API_KEY").trimmed();
    return configured.isEmpty() ? QByteArray(trialKey) : configured;
}

QList<QPair<QByteArray, QByteArray>> RodinPredictor::requestFields(const MeshGenPredictor::Options& opts,
                                                                   const QVariantMap& r)
{
    QList<QPair<QByteArray, QByteArray>> f;
    auto add = [&f](const char* k, const QByteArray& v) { f.append({QByteArray(k), v}); };
    auto str = [&r](const char* k) { return r.value(QString::fromLatin1(k)).toString().toLatin1(); };
    add("tier", str("tier"));
    add("geometry_file_format", "glb");
    add("mesh_mode", str("mesh_mode"));
    const bool textured = opts.vertexColor && opts.bakeTexture;
    QByteArray material = str("material");
    if (!textured) material = "None";                       // --no-color / --no-bake-texture always mean a mesh only
    else if (material == "auto") material = "PBR";
    add("material", material);
    const int budget = r.value(QStringLiteral("polygon_budget")).toInt();
    const QByteArray preset = str("quality");
    if (budget > 0) add("quality_override", QByteArray::number(budget));
    else if (preset != "auto") add("quality", preset);
    else if (opts.targetTriangles) add("quality_override", QByteArray::number(opts.targetTriangles));   // --target-tris / MCP target_tris
    if (r.value(QStringLiteral("ta_pose")).toBool()) add("TAPose", "true");
    if (r.value(QStringLiteral("hd_texture")).toBool()) add("hd_texture", "true");
    const int seed = r.value(QStringLiteral("seed")).toInt();
    if (seed >= 0) add("seed", QByteArray::number(seed));
    return f;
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

bool RodinPredictor::validGlb(const QByteArray& glb)
{
    // Rodin exports a self-contained GLB. Check chunk boundaries before
    // reading JSON, then require a position accessor backed by a BIN chunk.
    const auto word = [&](qsizetype offset) { return qFromLittleEndian<quint32>(glb.constData() + offset); };
    if (glb.size() < 28 || !glb.startsWith("glTF") || word(4) != 2 || word(8) != quint64(glb.size()))
        return false;
    const qint64 jsonSize = word(12);
    const qint64 bin = 20 + jsonSize;
    if (jsonSize % 4 || bin + 8 > glb.size() || word(16) != 0x4e4f534a
        || word(bin + 4) != 0x004e4942 || !word(bin) || word(bin) % 4 || bin + 8 + word(bin) != glb.size())
        return false;
    const auto root = QJsonDocument::fromJson(QByteArray::fromRawData(glb.constData() + 20, jsonSize)).object();
    if (root.value("asset").toObject().value("version") != "2.0") return false;
    const auto accessors = root.value("accessors").toArray();
    for (const auto& mesh : root.value("meshes").toArray()) {
        for (const auto& primitive : mesh.toObject().value("primitives").toArray()) {
            const int pos = primitive.toObject().value("attributes").toObject().value("POSITION").toInt(-1);
            if (pos < 0 || pos >= accessors.size()) continue;
            const auto accessor = accessors.at(pos).toObject();
            if (accessor.value("type") == "VEC3" && accessor.value("count").toInt() >= 3) return true;
        }
    }
    return false;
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
    Job job(transport ? *transport : network, opts, progress, timeoutMs);
    auto result = job.run(image, pollMs);
    if (!result.ok && result.rodinTaskId.isEmpty() && result.error.contains("timed out"))
        result.error += QStringLiteral(" Check for an existing task before submitting again.");
    if (job.suggestPersonalKey() && !result.ok && opts.backend == Predictor::Backend::Rodin
        && isTrial(opts.rodinApiKey) && result.error != QStringLiteral("cancelled")) {
        result.error += QStringLiteral(" Public trial unavailable or failed. Check any existing task before "
                                       "retrying. You can set a personal RODIN_API_KEY and approve charges "
                                       "for a new attempt.");
    }
    return result;
}
