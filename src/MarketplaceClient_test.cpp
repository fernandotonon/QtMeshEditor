#include "MarketplaceClient.h"
#include "MarketplaceController.h"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

namespace {

QByteArray listingsBody()
{
    return R"({
      "listings":[
        {"id":"1","slug":"crate","title":"Crate","description":"A crate","category":"props",
         "tags":["wood"],"license":"cc-by","licenseLabel":"CC BY 4.0","ownerSlug":"ann",
         "ownerName":"Ann","formats":["GLB","PNG"],"totalSizeBytes":2048,"fileCount":3,
         "curated":true,"hasThumbnail":true,"quality":{"grade":"A","score":93}},
        {"id":"2","slug":"","title":"No slug","ownerSlug":"ann"},
        {"id":"3","slug":"free","title":"Free","license":"cc0","ownerSlug":"bob","isFree":true}
      ],
      "page":2,"hasMore":true,"categories":["props","vehicles"]
    })";
}

QByteArray detailBody()
{
    return R"({"listing":{
      "id":"1","slug":"crate","title":"Crate","license":"cc-by","licenseLabel":"CC BY 4.0",
      "ownerSlug":"ann","ownerName":"Ann","category":"props","quality":null,
      "files":[
        {"id":"f-readme","name":"readme.md","originalName":"README.md","role":"metadata",
         "extension":"md","sizeBytes":10,"uploadState":"complete"},
        {"id":"f-model","name":"crate.glb","originalName":"crate.glb","role":"model",
         "extension":"glb","sizeBytes":100,"uploadState":"complete",
         "datasheet":{"triangles":1200,"vertices":900}},
        {"id":"f-tex","name":"crate.png","originalName":"textures/crate.png","role":"texture",
         "extension":"png","sizeBytes":50,"uploadState":"complete"},
        {"id":"f-mat","name":"crate.material","originalName":"crate.material","role":"material",
         "extension":"material","sizeBytes":5,"uploadState":"complete"},
        {"id":"f-pending","name":"late.glb","originalName":"late.glb","role":"model",
         "extension":"glb","sizeBytes":9,"uploadState":"pending"}
      ]}})";
}

/// Tiny HTTP server living in the test thread: the client's QEventLoop pumps it.
class MockMarketplace {
public:
    bool listen()
    {
        QObject::connect(&server, &QTcpServer::newConnection, [this]() {
            QTcpSocket* s = server.nextPendingConnection();
            QObject::connect(s, &QTcpSocket::readyRead, s, [this, s]() { handle(s); });
        });
        return server.listen(QHostAddress::LocalHost, 0);
    }
    QString baseUrl() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()); }

    QTcpServer server;
    QStringList paths;
    QByteArray lastAuth;
    bool rejectDownloads = false;

private:
    void respond(QTcpSocket* s, int status, const QByteArray& body, const char* type = "application/json")
    {
        QByteArray r = "HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Type: " + type
            + "\r\nContent-Length: " + QByteArray::number(body.size())
            + "\r\nConnection: close\r\n\r\n" + body;
        s->write(r);
        s->flush();
        s->disconnectFromHost();
    }
    void handle(QTcpSocket* s)
    {
        const QByteArray raw = s->readAll();
        const QString line = QString::fromUtf8(raw.split('\n').first()).trimmed();
        const QString path = line.section(QLatin1Char(' '), 1, 1);
        paths << path;
        lastAuth.clear();
        for (const QByteArray& h : raw.split('\n')) {
            if (h.toLower().startsWith("authorization:"))
                lastAuth = h.mid(14).trimmed();
        }
        if (path.contains(QStringLiteral("/download/"))) {
            if (rejectDownloads || lastAuth.isEmpty()) {
                respond(s, 401, R"({"error":"Sign in to download marketplace assets"})");
                return;
            }
            respond(s, 200, "BYTES:" + path.section(QLatin1Char('/'), -1).toUtf8(),
                    "application/octet-stream");
        } else if (path.startsWith(QStringLiteral("/v1/marketplace/listings/ann/crate"))) {
            respond(s, 200, detailBody());
        } else if (path.startsWith(QStringLiteral("/v1/marketplace/listings/ann/missing"))) {
            respond(s, 404, R"({"error":"Not Found"})");
        } else if (path.startsWith(QStringLiteral("/v1/marketplace/listings"))) {
            respond(s, 200, listingsBody());
        } else {
            respond(s, 404, "{}");
        }
    }
};

