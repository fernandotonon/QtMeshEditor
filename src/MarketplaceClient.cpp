#include "MarketplaceClient.h"

#include "QtMeshCloudClient.h"
#include "SentryReporter.h"

#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

namespace {

constexpr const char* kWebBase = "https://qtmesh.dev";

QString apiPath(const QString& path)
{
    return QtMeshCloudClient::apiBaseUrl() + path;
}

QString encodedSegment(const QString& segment)
{
    return QString::fromLatin1(QUrl::toPercentEncoding(segment));
}

QString listingApiPath(const QString& ownerSlug, const QString& slug)
{
    return QStringLiteral("/v1/marketplace/listings/%1/%2")
        .arg(encodedSegment(ownerSlug), encodedSegment(slug));
}

QString errorFromBody(const QByteArray& body, int status, const QString& transport)
{
    const QJsonObject obj = QJsonDocument::fromJson(body).object();
    const QString message = obj.value(QStringLiteral("error")).toString();
    if (!message.isEmpty())
        return message;
    if (!transport.isEmpty() && status == 0)
        return transport;
    return QStringLiteral("HTTP %1").arg(status);
}

struct HttpReply {
    int status = 0;
    QByteArray body;
    QString transportError;
    bool networkOk = false;
};

HttpReply httpGet(const QUrl& url, const QString& token, int timeoutMs)
{
    HttpReply out;
    QNetworkAccessManager nam;
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("qtmesheditor"));
    if (!token.isEmpty())
        req.setRawHeader("Authorization", QByteArrayLiteral("Bearer ") + token.toUtf8());
    req.setTransferTimeout(timeoutMs);

    QNetworkReply* reply = nam.get(req);
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    out.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    out.body = reply->readAll();
    out.networkOk = reply->error() == QNetworkReply::NoError;
    out.transportError = reply->errorString();
    reply->deleteLater();
    return out;
}

/// Streams a download to `<path>.part` and renames on success, so a dropped
/// connection never leaves a truncated model that looks complete.
bool downloadToFile(const QUrl& url, const QString& token, const QString& path,
                    int timeoutMs, const std::atomic_bool* canceled,
                    int* httpStatus, QString* error)
{
    QNetworkAccessManager nam;
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("qtmesheditor"));
    if (!token.isEmpty())
        req.setRawHeader("Authorization", QByteArrayLiteral("Bearer ") + token.toUtf8());
    req.setTransferTimeout(timeoutMs);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        *error = QStringLiteral("could not write %1").arg(path);
        return false;
    }

    QNetworkReply* reply = nam.get(req);
    bool writeFailed = false;
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, [&]() {
        // Only persist 2xx bodies: an error page must not become a "model".
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status < 200 || status >= 300)
            return;
        const QByteArray chunk = reply->readAll();
        if (file.write(chunk) != chunk.size())
            writeFailed = true;
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);

    QTimer cancelPoll;
    if (canceled) {
        cancelPoll.setInterval(200);
        QObject::connect(&cancelPoll, &QTimer::timeout, &loop, [&]() {
            if (canceled->load())
                reply->abort();
        });
        cancelPoll.start();
    }
    loop.exec();
    cancelPoll.stop();

    *httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool netOk = reply->error() == QNetworkReply::NoError;
    const QByteArray tail = netOk ? reply->readAll() : QByteArray();
    const QByteArray errBody = netOk ? QByteArray() : reply->readAll();
    const QString transport = reply->errorString();
    reply->deleteLater();

    if (netOk && *httpStatus >= 200 && *httpStatus < 300 && !tail.isEmpty()
        && file.write(tail) != tail.size()) {
        writeFailed = true;
    }

    if (canceled && canceled->load()) {
        file.cancelWriting();
        *error = QStringLiteral("download canceled");
        return false;
    }
    if (!netOk || *httpStatus < 200 || *httpStatus >= 300) {
        file.cancelWriting();
        *error = errorFromBody(errBody, *httpStatus, transport);
        return false;
    }
    if (writeFailed || !file.commit()) {
        *error = QStringLiteral("could not write %1").arg(path);
        return false;
    }
    return true;
}

} // namespace

// ---------------------------------------------------------------------------
// Pure helpers
// ---------------------------------------------------------------------------

