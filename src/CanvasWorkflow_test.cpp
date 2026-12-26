#include "CanvasWorkflow.h"
#include <QCoreApplication>
#include <QDir>
#include <QImage>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>

namespace {
bool waitForWorkflow(CanvasWorkflow &w) {
    return QTest::qWaitFor([&] { return !w.busy(); }, 60000);
}
QString artifact(const CanvasWorkflow &w, int index) {
    return w.nodes()[index].toMap()["artifact"].toString();
}
TEST(CanvasWorkflow, RejectsClipNamesWithCommandSwitches) {
    QTemporaryDir tmp;
    QFile file(tmp.filePath("invalid.qmcanvas"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(R"({"version":1,"nodes":[{"op":"Generate motion","id":"test","clipName":"--backend"}]})");
    file.close();
    CanvasWorkflow workflow;
    EXPECT_FALSE(workflow.load(file.fileName()));
}
TEST(CanvasWorkflow, AnimatedTrellisTemplateExportsFourNamedClipsFromOneRig) {
    CanvasWorkflow graph;
    ASSERT_TRUE(graph.load(":/workflows/Animated character - TRELLIS.qmcanvas"));
    QTemporaryDir tmp;
    const auto path = tmp.filePath("animated.qmcanvas");
    ASSERT_TRUE(graph.save(path, true));
    CanvasWorkflow restored;
    ASSERT_TRUE(restored.load(path));
    QMap<QString, QVariantMap> nodes;
    for (const auto &entry : restored.nodes()) {
        const auto node = entry.toMap();
        nodes.insert(node["id"].toString(), node);
    }
    ASSERT_EQ(nodes.size(), 11);
    EXPECT_EQ(nodes["portrait"]["op"].toString(), "Generate image");
    EXPECT_FALSE(nodes["portrait"]["value"].toString().isEmpty());
    EXPECT_EQ(nodes["trellis"]["op"].toString(), "Generate mesh");
    EXPECT_EQ(nodes["trellis"]["parent"].toString(), "portrait");
    EXPECT_EQ(nodes["trellis"]["value"].toString(), "trellis2");
    EXPECT_EQ(nodes["rig"]["op"].toString(), "Rig and skin");
    EXPECT_EQ(nodes["rig"]["parent"].toString(), "trellis");
    EXPECT_EQ(nodes["glb"]["op"].toString(), "Export GLB");
    QStringList pending{nodes["glb"]["parent"].toString()}, clips;
    while (!pending.isEmpty()) {
        const auto node = nodes.value(pending.takeFirst());
        if (node["op"].toString() == "Collect animations") {
            pending << node["parent"].toString() << node["second"].toString();
        } else {
            ASSERT_EQ(node["op"].toString(), "Generate motion");
            EXPECT_EQ(node["parent"].toString(), "rig");
            clips << node["clipName"].toString();
        }
    }
    clips.sort();
    EXPECT_EQ(clips, (QStringList{"Idle", "Jump", "Run", "Walk"}));
}

#if defined(Q_OS_UNIX) && defined(ENABLE_STABLE_DIFFUSION)
TEST(CanvasWorkflow, AnimatedTemplateDispatchesAndCachesSharedRig) {
    QTemporaryDir dir;
    QFile worker(dir.filePath("test workflow"));
    ASSERT_TRUE(worker.open(QIODevice::WriteOnly));
    // Simulate each artifact using its list of clip names. Check all CLI arguments
    // used to select the backend, skin, generate named motions and collect clips.
    worker.write(R"SH(#!/bin/sh
set -eu
case "$1" in
    generate-image) test "$2" = --prompt && test -n "$3"; printf image > "$5" ;;
    generate3d) test "$5 $6" = "--backend trellis2"; printf mesh > "$4" ;;
    rig) test "$5" = --skin; printf rig > "$4" ;;
    anim)
        if test "$5" = --merge; then cat "$2" "$6" > "$4"
        else
            test "$(cat "$2")" = rig
            test "$5 $7 $9 ${10}" = "--generate --name --backend kimodo"
            echo "$8" > "$4"
        fi ;;
    convert) cp "$2" "$4" ;;
    turntable) exit 0 ;;
    *) exit 1 ;;
