#include "RodinPredictor.h"
#include <gtest/gtest.h>

#include <QBuffer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>
#include <QTemporaryDir>

#ifdef QTMESH_UNIT_TESTS
#include "../MCPServer.h"
#include "../CLIPipeline.h"
#include "../CanvasWorkflow.h"
#include "MeshGenController.h"
#include "MeshySettings.h"
#include "RodinSettings.h"
#include <QSettings>
#include <QTest>
#include <QUuid>
#endif

namespace {
using Predictor = MeshGenPredictor;
const QString taskId = QStringLiteral("123e4567-e89b-12d3-a456-426614174000");
const QByteArray submitted = R"({"uuid":"123e4567-e89b-12d3-a456-426614174000","jobs":{"subscription_key":"private"}})";
const QByteArray done = R"({"jobs":[{"status":"Done"},{"status":"Done"}]})";
const QByteArray files = R"({"list":[{"name":"preview.png"},{"name":"model.glb","url":"https://files.invalid/asset?token=private"}]})";
const QByteArray glb = QByteArray::fromHex(
    "676c544602000000300000001c0000004a534f4e7b226173736574223a7b2276657273696f6e223a22322e30227d7d20");

struct Response {
    int status;
    QByteArray data;
};

class Reply : public QNetworkReply {
public:
    Reply(const Response& response, QObject* parent) : QNetworkReply(parent)
    {
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, response.status);
        if (response.status == 429) setRawHeader("Retry-After", "1");
        buffer.setData(response.data);
        buffer.open(ReadOnly);
        open(ReadOnly);
        QTimer::singleShot(0, this, [this] { setFinished(true); emit finished(); });
    }
    void abort() override { setFinished(true); }
    qint64 bytesAvailable() const override { return buffer.bytesAvailable() + QNetworkReply::bytesAvailable(); }
    qint64 readData(char* data, qint64 size) override { return buffer.read(data, size); }
private:
    QBuffer buffer;
};

class MockNetwork : public QNetworkAccessManager {
public:
    QList<Response> responses;
    QList<QNetworkRequest> requests;
    QList<QByteArray> bodies;
    QNetworkReply* createRequest(Operation op, const QNetworkRequest& req, QIODevice* data) override
    {
        EXPECT_EQ(op, data ? PostOperation : GetOperation);
        requests.append(req);
        bodies.append(data ? data->readAll() : QByteArray());
        EXPECT_FALSE(responses.isEmpty());
        return new Reply(responses.isEmpty() ? Response{500, {}} : responses.takeFirst(), this);
    }
};

class ScopedRodinKey {
    const QByteArray saved = qgetenv("RODIN_API_KEY");
public:
    ScopedRodinKey() { qunsetenv("RODIN_API_KEY"); }
    ~ScopedRodinKey()
    {
        if (saved.isNull()) qunsetenv("RODIN_API_KEY");
        else qputenv("RODIN_API_KEY", saved);
    }
};

class RodinPredictorTest : public testing::Test {
protected:
    MockNetwork network;
    Predictor::Options opts;
    QImage image{64, 64, QImage::Format_RGB32};

    void SetUp() override
    {
        image.fill(Qt::blue);
        opts.backend = Predictor::Backend::Rodin;
        opts.rodinApiKey = "test-only";
    }
    Predictor::Result runJob(int timeout = 4000, const Predictor::ProgressFn& progress = {})
    {
        return RodinPredictor::predict(image, opts, progress, &network, 1, timeout);
    }
};

TEST_F(RodinPredictorTest, UnsetAndBlankKeysUseTrialWithoutWritingConfiguration)
{
    ScopedRodinKey scope;
    for (const auto& value : {QByteArray(), QByteArray(""), QByteArray(" \t "), QByteArray("vibecoding")}) {
        if (!value.isNull()) qputenv("RODIN_API_KEY", value);
        opts.rodinApiKey = RodinPredictor::resolveKey();
        EXPECT_TRUE(RodinPredictor::isTrial(opts.rodinApiKey));
        EXPECT_TRUE(RodinPredictor::modeNotice(!RodinPredictor::isTrial(opts.rodinApiKey)).contains("public trial"));
        network.responses = {{201, submitted}, {201, done}, {201, files}, {200, glb}};
        ASSERT_TRUE(runJob().ok);
        ASSERT_EQ(network.requests.size(), 4);
        for (int i = 0; i < 3; ++i)
            EXPECT_EQ(network.requests[i].rawHeader("Authorization"), "Bearer vibecoding");
        EXPECT_FALSE(network.requests.last().hasRawHeader("Authorization"));
        EXPECT_EQ(qgetenv("RODIN_API_KEY"), value);
        EXPECT_EQ(qEnvironmentVariableIsSet("RODIN_API_KEY"), !value.isNull());
        network.requests.clear();
    }
}