MarketplaceClient::Listing MarketplaceClient::parseListing(const QJsonObject& o)
{
    Listing l;
    l.id = o.value(QStringLiteral("id")).toString();
    l.slug = o.value(QStringLiteral("slug")).toString();
    l.title = o.value(QStringLiteral("title")).toString();
    l.description = o.value(QStringLiteral("description")).toString();
    l.category = o.value(QStringLiteral("category")).toString();
    for (const QJsonValue& v : o.value(QStringLiteral("tags")).toArray())
        l.tags << v.toString();
    l.license = o.value(QStringLiteral("license")).toString();
    l.licenseLabel = o.value(QStringLiteral("licenseLabel")).toString();
    if (l.licenseLabel.isEmpty())
        l.licenseLabel = l.license.toUpper();
    l.ownerSlug = o.value(QStringLiteral("ownerSlug")).toString();
    l.ownerName = o.value(QStringLiteral("ownerName")).toString();
    for (const QJsonValue& v : o.value(QStringLiteral("formats")).toArray())
        l.formats << v.toString();
    l.totalSizeBytes = static_cast<qint64>(o.value(QStringLiteral("totalSizeBytes")).toDouble());
    l.fileCount = o.value(QStringLiteral("fileCount")).toInt();
    l.downloadCount = o.value(QStringLiteral("downloadCount")).toInt();
    l.isFree = o.value(QStringLiteral("isFree")).toBool(true);
    l.curated = o.value(QStringLiteral("curated")).toBool();
    l.hasThumbnail = o.value(QStringLiteral("hasThumbnail")).toBool();

    // `quality` is null until the source project has a published scan.
    const QJsonObject q = o.value(QStringLiteral("quality")).toObject();
    if (!q.isEmpty()) {
        l.qualityGrade = q.value(QStringLiteral("grade")).toString();
        if (q.value(QStringLiteral("score")).isDouble())
            l.qualityScore = q.value(QStringLiteral("score")).toInt();
    }
    return l;
}

MarketplaceClient::ListingsResult MarketplaceClient::parseListings(const QByteArray& body)
{
    ListingsResult out;
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        out.errorString = QStringLiteral("invalid marketplace response");
        return out;
    }
    const QJsonObject root = doc.object();
    if (!root.value(QStringLiteral("listings")).isArray()) {
        out.errorString = QStringLiteral("marketplace response has no listings");
        return out;
    }
    for (const QJsonValue& v : root.value(QStringLiteral("listings")).toArray()) {
        const Listing l = parseListing(v.toObject());
        // A listing without owner + slug cannot be addressed by any endpoint.
        if (!l.ownerSlug.isEmpty() && !l.slug.isEmpty())
            out.listings.append(l);
    }
    out.page = qMax(1, root.value(QStringLiteral("page")).toInt(1));
    out.hasMore = root.value(QStringLiteral("hasMore")).toBool();
    for (const QJsonValue& v : root.value(QStringLiteral("categories")).toArray())
        out.categories << v.toString();
    out.ok = true;
    return out;
}

MarketplaceClient::DetailResult MarketplaceClient::parseDetail(const QByteArray& body)
{
    DetailResult out;
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        out.errorString = QStringLiteral("invalid marketplace response");
        return out;
    }
    const QJsonObject listing = doc.object().value(QStringLiteral("listing")).toObject();
    if (listing.isEmpty()) {
        out.errorString = QStringLiteral("listing not found");
        return out;
    }
    out.listing = parseListing(listing);
    for (const QJsonValue& v : listing.value(QStringLiteral("files")).toArray()) {
        const QJsonObject f = v.toObject();
        // Only fully uploaded files are downloadable.
        const QString state = f.value(QStringLiteral("uploadState")).toString(QStringLiteral("complete"));
        if (state != QLatin1String("complete"))
            continue;
        File file;
        file.id = f.value(QStringLiteral("id")).toString();
        file.name = f.value(QStringLiteral("originalName")).toString();
        if (file.name.isEmpty())
            file.name = f.value(QStringLiteral("name")).toString();
        file.role = f.value(QStringLiteral("role")).toString().toLower();
        file.extension = f.value(QStringLiteral("extension")).toString().toLower();
        file.sizeBytes = static_cast<qint64>(f.value(QStringLiteral("sizeBytes")).toDouble());
        const QJsonObject sheet = f.value(QStringLiteral("datasheet")).toObject();
        if (sheet.value(QStringLiteral("triangles")).isDouble())
            file.triangles = sheet.value(QStringLiteral("triangles")).toInt();
        if (sheet.value(QStringLiteral("vertices")).isDouble())
            file.vertices = sheet.value(QStringLiteral("vertices")).toInt();
        if (!file.id.isEmpty() && !file.name.isEmpty())
            out.files.append(file);
    }
    out.ok = true;
    return out;
}