class EnvGuard {
public:
    explicit EnvGuard(const QByteArray& value) { qputenv("QTMESH_API_BASE", value); }
    ~EnvGuard() { qunsetenv("QTMESH_API_BASE"); }
};

} // namespace

TEST(MarketplaceClient, ParsesListingsAndSkipsUnaddressableOnes)
{
    const auto r = MarketplaceClient::parseListings(listingsBody());
    ASSERT_TRUE(r.ok);
    ASSERT_EQ(r.listings.size(), 2); // the slug-less entry has no endpoint
    EXPECT_EQ(r.listings[0].title, "Crate");
    EXPECT_EQ(r.listings[0].qualityGrade, "A");
    EXPECT_EQ(r.listings[0].qualityScore, 93);
    EXPECT_TRUE(r.listings[0].curated);
    EXPECT_EQ(r.listings[1].licenseLabel, "CC0"); // falls back to the id
    EXPECT_EQ(r.page, 2);
    EXPECT_TRUE(r.hasMore);
    EXPECT_EQ(r.categories, (QStringList{"props", "vehicles"}));
}

TEST(MarketplaceClient, RejectsMalformedResponses)
{
    EXPECT_FALSE(MarketplaceClient::parseListings("not json").ok);
    EXPECT_FALSE(MarketplaceClient::parseListings("{}").ok);
    EXPECT_FALSE(MarketplaceClient::parseDetail("{}").ok);
}

TEST(MarketplaceClient, DetailKeepsOnlyCompleteFilesAndDatasheet)
{
    const auto d = MarketplaceClient::parseDetail(detailBody());
    ASSERT_TRUE(d.ok);
    EXPECT_EQ(d.files.size(), 4); // the pending upload is not downloadable
    EXPECT_EQ(d.listing.qualityScore, -1);
    const auto model = std::find_if(d.files.begin(), d.files.end(),
                                    [](const auto& f) { return f.id == "f-model"; });
    ASSERT_NE(model, d.files.end());
    EXPECT_EQ(model->triangles, 1200);
}

TEST(MarketplaceClient, OnlyModelFilesAreOfferedForImport)
{
    const auto d = MarketplaceClient::parseDetail(detailBody());
    const auto files = MarketplaceClient::importableFiles(d.files);
    ASSERT_EQ(files.size(), 1);
    EXPECT_EQ(files[0].id, "f-model");
}

TEST(MarketplaceClient, FetchListIncludesTexturesButNotDocumentation)
{
    const auto d = MarketplaceClient::parseDetail(detailBody());
    EXPECT_EQ(MarketplaceClient::filesToFetch(d.files, "f-model"),
              (QStringList{"f-model", "f-mat", "f-tex"}));
    EXPECT_TRUE(MarketplaceClient::filesToFetch(d.files, "nope").isEmpty());
}

namespace {
QByteArray makeGlb(const QByteArray& json)
{
    QByteArray padded = json;
    while (padded.size() % 4) padded.append(' ');
    const auto le32 = [](quint32 v) {
        QByteArray b(4, 0);
        for (int i = 0; i < 4; ++i) b[i] = char((v >> (8 * i)) & 0xff);
        return b;
    };
    QByteArray out = "glTF" + le32(2) + le32(quint32(20 + padded.size()));
    out += le32(quint32(padded.size())) + "JSON" + padded;
    return out;
}
} // namespace

