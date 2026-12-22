#include "MeshyPredictor.h"
#include "Trellis2Predictor.h"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTemporaryDir>
#ifdef QTMESH_UNIT_TESTS
#include "../MCPServer.h"
#include "../CanvasWorkflow.h"
#include "MeshGenController.h"
#include "MeshySettings.h"
#include <QSignalSpy>
#include <QTest>
#endif
#include <QHash>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUuid>

#include <memory>

namespace {

using Backend = MeshGenPredictor::Backend;
using Stage = MeshGenPredictor::Stage;
const QByteArray kGlb = QByteArray::fromHex(
    "676c544602000000300000001c0000004a534f4e7b226173736574223a7b2276657273696f6e223a22322e30227d7d20");

struct Request {
    QByteArray method;
    QByteArray path;
    QHash<QByteArray, QByteArray> headers;
    QByteArray body;
};

struct Reply {
    int status;
    QByteArray body;
    QByteArray headers = {};
};

class MeshyPredictorTest : public testing::Test {
protected:
    void SetUp() override
    {
        ASSERT_NE(QCoreApplication::instance(), nullptr);
        QCoreApplication::setOrganizationName(QStringLiteral("MeshyPredictorTest"));
        QCoreApplication::setApplicationName(QUuid::createUuid().toString(QUuid::WithoutBraces));
        QCoreApplication::setApplicationVersion(QStringLiteral("4.2.0-test"));
        qunsetenv("MESHY_API_KEY");
        qunsetenv("QTMESH_MESHY_API_BASE_URL");
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            auto* socket = server.nextPendingConnection();
            auto raw = std::make_shared<QByteArray>();
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket, raw] {
                raw->append(socket->readAll());
                const auto end = raw->indexOf("\r\n\r\n");
                if (end < 0) return;
                const auto lines = raw->left(end).split('\n');
                const auto start = lines.first().trimmed().split(' ');
                Request req{start.value(0), start.value(1), {}, {}};
                for (qsizetype i = 1; i < lines.size(); ++i) {
                    const auto colon = lines[i].indexOf(':');
                    if (colon > 0)
                        req.headers.insert(lines[i].left(colon).toLower(),
                                           lines[i].mid(colon + 1).trimmed());
                }
                const auto length = req.headers.value("content-length").toInt();
                if (raw->size() < end + 4 + length) return;
                req.body = raw->mid(end + 4, length);
                requests.append(req);
                const auto reply = replies.isEmpty() ? Reply{500, {}} : replies.takeFirst();
                socket->write("HTTP/1.1 " + QByteArray::number(reply.status) + " Response\r\n"
                    "Content-Length: " + QByteArray::number(reply.body.size()) +
                    "\r\n" + reply.headers + "Connection: close\r\n\r\n" + reply.body);
                socket->disconnectFromHost();
            });
        });
        ASSERT_TRUE(server.listen(QHostAddress::LocalHost));
        opts.backend = Backend::Meshy;
        opts.meshyBaseUrl = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
        opts.meshyApiKey = QStringLiteral("test-only-key");
        opts.meshyPollIntervalMs = 0;
        opts.meshyTimeoutMs = 2000;
        image.fill(Qt::blue);
    }

    void TearDown() override
    {
        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        QCoreApplication::setApplicationVersion(version);
        if (envKey.isNull()) qunsetenv("MESHY_API_KEY");
        else qputenv("MESHY_API_KEY", envKey);
        if (envBase.isNull()) qunsetenv("QTMESH_MESHY_API_BASE_URL");
        else qputenv("QTMESH_MESHY_API_BASE_URL", envBase);
    }

    void queueSuccess()
    {
        const QString asset = opts.meshyBaseUrl + QStringLiteral("/asset.glb?signature=test");
        replies.append({200, QStringLiteral(R"({"status":"SUCCEEDED","progress":100,"output":{"model_urls":{"glb":"%1"}}})")
                             .arg(asset).toUtf8()});
        replies.append({200, kGlb});
    }

    QTcpServer server;
    QList<Request> requests;
    QList<Reply> replies;
    MeshGenPredictor::Options opts;
    QImage image{64, 64, QImage::Format_RGB32};
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    const QString version = QCoreApplication::applicationVersion();
    const QByteArray envKey = qgetenv("MESHY_API_KEY");
    const QByteArray envBase = qgetenv("QTMESH_MESHY_API_BASE_URL");
};