esac
)SH");
    worker.close();
    ASSERT_TRUE(worker.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
    CanvasWorkflow graph(nullptr, worker.fileName(), true, dir.filePath("cache"));
    ASSERT_TRUE(graph.load(":/workflows/Animated character - TRELLIS.qmcanvas"));
    graph.run("glb", false);
    ASSERT_TRUE(waitForWorkflow(graph));
    auto path = [&](const QString &id) { return graph.artifact(id)["path"].toString(); };
    QFile result(path("glb"));
    ASSERT_TRUE(result.open(QIODevice::ReadOnly));
    EXPECT_EQ(result.readAll(), QByteArray("Walk\nRun\nIdle\nJump\n"));
    const auto rig = path("rig"), actions = path("actions");
    graph.edit("walk", "A slower walk");
    graph.run("glb", false);
    ASSERT_TRUE(waitForWorkflow(graph));
    EXPECT_EQ(path("rig"), rig);
    EXPECT_EQ(path("actions"), actions);
    EXPECT_TRUE(QFileInfo::exists(path("glb")));
    EXPECT_NE(path("glb"), result.fileName());
}
#endif

TEST(CanvasWorkflow, TypeCycleSerializationAndUndo) {
    CanvasWorkflow w;
    auto image = w.add("Import image", 0, 0), a = w.add("Optimize", 1, 1), b = w.add("Optimize", 2, 2);
    EXPECT_FALSE(w.link(image, a));
    ASSERT_TRUE(w.link(a, b));
    EXPECT_FALSE(w.link(b, a));
    QTemporaryDir dir;
    auto path = dir.filePath("workflow.qmcanvas");
    ASSERT_TRUE(w.save(path));
    CanvasWorkflow restored;
    ASSERT_TRUE(restored.load(path));
    EXPECT_EQ(w.nodes(), restored.nodes());
    w.remove(a);
    EXPECT_FALSE(w.nodes().last().toMap().contains("parent"));
    w.undo();
    EXPECT_EQ(w.nodes(), restored.nodes());
}
TEST(CanvasWorkflow, TracksUnsavedChangesAcrossSaveUndoAndNew) {
    QTemporaryDir directory;
    CanvasWorkflow workflow;
    EXPECT_FALSE(workflow.hasUnsavedChanges());
    const auto node = workflow.add("Import mesh", 0, 0);
    EXPECT_TRUE(workflow.hasUnsavedChanges());
    ASSERT_TRUE(workflow.save(directory.filePath("template.qmcanvas"), true));
    EXPECT_TRUE(workflow.hasUnsavedChanges());
    const auto project = directory.filePath("project.qmcanvas");
    ASSERT_TRUE(workflow.save(project));
    EXPECT_FALSE(workflow.hasUnsavedChanges());
    workflow.move(node, 50, 50);
    EXPECT_TRUE(workflow.hasUnsavedChanges());
    workflow.undo();
    EXPECT_FALSE(workflow.hasUnsavedChanges());
    workflow.redo();
    EXPECT_TRUE(workflow.hasUnsavedChanges());
    ASSERT_TRUE(workflow.load(project));
    EXPECT_FALSE(workflow.hasUnsavedChanges());
    workflow.newWorkflow();
    workflow.undo();
    EXPECT_TRUE(workflow.nodes().isEmpty());
    EXPECT_FALSE(workflow.hasUnsavedChanges());
}