TEST_F(RodinPredictorTest, PersonalKeyTakesPriorityAndStaysFixedUntilDownload)
{
    ScopedRodinKey scope;
    qputenv("RODIN_API_KEY", "  test-only  ");
    opts.rodinApiKey = RodinPredictor::resolveKey();
    ASSERT_FALSE(RodinPredictor::isTrial(opts.rodinApiKey));
    const auto notice = RodinPredictor::modeNotice(!RodinPredictor::isTrial(opts.rodinApiKey));
    EXPECT_TRUE(notice.contains("personal key"));
    EXPECT_FALSE(notice.contains("test-only"));
    opts.rodinTaskCreated = [](const QString&) { qunsetenv("RODIN_API_KEY"); };
    network.responses = {{201, submitted}, {201, done}, {201, files}, {200, glb}};
    ASSERT_TRUE(runJob().ok);
    ASSERT_EQ(network.requests.size(), 4);
    for (int i = 0; i < 3; ++i)
        EXPECT_EQ(network.requests[i].rawHeader("Authorization"), "Bearer test-only");
    EXPECT_FALSE(network.requests.last().hasRawHeader("Authorization"));
}

TEST_F(RodinPredictorTest, TrialFailureKeepsTrialEvenIfPersonalKeyAppears)
{
    ScopedRodinKey scope;
    opts.rodinApiKey = RodinPredictor::resolveKey();
    opts.rodinTaskCreated = [](const QString&) { qputenv("RODIN_API_KEY", "test-only"); };
    network.responses = {{201, submitted}, {201, R"({"jobs":[{"status":"Failed"}]})"}};
    const auto result = runJob();
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.rodinTaskId, taskId);
    EXPECT_TRUE(result.error.contains("RODIN_API_KEY"));
    EXPECT_FALSE(result.error.contains("vibecoding"));
    ASSERT_EQ(network.requests.size(), 2);
    for (const auto& req : network.requests)
        EXPECT_EQ(req.rawHeader("Authorization"), "Bearer vibecoding");
}

TEST_F(RodinPredictorTest, NeitherModeFallsBackOnRejectionOrRateLimit)
{
    ScopedRodinKey scope;
    for (bool trial : {true, false}) {
        if (!trial) qputenv("RODIN_API_KEY", "test-only");
        opts.rodinApiKey = RodinPredictor::resolveKey();
        for (int code : {401, 429, 500}) {
            network.responses = {{code, "private"}};
            const auto result = runJob();
            EXPECT_FALSE(result.ok);
            ASSERT_EQ(network.requests.size(), 1);
            EXPECT_EQ(network.requests.first().rawHeader("Authorization"),
                      trial ? "Bearer vibecoding" : "Bearer test-only");
            EXPECT_EQ(result.error.contains("RODIN_API_KEY"), trial);
            EXPECT_FALSE(result.error.contains("private"));
            EXPECT_FALSE(result.error.contains("test-only"));
            EXPECT_FALSE(result.error.contains("vibecoding"));
            network.requests.clear();
        }
    }
}

TEST_F(RodinPredictorTest, NoUploadUnlessRodinSelected)
{
    ScopedRodinKey scope;
    opts.rodinApiKey = RodinPredictor::resolveKey();
    opts.backend = Predictor::Backend::TripoSR;
    EXPECT_FALSE(runJob().ok);
    EXPECT_TRUE(network.requests.isEmpty());
}

