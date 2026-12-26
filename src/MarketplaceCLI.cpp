#include "MarketplaceCLI.h"

#include "CloudCredentialStore.h"
#include "MarketplaceClient.h"
#include "SentryReporter.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

namespace {

QTextStream& out() { static QTextStream s(stdout); return s; }
QTextStream& err() { static QTextStream s(stderr); return s; }

constexpr const char* kUsage =
    "Usage:\n"
    "  qtmesh marketplace list [--category C] [--query Q] [--page N] [--json]\n"
    "  qtmesh marketplace info <owner>/<slug> [--json]\n"
    "  qtmesh marketplace download <owner>/<slug> [--file NAME_OR_ID] [-o DIR]\n"
    "                              [--api-key TOKEN] [--json]\n"
    "\n"
    "Browsing the QtMesh Cloud marketplace needs no account. Downloading needs\n"
    "`qtmesh cloud login` (or --api-key). The licence travels with the files in\n"
    "ATTRIBUTION.json. Override the API with QTMESH_API_BASE.\n";

QJsonObject listingJson(const MarketplaceClient::Listing& l)
{
    QJsonObject o;
    o.insert(QStringLiteral("owner"), l.ownerSlug);
    o.insert(QStringLiteral("slug"), l.slug);
    o.insert(QStringLiteral("title"), l.title);
    o.insert(QStringLiteral("category"), l.category);
    o.insert(QStringLiteral("license"), l.license);
    o.insert(QStringLiteral("licenseLabel"), l.licenseLabel);
    o.insert(QStringLiteral("curated"), l.curated);
    o.insert(QStringLiteral("formats"), QJsonArray::fromStringList(l.formats));
    o.insert(QStringLiteral("sizeBytes"), static_cast<double>(l.totalSizeBytes));
    o.insert(QStringLiteral("url"), MarketplaceClient::listingUrl(l.ownerSlug, l.slug));
    if (!l.qualityGrade.isEmpty())
        o.insert(QStringLiteral("qualityGrade"), l.qualityGrade);
    return o;
}

bool splitRef(const QString& ref, QString* owner, QString* slug)
{
    const int slash = ref.indexOf(QLatin1Char('/'));
    if (slash <= 0 || slash == ref.size() - 1)
        return false;
    *owner = ref.left(slash).trimmed();
    *slug = ref.mid(slash + 1).trimmed();
    return !owner->isEmpty() && !slug->isEmpty() && !slug->contains(QLatin1Char('/'));
}

int usageError(const QString& message)
{
    err() << message << "\n\n" << kUsage;
    err().flush();
    return 2;
}

int cmdList(const QStringList& args)
{
    QString category, query;
    int page = 1;
    bool json = false;
    for (int i = 0; i < args.size(); ++i) {
        const QString& a = args.at(i);
        if (a == QLatin1String("--category") && i + 1 < args.size())
            category = args.at(++i);
        else if (a == QLatin1String("--query") && i + 1 < args.size())
            query = args.at(++i);
        else if (a == QLatin1String("--page") && i + 1 < args.size())
            page = args.at(++i).toInt();
        else if (a == QLatin1String("--json"))
            json = true;
        else
            return usageError(QStringLiteral("unknown option: %1").arg(a));
    }
    if (page < 1)
        return usageError(QStringLiteral("--page must be >= 1"));

    const auto result = MarketplaceClient::fetchListings(category, query, page);
    if (!result.ok) {
        err() << "marketplace list failed: " << result.errorString << "\n";
        err().flush();
        return 1;
    }
    if (json) {
        QJsonArray arr;
        for (const auto& l : result.listings)
            arr.append(listingJson(l));
        QJsonObject root;
        root.insert(QStringLiteral("listings"), arr);
        root.insert(QStringLiteral("page"), result.page);
        root.insert(QStringLiteral("hasMore"), result.hasMore);
        root.insert(QStringLiteral("categories"), QJsonArray::fromStringList(result.categories));
        out() << QJsonDocument(root).toJson(QJsonDocument::Indented);
    } else {
        for (const auto& l : result.listings) {
            out() << l.ownerSlug << '/' << l.slug << "  " << l.title << "  ["
                  << l.licenseLabel << "; " << l.formats.join(QLatin1Char(','))
                  << (l.curated ? "; curated" : "") << "]\n";
        }
        if (result.listings.isEmpty())
            out() << "No assets found.\n";
        else if (result.hasMore)
            out() << "(more: --page " << (result.page + 1) << ")\n";
    }
    out().flush();
    return 0;
}

int cmdInfo(const QStringList& args)
{
    QString ref;
    bool json = false;
    for (const QString& a : args) {
        if (a == QLatin1String("--json"))
            json = true;
        else if (!a.startsWith(QLatin1Char('-')) && ref.isEmpty())
            ref = a;
        else
            return usageError(QStringLiteral("unknown option: %1").arg(a));
    }
    QString owner, slug;
    if (!splitRef(ref, &owner, &slug))
        return usageError(QStringLiteral("expected <owner>/<slug>"));

    const auto detail = MarketplaceClient::fetchListing(owner, slug);
    if (!detail.ok) {
        err() << "marketplace info failed: " << detail.errorString << "\n";
        err().flush();
        return 1;
    }
    const auto& l = detail.listing;
    if (json) {
        QJsonObject o = listingJson(l);
        o.insert(QStringLiteral("description"), l.description);
        o.insert(QStringLiteral("notice"), MarketplaceClient::attributionNotice(l));
        QJsonArray files;
        for (const auto& f : detail.files) {
            QJsonObject fo;
            fo.insert(QStringLiteral("id"), f.id);
            fo.insert(QStringLiteral("name"), f.name);
            fo.insert(QStringLiteral("role"), f.role);
            fo.insert(QStringLiteral("sizeBytes"), static_cast<double>(f.sizeBytes));
            if (f.triangles >= 0)
                fo.insert(QStringLiteral("triangles"), f.triangles);
            files.append(fo);
        }
        o.insert(QStringLiteral("files"), files);
        out() << QJsonDocument(o).toJson(QJsonDocument::Indented);
    } else {
        out() << l.title << "\nby " << (l.ownerName.isEmpty() ? l.ownerSlug : l.ownerName)
              << "\n" << MarketplaceClient::attributionNotice(l) << "\n\n"
              << l.description << "\n\nFiles:\n";
        for (const auto& f : detail.files) {
            out() << "  " << f.id << "  " << f.name << "  [" << f.role << ", "
                  << MarketplaceClient::formatSize(f.sizeBytes);
            if (f.triangles >= 0)
                out() << ", " << f.triangles << " tris";
            out() << "]\n";
        }
    }
    out().flush();
    return 0;
}

struct DownloadArgs {
    QString ref, fileSel, dest, apiKey;
    bool json = false;
    QString error;
};

DownloadArgs parseDownloadArgs(const QStringList& args)
{
    DownloadArgs d;
    QString& ref = d.ref; QString& fileSel = d.fileSel; QString& dest = d.dest;
    QString& apiKey = d.apiKey; bool& json = d.json;
    for (int i = 0; i < args.size(); ++i) {
        const QString& a = args.at(i);
        if (a == QLatin1String("--file") && i + 1 < args.size())
            fileSel = args.at(++i);
        else if ((a == QLatin1String("-o") || a == QLatin1String("--output")) && i + 1 < args.size())
            dest = args.at(++i);
        else if (a == QLatin1String("--api-key") && i + 1 < args.size())
            apiKey = args.at(++i);
        else if (a == QLatin1String("--json"))
            json = true;
        else if (!a.startsWith(QLatin1Char('-')) && ref.isEmpty())
            ref = a;
        else {
            d.error = QStringLiteral("unknown option: %1").arg(a);
            break;
        }
    }
    return d;
}

QString pickFileId(const MarketplaceClient::DetailResult& detail, const QString& fileSel)
{
    if (fileSel.isEmpty()) {
        const auto candidates = MarketplaceClient::importableFiles(detail.files);
        return candidates.isEmpty() ? QString() : candidates.first().id;
    }
    QString fileId;
    for (const auto& f : detail.files) {
        if (f.id == fileSel || f.name.compare(fileSel, Qt::CaseInsensitive) == 0)
            fileId = f.id;
    }
    return fileId;
}

int cmdDownload(const QStringList& args)
{
    const DownloadArgs parsed = parseDownloadArgs(args);
    if (!parsed.error.isEmpty())
        return usageError(parsed.error);
    const QString& ref = parsed.ref;
    const QString& fileSel = parsed.fileSel;
    const QString& dest = parsed.dest;
    const QString& apiKey = parsed.apiKey;
    const bool json = parsed.json;
    QString owner, slug;
    if (!splitRef(ref, &owner, &slug))
        return usageError(QStringLiteral("expected <owner>/<slug>"));

    const QString token = apiKey.trimmed().isEmpty()
        ? CloudCredentialStore::loadSession().token : apiKey.trimmed();
    if (token.isEmpty()) {
        err() << "Sign in first: qtmesh cloud login (downloads are login-gated).\n";
        err().flush();
        return 1;
    }

    const auto detail = MarketplaceClient::fetchListing(owner, slug);
    if (!detail.ok) {
        err() << "marketplace download failed: " << detail.errorString << "\n";
        err().flush();
        return 1;
    }

    // --file takes a file id or a name; default = the first importable file.
    const QString fileId = pickFileId(detail, fileSel);
    if (fileId.isEmpty()) {
        err() << (fileSel.isEmpty() ? "This listing has no importable model file.\n"
                                    : "No such file in this listing (use `marketplace info`).\n");
        err().flush();
        return 1;
    }

    const auto result = MarketplaceClient::downloadAsset(
        token, detail, fileId, dest,
        [](int current, int total, const QString& name) {
            err() << "[" << current << "/" << total << "] " << name << "\n";
            err().flush();
        });
    if (!result.ok) {
        err() << (result.needsSignIn ? "Not signed in or session expired: qtmesh cloud login\n"
                                     : "marketplace download failed: ")
              << (result.needsSignIn ? QString() : result.errorString + QLatin1Char('\n'));
        err().flush();
        return 1;
    }
    if (json) {
        QJsonObject o;
        o.insert(QStringLiteral("file"), result.localMainFile);
        o.insert(QStringLiteral("directory"), result.directory);
        o.insert(QStringLiteral("notice"), MarketplaceClient::attributionNotice(detail.listing));
        out() << QJsonDocument(o).toJson(QJsonDocument::Indented);
    } else {
        out() << result.localMainFile << "\n"
              << MarketplaceClient::attributionNotice(detail.listing) << "\n";
    }
    out().flush();
    return 0;
}

} // namespace

int MarketplaceCLI::run(int argc, char* argv[])
{
    QStringList args;
    for (int i = 2; i < argc; ++i)
        args << QString::fromUtf8(argv[i]);
    // Global flags the dispatcher leaves in argv.
    args.removeAll(QStringLiteral("--cli"));
    args.removeAll(QStringLiteral("--no-telemetry"));
    args.removeAll(QStringLiteral("--verbose"));

    if (args.isEmpty() || args.first() == QLatin1String("--help") || args.first() == QLatin1String("-h")) {
        (args.isEmpty() ? err() : out()) << kUsage;
        out().flush();
        err().flush();
        return args.isEmpty() ? 2 : 0;
    }
    const QString sub = args.takeFirst();
    SentryReporter::addBreadcrumb(QStringLiteral("cloud.marketplace.cli"), sub);
    if (sub == QLatin1String("list"))
        return cmdList(args);
    if (sub == QLatin1String("info"))
        return cmdInfo(args);
    if (sub == QLatin1String("download"))
        return cmdDownload(args);
    return usageError(QStringLiteral("unknown marketplace command: %1").arg(sub));
}