TEST(CanvasWorkflow, MissingBackendStopsDependentAndCanRetry) {
    QTemporaryDir dir;
    CanvasWorkflow w(nullptr, dir.filePath("absent"));
    auto a = w.add("Import mesh", 0, 0), b = w.add("Optimize", 1, 1);
    ASSERT_TRUE(w.link(a, b));
    auto path = dir.filePath("test.obj");
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.close();
    w.edit(a, path);
    w.run(b, false);
    ASSERT_TRUE(waitForWorkflow(w));
    EXPECT_FALSE(w.nodes()[0].toMap()["status"].toString().isEmpty());
    EXPECT_TRUE(artifact(w, 1).isEmpty());
    w.run(b, false);
    w.cancel();
    ASSERT_TRUE(waitForWorkflow(w));
}
QString editorExecutable() {
    QString program = qEnvironmentVariable("QTMESH_CANVAS_TEST_EDITOR");
#ifdef QTMESH_CANVAS_EDITOR_PATH
    if (program.isEmpty())
        program = QString::fromUtf8(QTMESH_CANVAS_EDITOR_PATH);
#endif
    return program.isEmpty() ? QCoreApplication::applicationFilePath() : program;
}
TEST(CanvasWorkflow, ImportOptimizeExportAndInvalidate) {
    const auto program = editorExecutable();
    ASSERT_TRUE(QFileInfo::exists(program));
    QTemporaryDir dir;
    QFile cube(dir.filePath("cube.obj"));
    ASSERT_TRUE(cube.open(QIODevice::WriteOnly));
    cube.write("v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nf 1 3 2\nf 1 2 4\nf 1 4 3\nf 2 3 4\n");
    cube.close();
    CanvasWorkflow w(nullptr, program, true, dir.filePath("cache"));
    auto end = w.add("Export GLB", 2, 2), mid = w.add("Optimize", 1, 1), start = w.add("Import mesh", 0, 0);
    w.edit(start, cube.fileName());
    ASSERT_TRUE(w.link(start, mid));
    ASSERT_TRUE(w.link(mid, end));
    w.run(end, false);
    ASSERT_TRUE(waitForWorkflow(w));
    QFile output(artifact(w, 0));
    ASSERT_TRUE(output.open(QIODevice::ReadOnly)) << w.nodes()[1].toMap()["status"].toString().toStdString();
    EXPECT_EQ(output.read(4), QByteArray("glTF"));
    auto previous = w.nodes();
    const auto path = dir.filePath("cached.qmcanvas");
    ASSERT_TRUE(w.save(path));
    CanvasWorkflow restored(nullptr, program, true, dir.filePath("cache"));
    ASSERT_TRUE(restored.load(path));
    EXPECT_EQ(artifact(restored, 0), artifact(w, 0));
    EXPECT_TRUE(restored.validate().isEmpty());
    w.run("", false);
    ASSERT_TRUE(waitForWorkflow(w));
    EXPECT_EQ(previous, w.nodes());
    w.edit(mid, "0.25");
    EXPECT_TRUE(artifact(w, 0).isEmpty());
    EXPECT_TRUE(artifact(w, 1).isEmpty());
    EXPECT_FALSE(artifact(w, 2).isEmpty());
    w.run(end, false);
    ASSERT_TRUE(waitForWorkflow(w));
    EXPECT_EQ(artifact(w, 2), artifact(restored, 2));
    EXPECT_NE(artifact(w, 1), artifact(restored, 1));
    EXPECT_TRUE(QFileInfo(artifact(w, 0)).isFile());
    const auto cachedMesh = artifact(w, 1);
    for (const auto &format : QStringList{"OBJ", "STL"}) {
        ASSERT_TRUE(w.changeMode(end, "Export " + format));
        EXPECT_TRUE(artifact(w, 0).isEmpty());
        w.run(end, false);
        ASSERT_TRUE(waitForWorkflow(w));
        const QFileInfo exported(artifact(w, 0));
        EXPECT_EQ(exported.suffix(), format.toLower());
        EXPECT_GT(exported.size(), 0) << w.nodes()[0].toMap()["status"].toString().toStdString();
        EXPECT_EQ(artifact(w, 1), cachedMesh);
    }
}
} // namespace

TEST(CanvasWorkflow, CancellationStopsQueuedExport) {
    QTemporaryDir dir;
    QFile input(dir.filePath("mesh.obj"));
    ASSERT_TRUE(input.open(QIODevice::WriteOnly));
    input.close();
    CanvasWorkflow workflow(nullptr, editorExecutable(), true, dir.filePath("cache"));
    const auto source = workflow.add("Import mesh", 0, 0);
    const auto target = workflow.add("Export GLB", 200, 0);
    workflow.edit(source, input.fileName());
    ASSERT_TRUE(workflow.link(source, target));
    workflow.run(target, false);
    workflow.cancel();
    EXPECT_TRUE(workflow.cancelling());
    ASSERT_TRUE(waitForWorkflow(workflow));
    EXPECT_FALSE(workflow.cancelling());
    EXPECT_EQ(workflow.nodes()[0].toMap()["status"].toString(), "Cancelled");
    EXPECT_TRUE(artifact(workflow, 1).isEmpty());
}

