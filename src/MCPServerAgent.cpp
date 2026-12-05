/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/

// MCP tools behind the AI agent harness v3 (epic #1000): deterministic asset
// verification (#1006), visual inspection (#1004), the standalone reference
// image step (#1007), agent diagnostics (#1005) and the batch asset factory
// (#1008). Thin wrappers over AIAgentVerifier / AIVisualInspection /
// AssetBatch; the batch runner drives the same MCP tools the agent uses.

#include "MCPServer.h"

#include "AIAgentManager.h"
#include "AIAgentVerifier.h"
#include "AIModelLifecycle.h"
#include "AIVisualInspection.h"
#include "AppStorage.h"
#include "AssetBatch.h"
#include "CLIPipeline.h"
#include "LLMManager.h"
#include "Manager.h"
#include "SelectionSet.h"
#include "SentryReporter.h"

#include <OgreEntity.h>
#include <OgreHardwareBuffer.h>
#include <OgreMesh.h>
#include <OgreSceneNode.h>
#include <OgreSubMesh.h>
#include <OgreTextureManager.h>

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

#include <QRegularExpression>

#include <cmath>
#include <map>

namespace {

Ogre::Entity* resolveEntity(const QString& name)
{
    Manager* mgr = Manager::getSingletonPtr();
    if (!mgr) return nullptr;
    const QList<Ogre::Entity*> all = mgr->getEntities();
    if (!name.isEmpty()) {
        for (Ogre::Entity* e : all) {
            if (QString::fromStdString(e->getName()) == name) return e;
            if (e->getParentSceneNode() && QString::fromStdString(e->getParentSceneNode()->getName()) == name) return e;
        }
        return nullptr;
    }
    if (SelectionSet* sel = SelectionSet::getSingleton())
        if (sel->getEntitiesCount() > 0) return sel->getEntity(0);
    return all.isEmpty() ? nullptr : all.first();
}

int uvChannels(const Ogre::VertexData* vd)
{
    if (!vd) return 0;
    int n = 0;
    for (const auto& el : vd->vertexDeclaration->getElements())
        if (el.getSemantic() == Ogre::VES_TEXTURE_COORDINATES) ++n;
    return n;
}

bool hasSemantic(const Ogre::VertexData* vd, Ogre::VertexElementSemantic s)
{
    return vd && vd->vertexDeclaration->findElementBySemantic(s) != nullptr;
}

// Triangles with a repeated corner index (cheap, exact; zero-area slivers need
// positions and are the mesh validator's job).
unsigned degenerateTriangles(const Ogre::SubMesh* sm)
{
    const Ogre::IndexData* id = sm->indexData;
    if (!id || !id->indexBuffer || id->indexCount < 3) return 0;
    Ogre::HardwareIndexBuffer* buf = id->indexBuffer.get();
    const bool wide = buf->getType() == Ogre::HardwareIndexBuffer::IT_32BIT;
    void* raw = buf->lock(id->indexStart * buf->getIndexSize(), id->indexCount * buf->getIndexSize(), Ogre::HardwareBuffer::HBL_READ_ONLY);
    unsigned bad = 0;
    for (size_t i = 0; i + 2 < id->indexCount; i += 3) {
        const unsigned a = wide ? static_cast<const uint32_t*>(raw)[i] : static_cast<const uint16_t*>(raw)[i];
        const unsigned b = wide ? static_cast<const uint32_t*>(raw)[i + 1] : static_cast<const uint16_t*>(raw)[i + 1];
        const unsigned c = wide ? static_cast<const uint32_t*>(raw)[i + 2] : static_cast<const uint16_t*>(raw)[i + 2];
        if (a == b || b == c || a == c) ++bad;
    }
    buf->unlock();
    return bad;
}

void countSkin(const Ogre::Mesh::VertexBoneAssignmentList& list, std::map<size_t, int>& perVertex)
{
    for (const auto& kv : list) if (kv.second.weight > 0.0f) ++perVertex[kv.first];
}

} // namespace