TEST_F(MeshyPredictorTest, MissingApiKeyDoesNotSendRequest)
{
    opts.meshyApiKey.clear();
    const auto result = MeshyPredictor::predict(image, opts);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.contains("MESHY_API_KEY"));
    EXPECT_TRUE(requests.isEmpty());
}

TEST_F(MeshyPredictorTest, EmptyImageDoesNotSendRequest)
{
    const auto result = MeshyPredictor::predict({}, opts);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.contains("input image is empty"));
    EXPECT_TRUE(requests.isEmpty());
}

TEST_F(MeshyPredictorTest, PredictorDispatchCreatesPollsAndDownloadsGlb)
{
    qputenv("MESHY_API_KEY", "unused-env-key");
    qputenv("QTMESH_MESHY_API_BASE_URL", "http://127.0.0.1:1");
    opts.targetTriangles = 12000;
    replies = {
        {201, R"({"id":"task-123","status":"PENDING","progress":0})"},
        {200, R"({"status":"PENDING","progress":0})"},
        {200, R"({"status":"IN_PROGRESS","progress":42})"},
    };
    queueSuccess();
    QList<int> progress;
    const auto result = MeshGenPredictor::predict(image, {}, {}, opts,
        [&progress](Stage stage, int done, int total) {
            EXPECT_EQ(stage, Stage::Remote);
            if (total > 0) progress.append(done);
            return true;
        });

    ASSERT_TRUE(result.ok) << result.error.toStdString();
    EXPECT_EQ(result.meshyTaskId, QStringLiteral("task-123"));
    EXPECT_EQ(result.glbData, kGlb);
    EXPECT_TRUE(result.positions.empty());
    ASSERT_TRUE(progress.contains(42));
    EXPECT_EQ(progress.last(), 100);
    ASSERT_EQ(requests.size(), 5);
    EXPECT_EQ(requests.first().method, "POST");
    EXPECT_EQ(requests.first().path, "/openapi/v2/image-to-3d");
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(requests[i].headers.value("authorization"), "Bearer test-only-key");
        EXPECT_EQ(requests[i].headers.value("user-agent"), "QtMeshEditor/4.2.0-test");
        if (i > 0) {
            EXPECT_EQ(requests[i].method, "GET");
            EXPECT_EQ(requests[i].path, "/openapi/v2/tasks/task-123");
        }
    }
    EXPECT_EQ(requests.last().path, "/asset.glb?signature=test");
    EXPECT_EQ(requests.last().method, "GET");
    EXPECT_FALSE(requests.last().headers.contains("authorization"));
    const auto body = QJsonDocument::fromJson(requests.first().body).object();
    EXPECT_EQ(body.value("ai_model").toString(), QStringLiteral("latest"));
    EXPECT_TRUE(body.value("should_texture").toBool());
    EXPECT_EQ(body.value("texture_model").toString(), QStringLiteral("meshy-7"));
    EXPECT_TRUE(body.value("should_remesh").toBool());
    EXPECT_EQ(body.value("target_polycount").toInt(), 12000);
    const QByteArray dataUri = body.value("image_url").toString().toLatin1();
    const QByteArray prefix = "data:image/png;base64,";
    ASSERT_TRUE(dataUri.startsWith(prefix));
    const QImage sent = QImage::fromData(QByteArray::fromBase64(dataUri.mid(prefix.size())), "PNG");
    EXPECT_EQ(sent, image);
}

TEST_F(MeshyPredictorTest, MeshOnlyUsesEnvUrlAndKeyBeforeSettings)
{
    qputenv("QTMESH_MESHY_API_BASE_URL", opts.meshyBaseUrl.toUtf8());
    qputenv("MESHY_API_KEY", "env-test-only-key");
    QSettings().setValue(QStringLiteral("ai/meshyApiKey"), QStringLiteral("settings-test-only-key"));
    QCoreApplication::setApplicationVersion(QString());
    opts.meshyApiKey.clear();
    opts.meshyBaseUrl.clear();
    opts.vertexColor = false;
    replies = {{401, {}}};
    const auto result = MeshyPredictor::predict(image, opts);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.contains("HTTP 401"));
    ASSERT_EQ(requests.size(), 1);
    EXPECT_EQ(requests.first().headers.value("authorization"), "Bearer env-test-only-key");