QList<MarketplaceClient::File> MarketplaceClient::importableFiles(const QList<File>& files)
{
    QList<File> models;
    QList<File> others;
    for (const File& f : files) {
        if (!QtMeshCloudClient::isImportableCloudAssetPath(f.name))
            continue;
        (f.role == QLatin1String("model") || f.role == QLatin1String("main") ? models : others)
            .append(f);
    }
    return models + others;
}

namespace {

QString stemOf(const QString& fileName)
{
    const QString leaf = fileName.section(QLatin1Char('/'), -1).section(QLatin1Char('\\'), -1);
    const int dot = leaf.indexOf(QLatin1Char('.'));
    return (dot > 0 ? leaf.left(dot) : leaf).toLower();
}

/// "dock_shutter" belongs to "dock_shutter_trim" and the other way round
/// (a listing may ship one material for a model and its trim variant), but
/// "door" must not claim "doorway": the shorter name has to end at a boundary.
bool stemsRelated(const QString& a, const QString& b)
{
    if (a.isEmpty() || b.isEmpty())
        return false;
    const QString& shortS = a.size() <= b.size() ? a : b;
    const QString& longS = a.size() <= b.size() ? b : a;
    if (!longS.startsWith(shortS))
        return false;
    return longS.size() == shortS.size() || !longS.at(shortS.size()).isLetterOrNumber();
}

} // namespace

QStringList MarketplaceClient::filesToFetch(const QList<File>& files, const QString& mainFileId)
{
    QStringList ids;
    const File* main = nullptr;
    for (const File& f : files) {
        if (f.id == mainFileId)
            main = &f;
    }
    if (!main)
        return ids;
    ids << mainFileId;

    // A marketplace listing is often a PACK (a dozen models, one shared pool of
    // textures): fetching every companion for one model would download the
    // whole pack. Take the files that belong to this model by name; when none
    // do, fall back to all materials (tiny) and — only for formats that cannot
    // embed their textures — all textures.
    const QString modelStem = stemOf(main->name);
    const bool embeds = main->extension == QLatin1String("glb");

    const auto pick = [&](const QString& role, bool fallbackAll) {
        QStringList matched;
        QStringList every;
        for (const File& f : files) {
            if (f.id == mainFileId || f.role != role)
                continue;
            every << f.id;
            if (stemsRelated(modelStem, stemOf(f.name)))
                matched << f.id;
        }
        if (!matched.isEmpty())
            return matched;
        return fallbackAll ? every : QStringList();
    };

    ids << pick(QStringLiteral("material"), true);
    ids << pick(QStringLiteral("sidecar"), true);
    ids << pick(QStringLiteral("texture"), !embeds);
    ids << pick(QStringLiteral("skeleton"), false);
    return ids;
}