static QJsonObject probeEntityForVerification(Ogre::Entity* entity)
{
    QJsonObject p;
    if (!entity) { p["vertices"] = 0; p["triangles"] = 0; return p; }
    const MeshInfo info = CLIPipeline::extractMeshInfo(entity, QString());
    p["entity"] = QString::fromStdString(entity->getName());
    p["vertices"] = static_cast<double>(info.vertices);
    p["triangles"] = static_cast<double>(info.triangles);
    p["submeshes"] = static_cast<double>(info.submeshes);
    p["materialCount"] = info.materials.size();
    p["hasSkeleton"] = !info.skeletonName.isEmpty() && info.boneCount > 0;
    p["boneCount"] = info.boneCount;
    const Ogre::Vector3 mn = info.bbMin, mx = info.bbMax;
    p["nonFinite"] = !(std::isfinite(mn.x) && std::isfinite(mn.y) && std::isfinite(mn.z)
                       && std::isfinite(mx.x) && std::isfinite(mx.y) && std::isfinite(mx.z));
    p["boundsSize"] = QJsonArray{mx.x - mn.x, mx.y - mn.y, mx.z - mn.z};

    QJsonArray anims;
    for (const auto& a : info.animations) anims.append(QJsonObject{{"name", a.name}, {"duration", a.duration}});
    p["animations"] = anims;

    int missing = 0;
    for (const QString& t : info.textures)
        if (!Ogre::TextureManager::getSingleton().resourceExists(t.toStdString())) ++missing;
    p["missingTextures"] = missing;

    const Ogre::MeshPtr mesh = entity->getMesh();
    int uv = 0;
    bool normals = true;
    unsigned degenerate = 0;
    if (mesh) {
        if (mesh->sharedVertexData) {
            uv = qMax(uv, uvChannels(mesh->sharedVertexData));
            normals = normals && hasSemantic(mesh->sharedVertexData, Ogre::VES_NORMAL);
        }
        for (unsigned i = 0; i < mesh->getNumSubMeshes(); ++i) {
            Ogre::SubMesh* sm = mesh->getSubMesh(i);
            if (!sm->useSharedVertices && sm->vertexData) {
                uv = qMax(uv, uvChannels(sm->vertexData));
                normals = normals && hasSemantic(sm->vertexData, Ogre::VES_NORMAL);
            }
            degenerate += degenerateTriangles(sm);
        }
        std::map<size_t, int> shared;
        countSkin(mesh->getBoneAssignments(), shared);
        double skinned = static_cast<double>(shared.size());
        int maxInfl = 0;
        for (const auto& kv : shared) maxInfl = qMax(maxInfl, kv.second);
        for (unsigned i = 0; i < mesh->getNumSubMeshes(); ++i) {
            std::map<size_t, int> per;
            countSkin(mesh->getSubMesh(i)->getBoneAssignments(), per);
            skinned += static_cast<double>(per.size());
            for (const auto& kv : per) maxInfl = qMax(maxInfl, kv.second);
        }
        p["skinnedVertices"] = skinned;
        p["maxInfluences"] = maxInfl;
    }
    p["uvChannels"] = uv;
    p["hasNormals"] = normals;
    p["degenerateTriangles"] = static_cast<double>(degenerate);
    return p;
}

QJsonObject MCPServer::toolVerifyAsset(const QJsonObject& args)
{
    using namespace AIAgentVerify;
    Policy policy = Policy::fromJson(args.value("policy").toObject());
    if (args.contains("max_triangles")) policy.maxTriangles = args.value("max_triangles").toInt();
    if (args.contains("require_skeleton")) policy.requireSkeleton = args.value("require_skeleton").toBool();
    if (args.contains("require_skin")) policy.requireSkin = args.value("require_skin").toBool();
    if (args.contains("require_uv")) policy.requireUv = args.value("require_uv").toBool();
    if (args.contains("min_animations")) policy.minAnimations = args.value("min_animations").toInt();
    for (const QJsonValue& v : args.value("require_animations").toArray()) policy.requireAnimations << v.toString();
    QStringList cats;
    for (const QJsonValue& v : args.value("categories").toArray()) cats << v.toString();

    Ogre::Entity* entity = resolveEntity(args.value("entity_name").toString());
    if (!entity && !args.value("entity_name").toString().isEmpty())
        return makeErrorResult(QStringLiteral("Error: no entity named '%1' — get_scene_info lists the names").arg(args.value("entity_name").toString()));
    const QJsonObject probe = probeEntityForVerification(entity);
    const Result r = verifyProbe(probe, policy, cats);
    SentryReporter::addBreadcrumb("ai.agent.verify", QStringLiteral("verify_asset %1").arg(verdictName(r.verdict)));
    return makeSuccessResult(QString::fromUtf8(QJsonDocument(r.toJson()).toJson(QJsonDocument::Compact)));
}

