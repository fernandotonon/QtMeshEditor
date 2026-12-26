#ifndef MARKETPLACE_CLIENT_H
#define MARKETPLACE_CLIENT_H

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

/// Client for the QtMesh Cloud asset marketplace (qtmesh-cloud#106, editor epic #934).
///
/// Browsing (`/v1/marketplace/listings`) is public, so the editor can show the
/// catalogue to anonymous users; only the file download needs a bearer token.
/// Like QtMeshCloudClient, the network calls are blocking and meant for a worker
/// thread. Parsing, file selection and the attribution sidecar are pure so they
/// are unit-tested without a server.
class MarketplaceClient {
public:
    MarketplaceClient() = delete;

    struct File {
        QString id;
        QString name;
        QString role;       ///< model | texture | material | sidecar | metadata | ...
        QString extension;  ///< lower case, no dot
        qint64 sizeBytes = 0;
        int triangles = -1; ///< from the QtMesh scan datasheet; -1 when unknown
        int vertices = -1;
    };

    struct Listing {
        QString id;
        QString slug;
        QString title;
        QString description;
        QString category;
        QStringList tags;
        QString license;       ///< id, e.g. "cc0", "cc-by"
        QString licenseLabel;  ///< human readable
        QString ownerSlug;
        QString ownerName;
        QStringList formats;
        qint64 totalSizeBytes = 0;
        int fileCount = 0;
        int downloadCount = 0;
        bool isFree = true;
        bool curated = false;
        bool hasThumbnail = false;
        QString qualityGrade;  ///< "QtMesh Certified" grade letter, empty when unscanned
        int qualityScore = -1;
    };

    struct ListingsResult {
        bool ok = false;
        int httpStatus = 0;
        QString errorString;
        QList<Listing> listings;
        int page = 1;
        bool hasMore = false;
        QStringList categories;
    };

    struct DetailResult {
        bool ok = false;
        int httpStatus = 0;
        QString errorString;
        Listing listing;
        QList<File> files;
    };

    struct DownloadResult {
        bool ok = false;
        bool needsSignIn = false;
        QString errorString;
        QString localMainFile;
        QString directory;
    };

    using ProgressFn = std::function<void(int current, int total, const QString& fileName)>;

    // --- network (blocking; call from a worker thread) -----------------------

    static ListingsResult fetchListings(const QString& category,
                                        const QString& query,
                                        int page = 1,
                                        int limit = 24,
                                        int timeoutMs = 20000);

    static DetailResult fetchListing(const QString& ownerSlug,
                                     const QString& slug,
                                     int timeoutMs = 20000);

    /// Downloads @p mainFileId plus its rendering companions into the cache
    /// folder of the listing and writes the attribution sidecar. @p token may
    /// be empty: the call then fails with `needsSignIn` (the server is the
    /// authority, nothing is cached before it answers).
    static DownloadResult downloadAsset(const QString& token,
                                        const DetailResult& detail,
                                        const QString& mainFileId,
                                        const QString& destRoot = QString(),
                                        const ProgressFn& progress = {},
                                        const std::atomic_bool* canceled = nullptr,
                                        int timeoutMs = 180000);

    // --- pure helpers ---------------------------------------------------------

    static Listing parseListing(const QJsonObject& object);
    static ListingsResult parseListings(const QByteArray& body);
    static DetailResult parseDetail(const QByteArray& body);

    /// Files that can be opened in the editor, best candidate first (the
    /// model-role files, largest scan datasheet first is NOT assumed: server order).
    static QList<File> importableFiles(const QList<File>& files);

    /// @p mainFileId followed by the texture/material/sidecar files it needs.
    static QStringList filesToFetch(const QList<File>& files, const QString& mainFileId);

    /// Names of the files a model / material points at: glTF `images[].uri` and
    /// `buffers[].uri` (a .glb does not have to embed its textures), and image
    /// names inside .material / .mtl text. Leaf names, no data: URIs.
    static QStringList referencedFileNames(const QByteArray& data, const QString& extension);

    /// Ids of listing files (texture/material/sidecar role) whose leaf name is
    /// one of @p names (case-insensitive) and not already in @p skipIds.
    static QStringList idsForNames(const QList<File>& files, const QStringList& names,
                                   const QStringList& skipIds);

    /// Cache folder `<root>/<owner>/<slug>`; slugs are sanitised so a hostile
    /// listing cannot write outside @p root.
    static QString cacheDirFor(const QString& ownerSlug, const QString& slug,
                               const QString& root = QString());
    static QString cacheRoot();

    /// A file name safe to join under a cache folder (no separators, no "..").
    static QString safeFileName(const QString& name);
    /// Listing path with "..", ".", drive colons and empty segments removed, so
    /// it stays under the cache directory but keeps its subfolders.
    static QString safeRelativePath(const QString& name);
    /// The listing file with this id, or nullptr.
    static const File* fileById(const QList<File>& files, const QString& id);
    /// Ids of companions the downloaded `file` (at `localPath`) refers to.
    static QStringList referencedIds(const QList<File>& files, const File& file,
                                     const QString& localPath, const QStringList& skipIds);

    /// License notice shown next to the download button.
    static QString attributionNotice(const Listing& listing);
    static QJsonObject attributionJson(const Listing& listing);

    static QString listingUrl(const QString& ownerSlug, const QString& slug);
    static QString thumbnailUrl(const QString& ownerSlug, const QString& slug);
    static QString downloadUrl(const QString& ownerSlug, const QString& slug,
                               const QString& fileId);

    static QString formatSize(qint64 bytes);
};

#endif // MARKETPLACE_CLIENT_H