TEST(CanvasWorkflow, ImageImportReportsUnavailableGenerator) {
    QTemporaryDir dir;
    QImage image(4, 4, QImage::Format_RGB32);
    image.fill(Qt::green);
    const auto path = dir.filePath("source.png");
    ASSERT_TRUE(image.save(path));
    CanvasWorkflow workflow(nullptr, {}, false, dir.filePath("cache"));
    const auto source = workflow.add("Import image", 0, 0);
    const auto target = workflow.add("Generate mesh", 200, 0);
    workflow.edit(source, path);
    ASSERT_TRUE(workflow.link(source, target));
    workflow.run(target, false);
    ASSERT_TRUE(waitForWorkflow(workflow));
    EXPECT_EQ(workflow.artifact(source).value("type").toString(), "Image");
    EXPECT_EQ(QImage(workflow.artifact(source).value("path").toString()).pixel(0, 0), image.pixel(0, 0));
    EXPECT_TRUE(workflow.artifact(target).isEmpty());
    EXPECT_TRUE(workflow.nodes()[1].toMap()["status"].toString().contains("unavailable"));
}

TEST(CanvasWorkflow, PlannerIsAtomicAndBatchPreservesSharedInputs) {
    CanvasWorkflow graph;
    const QByteArray plan =
        R"({"edits":[{"action":"add","id":"a","op":"Import mesh"},{"action":"add","id":"b","op":"Repair mesh"},{"action":"connect","from":"a","to":"b"}]})";
    EXPECT_TRUE(graph.applyPlan(plan, false).isEmpty());
    EXPECT_TRUE(graph.nodes().isEmpty());
    ASSERT_TRUE(graph.applyPlan(plan, true).isEmpty());
    auto before = graph.nodes();
    EXPECT_FALSE(
        graph
            .applyPlan(
                R"({"edits":[{"action":"add","id":"a","op":"Import mesh"},{"action":"set","id":"a","value":"/unapproved"}]})",
                true)
            .isEmpty());
    EXPECT_EQ(before, graph.nodes());
    ASSERT_TRUE(graph.batch(before.first().toMap()["id"].toString(), {"first.obj", "second.obj"}));
    EXPECT_EQ(graph.nodes().size(), 6);
    graph.undo();
    EXPECT_EQ(before, graph.nodes());
    graph.undo();
    EXPECT_TRUE(graph.nodes().isEmpty());
}

TEST(CanvasWorkflow, PlannerCanImproveOneBranchOfAnIncompleteWorkflow) {
    CanvasWorkflow graph;
    graph.add("Optimize", 0, 0);
    const auto original = graph.nodes();
    EXPECT_FALSE(graph.applyPlan(R"({"edits":[{"action":"add","id":"new","op":"Repair mesh"}]})", true)
                     .isEmpty());
    EXPECT_EQ(graph.nodes(), original);

    const auto plan = R"({"edits":[{"action":"add","id":"source","op":"Import mesh"},
        {"action":"add","id":"repair","op":"Repair mesh"},{"action":"connect","from":"source","to":"repair"}]})";
    ASSERT_TRUE(graph.applyPlan(plan, true).isEmpty());
    EXPECT_EQ(graph.nodes().size(), 3);
    graph.undo();
    EXPECT_EQ(graph.nodes(), original);
}