TEST_F(RodinPredictorTest, AllJobsMustFinishBeforeFetchingGlbWithoutCredentials)
{
    opts.targetTriangles = 12000;
    QString notified;
    opts.rodinTaskCreated = [&](const QString& id) { notified = id; };
    network.responses = {{201, submitted}, {200, R"({"jobs":[{"status":"Done"},{"status":"Generating"}]})"},
                         {201, done}, {201, files}, {200, glb}};
    auto result = runJob();
    ASSERT_TRUE(result.ok) << result.error.toStdString();
    EXPECT_EQ(notified, taskId);
    EXPECT_EQ(result.rodinTaskId, taskId);
    EXPECT_EQ(result.glbData, glb);
    ASSERT_EQ(network.requests.size(), 5);
    for (int i = 0; i < 4; ++i) {
        const auto& req = network.requests.at(i);
        EXPECT_EQ(req.rawHeader("Authorization"), "Bearer test-only");
        EXPECT_EQ(req.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(),
                  int(QNetworkRequest::ManualRedirectPolicy));
        EXPECT_EQ(req.url().host(), "api.hyper3d.com");
        EXPECT_EQ(req.url().scheme(), "https");
    }
    EXPECT_EQ(network.requests[0].url().path(), "/api/v2/rodin");
    const auto& form = network.bodies[0];
    EXPECT_TRUE(form.contains("name=\"images\"; filename=\"input.png\""));
    EXPECT_TRUE(form.contains("image/png"));
    EXPECT_TRUE(form.contains("Gen-2.5-Low"));
    EXPECT_TRUE(form.contains("PBR"));
    EXPECT_TRUE(form.contains("quality_override") && form.contains("12000"));
    EXPECT_TRUE(form.contains("geometry_file_format") && form.contains("glb"));
    for (int i : {1, 2}) {
        EXPECT_EQ(network.requests[i].url().path(), "/api/v2/status");
        EXPECT_EQ(network.bodies[i], R"({"subscription_key":"private"})");
    }
    EXPECT_EQ(network.requests[3].url().path(), "/api/v2/download");
    EXPECT_EQ(QJsonDocument::fromJson(network.bodies[3]).object()["task_uuid"].toString(), taskId);
    EXPECT_EQ(network.requests[4].url().toString(), "https://files.invalid/asset?token=private");
    EXPECT_FALSE(network.requests[4].hasRawHeader("Authorization"));
}

TEST_F(RodinPredictorTest, DestinationMustBeGlbInWritableDirectory)
{
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    EXPECT_TRUE(RodinPredictor::validateOutput(temp.filePath("output.GLB")).isEmpty());
    EXPECT_FALSE(RodinPredictor::validateOutput(temp.filePath("missing/output.glb")).isEmpty());
    EXPECT_FALSE(RodinPredictor::validateOutput(temp.filePath("output.obj")).isEmpty());
    EXPECT_FALSE(RodinPredictor::validateOutput({}).isEmpty());
    EXPECT_TRUE(network.requests.isEmpty());
}

TEST_F(RodinPredictorTest, UnknownStatusStopsPolling)
{
    network.responses = {{201, submitted}, {201, R"({"jobs":[{"status":"Waiting"}]})"},
                         {201, R"({"jobs":[{"status":"unknown"}]})"}};
    EXPECT_TRUE(runJob().error.contains("invalid job status"));
    EXPECT_EQ(network.requests.size(), 3);
}

TEST_F(RodinPredictorTest, RejectsBadInputLocally)
{
    opts.targetTriangles = 499;
    EXPECT_FALSE(runJob().ok);
    opts.targetTriangles = 0;
    opts.rodinApiKey.clear();
    EXPECT_TRUE(runJob().error.contains("RODIN_API_KEY"));
    opts.rodinApiKey = "bad\nkey";
    EXPECT_FALSE(runJob().ok);
    opts.rodinApiKey = "test-only";
    opts.backend = Predictor::Backend::TripoSR;
    EXPECT_FALSE(runJob().ok);
    opts.backend = Predictor::Backend::Rodin;
    image = {};
    EXPECT_FALSE(runJob().ok);
    EXPECT_TRUE(network.requests.isEmpty());
}

