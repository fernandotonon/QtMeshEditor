#include "Studio/Session.h"
#include "AnimationControlController.h"
#include "CanvasPlanner.h"
#include "CanvasWorkflow.h"
#include "Cinematic.h"
#include <QJsonDocument>
#include <QJsonArray>
#include "ImageTo3D/MeshGenController.h"
#include "EditorActions.h"
#include "ImageTo3D/MeshGenPredictor.h"
#include "ImageTo3D/Trellis2Predictor.h"
#include "MeshImporterExporter.h"
#include "MeshInfoOverlay.h"
#include "SelectionSet.h"
#include "mainwindow.h"
#include "EditorCommands.h"
#include "EditorDialogs.h"
#include <OgreEntity.h>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>

#include <QImageReader>
#include <QPointer>
#include <QQmlContext>
#include <QQuickItem>
#include <QSaveFile>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>

// Keep the graph, planner conversation and QML view alive between visits.
class CanvasWorkspace final : public QObject {
  public:
    using QObject::QObject;
    CanvasPlannerSession plannerSession;
    QPointer<QQuickItem> item;
};

bool MainWindow::confirmCanvasChanges()
{
    auto *workflow = findChild<CanvasWorkflow *>();
    if (!workflow || !workflow->hasUnsavedChanges()) return true;
    const auto choice = EditorDialogs::choose(this, tr("Unsaved workflow"),
        tr("Save your Canvas changes before continuing?"), {tr("Save as…"), tr("Discard"), tr("Cancel")});
    if (choice != 0) return choice == 1;
    const auto path = EditorDialogs::pick(this, EditorDialogs::Selection::Save, tr("Save workflow"),
                                          {}, "*.qmcanvas", "qmcanvas");
    if (path.isEmpty()) return false;
    if (workflow->save(path)) return true;
    EditorDialogs::notify(this, tr("Canvas"), tr("Cannot save this workflow."));
    return false;
}