TEST(MarketplaceClient, ReferencedNamesComeFromTheModelItself)
{
    // The live pack's GLBs point at textures by name instead of embedding them.
    const QByteArray glb = makeGlb(R"({"images":[{"uri":"tex_diffuse.png"},
        {"uri":"sub/dir/Tex%20Normal.png"},{"uri":"data:image/png;base64,AAAA"},
        {"bufferView":3,"mimeType":"image/png"}],"buffers":[{"uri":"mesh.bin"},{"byteLength":4}]})");
    EXPECT_EQ(MarketplaceClient::referencedFileNames(glb, "glb"),
              (QStringList{"tex_diffuse.png", "Tex Normal.png", "mesh.bin"}));
    EXPECT_TRUE(MarketplaceClient::referencedFileNames("not a glb at all....", "glb").isEmpty());

    const QByteArray mat = "material m { texture_unit { texture a_diffuse.png 10 }\n"
                           " texture_unit { texture C:\\\\x\\\\b_normal.PNG } }";
    EXPECT_EQ(MarketplaceClient::referencedFileNames(mat, "material"),
              (QStringList{"a_diffuse.png", "b_normal.PNG"}));
}

TEST(MarketplaceClient, ReferencedNamesPullTheirListingFilesOnly)
{
    const auto d = MarketplaceClient::parseDetail(R"({"listing":{"id":"1","slug":"p","ownerSlug":"o",
      "files":[
       {"id":"m","name":"door.glb","role":"model","extension":"glb","sizeBytes":1},
       {"id":"t1","name":"qtmesh_gen3d_7_diffuse.png","role":"texture","extension":"png","sizeBytes":1},
       {"id":"t2","name":"qtmesh_gen3d_8_diffuse.png","role":"texture","extension":"png","sizeBytes":1},
       {"id":"o","name":"other.glb","role":"model","extension":"glb","sizeBytes":1}]}})");
    ASSERT_TRUE(d.ok);
    EXPECT_EQ(MarketplaceClient::idsForNames(d.files, {"QTMESH_GEN3D_7_DIFFUSE.PNG", "other.glb"}, {}),
              (QStringList{"t1"}));  // case-insensitive; never pulls another model
    EXPECT_TRUE(MarketplaceClient::idsForNames(d.files, {"qtmesh_gen3d_7_diffuse.png"}, {"t1"}).isEmpty());
}

TEST(MarketplaceClient, PackListingsOnlyFetchTheModelsOwnFiles)
{
    // Shape of the live "doors & gates" pack: many GLBs, one .material each,
    // and a shared pool of textures with unrelated names.
    const auto d = MarketplaceClient::parseDetail(R"({"listing":{"id":"1","slug":"p","ownerSlug":"o",
      "files":[
       {"id":"a","name":"dock_shutter.glb","role":"model","extension":"glb","sizeBytes":1},
       {"id":"at","name":"dock_shutter_trim.glb","role":"model","extension":"glb","sizeBytes":1},
       {"id":"am","name":"dock_shutter.material","role":"material","extension":"material","sizeBytes":1},
       {"id":"b","name":"elevator.glb","role":"model","extension":"glb","sizeBytes":1},
       {"id":"bm","name":"elevator.material","role":"material","extension":"material","sizeBytes":1},
       {"id":"t1","name":"qtmesh_gen3d_1_diffuse.png","role":"texture","extension":"png","sizeBytes":1},
       {"id":"t2","name":"qtmesh_gen3d_2_diffuse.png","role":"texture","extension":"png","sizeBytes":1}]}})");
    ASSERT_TRUE(d.ok);
    // The GLB embeds its textures, so the unrelated pool is skipped.
    EXPECT_EQ(MarketplaceClient::filesToFetch(d.files, "a"), (QStringList{"a", "am"}));
    // The trim variant shares the base model's material.
    EXPECT_EQ(MarketplaceClient::filesToFetch(d.files, "at"), (QStringList{"at", "am"}));
    EXPECT_EQ(MarketplaceClient::filesToFetch(d.files, "b"), (QStringList{"b", "bm"}));
}

TEST(MarketplaceClient, MultiFileFormatsFallBackToEveryTexture)
{
    const auto d = MarketplaceClient::parseDetail(R"({"listing":{"id":"1","slug":"p","ownerSlug":"o",
      "files":[
       {"id":"m","name":"rock.obj","role":"model","extension":"obj","sizeBytes":1},
       {"id":"t1","name":"stone_albedo.png","role":"texture","extension":"png","sizeBytes":1},
       {"id":"t2","name":"stone_normal.png","role":"texture","extension":"png","sizeBytes":1}]}})");
    // An OBJ cannot embed its maps and nothing matches its name: take them all.
    EXPECT_EQ(MarketplaceClient::filesToFetch(d.files, "m"), (QStringList{"m", "t1", "t2"}));
}