QJsonObject MCPServer::toolInspectImage(const QJsonObject& args)
{
    using namespace AIVisualInspection;
    static CaptionerInspector inspector;
    QString path = args.value("image_path").toString();
    if (path.isEmpty() && args.value("screenshot").toBool(false)) {
        const QJsonObject shot = callTool(QStringLiteral("take_screenshot"), {});
        if (shot.value("isError").toBool()) return shot;
        const QString text = shot.value("content").toArray().first().toObject().value("text").toString();
        static const QRegularExpression png(R"((\S+\.png))");
        const auto m = png.match(text);
        if (m.hasMatch()) path = m.captured(1);
    }
    if (!inspector.available()) {
        const QJsonObject out{{"available", false}, {"status", inspector.status()}, {"outcomes", QJsonArray{}},
                              {"verification", AIAgentVerify::Result().toJson()}};
        return makeSuccessResult(QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
    }
    if (path.isEmpty() || !QFileInfo::exists(path))
        return makeErrorResult(QStringLiteral("Error: image not found: %1 (pass image_path, or screenshot:true)").arg(path));
    QVector<VisualCheck> checks;
    for (const QJsonValue& v : args.value("checks").toArray()) {
        VisualCheck c;
        if (!checkFromId(v.toString(), &c))
            return makeErrorResult(QStringLiteral("Error: unknown check '%1' (%2)").arg(v.toString(), allCheckIds().join(", ")));
        checks << c;
    }
    if (checks.isEmpty()) checks << VisualCheck::ReferenceSuitability;
    const bool blocking = args.value("blocking").toBool(false);
    const QVector<Outcome> outcomes = inspect(inspector, path, checks, args.value("context").toString());
    QJsonArray arr;
    for (const Outcome& o : outcomes) arr.append(o.toJson());
    const QJsonObject out{{"available", true}, {"status", inspector.status()}, {"image", path}, {"outcomes", arr},
                          {"verification", toVerifyResult(outcomes, blocking).toJson()}};
    SentryReporter::addBreadcrumb("ai.agent.verify", QStringLiteral("inspect_image %1 checks").arg(checks.size()));
    return makeSuccessResult(QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
}

QJsonObject MCPServer::toolGenerateReferenceImage(const QJsonObject& args)
{
    const QString prompt = args.value("prompt").toString().trimmed();
    if (prompt.isEmpty()) return makeErrorResult("Error: 'prompt' is required.");
    QString out = args.value("output_path").toString();
    if (out.isEmpty())
        out = QDir(QDir(AppStorage::persistentRoot()).filePath(QStringLiteral("generated_sources")))
                  .filePath(QStringLiteral("reference_%1.png").arg(QDateTime::currentMSecsSinceEpoch()));
    QDir().mkpath(QFileInfo(out).absolutePath());
    m_toolCancelRequested = false;
    const int rc = CLIPipeline::generateSourceImageFromPrompt(prompt, args.value("image_model").toString(), out,
                                                              args.value("reference_image").toString());
    if (m_toolCancelRequested) return makeErrorResult(QStringLiteral("cancelled"));
    if (rc != 0 || !QFileInfo::exists(out))
        return makeErrorResult("Image generation failed — download FLUX.2-klein-4B in AI Model Settings (or install an SD checkpoint).");
    SentryReporter::addBreadcrumb("ai.tool_call", "generate_reference_image");
    return makeSuccessResult(QStringLiteral("Generated reference image: %1").arg(out));
}

QJsonObject MCPServer::toolAgentStatus(const QJsonObject&)
{
    AIVisualInspection::CaptionerInspector inspector;
    const QString model = LLMManager::instance()->currentModelName();
    QJsonObject out{
        {"model", model},
        {"capabilities", AIVisualInspection::ModelCapabilities::fromModelName(model).toJson()},
        {"visual", QJsonObject{{"available", inspector.available()}, {"status", inspector.status()}}},
        {"memory", AIAgentManager::instance()->lifecycleDiagnostics()},
    };
    return makeSuccessResult(QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
}

// ------------------------------------------------------------------ batch

namespace {

QString textOf(const QJsonObject& r) { return r.value("content").toArray().first().toObject().value("text").toString(); }

class McpStageRunner : public AssetBatch::StageRunner
{
public:
    McpStageRunner(MCPServer* s, const QString& sourceFolder) : m_srv(s), m_source(sourceFolder) {}

    // Only ever removes what THIS batch created — the user's own scene is theirs.
    void prepareAsset(const AssetBatch::Asset&) override
    {
        Manager* mgr = Manager::getSingletonPtr();
        if (!mgr) return;
        for (const QString& n : std::as_const(m_owned)) {
            const std::string nm = n.toStdString();
            if (mgr->getSceneMgr()->hasSceneNode(nm)) {
                Ogre::SceneNode* node = mgr->getSceneMgr()->getSceneNode(nm);
                if (SelectionSet* sel = SelectionSet::getSingleton()) sel->removeOne(node);
                mgr->destroySceneNode(node);   // no UndoManager::clear(): the user's history stays
            }
        }
        m_owned.clear();
    }

    bool restoreCheckpoint(const AssetBatch::Asset&, const QString& checkpoint) override
    {
        if (!QFileInfo::exists(checkpoint)) return false;
        const QStringList before = nodeNames();
        const QJsonObject res = m_srv->callTool(QStringLiteral("load_mesh"), {{"path", checkpoint}});
        if (res.value("isError").toBool()) return false;
        adopt(before);
        selectOnly();
        return !m_owned.isEmpty();
    }

    AssetBatch::StageResult run(const AssetBatch::Asset& a, const AssetBatch::StageDef& st, const QString& outDir) override
    {
        using namespace AssetBatch;
        QDir().mkpath(outDir);
        const QString stem = QDir(outDir).filePath(a.name);
        StageResult r;
        const auto call = [&](const QString& tool, const QJsonObject& args, bool* ok) {
            const QJsonObject res = m_srv->callTool(tool, args);
            *ok = !res.value("isError").toBool();
            return textOf(res);
        };
        bool ok = false;
        const AIAgentVerify::Policy base = [&] {
            AIAgentVerify::Policy p;
            p.maxTriangles = a.requirements.maxTriangles;
            return p;
        }();
        const auto verify = [&](AIAgentVerify::Policy p, const QStringList& cats) {
            QJsonObject args{{"policy", p.toJson()}, {"categories", QJsonArray::fromStringList(cats)}};
            const QString text = call(QStringLiteral("verify_asset"), args, &ok);
            r.hasVerification = ok;
            if (ok) r.verification = AIAgentVerify::Result::fromJson(QJsonDocument::fromJson(text.toUtf8()).object());
            r.ok = ok;
            r.message = ok ? r.verification.toPromptLine() : text;
        };

        const QStringList before = nodeNames();
        if (st.id == QLatin1String("generate")) {
            const QString src = QDir(m_source).filePath(a.source);
            const QString text = call(QStringLiteral("generate_mesh_from_image"), {{"image_path", src}, {"remove_bg", true}}, &ok);
            r.ok = ok; r.message = text.left(200);
            r.artifacts["referenceImage"] = src;
            if (ok) { adopt(before); selectOnly(); }
            r.fatal = !ok && (text.contains("not found") || text.contains("not a supported"));
        } else if (st.id == QLatin1String("simplify")) {
            Ogre::Entity* e = resolveEntity({});
            const double tris = probeEntityForVerification(e).value("triangles").toDouble();
            if (tris <= a.requirements.maxTriangles) { r.ok = true; r.message = QStringLiteral("%1 triangles — within budget").arg(tris); }
            else {
                const QString text = call(QStringLiteral("decimate_mesh"), {{"target_tris", a.requirements.maxTriangles}}, &ok);
                r.ok = ok; r.message = text.left(200);
            }
        } else if (st.id == QLatin1String("validate")) {
            verify(base, {"geometry", "material"});
        } else if (st.id == QLatin1String("rig")) {
            const QString tmpl = !a.requirements.skeletonTemplate.isEmpty() ? a.requirements.skeletonTemplate
                                 : (a.type == AssetType::Creature ? QStringLiteral("generic") : QStringLiteral("humanoid"));
            const QString text = call(QStringLiteral("auto_rig"), {{"template", tmpl}, {"skin", true}}, &ok);
            r.ok = ok; r.message = text.left(200);
        } else if (st.id.startsWith(QLatin1String("animate_"))) {
            const QString text = call(QStringLiteral("generate_motion"), {{"prompt", st.id.mid(8)}}, &ok);
            r.ok = ok; r.message = text.left(200);
        } else if (st.id == QLatin1String("validate_rig")) {
            AIAgentVerify::Policy p = base;
            p.requireSkeleton = true; p.requireSkin = true; p.requireAnimations = a.requirements.animations;
            verify(p, {"rigging", "animation"});
        } else if (st.id == QLatin1String("uv")) {
            const QJsonObject probe = probeEntityForVerification(resolveEntity({}));
            if (probe.value("uvChannels").toInt() > 0) { r.ok = true; r.message = QStringLiteral("UVs present"); }
            else { const QString text = call(QStringLiteral("auto_uv_unwrap"), {}, &ok); r.ok = ok; r.message = text.left(200); }
        } else if (st.id == QLatin1String("render")) {
            const QString png = stem + QStringLiteral("_preview.png");
            const QString text = call(QStringLiteral("take_screenshot"), {{"path", png}}, &ok);
            r.ok = ok && QFileInfo::exists(png); r.message = text.left(200);
            r.artifacts["preview"] = png;
        } else if (st.id == QLatin1String("visual_qa")) {
            const QString png = a.artifacts.value("preview").toString();
            const QJsonObject args{{"image_path", png}, {"checks", QJsonArray{"render_defects"}}};
            const QString text = call(QStringLiteral("inspect_image"), args, &ok);
            r.ok = true;   // a VLM opinion never fails the asset
            if (!ok) { r.warnings << QStringLiteral("visual QA unavailable: %1").arg(text.left(100)); return r; }
            const QJsonObject o = QJsonDocument::fromJson(text.toUtf8()).object();
            if (!o.value("available").toBool()) { r.warnings << QStringLiteral("visual QA skipped (no vision model)"); return r; }
            r.hasVerification = true;
            r.verification = AIAgentVerify::Result::fromJson(o.value("verification").toObject());
            r.message = r.verification.toPromptLine();
        } else if (st.id == QLatin1String("export")) {
            selectOnly();
            const QString fmt = a.requirements.exportFormat.toLower();
            const QString path = stem + QStringLiteral("_final.") + fmt;
            const QString format = fmt == QLatin1String("glb") ? QStringLiteral("glTF 2.0 Binary (*.glb)")
                                 : fmt == QLatin1String("fbx") ? QStringLiteral("Autodesk FBX (*.fbx)") : QString();
            QJsonObject args{{"path", path}};
            if (!format.isEmpty()) args["format"] = format;
            const QString text = call(QStringLiteral("export_mesh"), args, &ok);
            r.ok = ok && QFileInfo::exists(path); r.message = text.left(200);
            r.artifacts["finalMesh"] = path;
        } else {
            r.message = QStringLiteral("unknown stage %1").arg(st.id);
        }
        // Scene-changing stages leave a mesh checkpoint so a resumed batch can reload it
        // instead of running the next stage on an empty scene.
        const bool changesScene = st.id == QLatin1String("generate") || st.id == QLatin1String("simplify")
                               || st.id == QLatin1String("rig") || st.id == QLatin1String("uv")
                               || st.id.startsWith(QLatin1String("animate_"));
        if (r.ok && changesScene) {
            const QString cp = stem + QStringLiteral("_") + st.id + QStringLiteral(".glb");
            selectOnly();
            const QString text = call(QStringLiteral("export_mesh"),
                                      {{"path", cp}, {"format", QStringLiteral("glTF 2.0 Binary (*.glb)")}}, &ok);
            if (ok && QFileInfo::exists(cp)) r.artifacts["checkpoint"] = cp;
            else r.warnings << QStringLiteral("could not save a resume checkpoint after %1: %2").arg(st.id, text.left(100));
        }
        return r;
    }

private:
    static QStringList nodeNames()
    {
        QStringList out;
        if (Manager* mgr = Manager::getSingletonPtr())
            for (Ogre::Entity* e : mgr->getEntities())
                if (e->getParentSceneNode()) out << QString::fromStdString(e->getParentSceneNode()->getName());
        return out;
    }
    void adopt(const QStringList& before)
    {
        for (const QString& n : nodeNames())
            if (!before.contains(n) && !m_owned.contains(n)) m_owned << n;
    }
    void selectOnly()
    {
        // the node THIS batch created, never "the first selected / first scene entity" (the user's mesh)
        if (!m_owned.isEmpty())
            m_srv->callTool(QStringLiteral("select_entity"), {{"name", m_owned.first()}});
    }
    MCPServer* m_srv;
    QString m_source;
    QStringList m_owned;   ///< scene nodes this batch created for the current asset
};

} // namespace

QJsonObject MCPServer::toolBatchAssets(const QJsonObject& args)
{
    using namespace AssetBatch;
    const QString src = args.value("source_folder").toString();
    const QString out = args.value("output_folder").toString();
    if (src.isEmpty() || !QDir(src).exists()) return makeErrorResult(QStringLiteral("Error: source_folder not found: %1").arg(src));
    if (out.isEmpty()) return makeErrorResult("Error: 'output_folder' is required.");
    Requirements req;
    if (args.contains("max_triangles")) req.maxTriangles = args.value("max_triangles").toInt();
    if (args.contains("rig")) req.rig = args.value("rig").toBool();
    if (args.contains("export_format")) req.exportFormat = args.value("export_format").toString();
    if (args.contains("visual_qa")) req.visualQa = args.value("visual_qa").toBool();
    if (args.contains("animations")) {
        req.animations.clear();
        for (const QJsonValue& v : args.value("animations").toArray()) req.animations << v.toString();
    }
    const QString manifestPath = args.value("manifest_path").toString(QDir(out).filePath("batch_manifest.json"));
    Manifest previous;
    QString err;
    const bool havePrev = args.value("resume").toBool(true) && QFileInfo::exists(manifestPath) && Manifest::load(manifestPath, &previous, &err);
    Manifest m = buildManifest(src, out, req, havePrev ? &previous : nullptr);
    if (m.assets.isEmpty()) return makeErrorResult(QStringLiteral("Error: no images (%1) found in %2").arg(supportedImageExtensions().join(", "), src));

    RunOptions opt;
    opt.dryRun = args.value("dry_run").toBool(false);
    opt.maxAttempts = args.value("max_attempts").toInt(2);
    opt.cancelled = [this] { return m_toolCancelRequested; };
    opt.progress = [this](const QString& a, const QString& s, int d, int t) {
        emit toolProgress(QStringLiteral("batch_assets"), QStringLiteral("%1: %2").arg(a, s), d, t);
    };
    QString persistError;
    opt.checkpoint = [&](const Manifest& mm) {
        QString e;
        if (!mm.save(manifestPath, &e) && persistError.isEmpty()) persistError = e.isEmpty() ? QStringLiteral("write failed") : e;
    };
    if (!opt.dryRun) {   // fail before spending minutes of model time on a run that cannot be resumed
        QString e;
        QDir().mkpath(QFileInfo(manifestPath).absolutePath());
        if (!m.save(manifestPath, &e))
            return makeErrorResult(QStringLiteral("Error: cannot write the manifest %1: %2").arg(manifestPath, e));
    }
    m_toolCancelRequested = false;
    McpStageRunner runner(this, src);
    const QJsonObject summary = AssetBatch::run(m, runner, opt);
    QString saveErr;
    if (!m.save(manifestPath, &saveErr) && persistError.isEmpty()) persistError = saveErr;
    SentryReporter::addBreadcrumb("ai.agent.batch", QStringLiteral("%1 assets, %2 completed, %3 review")
                                      .arg(summary.value("total").toInt()).arg(summary.value("completed").toInt()).arg(summary.value("needsReview").toInt()));
    QJsonObject result = summary;
    result["manifest"] = manifestPath;
    result["dryRun"] = opt.dryRun;
    if (!persistError.isEmpty()) {
        result["manifestError"] = persistError;
        return makeErrorResult(QStringLiteral("Batch finished but the manifest could not be saved (%1): %2")
                                   .arg(manifestPath, QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact))));
    }
    return makeSuccessResult(QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact)));
}