TEST(CanvasWorkflow, SecondaryEdgesRejectCyclesAndRoundTrip) {
    CanvasWorkflow graph;
    auto a = graph.add("Import mesh", 0, 0), b = graph.add("Collect animations", 1, 1),
         c = graph.add("Repair mesh", 2, 2);
    ASSERT_TRUE(graph.link(a, b));
    ASSERT_TRUE(graph.link(b, c));
    EXPECT_FALSE(graph.link(c, b, true));
    ASSERT_TRUE(graph.link(a, b, true));
    QTemporaryDir dir;
    auto path = dir.filePath("example.qmcanvas");
    ASSERT_TRUE(graph.save(path));
    CanvasWorkflow copy;
    ASSERT_TRUE(copy.load(path));
    const auto connected = graph.nodes();
    EXPECT_EQ(copy.nodes(), connected);
    ASSERT_TRUE(graph.unlink(b, true));
    EXPECT_FALSE(graph.unlink(b, true));
    const auto node = graph.nodes()[1].toMap();
    EXPECT_EQ(node["parent"].toString(), a);
    EXPECT_FALSE(node.contains("second"));
    EXPECT_FALSE(node.contains("secondEdge"));
    graph.undo();
    EXPECT_EQ(graph.nodes(), connected);
}

TEST(CanvasWorkflow, AutoLayoutUsesBothInputsAndUndoesAsOneEdit) {
    CanvasWorkflow graph;
    const auto source = graph.add("Import mesh", 10, 20);
    const auto merge = graph.add("Collect animations", 30, 40);
    const auto processed = graph.add("Repair mesh", 50, 60);
    ASSERT_TRUE(graph.link(source, processed));
    ASSERT_TRUE(graph.link(source, merge));
    ASSERT_TRUE(graph.link(processed, merge, true));
    const auto original = graph.nodes();
    graph.autoLayout(300, 180);
    EXPECT_EQ(graph.nodes()[0].toMap()["x"].toInt(), 0);
    EXPECT_EQ(graph.nodes()[1].toMap()["x"].toInt(), 600);
    EXPECT_EQ(graph.nodes()[2].toMap()["x"].toInt(), 300);
    graph.undo();
    EXPECT_EQ(graph.nodes(), original);
}

TEST(CanvasWorkflow, ExamplesAndPortableVersionHistory) {
    QDir examples(":/workflows");
    auto files = examples.entryList({"*.qmcanvas"}, QDir::Files);
    ASSERT_TRUE(files.contains("Animated character - TRELLIS.qmcanvas"));
    for (const auto &file : files) {
        CanvasWorkflow graph;
        ASSERT_TRUE(graph.load(examples.filePath(file)));
        EXPECT_FALSE(graph.nodes().isEmpty());
    }
    QTemporaryDir dir;
    CanvasWorkflow graph;
    auto id = graph.add("Import mesh", 0, 0);
    graph.edit(id, "/private/source.obj");
    auto path = dir.filePath("project.qmcanvas");
    ASSERT_TRUE(graph.save(path));
    ASSERT_TRUE(graph.save(path, true));
    CanvasWorkflow restored;
    ASSERT_TRUE(restored.load(path));
    EXPECT_TRUE(restored.nodes()[0].toMap()["value"].toString().isEmpty());
    QDir versions(path + ".revisions");
    ASSERT_EQ(versions.entryList({"*.qmcanvas"}).size(), 1);
    ASSERT_TRUE(restored.load(versions.filePath(versions.entryList({"*.qmcanvas"}).first())));
    EXPECT_EQ(restored.nodes()[0].toMap()["value"].toString(), "/private/source.obj");
}

TEST(CanvasWorkflow, RealMeshQualityComparisonAndExport) {
    QTemporaryDir dir;
    CanvasWorkflow graph(nullptr, editorExecutable(), true, dir.filePath("cache"));
    QFile source(dir.filePath("model.obj"));
    ASSERT_TRUE(source.open(QIODevice::WriteOnly));
    source.write("v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nf 1 3 2\nf 1 2 4\nf 1 4 3\nf 2 3 4\n");
    source.close();
    auto root = graph.add("Import mesh", 0, 0);
    graph.edit(root, source.fileName());
    auto repair = graph.add("Repair mesh", 0, 0), first = graph.add("Mesh statistics", 0, 0),
         second = graph.add("Mesh statistics", 0, 0);
    auto compare = graph.add("Compare statistics", 0, 0), exp = graph.add("Export FBX", 0, 0);
    ASSERT_TRUE(graph.link(root, repair));
    ASSERT_TRUE(graph.link(root, first));
    ASSERT_TRUE(graph.link(repair, second));
    ASSERT_TRUE(graph.link(first, compare));
    ASSERT_TRUE(graph.link(second, compare, true));
    ASSERT_TRUE(graph.link(repair, exp));
    graph.run({}, false);
    ASSERT_TRUE(waitForWorkflow(graph));
    for (auto node : graph.nodes())
        ASSERT_EQ(node.toMap()["status"].toString(), "Ready")
            << node.toMap()["op"].toString().toStdString() << " "
            << node.toMap()["status"].toString().toStdString();
    QFile comparison(graph.artifact(compare)["path"].toString());
    ASSERT_TRUE(comparison.open(QIODevice::ReadOnly));
    EXPECT_TRUE(QJsonDocument::fromJson(comparison.readAll()).object().contains("before"));
}