TEST_F(RodinPredictorTest, NoReplayOrSecretInError)
{
    for (int code : {201, 302, 401, 429, 500}) {
        network.responses = {{code, R"({"error":"private","uuid":"123e4567-e89b-12d3-a456-426614174000","jobs":{"subscription_key":"private"}})"}};
        auto result = runJob();
        EXPECT_FALSE(result.ok);
        EXPECT_FALSE(result.error.contains("private"));
        EXPECT_FALSE(result.error.contains("test-only"));
    }
    EXPECT_EQ(network.requests.size(), 5);
}

TEST_F(RodinPredictorTest, MeshOnlyAndFailedJobKeepTaskId)
{
    opts.bakeTexture = false;
    network.responses = {{201, submitted}, {200, R"({"jobs":[{"status":"Done"},{"status":"Failed"}]})"}};
    const auto result = runJob();
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.contains("failed"));
    EXPECT_EQ(result.rodinTaskId, taskId);
    ASSERT_EQ(network.requests.size(), 2);
    EXPECT_TRUE(network.bodies[0].contains("None"));
    EXPECT_FALSE(network.bodies[0].contains("quality_override"));
}

TEST_F(RodinPredictorTest, RateLimitOnlyRetriesStatus)
{
    network.responses = {{201, submitted}, {429, {}}, {200, done}, {201, files}, {200, glb}};
    EXPECT_TRUE(runJob().ok);
    ASSERT_EQ(network.requests.size(), 5);
    EXPECT_EQ(network.requests[1].url(), network.requests[2].url());
    EXPECT_EQ(network.bodies[1], network.bodies[2]);
}

TEST_F(RodinPredictorTest, BackoffCannotExtendDeadline)
{
    network.responses = {{201, submitted}, {429, {}}};
    const auto result = runJob(100);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.error.contains("timed out"));
    EXPECT_EQ(result.rodinTaskId, taskId);
    EXPECT_EQ(network.requests.size(), 2);
}

TEST_F(RodinPredictorTest, CancellationAfterCreationRetainsTask)
{
    network.responses = {{201, submitted}};
    bool created = false;
    opts.rodinTaskCreated = [&](const QString&) { created = true; };
    auto result = runJob(2000, [&](Predictor::Stage, int, int) { return !created; });
    EXPECT_EQ(result.error, "cancelled");
    EXPECT_EQ(result.rodinTaskId, taskId);
    EXPECT_EQ(network.requests.size(), 1);
}