#ifdef QTMESHEDITOR_VERSION
    EXPECT_EQ(requests.first().headers.value("user-agent"), "QtMeshEditor/" QTMESHEDITOR_VERSION);
#else
    EXPECT_EQ(requests.first().headers.value("user-agent"), "QtMeshEditor");
#endif
    const auto body = QJsonDocument::fromJson(requests.first().body).object();
    EXPECT_TRUE(body.value("should_texture").isBool());
    EXPECT_FALSE(body.value("should_texture").toBool());
    EXPECT_FALSE(body.contains("texture_model"));
    EXPECT_FALSE(body.contains("target_polycount"));
}

TEST_F(MeshyPredictorTest, SettingsKeyAndTerminalStatuses)
{
    QSettings().setValue(QStringLiteral("ai/meshyApiKey"), QStringLiteral("settings-test-only-key"));
    opts.meshyApiKey.clear();
    for (const QByteArray status : {QByteArray("FAILED"), QByteArray("CANCELED")}) {
        replies = {
            {201, R"({"id":"task-123","status":"PENDING"})"},
            {200, "{\"status\":\"" + status + "\"}"},
        };
        const auto result = MeshyPredictor::predict(image, opts);
        EXPECT_FALSE(result.ok);
        EXPECT_TRUE(result.error.contains(QString::fromLatin1(status)));
        EXPECT_EQ(result.meshyTaskId, QStringLiteral("task-123"));
        EXPECT_TRUE(result.glbData.isEmpty());
    }
    ASSERT_EQ(requests.size(), 4);
    EXPECT_EQ(requests.first().headers.value("authorization"), "Bearer settings-test-only-key");
}

TEST_F(MeshyPredictorTest, CanCancelFromProgressBeforeAnyFurtherPollOrDownload)
{
    replies = {
        {201, R"({"id":"task-123","status":"PENDING"})"},
        {200, R"({"status":"IN_PROGRESS","progress":42})"},
    };
    const auto result = MeshyPredictor::predict(image, opts,
        [](Stage, int done, int) { return done < 42; });
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.error, QStringLiteral("cancelled"));
    EXPECT_EQ(requests.size(), 2);
}

TEST_F(MeshyPredictorTest, RateLimitedPollWaitsAndRetriesOnlyTheGet)
{
    opts.meshyTimeoutMs = 5000;
    QStringList submitted;
    opts.meshyTaskCreated = [&](const QString& id) {
        EXPECT_EQ(requests.size(), 1);
        submitted.append(id);
    };
    replies = {
        {202, R"({"id":"task-123","status":"PENDING"})"},
        {429, "slow down", "Retry-After: 1\r\n"},
    };
    queueSuccess();
    QElapsedTimer elapsed;
    elapsed.start();
    const auto result = MeshyPredictor::predict(image, opts);
    ASSERT_TRUE(result.ok) << result.error.toStdString();
    EXPECT_EQ(submitted, QStringList{QStringLiteral("task-123")});
    EXPECT_GE(elapsed.elapsed(), 1000);
    ASSERT_EQ(requests.size(), 4);
    EXPECT_EQ(requests[0].method, "POST");
    for (int i : {1, 2}) {
        EXPECT_EQ(requests[i].method, "GET");
        EXPECT_EQ(requests[i].path, "/openapi/v2/tasks/task-123");
    }
    EXPECT_EQ(result.glbData, kGlb);
}

TEST_F(MeshyPredictorTest, RetryDelayCannotExtendTheOriginalDeadline)
{
    opts.meshyTimeoutMs = 500;
    replies = {
        {202, R"({"id":"task-123","status":"PENDING"})"},
        {429, {}, "Retry-After: 60\r\n"},
    };
    const auto result = MeshyPredictor::predict(image, opts);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.contains("timed out"));
    EXPECT_EQ(result.meshyTaskId, QStringLiteral("task-123"));
    EXPECT_EQ(requests.size(), 2);
}