QStringList MarketplaceClient::referencedFileNames(const QByteArray& data, const QString& extension)
{
    QStringList names;
    const auto addLeaf = [&names](const QString& raw) {
        if (raw.isEmpty() || raw.startsWith(QLatin1String("data:"), Qt::CaseInsensitive))
            return;
        const QString leaf = QUrl::fromPercentEncoding(raw.toUtf8())
                                 .section(QLatin1Char('/'), -1).section(QLatin1Char('\\'), -1).trimmed();
        if (!leaf.isEmpty() && !names.contains(leaf, Qt::CaseInsensitive))
            names << leaf;
    };

    const QString ext = extension.toLower();
    if (ext == QLatin1String("glb") || ext == QLatin1String("gltf")) {
        QByteArray json = data;
        if (ext == QLatin1String("glb")) {
            // 12-byte header, then the first chunk (JSON): length, type, payload.
            if (data.size() < 20 || data.left(4) != "glTF")
                return names;
            const auto u32 = [&data](int off) {
                return quint32(quint8(data[off])) | (quint32(quint8(data[off + 1])) << 8)
                     | (quint32(quint8(data[off + 2])) << 16) | (quint32(quint8(data[off + 3])) << 24);
            };
            const quint32 len = u32(12);
            if (qint64(20) + len > data.size())
                return names;
            json = data.mid(20, int(len));
        }
        const QJsonObject root = QJsonDocument::fromJson(json).object();
        for (const char* key : {"images", "buffers"}) {
            const QJsonArray arr = root.value(QLatin1String(key)).toArray();
            for (const QJsonValue& v : arr)
                addLeaf(v.toObject().value(QStringLiteral("uri")).toString());
        }
        return names;
    }

    if (ext == QLatin1String("material") || ext == QLatin1String("mtl")
        || ext == QLatin1String("json")) {
        static const QRegularExpression re(
            QStringLiteral("([^\\s\"'/\\\\]+\\.(?:png|jpe?g|tga|bmp|webp|dds|tiff?|exr|hdr|ktx2?))"),
            QRegularExpression::CaseInsensitiveOption);
        auto it = re.globalMatch(QString::fromUtf8(data));
        while (it.hasNext())
            addLeaf(it.next().captured(1));
    }
    return names;
}

QStringList MarketplaceClient::idsForNames(const QList<File>& files, const QStringList& names,
                                           const QStringList& skipIds)
{
    QStringList ids;
    for (const File& f : files) {
        if (skipIds.contains(f.id) || ids.contains(f.id))
            continue;
        // Anything the model names that is not itself a model: textures,
        // materials, external glTF buffers (.bin), skeletons. Other models
        // of a pack are never pulled in by reference.
        if (f.role == QLatin1String("model") || f.role == QLatin1String("main"))
            continue;
        const QString leaf = safeFileName(f.name);
        for (const QString& n : names) {
            if (leaf.compare(n, Qt::CaseInsensitive) == 0) {
                ids << f.id;
                break;
            }
        }
    }
    return ids;
}

QString MarketplaceClient::safeFileName(const QString& name)
{
    QString out = name;
    out.replace(QLatin1Char('\\'), QLatin1Char('/'));
    // Listings may carry folder-ish names; the cache is flat, so keep the leaf.
    out = out.section(QLatin1Char('/'), -1);
    out.remove(QLatin1Char(':'));
    out = out.trimmed();
    if (out.isEmpty() || out == QLatin1String(".") || out == QLatin1String(".."))
        return QStringLiteral("asset.bin");
    return out;
}

const MarketplaceClient::File* MarketplaceClient::fileById(const QList<File>& files,
                                                           const QString& id)
{
    for (const File& f : files) {
        if (f.id == id)
            return &f;
    }
    return nullptr;
}

QStringList MarketplaceClient::referencedIds(const QList<File>& files, const File& file,
                                             const QString& localPath, const QStringList& skipIds)
{
    if (file.role == QLatin1String("texture"))
        return {};
    QFile fh(localPath);
    if (!fh.open(QIODevice::ReadOnly))
        return {};
    // Only the model's header/JSON matters; the cap stops a hostile giant file.
    const QByteArray bytes = fh.read(256LL * 1024 * 1024);
    return idsForNames(files, referencedFileNames(bytes, file.extension), skipIds);
}

QString MarketplaceClient::safeRelativePath(const QString& name)
{
    QString n = name;
    n.replace(QLatin1Char('\\'), QLatin1Char('/'));
    QStringList parts;
    for (QString seg : n.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        seg.remove(QLatin1Char(':'));
        seg = seg.trimmed();
        if (seg.isEmpty() || seg == QLatin1String(".") || seg == QLatin1String(".."))
            continue;
        parts << seg;
    }
    return parts.isEmpty() ? QStringLiteral("asset.bin") : parts.join(QLatin1Char('/'));
}

QString MarketplaceClient::cacheRoot()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + QStringLiteral("/marketplace");
}