TEST(CanvasWorkflow, LibraryCoversEveryOperationOnceWithCompatibleModes) {
    CanvasWorkflow graph;
    QMap<QString, QVariantMap> operations;
    for (const auto &v : graph.operations())
        operations.insert(v.toMap()["name"].toString(), v.toMap());
    QSet<QString> titles;
    int common = 0;
    for (const auto &v : graph.cards()) {
        const auto card = v.toMap();
        const auto title = card["title"].toString();
        ASSERT_FALSE(titles.contains(title));
        titles.insert(title);
        if (!card["section"].toString().isEmpty())
            ++common;
        const auto modes = card["modes"].toList();
        ASSERT_FALSE(modes.isEmpty());
        const auto first = operations.value(modes.first().toMap()["name"].toString());
        for (const auto &mode : modes) {
            const auto name = mode.toMap()["name"].toString();
            ASSERT_TRUE(operations.contains(name)) << name.toStdString();
            const auto op = operations.take(name);
            EXPECT_EQ(op["output"], first["output"]);
            EXPECT_EQ(op["secondary"], first["secondary"]);
            if (title != "Image")
                EXPECT_EQ(op["input"], first["input"]);
        }
    }
    EXPECT_TRUE(operations.isEmpty());
    EXPECT_EQ(common, 14);
}

TEST(CanvasWorkflow, PresetsKeepPromptsAndUndoConnectedAdds) {
    CanvasWorkflow graph;
    const auto model = graph.add("Import mesh", 0, 0);
    const auto motion = graph.add("Generate motion", 300, 0, model);
    graph.edit(motion, "wave twice");
    const auto before = graph.nodes();
    ASSERT_TRUE(graph.changeMode(motion, "Open-hand motion"));
    EXPECT_EQ(graph.nodes().last().toMap()["value"].toString(), "wave twice");
    EXPECT_EQ(graph.nodes().last().toMap()["edge"], before.last().toMap()["edge"]);
    EXPECT_FALSE(graph.changeMode(motion, "Repair mesh"));
    graph.undo();
    EXPECT_EQ(graph.nodes(), before);
    EXPECT_TRUE(graph.add("Generate mesh", 600, 0, motion).isEmpty());
    const auto audio = graph.add("Import audio", 0, 200);
    const auto lip = graph.add("Lip sync", 300, 200, audio);
    ASSERT_FALSE(lip.isEmpty());
    EXPECT_EQ(graph.nodes().last().toMap()["second"].toString(), audio);
    graph.undo();
    EXPECT_EQ(graph.nodes().size(), 3);
}

#ifdef ENABLE_STABLE_DIFFUSION
TEST(CanvasWorkflow, ImageModesKeepOutputsAndDropOnlyIncompatibleInputs) {
    CanvasWorkflow graph;
    const auto source = graph.add("Import image", 0, 0);
    const auto image = graph.add("Import image", 300, 0);
    graph.edit(image, "/private/local/reference.png");
    graph.add("Generate mesh", 600, 0, image);
    ASSERT_TRUE(graph.changeMode(image, "Generate image"));
    EXPECT_FALSE(graph.nodes()[1].toMap()["value"].toString().contains("/private"));
    graph.edit(image, "paint the chair red");
    ASSERT_TRUE(graph.changeMode(image, "Edit image"));
    ASSERT_TRUE(graph.link(source, image));
    EXPECT_EQ(graph.nodes()[1].toMap()["value"].toString(), "paint the chair red");
    const auto connected = graph.nodes();
    ASSERT_TRUE(graph.changeMode(image, "Import image"));
    const auto file = graph.nodes()[1].toMap();
    EXPECT_FALSE(file.contains("parent"));
    EXPECT_FALSE(file.contains("edge"));
    EXPECT_TRUE(file["value"].toString().isEmpty());
    EXPECT_EQ(graph.nodes().last().toMap()["parent"].toString(), image);
    graph.undo();
    EXPECT_EQ(graph.nodes(), connected);
}
#endif