TEST_F(MeshyPredictorTest, NeverReplayRateLimitedCreation)
{
    replies = {{429, {}, "Retry-After: 0\r\n"}};
    const auto result = MeshyPredictor::predict(image, opts);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.contains("429"));
    EXPECT_TRUE(result.meshyTaskId.isEmpty());
    EXPECT_EQ(requests.size(), 1);
}

TEST_F(MeshyPredictorTest, CancelDuringRateLimitWaitKeepsTheTask)
{
    replies = {
        {202, R"({"id":"task-123","status":"PENDING"})"},
        {429, {}, "Retry-After: 60\r\n"},
    };
    const auto result = MeshyPredictor::predict(image, opts,
        [this](Stage, int, int) { return requests.size() < 2; });
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.error, QStringLiteral("cancelled"));
    EXPECT_EQ(result.meshyTaskId, QStringLiteral("task-123"));
    EXPECT_EQ(requests.size(), 2);
}

// Keep the predictor tests buildable with Qt and GoogleTest alone.
#ifdef QTMESH_UNIT_TESTS
TEST_F(MeshyPredictorTest, MigrateLegacyKeyThenReplaceAndRemove)
{
    QSettings().setValue("ai/meshyApiKey", "legacy-test-key");
    ASSERT_TRUE(MeshySettings::legacy());
    ASSERT_TRUE(MeshySettings::migrate());
    EXPECT_FALSE(MeshySettings::legacy());
    EXPECT_EQ(MeshySettings::key(), "legacy-test-key");
    ASSERT_TRUE(MeshySettings::save("replacement-test-key"));
    EXPECT_EQ(MeshySettings::key(), "replacement-test-key");
    EXPECT_FALSE(QSettings().contains("ai/meshyApiKey"));
    qputenv("MESHY_API_KEY", "env-test-key");
    EXPECT_EQ(MeshySettings::key(), "env-test-key");
    ASSERT_TRUE(MeshySettings::save(""));
    qunsetenv("MESHY_API_KEY");
    EXPECT_FALSE(MeshySettings::configured());
    EXPECT_TRUE(MeshySettings::key().isEmpty());
}

TEST_F(MeshyPredictorTest, EditorSettingsGateCanvasAndDeclinedUploadNeverStarts)
{
    auto* controller = MeshGenController::instance();
    QTemporaryDir tmp;
    CanvasWorkflow graph(nullptr, {}, false, tmp.path());
    auto choices = [&] {
        for (const auto& item : graph.operations()) {
            const auto op = item.toMap();
            if (op["name"] == "Generate mesh")
                return op["parameters"].toMap()["value"].toMap()["choices"].toStringList();
        }
        return QStringList{};
    };
    EXPECT_FALSE(choices().contains("meshy"));
    EXPECT_FALSE(controller->saveMeshyKey("bad\nkey"));
    ASSERT_TRUE(controller->saveMeshyKey("private-test-key"));
    EXPECT_TRUE(controller->meshyConfigured());
    EXPECT_TRUE(controller->available());
    EXPECT_TRUE(choices().contains("meshy"));
    const QString path = tmp.filePath("source.png");
    ASSERT_TRUE(image.save(path));
    const auto source = graph.add("Import image", 0, 0);
    graph.edit(source, path);
    const auto mesh = graph.add("Generate mesh", 200, 0, source);
    graph.edit(mesh, "meshy");
    int confirmations = 0;
    graph.confirmMeshyUpload = [&](const QString&) { ++confirmations; return false; };
    graph.run(mesh, false);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !graph.busy(); }, 5000));
    EXPECT_EQ(confirmations, 1);
    EXPECT_TRUE(graph.artifact(mesh).isEmpty());
    EXPECT_FALSE(QJsonDocument::fromVariant(graph.nodes()).toJson().contains("private-test-key"));
    ASSERT_TRUE(controller->saveMeshyKey(""));
    EXPECT_FALSE(choices().contains("meshy"));
    EXPECT_FALSE(graph.validate().isEmpty());
    EXPECT_EQ(graph.nodes().last().toMap()["value"].toString(), "meshy");
}