TEST(MarketplaceClient, StemMatchingRespectsWordBoundaries)
{
    const auto d = MarketplaceClient::parseDetail(R"({"listing":{"id":"1","slug":"p","ownerSlug":"o",
      "files":[
       {"id":"m","name":"door.glb","role":"model","extension":"glb","sizeBytes":1},
       {"id":"x","name":"doorway.material","role":"material","extension":"material","sizeBytes":1},
       {"id":"y","name":"door.material","role":"material","extension":"material","sizeBytes":1}]}})");
    EXPECT_EQ(MarketplaceClient::filesToFetch(d.files, "m"), (QStringList{"m", "y"}));
}

TEST(MarketplaceClient, CachePathsCannotEscapeTheRoot)
{
    const QString dir = MarketplaceClient::cacheDirFor("../..", "a/b\\c", "/cache");
    EXPECT_TRUE(dir.startsWith("/cache/"));
    EXPECT_FALSE(dir.contains(".."));
    EXPECT_EQ(MarketplaceClient::safeFileName("../../etc/passwd"), "passwd");
    EXPECT_EQ(MarketplaceClient::safeFileName("C:\\x\\y.glb"), "y.glb");
    EXPECT_EQ(MarketplaceClient::safeFileName(".."), "asset.bin");
    EXPECT_EQ(MarketplaceClient::safeRelativePath("textures/a.png"), "textures/a.png");
    EXPECT_EQ(MarketplaceClient::safeRelativePath("../../etc/passwd"), "etc/passwd");
    EXPECT_EQ(MarketplaceClient::safeRelativePath("C:\\x\\y.glb"), "C/x/y.glb");
    EXPECT_EQ(MarketplaceClient::safeRelativePath(".."), "asset.bin");
}

TEST(MarketplaceClient, AttributionNoticeFollowsTheLicense)
{
    MarketplaceClient::Listing l;
    l.title = "Crate";
    l.ownerSlug = "ann";
    l.slug = "crate";
    l.ownerName = "Ann";
    l.license = "cc-by";
    l.licenseLabel = "CC BY 4.0";
    EXPECT_TRUE(MarketplaceClient::attributionNotice(l).contains("Credit required"));
    EXPECT_TRUE(MarketplaceClient::attributionNotice(l).contains("by Ann"));
    l.license = "cc0";
    EXPECT_TRUE(MarketplaceClient::attributionNotice(l).contains("No attribution required"));
    EXPECT_EQ(MarketplaceClient::attributionJson(l).value("schema").toString(),
              "qtmesh-marketplace-attribution-v1");
}

TEST(MarketplaceClient, UrlsAreEncoded)
{
    EXPECT_EQ(MarketplaceClient::listingUrl("a b", "c"), "https://qtmesh.dev/marketplace/a%20b/c");
    EXPECT_TRUE(MarketplaceClient::downloadUrl("o", "s", "id/../x").contains("%2F"));
}

TEST(MarketplaceClient, FetchesListingsWithFilters)
{
    MockMarketplace mock;
    ASSERT_TRUE(mock.listen());
    EnvGuard env(mock.baseUrl().toUtf8());
    const auto r = MarketplaceClient::fetchListings("props", " crate ", 2, 10);
    ASSERT_TRUE(r.ok) << r.errorString.toStdString();
    ASSERT_EQ(mock.paths.size(), 1);
    EXPECT_TRUE(mock.paths[0].contains("category=props"));
    EXPECT_TRUE(mock.paths[0].contains("q=crate"));
    EXPECT_TRUE(mock.paths[0].contains("page=2"));
    EXPECT_TRUE(mock.lastAuth.isEmpty()); // browsing is anonymous
}