TEST_F(RodinPredictorTest, RejectsMissingStatusInvalidUrlAndCorruptData)
{
    network.responses = {{201, submitted}, {200, R"({"jobs":[]})"}};
    EXPECT_FALSE(runJob().ok);
    network.responses = {{201, submitted}, {200, done},
                         {201, R"({"list":[{"name":"model.glb","url":"http://files.invalid/asset"}]})"}};
    EXPECT_FALSE(runJob().ok);
    network.responses = {{201, submitted}, {200, done}, {201, files}, {200, "not a GLB"}};
    const auto result = runJob();
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.glbData.isEmpty());
    EXPECT_EQ(result.rodinTaskId, taskId);
    EXPECT_EQ(network.requests.size(), 9);
}

#ifdef QTMESH_UNIT_TESTS
class RodinDesktop : public testing::Test {
protected:
    ScopedRodinKey scope;
    const QString org = QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName();
    const QByteArray meshyEnv = qgetenv("MESHY_API_KEY");

    void SetUp() override
    {
        qunsetenv("MESHY_API_KEY");
        QCoreApplication::setOrganizationName("RodinDesktopTest");
        QCoreApplication::setApplicationName(QUuid::createUuid().toString());
    }
    void TearDown() override
    {
        RodinSettings::save({});
        MeshySettings::save({});
        QSettings().clear();
        QCoreApplication::setApplicationName(app);
        QCoreApplication::setOrganizationName(org);
        if (meshyEnv.isNull()) qunsetenv("MESHY_API_KEY");
        else qputenv("MESHY_API_KEY", meshyEnv);
    }
};

TEST_F(RodinDesktop, SeparateVaultEntriesAndNoDesktopKeyForMcp)
{
    auto* c = MeshGenController::instance();
    EXPECT_TRUE(c->available());
    EXPECT_FALSE(c->rodinPersonal());
    EXPECT_FALSE(c->saveRodinKey(" \t"));
    EXPECT_FALSE(c->saveRodinKey("bad\nkey"));
    EXPECT_FALSE(c->saveRodinKey("vibecoding"));
    EXPECT_FALSE(c->rodinSaved());
    ASSERT_TRUE(c->saveMeshyKey("other-provider"));
    ASSERT_TRUE(c->saveRodinKey("desktop-only"));
    EXPECT_TRUE(c->rodinSaved());
    EXPECT_TRUE(c->rodinPersonal());
    EXPECT_EQ(RodinSettings::desktopKey(), "desktop-only");
    EXPECT_EQ(MeshySettings::key(), "other-provider");
    for (const auto& k : QSettings().allKeys())
        EXPECT_FALSE(QSettings().value(k).toString().contains("desktop-only"));
    MCPServer mcp;
    auto info = mcp.callTool("generate_mesh_from_image", {{"backend", "rodin"}});
    EXPECT_TRUE(QJsonDocument(info).toJson().contains("public trial"));
    EXPECT_FALSE(QJsonDocument(info).toJson().contains("desktop-only"));
    qputenv("RODIN_API_KEY", "env-only");
    EXPECT_EQ(RodinSettings::desktopKey(), "env-only");
    EXPECT_FALSE(c->saveRodinKey("new"));
    qputenv("RODIN_API_KEY", "  ");
    EXPECT_EQ(RodinSettings::desktopKey(), "desktop-only");
    ASSERT_TRUE(c->saveRodinKey("replacement"));
    EXPECT_EQ(RodinSettings::desktopKey(), "replacement");
    ASSERT_TRUE(c->saveRodinKey(""));
    EXPECT_FALSE(c->rodinSaved());
    EXPECT_TRUE(RodinPredictor::isTrial(RodinSettings::desktopKey()));
    EXPECT_EQ(MeshySettings::key(), "other-provider");
    // Simulate an unreadable vault entry. No fallback to trial.
    QSettings().setValue("ai/rodinKeyStored", true);
    EXPECT_TRUE(c->rodinPersonal());
    EXPECT_TRUE(RodinSettings::desktopKey().isEmpty());
}

TEST_F(RodinDesktop, CanvasNeedsConsentEvenWithoutLocalModels)
{
    QTemporaryDir dir;
    QImage image(64, 64, QImage::Format_RGB32);
    image.fill(Qt::blue);
    const auto path = dir.filePath("image.png");
    ASSERT_TRUE(image.save(path));
    CanvasWorkflow w(nullptr, dir.filePath("absent"), false, dir.filePath("cache"));
    const auto source = w.add("Import image", 0, 0);
    w.edit(source, path);
    const auto mesh = w.add("Generate mesh", 200, 0, source);
    EXPECT_EQ(w.nodes().last().toMap()["value"].toString(), "auto");
    EXPECT_FALSE(w.validate().isEmpty());
    w.edit(mesh, "rodin");
    ASSERT_TRUE(w.validate().isEmpty());
    w.run(mesh, false);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }));
    EXPECT_TRUE(w.nodes().last().toMap()["status"].toString().contains("cancelled"));
    ASSERT_TRUE(RodinSettings::save("desktop-only"));
    int prompts = 0;
    w.confirmRodinUpload = [&](const QString& input, bool personal) {
        EXPECT_TRUE(personal);
        EXPECT_TRUE(input.contains(path));
        ++prompts;
        return false;
    };
    w.run(mesh, false);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }));
    EXPECT_EQ(prompts, 1);
    EXPECT_TRUE(w.artifact(mesh).isEmpty());
    EXPECT_FALSE(QJsonDocument::fromVariant(w.nodes()).toJson().contains("desktop-only"));
}