CanvasWorkspace *MainWindow::createCanvasWorkspace() {
    auto *canvas = new CanvasWorkspace(this);
    auto *workflow = new CanvasWorkflow(
        canvas, {}, MeshGenPredictor::isAvailable() || Trellis2Predictor::runtimeAvailable());
    connect(MeshGenController::instance(), &MeshGenController::meshyConfigChanged,
            workflow, &CanvasWorkflow::providersChanged);
    workflow->confirmRodinUpload = &MeshGenController::confirmRodinUpload;
    workflow->confirmMeshyUpload = [this](const QString& path) {
        return EditorDialogs::choose(this, tr("Generate with Meshy"),
            tr("Upload %1 to Meshy and spend account credits? Stopping locally may still incur charges.").arg(path),
            {tr("Cancel"), tr("Upload and generate")}) == 1;
    };
    rootContext()->setContextProperty("workflow", workflow);
    connect(workflow, &CanvasWorkflow::changed, m_studio, &Studio::Session::assetsChanged);
    for (const auto &operation : workflow->operations()) {
        const auto op = operation.toMap();
        if (op["name"] != "Generate image" || !op["available"].toBool()) continue;
        m_studio->planImage = [this, canvas, workflow](const QString &prompt) {
            if (workflow->busy()) return false;
            setCanvasMode(true);
            return canvas->item && QMetaObject::invokeMethod(canvas->item, "stageImage",
                                                             Q_ARG(QVariant, prompt));
        };
    }
    m_studio->canvasAssets = [workflow] {
        QVariantList assets;
        for (const auto &entry : workflow->nodes()) {
            const auto node = entry.toMap();
            const auto asset = workflow->artifact(node["id"].toString());
            const auto file = asset.value("path").toString();
            const QFileInfo info(file);
            if (!info.isFile()) continue;
            const auto suffix = info.suffix().toLower();
            const bool image = asset.value("type") == "Image";
            const bool model = suffix == "glb" || suffix == "gltf" || suffix == "obj";
            if (!image && !model && suffix != "mesh" && suffix != "qmscene" && suffix != "mp4") continue;
            const auto operation = node.value("op").toString();
            const auto clip = node.value("clipName").toString();
            const auto label = operation + " · " + (clip.isEmpty() ? info.fileName() : clip);
            assets.append(QVariantMap{{"label", label}, {"blender", model},
                                      {"url", QUrl::fromLocalFile(file)}, {"node", node.value("id")},
                                      {"operation", operation}, {"version", asset.value("version")}});
        }
        return assets;
    };
    auto *controls = new EditorMenu(canvas);
    controls->addAction(tr("Assets"), canvas, [=] {
        QVariantList entries;
        auto append = [&](const QString& title, const QFileInfo& file, const QUrl& thumbnail) {
            entries.append(QVariantMap{{"title", title}, {"path", file.absoluteFilePath()},
                {"folder", QUrl::fromLocalFile(file.absolutePath())}, {"thumbnail", thumbnail}});
        };
        for (const auto& node : workflow->nodes()) {
            const auto n = node.toMap();
            const auto op = n["op"].toString();
            for (const auto& entry : n["revisions"].toList()) {
                const QFileInfo revision(entry.toString());
                if (!revision.isFile()) continue;
                const auto rendered = revision.dir().filePath("preview.png");
                const auto thumbnail = QFileInfo::exists(rendered) ? rendered :
                    QImageReader(revision.absoluteFilePath()).canRead() ? revision.absoluteFilePath() : QString();
                append(op + tr(" · previous · ") + revision.dir().dirName(), revision,
                       QUrl::fromLocalFile(thumbnail));
            }
            const auto artifact = workflow->artifact(n["id"].toString());
            const QFileInfo file(artifact["path"].toString());
            if (file.isFile())
                append(op + " · " + artifact["type"].toString() + " · " + artifact["version"].toString(),
                       file, artifact["thumbnail"].toUrl());
        }
        std::unique_ptr<QQuickWindow> dialog(EditorDialogs::window(this, "CanvasAssets", {{"entries", entries}}));
        if (!EditorDialogs::exec(dialog.get())) return;
        const auto selected = entries.value(dialog->property("selected").toInt()).toMap();
        if (selected.isEmpty()) return;
        if (dialog->property("choice").toInt() == 1) {
            if (qEnvironmentVariableIsEmpty("QTMESH_TOKEN") &&
                qEnvironmentVariableIsEmpty("QTMESH_CLOUD_TOKEN")) {
                EditorDialogs::notify(this, tr("Cloud quality gate"),
                    tr("Configure QTMESH_CLOUD_TOKEN to use your Cloud rules and submit a scan report."));
                return;
            }
            const auto dir = selected["folder"].toUrl().toLocalFile();
            if (!EditorDialogs::confirm(this, tr("Submit scan report?"),
                                      tr("Scan %1, fetch your Cloud rules and upload the findings to the "
                                         "configured QtMesh Cloud endpoint?")
                                          .arg(dir)))
                return;
            auto *job = new QProcess(canvas);
            job->setWorkingDirectory(dir);
            job->setProcessChannelMode(QProcess::MergedChannels);
            connect(job, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), canvas,
                    [=](int code, QProcess::ExitStatus status) {
                        EditorDialogs::notify(this, tr("Cloud quality gate"),
                            (code == 0 && status == QProcess::NormalExit ? tr("Passed") : tr("Failed")) +
                                "\n" + QString::fromUtf8(job->readAll()).right(2000));
                        job->deleteLater();
                    });
            connect(job, &QProcess::errorOccurred, canvas, [=](QProcess::ProcessError err) {
                if (err == QProcess::FailedToStart) {
                    EditorDialogs::notify(this, tr("Cloud quality gate"), job->errorString());
                    job->deleteLater();
                }
            });
            job->start(QCoreApplication::applicationFilePath(),
                       {"scan", dir, "--strict-upload", "--fail-on", "error"});
            return;
        }
        const QVariant previewTitle = selected["title"];
        const QVariant previewUrl = selected["thumbnail"];
        if (!previewUrl.toUrl().isEmpty() &&
            !QMetaObject::invokeMethod(canvas->item, "openPreview",
                                       Q_ARG(QVariant, previewTitle), Q_ARG(QVariant, previewUrl)))
            EditorDialogs::notify(this, tr("Workflow assets"), tr("Could not open the preview."));
    });
    auto *planner = new QAction(tr("Plan workflow…"), canvas);
    connect(planner, &QAction::triggered, canvas,
            [=] { showCanvasPlanner(this, workflow, &canvas->plannerSession); });
    rootContext()->setContextProperty("canvasPlanner", planner);
    auto *batch = new QAction(tr("Batch inputs…"), canvas);
    connect(batch, &QAction::triggered, canvas, [=] {
        const auto files =
            EditorDialogs::select(this, EditorDialogs::Selection::Multiple, tr("Add one workflow branch per input"));
        if (workflow->batch(canvas->item->property("selected").toString(), files))
            QMetaObject::invokeMethod(canvas->item, "fit", Qt::QueuedConnection);
    });
    rootContext()->setContextProperty("canvasBatch", batch);
    auto *templates = controls->addMenu(tr("Templates"));
    controls->addSeparator();
    for (const auto &file : QDir(":/workflows").entryList({"*.qmcanvas"}, QDir::Files)) {
        templates->addAction(QFileInfo(file).completeBaseName(), canvas, [=] {
            if (!workflow->busy() && confirmCanvasChanges() && workflow->load(":/workflows/" + file)) {
                canvas->plannerSession.conversations.clear();
                QMetaObject::invokeMethod(canvas->item, "fit", Qt::QueuedConnection);
            }
        });
    }
    templates->addSeparator();
    templates->addAction(tr("Save reusable template…"), canvas, [=] {
        const auto path = EditorDialogs::pick(this, EditorDialogs::Selection::Save, tr("Save workflow without local file references"), {}, "*.qmcanvas", "qmcanvas");
        if (!path.isEmpty() && !workflow->save(path, true))
            EditorDialogs::notify(this, tr("Canvas"), tr("Could not save template."));
    });
    templates->addAction(tr("Open saved revision…"), canvas, [=] {
        const auto project =
            EditorDialogs::pick(this, EditorDialogs::Selection::Open, tr("Select project"), {}, "*.qmcanvas");
        if (project.isEmpty())
            return;
        if (!QDir(project + ".revisions").exists()) {
            EditorDialogs::notify(this, tr("History"), tr("No previous saves for this file."));
            return;
        }
        const auto path = EditorDialogs::pick(this, EditorDialogs::Selection::Open, tr("Open previous save"),
                                                       project + ".revisions", "*.qmcanvas");
        if (!path.isEmpty() && !workflow->busy() && confirmCanvasChanges() && workflow->load(path)) {
            canvas->plannerSession.conversations.clear();
            QMetaObject::invokeMethod(canvas->item, "fit", Qt::QueuedConnection);
        }
    });
    controls->addAction(tr("New"), canvas, [=] {
        if (workflow->busy())
            return;
        if (workflow->hasUnsavedChanges() &&
            EditorDialogs::choose(this, tr("Unsaved workflow"),
                tr("Discard unsaved changes and start a new workflow?"), {tr("Discard"), tr("Cancel")}) != 0)
            return;
        workflow->newWorkflow();
        canvas->plannerSession.conversations.clear();
    });
    controls->addAction(tr("Open workflow"), canvas, [=] {
        const auto path =
            EditorDialogs::pick(this, EditorDialogs::Selection::Open, tr("Open workflow"), {}, "*.qmcanvas");
        if (path.isEmpty() || workflow->busy() || !confirmCanvasChanges())
            return;
        if (workflow->load(path)) {
            canvas->plannerSession.conversations.clear();
            QMetaObject::invokeMethod(canvas->item, "fit", Qt::QueuedConnection);
        } else
            EditorDialogs::notify(this, tr("Canvas"), tr("Cannot open this workflow."));
    });
    controls->addAction(tr("Save as"), canvas, [=] {
        const auto path =
            EditorDialogs::pick(this, EditorDialogs::Selection::Save, tr("Save workflow"), {}, "*.qmcanvas", "qmcanvas");
        if (!path.isEmpty() && !workflow->save(path))
            EditorDialogs::notify(this, tr("Canvas"), tr("Cannot save this workflow."));
    });
    auto *chooseInput = new QAction(tr("Choose file…"), canvas);
    connect(chooseInput, &QAction::triggered, canvas, [=] {
        const auto id = canvas->item->property("selected").toString();
        if (id.isEmpty() || workflow->busy())
            return;
        if (!canvas->item->property("sourceSelected").toBool())
            return;
        const bool image = canvas->item->property("imageSelected").toBool();
        const bool scene = canvas->item->property("sceneSelected").toBool();
        const auto filter = scene ? tr("QtMesh scenes (*.qmscene)") :
            image ? tr("Images (*.png *.jpg *.jpeg *.webp *.bmp *.tif *.tiff);;All files (*)")
                  : tr("Meshes (*.glb *.gltf *.obj *.fbx *.dae *.mesh *.ply *.stl);;All files (*)");
        const bool audio = canvas->item->property("audioSelected").toBool();
        const auto path =
            EditorDialogs::pick(this, EditorDialogs::Selection::Open, audio   ? tr("Choose audio")
                                         : scene ? tr("Choose scene") : image ? tr("Choose reference image")
                                                 : tr("Choose mesh"),
                                         {}, audio ? tr("Audio (*.wav);;All files (*)") : filter);
        if (!path.isEmpty())
            workflow->edit(id, path);
    });
    rootContext()->setContextProperty("canvasChooseInput", chooseInput);
    controls->addAction(tr("Import editor selection"), canvas, [=] {
        if (workflow->busy())
            return;
        auto *selection = SelectionSet::getSingleton();
        Ogre::SceneNode *node = nullptr;
        if (selection->hasNodes())
            node = *selection->getNodesSelectionList().begin();
        else if (selection->hasEntities())
            node = (*selection->getEntitiesSelectionList().begin())->getParentSceneNode();
        if (!node) {
            EditorDialogs::notify(this, tr("Canvas"),
                                     tr("Select a mesh in the editor first."));
            return;
        }
        const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
                               "/canvas/" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!QDir().mkpath(directory))
            return;
        const auto path = directory + "/selection.glb";
        const bool rendering = m_pTimer && m_pTimer->isActive();
        if (rendering)
            m_pTimer->stop();
        AnimationControlController::instance()->suspendPollTimer();
        const auto restore = qScopeGuard([&] {
            AnimationControlController::instance()->resumePollTimer();
            if (rendering)
                m_pTimer->start();
        });
        try {
            if (MeshImporterExporter::exporter(node, path, "glTF 2.0 Binary (*.glb)") == 0) {
                workflow->edit(workflow->add("Import mesh", 40, 40), path);
                return;
            }
        } catch (const std::exception &) {
        }
        EditorDialogs::notify(this, tr("Canvas"), tr("Could not snapshot the selected mesh."));
    });
    auto *openArtifact = controls->addAction(tr("Open in editor"), canvas, [=] {
        const auto source = canvas->item->property("meshArtifact").toString();
        if (source.isEmpty())
            return;
        const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
                               "/canvas-edits/" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto workingCopy = QDir(directory).filePath(QFileInfo(source).fileName());
        if (!QDir().mkpath(directory) || !QFile::copy(source, workingCopy)) {
            EditorDialogs::notify(this, tr("Canvas"), tr("Could not create an editable copy."));
            return;
        }
        openLaunchFiles({workingCopy});
    });
    rootContext()->setContextProperty("canvasOpenArtifact", openArtifact);
    controls->addAction(tr("Save artifact"), canvas, [=] {
        const auto source = workflow->artifact(canvas->item->property("selected").toString())
                                .value("path")
                                .toString();
        if (source.isEmpty())
            return;
        const auto revision = QFileInfo(source).dir();
        const auto entries = revision.entryList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot);
        if (entries.size() > (entries.contains("preview.png") ? 2 : 1)) {
            const auto parentDir = EditorDialogs::pick(this, EditorDialogs::Selection::Folder, tr("Choose destination for artifact bundle"));
            if (parentDir.isEmpty())
                return;
            QTemporaryDir staging(QDir(parentDir).filePath(".canvas-export-XXXXXX"));
            if (!staging.isValid()) {
                EditorDialogs::notify(this, tr("Canvas"), tr("Cannot create bundle."));
                return;
            }
            QDirIterator it(revision.absolutePath(), QDir::Files | QDir::NoSymLinks,
                            QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const auto file = it.next(), relative = revision.relativeFilePath(file);
                if (relative == "preview.png")
                    continue;
                const auto dest = staging.filePath(relative);
                if (!QDir().mkpath(QFileInfo(dest).absolutePath()) || !QFile::copy(file, dest)) {
                    EditorDialogs::notify(this, tr("Canvas"), tr("Cannot copy bundle files."));
                    return;
                }
            }
            const auto finalDir = QDir(parentDir).filePath("canvas-" + revision.dirName());
            if (!QDir().rename(staging.path(), finalDir))
                EditorDialogs::notify(this, tr("Canvas"),
                    tr("Cannot publish bundle. Check for an existing revision in the destination."));
            return;
        }
        const auto path =
            EditorDialogs::pick(this, EditorDialogs::Selection::Save, tr("Save artifact"), QFileInfo(source).fileName());
        if (path.isEmpty()) return;
        if (source.endsWith(".qmscene",Qt::CaseInsensitive)) {
            QJsonObject scene;
            const auto error=Cinematic::read(source,scene);
            if (!error.isEmpty()) { EditorDialogs::notify(this,tr("Canvas"),error); return; }
            Cinematic::rebaseAssets(scene,QFileInfo(source).absoluteDir(),QFileInfo(path).absoluteDir());
            // Validate the relocated scene, not only the source, so a broken
            // export is reported here instead of by its next reader.
            if (const auto invalid=Cinematic::validate(scene,path); !invalid.isEmpty()) {
                EditorDialogs::notify(this,tr("Canvas"),invalid);
                return;
            }
            const auto bytes=QJsonDocument(scene).toJson();
            QFile dest(path);
            if (dest.open(QIODevice::WriteOnly|QIODevice::NewOnly)) {
                if (dest.write(bytes)==bytes.size() && dest.flush()) return;
                dest.remove();
            }
            EditorDialogs::notify(this,tr("Canvas"),tr("Cannot save scene. Choose a writable, unused file name."));
            return;
        }
        if (!QFile::copy(source, path))
            EditorDialogs::notify(this, tr("Canvas"), tr("Choose a writable, unused file name."));
    });
    auto *saveThumbnail = new QAction(tr("Save preview image…"), canvas);
    connect(saveThumbnail, &QAction::triggered, canvas, [=] {
        const auto source = canvas->item->property("previewImageUrl").toUrl().toLocalFile();
        if (source.isEmpty())
            return;
        const QFileInfo info(source);
        const auto suffix = info.suffix();
        const auto destination = EditorDialogs::pick(this, EditorDialogs::Selection::Save,
            tr("Save preview image"), info.fileName(), {}, suffix);
        if (destination.isEmpty()) return;
        if (QFileInfo(destination).canonicalFilePath() == info.canonicalFilePath())
            return;
        QFile input(source);
        QSaveFile output(destination);
        bool ok = input.open(QIODevice::ReadOnly) && output.open(QIODevice::WriteOnly);
        while (ok && !input.atEnd()) {
            const auto chunk = input.read(64 * 1024);
            ok = !chunk.isEmpty() && output.write(chunk) == chunk.size();
        }
        if (!ok || !output.commit())
            EditorDialogs::notify(this, tr("Canvas"), tr("Could not save the preview image."));
    });
    rootContext()->setContextProperty("canvasSaveThumbnail", saveThumbnail);
    rootContext()->setContextProperty("workflowTools", EditorActions::model(controls->actions()));
    connect(this, &MainWindow::canvasLoaded, canvas, [canvas](QQuickItem* item) { canvas->item = item; });
    return canvas;
}