TEST(MarketplaceClient, ReportsServerErrorsFromTheBody)
{
    MockMarketplace mock;
    ASSERT_TRUE(mock.listen());
    EnvGuard env(mock.baseUrl().toUtf8());
    const auto d = MarketplaceClient::fetchListing("ann", "missing");
    EXPECT_FALSE(d.ok);
    EXPECT_EQ(d.errorString, "Not Found");
}

TEST(MarketplaceClient, DownloadWritesFilesAndAttributionSidecar)
{
    MockMarketplace mock;
    ASSERT_TRUE(mock.listen());
    EnvGuard env(mock.baseUrl().toUtf8());
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());

    const auto detail = MarketplaceClient::fetchListing("ann", "crate");
    ASSERT_TRUE(detail.ok);
    int lastCurrent = 0;
    const auto r = MarketplaceClient::downloadAsset(
        "tok", detail, "f-model", tmp.path(),
        [&](int cur, int, const QString&) { lastCurrent = cur; });
    ASSERT_TRUE(r.ok) << r.errorString.toStdString();
    EXPECT_EQ(lastCurrent, 3); // model + material + the stem-matching texture
    EXPECT_EQ(mock.lastAuth, QByteArray("Bearer tok"));
    EXPECT_TRUE(r.localMainFile.endsWith("crate.glb"));

    QFile main(r.localMainFile);
    ASSERT_TRUE(main.open(QIODevice::ReadOnly));
    EXPECT_EQ(main.readAll(), QByteArray("BYTES:f-model"));
    EXPECT_TRUE(QFile::exists(r.directory + "/textures/crate.png")); // listing subfolder kept
    EXPECT_TRUE(QFile::exists(r.directory + "/crate.material"));
    EXPECT_FALSE(QFile::exists(r.directory + "/README.md"));

    QFile side(r.directory + "/ATTRIBUTION.json");
    ASSERT_TRUE(side.open(QIODevice::ReadOnly));
    const auto o = QJsonDocument::fromJson(side.readAll()).object();
    EXPECT_EQ(o.value("license").toString(), "cc-by");
    EXPECT_EQ(o.value("author").toString(), "Ann");
}

TEST(MarketplaceClient, DownloadWithoutTokenNeedsSignInAndTouchesNothing)
{
    MockMarketplace mock;
    ASSERT_TRUE(mock.listen());
    EnvGuard env(mock.baseUrl().toUtf8());
    QTemporaryDir tmp;
    const auto detail = MarketplaceClient::fetchListing("ann", "crate");
    mock.paths.clear();
    const auto r = MarketplaceClient::downloadAsset("", detail, "f-model", tmp.path());
    EXPECT_FALSE(r.ok);
    EXPECT_TRUE(r.needsSignIn);
    EXPECT_TRUE(mock.paths.isEmpty());
    EXPECT_TRUE(QDir(tmp.path()).isEmpty());
}

TEST(MarketplaceClient, RejectedTokenLeavesNoPartialModel)
{
    MockMarketplace mock;
    ASSERT_TRUE(mock.listen());
    EnvGuard env(mock.baseUrl().toUtf8());
    QTemporaryDir tmp;
    const auto detail = MarketplaceClient::fetchListing("ann", "crate");
    mock.rejectDownloads = true;
    const auto r = MarketplaceClient::downloadAsset("expired", detail, "f-model", tmp.path());
    EXPECT_FALSE(r.ok);
    EXPECT_TRUE(r.needsSignIn);
    EXPECT_FALSE(QFile::exists(tmp.path() + "/ann/crate/crate.glb"));
}

TEST(MarketplaceController, MapsListingsForQml)
{
    const auto r = MarketplaceClient::parseListings(listingsBody());
    const QVariantMap m = MarketplaceController::listingToMap(r.listings.first());
    EXPECT_EQ(m.value("ownerName").toString(), "Ann");
    EXPECT_TRUE(m.value("thumbnail").toString().endsWith("/v1/marketplace/listings/ann/crate/thumbnail"));
    EXPECT_TRUE(m.value("notice").toString().contains("Credit required"));
    // No thumbnail -> empty url so QML shows the placeholder instead of a 404.
    EXPECT_TRUE(MarketplaceController::listingToMap(r.listings.last()).value("thumbnail").toString().isEmpty());
}