void MCPServer::appendAgentToolDefs(QJsonArray& tools)
{
    const auto str = [](const char* d) { return QJsonObject{{"type", "string"}, {"description", d}}; };
    const auto num = [](const char* d) { return QJsonObject{{"type", "integer"}, {"description", d}}; };
    const auto boolean = [](const char* d) { return QJsonObject{{"type", "boolean"}, {"description", d}}; };
    const auto strs = [](const char* d) {
        return QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}}, {"description", d}};
    };
    const auto add = [&](const char* name, const char* desc, QJsonObject props, const QStringList& required) {
        QJsonObject schema{{"type", "object"}, {"properties", props}};
        if (!required.isEmpty()) schema["required"] = QJsonArray::fromStringList(required);
        tools.append(buildToolDefinition(QString::fromLatin1(name), QString::fromLatin1(desc), schema));
    };
    add("verify_asset",
        "Objective postcondition check of a mesh asset computed by the editor (never guessed): triangle budget, degenerate faces, normals, UVs, "
        "materials/textures, skeleton, skin coverage and influences, animations. Returns {verdict: pass|warning|retryable_failure|fatal_failure, "
        "checks[], suggestedCapabilities}. Read-only. Use after generating, simplifying, rigging or animating.",
        {{"entity_name", str("Entity to check; default: the selected / only mesh")},
         {"max_triangles", num("Triangle budget (0 = none)")},
         {"require_skeleton", boolean("A skeleton must exist")}, {"require_skin", boolean("Skin weights must cover the mesh")},
         {"require_uv", boolean("UV coordinates must exist")}, {"min_animations", num("Minimum number of animations")},
         {"require_animations", strs("Animation names that must exist, e.g. [\"idle\",\"walk\"]")},
         {"categories", strs("Subset of: geometry, material, rigging, animation (default all)")}}, {});
    add("inspect_image",
        "Visual QA with a local vision model: answers semantic questions about an image or the viewport (whole subject in frame, plain background, "
        "pose, render defects, material/composition match). Returns {available, outcomes[], verification}. When no vision model is installed it "
        "reports available:false and the visual step must be skipped. Objective mesh facts belong to verify_asset, not here.",
        {{"image_path", str("Image to inspect")}, {"screenshot", boolean("Inspect a fresh viewport screenshot instead")},
         {"checks", strs("Any of: subject_visible, plain_background, pose_suitable, reference_suitability, render_defects, material_mismatch, composition")},
         {"context", str("What was requested (for material_mismatch / composition)")},
         {"blocking", boolean("Treat a failed check as a retryable failure (reference images) instead of a warning")}}, {});
    add("generate_reference_image",
        "Generate ONLY a reference image from a text prompt (FLUX.2-klein / SD checkpoint, subject-steered: full subject, centred, plain background) so it can be "
        "inspected (inspect_image) before image-to-3D (generate_mesh_from_image image_path). Returns the PNG path.",
        {{"prompt", str("What to draw")}, {"output_path", str("PNG path (default: AppData/generated_sources)")},
         {"reference_image", str("Edit this image with the prompt instead of drawing from scratch")},
         {"image_model", str("Image model name override")}}, {"prompt"});
    add("agent_status",
        "Diagnostics of the AI agent: active model + capabilities (vision, tool calling), whether visual inspection is available, and the model memory policy "
        "(budget, resident orchestrator, swaps). Read-only.", {}, {});
    add("batch_assets",
        "Batch asset factory: scan a folder of source images, classify each (character / creature / prop / environment / uncertain), run the matching "
        "pipeline (image→3D, simplify, validate, rig+skin, animations, render, visual QA, export) and write a resumable manifest. Finished stages are reused "
        "on resume unless the image or requirements changed; uncertain or failing assets are marked needs_review. dry_run only plans.",
        {{"source_folder", str("Folder with the source images (recursive)")}, {"output_folder", str("Where meshes, previews and the manifest go")},
         {"manifest_path", str("Manifest JSON (default: <output_folder>/batch_manifest.json)")},
         {"max_triangles", num("Triangle budget per asset (default 20000, 0 = none)")},
         {"animations", strs("Animations for characters (default idle, walk, run)")}, {"rig", boolean("Rig + skin characters (default true)")},
         {"export_format", str("glb (default) or fbx")}, {"visual_qa", boolean("Run the visual QA stage (default true)")},
         {"resume", boolean("Reuse an existing manifest (default true)")}, {"dry_run", boolean("Plan only, run nothing")},
         {"max_attempts", num("Attempts per stage (default 2)")}},
        {"source_folder", "output_folder"});
}