#ifdef Q_OS_UNIX
TEST_F(RodinDesktop, CanvasConfirmsEachNewUploadAndReusesCache)
{
    QTemporaryDir dir;
    QFile worker(dir.filePath("mock worker"));
    ASSERT_TRUE(worker.open(QIODevice::WriteOnly));
    worker.write(R"SH(#!/bin/sh
set -eu
if test "$1" = turntable; then exit 0; fi
test "$1 $3 $5 $6 $7" = "generate3d -o --backend rodin --confirm-rodin-upload"
if test -n "${RODIN_API_KEY:-}"; then
    test "$#" = 8 && test "$8" = --allow-rodin-charges || exit 2
else
    test "$#" = 7
fi
echo 'Rodin task: mock-task'
echo 'canvas-progress Rodin 1 1'
printf mesh > "$4"
)SH");
    worker.close();
    ASSERT_TRUE(worker.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
    QImage image(32, 32, QImage::Format_RGB32);
    image.fill(Qt::green);
    const auto path = dir.filePath("source.png");
    ASSERT_TRUE(image.save(path));
    CanvasWorkflow w(nullptr, worker.fileName(), false, dir.filePath("cache"));
    const auto source = w.add("Import image", 0, 0);
    w.edit(source, path);
    const auto mesh = w.add("Generate mesh", 200, 0, source);
    w.edit(mesh, "rodin");
    QList<bool> modes;
    w.confirmRodinUpload = [&](const QString&, bool personal) {
        modes.append(personal);
        return true;
    };
    w.run(mesh, false);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }));
    ASSERT_FALSE(w.artifact(mesh).isEmpty());
    EXPECT_EQ(w.nodes().last().toMap()["rodinTaskId"].toString(), "mock-task");
    qputenv("RODIN_API_KEY", "env-only");
    w.run(mesh, false);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }));
    EXPECT_EQ(modes, QList<bool>{false});
    w.run(mesh, true);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }));
    ASSERT_FALSE(w.artifact(mesh).isEmpty());
    EXPECT_EQ(modes, (QList<bool>{false, true}));
    QFile graph(dir.filePath("rodin.qmcanvas"));
    ASSERT_TRUE(w.save(graph.fileName()));
    ASSERT_TRUE(graph.open(QIODevice::ReadOnly));
    const auto json = graph.readAll();
    EXPECT_TRUE(json.contains("rodin"));
    for (const char* value : {"env-only", "vibecoding", "mock-task", "confirm-rodin", "allow-rodin"})
        EXPECT_FALSE(json.contains(value));
    w.edit(mesh, "auto");
    EXPECT_FALSE(w.nodes().last().toMap().contains("rodinTaskId"));
}
#endif

TEST(RodinConsent, CliRequiresExplicitApprovalAndGlbDestination)
{
    ScopedRodinKey scope;
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    QByteArray input = temp.filePath("unused.png").toLocal8Bit();
    char cmd[] = "generate3d", flag[] = "--backend", backend[] = "rodin";
    char confirm[] = "--confirm-rodin-upload", output[] = "-o", path[] = "out.obj";
    char* args[] = {cmd, input.data(), flag, backend, confirm, output, path};
    EXPECT_EQ(CLIPipeline::cmdGenerate3d(4, args), 2);
    QImage source(32, 32, QImage::Format_RGB32);
    source.fill(Qt::green);
    ASSERT_TRUE(source.save(QString::fromLocal8Bit(input)));
    EXPECT_EQ(CLIPipeline::cmdGenerate3d(7, args), 2);
}

TEST(RodinConsent, McpRequiresExplicitApprovalAndGlbDestination)
{
    ScopedRodinKey scope;
    MCPServer mcp;
    QJsonObject args{{"backend", "rodin"}, {"image_path", "unused.png"}};
    auto error = mcp.callTool("generate_mesh_from_image", args);
    EXPECT_TRUE(error["isError"].toBool());
    EXPECT_TRUE(QJsonDocument(error).toJson().contains("confirm_rodin_upload"));
    args["confirm_rodin_upload"] = true;
    error = mcp.callTool("generate_mesh_from_image", args);
    EXPECT_TRUE(error["isError"].toBool());
    EXPECT_TRUE(QJsonDocument(error).toJson().contains(".glb"));
    args["allow_rodin_charges"] = true;
    error = mcp.callTool("generate_mesh_from_image", args);
    EXPECT_TRUE(QJsonDocument(error).toJson().contains("public trial"));
    qputenv("RODIN_API_KEY", "test-only");
    args["allow_rodin_charges"] = "true";
    error = mcp.callTool("generate_mesh_from_image", args);
    const auto text = QJsonDocument(error).toJson();
    EXPECT_TRUE(text.contains("personal key"));
    EXPECT_TRUE(text.contains("allow_rodin_charges"));
    EXPECT_FALSE(text.contains("test-only"));
}
#endif
} // namespace