TEST(CanvasWorkflow, NormalsAndMeshCompareCommandsRunDirectly) {
    QTemporaryDir dir;
    QFile source(dir.filePath("model.obj"));
    ASSERT_TRUE(source.open(QIODevice::WriteOnly));
    source.write("v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nf 1 3 2\nf 1 2 4\nf 1 4 3\nf 2 3 4\n");
    source.close();
    const auto run = [&](const QStringList &args, QByteArray *out) {
        QProcess p;
        p.start(editorExecutable(), args);
        const bool done = p.waitForFinished(40000);
        if (!done) p.kill();
        *out = p.readAllStandardOutput() + "\n--stderr--\n" + p.readAllStandardError();
        return done && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    };
    QByteArray out;
    const auto fixed = dir.filePath("fixed.glb");
    ASSERT_TRUE(run({"modeling", source.fileName(), "-o", fixed, "--op", "weighted_normals", "--submesh", "all"}, &out))
        << out.toStdString();
    ASSERT_TRUE(run({"mesh-compare", source.fileName(), fixed, "--json"}, &out)) << out.toStdString();
    EXPECT_TRUE(out.contains("qtmesh-mesh-compare-v1")) << out.toStdString();
}

TEST(CanvasWorkflow, FixNormalsAndMeshComparisonRunOnRealMeshes) {
    QTemporaryDir dir;
    CanvasWorkflow graph(nullptr, editorExecutable(), true, dir.filePath("cache"));
    QFile source(dir.filePath("model.obj"));
    ASSERT_TRUE(source.open(QIODevice::WriteOnly));
    source.write("v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nf 1 3 2\nf 1 2 4\nf 1 4 3\nf 2 3 4\n");
    source.close();
    auto root = graph.add("Import mesh", 0, 0);
    graph.edit(root, source.fileName());
    auto normals = graph.add("Fix normals", 0, 0), compare = graph.add("Compare meshes", 0, 0);
    ASSERT_TRUE(graph.link(root, normals));
    ASSERT_TRUE(graph.link(root, compare));
    ASSERT_TRUE(graph.link(normals, compare, true));
    graph.run({}, false);
    const bool finished = waitForWorkflow(graph);
    for (auto node : graph.nodes())
        EXPECT_EQ(node.toMap()["status"].toString(), "Ready")
            << node.toMap()["op"].toString().toStdString() << " " << node.toMap()["status"].toString().toStdString()
            << " finished=" << finished;
    ASSERT_TRUE(finished);
    QFile report(graph.artifact(compare)["path"].toString());
    ASSERT_TRUE(report.open(QIODevice::ReadOnly));
    const auto json = QJsonDocument::fromJson(report.readAll()).object();
    EXPECT_EQ(json["schema"].toString(), "qtmesh-mesh-compare-v1");
    // Recomputing normals never moves the surface.
    EXPECT_LT(json["deviation"].toObject()["maxPercent"].toDouble(), 0.01);
}