TEST_F(MeshyPredictorTest, ShutdownDuringSubmissionJoinsWorker)
{
    QTemporaryDir tmp;
    const auto path = tmp.filePath("image.png");
    ASSERT_TRUE(image.save(path));
    qputenv("MESHY_API_KEY", "test-only-key");
    qputenv("QTMESH_MESHY_API_BASE_URL", opts.meshyBaseUrl.toUtf8());
    auto* controller = MeshGenController::instance();
    controller->generate(path, 0, false, 0, {{"backend", "meshy"}});
    ASSERT_TRUE(controller->busy());
    MeshGenController::kill();
    QCoreApplication::processEvents();
    EXPECT_FALSE(MeshGenController::instance()->busy());
}

TEST_F(MeshyPredictorTest, EditorWorkerUsesSavedKeyAndReportsRejectedUpload)
{
    QTemporaryDir tmp;
    const auto path = tmp.filePath("image.png");
    ASSERT_TRUE(image.save(path));
    auto* controller = MeshGenController::instance();
    ASSERT_TRUE(controller->saveMeshyKey("test-only-key"));
    qputenv("QTMESH_MESHY_API_BASE_URL", opts.meshyBaseUrl.toUtf8());
    replies.append({401, "{}"});
    QSignalSpy progress(controller, &MeshGenController::progress);
    QSignalSpy errors(controller, &MeshGenController::error);
    controller->generate(path, 0, false, 0, {{"backend", "meshy"}});
    ASSERT_TRUE(QTest::qWaitFor([&] { return !controller->busy(); }, 5000));
    ASSERT_EQ(requests.size(), 1);
    EXPECT_EQ(requests.first().headers.value("authorization"), "Bearer test-only-key");
    ASSERT_EQ(errors.size(), 1);
    for (const auto& update : progress)
        EXPECT_GT(update.at(2).toInt(), 0);
    EXPECT_FALSE(errors.first().first().toString().contains("test-only-key"));
}

TEST_F(MeshyPredictorTest, McpDoesNotSpendTheDesktopKey)
{
    QTemporaryDir temp;
    const auto path = temp.filePath("image.png");
    ASSERT_TRUE(image.save(path));
    ASSERT_TRUE(MeshySettings::save("desktop-only"));
    qputenv("QTMESH_MESHY_API_BASE_URL", opts.meshyBaseUrl.toUtf8());
    MCPServer mcp;
    const auto result = mcp.callTool("generate_mesh_from_image", {{"backend", "meshy"}, {"image_path", path}});
    EXPECT_TRUE(result["isError"].toBool());
    EXPECT_TRUE(QJsonDocument(result).toJson().contains("MESHY_API_KEY"));
    EXPECT_TRUE(requests.isEmpty());
}

TEST_F(MeshyPredictorTest, McpReportsTaskIdOnRemoteAndLocalFailure)
{
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const auto input = temp.filePath("input.png");
    ASSERT_TRUE(image.save(input));
    qputenv("MESHY_API_KEY", "test-only-key");
    qputenv("QTMESH_MESHY_API_BASE_URL", opts.meshyBaseUrl.toUtf8());
    MCPServer mcp;
    const QJsonObject args{{"backend", "meshy"}, {"image_path", input},
                           {"output", temp.filePath("missing/out.glb")}};
    for (bool successfulDownload : {false, true}) {
        replies = {{202, R"({"id":"task-123","status":"PENDING"})", "Retry-After: 0\r\n"}};
        if (successfulDownload) queueSuccess();
        else replies.append(Reply{500, {}});
        const auto error = mcp.callTool("generate_mesh_from_image", args);
        EXPECT_TRUE(error["isError"].toBool());
        EXPECT_EQ(error["meshyTaskId"].toString(), QStringLiteral("task-123"));
        const auto text = error["content"].toArray().first().toObject().value("text").toString();
        EXPECT_TRUE(text.contains("task-123"));
        EXPECT_TRUE(text.contains(successfulDownload ? "write Meshy GLB" : "HTTP 500"));
    }
}

#endif

TEST_F(MeshyPredictorTest, DefaultBackendRemainsLocal)
{
    EXPECT_EQ(MeshGenPredictor::defaultBackend(), Trellis2Predictor::runtimeAvailable()
        ? Backend::Trellis2 : Backend::TripoSR);
}

}