QString MarketplaceClient::cacheDirFor(const QString& ownerSlug, const QString& slug,
                                       const QString& root)
{
    const auto segment = [](const QString& s) {
        QString out;
        for (const QChar c : s) {
            out += (c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_'))
                ? c : QLatin1Char('_');
        }
        return out.isEmpty() ? QStringLiteral("_") : out;
    };
    const QString base = root.isEmpty() ? cacheRoot() : root;
    return base + QLatin1Char('/') + segment(ownerSlug) + QLatin1Char('/') + segment(slug);
}

QString MarketplaceClient::attributionNotice(const Listing& l)
{
    const QString by = l.ownerName.isEmpty() ? l.ownerSlug : l.ownerName;
    const QString lic = l.licenseLabel.isEmpty() ? l.license : l.licenseLabel;
    if (l.license.startsWith(QLatin1String("cc-by"), Qt::CaseInsensitive)) {
        return QStringLiteral("License: %1. Credit required: \"%2\" by %3 (%4).")
            .arg(lic, l.title, by, listingUrl(l.ownerSlug, l.slug));
    }
    if (l.license.compare(QLatin1String("cc0"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("License: %1. No attribution required.").arg(lic);
    return QStringLiteral("License: %1. \"%2\" by %3 (%4).")
        .arg(lic, l.title, by, listingUrl(l.ownerSlug, l.slug));
}

QJsonObject MarketplaceClient::attributionJson(const Listing& l)
{
    QJsonObject o;
    o.insert(QStringLiteral("schema"), QStringLiteral("qtmesh-marketplace-attribution-v1"));
    o.insert(QStringLiteral("title"), l.title);
    o.insert(QStringLiteral("author"), l.ownerName.isEmpty() ? l.ownerSlug : l.ownerName);
    o.insert(QStringLiteral("owner"), l.ownerSlug);
    o.insert(QStringLiteral("slug"), l.slug);
    o.insert(QStringLiteral("license"), l.license);
    o.insert(QStringLiteral("licenseLabel"), l.licenseLabel);
    o.insert(QStringLiteral("url"), listingUrl(l.ownerSlug, l.slug));
    o.insert(QStringLiteral("notice"), attributionNotice(l));
    o.insert(QStringLiteral("downloadedAt"),
             QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    return o;
}

QString MarketplaceClient::listingUrl(const QString& ownerSlug, const QString& slug)
{
    return QStringLiteral("%1/marketplace/%2/%3")
        .arg(QLatin1String(kWebBase), encodedSegment(ownerSlug), encodedSegment(slug));
}

QString MarketplaceClient::thumbnailUrl(const QString& ownerSlug, const QString& slug)
{
    return apiPath(listingApiPath(ownerSlug, slug) + QStringLiteral("/thumbnail"));
}

QString MarketplaceClient::downloadUrl(const QString& ownerSlug, const QString& slug,
                                       const QString& fileId)
{
    return apiPath(listingApiPath(ownerSlug, slug) + QStringLiteral("/download/")
                   + encodedSegment(fileId));
}

QString MarketplaceClient::formatSize(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 0);
    if (bytes < 1024LL * 1024 * 1024)
        return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
    return QStringLiteral("%1 GB").arg(bytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

// ---------------------------------------------------------------------------
// Network
// ---------------------------------------------------------------------------

MarketplaceClient::ListingsResult MarketplaceClient::fetchListings(const QString& category,
                                                                   const QString& query,
                                                                   int page,
                                                                   int limit,
                                                                   int timeoutMs)
{
    QUrl url(apiPath(QStringLiteral("/v1/marketplace/listings")));
    QUrlQuery q;
    if (!category.isEmpty())
        q.addQueryItem(QStringLiteral("category"), category);
    if (!query.trimmed().isEmpty())
        q.addQueryItem(QStringLiteral("q"), query.trimmed());
    q.addQueryItem(QStringLiteral("page"), QString::number(qMax(1, page)));
    q.addQueryItem(QStringLiteral("limit"), QString::number(qBound(1, limit, 100)));
    url.setQuery(q);

    const HttpReply reply = httpGet(url, QString(), timeoutMs);
    if (!reply.networkOk || reply.status < 200 || reply.status >= 300) {
        ListingsResult out;
        out.httpStatus = reply.status;
        out.errorString = errorFromBody(reply.body, reply.status, reply.transportError);
        return out;
    }
    ListingsResult out = parseListings(reply.body);
    out.httpStatus = reply.status;
    return out;
}

MarketplaceClient::DetailResult MarketplaceClient::fetchListing(const QString& ownerSlug,
                                                                const QString& slug,
                                                                int timeoutMs)
{
    if (ownerSlug.isEmpty() || slug.isEmpty()) {
        DetailResult out;
        out.errorString = QStringLiteral("owner and slug are required");
        return out;
    }
    const HttpReply reply = httpGet(QUrl(apiPath(listingApiPath(ownerSlug, slug))),
                                    QString(), timeoutMs);
    if (!reply.networkOk || reply.status < 200 || reply.status >= 300) {
        DetailResult out;
        out.httpStatus = reply.status;
        out.errorString = errorFromBody(reply.body, reply.status, reply.transportError);
        return out;
    }
    DetailResult out = parseDetail(reply.body);
    out.httpStatus = reply.status;
    return out;
}

MarketplaceClient::DownloadResult MarketplaceClient::downloadAsset(const QString& token,
                                                                   const DetailResult& detail,
                                                                   const QString& mainFileId,
                                                                   const QString& destRoot,
                                                                   const ProgressFn& progress,
                                                                   const std::atomic_bool* canceled,
                                                                   int timeoutMs)
{
    DownloadResult out;
    if (!detail.ok) {
        out.errorString = QStringLiteral("listing details are not loaded");
        return out;
    }
    if (token.isEmpty()) {
        out.needsSignIn = true;
        out.errorString = QStringLiteral("Sign in to download marketplace assets");
        return out;
    }

    const QStringList ids = filesToFetch(detail.files, mainFileId);
    if (ids.isEmpty()) {
        out.errorString = QStringLiteral("file is not part of this listing");
        return out;
    }

    const QString dir = cacheDirFor(detail.listing.ownerSlug, detail.listing.slug, destRoot);
    if (!QDir().mkpath(dir)) {
        out.errorString = QStringLiteral("could not create %1").arg(dir);
        return out;
    }
    out.directory = dir;

    SentryReporter::addBreadcrumb(QStringLiteral("cloud.marketplace.download"),
        QStringLiteral("marketplace download start %1/%2 (%3 files)")
            .arg(detail.listing.ownerSlug, detail.listing.slug).arg(ids.size()));

    // `ids` grows while we go: a downloaded model / material names the textures
    // it needs, and those are fetched too (a .glb does not have to embed them).
    QStringList queue = ids;
    for (int i = 0; i < queue.size(); ++i) {
        const QString id = queue.at(i);
        const File* file = fileById(detail.files, id);
        if (!file)
            continue;
        if (canceled && canceled->load()) {
            out.errorString = QStringLiteral("download canceled");
            return out;
        }
        if (progress)
            progress(i + 1, int(queue.size()), file->name);

        // Keep the listing's relative folders: a glTF naming "textures/a.png"
        // only resolves when the file lands there (and two companions with the
        // same leaf in different folders must not overwrite each other).
        const QString local = dir + QLatin1Char('/') + safeRelativePath(file->name);
        QDir().mkpath(QFileInfo(local).absolutePath());
        int status = 0;
        QString error;
        const QUrl url(downloadUrl(detail.listing.ownerSlug, detail.listing.slug, id));
        if (!downloadToFile(url, token, local, timeoutMs, canceled, &status, &error)) {
            out.needsSignIn = status == 401;
            out.errorString = error.isEmpty()
                ? QStringLiteral("download failed for %1").arg(file->name) : error;
            return out;
        }
        if (id == mainFileId)
            out.localMainFile = local;

        queue << referencedIds(detail.files, *file, local, queue);
    }

    // Keep the licence with the files: a CC-BY asset used a year later still
    // says who to credit.
    QSaveFile sidecar(dir + QStringLiteral("/ATTRIBUTION.json"));
    if (sidecar.open(QIODevice::WriteOnly)) {
        sidecar.write(QJsonDocument(attributionJson(detail.listing)).toJson(QJsonDocument::Indented));
        sidecar.commit();
    }

    out.ok = !out.localMainFile.isEmpty() && QFileInfo::exists(out.localMainFile);
    if (!out.ok)
        out.errorString = QStringLiteral("downloaded file is missing");
    return out;
}