TEST(CanvasWorkflow, CinematicClipAssignmentRebasesAssetsAndPreservesSource) {
    QTemporaryDir dir;
    QFile asset(dir.filePath("smith.gltf"));
    ASSERT_TRUE(asset.open(QIODevice::WriteOnly));
    asset.close();
    QFile scene(dir.filePath("forge.qmscene"));
    ASSERT_TRUE(scene.open(QIODevice::WriteOnly));
    scene.write(R"({"version":1,"camera":"Wide","cameras":[{"id":"Wide","path":"0:1,1,2>0,0,0"}],
                    "objects":[{"id":"smith","asset":"smith.gltf"}]})");
    scene.close();
    CanvasWorkflow workflow;
    const auto load = workflow.add("Import scene", 0, 0);
    const auto assign = workflow.add("Assign clip", 100, 0);
    const auto render = workflow.add("Render shot", 200, 0);
    ASSERT_TRUE(workflow.link(load, assign));
    ASSERT_TRUE(workflow.link(assign, render));
    workflow.edit(load, scene.fileName());
    workflow.edit(assign, "smith:Strike");
    workflow.run(assign, false);
    ASSERT_TRUE(waitForWorkflow(workflow));
    QFile result(artifact(workflow, 1));
    ASSERT_TRUE(result.open(QIODevice::ReadOnly)) << workflow.nodes()[1].toMap()["status"].toString().toStdString();
    const auto actor = QJsonDocument::fromJson(result.readAll()).object()["objects"].toArray().first().toObject();
    EXPECT_EQ(actor["clip"].toString(), "Strike");
    EXPECT_EQ(QFileInfo(QFileInfo(result).dir(),actor["asset"].toString()).canonicalFilePath(),
              QFileInfo(asset).canonicalFilePath());
    ASSERT_TRUE(scene.open(QIODevice::ReadOnly));
    EXPECT_FALSE(scene.readAll().contains("Strike"));
}

TEST(CanvasWorkflow, CinematicPassInputsCheckRangeAndProvider) {
    CanvasWorkflow w;
    const auto raw=w.add("Render shot",0,0);
    const auto full=w.add("Render conditioning",0,80);
    const auto depth=w.add("Depth frame",100,0);
    auto hasIssue=[&] {
        for (auto issue:w.validate())
            if (issue.toMap()["id"]==depth) return true;
        return false;
    };
    ASSERT_TRUE(w.link(raw,depth));
    EXPECT_TRUE(hasIssue());
    ASSERT_TRUE(w.link(full,depth));
    w.edit(depth,"72");
    EXPECT_FALSE(hasIssue());
    w.edit(depth,"../0");
    EXPECT_TRUE(hasIssue());
    w.edit(depth,"10000");
    EXPECT_TRUE(hasIssue());
}

TEST(CanvasWorkflow, CinematicConditioningExtractsTypedArtifacts) {
    QTemporaryDir dir;
    QFile asset(dir.filePath("test.obj"));
    ASSERT_TRUE(asset.open(QIODevice::WriteOnly));
    asset.write("v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nf 1 3 2\nf 1 2 4\nf 1 4 3\nf 2 3 4\n");
    asset.close();
    QFile scene(dir.filePath("scene.qmscene"));
    ASSERT_TRUE(scene.open(QIODevice::WriteOnly));
    scene.write(R"({"version":1,"frames":2,"camera":"Wide","cameras":[{"id":"Wide","path":"0:1,2,3>0,0,0"}],
                  "objects":[{"id":"test","asset":"test.obj"}]})");
    scene.close();
    CanvasWorkflow w(nullptr,editorExecutable(),true,dir.filePath("cache"));
    auto source=w.add("Import scene",0,0);
    w.edit(source,scene.fileName());
    auto full=w.add("Render conditioning",100,0);
    ASSERT_TRUE(w.link(source,full));
    auto mask=w.add("Instance mask",200,0);
    ASSERT_TRUE(w.link(full,mask));
    w.edit(mask,"1");
    w.run(mask,false);
    ASSERT_TRUE(waitForWorkflow(w));
    ASSERT_FALSE(QImage(artifact(w,2)).isNull()) << w.nodes()[1].toMap()["status"].toString().toStdString();
    EXPECT_EQ(w.artifact(mask)["type"].toString(),"Image");
    const auto original=artifact(w,1);
    auto poses=w.add("Pose and camera",200,90);
    ASSERT_TRUE(w.link(full,poses));
    w.run(poses,false);
    ASSERT_TRUE(waitForWorkflow(w));
    EXPECT_EQ(artifact(w,1),original);
    QFile data(artifact(w,3));
    ASSERT_TRUE(data.open(QIODevice::ReadOnly));
    EXPECT_EQ(QJsonDocument::fromJson(data.readAll()).object()["camera"].toString(),"Wide");
}
