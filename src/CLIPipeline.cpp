#include "CLIPipeline.h"
#include "LLMWorker.h"
#include "RigOps.h"
#include "AIMotion/AIMotionCLI.h"
#include "EmbeddedTextureCache.h"
#include "PaintBakeTargets.h"
#include "PaintChannel.h"
#include "TexturePaintController.h"
#include "ColorPaletteLibrary.h"
#include "BrushPresetLibrary.h"
#include "BrushAssetLibrary.h"
#include "MeshWeldOps.h"
#include "CloudCLIPipeline.h"
#include "MarketplaceCLI.h"
#include "GamificationManager.h"
#include "Manager.h"
#include "OgrePrimarySurface.h"
#include "MeshImporterExporter.h"
#include "MeshDracoEncoder.h"
#include "AlembicImporter.h"
#include "AlembicExporter.h"
#include <cmath>
#include "SceneLightsIO.h"
#include "SceneLightsCLI.h"
#include "AIAgentCLI.h"
#include "VertexPaintCLI.h"
#include "MapBakerCLI.h"
#include "MeshCompare.h"
#include "MeshBooleanCLI.h"
#include "ModelingCLI.h"
#include "SequenceCLI.h"
#include "TextCLI.h"
#include "PhysicsCLI.h"
#include "Mocap/MocapCLI.h"
#include "AudioToFace/LipsyncCLI.h"
#include "DNA/DnaCLI.h"
#include "BodyFromPhoto/BodyFromPhotoCLI.h"
#include "CharacterGen/CharacterCLI.h"
#ifdef ENABLE_MOCAP
#include "Mocap/MocapCameraHints.h"
#endif
#include "AnimationMerger.h"
#include "AnimationRetargeter.h"
#include "AnimGeneratorManager.h"
#include "MotionGraphManager.h"
#include "AnimGenerators.h"
#include "ConstraintManager.h"
#include "CreatureMotionExtract.h"
#include "CreatureMotionRetarget.h"
#include "MotionInbetween.h"
#include "MotionComposer.h"
#include "MotionLibrary.h"
#include "MotionGenerator.h"
#include "MeshValidator.h"
#include "MeshLodController.h"
#include "SelectionSet.h"
#include "SentryReporter.h"
#include "ScanConfig.h"
#include "ScanEngine.h"
#include "ScanBake.h"
#include "PlatformProfile.h"
#include "FBX/FBXExporter.h"
#include "MaterialPresetLibrary.h"
#include "TextureChannelPacker.h"
#include "TextureAtlasPacker.h"
#include "ApplyAtlas.h"
#include "NormalMapGenerator.h"
#include "MemoryEstimator.h"
#include "DrawCallAnalyzer.h"
#include "VertexCacheOptimizer.h"
#include "ExportOptimizer.h"
#include "UvUnwrap.h"
#include "OnnxRuntimeSettings.h"
#include "HDR/HdrBundledLibrary.h"
#include "HDR/HDREnvironmentManager.h"
#include "HDR/HdrMaterialScript.h"
#include "RTShaderHelper.h"
#include <QColor>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QFile>
#include <QJsonObject>
#include <QSet>
#include "UvPipeline.h"
#include "UvProject.h"
#include "QuadRetopo.h"
#include "QuadRemesh/QuadRemeshEntity.h"
#include "commands/ReplaceEntityMeshCommand.h"
#include "SkinWeights.h"
#include "BoneNamingMap.h"
#include "PoseMirror.h"
#include "SkinEvaluate.h"
#include "WeightPaintOps.h"
#include "AutoRig.h"
#include "FaceRig/ArkitTemplate.h"
#include "FaceRig/FaceRigAttach.h"
#include "FaceRig/FaceRigLandmarks.h"
#include "ImageTo3D/GameReadyPresets.h"
#include "ImageTo3D/MeshGenPredictor.h"
#include "ImageTo3D/CloudProvider.h"
#include "ImageTo3D/RodinPredictor.h"
#include "ImageTo3D/RodinSettings.h"
#include "ImageTo3D/ShapeGuide.h"
#include "ImageTo3D/ShapeGuideScene.h"
#include "ImageTo3D/TripoSGPredictor.h"
#include "ImageTo3D/TripoSplatPredictor.h"
#include "ImageTo3D/Trellis2Predictor.h"
#include "ImageTo3D/MeshGenBuilder.h"
#include "MeshSegmenter.h"
#include "GenericSeg/GenericSegmenter.h"
#include "LatticeDeformer.h"
#include "LatticeController.h"
#include "MeshWrapScene.h"
#include "ImageTo3D/MeshVariants.h"
#include "SubMeshOps.h"
#include "PartOpsMesh.h"
#include "PartOpsScene.h"
#include "SceneOps.h"
#include "MeshDecimator.h"
#include "EditableMesh.h"
#include "TexturePaintBuffer.h"
#include "VertexColorBaker.h"
#include "BoneTextureBaker.h"
#include "VATBaker.h"
#include "VATShaderEmitter.h"
#include "MorphAnimationManager.h"
#include "NodeAnimationManager.h"
#include "PoseLibrary.h"
#include "ModelIsometricRenderer.h"
#include "ModelTurntableRenderer.h"
#include "MaterialPreviewState.h"
#include "MaterialPreviewPresets.h"
#include "MaterialPreviewPaintLink.h"
#include "QtMeshCloudClient.h"
#ifdef ENABLE_STABLE_DIFFUSION
#include "SDManager.h"
#include "SDWorker.h"
#include "MeshDepthRenderer.h"
#endif
// #406: the LLM "describe material" path is always compiled (LLMManager itself
// is always built; only the llama.cpp linking is gated by ENABLE_LOCAL_LLM), so
// these must live OUTSIDE the ENABLE_STABLE_DIFFUSION guard above. QImage is
// also used by always-on subcommands (turntable/isometric/upscale).
#include "LLMManager.h"
#include <QEventLoop>
#include <QImage>
#include <QRegularExpression>
#include <QImageReader>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#ifdef ENABLE_ONNX
#include "AIAssistManager.h"
#include "PbrMapSynth.h"
#include "TextureUpscaler.h"
#endif
// PhotoDepth is ALWAYS included: unlike the headers above it ships non-ONNX
// stubs (isAvailable() -> false, estimate() -> a "rebuild with -DENABLE_ONNX"
// error), and cmdMaterialPhotoDepth calls them unconditionally so the default
// build can report the feature as unavailable instead of failing to compile.
#include "ImageTo3D/BackgroundRemover.h"
#include "PhotoDepth.h"
#include "TextureInpaint.h"
// RTShaderHelper is a core RTSS helper (no ONNX/SD/LLM dependency) used
// unconditionally by the #406 describe-material path, so it must NOT sit inside
// the ENABLE_ONNX guard above — Windows MinGW builds ONNX off and would
// otherwise fail with "'RTShaderHelper' has not been declared".
#include "RTShaderHelper.h"
#include <OgreMaterialSerializer.h>
#include <QGuiApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QDebug>
#include <QTextStream>
#include <QLocale>
#include <QSysInfo>

#include <assimp/Importer.hpp>
#include <assimp/Exporter.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <OgreSubMesh.h>

#include <unordered_map>
#include <vector>
#include <memory>

#include <set>
#include <map>
#include <cstdio>

#ifdef ENABLE_PS1_RIP
#include "PS1/runtime/PS1RipManager.h"
#include "PS1/runtime/PS1CapturedAssets.h"
#include "PS1/runtime/Ps1CoordinateNormalizer.h"
#include "PS1/runtime/Gp0CaptureStats.h"
#include "PS1/runtime/PsxJoypadState.h"
#include <QElapsedTimer>
#include <QThread>
#endif

#ifndef Q_OS_WIN
#include <unistd.h>
#else
#include <io.h>
#endif

// Saved original stdout fd — Ogre's stdout gets redirected to stderr
// so that Ogre debug output doesn't contaminate CLI pipeline output.
static int s_savedStdoutFd = -1;

/// Write a string to the CLI output stream (original stdout before redirect).
static void cliWrite(const QString& text)
{
    QByteArray utf8 = text.toUtf8();
#ifndef Q_OS_WIN
    if (s_savedStdoutFd >= 0) {
        ::write(s_savedStdoutFd, utf8.constData(), utf8.size());
    } else
#endif
    {
        fwrite(utf8.constData(), 1, utf8.size(), stdout);
        fflush(stdout);
    }
}

// ---------------------------------------------------------------------------
// Animation-only export helpers (no mesh artifacts)
// ---------------------------------------------------------------------------

static aiMatrix4x4 ogreTransformToAi(const Ogre::Vector3& pos,
                                     const Ogre::Quaternion& rot,
                                     const Ogre::Vector3& scale)
{
    // Assimp uses row-major aiMatrix4x4; build from SRT.
    aiMatrix4x4 s;
    s.a1 = scale.x; s.b2 = scale.y; s.c3 = scale.z;
    s.d4 = 1.0f;

    Ogre::Matrix3 r3;
    rot.ToRotationMatrix(r3);
    aiMatrix4x4 r;
    r.a1 = r3[0][0]; r.a2 = r3[0][1]; r.a3 = r3[0][2];
    r.b1 = r3[1][0]; r.b2 = r3[1][1]; r.b3 = r3[1][2];
    r.c1 = r3[2][0]; r.c2 = r3[2][1]; r.c3 = r3[2][2];
    r.d4 = 1.0f;

    aiMatrix4x4 t;
    t.a4 = pos.x;
    t.b4 = pos.y;
    t.c4 = pos.z;
    t.d4 = 1.0f;

    return t * r * s;
}

static aiScene* buildAnimOnlyAiSceneFromSkeleton(const Ogre::Skeleton* skel)
{
    if (!skel)
        return nullptr;

    auto* scene = new aiScene();

    // Root node
    scene->mRootNode = new aiNode();
    scene->mRootNode->mName = aiString("RootNode");
    scene->mRootNode->mTransformation = aiMatrix4x4(); // identity

    // Build bone node tree.
    std::unordered_map<const Ogre::Bone*, aiNode*> boneToNode;
    boneToNode.reserve(skel->getNumBones());

    auto makeNodeForBone = [&](const Ogre::Bone* b) -> aiNode* {
        auto it = boneToNode.find(b);
        if (it != boneToNode.end())
            return it->second;

        auto* n = new aiNode();
        n->mName = aiString(b->getName());
        n->mTransformation = ogreTransformToAi(b->getPosition(), b->getOrientation(), b->getScale());
        boneToNode[b] = n;
        return n;
    };

    // Attach root bones under scene root; attach children under parents.
    std::vector<aiNode*> rootBones;
    rootBones.reserve(skel->getNumBones());

    for (unsigned short i = 0; i < skel->getNumBones(); ++i) {
        const Ogre::Bone* b = skel->getBone(i);
        if (!b)
            continue;

        aiNode* node = makeNodeForBone(b);
        const Ogre::Node* parent = b->getParent();
        const Ogre::Bone* parentBone = dynamic_cast<const Ogre::Bone*>(parent);
        if (!parentBone) {
            rootBones.push_back(node);
            continue;
        }

        aiNode* parentNode = makeNodeForBone(parentBone);
        // Append as child
        aiNode** newChildren = new aiNode*[parentNode->mNumChildren + 1];
        for (unsigned int ci = 0; ci < parentNode->mNumChildren; ++ci)
            newChildren[ci] = parentNode->mChildren[ci];
        newChildren[parentNode->mNumChildren] = node;
        delete[] parentNode->mChildren;
        parentNode->mChildren = newChildren;
        parentNode->mNumChildren += 1;
        node->mParent = parentNode;
    }

    if (!rootBones.empty()) {
        scene->mRootNode->mChildren = new aiNode*[rootBones.size()];
        scene->mRootNode->mNumChildren = static_cast<unsigned int>(rootBones.size());
        for (unsigned int i = 0; i < scene->mRootNode->mNumChildren; ++i) {
            scene->mRootNode->mChildren[i] = rootBones[i];
            rootBones[i]->mParent = scene->mRootNode;
        }
    }

    // Animations
    scene->mNumAnimations = skel->getNumAnimations();
    scene->mAnimations = scene->mNumAnimations ? new aiAnimation*[scene->mNumAnimations] : nullptr;

    for (unsigned short ai = 0; ai < skel->getNumAnimations(); ++ai) {
        const Ogre::Animation* anim = skel->getAnimation(ai);
        auto* a = new aiAnimation();
        a->mName = aiString(anim->getName());
        a->mDuration = anim->getLength();
        a->mTicksPerSecond = 1.0; // key times are in seconds

        // Collect bone tracks.
        std::vector<const Ogre::NodeAnimationTrack*> tracks;
        tracks.reserve(anim->getNumNodeTracks());
        for (unsigned short ti = 0; ti < anim->getNumNodeTracks(); ++ti) {
            const Ogre::NodeAnimationTrack* t = anim->getNodeTrack(ti);
            if (t)
                tracks.push_back(t);
        }

        a->mNumChannels = static_cast<unsigned int>(tracks.size());
        a->mChannels = a->mNumChannels ? new aiNodeAnim*[a->mNumChannels] : nullptr;

        for (unsigned int ci = 0; ci < a->mNumChannels; ++ci) {
            const Ogre::NodeAnimationTrack* t = tracks[ci];
            const Ogre::Node* target = t->getAssociatedNode();
            const Ogre::Bone* bone = dynamic_cast<const Ogre::Bone*>(target);

            auto* ch = new aiNodeAnim();
            ch->mNodeName = aiString(bone ? bone->getName().c_str() : "Unknown");

            const unsigned short kCount = t->getNumKeyFrames();
            ch->mNumPositionKeys = kCount;
            ch->mNumRotationKeys = kCount;
            ch->mNumScalingKeys = kCount;
            ch->mPositionKeys = kCount ? new aiVectorKey[kCount] : nullptr;
            ch->mRotationKeys = kCount ? new aiQuatKey[kCount] : nullptr;
            ch->mScalingKeys = kCount ? new aiVectorKey[kCount] : nullptr;

            for (unsigned short ki = 0; ki < kCount; ++ki) {
                const Ogre::TransformKeyFrame* kf = t->getNodeKeyFrame(ki);
                const double time = kf->getTime();

                const Ogre::Vector3 p = kf->getTranslate();
                const Ogre::Quaternion r = kf->getRotation();
                const Ogre::Vector3 s = kf->getScale();

                ch->mPositionKeys[ki].mTime = time;
                ch->mPositionKeys[ki].mValue = aiVector3D(p.x, p.y, p.z);

                ch->mRotationKeys[ki].mTime = time;
                ch->mRotationKeys[ki].mValue = aiQuaternion(r.w, r.x, r.y, r.z);

                ch->mScalingKeys[ki].mTime = time;
                ch->mScalingKeys[ki].mValue = aiVector3D(s.x, s.y, s.z);
            }

            a->mChannels[ci] = ch;
        }

        scene->mAnimations[ai] = a;
    }

    return scene;
}

static QString assimpExportFormatIdForAnimOnlyPath(const QString& outputPath)
{
    const QString fmt = CLIPipeline::formatForExtension(outputPath);
    static const QMap<QString, QString> kUiToAssimp = {
        {QStringLiteral("Collada (*.dae)"), QStringLiteral("collada")},
        {QStringLiteral("X (*.x)"), QStringLiteral("x")},
        {QStringLiteral("OBJ (*.obj)"), QStringLiteral("obj")},
        {QStringLiteral("STL (*.stl)"), QStringLiteral("stl")},
        {QStringLiteral("PLY (*.ply)"), QStringLiteral("ply")},
        {QStringLiteral("3DS (*.3ds)"), QStringLiteral("3ds")},
        {QStringLiteral("glTF 2.0 (*.gltf)"), QStringLiteral("gltf2")},
        {QStringLiteral("glTF 2.0 (*.gltf2)"), QStringLiteral("gltf2")},
        {QStringLiteral("glTF 2.0 Binary (*.glb)"), QStringLiteral("glb2")},
        {QStringLiteral("glTF 2.0 Binary (*.glb2)"), QStringLiteral("glb2")},
        {QStringLiteral("VRM / glTF 2.0 (*.vrm)"), QStringLiteral("gltf2")},
        {QStringLiteral("FBX Binary (*.fbx)"), QStringLiteral("fbx")},
        {QStringLiteral("Assimp Binary (*.assbin)"), QStringLiteral("assbin")},
    };
    if (auto it = kUiToAssimp.find(fmt); it != kUiToAssimp.end())
        return it.value();
    const QString suf = QFileInfo(outputPath).suffix().toLower();
    static const QMap<QString, QString> kExtToAssimp = {
        {QStringLiteral("fbx"), QStringLiteral("fbx")},
        {QStringLiteral("dae"), QStringLiteral("collada")},
        {QStringLiteral("obj"), QStringLiteral("obj")},
        {QStringLiteral("stl"), QStringLiteral("stl")},
        {QStringLiteral("ply"), QStringLiteral("ply")},
        {QStringLiteral("3ds"), QStringLiteral("3ds")},
        {QStringLiteral("gltf"), QStringLiteral("gltf2")},
        {QStringLiteral("glb"), QStringLiteral("glb2")},
        {QStringLiteral("vrm"), QStringLiteral("gltf2")},
        {QStringLiteral("assbin"), QStringLiteral("assbin")},
        {QStringLiteral("x"), QStringLiteral("x")},
    };
    return kExtToAssimp.value(suf, QStringLiteral("fbx"));
}

static bool exportAnimOnlyViaAssimp(const Ogre::SkeletonPtr& skel, const QString& outputPath, QString* outError = nullptr)
{
    if (!skel) {
        if (outError) *outError = QStringLiteral("No skeleton");
        return false;
    }

    std::unique_ptr<aiScene> scene(buildAnimOnlyAiSceneFromSkeleton(skel.get()));
    if (!scene) {
        if (outError) *outError = QStringLiteral("Failed to build animation-only scene");
        return false;
    }

    const QString formatId = assimpExportFormatIdForAnimOnlyPath(outputPath);
    const unsigned int exportFlags =
        (formatId == QLatin1String("x")) ? 0u : aiProcess_ConvertToLeftHanded;

    Assimp::Exporter exporter;
    const aiReturn r = exporter.Export(scene.get(), formatId.toStdString().c_str(),
                                       outputPath.toStdString().c_str(), exportFlags);
    if (r != AI_SUCCESS) {
        if (outError)
            *outError = QString::fromUtf8(exporter.GetErrorString());
        return false;
    }
    return true;
}

static bool exportAnimOnly(const Ogre::SkeletonPtr& skel, const QString& outputPath, QString* outError = nullptr)
{
    const QString suf = QFileInfo(outputPath).suffix().toLower();
    if (suf == QStringLiteral("fbx") || suf == QStringLiteral("fbxa")) {
        if (!skel) {
            if (outError) *outError = QStringLiteral("No skeleton");
            return false;
        }
        if (!FBXExporter::exportSkeletonOnlyFBX(skel.get(), outputPath)) {
            if (outError) *outError = QStringLiteral("Custom FBX exporter failed");
            return false;
        }
        return true;
    }
    return exportAnimOnlyViaAssimp(skel, outputPath, outError);
}

static bool cliSupportsColor()
{
    if (qEnvironmentVariableIsSet("NO_COLOR"))
        return false;

    const QByteArray forceColor = qgetenv("CLICOLOR_FORCE");
    if (!forceColor.isEmpty() && forceColor != "0")
        return true;

#ifdef Q_OS_WIN
    const int fd = (s_savedStdoutFd >= 0) ? s_savedStdoutFd : _fileno(stdout);
    return fd >= 0 && _isatty(fd);
#else
    const int fd = (s_savedStdoutFd >= 0) ? s_savedStdoutFd : fileno(stdout);
    return fd >= 0 && ::isatty(fd);
#endif
}

static QString colorizeWord(const QString& text, const char* ansiColor, bool enabled)
{
    if (!enabled)
        return text;
    return QStringLiteral("\x1b[%1m%2\x1b[0m").arg(QString::fromLatin1(ansiColor), text);
}

static QString colorizeIconWhenPositive(const QString& icon, int value, const char* ansiColor, bool enabled)
{
    if (value <= 0)
        return icon;
    return colorizeWord(icon, ansiColor, enabled);
}
static QString scanStatusLabel(bool hasError, bool hasWarning, bool colorize)
{
    if (hasError)
        return colorizeWord("ERROR", "31", colorize);
    if (hasWarning)
        return colorizeWord("WARN", "33", colorize);
    return colorizeWord("OK", "32", colorize);
}

static QString findingSeverityTag(const Finding& f)
{
    if (f.fixed)
        return "fixed";
    if (f.skipped)
        return "skipped";
    switch (f.severity) {
    case Severity::Error:   return "error";
    case Severity::Warning: return "warn";
    case Severity::Info:    return "info";
    }
    return "info";
}

static QString formatScanAssetLine(const AssetInfo& asset, const QList<Finding>& findings, bool colorize)
{
    bool hasError = false;
    bool hasWarning = false;
    for (const auto& f : findings) {
        if (f.fixed)
            continue;
        if (f.skipped) {
            continue;
        }
        if (f.severity == Severity::Error)
            hasError = true;
        else if (f.severity == Severity::Warning)
            hasWarning = true;
    }

    QString out;
    QTextStream s(&out);
    const QString status = scanStatusLabel(hasError, hasWarning, colorize);
    if (!hasError && !hasWarning)
        s << "  " << status << "    " << asset.relativePath << "\n";
    else if (hasWarning)
        s << status << "    " << asset.relativePath << "\n";
    else
        s << status << "   " << asset.relativePath << "\n";

    for (const auto& f : findings) {
        s << "         [" << findingSeverityTag(f) << "] "
          << f.rule << ": " << f.message << "\n";
    }
    return out;
}

static QString formatScanSummary(const ScanResult& result, bool colorize)
{
    QString out;
    QTextStream s(&out);

    const QString passIcon = colorizeIconWhenPositive(QStringLiteral("✓"), result.passed, "32", colorize);
    const QString warnIcon = colorizeIconWhenPositive(QStringLiteral("▲"), result.warnings, "33", colorize);
    const QString errorIcon = colorizeIconWhenPositive(QStringLiteral("✗"), result.errors, "31", colorize);
    const QString infoIcon = colorizeIconWhenPositive(QStringLiteral("ℹ"), result.infos, "36", colorize);
    const QString fixedIcon = colorizeIconWhenPositive(QStringLiteral("🔧"), result.fixed, "32", colorize);
    const QString savedIcon = colorizeIconWhenPositive(QStringLiteral("📉"), result.bytesSaved > 0 ? 1 : 0, "32", colorize);
    const QString keysIcon = colorizeIconWhenPositive(QStringLiteral("🧹"), result.keysRemoved > 0 ? 1 : 0, "32", colorize);
    const QString skippedIcon = colorizeWord(QStringLiteral("⏭"), "90", colorize);
    const QString timeIcon = colorizeWord(QStringLiteral("⏱"), "34", colorize);

    s << "\n";
    s << "Summary:\n";
    s << "  • Scanned:  " << result.scanned  << "\n";
    s << "  " << passIcon << " Passed:   " << result.passed   << "\n";
    s << "  " << warnIcon << " Warnings: " << result.warnings << "\n";
    s << "  " << errorIcon << " Errors:   " << result.errors   << "\n";
    if (result.infos > 0)
        s << "  " << infoIcon << " Info:     " << result.infos << "\n";
    if (result.fixed > 0)
        s << "  " << fixedIcon << " Fixed:    " << result.fixed << "\n";
    if (result.bytesSaved > 0)
        s << "  " << savedIcon << " Saved:    " << QString::number(result.bytesSaved / (1024.0 * 1024.0), 'f', 2) << " MB\n";
    if (result.keysRemoved > 0) {
        const QString n = QLocale::system().toString(result.keysRemoved);
        s << "  " << keysIcon << " Keys removed: " << n << "\n";
    }
    if (result.skipped > 0)
        s << "  " << skippedIcon << " Skipped:  " << result.skipped << "\n";
    s << "  " << timeIcon << " Time:     " << QString::number(result.elapsedMs / 1000.0, 'f', 1) << "s\n";
    QString utcStart, utcEnd;
    ScanEngine::scanReportUtcTimes(result, &utcStart, &utcEnd);
    s << "  UTC start:  " << utcStart << "\n";
    s << "  UTC end:    " << utcEnd << "\n";
    return out;
}

static QTextStream& err()
{
    static QTextStream s(stderr);
    return s;
}

/// Ingest token: `--token` overrides `QTMESH_TOKEN`, then `QTMESH_CLOUD_TOKEN`.
static QString resolveIngestToken(const QString& flagToken)
{
    const QString trimmed = flagToken.trimmed();
    if (!trimmed.isEmpty())
        return trimmed;
    const QByteArray a = qgetenv("QTMESH_TOKEN");
    if (!a.isEmpty())
        return QString::fromUtf8(a);
    const QByteArray b = qgetenv("QTMESH_CLOUD_TOKEN");
    if (!b.isEmpty())
        return QString::fromUtf8(b);
    return {};
}

#ifndef QTMESH_CLOUD_WEB_URL
#define QTMESH_CLOUD_WEB_URL "https://qtmesh.dev"
#endif

/// One-line nudge pointing users at QtMesh Cloud so they can track
/// historical scan results and mesh info. Skipped when a token is already
/// configured (the user has signed up — passes flagToken so the per-command
/// `--token` value short-circuits the same as env vars), or when the caller
/// is emitting machine-readable JSON we mustn't pollute.
static void maybePrintCloudPromo(bool jsonOutput, const QString& flagToken = {})
{
    if (jsonOutput) return;
    if (!resolveIngestToken(flagToken).isEmpty()) return;
    err() << "Tip: sign up at " << QTMESH_CLOUD_WEB_URL
          << " to track your scans and view results in the dashboard."
          << Qt::endl;
}

static bool s_verbose = false;
static bool s_noTelemetry = false;

/// Suppress qDebug/qInfo/qWarning in non-verbose mode.
/// qCritical and qFatal always pass through.
static void cliMessageHandler(QtMsgType type, const QMessageLogContext& ctx, const QString& msg)
{
    Q_UNUSED(ctx);
    if (s_verbose || type == QtCriticalMsg || type == QtFatalMsg) {
        fprintf(stderr, "%s\n", qPrintable(msg));
    }
}

/// Redirect stdout to stderr so Ogre/Qt debug output doesn't pollute
/// CLI output. Actual CLI output uses the saved original stdout fd.
static void redirectStdout()
{
#ifndef Q_OS_WIN
    s_savedStdoutFd = dup(STDOUT_FILENO);
    dup2(STDERR_FILENO, STDOUT_FILENO);
#endif
    qInstallMessageHandler(cliMessageHandler);
}

void CLIPipeline::printVersion()
{
    cliWrite(QString("qtmesh %1\n").arg(QTMESHEDITOR_VERSION));
}

void CLIPipeline::writeOutput(const QString& text)
{
    cliWrite(text);
}

void CLIPipeline::writeCliError(const QString& text)
{
    // Explicit flush: the CLI exits via _exit(), which skips the static
    // QTextStream's destructor — without this the error text is silently
    // lost in the stream buffer.
    err() << text << Qt::flush;
}

void CLIPipeline::printUsage()
{
    cliWrite(
        "Usage: qtmesh <command> [options]\n"
        "\n"
        "Commands:\n"
        "  info <file> [--json]              Show mesh information\n"
        "  fix <file> [-o <output>] [flags]   Fix/optimize a mesh (overwrites input if no -o)\n"
        "  convert <file> -o <output>        Convert between 3D formats\n"
        "  convert <file> -o <output.glb> --compress draco   Convert + Draco-compress glTF\n"
        "  anim <file> --list [--json]       List animations\n"
        "  anim <source> --retarget <target> [--bonemap <file|bundled>] [--anim <name>] [-o <output>]\n"
        "                                    Retarget clips onto an incompatible skeleton (#523)\n"
        "  anim <file> --generator <sine|noise|ramp|follow-path|spring> --target <kind:object/channel> [--<param> v] [--bake] -o <out>\n"
        "                                    Procedural generator tracks (#524)\n"
        "  anim <file> --list-generators [--json]\n"
        "  anim <file> --list-constraints [--json]\n"
        "  anim <file> [--constraint <look-at|ik|parent-of|copy-rotation|copy-position|limit-rotation> --owner <ref>\n"
        "              --target <ref> ...] --bake-constraints [--animation <clip>] [--fps N] -o <out>\n"
        "                                    Animation constraints (#525): list the .constraints.json sidecar,\n"
        "                                    add constraints, bake them into keyframes\n"
        "  anim <file> --graph-info [--json]  Motion graph (#526) saved beside the file (states/transitions/params);\n"
        "                                    preview/authoring only — engine graphs are not exported\n"
        "  anim <file> --rename <old> <new> [-o <output>]\n"
        "                                    Rename an animation (overwrites input if no -o)\n"
        "  anim <file> --merge <f1> [f2...] [-o <output>]\n"
        "                                    Merge animations from other files into base\n"
        "                                    (overwrites input if no -o)\n"
        "  anim <file> --resample N [-o <output>] [--animation <name>]\n"
        "                                    Resample to exactly N evenly-spaced keyframes\n"
        "  anim <file> --decimate-step S [-o <output>] [--animation <name>]\n"
        "                                    Keep every Sth keyframe (plus first and last)\n"
        "  anim <file> --simplify [--preset {conservative|balanced|aggressive}] [--tolerance T] [--rotation-tolerance-deg D] [-o <output>] [--animation <name>]\n"
        "                                    Remove redundant keyframes (tolerance-based, preserves sharp keys)\n"
        "                                    Default preset: conservative (~0.1mm / 0.05°) — destructive, so the safe default.\n"
        "                                    Use --preset balanced / aggressive for more aggressive reduction.\n"
        "                                    --tolerance T sets translation+scale tolerance (world units)\n"
        "  anim <file> --bake-fps N [-o <output>] [--animation <name>]\n"
        "                                    Re-grid to exactly N keyframes per second (uniform)\n"
        "                                    Common values: 10, 15, 30, 60. Mixamo / pipeline export.\n"
        "  anim <file> --analyze [--json] [--preset ...] [--tolerance T] [--rotation-tolerance-deg D]\n"
        "                                    Report % redundant keyframes and projected file-size savings\n"
        "  validate <file> [--json]          Validate mesh geometry (exit 1 if errors found)\n"
        "  lod <file> --count N [--reductions r,...] [--algo ogre|meshopt] [-o output]\n"
        "                                    Generate N LOD levels; exports <base>_lod1.<ext> etc.\n"
        "                                    --algo: ogre (default) | meshopt (preserves UV seams + skin weights)\n"
        "  lod <file> --auto [-o output]     Auto-generate LOD levels (Ogre backend)\n"
        "  lod <file> --remove [-o output]   Remove LOD levels (overwrites input if no -o)\n"
        "  lod <file> --info [--json]        Show LOD level info\n"
        "  pose <file> --animation <name> --time <t> -o <output>\n"
        "                                    Export a single posed frame as static mesh\n"
        "  pose <file> --animation <name> --count N -o <pattern>\n"
        "                                    Export N evenly spaced frames (use %02d in pattern)\n"
        "  pose <library.poselib> --library list [--json]\n"
        "                                    List pose names in a `.poselib` sidecar JSON file.\n"
        "                                    No mesh load needed; reads the file directly.\n"
        "  pose <mesh> --library apply --lib <lib.poselib> --apply <name> -o <out>\n"
        "                                    Load mesh, apply named pose from sidecar to the\n"
        "                                    skeleton, export the posed mesh. Requires a skinned mesh.\n"
        "  turntable <file> -o <output> [--frames N] [--size WxH] [--columns C]\n"
        "                                    Render a PNG turntable (default: horizontal sprite sheet)\n"
        "  turntable <file> -o <pattern>     Use %02d in -o to write separate frame PNGs\n"
        "                                    Options: --axis y|x|z, --elevation/--camera-height <deg>,\n"
        "                                    --width/--height, --json\n"
        "  isometric <file> -o <output> [--directions N] [--frames N] [--animation NAME]\n"
        "                                    8-direction isometric sprite grid (rows=directions,\n"
        "                                    cols=animation frames). Static mesh when no animation.\n"
        "                                    Options: --elevation/--camera-height <deg>, --size WxH,\n"
        "                                    --resolution N, --width/--height, --start-azimuth <deg>,\n"
        "                                    --camera-distance N, --padding F, --json\n"
        "  scan [path] [options]           Scan directory for 3D asset issues (default path: .)\n"
        "  material <file> --preset <name> [-o <output>]\n"
        "                                  Apply a built-in material preset to every sub-entity\n"
        "                                  (Plastic/Metal/Wood/Glass/Unlit/Wireframe + PBR templates:\n"
        "                                  Metallic-Roughness, Specular-Glossiness, Unlit PBR)\n"
        "  material <file> --env <path-or-bundled-name> [--env-intensity N]\n"
        "                  [--env-tint \"#rrggbb\"] [-o <output>]\n"
        "                                  Load an HDRI environment + optional per-material IBL\n"
        "                                  intensity/tint (writes .hdr-env.json + .material sidecar)\n"
        "  material --list-presets         List the built-in preset names\n"
        "  material <file> --generate-texture \"<prompt>\" [--model <name>]\n"
        "                  [--controlnet <path>] [--controlnet-strength <0..1>]\n"
        "                  [--width N] [--height N] [-o <output>]\n"
        "                                  AI mesh-aware (depth-conditioned) texture\n"
        "                                  generation; binds result as diffuse and\n"
        "                                  re-exports (needs an SD build + base model;\n"
        "                                  run 'uv --unwrap' first if the mesh lacks UVs)\n"
        "  material --texture <low.png> --upscale {2|4} [-o <high.png>]\n"
        "                                  AI super-resolution (Real-ESRGAN); 2x/4x\n"
        "                                  (needs an ONNX build + first-run model download)\n"
        "  material --texture <albedo.png> --generate-pbr [<mesh>] [-o <output>]\n"
        "                  [--tile-size N] [--no-normal] [--no-roughness] [--no-height]\n"
        "                                  AI PBR map synthesis (normal/roughness/height)\n"
        "                                  from a diffuse texture; writes maps next to it,\n"
        "                                  and if <mesh> given binds them + re-exports\n"
        "                                  (needs an ONNX build + first-run model download)\n"
        "\n"
        "Scan options:\n"
        "  --target <id>             Alias for --profile (CI-friendly). Built-in: ps1, n64, nds, dreamcast,\n"
        "                            modern-console, switch-like, steamdeck, mobile-low, webgl, vr, example-minimal\n"
        "  --profile <id>            Built-in platform profile (e.g. mobile-low) or path to .json\n"
        "  --list-profiles           List built-in platform profile ids and exit\n"
        "                            Profiles validate glTF/FBX source budgets — not engine/cooked export.\n"
        "  --config <file>           Config file (default: qtmesh.yml, qtmesh.json)\n"
        "  --json                    Output as JSON\n"
        "  --report <file>           Write JSON report to file\n"
        "  --sarif <file>            Write SARIF report to file\n"
        "  --fix                     Enable auto-fixes\n"
        "  --dry-run                 Show what fixes would be applied\n"
        "  --bake <maps|all>         Bake maps (normal,ao,...) for every <name>_low / <name>_high FILE pair whose\n"
        "                            maps are missing or older than the sources; without it such pairs are only\n"
        "                            reported. [--bake-dir D] [--bake-resolution N] [--bake-format png|exr]\n"
        "                            [--bake-tangents mikk|uv]; qtmesh.yml: bake: { maps: [normal], run: true }\n"
        "  --fix-mesh <list|all>     Also rewrite glTF/GLB mesh buffers (implies --fix): degenerates,\n"
        "                            weld, vertex-cache, overdraw, vertex-fetch (all = these five,\n"
        "                            lossless) and simplify (destructive, to max_triangles_per_submesh)\n"
        "  --include <patterns>      File patterns, comma-separated (e.g. *.fbx,*.glb)\n"
        "  --exclude <patterns>      Exclude patterns, comma-separated\n"
        "  --allowed-formats <list>  Allowed formats CSV (e.g. fbx,glb,obj)\n"
        "  --forbidden-extensions <list> Forbidden formats CSV\n"
        "  --max-file-size-mb <n>    Override max_file_size_mb (0 = no limit)\n"
        "  --min-file-size-mb <n>    Override min_file_size_mb (0 = no limit)\n"
        "  --max-meshes <n>          Override max_mesh_count (0 = no limit)\n"
        "  --min-meshes <n>          Override min_mesh_count (0 = no limit)\n"
        "  --max-materials <n>       Override max_material_count (0 = no limit)\n"
        "  --min-materials <n>       Override min_material_count (0 = no limit)\n"
        "  --max-vertices <n>        Override max_vertex_count (0 = no limit)\n"
        "  --min-vertices <n>        Override min_vertex_count (0 = no limit)\n"
        "  --max-triangles <n>       Override max_triangle_count (0 = no limit)\n"
        "  --max-triangles-per-mesh <n>  Override max_triangles_per_mesh (0 = no limit)\n"
        "  --max-bones <n>           Override max_bones (0 = no limit)\n"
        "  --max-submeshes <n>       Override max_submesh_count (0 = no limit)\n"
        "  --max-draw-calls <n>      Override max_draw_calls (0 = no limit)\n"
        "  --max-acmr <n>            Override max_acmr (0 = no limit, e.g. 1.5)\n"
        "  --require-skeleton / --no-require-skeleton\n"
        "                            Override require_skeleton\n"
        "  --require-animations / --no-require-animations\n"
        "                            Override require_animations\n"
        "  --allow-embedded-textures / --disallow-embedded-textures\n"
        "                            Override allow_embedded_textures\n"
        "  --require-textures-exist / --no-require-textures-exist\n"
        "                            Override require_textures_exist\n"
        "  --allow-missing-materials / --disallow-missing-materials\n"
        "                            Override allow_missing_materials\n"
        "  --file-name-case <name>   snake_case, kebab-case, camelCase, PascalCase, lowercase\n"
        "  --max-anim-keyframes <n>  Override max_anim_keyframes (0 = no limit)\n"
        "  --min-anim-keyframes <n>  Override min_anim_keyframes (0 = no limit)\n"
        "  --max-anim-duration <n>   Override max_anim_duration seconds (0 = no limit)\n"
        "  --min-anim-duration <n>   Override min_anim_duration seconds (0 = no limit)\n"
        "  --require-animation-names <list> Required animation names/patterns CSV\n"
        "  --require-bone-names <list> Required bone names/patterns CSV\n"
        "\n"
        "  Quality / budget rules (config or --target profile — set in qtmesh.yml):\n"
        "    max_triangle_count: <n>           File-level triangle budget\n"
        "    max_triangles_per_mesh: <n>       Per-mesh triangle ceiling\n"
        "    max_bones: <n>                    Skeleton bone budget\n"
        "    max_submesh_count: <n>            Submesh / material-split ceiling\n"
        "    max_draw_calls: <n>               Estimated draw-call ceiling\n"
        "    max_texture_resolution: <px>      Largest texture edge ceiling (e.g. 2048)\n"
        "    max_texture_dimension: <px>       Alias for max_texture_resolution\n"
        "    texture_not_power_of_two: true     Warn on non-POT textures (needs inspect_textures)\n"
        "    allowed_texture_formats: [png,jpg]  Texture extension allow-list\n"
        "    disallowed_texture_formats: [tga]   Blocklisted texture extensions\n"
        "    require_uv_channels: <n>          Min UV sets per submesh (1=any, 2=lightmap)\n"
        "    detect_zero_weight_bones: true    Flag Mixamo-style unused bones (info)\n"
        "    detect_overlapping_uvs_pct: <n>   Warn at >= n% overlapping UV0 AABBs\n"
        "    detect_non_manifold_edges_pct: <n>  Warn at >= n% non-manifold edges\n"
        "    redundant_keyframes_pct: <n>      Warn at >= n% redundant anim keys (fixable)\n"
        "\n"
        "  Mesh-buffer rules (#678, ON by default, 0 disables; glTF/GLB read from the file itself):\n"
        "    detect_degenerate_tris_pct: 0.1   Warn at >= n% zero-area / repeated-corner triangles\n"
        "    detect_redundant_verts_pct: 5     Warn at >= n% exact duplicate vertices (glTF)\n"
        "    detect_acmr_gain_pct: 25          Warn when reordering would cut vertex shading by >= n% (glTF)\n"
        "    detect_overdraw_gain_pct: 25      Warn when reordering would cut overdraw by >= n% (glTF)\n"
        "    detect_vertex_fetch_gain_pct: 25  Warn when reordering would cut vertex fetch by >= n% (glTF)\n"
        "    mesh_quality_min_triangles: 500   Ordering rules skip primitives smaller than this\n"
        "    max_triangles_per_submesh: <n>    Per-submesh triangle budget (off by default)\n"
        "  Fix them with --fix-mesh, or in qtmesh.yml: fix: { optimize_meshes: true } /\n"
        "  fix: { mesh_fixes: [weld, vertex-cache], simplify_target_tris: 20000 }.\n"
        "\n"
        "  --fail-on <level>         Exit 1 threshold: info, warning, error, never\n"
        "  --token <token>           Ingest token (overrides QTMESH_TOKEN / QTMESH_CLOUD_TOKEN)\n"
        "  --no-upload               Skip POSTing scan JSON to QtMesh Cloud when a token is set\n"
        "  --strict-upload           Exit 1 if cloud upload fails (default: warn only)\n"
        "\n"
        "  Cloud rules: if no --config and QTMESH_TOKEN or --token is set, remote rules are\n"
        "  fetched first (local qtmesh.yml is ignored). If the API fails, built-in defaults apply.\n"
        "  Without a token, qtmesh.yml|yaml|json in the cwd is used if present.\n"
        "  Config precedence: defaults → platform profile → project config → CLI flags.\n"
        "  Set profile in qtmesh.yml with `profile: <id>` or pass --profile (CLI wins).\n"
        "  --config always wins over cloud rules. Scan JSON uploads when a token is set (unless --no-upload).\n"
        "  Override API base with QTMESH_API_BASE.\n"
        "\n"
        "Fix flags:\n"
        "  --remove-degenerates  Remove degenerate triangles\n"
        "  --weld-vertices       Weld co-located duplicate vertices + unify seam skin weights\n"
        "  --merge-materials     Remove redundant materials\n"
        "  --all                 Apply all extra fixes\n"
        "  (no flags)            Standard import/export (joins vertices, smooths normals, optimizes)\n"
        "\n"
        "  memory <file> [--json] [--budget <size>] [--token <t>] [--no-cloud]\n"
        "                                    Report per-mesh GPU bytes and per-texture VRAM bytes\n"
        "                                    --budget accepts e.g. 50MB, 1GB; exit 1 if exceeded\n"
        "                                    If --budget omitted and a token is set, the project's\n"
        "                                    memory_budget_mb is fetched from QtMesh Cloud rules.\n"
        "                                    --no-cloud opts out.\n"
        "  analyze <file> [--json]           Analyze draw calls: per-material grouping plus\n"
        "                                    merge suggestions for entities sharing a material.\n"
        "  vertex-cache <file> [-o <output>] [--json]\n"
        "                                    Reorder index buffers via Forsyth's algorithm; reports\n"
        "                                    before/after ACMR. Without -o, only analyzes (read-only).\n"
        "  decimate <file> -o <output> (--reduction <r> | --target-tris N | --target-verts N) [--algo ogre|meshopt] [--json]\n"
        "                                    Single-pass mesh decimation. Choose one target:\n"
        "                                    --reduction 0.5 (drop half the triangles),\n"
        "                                    --target-tris 5000, or --target-verts 2500.\n"
        "  atlas --inputs <csv> -o <atlas.png> [--size N] [--width N --height N] [--padding N]\n"
        "                                    [--manifest <atlas.json>]\n"
        "                                    Pack N textures into a single atlas + JSON manifest of\n"
        "                                    per-tile UV remaps. Shelf bin-pack; deterministic. Useful\n"
        "                                    for consolidating per-prop textures into one binding to\n"
        "                                    reduce GPU draw-call count.\n"
        "  atlas-apply <file> -o <output> --manifest <atlas.json> --atlas <atlas.png>\n"
        "                                    [--match {basename|fullpath}] [--no-clamp]\n"
        "                                    [--keep-extras] [--json]\n"
        "                                    Apply a previously-packed atlas to a mesh: rewrite UV0\n"
        "                                    into each tile's sub-rect and rebind the diffuse TUS to the\n"
        "                                    atlas texture. By default normal/AO/emissive TUSes are\n"
        "                                    stripped from affected materials because they sample UV0,\n"
        "                                    which is now diffuse-atlas-relative — pass --keep-extras\n"
        "                                    when you have pre-atlased auxiliary maps to match.\n"
        "                                    Counterpart to `atlas`.\n"
        "  optimize <file> -o <output> [flags] [--json]\n"
        "                                    Batch-optimize a single asset. Defaults to\n"
        "                                    --vertex-cache --simplify-anim when no flags are given.\n"
        "                                    Add --reduction <r> / --target-tris N / --target-verts N\n"
        "                                    to also decimate. --all enables vertex-cache + simplify-anim\n"
        "                                    together (decimation still requires an explicit target).\n"
        "                                    Anim simplify tolerances (Conservative preset by default —\n"
        "                                    simplify is destructive, so the safe choice. Use\n"
        "                                    larger values for Balanced (1e-3 / 0.5° / 1e-3) or\n"
        "                                    Aggressive (1e-2 / 1° / 1e-2) reduction):\n"
        "                                      --simplify-translation-tol T   default 0.0001 (world units, ~0.1mm)\n"
        "                                      --simplify-rotation-deg-tol D  default 0.05   (degrees)\n"
        "                                      --simplify-scale-tol S         default 0.0001\n"
        "                                      --simplify-preset P            shorthand for the three tolerances;\n"
        "                                                                     P = conservative | balanced | aggressive\n"
        "  mesh-compare <a> <b> [-o report.json] [--samples N] [--json]   two-way surface deviation + counts between two meshes\n"
        "  bake-vertex-colors <file> -o <out.png> [--resolution N] [--dilation N] [--json]\n"
        "                                    Bake vertex colors to a UV-space PNG. Walks every UV-mapped\n"
        "                                    triangle, rasterizes barycentric-interpolated vertex colors,\n"
        "                                    then dilates outward by N pixels to mask seam bleed at MIP time.\n"
        "                                    Default resolution=1024, dilation=4. Output PNG is RGBA.\n"
        "  vat <file> --anim <name> [--fps N] [-o <dir>] [--include-shaders {godot,unity,unreal,all}] [--emit-uv2 [N]] [--bake-precision {16,32}] [--json]\n"
        "                                    Bake a skeletal animation into a Vertex Animation Texture\n"
        "                                    in OpenVAT (sharpen3d/openvat) format: a single 16-bit RGB\n"
        "                                    PNG (height = 2 × frames; top half positions, bottom half\n"
        "                                    normals) plus `<basename>-remap_info.json` with the\n"
        "                                    canonical `os-remap` sidecar shape. Off-the-shelf openvat\n"
        "                                    reference shaders for Godot / Unity / Unreal / Blender\n"
        "                                    consume the output unmodified. Drop-in shader templates\n"
        "                                    for Godot/Unity/Unreal live at `tools/vat-shaders/`.\n"
        "  vat <file> --mode bone-texture [--anim A[,B...]] [--fps N] [--encoding rgba32f|rgba16f]\n"
        "      [--target agnostic|godot] [--include-shaders godot] [--basename NAME] [--no-mesh] [-o <dir>] [--json]\n"
        "                                    Bone texture animation (#1166): bake every bone's skinning\n"
        "                                    matrix per frame (all skeletal clips by default) into\n"
        "                                    `<name>_bones.exr` (3 RGBA float texels per bone, clips\n"
        "                                    stacked by row) + `<name>_bones.json`, plus the rigged\n"
        "                                    mesh `<name>.glb`. The shader skins on the GPU, so one\n"
        "                                    mesh + texture drive a whole instanced crowd.\n"
        "  uv <file> --unwrap [--resolution N] [--padding P] [--channel C] [--no-backup] -o <out>\n"
        "                                    Auto UV-unwrap via xatlas (used by Blender / Godot). Writes\n"
        "                                    non-overlapping UVs into the chosen channel (default 0) and\n"
        "                                    exports. The original UVs on the target channel are kept on\n"
        "                                    UV{C+1} unless --no-backup is set. Skin weights survive the\n"
        "                                    seam-split remap.\n"
        "  uv <file> --info [--json]         Report current UV channels + UV0 bounding-box coverage per\n"
        "                                    submesh without mutating the mesh.\n"
        "  hdri [--list]                     List bundled HDRI catalog + on-disk status.\n"
        "  hdri --download <name>            Download one CC0 HDRI from Poly Haven into AppData/hdri/.\n"
        "  hdri --download-all               Download every downloadable catalog entry.\n"
        "  sim <file> --mode rigid|ragdoll|cloth [--frames N] [--fps F] ... -o <out>   (physics -> baked animation)\n"
        "  text \"<text>\" [--font F] [--size S] [--depth D] -o <out>   3D text from a system font\n"
        "  render-scene <file.qmscene> --camera NAME --start 0 --end 120 --fps 24 --resolution 1920x1080 [--passes all] -o <dir|movie.mp4>\n"
        "  sequence <file> --camera \"t:px,py,pz>tx,ty,tz;...\" -o <dir>   render a camera path over time\n"
        "  modeling <file> --op inset|bridge|solidify|symmetrize|proportional_move|voxel_remesh|... -o <out>\n"
        "  boolean --op union|difference|intersect <a> <b> -o <out>\n"
        "  bake --low <low> --high <high> | --scene <file> (_low/_high pairs) --maps normal,ao,... -o <dir> [--format png|exr] [--resolution N] [--json]\n"
        "  vertex-paint <file> --list-shading [--json]\n"
        "  vertex-paint <file> --set-shading <faces> --mode flat|smooth|textured|textured-smooth -o <out>\n"
        "  vertex-paint <file> --fill <faces> --colour \"#rrggbb\" | --quantize-palette <name> | --quantize-ps1 ... -o <out>\n"
        "                                    Per-face flat / smooth vertex colours, fills, palettes (#631)\n"
        "  vertex-bake <file> --ao [--target rgb|alpha|both] | --dirt [--colour C] [--strength S] -o <out>\n"
        "                                    Bake ambient occlusion / dirt mask into vertex colour (#631)\n"
        "  light <file> --list [--json]      List scene lights (metadata / sidecar / Assimp fallback).\n"
        "  light --list-rigs [--json]        List built-in light rig preset ids.\n"
        "  light <file> --add directional|point|spot --pos x,y,z [--dir x,y,z]\n"
        "                  [--colour #rrggbb] [--intensity N] -o <out>\n"
        "  light <file> --remove <name> -o <out>\n"
        "  light <file> --edit <name> [--intensity N] [--colour #rrggbb]\n"
        "                  [--pos x,y,z] [--dir x,y,z] [--range N] [--enabled 0|1] -o <out>\n"
        "  light <file> --apply-rig <rig_id> [--replace] -o <out>\n"
        "  retopo <file> [--target-faces N] [--max-angle DEG] [--shape-tol DEG] [--max-aspect R] -o <out> [--json]\n"
        "                                    Quad-dominant retopology via triangle pairing (default --algo pair).\n"
        "                                    Pairs adjacent triangles into convex quads where coplanarity + shape +\n"
        "                                    aspect-ratio gates pass. Writes quads via the n-gon binding so the FBX /\n"
        "                                    glTF exporter round-trips them. No new vertices are introduced — UVs\n"
        "                                    and skin weights survive unchanged.\n"
        "  retopo <file> --algo quadriflow [--target-faces N] [--no-sharp] [--no-adaptive] [--boundary] [--seed N]\n"
        "                [--voxel auto|on|off] [--voxel-res N] [--no-bake] [--no-detail-normal]\n"
        "                [--texture-size N] [--fit-iterations N] [--timeout SEC] -o <out> [--json]\n"
        "                                    Field-aligned all-quad REMESH (QuadriFlow). Builds new topology near\n"
        "                                    --target-faces quads; textures are re-baked onto a fresh UV atlas and\n"
        "                                    skin weights are transferred by closest point. Non-manifold input is\n"
        "                                    rebuilt by a voxel pre-pass first. Keep quads with .fbx/.obj output.\n"
        "  lattice <file> --apply <lattice.json> -o <out> [--json]\n"
        "                                    Lattice (free-form) deform: bend a mesh with a lattice saved from the\n"
        "                                    GUI's Lattice Deform section (Save Lattice…) or MCP lattice_get\n"
        "  lattice <file> --info [--resolution nx,ny,nz] [--json]\n"
        "                                    Print the REST lattice boxing the mesh (a starting point to edit)\n"
        "  lattice --info <lattice.json> [--json]  Describe a saved lattice file\n"
        "  rig <file> [--skeleton humanoid|biped|quadruped|generic|vehicle] [--algo pinocchio|unirig] [--rigid]\n"
        "             [--up-axis x|y|z] [--skin] -o <out> [--json]\n"
        "                                    Auto-rig an UNRIGGED mesh: embed a skeleton template into the\n"
        "                                    mesh interior (#407). Default algo: pinocchio (offline,\n"
        "                                    deterministic); unirig is the ML backend (#408) and falls back\n"
        "                                    to pinocchio when its models/ONNX are unavailable. --skin also\n"
        "                                    computes skin weights in the same pass (chains `qtmesh skin`).\n"
        "                                    Works best on upright, single-component, T/A-pose meshes.\n"
        "  rig <file> --list-bones [--json]    List bones (parent, children, local TRS, weighted-vertex count). Read-only.\n"
        "  rig <file> [--add-bone N [--parent P] [--pos x,y,z]] [--remove-bone N [--no-transfer-weights] [--remove-children]]\n"
        "             [--rename-bone OLD NEW] [--duplicate-bone N] [--reparent BONE PARENT [--keep-local]]\n"
        "             [--attach-bone BONE --to <target file>] [--capture-rest-pose [--animation A --time T] [--bones a,b]]\n"
        "             [--paint-weights strokes.json] [--reset-rest-pose] [--normalize-weights] [--smooth-weights N] [--limit-weights N] -o <out> [--json]\n"
        "                                    Rig editing (#564). Ops run in command-line order; `-o` is the edited file\n"
        "                                    (the target file for --attach-bone). An empty PARENT detaches to a root.\n"
        "  skin <file> [--algo skintokens|geodesic-voxel|inverse-distance|envelope] [--max-influences N] [--falloff F] [--rigid]\n"
        "              [--max-distance D] [--voxel-res N] [--smooth-iterations N] [--skip-unweighted] [--merge] -o <out> [--json]\n"
        "                                    Compute skin weights. Default algo: skintokens (ML skinner, #819 —\n"
        "                                    downloads ~2.3 GB models on first use; falls back to geodesic-voxel\n"
        "                                    when models/ONNX are unavailable). envelope = Maya-style tubular\n"
        "                                    radii (#563). Weights are Laplacian-smoothed + pruned\n"
        "                                    (--smooth-iterations, 0 = off). Mesh must have a skeleton attached.\n"
        "                                    --merge keeps existing weights instead of replacing them.\n"
        "  skin <file> --evaluate [--voxel-res N] [--json]\n"
        "                                    Skin-quality metrics on the EXISTING weights (#819): influence\n"
        "                                    histogram, Laplacian smoothness energy, geodesic bleed fraction.\n"
        "  skin <file> --compare <reference> [--json]\n"
        "                                    Per-vertex weight diff vs a reference-skinned copy of the same asset\n"
        "                                    (e.g. Mixamo) — vertices matched by position, bones by name. See\n"
        "                                    docs/SKINNING_QUALITY.md for the comparison protocol.\n"
        "  facerig <file> -o <out> [--max-shapes N] [--max-residual PCT] [--json]\n"
        "                                    Auto-generate the 52 ARKit blendshapes on a humanoid\n"
        "                                    FACE mesh: fit the ARKit template (non-rigid ICP) and\n"
        "                                    transfer each expression (Sumner-Popovic) onto the\n"
        "                                    mesh, attaching them as named morph targets. A poor\n"
        "                                    fit (non-face mesh) is rejected. The bundled template\n"
        "                                    downloads on first use. Feeds `qtmesh mocap --face`.\n"
        "  morph <file> --list [--json]      List morph targets / blend shapes on a mesh. (Set/add/delete\n"
        "                                    land in follow-up slices once authoring is in place.)\n"
        "  nodeanim <file> --list [--json]   List node-animation clips on a scene (props, doors, machinery,\n"
        "                                    animated lights — anything non-skeletal).\n"
        "  nodeanim <file> --add <node>:<position|rotation|scale> --keyframes \"0:0,0,0;1:5,0,0\"\n"
        "                  [--clip NAME] [--length S] -o out\n"
        "                                    Author a node-transform clip and export it (rotation values are\n"
        "                                    Euler degrees; repeat --add/--keyframes for more channels/nodes).\n"
        "  mocap <video> [--face] [--body] --mesh <meshfile> [-o out.glb] [--clip-name NAME]\n"
        "              [--fps N] [--smooth-cutoff HZ] [--no-smooth] [--map overrides.json]\n"
        "              [--no-head] [--algo sam3dbody|pose-ik] [--no-model] [--frames-dir DIR] [--json]\n"
        "                                    Performance capture (needs -DENABLE_MOCAP): --face drives the\n"
        "                                    mesh's ARKit-style morph targets (+ head rotation); --body\n"
        "                                    retargets the tracked full-body pose onto the humanoid rig.\n"
        "\n"
        "  body <photo> -o <body.obj> [--pose neutral|posed] [--bbox x1,y1,x2,y2] [--no-detect]\n"
        "       [--facing-z] [--json] | body --download\n"
        "                                    Photo -> human body mesh (SAM 3D Body + MHR, ONNX): the\n"
        "                                    person's real shape and proportions. Models download on first use.\n"
        "\n"
        "  ps1 capture <iso> --bios <bios> [--frames N | --scene Ns] [--script in.json]\n"
        "              [--auto-input] [--tracked-only] [--smooth] [--drop-slivers]\n"
        "              [--dedupe-strict] [-o out.gltf] [--json]\n"
        "                                    Headless PS1 runtime rip: boot a disc, capture geometry,\n"
        "                                    export a scene (experimental; needs -DENABLE_PS1_RIP=ON +\n"
        "                                    the beetle rip fork in PS1Cores/; Xvfb on Linux).\n"
        "  ps1 dump-vram <iso> --bios <bios> [--frames N] -o vram.png [--json]\n"
        "                                    Boot a disc and snapshot the GPU VRAM mirror to PNG.\n"
        "\n"
        "  cloud login [--api-key <token>]   Sign in via device flow (prints URL + code) or store an API key.\n"
        "  cloud logout                      Sign out and clear the saved session.\n"
        "  cloud status [--json]             Show whether a QtMesh Cloud session is stored locally.\n"
        "  cloud limits [--json]             Print server-reported upload size limits.\n"
        "  cloud list [--json]               List cloud projects for the signed-in account.\n"
        "  marketplace list|info|download    Browse the QtMesh Cloud asset marketplace (browsing needs no account; download needs cloud login).\n"
        "  cloud upload <file> [--name <n>] [--include \"<glob>,...\"] [--exclude \"<glob>,...\"]\n"
        "                                    [--no-scan] [--no-confirm] [--json]\n"
        "                                    Package the asset + dependencies and upload to QtMesh Cloud.\n"
        "                                    After files/complete, uploads the local scan report to the main file.\n"
        "  cloud delete <project-id>         Delete a cloud project by id.\n"
        "\n"
        "Global options:\n"
        "  --help, -h            Show this help\n"
        "  --version, -v         Show version\n"
        "  --verbose             Show Ogre/engine debug output\n"
        "  --no-telemetry        Permanently disable anonymous usage data\n"
    );
}

QString CLIPipeline::formatForExtension(const QString& path)
{
    struct ExtensionFormat {
        const char* extension;
        const char* format;
    };
    static const ExtensionFormat extensionFormats[] = {
        {".fbx", "FBX Binary (*.fbx)"},
        {".glb", "glTF 2.0 Binary (*.glb)"},
        {".glb2", "glTF 2.0 Binary (*.glb2)"},
        {".gltf", "glTF 2.0 (*.gltf)"},
        {".gltf2", "glTF 2.0 (*.gltf2)"},
        {".vrm", "VRM / glTF 2.0 (*.vrm)"},
        {".dae", "Collada (*.dae)"},
        {".obj", "OBJ (*.obj)"},
        {".stl", "STL (*.stl)"},
        {".ply", "PLY (*.ply)"},
        {".3ds", "3DS (*.3ds)"},
        {".x", "X (*.x)"},
        {".mesh.xml", "Ogre XML (*.mesh.xml)"},
        {".mesh", "Ogre Mesh (*.mesh)"},
        {".assbin", "Assimp Binary (*.assbin)"},
        {".tmd", "PlayStation TMD (*.tmd)"},
        {".rsd", "PlayStation RSD (*.rsd)"},
        {".abc", "Alembic (*.abc)"},
        {".usdz", "USD Package (*.usdz)"},
        {".usda", "USD ASCII (*.usda)"},
        {".usdc", "USD Crate (*.usdc)"},
        {".usd", "USD Crate (*.usdc)"}
    };

    for (const ExtensionFormat& entry : extensionFormats) {
        if (path.endsWith(QString::fromLatin1(entry.extension), Qt::CaseInsensitive)) {
            return QString::fromLatin1(entry.format);
        }
    }

    return "Ogre Mesh (*.mesh)";
}

namespace {

bool parseCliInt(const QString& text, int* out)
{
    bool ok = false;
    const int v = text.toInt(&ok);
    if (ok && out)
        *out = v;
    return ok;
}

bool parseCliDouble(const QString& text, double* out)
{
    bool ok = false;
    const double v = text.toDouble(&ok);
    if (ok && std::isfinite(v) && out) {
        *out = v;
        return true;
    }
    return false;
}

bool parseCliFloat(const QString& text, float* out)
{
    bool ok = false;
    const float v = text.toFloat(&ok);
    if (ok && out)
        *out = v;
    return ok;
}

bool turntableUsesFrameSequencePattern(const QString& path)
{
    for (int i = 0; i < path.size(); ++i) {
        if (path[i] != QLatin1Char('%'))
            continue;
        if (i + 1 < path.size() && path[i + 1] == QLatin1Char('%')) {
            ++i;
            continue;
        }
        return true;
    }
    return false;
}

bool validateTurntableSequencePattern(const QString& pattern, QString* errorOut)
{
    int conversions = 0;
    for (int i = 0; i < pattern.size(); ++i) {
        if (pattern[i] != QLatin1Char('%'))
            continue;
        if (i + 1 < pattern.size() && pattern[i + 1] == QLatin1Char('%')) {
            ++i;
            continue;
        }
        ++conversions;
        if (conversions > 1) {
            if (errorOut)
                *errorOut = QStringLiteral(
                    "Output pattern must contain exactly one frame index (use %% for a literal %)");
            return false;
        }
        ++i;
        while (i < pattern.size()
               && (pattern[i].isDigit() || pattern[i] == QLatin1Char('.')
                   || pattern[i] == QLatin1Char('-')))
            ++i;
        if (i >= pattern.size()) {
            if (errorOut)
                *errorOut = QStringLiteral("Output pattern ends with an incomplete conversion");
            return false;
        }
        const QChar spec = pattern[i];
        if (spec != QLatin1Char('d') && spec != QLatin1Char('i') && spec != QLatin1Char('u')) {
            if (errorOut)
                *errorOut = QStringLiteral(
                    "Output pattern frame index must use %%d (for example frame_%%02d.png)");
            return false;
        }
    }
    if (conversions != 1) {
        if (errorOut)
            *errorOut = QStringLiteral(
                "Sequence output requires exactly one frame index (for example frame_%%02d.png)");
        return false;
    }
    return true;
}

QString formatTurntableFramePath(const QString& pattern, int frameIndex)
{
    char buf[2048];
    // The pattern is user input, but validateTurntableSequencePattern() has accepted
    // it first: exactly one %d/%i/%u (no '*' width, which would read a second
    // argument) and only %% otherwise.
    snprintf(buf, sizeof(buf), pattern.toUtf8().constData(), frameIndex); // NOSONAR(cpp:S5281): validated pattern, see above
    return QString::fromUtf8(buf);
}

struct IsometricCliParams {
    QString inputPath;
    QString outputPath;
    QString animationName;
    int frameCount = 1;
    bool frameCountExplicit = false;
    int directionCount = 8;
    int width = 512;
    int height = 512;
    float elevation = 30.0f;
    float startAzimuth = 0.0f;
    float cameraDistance = 0.0f;
    float cameraPadding = 1.25f;
    bool jsonOutput = false;
};

/// @return 0 on success, 2 on usage error.
int parseIsometricCliArgs(int argc, char *argv[], IsometricCliParams *out)
{
    if (!out)
        return 2;

    for (int i = 1; i < argc; ++i) {
        const QString arg(argv[i]);
        if (arg == "isometric" || arg == "--cli")
            continue;
        if (arg == "--json") {
            out->jsonOutput = true;
            continue;
        }
        if (arg == "-o" && i + 1 < argc) {
            out->outputPath = QString(argv[++i]);
            continue;
        }
        if (arg == "--animation" && i + 1 < argc) {
            out->animationName = QString(argv[++i]);
            continue;
        }
        if (arg == "--frames" && i + 1 < argc) {
            if (!parseCliInt(QString(argv[++i]), &out->frameCount) || out->frameCount <= 0) {
                err() << "Error: --frames must be a positive integer." << Qt::endl;
                return 2;
            }
            out->frameCountExplicit = true;
            continue;
        }
        if (arg == "--directions" && i + 1 < argc) {
            if (!parseCliInt(QString(argv[++i]), &out->directionCount) || out->directionCount <= 0) {
                err() << "Error: --directions must be a positive integer." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--resolution" && i + 1 < argc) {
            int res = 0;
            if (!parseCliInt(QString(argv[++i]), &res) || res < 16 || res > 8192) {
                err() << "Error: --resolution must be an integer in [16..8192]." << Qt::endl;
                return 2;
            }
            out->width = res;
            out->height = res;
            continue;
        }
        if (arg == "--width" && i + 1 < argc) {
            if (!parseCliInt(QString(argv[++i]), &out->width)) {
                err() << "Error: Invalid value for --width." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--height" && i + 1 < argc) {
            if (!parseCliInt(QString(argv[++i]), &out->height)) {
                err() << "Error: Invalid value for --height." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--size" && i + 1 < argc) {
            const auto sizeArg = QString(argv[++i]);
            if (const int xPos = static_cast<int>(sizeArg.indexOf(QLatin1Char('x'))); xPos > 0) {
                if (!parseCliInt(sizeArg.left(xPos), &out->width)
                    || !parseCliInt(sizeArg.mid(xPos + 1), &out->height)) {
                    err() << "Error: Invalid value for --size (expected WxH)." << Qt::endl;
                    return 2;
                }
            } else if (!parseCliInt(sizeArg, &out->width)) {
                err() << "Error: Invalid value for --size." << Qt::endl;
                return 2;
            } else {
                out->height = out->width;
            }
            continue;
        }
        if (arg == "--elevation" && i + 1 < argc) {
            if (!parseCliFloat(QString(argv[++i]), &out->elevation)) {
                err() << "Error: Invalid value for --elevation." << Qt::endl;
                return 2;
            }
            continue;
        }
        if ((arg == "--camera-height" || arg == "--camera_height") && i + 1 < argc) {
            if (!parseCliFloat(QString(argv[++i]), &out->elevation)) {
                err() << "Error: Invalid value for --camera-height." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--start-azimuth" && i + 1 < argc) {
            if (!parseCliFloat(QString(argv[++i]), &out->startAzimuth)) {
                err() << "Error: Invalid value for --start-azimuth." << Qt::endl;
                return 2;
            }
            continue;
        }
        if ((arg == "--camera-distance" || arg == "--camera_distance") && i + 1 < argc) {
            if (!parseCliFloat(QString(argv[++i]), &out->cameraDistance) || out->cameraDistance <= 0.0f) {
                err() << "Error: --camera-distance must be a positive number." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--padding" && i + 1 < argc) {
            if (!parseCliFloat(QString(argv[++i]), &out->cameraPadding) || out->cameraPadding <= 0.0f) {
                err() << "Error: --padding must be a positive number." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (!arg.startsWith(QLatin1Char('-')) && out->inputPath.isEmpty()) {
            out->inputPath = arg;
            continue;
        }
    }

    if (out->inputPath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh isometric <file> -o <output> [--directions N] [--frames N]" << Qt::endl;
        return 2;
    }
    if (out->outputPath.isEmpty()) {
        err() << "Error: Output path required (-o)." << Qt::endl;
        err() << "Usage: qtmesh isometric <file> -o <output.png> [--directions 8]" << Qt::endl;
        return 2;
    }

    if (!out->animationName.isEmpty() && !out->frameCountExplicit)
        out->frameCount = 8;

    return 0;
}

} // namespace

bool CLIPipeline::initOgreHeadless()
{
    // Suppress Ogre log output unless --verbose was given.
    // Creating our own LogManager before Root prevents Root from
    // creating a default one that writes to ogre.log and stdout.
    if (!s_verbose) {
        if (!Ogre::LogManager::getSingletonPtr()) {
            auto* logMgr = new Ogre::LogManager();
            logMgr->createLog("ogre.log", true, false, true); // default, debugOut=false, suppressFile=true
        } else {
            Ogre::LogManager::getSingleton().getDefaultLog()->setDebugOutputEnabled(false);
        }
    }

    try {
        Manager::getSingleton();
    } catch (...) {
        err() << "Error: Failed to initialize Ogre." << Qt::endl;
        return false;
    }

    try {
        OgrePrimarySurface::ensure(Manager::getSingleton(), "CLIHidden");
    } catch (...) {
        err() << "Error: Failed to create render window." << Qt::endl;
        return false;
    }

    // Match GUI startup: RTSS and media need a GL context (MainWindow calls
    // loadResources() after createRenderWindow). Without this, CLI turntable
    // renders MSN_SHADERGEN with normal maps still in the FFP multitexture chain.
    static bool cliResourcesLoaded = false;
    if (!cliResourcesLoaded) {
        Manager::getSingleton()->loadResources();
        cliResourcesLoaded = true;
    }
    return true;
}

MeshInfo CLIPipeline::extractMeshInfo(const Ogre::Entity* entity, const QString& fileName)
{
    MeshInfo info;
    info.file = fileName;

    if (!entity) return info;

    const Ogre::MeshPtr& mesh = entity->getMesh();
    if (!mesh) return info;

    info.submeshes = mesh->getNumSubMeshes();

    // Count vertices + per-submesh ACMR (issue #399). ACMR uses
    // ExportOptimizer::computeAcmr which routes through
    // meshopt_analyzeVertexCache with the 32-entry cache size that
    // matches `qtmesh vertex-cache` output.
    if (mesh->sharedVertexData)
        info.vertices += mesh->sharedVertexData->vertexCount;
    for (unsigned int i = 0; i < info.submeshes; ++i) {
        Ogre::SubMesh* sub = mesh->getSubMesh(i);
        if (sub->vertexData)
            info.vertices += sub->vertexData->vertexCount;
        if (sub->indexData)
            info.triangles += sub->indexData->indexCount / 3;

        // Compute ACMR for this submesh. Skipped on zero-index buffers.
        if (sub->indexData && sub->indexData->indexCount > 0) {
            const auto* vdata = sub->useSharedVertices ? mesh->sharedVertexData : sub->vertexData;
            if (vdata) {
                auto indices = [&]() {
                    std::vector<uint32_t> out(sub->indexData->indexCount);
                    auto ibuf = sub->indexData->indexBuffer;
                    auto* src = static_cast<unsigned char*>(
                        ibuf->lock(Ogre::HardwareBuffer::HBL_READ_ONLY));
                    src += sub->indexData->indexStart * ibuf->getIndexSize();
                    if (ibuf->getType() == Ogre::HardwareIndexBuffer::IT_16BIT) {
                        const auto* p = reinterpret_cast<const uint16_t*>(src);
                        for (size_t k = 0; k < out.size(); ++k) out[k] = p[k];
                    } else {
                        std::memcpy(out.data(), src, out.size() * sizeof(uint32_t));
                    }
                    ibuf->unlock();
                    return out;
                }();
                MeshInfo::SubmeshAcmr sa;
                sa.submeshIndex  = static_cast<int>(i);
                sa.triangleCount = static_cast<int>(sub->indexData->indexCount / 3);
                sa.acmr          = ExportOptimizer::computeAcmr(indices, vdata->vertexCount);
                info.submeshAcmr.append(sa);
            }
        }
    }

    // Materials
    std::set<std::string, std::less<>> seenMats;
    for (unsigned int i = 0; i < entity->getNumSubEntities(); ++i) {
        Ogre::SubEntity* subEnt = entity->getSubEntity(i);
        if (subEnt && subEnt->getMaterial()) {
            auto name = subEnt->getMaterial()->getName();
            if (seenMats.insert(name).second)
                info.materials << QString::fromStdString(name);
        }
    }

    // Textures. The straightforward pass walks every CONTENT_NAMED
    // TextureUnitState. That covers diffuse/albedo/metallic/roughness/ao/
    // emissive — every PBR slot MaterialProcessor binds as a plain TUS.
    // It does NOT cover the normal map: MaterialProcessor wires that one
    // through RTSS's render-state side channel (see RTShaderHelper::
    // applyNormalMap), which creates a transient TUS during shader-state
    // resolution that's not visible on the base pass. To recover that
    // texture name we read the qtme.normal_map UOB hint the importer
    // leaves on the pass (the same hint slice #507 added so FBX export
    // could round-trip the normal map). Issue #510.
    std::set<std::string, std::less<>> seenTex;
    const auto collectFromPass = [&](const Ogre::Pass* pass) {
        if (!pass) return;
        for (auto* tus : pass->getTextureUnitStates()) {
            if (tus->getContentType() != Ogre::TextureUnitState::CONTENT_NAMED)
                continue;
            const auto& name = tus->getTextureName();
            if (!name.empty() && seenTex.insert(name).second)
                info.textures << QString::fromStdString(name);
        }
        // Recover RTSS-wired normal map from the UOB hint. Use the
        // pointer variant of any_cast (returns nullptr on type mismatch
        // — older assets / payload-type drift / a future writer with a
        // different shape) so we don't have to catch std::bad_cast just
        // to swallow it.
        const Ogre::Any& nh =
            pass->getUserObjectBindings().getUserAny("qtme.normal_map");
        if (!nh.has_value()) return;
        if (const Ogre::String* n = Ogre::any_cast<Ogre::String>(&nh)) {
            if (!n->empty() && seenTex.insert(*n).second)
                info.textures << QString::fromStdString(*n);
        }
    };
    for (unsigned int i = 0; i < entity->getNumSubEntities(); ++i) {
        const auto mat = entity->getSubEntity(i)->getMaterial();
        if (!mat) continue;
        for (const Ogre::Technique* tech : mat->getTechniques())
            for (const Ogre::Pass* pass : tech->getPasses())
                collectFromPass(pass);
    }

    // Skeleton & animations
    if (entity->hasSkeleton()) {
        Ogre::SkeletonPtr skel = mesh->getSkeleton();
        if (skel) {
            info.skeletonName = QString::fromStdString(skel->getName());
            info.boneCount = skel->getNumBones();
            for (unsigned short b = 0; b < skel->getNumBones(); ++b)
                info.bones << QString::fromStdString(skel->getBone(b)->getName());
            for (unsigned short a = 0; a < skel->getNumAnimations(); ++a) {
                auto* anim = skel->getAnimation(a);
                info.animations.append({
                    QString::fromStdString(anim->getName()),
                    anim->getLength()
                });
            }
        }
    }

    // Mesh-level (VAT_POSE) animations — morph-weight clips + Alembic vertex
    // caches. These live on the Ogre::Mesh, not the skeleton, so the skeletal
    // loop above never sees them; report them too so round-trip checks (and
    // `qtmesh info`) reflect morph/vertex animation.
    for (unsigned short a = 0; a < mesh->getNumAnimations(); ++a) {
        auto* anim = mesh->getAnimation(a);
        if (!anim) continue;
        info.animations.append({
            QString::fromStdString(anim->getName()),
            anim->getLength()
        });
    }

    // Bounding box
    auto bb = mesh->getBounds();
    info.bbMin = bb.getMinimum();
    info.bbMax = bb.getMaximum();

    return info;
}

QString CLIPipeline::formatMeshInfoText(const MeshInfo& info)
{
    QString result;
    QTextStream s(&result);

    s << "File: " << info.file << "\n";
    s << "Coordinate system: "
      << (info.upAxis == 1 ? "Y-up (Mixamo/default)"
                           : info.upAxis == 2 ? "Z-up (Unreal Engine)"
                                              : "unknown")
      << "\n";
    s << "Vertices: " << info.vertices << "\n";
    s << "Triangles: " << info.triangles << "\n";
    s << "Submeshes: " << info.submeshes << "\n";
    s << "Materials: " << (info.materials.isEmpty() ? "(none)" : info.materials.join(", ")) << "\n";

    if (!info.textures.isEmpty())
        s << "Textures: " << info.textures.join(", ") << "\n";

    if (!info.skeletonName.isEmpty()) {
        s << "Skeleton: " << info.skeletonName
          << " (" << info.boneCount << " bones)\n";

        if (!info.bones.isEmpty()) {
            s << "Bones:\n";
            for (const auto& bone : info.bones)
                s << "  " << bone << "\n";
        }

        if (!info.animations.isEmpty()) {
            s << "Animations:\n";
            for (const auto& anim : info.animations)
                s << "  " << anim.name
                  << QString("  %1s").arg(anim.duration, 0, 'f', 3) << "\n";
        }
    }

    s << "Bounding Box: ("
      << QString::number(info.bbMin.x, 'f', 2) << ", "
      << QString::number(info.bbMin.y, 'f', 2) << ", "
      << QString::number(info.bbMin.z, 'f', 2) << ") to ("
      << QString::number(info.bbMax.x, 'f', 2) << ", "
      << QString::number(info.bbMax.y, 'f', 2) << ", "
      << QString::number(info.bbMax.z, 'f', 2) << ")\n";

    return result;
}

QString CLIPipeline::formatMeshInfoJson(const MeshInfo& info)
{
    QJsonObject obj;
    obj["file"] = info.file;
    obj["upAxis"] = info.upAxis == 1 ? "Y-up" : (info.upAxis == 2 ? "Z-up" : "unknown");
    obj["vertices"] = static_cast<int>(info.vertices);
    obj["triangles"] = static_cast<int>(info.triangles);
    obj["submeshes"] = static_cast<int>(info.submeshes);

    // Per-submesh ACMR — empty submeshes are omitted. Issue #399.
    if (!info.submeshAcmr.isEmpty()) {
        QJsonArray acmrArr;
        for (const auto& sa : info.submeshAcmr) {
            QJsonObject so;
            so["submeshIndex"]   = sa.submeshIndex;
            so["triangleCount"]  = sa.triangleCount;
            so["acmr"]           = sa.acmr;
            acmrArr.append(so);
        }
        obj["submeshAcmr"] = acmrArr;
    }

    QJsonArray mats;
    for (const auto& m : info.materials) mats.append(m);
    obj["materials"] = mats;

    if (!info.textures.isEmpty()) {
        QJsonArray texs;
        for (const auto& t : info.textures) texs.append(t);
        obj["textures"] = texs;
    }

    if (!info.skeletonName.isEmpty()) {
        QJsonObject skel;
        skel["name"] = info.skeletonName;
        skel["boneCount"] = info.boneCount;
        QJsonArray boneArr;
        for (const auto& b : info.bones) boneArr.append(b);
        skel["bones"] = boneArr;
        obj["skeleton"] = skel;

        QJsonArray anims;
        for (const auto& a : info.animations) {
            QJsonObject ao;
            ao["name"] = a.name;
            ao["duration"] = static_cast<double>(a.duration);
            anims.append(ao);
        }
        obj["animations"] = anims;
    }

    QJsonObject bb;
    bb["min"] = QJsonArray{info.bbMin.x, info.bbMin.y, info.bbMin.z};
    bb["max"] = QJsonArray{info.bbMax.x, info.bbMax.y, info.bbMax.z};
    obj["boundingBox"] = bb;

    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented));
}

int CLIPipeline::run(int argc, char* argv[])
{
    // Pre-scan for --verbose and --no-telemetry before anything else
    // QTMESH_NO_TELEMETRY: SESSION-ONLY environment opt-out (CI / unit tests /
    // containers) — suppresses all telemetry for this process WITHOUT
    // persisting a preference or printing the opt-out notice. Without it the
    // first-launch auto-enable made the TEST SUITE send real Sentry
    // transactions from CI — e.g. the CLIPipelineRun.UnknownCommand fixture
    // showed up in production telemetry as "cli.not-a-command".
    const bool envNoTelemetry = qEnvironmentVariableIsSet("QTMESH_NO_TELEMETRY");
    bool flagNoTelemetry = false;
    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "--verbose") s_verbose = true;
        if (arg == "--no-telemetry") flagNoTelemetry = true;
    }

    // Find the subcommand (skip executable name and --cli flag)
    int cmdIndex = 1;
    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "--cli" || arg == "--verbose" || arg == "--no-telemetry") {
            cmdIndex = i + 1;
            continue;
        }
        if (arg == "--help" || arg == "-h") {
            printUsage();
            _exit(0);
        }
        if (arg == "--version" || arg == "-v") {
            printVersion();
            _exit(0);
        }
        // First non-flag argument is the subcommand
        if (!arg.startsWith("-")) {
            cmdIndex = i;
            break;
        }
    }

    if (cmdIndex >= argc) {
        printUsage();
        return 2;
    }

    QString cmd(argv[cmdIndex]);

    // Create QGuiApplication once here so subcommands don't need to.
    // This also lets us call _exit() after the subcommand returns,
    // skipping QGuiApplication/Ogre static destructor teardown that
    // causes SIGSEGV on macOS (GL context cleanup race).
#ifdef ENABLE_MOCAP
    MocapCameraHints::ensureMultimediaBackendSafe();
#endif
    QGuiApplication a(argc, argv);
    QCoreApplication::setOrganizationName("QtMeshEditor");
    QCoreApplication::setApplicationName("QtMeshEditor");
    QCoreApplication::setApplicationVersion(QTMESHEDITOR_VERSION);
    OnnxRuntimeSettings::prepareRuntimeEnvironment();
    (void)OnnxRuntimeSettings::instance();

    // Redirect stdout to stderr so Ogre/Qt debug output doesn't
    // pollute the CLI pipeline output (JSON, info text, etc.)
    redirectStdout();

    // --no-telemetry also suppresses gamification events at every call site
    // for this process — without this, operation notes inside the subcommands
    // would land in the persistent queue and flush on a later run (#796).
    s_noTelemetry = envNoTelemetry || flagNoTelemetry;
    if (s_noTelemetry)
        GamificationManager::setEmissionSuspended(true);

    // Telemetry: --no-telemetry permanently opts out.
    // On first run (no stored preference), show a one-time notice and enable.
    // In ephemeral environments (Docker), QTMESH_NO_TELEMETRY_NOTICE=1
    // suppresses the notice to avoid printing it on every container run.
    if (flagNoTelemetry) {
        // The explicit flag persists — even when the session env var is also
        // set (the user asked for the permanent preference).
        SentryReporter::setEnabled(false);
        err() << "Telemetry disabled. This preference is stored permanently." << Qt::endl;
    } else if (envNoTelemetry) {
        // Session-only: no QSettings write, no notice — the init below is
        // simply skipped for this process.
    } else if (SentryReporter::isFirstLaunch()) {
        SentryReporter::setEnabled(true);
        if (!qEnvironmentVariableIsSet("QTMESH_NO_TELEMETRY_NOTICE"))
            err() << "Note: Anonymous usage data is collected to improve qtmesh. "
                     "Use --no-telemetry to disable." << Qt::endl;
    }

    if (!s_noTelemetry && SentryReporter::isEnabled()) {
        SentryReporter::configureSession(QStringLiteral("cli"));
        SentryReporter::initialize();
    }

    SentryReporter::captureTelemetryEvent(QStringLiteral("app.startup"),
        QJsonObject{{QStringLiteral("launch_mode"), QStringLiteral("cli")}});
    QElapsedTimer cliTimer;
    cliTimer.start();
    const QString cliInvocationId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    SentryReporter::captureInvocationEvent(QStringLiteral("cli"), cmd, QStringLiteral("started"),
        -1, false, QString(), cliInvocationId);
    auto cliTxn = SentryReporter::startTransaction("cli." + cmd, "cli.command");
    SentryReporter::addBreadcrumb("cli", QString("CLI command: %1").arg(cmd));

    int rc = -1;
    if (cmd == "info") rc = cmdInfo(argc, argv);
    else if (cmd == "fix") rc = cmdFix(argc, argv);
    else if (cmd == "convert") rc = cmdConvert(argc, argv);
    else if (cmd == "anim") rc = cmdAnim(argc, argv);
    else if (cmd == "validate") rc = cmdValidate(argc, argv);
    else if (cmd == "lod") rc = cmdLod(argc, argv);
    else if (cmd == "pose") rc = cmdPose(argc, argv);
    else if (cmd == "turntable") rc = cmdTurntable(argc, argv);
    else if (cmd == "isometric") rc = cmdIsometric(argc, argv);
    else if (cmd == "scan") rc = cmdScan(argc, argv);
    else if (cmd == "material") rc = cmdMaterial(argc, argv);
    else if (cmd == "pack-textures") rc = cmdPackTextures(argc, argv);
    else if (cmd == "normal-from-height") rc = cmdNormalFromHeight(argc, argv);
    else if (cmd == "atlas") rc = cmdAtlas(argc, argv);
    else if (cmd == "atlas-apply") rc = cmdAtlasApply(argc, argv);
    else if (cmd == "memory") rc = cmdMemory(argc, argv);
    else if (cmd == "analyze") rc = cmdAnalyze(argc, argv);
    else if (cmd == "vertex-cache") rc = cmdVertexCache(argc, argv);
    else if (cmd == "decimate") rc = cmdDecimate(argc, argv);
    else if (cmd == "optimize") rc = cmdOptimize(argc, argv);
    else if (cmd == "bake-vertex-colors") rc = cmdBakeVertexColors(argc, argv);
    else if (cmd == "paint-bake") rc = cmdPaintBake(argc, argv);
    else if (cmd == "paint") rc = cmdPaint(argc, argv);
    else if (cmd == "vat") rc = cmdVat(argc, argv);
    else if (cmd == "uv") rc = cmdUv(argc, argv);
    else if (cmd == "hdri") rc = cmdHdri(argc, argv);
    else if (cmd == "agent-bench") rc = AIAgentCLI::runBench(argc, argv);
    else if (cmd == "batch-assets") rc = AIAgentCLI::runBatch(argc, argv);
    else if (cmd == "light") rc = SceneLightsCLI::run(argc, argv);
    else if (cmd == "bake") rc = MapBakerCLI::run(argc, argv);
    else if (cmd == "mesh-compare") rc = MeshCompareCLI::run(argc, argv);
    else if (cmd == "boolean") rc = MeshBooleanCLI::run(argc, argv);
    else if (cmd == "modeling") rc = ModelingCLI::run(argc, argv);
    else if (cmd == "render-scene") rc = SequenceCLI::renderScene(argc, argv);
    else if (cmd == "sequence") rc = SequenceCLI::run(argc, argv);
    else if (cmd == "text") rc = TextCLI::run(argc, argv);
    else if (cmd == "sim") rc = PhysicsCLI::run(argc, argv);
    else if (cmd == "vertex-paint") rc = VertexPaintCLI::runPaint(argc, argv);
    else if (cmd == "vertex-bake") rc = VertexPaintCLI::runBake(argc, argv);
    else if (cmd == "mocap") rc = MocapCLI::run(argc, argv);
    else if (cmd == "lipsync") rc = AudioToFace::LipsyncCLI::run(argc, argv);
    else if (cmd == "dna") rc = Dna::DnaCLI::run(argc, argv);
    else if (cmd == "body") rc = SamBody::BodyCLI::run(argc, argv);
    else if (cmd == "character") rc = CharacterGen::CharacterCLI::run(argc, argv);
    else if (cmd == "retopo") rc = cmdRetopo(argc, argv);
    else if (cmd == "skin") rc = cmdSkin(argc, argv);
    else if (cmd == "rig") rc = cmdRig(argc, argv);
    else if (cmd == "facerig") rc = cmdFaceRig(argc, argv);
    else if (cmd == "segment") rc = cmdSegment(argc, argv);
    else if (cmd == "submesh") rc = cmdSubmesh(argc, argv);
    else if (cmd == "lattice") rc = cmdLattice(argc, argv);
    else if (cmd == "wrap") rc = cmdWrap(argc, argv);
    else if (cmd == "variants") rc = cmdVariants(argc, argv);
    else if (cmd == "enhance") rc = cmdEnhance(argc, argv);
    else if (cmd == "canvas-plan") {
        // Isolate model lifetime and GPU allocations from the editor chat session.
        QFile request;
        request.open(stdin,QIODevice::ReadOnly);
        const auto msg=QJsonDocument::fromJson(request.read(1024*1024)).object();
        if(argc!=3 || msg["user"].toString().isEmpty()) rc=2;
        else {
            LLMWorker worker;
            const auto parameters = msg["settings"].toObject();
            LLMSettings config;
            config.contextSize = parameters["contextSize"].toInt(config.contextSize);
            config.maxTokens = parameters["maxTokens"].toInt(config.maxTokens);
            config.temperature = parameters["temperature"].toDouble(config.temperature);
            config.gpuLayers = parameters["gpuLayers"].toInt(config.gpuLayers);
            config.threads = parameters["threads"].toInt(config.threads);
            config.topP = parameters["topP"].toDouble(config.topP);
            config.topK = parameters["topK"].toInt(config.topK);
            config.repeatPenalty = parameters["repeatPenalty"].toDouble(config.repeatPenalty);
            worker.setSettings(config);
            worker.initBackend();
            rc=1;
            QObject::connect(&worker,&LLMWorker::generationCompleted,[&](const QString &proposal){cliWrite(LLMWorker::stripReasoning(proposal));rc=0;});
            QObject::connect(&worker,&LLMWorker::generationError,[&](const QString &message){err()<<message<<Qt::endl;});
            QObject::connect(&worker,&LLMWorker::modelLoadError,[&](const QString &message){err()<<message<<Qt::endl;});
            if(worker.loadModel(QString::fromLocal8Bit(argv[2]))) worker.generate(msg["system"].toString(),msg["user"].toString());
        }
    }
    else if (cmd == "canvas-pbr") {
#ifndef ENABLE_ONNX
        err()<<"PBR synthesis requires an ONNX-enabled build."<<Qt::endl;
        rc=1;
#else
        rc=2;
        if(argc==5 && QString::fromLocal8Bit(argv[3])=="-o") {
            const QFileInfo input(QString::fromLocal8Bit(argv[2])), output(QString::fromLocal8Bit(argv[4]));
            const auto staged=output.dir().filePath("albedo."+input.suffix());
            if(!QFile::copy(input.absoluteFilePath(),staged)) err()<<"Cannot stage the albedo for PBR synthesis."<<Qt::endl;
            else {
                const auto maps=AIAssistManager::instance()->synthesizePbrMaps(staged,{});
                if(!maps.ok){rc=1;err()<<maps.error<<Qt::endl;}
                else {
                    QJsonObject files{{"albedo",QFileInfo(staged).fileName()},{"normal",QFileInfo(maps.normalPath).fileName()},
                                      {"roughness",QFileInfo(maps.roughnessPath).fileName()},{"height",QFileInfo(maps.heightPath).fileName()}};
                    QFile manifest(output.absoluteFilePath());
                    const auto bytes=QJsonDocument(files).toJson();
                    rc=manifest.open(QIODevice::WriteOnly) && manifest.write(bytes)==bytes.size()?0:1;
                }
            }
        }

#endif
    }
    else if (cmd == "generate-image") {
        QString prompt, output, reference;
        for (int i=2;i<argc;++i) {
            const QString option=QString::fromLocal8Bit(argv[i]);
            if(i+1>=argc) break;
            const QString value=QString::fromLocal8Bit(argv[++i]);
            if(option=="--prompt") prompt=value;
            else if(option=="--reference") reference=value;
            else if(option=="-o") output=value;
            else break;
        }
        if(prompt.isEmpty() || output.isEmpty()) {
            err()<<"Usage: qtmesh generate-image --prompt <text> [--reference <image>] -o <output.png>"<<Qt::endl;
            rc=2;
        } else rc=generateSourceImageFromPrompt(prompt,{},output,reference);
    }
    else if (cmd == "generate3d") rc = cmdGenerate3d(argc, argv);
    else if (cmd == "morph") rc = cmdMorph(argc, argv);
    else if (cmd == "nodeanim") rc = cmdNodeAnim(argc, argv);
    else if (cmd == "ps1") rc = cmdPs1(argc, argv);
    else if (cmd == "cloud") rc = CloudCLIPipeline::run(argc, argv);
    else if (cmd == "marketplace") rc = MarketplaceCLI::run(argc, argv);

    if (rc < 0) {
        err() << "Error: Unknown command '" << cmd << "'" << Qt::endl;
        // Keep the attempted command visible in telemetry (sanitized — path/
        // file-looking tokens are redacted) so typo patterns can inform
        // aliases/suggestions. The transaction name carries it too.
        SentryReporter::addBreadcrumb("cli",
            QString("Unknown command: %1").arg(cmd));
        printUsage();
        rc = 2;
    }

    // Gamification discovery (#798): a successful subcommand counts as use of
    // its feature cluster. Only queued/sent when the user enabled progress
    // sync (consent, E-P6) and has a cloud session; --no-telemetry blocks it.
    if (rc == 0 && !s_noTelemetry) {
        static const QHash<QString, QString> cmdFeatureMap = {
            {QStringLiteral("retopo"), QStringLiteral("retopo")},
            {QStringLiteral("decimate"), QStringLiteral("decimate_lod")},
            {QStringLiteral("lod"), QStringLiteral("decimate_lod")},
            {QStringLiteral("optimize"), QStringLiteral("decimate_lod")},
            {QStringLiteral("vertex-cache"), QStringLiteral("decimate_lod")},
            {QStringLiteral("uv"), QStringLiteral("uv_unwrap")},
            {QStringLiteral("skin"), QStringLiteral("skin_weights")},
            {QStringLiteral("rig"), QStringLiteral("auto_rig")},
            {QStringLiteral("facerig"), QStringLiteral("auto_rig")},
            {QStringLiteral("anim"), QStringLiteral("animation_blend")},
            {QStringLiteral("morph"), QStringLiteral("morph")},
            {QStringLiteral("vat"), QStringLiteral("vat_bake")},
            {QStringLiteral("bake-vertex-colors"), QStringLiteral("vertex_color_bake")},
            {QStringLiteral("atlas"), QStringLiteral("texture_atlas")},
            {QStringLiteral("atlas-apply"), QStringLiteral("texture_atlas")},
            {QStringLiteral("pack-textures"), QStringLiteral("texture_atlas")},
            {QStringLiteral("normal-from-height"), QStringLiteral("pbr_synth")},
            {QStringLiteral("isometric"), QStringLiteral("isometric_sprites")},
            {QStringLiteral("turntable"), QStringLiteral("turntable")},
            {QStringLiteral("scan"), QStringLiteral("cli_scan")},
            {QStringLiteral("generate3d"), QStringLiteral("image_to_3d")},
            {QStringLiteral("material"), QStringLiteral("material_editor")},
            {QStringLiteral("segment"), QStringLiteral("ai_assist")},
            {QStringLiteral("mocap"), QStringLiteral("mocap")},
        };
        const QString feature = cmdFeatureMap.value(cmd);
        if (!feature.isEmpty())
            GamificationManager::noteFeature(feature, GamificationManager::Surface::Cli);
        // One-shot process: flush whatever is queued (including operation
        // events noted inside the subcommands) before _exit.
        GamificationManager::instance()->flushBlocking(4000);
    }

    SentryReporter::captureInvocationEvent(QStringLiteral("cli"), cmd,
        rc == 0 ? QStringLiteral("completed") : QStringLiteral("failed"),
        cliTimer.elapsed(), rc == 0, rc == 0 ? QString() : QStringLiteral("nonzero_exit"), cliInvocationId);
    SentryReporter::finishTransaction(cliTxn);
    SentryReporter::shutdown();
    _exit(rc);
}

int CLIPipeline::cmdInfo(int argc, char* argv[])
{
    // Parse: info <file> [--json]
    QString filePath;
    bool jsonOutput = false;

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "info" || arg == "--cli") continue;
        if (arg == "--json") { jsonOutput = true; continue; }
        if (!arg.startsWith("-") && filePath.isEmpty()) { filePath = arg; continue; }
    }

    if (filePath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh info <file> [--json]" << Qt::endl;
        return 2;
    }

    QFileInfo fi(filePath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << filePath << Qt::endl;
        return 1;
    }

    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb("cli.info", QString("Inspect .%1%2").arg(fi.suffix(), jsonOutput ? " json=true" : ""));

    QJsonObject lightsPayload;
    int lightsInFile = 0;
    bool hasLightsInFile = false;
    if (jsonOutput) {
        QString lightError;
        lightsPayload =
            SceneLightsIO::lightsInfoJsonFromFile(fi.absoluteFilePath(), &lightError);
        lightsInFile = lightsPayload.value(QStringLiteral("lightCount")).toInt();
        hasLightsInFile = lightsInFile > 0;
    }

    // Load the file; animation-only files produce no entity but populate animOnlySkeletons.
    QList<Ogre::SkeletonPtr> animOnlySkeletons;
    int upAxis = 1;
    MeshImporterExporter::importer({fi.absoluteFilePath()}, 0, &animOnlySkeletons, &upAxis);

    auto& entities = Manager::getSingleton()->getEntities();

    // Animation-only file: no entities, but skeleton was loaded.
    if (entities.isEmpty() && !animOnlySkeletons.isEmpty()) {
        QList<MeshInfo> infos;
        for (const Ogre::SkeletonPtr& skel : animOnlySkeletons) {
            if (!skel) continue;
            MeshInfo info;
            info.file = fi.fileName();
            info.upAxis = upAxis;
            info.skeletonName = QString::fromStdString(skel->getName());
            info.boneCount = skel->getNumBones();
            for (unsigned short b = 0; b < skel->getNumBones(); ++b)
                info.bones << QString::fromStdString(skel->getBone(b)->getName());
            for (unsigned short i = 0; i < skel->getNumAnimations(); ++i) {
                auto* anim = skel->getAnimation(i);
                info.animations.append({QString::fromStdString(anim->getName()), anim->getLength()});
            }
            infos.append(info);
        }
        if (jsonOutput) {
            QJsonArray arr;
            for (const auto& info : infos) {
                QJsonDocument doc = QJsonDocument::fromJson(formatMeshInfoJson(info).toUtf8());
                arr.append(doc.object());
            }
            cliWrite(QString::fromUtf8((arr.size() == 1
                ? QJsonDocument(arr[0].toObject())
                : QJsonDocument(arr)).toJson(QJsonDocument::Indented)));
        } else {
            for (const auto& info : infos)
                cliWrite(formatMeshInfoText(info));
        }
        maybePrintCloudPromo(jsonOutput);
        return 0;
    }

    if (entities.isEmpty()) {
        if (jsonOutput && hasLightsInFile) {
            cliWrite(QString::fromUtf8(
                QJsonDocument(lightsPayload).toJson(QJsonDocument::Indented)));
            maybePrintCloudPromo(jsonOutput);
            return 0;
        }
        SentryReporter::captureMessage(QString("CLI info: import failed (.%1)").arg(fi.suffix()), "error");
        err() << "Error: Failed to load file: " << filePath << Qt::endl;
        return 1;
    }

    // If multiple entities loaded, show info for all
    if (jsonOutput) {
        QJsonArray arr;
        for (Ogre::Entity* entity : entities) {
            MeshInfo info = extractMeshInfo(entity, fi.fileName());
            info.upAxis = upAxis;
            QJsonDocument doc = QJsonDocument::fromJson(formatMeshInfoJson(info).toUtf8());
            arr.append(doc.object());
        }
        // Single entity: emit object directly; multiple: emit array
        if (arr.size() == 1) {
            QJsonObject root = arr[0].toObject();
            if (hasLightsInFile) {
                root.insert(QStringLiteral("lights"), lightsPayload.value(QStringLiteral("lights")));
                root.insert(QStringLiteral("ambient"), lightsPayload.value(QStringLiteral("ambient")));
                root.insert(QStringLiteral("lightCount"), lightsInFile);
            }
            cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
        } else {
            if (hasLightsInFile) {
                QJsonObject root;
                root.insert(QStringLiteral("meshes"), arr);
                root.insert(QStringLiteral("lights"), lightsPayload.value(QStringLiteral("lights")));
                root.insert(QStringLiteral("ambient"), lightsPayload.value(QStringLiteral("ambient")));
                root.insert(QStringLiteral("lightCount"), lightsInFile);
                cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
            } else {
                cliWrite(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Indented)));
            }
        }
    } else {
        for (Ogre::Entity* entity : entities) {
            MeshInfo info = extractMeshInfo(entity, fi.fileName());
            info.upAxis = upAxis;
            cliWrite(formatMeshInfoText(info));
        }
    }

    maybePrintCloudPromo(jsonOutput);
    return 0;
}

int CLIPipeline::cmdConvert(int argc, char* argv[])
{
    // Parse: convert <file> -o <output> [--format fmt] [--compress draco]
    QString inputPath, outputPath, format, compress;
    AlembicExporter::Options abcOpts;
    bool abcFlagSeen = false;

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "convert" || arg == "--cli") continue;
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputPath = QString(argv[++i]);
            continue;
        }
        if (arg == "--format" && i + 1 < argc) {
            format = QString(argv[++i]);
            continue;
        }
        if (arg == "--compress" && i + 1 < argc) {
            compress = QString(argv[++i]).toLower();
            continue;
        }
        // Alembic (.abc) bake options (#527).
        if (arg == "--fps" && i + 1 < argc) {
            if (!parseCliDouble(QString(argv[++i]), &abcOpts.fps) || !(abcOpts.fps > 0.0)) {
                err() << "Error: --fps needs a number > 0." << Qt::endl;
                return 2;
            }
            abcFlagSeen = true;
            continue;
        }
        if ((arg == "--start-time" || arg == "--end-time") && i + 1 < argc) {
            double v = 0.0;
            if (!parseCliDouble(QString(argv[++i]), &v) || v < 0.0) {
                err() << "Error: " << arg << " needs a number >= 0." << Qt::endl;
                return 2;
            }
            (arg == "--start-time" ? abcOpts.startTime : abcOpts.endTime) = v;
            abcFlagSeen = true;
            continue;
        }
        if (arg == "--animation" && i + 1 < argc) {
            abcOpts.animationName = QString(argv[++i]);
            abcFlagSeen = true;
            continue;
        }
        if (arg == "--no-node-anim") { abcOpts.nodeAnimations = false; abcFlagSeen = true; continue; }
        if (!arg.startsWith("-") && inputPath.isEmpty()) {
            inputPath = arg;
            continue;
        }
    }

    if (inputPath.isEmpty() || outputPath.isEmpty()) {
        err() << "Error: Missing required arguments." << Qt::endl;
        err() << "Usage: qtmesh convert <file> -o <output> [--format fmt] [--compress draco]\n"
                 "       qtmesh convert <file> -o out.abc [--fps N] [--animation NAME] "
                 "[--start-time S] [--end-time S] [--no-node-anim]" << Qt::endl;
        return 2;
    }

    const bool abcOutput = QFileInfo(outputPath).suffix().compare("abc", Qt::CaseInsensitive) == 0;
    if (abcFlagSeen && !abcOutput) {
        err() << "Error: --fps/--animation/--start-time/--end-time/--no-node-anim "
                 "only apply to .abc output." << Qt::endl;
        return 2;
    }
    if (abcOutput && !compress.isEmpty()) {
        err() << "Error: --compress does not apply to .abc output." << Qt::endl;
        return 2;
    }
    if (abcOutput && !AlembicExporter::available()) {
        err() << "Error: Alembic export is not compiled in (rebuild with "
                 "-DENABLE_ALEMBIC=ON)." << Qt::endl;
        return 1;
    }

    // Validate --compress up front (before the expensive import/export) so the
    // user gets a clear error immediately.
    if (!compress.isEmpty()) {
        if (compress != "draco") {
            err() << "Error: unknown --compress value '" << compress
                  << "' (supported: draco)." << Qt::endl;
            return 2;
        }
        const QString outSuffix = QFileInfo(outputPath).suffix().toLower();
        if (outSuffix != "glb" && outSuffix != "glb2" && outSuffix != "gltf"
            && outSuffix != "gltf2" && outSuffix != "vrm") {
            err() << "Error: --compress draco requires a glTF output (.glb or .gltf), got ."
                  << outSuffix << Qt::endl;
            return 2;
        }
        if (!MeshDracoEncoder::isSupported()) {
            err() << "Error: Draco compression is not available in this build. "
                     "Rebuild with -DENABLE_DRACO=ON (needs the Draco library — "
                     "build the vendored contrib/draco standalone, or pass "
                     "-DDRACO_ROOT=<dir>)." << Qt::endl;
            return 1;
        }
    }

    QFileInfo fi(inputPath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << inputPath << Qt::endl;
        return 1;
    }

    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb("cli.convert", QString("Convert .%1 -> .%2").arg(fi.suffix(), QFileInfo(outputPath).suffix()));

    MeshImporterExporter::importer({fi.absoluteFilePath()});

    auto& entities = Manager::getSingleton()->getEntities();
    if (entities.isEmpty()) {
        SentryReporter::captureMessage(QString("CLI convert: import failed (.%1)").arg(fi.suffix()), "error");
        err() << "Error: Failed to load file: " << inputPath << Qt::endl;
        return 1;
    }

    Ogre::Entity* entity = entities.first();
    auto* node = entity->getParentSceneNode();

    QString fmt = format.isEmpty() ? formatForExtension(outputPath) : format;

    QFileInfo outFi(outputPath);
    QString absOutput = outFi.absoluteFilePath();

    if (abcOutput) {
        // A cache holds every mesh of the file (one xform + mesh per entity),
        // so unlike the single-entity formats this exports them all.
        const AlembicExporter::Result ar =
            AlembicExporter::exportEntities(entities, absOutput, abcOpts);
        if (!ar.ok) {
            SentryReporter::captureMessage(
                QString("CLI convert: Alembic export failed: %1").arg(ar.error), "error");
            err() << "Error: Alembic export failed: " << ar.error << Qt::endl;
            return 1;
        }
        cliWrite(QString("Converted: %1 -> %2 (%3 mesh%4, %5 frame%6 @ %7 fps%8)\n")
                 .arg(fi.fileName(), outFi.fileName())
                 .arg(ar.shapeCount).arg(ar.shapeCount == 1 ? "" : "es")
                 .arg(ar.frameCount).arg(ar.frameCount == 1 ? "" : "s")
                 .arg(abcOpts.fps)
                 .arg(ar.animationsUsed.isEmpty() ? QString()
                      : QString(", clip: %1").arg(ar.animationsUsed.join(", "))));
        return 0;
    }

    int result = MeshImporterExporter::exporter(node, absOutput, fmt);
    if (result != 0) {
        SentryReporter::captureMessage(QString("CLI convert: export failed (.%1 -> .%2)").arg(fi.suffix(), QFileInfo(outputPath).suffix()), "error");
        err() << "Error: Export failed." << Qt::endl;
        return 1;
    }

    // Optional Draco mesh compression on the written glTF/glb (#506). Runs as a
    // post-process because Assimp's glTF2 exporter cannot write Draco itself.
    if (compress == "draco") {
        SentryReporter::addBreadcrumb("cli.convert",
            QString("Draco compress %1").arg(outFi.fileName()));
        MeshDracoEncoder::Result dr = MeshDracoEncoder::compressFile(absOutput);
        if (dr.nothingEligible) {
            // Not a failure: the conversion succeeded, there was just nothing
            // safe to compress (e.g. an all-skinned Mixamo character). Keep the
            // valid uncompressed export and exit 0 with a clear warning.
            err() << "Warning: " << dr.error << Qt::endl;
            cliWrite(QString("Converted: %1 -> %2 (uncompressed; no primitive "
                             "eligible for Draco)\n")
                     .arg(fi.fileName(), outFi.fileName()));
            return 0;
        }
        if (!dr.ok) {
            SentryReporter::captureMessage(
                QString("CLI convert: Draco compression failed: %1").arg(dr.error), "error");
            err() << "Error: Draco compression failed: " << dr.error << Qt::endl;
            // The uncompressed export was already written to absOutput and is a
            // valid file — say so, so a caller treating exit 1 as "no output"
            // doesn't act on a stale/uncompressed file unknowingly.
            err() << "Note: an uncompressed " << outFi.fileName()
                  << " was written before compression failed." << Qt::endl;
            return 1;
        }
        // Report the on-disk file-size change (what the user actually cares
        // about), plus the geometry-only ratio. For a .gltf output the buffer
        // is re-embedded as base64 (~+33%), so the geometry ratio alone can
        // read "smaller" while the file grew — show both.
        const double geoRatio = dr.originalBinBytes > 0
            ? 100.0 * (1.0 - double(dr.compressedBinBytes) / double(dr.originalBinBytes))
            : 0.0;
        const double fileRatio = dr.originalFileBytes > 0
            ? 100.0 * (1.0 - double(dr.outputFileBytes) / double(dr.originalFileBytes))
            : 0.0;
        // Build the "%" strings first so the literal percent sign never sits
        // next to a QString::arg placeholder (QString has no printf %%-escape).
        const QString geoPct = QString::number(geoRatio, 'f', 1) + "%";
        const QString filePct = QString::number(fileRatio, 'f', 1) + "%";
        cliWrite(QString("Converted: %1 -> %2 (Draco: %3/%4 primitives; "
                         "geometry %5 -> %6 bytes, %7 smaller; "
                         "file %8 -> %9 bytes, %10 smaller)\n")
                 .arg(fi.fileName(), outFi.fileName())
                 .arg(dr.primitivesCompressed).arg(dr.primitivesTotal)
                 .arg(dr.originalBinBytes).arg(dr.compressedBinBytes)
                 .arg(geoPct)
                 .arg(dr.originalFileBytes).arg(dr.outputFileBytes)
                 .arg(filePct));
        return 0;
    }

    cliWrite(QString("Converted: %1 -> %2\n").arg(fi.fileName(), outFi.fileName()));

    return 0;
}

int CLIPipeline::cmdFix(int argc, char* argv[])
{
    // Parse: fix <file> -o <output> [flags]
    QString inputPath, outputPath;
    FixOptions opts;
    bool allFlag = false;

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "fix" || arg == "--cli") continue;
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputPath = QString(argv[++i]);
            continue;
        }
        if (arg == "--remove-degenerates") { opts.removeDegenerates = true; continue; }
        if (arg == "--merge-materials") { opts.mergeMaterials = true; continue; }
        if (arg == "--weld-vertices") { opts.weldVertices = true; continue; }
        if (arg == "--all") { allFlag = true; continue; }
        if (!arg.startsWith("-") && inputPath.isEmpty()) {
            inputPath = arg;
            continue;
        }
    }

    if (inputPath.isEmpty()) {
        err() << "Error: Missing required arguments." << Qt::endl;
        err() << "Usage: qtmesh fix <file> [-o <output>] [--remove-degenerates] [--merge-materials] [--weld-vertices] [--all]" << Qt::endl;
        return 2;
    }

    if (outputPath.isEmpty()) {
        outputPath = inputPath;  // overwrite in place
    }

    QFileInfo fi(inputPath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << inputPath << Qt::endl;
        return 1;
    }

    if (allFlag) {
        opts.removeDegenerates = true;
        opts.mergeMaterials = true;
        opts.weldVertices = true;
    }

    QFileInfo outFi(outputPath);

    // Get "before" counts using the same Assimp flags as the standard import
    // pipeline, so numbers match what `info` reports for the file on disk.
    unsigned int vertsBefore = 0, trisBefore = 0;
    {
        Assimp::Importer rawImporter;
        rawImporter.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);
        unsigned int stdFlags = aiProcess_CalcTangentSpace |
                                aiProcess_JoinIdenticalVertices |
                                aiProcess_Triangulate |
                                aiProcess_RemoveComponent |
                                aiProcess_GenSmoothNormals |
                                aiProcess_ValidateDataStructure |
                                aiProcess_OptimizeGraph |
                                aiProcess_LimitBoneWeights |
                                aiProcess_SortByPType |
                                aiProcess_ImproveCacheLocality |
                                aiProcess_FixInfacingNormals |
                                aiProcess_PopulateArmatureData |
                                aiProcess_OptimizeMeshes |
                                aiProcess_GlobalScale;
        const aiScene* rawScene = rawImporter.ReadFile(
            fi.absoluteFilePath().toStdString(), stdFlags);
        if (rawScene) {
            for (unsigned int m = 0; m < rawScene->mNumMeshes; ++m) {
                vertsBefore += rawScene->mMeshes[m]->mNumVertices;
                trisBefore += rawScene->mMeshes[m]->mNumFaces;
            }
        }
    }

    // Route through the Ogre pipeline (MeshImporterExporter).
    // The standard Assimp import already applies key fixes:
    //   JoinIdenticalVertices, GenSmoothNormals, ValidateDataStructure,
    //   OptimizeMeshes, OptimizeGraph, ImproveCacheLocality, CalcTangentSpace.
    // MeshImporterExporter::exporter uses the custom FBXExporter for FBX
    // (Assimp's FBX exporter is broken and produces files that freeze viewers).
    if (!initOgreHeadless()) return 1;

    QStringList fixFlags;
    if (opts.removeDegenerates) fixFlags << "remove-degenerates";
    if (opts.mergeMaterials) fixFlags << "merge-materials";
    if (opts.weldVertices) fixFlags << "weld-vertices";
    SentryReporter::addBreadcrumb("cli.fix", QString("Fix .%1 -> .%2%3")
        .arg(fi.suffix(), outFi.suffix(),
             fixFlags.isEmpty() ? "" : " [" + fixFlags.join(", ") + "]"));

    MeshImporterExporter::importer({fi.absoluteFilePath()}, opts.toAssimpFlags());
    auto& entities = Manager::getSingleton()->getEntities();
    if (entities.isEmpty()) {
        SentryReporter::captureMessage(QString("CLI fix: import failed (.%1)").arg(fi.suffix()), "error");
        err() << "Error: Failed to load file: " << inputPath << Qt::endl;
        return 1;
    }

    // Weld co-located vertices (index remap of byte-identical duplicates +
    // unified skin weights across seam twins — the animation-tearing fix).
    int weldedRefs = 0, weightsUnified = 0, weldFailures = 0;
    if (opts.weldVertices) {
        for (Ogre::Entity* entity : entities) {
            const MeshWeldOps::Report r = MeshWeldOps::apply(entity);
            if (r.ok) {
                weldedRefs += r.weldedVertices;
                weightsUnified += r.weightsUnified;
            } else {
                // Never let a failure read as "nothing needed welding" — the
                // MCP tool surfaces rep.error, so the CLI must too.
                ++weldFailures;
                err() << "Warning: weld skipped for '"
                      << QString::fromStdString(entity->getName()) << "': "
                      << (r.error.isEmpty() ? QStringLiteral("unknown error")
                                            : r.error)
                      << Qt::endl;
            }
        }
    }

    // Gather "after" counts from Ogre entities
    unsigned int vertsAfter = 0, trisAfter = 0;
    for (Ogre::Entity* entity : entities) {
        MeshInfo info = extractMeshInfo(entity, fi.fileName());
        vertsAfter += info.vertices;
        trisAfter += info.triangles;
    }

    auto* node = entities.first()->getParentSceneNode();
    QString fmt = formatForExtension(outputPath);

    int result = MeshImporterExporter::exporter(node, outFi.absoluteFilePath(), fmt);
    if (result != 0) {
        SentryReporter::captureMessage(QString("CLI fix: export failed (.%1 -> .%2)").arg(fi.suffix(), outFi.suffix()), "error");
        err() << "Error: Export failed." << Qt::endl;
        return 1;
    }

    // Report
    QString report;
    report += QString("Fixed: %1 -> %2\n").arg(fi.fileName(), outFi.fileName());
    report += "  Standard: join-vertices, recalc-normals, optimize, validate\n";
    if (opts.anySet()) {
        QStringList extras;
        if (opts.removeDegenerates) extras << "remove-degenerates";
        if (opts.mergeMaterials) extras << "merge-materials";
        if (opts.weldVertices) extras << "weld-vertices";
        report += QString("  Extra: %1\n").arg(extras.join(", "));
        if (opts.weldVertices) {
            report += QString("  Weld: %1 index reference(s) remapped, "
                              "%2 seam vertex weight(s) unified\n")
                          .arg(weldedRefs).arg(weightsUnified);
            if (weldFailures > 0)
                report += QString("        (%1 mesh(es) could not be welded — "
                                  "see warnings above)\n").arg(weldFailures);
        }
    }

    if (vertsBefore > 0) {
        double vertChange = ((double)vertsAfter - (double)vertsBefore) / (double)vertsBefore * 100.0;
        report += QString("  Vertices: %1 -> %2").arg(vertsBefore).arg(vertsAfter);
        if (vertsBefore == vertsAfter)
            report += " (unchanged)";
        else
            report += QString(" (%1%2%)").arg(vertChange >= 0 ? "+" : "").arg(vertChange, 0, 'f', 1);
        report += "\n";

        double triChange = trisBefore > 0
            ? ((double)trisAfter - (double)trisBefore) / (double)trisBefore * 100.0 : 0.0;
        report += QString("  Triangles: %1 -> %2").arg(trisBefore).arg(trisAfter);
        if (trisBefore == trisAfter)
            report += " (unchanged)";
        else
            report += QString(" (%1%2%)").arg(triChange >= 0 ? "+" : "").arg(triChange, 0, 'f', 1);
        report += "\n";
    }

    cliWrite(report);
    GamificationManager::noteOperation(
        QStringLiteral("fix"),
        {{QStringLiteral("verts_before"), static_cast<qint64>(vertsBefore)},
         {QStringLiteral("verts_after"), static_cast<qint64>(vertsAfter)},
         {QStringLiteral("tris_before"), static_cast<qint64>(trisBefore)},
         {QStringLiteral("tris_after"), static_cast<qint64>(trisAfter)}},
        GamificationManager::Surface::Cli);
    return 0;
}

int CLIPipeline::cmdAnimGenerate(const QString& filePath, const QString& prompt,
                                 float duration, const QString& outputPath,
                                 bool jsonOutput, bool useModel,
                                 float armSpaceDeg, bool footPin,
                                 int smoothFps, int variantIndex,
                                 bool verticalDescent)
{
    // #411 text-to-motion (template-clip MVP): match the prompt to a permissive
    // CMU motion clip from the downloadable library, retarget it onto the mesh's
    // skeleton via the #409 canonical mapping, and re-export.
    QFileInfo fi(filePath);
    if (!fi.exists()) { err() << "Error: File not found: " << filePath << Qt::endl; return 1; }
    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.text_to_motion"),
                                  QStringLiteral("CLI anim --generate"));

    // Acquire the canonical clip from one of two sources:
    //   (A) the EXPERIMENTAL trained model (--model), tried first when requested;
    //   (B) the TEMPLATE-clip library (default + automatic fallback).
    // Both yield LOCAL-frame quats consumed identically by applyMotionClip.
    QString action;
    std::vector<std::vector<std::array<float, 4>>> quats;
    int fps = 30;
    bool worldFrame = false;
    std::vector<std::array<float, 4>> cmuRest;   // template-only (model has none)
    std::vector<std::array<float, 3>> clipDirs;
    std::vector<float> clipRefRoll;   // #954
    std::vector<float> clipRootY;              // #838 non-locomotion hip drop
    std::vector<std::vector<std::array<float, 4>>> clipFingers;  // #838 fingers
    std::vector<std::array<float, 3>> clipFingerRest;            // #838
    QString clipSource;
    // #1010: a composed action name ("walk_sit_wave") matches no canonical
    // label, so the descent gate must come from the SELECTION, not the name.
    bool selDescent = false;

    bool gotClip = false;
    // #1034: the trained model consumes the WHOLE prompt as one text condition
    // and emits ONE clip, so a sequenced prompt comes back as a single averaged
    // pose. Composition lives only on the template path — route there and say
    // so on stderr rather than silently returning a blend.
    if (useModel && MotionComposer::promptHasMultipleSteps(prompt)) {
        useModel = false;
        err() << "Note: multi-step prompt — using the template library "
                 "(the trained model generates a single motion)." << Qt::endl;
    }

    if (useModel) {
        const QString mp = MotionGenerator::ensureModelBlocking();
        if (mp.isEmpty()) {
            err() << "Note: text-to-motion model unavailable "
                     "(needs ONNX build + first-use download); using template library."
                  << Qt::endl;
        } else {
            const auto mr = MotionGenerator::generate(prompt, mp,
                                                      MotionGenerator::vocabPath(),
                                                      duration);
            if (mr.ok) {
                action = mr.matchedAction;
                quats = mr.clip.quats;
                fps = mr.clip.fps;
                worldFrame = mr.worldFrame;  // v4/v5 models: world-frame quats
                if (!mr.clip.restWorld.empty() && !mr.clip.restDir.empty()) {
                    // v5 models (#858) ship their canonical reference triple
                    // in the vocab — the clip rides the same bind-referenced
                    // direction retarget as v5 template clips.
                    cmuRest = mr.clip.restWorld;
                    clipDirs = mr.clip.restDir;
                } else {
                    // Legacy v4 models carry no reference triple — borrow a
                    // template clip's canonical bone directions so the
                    // retarget can synthesize a BIND-referenced base pose
                    // instead of harvesting the rig's other animations
                    // (contamination).
                    clipDirs = MotionLibrary::referenceDirsForPrompt(prompt);
                }
                clipSource = QStringLiteral("model");
                gotClip = true;
            } else {
                err() << "Note: model generation failed (" << mr.error
                      << "); using template library." << Qt::endl;
            }
        }
    }

    if (!gotClip) {
        const QString libPath = MotionLibrary::ensureLibraryBlocking();
        if (libPath.isEmpty()) {
            err() << "Error: motion library unavailable (offline, or set "
                     "QTMESH_MOTION_LIBRARY_BASE_URL)." << Qt::endl;
            return 1;
        }
        MotionLibrary lib;
        if (!lib.loadFromFile(libPath)) {
            err() << "Error: " << lib.error() << Qt::endl; return 1;
        }
        // Curation harness (#838): --variant N forces a SPECIFIC clip index,
        // bypassing the quality-weighted random pick, so every variant of an
        // action can be rendered and reviewed one-by-one.
        int idx;
        if (variantIndex >= 0) {
            if (variantIndex >= lib.clipCount()) {
                err() << "Error: --variant " << variantIndex << " out of range (0.."
                      << (lib.clipCount() - 1) << ")." << Qt::endl;
                return 1;
            }
            idx = variantIndex;
            action = lib.clip(idx).action;
        } else {
            // #1010 composed path: a MULTI-STEP prompt ("walk then sit then
            // wave twice") builds one stitched clip from several takes; a
            // single-action prompt falls through to the original matchPrompt
            // selection unchanged.
            const auto sel = MotionComposer::selectForPrompt(prompt, lib);
            if (!sel.ok) {
                err() << "Error: " << sel.error << ". Known actions:";
                for (const QString& a : lib.actions()) err() << " " << a;
                err() << Qt::endl;
                return 1;
            }
            for (const QString& u : sel.unresolved)
                err() << "Note: ignored \"" << u << "\" (no matching action)."
                      << Qt::endl;
            if (sel.composed) {
                err() << "Composed " << sel.steps.size() << " steps:";
                for (const QString& a : sel.steps) err() << " " << a;
                err() << Qt::endl;
            }
            action = sel.action;
            quats = sel.quats;
            fps = sel.fps;
            worldFrame = lib.isWorldFrame();
            cmuRest = sel.restWorld.empty() ? lib.cmuRestWorld() : sel.restWorld;
            clipDirs = sel.restDir;
            clipRefRoll = sel.refRoll;
            clipRootY = sel.rootY;
            if (lib.jointCount() == MotionInbetween::canonicalJointCount()) {
                clipFingers = sel.fingers;
                clipFingerRest = sel.fingerRestDir;
            }
            clipSource = QStringLiteral("template");
            selDescent = sel.verticalDescent;
            idx = -2;   // handled; skip the single-clip block below
        }
        if (idx == -1) {
            err() << "Error: no motion matched \"" << prompt << "\". Known actions:";
            for (const QString& a : lib.actions()) err() << " " << a;
            err() << Qt::endl;
            return 1;
        }
        if (idx >= 0) {
        const MotionLibrary::Clip& clip = lib.clip(idx);
        quats = clip.quats;
        fps = clip.fps;
        worldFrame = lib.isWorldFrame();
        cmuRest = clip.restWorld.empty() ? lib.cmuRestWorld()
                                         : clip.restWorld;
        clipDirs = clip.restDir;
        clipRefRoll = clip.refRoll;   // #954 bind-anchored roll
        clipRootY = clip.rootY;
        // V2 (schema v4, 52 joints): fingers are canonical joints 22..51 and
        // retarget via the body path in applyMotionClip — the separate
        // applyFingerCurl side-channel MUST NOT also fire (double application).
        // Only feed the side-channel for V1 (22-joint) libraries.
        if (lib.jointCount() == MotionInbetween::canonicalJointCount()) {
            clipFingers = clip.fingers;
            clipFingerRest = clip.fingerRestDir;   // #838 rest ref (per-clip)
        }
        clipSource = QStringLiteral("template");
        selDescent = MotionLibrary::isVerticalDescentAction(action);
        }   // end single-clip block (idx >= 0)
        // Optionally retime the clip to a requested duration by frame stride/pad.
        // Works for BOTH paths, so it reads the resolved arrays rather than the
        // library clip (a composed clip has no single source Clip).
        if (duration > 0.05f && quats.size() >= 2) {
            const int srcFrames = static_cast<int>(quats.size());
            const int want = std::max(2, int(duration * fps));
            std::vector<std::vector<std::array<float, 4>>> retimed(want);
            std::vector<float> retimedY;
            std::vector<std::vector<std::array<float, 4>>> retimedFingers;
            const bool hadY = static_cast<int>(clipRootY.size()) == srcFrames;
            // The V1 finger side-channel must retime WITH the body, or
            // applyFingerCurl writes finger keys at the source duration while
            // the body plays the retimed one.
            const bool hadFingers =
                static_cast<int>(clipFingers.size()) == srcFrames;
            if (hadY) retimedY.resize(want);
            if (hadFingers) retimedFingers.resize(want);
            for (int f = 0; f < want; ++f) {
                const float src = (srcFrames - 1) * (float(f) / float(want - 1));
                const int si = std::min(srcFrames - 1, int(src + 0.5f));
                retimed[f] = quats[si];
                if (hadY) retimedY[f] = clipRootY[si];
                if (hadFingers) retimedFingers[f] = clipFingers[si];
            }
            quats.swap(retimed);
            if (hadY) clipRootY.swap(retimedY);
            if (hadFingers) clipFingers.swap(retimedFingers);
        }
    }

    MeshImporterExporter::importer({fi.absoluteFilePath()});
    auto& entities = Manager::getSingleton()->getEntities();
    Ogre::Entity* entity = nullptr;
    for (auto* e : entities)
        if (e && e->getMovableType() == "Entity" && e->hasSkeleton()) { entity = e; break; }
    if (!entity) {
        err() << "Error: " << filePath << " has no skinned mesh — text-to-motion "
                 "needs a rigged humanoid skeleton to retarget onto." << Qt::endl;
        return 1;
    }
    Ogre::SkeletonPtr skel = entity->getMesh()->getSkeleton();

    const std::string animName = ("generated_" + action).toStdString();
    // Auto-rigged (no prior animation) meshes that face −Z would walk
    // backward — detect facing from the mesh's foot region.
    const bool yaw180 = AnimationMerger::detectBackwardFacing(entity);
    auto res = AnimationMerger::applyMotionClip(skel.get(), animName, quats, fps,
                                                worldFrame, cmuRest,
                                                /*refineWithModel=*/false,
                                                /*refineStride=*/8, yaw180,
                                                clipDirs,
                                                clipSource == QStringLiteral("model"),
                                                clipRootY,
                                                verticalDescent && selDescent,
                                                /*cmuLibraryHandedness=*/true,
                                                clipRefRoll);
    if (!res.ok) {
        err() << "Error: " << res.error << Qt::endl; return 1;
    }
    err() << "(source: " << clipSource << ")" << Qt::endl;

    // #837 quality post-pass (ON by default, --no-smooth-bake disables,
    // --smooth-fps N tunes): bake sparse -> re-bake at clip rate. A temporal
    // low-pass that removes retarget trembling; runs BEFORE arm-space and
    // foot pinning so the pin targets stay exact.
    if (qEnvironmentVariableIsSet("QTMESH_T2M_DEBUG"))
        AnimationMerger::debugDumpAnatomy(skel.get(), animName, "pre-post");
    if (smoothFps > 0) {
        if (AnimationMerger::smoothBakeAnimation(skel.get(), animName,
                                                 smoothFps, fps) > 0)
            err() << "(smooth-bake: " << smoothFps << " -> " << fps
                  << " fps)" << Qt::endl;
        if (qEnvironmentVariableIsSet("QTMESH_T2M_DEBUG"))
            AnimationMerger::debugDumpAnatomy(skel.get(), animName,
                                              "post-smooth");
    }

    // #838: ground crouch/kneel/work clips (drop the root so the lowest foot
    // plants on the floor — fixes the "floating worker"). Descent actions only.
    if (verticalDescent && selDescent) {
        if (AnimationMerger::groundRootToFeet(skel.get(), animName) > 0)
            err() << "(grounded to feet)" << Qt::endl;
    }

    // #838: transfer finger animation onto the target rig's fingers.
    if (!clipFingers.empty()) {
        const int nf = AnimationMerger::applyFingerCurl(
            skel.get(), animName, clipFingers, fps, clipFingerRest);
        if (nf > 0) err() << "(fingers: " << nf << " bones)" << Qt::endl;
    }

    // #854: optional Mixamo-style arm-space post-process before export.
    if (std::abs(armSpaceDeg) > 1e-4f) {
        if (AnimationMerger::adjustArmSpace(skel.get(), animName, armSpaceDeg)) {
            SentryReporter::addBreadcrumb(
                QStringLiteral("ai.tool_call"),
                QStringLiteral("arm_space %1 deg").arg(armSpaceDeg));
            err() << "(arm-space: " << armSpaceDeg << " deg)" << Qt::endl;
        } else
            err() << "Note: arm-space adjustment skipped (no arm roles)."
                  << Qt::endl;
    }

    if (qEnvironmentVariableIsSet("QTMESH_T2M_DEBUG"))
        AnimationMerger::debugDumpAnatomy(skel.get(), animName, "pre-footpin");
    // #856: foot-contact cleanup — ON by default (--no-foot-pin disables).
    if (footPin) {
        const auto fp = AnimationMerger::pinFeet(skel.get(), animName);
        if (fp.ok && fp.spans > 0) {
            SentryReporter::addBreadcrumb(
                QStringLiteral("ai.tool_call"),
                QStringLiteral("foot_pin %1 spans").arg(fp.spans));
            err() << "(foot-pin: " << fp.spans << " contact span(s), "
                  << fp.keyframesAdjusted << " keyframes)" << Qt::endl;
        } else if (!fp.ok)
            err() << "Note: foot-pin skipped (" << fp.error << ")." << Qt::endl;
    }

    auto* node = entity->getParentSceneNode();
    const QString fmt = formatForExtension(outputPath);
    if (MeshImporterExporter::exporter(node, QFileInfo(outputPath).absoluteFilePath(), fmt) != 0) {
        err() << "Error: export failed." << Qt::endl; return 1;
    }

    if (jsonOutput) {
        QJsonObject root;
        root["prompt"] = prompt; root["action"] = action; root["source"] = clipSource;
        root["animation"] = QString::fromStdString(animName);
        root["frames"] = res.frames; root["length"] = res.length;
        root["tracksWritten"] = res.tracksWritten; root["canonicalJoints"] = res.canonicalJoints;
        root["output"] = QFileInfo(outputPath).fileName();
        cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact)) + "\n");
    } else {
        cliWrite(QString("Generated motion '%1' (%2, %3) → %4 bones over %5 joints, "
                         "%6 frames (%7s) → %8\n")
                     .arg(action, clipSource, QString::fromStdString(animName))
                     .arg(res.tracksWritten).arg(res.canonicalJoints)
                     .arg(res.frames).arg(res.length, 0, 'f', 1)
                     .arg(QFileInfo(outputPath).fileName()));
    }
    return 0;
}

// ---------------------------------------------------------------------------
// #523 — anim <source> --retarget <target>
// ---------------------------------------------------------------------------
namespace {
QList<Ogre::Entity*> skeletalEntitiesNow()
{
    QList<Ogre::Entity*> out;
    for (Ogre::MovableObject* obj : Manager::getSingleton()->getEntities())
        if (obj && obj->getMovableType() == "Entity" && static_cast<Ogre::Entity*>(obj)->hasSkeleton())
            out.push_back(static_cast<Ogre::Entity*>(obj));
    return out;
}

Ogre::Entity* importSkeletal(const QString& path, QString* why)
{
    const QList<Ogre::Entity*> before = skeletalEntitiesNow();
    MeshImporterExporter::importer({QFileInfo(path).absoluteFilePath()});
    for (Ogre::Entity* e : skeletalEntitiesNow())
        if (!before.contains(e)) return e;
    if (why) *why = QStringLiteral("%1 has no skinned mesh with a skeleton").arg(path);
    return nullptr;
}
}  // namespace

int CLIPipeline::cmdAnimRetarget(int argc, char* argv[])
{
    QString sourcePath, targetPath, bonemapArg, animArg, nameArg, outputPath, saveMapPath;
    QString translationArg = QStringLiteral("root"), restArg = QStringLiteral("bind");
    bool align = true, json = false, printMap = false;
    int fps = 30;
    auto usage = [&]() {
        err() << "Usage: qtmesh anim <source> --retarget <target> [--bonemap <file.bonemap|"
              << Retarget::bundledBoneMapNames().join('|') << ">]\n"
                 "         [--anim <name>] [--name <new clip>] [--translation none|root|all]\n"
                 "         [--source-rest bind|first-frame] [--no-align] [--fps N]\n"
                 "         [--save-bonemap <out.bonemap>] [--print-bonemap] [--json] -o <output>"
              << Qt::endl;
    };
    for (int i = 1; i < argc; ++i) {
        const QString a(argv[i]);
        auto next = [&]() -> QString { return i + 1 < argc ? QString(argv[++i]) : QString(); };
        if (a == "anim" || a == "--cli") continue;
        if (a == "--retarget") { targetPath = next(); continue; }
        if (a == "--bonemap") { bonemapArg = next(); continue; }
        if (a == "--anim" || a == "--animation") { animArg = next(); continue; }
        if (a == "--name") { nameArg = next(); continue; }
        if (a == "--translation") { translationArg = next(); continue; }
        if (a == "--rotation-only") { translationArg = QStringLiteral("none"); continue; }
        if (a == "--source-rest") { restArg = next(); continue; }
        if (a == "--no-align") { align = false; continue; }
        if (a == "--fps") { fps = next().toInt(); continue; }
        if (a == "--save-bonemap") { saveMapPath = next(); continue; }
        if (a == "--print-bonemap") { printMap = true; continue; }
        if (a == "--json") { json = true; continue; }
        if (a == "-o" || a == "--output") { outputPath = next(); continue; }
        if (!a.startsWith('-') && sourcePath.isEmpty()) { sourcePath = a; continue; }
        err() << "Error: unknown option '" << a << "'." << Qt::endl;
        usage();
        return 2;
    }

    Retarget::Options opts;
    opts.alignDirections = align;
    if (!Retarget::translationModeFromId(translationArg, &opts.translation)) {
        err() << "Error: --translation must be none, root or all." << Qt::endl; return 2;
    }
    if (!Retarget::sourceRestFromId(restArg, &opts.sourceRest)) {
        err() << "Error: --source-rest must be bind or first-frame." << Qt::endl; return 2;
    }
    if (fps <= 0 || fps > 240) { err() << "Error: --fps must be 1..240." << Qt::endl; return 2; }
    if (sourcePath.isEmpty() || targetPath.isEmpty()) {
        err() << "Error: need a source file and --retarget <target file>." << Qt::endl;
        usage();
        return 2;
    }
    const bool dryRun = printMap && outputPath.isEmpty();
    if (outputPath.isEmpty() && !dryRun && saveMapPath.isEmpty()) {
        err() << "Error: -o <output> is required (or --print-bonemap / --save-bonemap only)." << Qt::endl;
        return 2;
    }
    for (const QString& f : {sourcePath, targetPath})
        if (!QFileInfo::exists(f)) { err() << "Error: File not found: " << f << Qt::endl; return 1; }

    // Load an explicit map before importing anything, so a typo fails fast.
    Retarget::BoneMap map;
    bool haveMap = false;
    if (!bonemapArg.isEmpty()) {
        QString e;
        if (Retarget::bundledBoneMap(bonemapArg, &map)) haveMap = true;
        else if (QFileInfo::exists(bonemapArg) && Retarget::BoneMap::load(bonemapArg, &map, &e)) haveMap = true;
        else {
            err() << "Error: --bonemap '" << bonemapArg << "' is neither a bundled map ("
                  << Retarget::bundledBoneMapNames().join(", ") << ") nor a readable .bonemap"
                  << (e.isEmpty() ? QString() : QStringLiteral(": ") + e) << "." << Qt::endl;
            return 2;
        }
    }

    if (!initOgreHeadless()) return 1;
    SentryReporter::addBreadcrumb(QStringLiteral("scene.anim.retarget.cli"),
        QStringLiteral("CLI retarget %1 -> %2 (bonemap=%3)")
            .arg(QFileInfo(sourcePath).fileName(), QFileInfo(targetPath).fileName(),
                 bonemapArg.isEmpty() ? QStringLiteral("auto") : bonemapArg));

    QString why;
    Ogre::Entity* src = importSkeletal(sourcePath, &why);
    if (!src) { err() << "Error: " << why << "." << Qt::endl; return 1; }
    Ogre::Entity* tgt = importSkeletal(targetPath, &why);
    if (!tgt) { err() << "Error: " << why << "." << Qt::endl; return 1; }

    const auto srcNames = Retarget::boneNames(src->getSkeleton());
    const auto tgtNames = Retarget::boneNames(tgt->getSkeleton());
    QStringList unresolved;
    Retarget::AutoMapReport autoRep;
    if (haveMap) {
        map = Retarget::resolveMap(map, srcNames, tgtNames, &unresolved);
    } else {
        autoRep = Retarget::autoMap(srcNames, tgtNames);
        map = autoRep.map;
    }
    if (!saveMapPath.isEmpty()) {
        QString e;
        if (map.name.isEmpty() || map.name == QLatin1String("auto"))
            map.name = QFileInfo(saveMapPath).completeBaseName();
        if (!map.save(saveMapPath, &e)) { err() << "Error: " << e << Qt::endl; return 1; }
        err() << "Saved bone map (" << map.pairs.size() << " pairs) to " << saveMapPath << Qt::endl;
    }
    if (printMap) {
        // With -o the bone map rides inside the final JSON report, so stdout
        // stays ONE document; a dry run prints the map alone.
        if (json) { if (outputPath.isEmpty()) cliWrite(QString::fromUtf8(map.toJson())); }
        else {
            cliWrite(QStringLiteral("Bone map: %1 pairs\n").arg(map.pairs.size()));
            for (const auto& p : map.pairs)
                cliWrite(QStringLiteral("  %1 -> %2\n").arg(QString::fromStdString(p.source),
                                                            QString::fromStdString(p.target)));
            for (const auto& s : autoRep.unmappedSource)
                cliWrite(QStringLiteral("  %1 -> (unmapped)\n").arg(QString::fromStdString(s)));
        }
    }
    if (outputPath.isEmpty()) return map.pairs.empty() ? 1 : 0;
    if (map.pairs.empty()) {
        err() << "Error: no bone of the source maps onto the target"
              << (haveMap ? " with that bone map" : "") << "." << Qt::endl;
        return 1;
    }

    // Which clips: --anim, else every clip of the source.
    std::vector<std::string> clips;
    Ogre::SkeletonInstance* ss = src->getSkeleton();
    if (!animArg.isEmpty()) {
        if (!ss->hasAnimation(animArg.toStdString())) {
            err() << "Error: the source has no animation '" << animArg << "'. Available:";
            for (unsigned short i = 0; i < ss->getNumAnimations(); ++i)
                err() << " '" << QString::fromStdString(ss->getAnimation(i)->getName()) << "'";
            err() << Qt::endl;
            return 1;
        }
        clips.push_back(animArg.toStdString());
    } else {
        for (unsigned short i = 0; i < ss->getNumAnimations(); ++i)
            clips.push_back(ss->getAnimation(i)->getName());
    }
    if (clips.empty()) { err() << "Error: the source has no skeletal animation." << Qt::endl; return 1; }
    if (!nameArg.isEmpty() && clips.size() > 1) {
        err() << "Error: --name needs --anim (it names ONE clip)." << Qt::endl; return 2;
    }

    QJsonArray made;
    for (const std::string& clip : clips) {
        const std::string name = Retarget::uniqueAnimationName(
            tgt->getSkeleton(), nameArg.isEmpty() ? clip : nameArg.toStdString());
        const Retarget::Result r = Retarget::retarget(ss, clip, tgt->getSkeleton(), name, map, opts, fps);
        if (!r.ok) { err() << "Error: retarget of '" << QString::fromStdString(clip) << "' failed: " << r.error << Qt::endl; return 1; }
        SentryReporter::addBreadcrumb(QStringLiteral("scene.anim.retarget.apply"),
            QStringLiteral("CLI %1 -> %2 (%3 bones, %4 frames)").arg(QString::fromStdString(clip),
                QString::fromStdString(name)).arg(r.report.mappedBones).arg(r.frames));
        QJsonObject o;
        o["source"] = QString::fromStdString(clip);
        o["animation"] = QString::fromStdString(name);
        o["frames"] = r.frames;
        o["length"] = r.length;
        o["mapped_bones"] = r.report.mappedBones;
        o["global_alignment"] = r.report.globalAlignment;
        o["height_scale"] = r.report.heightScale;
        o["root_bone"] = QString::fromStdString(r.report.rootTarget);
        made.append(o);
        if (!json)
            cliWrite(QStringLiteral("Retargeted '%1' -> '%2': %3 frames, %4 bones driven, height x%5%6\n")
                         .arg(QString::fromStdString(clip), QString::fromStdString(name)).arg(r.frames)
                         .arg(r.report.mappedBones).arg(r.report.heightScale, 0, 'f', 3)
                         .arg(r.report.globalAlignment ? QString() : QStringLiteral(" (no humanoid frame found; axes used as-is)")));
    }
    tgt->refreshAvailableAnimationState();
    const QString fmt = formatForExtension(outputPath);
    if (MeshImporterExporter::exporter(tgt->getParentSceneNode(),
                                       QFileInfo(outputPath).absoluteFilePath(), fmt) != 0) {
        err() << "Error: export failed." << Qt::endl;
        return 1;
    }
    if (json) {
        QJsonObject root;
        root["ok"] = true;
        root["output"] = QFileInfo(outputPath).absoluteFilePath();
        root["bonemap"] = bonemapArg.isEmpty() ? QStringLiteral("auto") : bonemapArg;
        root["pairs"] = int(map.pairs.size());
        root["translation"] = Retarget::translationModeId(opts.translation);
        root["source_rest"] = Retarget::sourceRestId(opts.sourceRest);
        root["align_directions"] = opts.alignDirections;
        root["animations"] = made;
        if (printMap) root["bonemap_json"] = QJsonDocument::fromJson(map.toJson()).object();
        QJsonArray un;
        for (const QString& u : unresolved) un.append(u);
        root["unresolved_pairs"] = un;
        cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
    } else {
        if (!unresolved.isEmpty())
            cliWrite(QStringLiteral("  (%1 pairs of the bone map name bones these skeletons don't have)\n")
                         .arg(unresolved.size()));
        cliWrite(QStringLiteral("Wrote %1\n").arg(QFileInfo(outputPath).absoluteFilePath()));
    }
    return 0;
}

// ---------------------------------------------------------------------------
// #524 — anim <file> --generator <type> --target <kind:object/channel> [...]
// ---------------------------------------------------------------------------
int CLIPipeline::cmdAnimGenerators(int argc, char* argv[])
{
    struct Spec { QString type; QString target; QList<QPair<QString, QString>> params; };
    QList<Spec> specs;
    QString filePath, outputPath, animArg;
    bool json = false, bake = false, listOnly = false;
    auto usage = [&]() {
        err() << "Usage: qtmesh anim <file> --generator <" << AnimGen::typeIds().join('|') << ">\n"
                 "         --target <kind:object[/sub]/channel[@clip]> [--<param> <value> ...]\n"
                 "         [--generator ... repeat] [--animation <clip>] [--bake] [--json] -o <output>\n"
                 "       qtmesh anim <file> --list-generators [--json]\n"
                 "  kinds: " << AnimGen::kindIds().join('|') << "   ('*' as the object = the imported mesh / its node)\n"
                 "  params: amplitude frequency phase offset seed noise-frequency octaves from to ease\n"
                 "          stiffness damping start duration fps loops closed constant-speed orient points name"
              << Qt::endl;
    };
    for (int i = 1; i < argc; ++i) {
        const QString a(argv[i]);
        auto next = [&]() -> QString { return i + 1 < argc ? QString(argv[++i]) : QString(); };
        // Global flags CLIPipeline::run already honoured — never generator params.
        if (a == "anim" || a == "--cli" || a == "--verbose" || a == "--no-telemetry") continue;
        if (a == "--generator") { specs.append(Spec{next(), QString(), {}}); continue; }
        if (a == "--list-generators") { listOnly = true; continue; }
        if (a == "--target") {
            if (specs.isEmpty()) { err() << "Error: --target must follow --generator." << Qt::endl; return 2; }
            specs.last().target = next();
            continue;
        }
        if (a == "--animation" || a == "--anim") { animArg = next(); continue; }
        if (a == "--bake") { bake = true; continue; }
        if (a == "--json") { json = true; continue; }
        if (a == "-o" || a == "--output") { outputPath = next(); continue; }
        if (a.startsWith("--") && !specs.isEmpty()) {
            if (i + 1 >= argc) { err() << "Error: " << a << " needs a value." << Qt::endl; return 2; }
            specs.last().params.append({a.mid(2), next()});
            continue;
        }
        if (!a.startsWith('-') && filePath.isEmpty()) { filePath = a; continue; }
        err() << "Error: unknown option '" << a << "'." << Qt::endl;
        usage();
        return 2;
    }
    if (filePath.isEmpty()) { usage(); return 2; }
    if (!QFileInfo::exists(filePath)) { err() << "Error: File not found: " << filePath << Qt::endl; return 1; }

    if (listOnly) {
        // Pure file read — no mesh load.
        QFile f(AnimGeneratorManager::sidecarPath(filePath));
        std::vector<AnimGen::Generator> gens;
        if (f.open(QIODevice::ReadOnly)) {
            QString e;
            if (!AnimGen::fromDocument(QJsonDocument::fromJson(f.readAll()).object(), &gens, &e)) {
                err() << "Error: " << f.fileName() << ": " << e << Qt::endl;
                return 1;
            }
        }
        if (json) {
            QJsonArray arr;
            for (const auto& g : gens) { QJsonObject o = AnimGen::toJson(g); o.remove("state"); arr.append(o); }
            cliWrite(QString::fromUtf8(QJsonDocument(QJsonObject{{"file", filePath}, {"generators", arr}})
                                           .toJson(QJsonDocument::Indented)));
        } else if (gens.empty()) {
            cliWrite(QStringLiteral("No generators (%1 not found or empty)\n").arg(f.fileName()));
        } else {
            for (const auto& g : gens)
                cliWrite(QStringLiteral("%1  %2  %3%4\n").arg(g.id, AnimGen::typeId(g.type), AnimGen::formatTarget(g.target),
                                                             g.baked ? QStringLiteral("  [baked]")
                                                             : !g.enabled ? QStringLiteral("  [muted]") : QString()));
        }
        return 0;
    }
    if (specs.isEmpty()) { err() << "Error: give at least one --generator." << Qt::endl; usage(); return 2; }
    if (outputPath.isEmpty()) { err() << "Error: -o <output> is required." << Qt::endl; return 2; }

    // Validate everything that needs no scene before the (slow) import.
    for (const Spec& sp : specs) {
        AnimGen::Type t;
        if (!AnimGen::typeFromId(sp.type, &t)) {
            err() << "Error: unknown generator type '" << sp.type << "' (" << AnimGen::typeIds().join('|') << ")." << Qt::endl;
            return 2;
        }
        if (sp.target.isEmpty()) { err() << "Error: --generator " << sp.type << " needs --target." << Qt::endl; return 2; }
        AnimGen::Target tg;
        QString e;
        if (!AnimGen::parseTarget(sp.target, &tg, &e)) { err() << "Error: " << e << Qt::endl; return 2; }
        AnimGen::Generator probe;
        probe.type = t;
        for (const auto& p : sp.params)
            if (!AnimGen::applyParam(&probe, p.first, p.second, &e)) { err() << "Error: " << e << Qt::endl; return 2; }
    }

    if (!initOgreHeadless()) return 1;
    auto entitiesNow = []() {
        QList<Ogre::Entity*> out;
        for (Ogre::MovableObject* obj : Manager::getSingleton()->getEntities())
            if (obj && obj->getMovableType() == "Entity") out.push_back(static_cast<Ogre::Entity*>(obj));
        return out;
    };
    const QList<Ogre::Entity*> before = entitiesNow();
    MeshImporterExporter::importer({QFileInfo(filePath).absoluteFilePath()});
    Ogre::Entity* ent = nullptr;
    for (Ogre::Entity* e : entitiesNow()) if (!before.contains(e)) { ent = e; break; }
    if (!ent) { err() << "Error: " << filePath << " has no mesh." << Qt::endl; return 1; }

    auto* gm = AnimGeneratorManager::instance();
    QJsonArray made;
    bool sceneLevel = false;
    for (const Spec& sp : specs) {
        AnimGen::Generator g;
        AnimGen::typeFromId(sp.type, &g.type);
        AnimGen::parseTarget(sp.target, &g.target);
        if (g.target.object == QLatin1String("*")) {
            g.target.object = QString::fromStdString(g.target.kind == AnimGen::TargetKind::Node
                ? ent->getParentSceneNode()->getName() : ent->getName());
        }
        if (g.target.clip.isEmpty() && !animArg.isEmpty() && g.target.kind == AnimGen::TargetKind::Bone)
            g.target.clip = animArg;
        for (const auto& p : sp.params) AnimGen::applyParam(&g, p.first, p.second);
        const auto r = gm->add(g, false);
        if (!r.ok) { err() << "Error: " << r.error << Qt::endl; return 1; }
        if (bake) {
            const auto b = gm->bake(r.id, false);
            if (!b.ok) { err() << "Error: bake failed: " << b.error << Qt::endl; return 1; }
        }
        const AnimGen::Generator* added = gm->find(r.id);
        if (added->target.kind == AnimGen::TargetKind::Node || added->target.kind == AnimGen::TargetKind::Light
            || added->target.kind == AnimGen::TargetKind::Material)
            sceneLevel = true;
        QJsonObject o = AnimGen::toJson(*added);
        o.remove("state");
        made.append(o);
        if (!json)
            cliWrite(QStringLiteral("%1 %2 -> %3%4\n").arg(bake ? QStringLiteral("Baked") : QStringLiteral("Added"),
                                                          AnimGen::typeLabel(added->type),
                                                          AnimGen::formatTarget(added->target),
                                                          added->target.kind == AnimGen::TargetKind::Light
                                                              || added->target.kind == AnimGen::TargetKind::Material
                                                              || added->target.kind == AnimGen::TargetKind::Pose
                                                          ? QStringLiteral(" (runtime target: kept in the .generators.json sidecar)")
                                                          : QString()));
    }
    ent->refreshAvailableAnimationState();
    const QString outAbs = QFileInfo(outputPath).absoluteFilePath();
    // Node / light / material targets live on the scene, so export the scene;
    // a bone / morph / pose generator travels with the mesh alone.
    const int rc = sceneLevel ? MeshImporterExporter::sceneExporter(outAbs)
                              : MeshImporterExporter::exporter(ent->getParentSceneNode(), outAbs, formatForExtension(outputPath));
    if (rc != 0) { err() << "Error: export failed." << Qt::endl; return 1; }
    SentryReporter::addBreadcrumb(QStringLiteral("scene.anim.generator.cli"),
                                  QStringLiteral("%1 generators%2").arg(specs.size()).arg(bake ? " baked" : ""));
    if (json) {
        cliWrite(QString::fromUtf8(QJsonDocument(QJsonObject{{"ok", true}, {"output", outAbs}, {"baked", bake},
                                                             {"sidecar", AnimGeneratorManager::sidecarPath(outAbs)},
                                                             {"generators", made}})
                                       .toJson(QJsonDocument::Indented)));
    } else {
        cliWrite(QStringLiteral("Wrote %1 (+ %2)\n").arg(outAbs, QFileInfo(AnimGeneratorManager::sidecarPath(outAbs)).fileName()));
    }
    return 0;
}

int CLIPipeline::cmdAnimConstraints(int argc, char* argv[])
{
    struct Spec { QString type; QString owner; QString target; QString pole; QList<QPair<QString, QString>> params; };
    QList<Spec> specs;
    QString filePath, outputPath, animArg, nodeClip;
    int fps = 30;
    bool json = false, bake = false, listOnly = false;
    auto usage = [&]() {
        err() << "Usage: qtmesh anim <file> --list-constraints [--json]\n"
                 "       qtmesh anim <file> [--constraint <" << AnimCon::typeIds().join('|') << ">\n"
                 "         --owner <ref> [--target <ref>] [--pole <ref>] [--<param> <value> ...]] ...\n"
                 "         [--bake-constraints [--animation <clip>] [--node-clip <name>] [--fps N]] [--json] -o <output>\n"
                 "  ref: bone:<entity>/<bone> | node:<name>   ('*' as the entity/node = the imported mesh / its node)\n"
                 "  params: influence aim up x y z limit-x|y|z min-x|y|z max-x|y|z name\n"
                 "  Constraints already in <file>.constraints.json are loaded with the mesh."
              << Qt::endl;
    };
    for (int i = 1; i < argc; ++i) {
        const QString a(argv[i]);
        auto next = [&]() -> QString { return i + 1 < argc ? QString(argv[++i]) : QString(); };
        if (a == "anim" || a == "--cli" || a == "--verbose" || a == "--no-telemetry") continue;
        if (a == "--list-constraints") { listOnly = true; continue; }
        if (a == "--bake-constraints") { bake = true; continue; }
        if (a == "--constraint") { specs.append(Spec{next(), {}, {}, {}, {}}); continue; }
        if (a == "--owner" || a == "--target" || a == "--pole") {
            if (specs.isEmpty()) { err() << "Error: " << a << " must follow --constraint." << Qt::endl; return 2; }
            QString& slot = a == "--owner" ? specs.last().owner : a == "--target" ? specs.last().target : specs.last().pole;
            slot = next();
            continue;
        }
        if (a == "--animation" || a == "--anim") { animArg = next(); continue; }
        if (a == "--node-clip") { nodeClip = next(); continue; }
        if (a == "--fps") {
            bool ok = false;
            fps = next().toInt(&ok);
            if (!ok || fps < 1 || fps > 240) { err() << "Error: --fps must be 1..240." << Qt::endl; return 2; }
            continue;
        }
        if (a == "--json") { json = true; continue; }
        if (a == "-o" || a == "--output") { outputPath = next(); continue; }
        if (a.startsWith("--") && !specs.isEmpty()) {
            if (i + 1 >= argc) { err() << "Error: " << a << " needs a value." << Qt::endl; return 2; }
            specs.last().params.append({a.mid(2).replace('-', '_'), next()});
            continue;
        }
        if (!a.startsWith('-') && filePath.isEmpty()) { filePath = a; continue; }
        err() << "Error: unknown option '" << a << "'." << Qt::endl;
        usage();
        return 2;
    }
    if (filePath.isEmpty()) { usage(); return 2; }
    if (!QFileInfo::exists(filePath)) { err() << "Error: File not found: " << filePath << Qt::endl; return 1; }

    if (listOnly) {
        // Pure file read — no mesh load.
        QFile f(ConstraintManager::sidecarPath(filePath));
        std::vector<AnimCon::Constraint> cons;
        if (f.open(QIODevice::ReadOnly)) {
            QString e;
            if (!AnimCon::fromDocument(QJsonDocument::fromJson(f.readAll()).object(), &cons, &e)) {
                err() << "Error: " << f.fileName() << ": " << e << Qt::endl;
                return 1;
            }
        }
        if (json) {
            QJsonArray arr;
            for (const auto& c : cons) arr.append(AnimCon::toJson(c));
            cliWrite(QString::fromUtf8(QJsonDocument(QJsonObject{{"file", filePath}, {"constraints", arr}})
                                           .toJson(QJsonDocument::Indented)));
        } else if (cons.empty()) {
            cliWrite(QStringLiteral("No constraints (%1 not found or empty)\n").arg(f.fileName()));
        } else {
            for (const auto& c : cons)
                cliWrite(QStringLiteral("%1  %2  %3%4%5\n")
                             .arg(c.id, AnimCon::typeId(c.type), AnimCon::formatRef(c.owner),
                                  c.target.isEmpty() ? QString() : QStringLiteral(" <- ") + AnimCon::formatRef(c.target),
                                  !c.enabled ? QStringLiteral("  [muted]")
                                  : c.influence < 1.0 ? QStringLiteral("  [influence %1]").arg(c.influence) : QString()));
        }
        return 0;
    }
    if (specs.isEmpty() && !bake) { err() << "Error: give --constraint and/or --bake-constraints." << Qt::endl; usage(); return 2; }
    if (outputPath.isEmpty()) { err() << "Error: -o <output> is required." << Qt::endl; return 2; }

    // Validate everything that needs no scene before the (slow) import.
    for (const Spec& sp : specs) {
        AnimCon::Type t;
        if (!AnimCon::typeFromId(sp.type, &t)) {
            err() << "Error: unknown constraint type '" << sp.type << "' (" << AnimCon::typeIds().join('|') << ")." << Qt::endl;
            return 2;
        }
        AnimCon::Ref r;
        QString e;
        if (sp.owner.isEmpty() || !AnimCon::parseRef(sp.owner, &r, &e)) {
            err() << "Error: --constraint " << sp.type << " needs a valid --owner" << (e.isEmpty() ? "" : ": ") << e << Qt::endl;
            return 2;
        }
        if (AnimCon::needsTarget(t) && sp.target.isEmpty()) {
            err() << "Error: --constraint " << sp.type << " needs --target." << Qt::endl;
            return 2;
        }
        if (!AnimCon::parseRef(sp.target, &r, &e) || !AnimCon::parseRef(sp.pole, &r, &e)) {
            err() << "Error: " << e << Qt::endl;
            return 2;
        }
        AnimCon::Constraint probe;
        probe.type = t;
        for (const auto& p : sp.params)
            if (!AnimCon::applyParam(&probe, p.first, p.second, &e)) { err() << "Error: " << e << Qt::endl; return 2; }
    }

    if (!initOgreHeadless()) return 1;
    auto entitiesNow = []() {
        QList<Ogre::Entity*> out;
        for (Ogre::MovableObject* obj : Manager::getSingleton()->getEntities())
            if (obj && obj->getMovableType() == "Entity") out.push_back(static_cast<Ogre::Entity*>(obj));
        return out;
    };
    const QList<Ogre::Entity*> before = entitiesNow();
    MeshImporterExporter::importer({QFileInfo(filePath).absoluteFilePath()});  // also loads the .constraints.json sidecar
    Ogre::Entity* ent = nullptr;
    for (Ogre::Entity* e : entitiesNow()) if (!before.contains(e)) { ent = e; break; }
    if (!ent) { err() << "Error: " << filePath << " has no mesh." << Qt::endl; return 1; }

    auto* cm = ConstraintManager::instance();
    const QString entName = QString::fromStdString(ent->getName());
    const QString nodeName = QString::fromStdString(ent->getParentSceneNode()->getName());
    auto resolveStar = [&](AnimCon::Ref r) {
        if (r.object == QLatin1String("*")) r.object = r.isBone() ? entName : nodeName;
        return r;
    };
    QJsonArray made;
    for (const Spec& sp : specs) {
        AnimCon::Constraint c;
        AnimCon::typeFromId(sp.type, &c.type);
        AnimCon::parseRef(sp.owner, &c.owner);
        AnimCon::parseRef(sp.target, &c.target);
        AnimCon::parseRef(sp.pole, &c.pole);
        c.owner = resolveStar(c.owner);
        c.target = resolveStar(c.target);
        c.pole = resolveStar(c.pole);
        for (const auto& p : sp.params) AnimCon::applyParam(&c, p.first, p.second);
        const auto r = cm->add(c, false);
        if (!r.ok) { err() << "Error: " << r.error << Qt::endl; return 1; }
        made.append(AnimCon::toJson(*cm->find(r.id)));
        if (!json) cliWrite(QStringLiteral("Added %1 on %2\n").arg(AnimCon::typeLabel(c.type), AnimCon::formatRef(c.owner)));
    }
    if (bake) {
        if (cm->activeCount() == 0) { err() << "Error: no enabled constraints to bake." << Qt::endl; return 1; }
        ConstraintManager::BakeOptions o;
        o.clip = animArg;
        o.nodeClip = nodeClip;
        o.fps = fps;
        const auto b = cm->bake(o, false);
        if (!b.ok) { err() << "Error: bake failed: " << b.error << Qt::endl; return 1; }
        if (!json) cliWrite(cm->status() + QLatin1Char('\n'));
    }
    bool sceneLevel = false;
    for (const auto& c : cm->constraints()) if (!c.owner.isBone()) sceneLevel = true;
    ent->refreshAvailableAnimationState();
    const QString outAbs = QFileInfo(outputPath).absoluteFilePath();
    // Node owners live on the scene (their baked clip is a scene clip), so
    // export the scene; bone owners travel with the mesh alone.
    const int rc = sceneLevel ? MeshImporterExporter::sceneExporter(outAbs)
                              : MeshImporterExporter::exporter(ent->getParentSceneNode(), outAbs, formatForExtension(outputPath));
    if (rc != 0) { err() << "Error: export failed." << Qt::endl; return 1; }
    SentryReporter::addBreadcrumb(QStringLiteral("scene.anim.constraint.cli"),
                                  QStringLiteral("%1 added%2").arg(specs.size()).arg(bake ? ", baked" : ""));
    const bool hasSidecar = QFileInfo::exists(ConstraintManager::sidecarPath(outAbs));
    if (json) {
        QJsonArray all;
        for (const auto& c : cm->constraints()) all.append(AnimCon::toJson(c));
        cliWrite(QString::fromUtf8(QJsonDocument(QJsonObject{{"ok", true}, {"output", outAbs}, {"baked", bake},
                                                             {"sidecar", hasSidecar ? ConstraintManager::sidecarPath(outAbs) : QString()},
                                                             {"added", made}, {"constraints", all}})
                                       .toJson(QJsonDocument::Indented)));
    } else {
        cliWrite(QStringLiteral("Wrote %1%2\n").arg(outAbs, hasSidecar ? QStringLiteral(" (+ ") +
            QFileInfo(ConstraintManager::sidecarPath(outAbs)).fileName() + QLatin1Char(')') : QString()));
    }
    return 0;
}

int CLIPipeline::cmdAnimGraphInfo(int argc, char* argv[])
{
    QString filePath;
    bool json = false;
    for (int i = 1; i < argc; ++i) {
        const QString a(argv[i]);
        if (a == "anim" || a == "--cli" || a == "--verbose" || a == "--no-telemetry" || a == "--graph-info") continue;
        if (a == "--json") { json = true; continue; }
        if (!a.startsWith('-') && filePath.isEmpty()) { filePath = a; continue; }
        err() << "Error: unknown option '" << a << "'.\nUsage: qtmesh anim <file> --graph-info [--json]" << Qt::endl;
        return 2;
    }
    if (filePath.isEmpty()) { err() << "Usage: qtmesh anim <file> --graph-info [--json]" << Qt::endl; return 2; }
    if (!QFileInfo::exists(filePath)) { err() << "Error: File not found: " << filePath << Qt::endl; return 1; }
    // Pure file read — no mesh load.
    const QString side = MotionGraphManager::sidecarPath(filePath);
    QFile f(side);
    QJsonArray graphs;
    if (f.exists() && !f.open(QIODevice::ReadOnly)) {
        err() << "Error: " << side << ": cannot read (" << f.errorString() << ")" << Qt::endl;
        return 1;
    }
    if (f.isOpen()) {
        QJsonParseError pe;
        const QJsonDocument jd = QJsonDocument::fromJson(f.readAll(), &pe);
        if (pe.error != QJsonParseError::NoError || !jd.isObject()) {
            err() << "Error: " << side << ": not valid JSON (" << pe.errorString() << ")" << Qt::endl;
            return 1;
        }
        const QJsonObject doc = jd.object();
        if (doc.value("schema").toString() != QLatin1String("qtmesh-anim-graphs-v1")) {
            err() << "Error: " << side << ": not a qtmesh-anim-graphs-v1 file" << Qt::endl;
            return 1;
        }
        if (!doc.value("graphs").isArray()) {
            err() << "Error: " << side << ": 'graphs' must be an array" << Qt::endl;
            return 1;
        }
        for (const QJsonValue& v : doc.value("graphs").toArray()) {
            AnimGraph::Graph g;
            QString e;
            if (!AnimGraph::fromJson(v.toObject().value("graph").toObject(), &g, &e)) {
                err() << "Error: " << side << ": " << e << Qt::endl;
                return 1;
            }
            const QJsonValue ent = v.toObject().value("entity");
            if (!ent.isString() || ent.toString().trimmed().isEmpty()) {
                err() << "Error: " << side << ": a graph record has no entity name" << Qt::endl;
                return 1;
            }
            graphs.append(QJsonObject{{"entity", ent.toString()}, {"graph", AnimGraph::toJson(g)}});
        }
    }
    if (json) {
        cliWrite(QString::fromUtf8(QJsonDocument(QJsonObject{{"file", filePath}, {"sidecar", side}, {"graphs", graphs},
                                                             {"exportable", false}})
                                       .toJson(QJsonDocument::Indented)));
        return 0;
    }
    if (graphs.isEmpty()) {
        cliWrite(QStringLiteral("No motion graph (%1 not found or empty)\n").arg(QFileInfo(side).fileName()));
        return 0;
    }
    for (const QJsonValue& v : graphs) {
        AnimGraph::Graph g;
        AnimGraph::fromJson(v.toObject().value("graph").toObject(), &g);
        cliWrite(QStringLiteral("Entity %1 — entry '%2'\n").arg(v.toObject().value("entity").toString(), g.entry));
        for (const auto& s : g.states)
            cliWrite(QStringLiteral("  state  %1  clip=%2%3%4\n").arg(s.name, s.clip, s.loop ? QString() : QStringLiteral(" once"),
                                                                       s.speed != 1.0 ? QStringLiteral(" speed=%1").arg(s.speed) : QString()));
        for (const auto& t : g.transitions) {
            QStringList c;
            for (const auto& x : t.conditions)
                c << (x.op == AnimGraph::Op::IsTrue || x.op == AnimGraph::Op::IsFalse
                          ? QStringLiteral("%1 is %2").arg(x.param, AnimGraph::opId(x.op))
                          : QStringLiteral("%1 %2 %3").arg(x.param, AnimGraph::opId(x.op)).arg(x.value));
            if (t.exitTime >= 0) c << QStringLiteral("exit %1").arg(t.exitTime);
            cliWrite(QStringLiteral("  trans  %1  %2  [%3]  %4s %5%6\n")
                         .arg(t.id, AnimGraph::displayName(t), c.isEmpty() ? QStringLiteral("always") : c.join(", "))
                         .arg(t.duration).arg(AnimGraph::curveId(t.curve),
                              t.mask.isEmpty() ? QString() : QStringLiteral("  mask=%1 bones").arg(t.mask.size())));
        }
        for (const auto& p : g.params)
            cliWrite(QStringLiteral("  param  %1 (%2) = %3\n").arg(p.name, AnimGraph::paramTypeId(p.type)).arg(p.value));
    }
    cliWrite(QStringLiteral("Preview/authoring only: export writes the clips, not the graph.\n"));
    return 0;
}

int CLIPipeline::cmdAnim(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i)
        if (QString(argv[i]) == QLatin1String("--retarget")) return cmdAnimRetarget(argc, argv);
    for (int i = 1; i < argc; ++i) {
        const QString a(argv[i]);
        if (a == QLatin1String("--generator") || a == QLatin1String("--list-generators"))
            return cmdAnimGenerators(argc, argv);
        if (a == QLatin1String("--graph-info")) return cmdAnimGraphInfo(argc, argv);
        if (a == QLatin1String("--constraint") || a == QLatin1String("--list-constraints")
            || a == QLatin1String("--bake-constraints"))
            return cmdAnimConstraints(argc, argv);
    }

    // Parse: anim <file> --list [--json]
    //    or: anim <file> --analyze [--json]
    //    or: anim <file> --rename <old> <new> [-o <output>]
    //    or: anim <file> --merge <f1> [f2...] [-o <output>]
    //    or: anim <file> --resample N [-o <output>] [--animation <name>]
    //    or: anim <file> --decimate-step S [-o <output>] [--animation <name>]
    QString filePath, oldName, newName, outputPath, animationFilter;
    bool listMode = false;
    bool infoMode = false;   // #519: `anim <file>.abc --info` — vertex-cache metadata
    bool analyzeMode = false;
    bool renameMode = false;
    bool mergeMode = false;
    bool resampleMode = false;
    bool decimateMode = false;
    bool simplifyMode = false;
    bool bakeFpsMode  = false;
    bool trimMode = false;            // --trim: cut the clip to [start,end]
    bool inbetweenMode = false;       // #409: AI in-betweening
    bool inbetweenNoModel = false;    // --no-model → force spline fallback
    bool dumpCanonicalMode = false;   // #839: rig→canonical clip extraction
    QString dumpCanonicalPath;        // --dump-canonical <out.json>
    bool dumpCanonicalV2 = false;     // #838 --v2: 52-joint (fingers as joints)
    // #1073: extract onto a CANONICAL CREATURE skeleton (quadruped /
    // winged biped) instead of the 22-joint humanoid one.
    bool dumpCreatureMode = false;
    QString dumpCreaturePath;
    // #1073: retarget a canonical creature clip onto this rig.
    QString applyCreaturePath;   // --apply-creature <clips.json>
    QString applyCreatureClip;   // --creature-clip <name> (else the first)
    bool applyCanonicalMode = false;  // #837 parity harness: apply canonical json
    QString applyCanonicalPath;       // --apply-canonical <in.json>
    bool facingMode = false;          // #837 harness: report world-space facing
    bool generateMode = false;        // #411: text-to-motion (template-clip MVP)
    QString generatePrompt;           // --generate "<prompt>"
    float generateDuration = 0.0f;    // --duration N (seconds; 0 = clip's native length)
    bool generateDurationSet = false; // --duration given (QtMesh T2M validates it instead of defaulting)
    bool generateDurationValid = true;
    bool generateUseModel = false;    // --model → experimental trained t2m model (template fallback)
    // NVIDIA Kimodo backend (--backend kimodo) and --apply-motion <interchange.npz>: see src/AIMotion/AIMotionCLI.h.
    QString generateBackend;          // --backend template|model|kimodo
    AIMotion::CliRequest kimodoReq;
    int generateVariant = -1;         // --variant N → force a specific template clip index (curation)
    float armSpaceDeg = 0.0f;         // #854: Mixamo-style arm-space swing (degrees)
    bool armSpaceSet = false;         // --arm-space given (standalone post-adjust)
    float armSpreadDeg = 0.0f;        // --arm-spread: swing about the VERTICAL axis (forward-pointing arms move apart)
    bool armSpreadSet = false;
    bool generateFootPin = true;      // #856: pin feet after --generate (default ON)
    bool footPinSet = false;          // --foot-pin given (standalone post-process)
    bool generateDescent = true;      // #838: lower body on crouch/pickup (default ON)
    int  generateSmoothFps = 12;      // #837: sparse-bake low-pass (0 = off)
    bool jsonOutput = false;
    int resampleCount = 0;
    int decimateStep = 0;
    int bakeFps      = 0;
    int inbetweenGapFrames = 0;       // --gap-frames N
    float inbetweenStart = -1.0f;     // --start-time S (default: clip start)
    float inbetweenEnd   = -1.0f;     // --end-time S   (default: clip end)
    // Default tolerances mirror the AnimationMerger "Balanced" preset
    // (1mm translation, 0.5° rotation) — visually indistinguishable on
    // meter-scale character clips. Override via --tolerance / --rotation-tolerance-deg
    // or --preset {conservative|balanced|aggressive}.
    AnimationMerger::SimplifyTolerances simplifyDefaults; // Balanced
    float simplifyTranslationTol = simplifyDefaults.translation;
    float simplifyRotationDegTol = simplifyDefaults.rotationDeg;
    float simplifyScaleTol       = simplifyDefaults.scale;
    QStringList mergeFiles;

    // Collect positional args (excluding flags)
    QStringList positional;
    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "anim" || arg == "--cli") continue;
        if (arg == "--list") { listMode = true; continue; }
        if (arg == "--info") { infoMode = true; continue; }
        if (arg == "--analyze") { analyzeMode = true; continue; }
        if (arg == "--json") { jsonOutput = true; continue; }
        if (arg == "--rename" && i + 2 < argc) {
            renameMode = true;
            oldName = QString(argv[++i]);
            newName = QString(argv[++i]);
            continue;
        }
        if (arg == "--merge") {
            mergeMode = true;
            // Collect files until next --flag or end
            while (i + 1 < argc && QString(argv[i + 1]).left(2) != "--"
                   && QString(argv[i + 1]) != "-o") {
                mergeFiles.append(QString(argv[++i]));
            }
            continue;
        }
        if (arg == "--resample" && i + 1 < argc) {
            resampleMode = true;
            resampleCount = QString(argv[++i]).toInt();
            continue;
        }
        if (arg == "--decimate-step" && i + 1 < argc) {
            decimateMode = true;
            decimateStep = QString(argv[++i]).toInt();
            continue;
        }
        if (arg == "--bake-fps" && i + 1 < argc) {
            bakeFpsMode = true;
            bakeFps = QString(argv[++i]).toInt();
            continue;
        }
        // Trim: keep only [--start-time, --end-time] of the animation (cut
        // the lead-in/tail; exact boundary poses baked; re-timed to start 0).
        if (arg == "--trim") { trimMode = true; continue; }
        if (arg == "--in-between") { inbetweenMode = true; continue; }
        if (arg == "--gap-frames" && i + 1 < argc) {
            inbetweenGapFrames = QString(argv[++i]).toInt();
            continue;
        }
        if (arg == "--start-time" && i + 1 < argc) {
            inbetweenStart = QString(argv[++i]).toFloat();
            continue;
        }
        if (arg == "--end-time" && i + 1 < argc) {
            inbetweenEnd = QString(argv[++i]).toFloat();
            continue;
        }
        if (arg == "--no-model") { inbetweenNoModel = true; continue; }
        if (arg == "--apply-creature" && i + 1 < argc) {
            applyCreaturePath = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg == "--creature-clip" && i + 1 < argc) {
            applyCreatureClip = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg == "--dump-creature" && i + 1 < argc) {
            dumpCreatureMode = true;
            dumpCreaturePath = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg == "--dump-canonical" && i + 1 < argc) {
            dumpCanonicalMode = true;
            dumpCanonicalPath = QString(argv[++i]);
            continue;
        }
        // #838 V2: emit the 52-joint canonical skeleton (fingers folded in as
        // joints 22..51) → schema qtmesh-motion-library-v4. Without it the dump
        // is the V1 22-joint body-only clip (+ separate `fingers` field).
        if (arg == "--v2") { dumpCanonicalV2 = true; continue; }
        // #837 retarget parity harness (dev/test): apply an arbitrary
        // canonical clip JSON (as written by --dump-canonical) through the
        // SAME bind-referenced retarget the model path uses — no model, no
        // conditioning. Lets a self-retarget round-trip (dump a rig's own
        // clip → apply-canonical back onto it → re-dump → compare) measure
        // per-bone retarget parity in isolation.
        if (arg == "--apply-canonical" && i + 1 < argc) {
            applyCanonicalMode = true;
            applyCanonicalPath = QString(argv[++i]);
            continue;
        }
        // #837 harness: report the WORLD-space facing of an animation — the
        // ground-truth the canonical dump can't give (it re-derives its own
        // frame, cancelling the offset). Plays `--animation <name>` and prints
        // the hip bone's mean world forward/left/up + horizontal travel dir.
        if (arg == "--facing") { facingMode = true; continue; }
        // #837: turn an existing animation 180° to face the other way (e.g.
        // toward the camera). Standalone: needs --animation, writes to -o.
        // Kimodo / backend options: a missing value or a bad integer is a usage error, never "take the next
        // flag as the value" (`--seed --no-root-motion` used to seed 0 and leave root motion on).
        if (arg == "--backend" || arg == "--apply-motion" || arg == "--segment" || arg == "--variations"
            || arg == "--seed" || arg == "--diffusion-steps" || arg == "--constraints" || arg == "--text-encoder-url"
            || arg == "--text-encoder-quant" || arg == "--name" || arg == "--runtime" || arg == "--loop-mode" || arg == "--hands") {
            const QString v = i + 1 < argc ? QString::fromLocal8Bit(argv[i + 1]) : QString();
            if (v.isEmpty() || (v.startsWith(QLatin1Char('-')) && arg != "--segment")) {
                err() << "Error: " << arg << " needs a value." << Qt::endl;
                return 2;
            }
            ++i;
            bool ok = true;
            if (arg == "--backend") generateBackend = v.toLower();
            else if (arg == "--apply-motion") kimodoReq.applyMotion << v;
            else if (arg == "--segment") kimodoReq.segments << v;
            else if (arg == "--variations") kimodoReq.variations = v.toInt(&ok);
            else if (arg == "--seed") { kimodoReq.hasSeed = true; kimodoReq.seed = v.toInt(&ok); }
            else if (arg == "--diffusion-steps") kimodoReq.diffusionSteps = v.toInt(&ok);
            else if (arg == "--constraints") kimodoReq.constraintsPath = v;
            else if (arg == "--text-encoder-url") kimodoReq.textEncoderUrl = v;
            else if (arg == "--text-encoder-quant") kimodoReq.textEncoderQuant = v.toLower();
            else if (arg == "--runtime") kimodoReq.runtime = v.toLower();
            else if (arg == "--loop-mode") kimodoReq.loopMode = v.toLower();
            else if (arg == "--hands") kimodoReq.hands = v.toLower();
            else kimodoReq.name = v;
            if (!ok) {
                err() << "Error: " << arg << " needs an integer, got '" << v << "'." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--no-root-motion") { kimodoReq.rootMotion = false; continue; }
        // Kimodo: make each variation a seamless loop (KimodoLoop.h); --loop-mode auto|cut|regenerate.
        if (arg == "--loop") { kimodoReq.loop = true; continue; }
        if (arg == "--no-postprocess") { kimodoReq.postprocess = false; continue; }
        // Native Kimodo: fetch its ~9 GB of models (an explicit request; generation never downloads on its own).
        if (arg == "--download") { kimodoReq.download = true; continue; }
        if (arg == "--generate" && i + 1 < argc) {
            generateMode = true;
            generatePrompt = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        // --model (no arg, anim subcommand): opt into the EXPERIMENTAL trained
        // text-to-motion model for --generate; falls back to the template library
        // automatically if the model is unavailable. Recorded regardless of
        // position: it used to require generateMode to be ALREADY true, so
        // `--model --generate "..."` silently ran the template path — a
        // flag-order trap with no diagnostic. Validated after the loop.
        if (arg == "--model") { generateUseModel = true; continue; }
        // --variant N: curation harness — render a SPECIFIC template clip index
        // (from `qtmesh anim <file> --list-variants`) instead of the random pick.
        if (arg == "--variant" && i + 1 < argc) {
            bool ok = false;
            const int variant = QString(argv[++i]).toInt(&ok);
            if (!ok || variant < 0) {
                err() << "Error: --variant requires a non-negative integer." << Qt::endl;
                return 2;
            }
            generateVariant = variant;
            continue;
        }
        if (arg == "--duration" && i + 1 < argc) {
            generateDuration = QString(argv[++i]).toFloat(&generateDurationValid);
            generateDurationSet = true;
            continue;
        }
        if (arg == "--arm-spread" && i + 1 < argc) {
            armSpreadDeg = QString(argv[++i]).toFloat();
            armSpreadSet = true;
            continue;
        }
        if (arg == "--arm-space" && i + 1 < argc) {
            armSpaceDeg = QString(argv[++i]).toFloat();
            armSpaceSet = true;
            continue;
        }
        // #856 foot-contact cleanup: ON by default during --generate
        // (--no-foot-pin opts out); --foot-pin alone post-processes an
        // EXISTING animation (standalone, needs --animation).
        if (arg == "--no-foot-pin") { generateFootPin = false; continue; }
        if (arg == "--foot-pin") { footPinSet = true; continue; }
        // #838 vertical descent: lower the body on crouch/pickup/sit/crawl/
        // death clips (default ON); --no-descent keeps the root flat.
        if (arg == "--no-descent") { generateDescent = false; continue; }
        // #837 smooth-bake post-pass on --generate: bake sparse then back to
        // the clip rate (temporal low-pass, kills retarget trembling).
        if (arg == "--no-smooth-bake") { generateSmoothFps = 0; continue; }
        if (arg == "--smooth-fps" && i + 1 < argc) {
            generateSmoothFps = QString(argv[++i]).toInt();
            continue;
        }
        if (arg == "--simplify") { simplifyMode = true; continue; }
        if (arg == "--analyze")  { analyzeMode  = true; continue; }
        if (arg == "--preset" && i + 1 < argc) {
            QString preset = QString(argv[++i]).toLower();
            bool presetOk = true;
            const auto presetTol = AnimationMerger::tolerancesForPreset(
                preset.toStdString(), &presetOk);
            if (!presetOk) {
                err() << "Error: Unknown preset '" << preset
                      << "'. Use conservative, balanced, or aggressive." << Qt::endl;
                return 2;
            }
            simplifyTranslationTol = presetTol.translation;
            simplifyRotationDegTol = presetTol.rotationDeg;
            simplifyScaleTol       = presetTol.scale;
            continue;
        }
        if (arg == "--tolerance" && i + 1 < argc) {
            simplifyTranslationTol = QString(argv[++i]).toFloat();
            simplifyScaleTol = simplifyTranslationTol;
            continue;
        }
        if (arg == "--rotation-tolerance-deg" && i + 1 < argc) {
            simplifyRotationDegTol = QString(argv[++i]).toFloat();
            continue;
        }
        if (arg == "--animation" && i + 1 < argc) {
            animationFilter = QString(argv[++i]);
            continue;
        }
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputPath = QString(argv[++i]);
            continue;
        }
        if (!arg.startsWith("-"))
            positional << arg;
    }

    // --model is meaningful only with --generate. Validate here, straight after
    // parsing, so it is rejected on EVERY path — including the Alembic
    // `<clip>.abc --info` early return below (review on the flag-order PR).
    if (generateUseModel && !generateMode) {
        err() << "Error: --model applies only to --generate (it selects the trained "
                 "text-to-motion model)." << Qt::endl;
        return 2;
    }


    if (positional.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        return 2;
    }

    filePath = positional[0];

    // #519: `anim <file>.abc --info [--json]` — vertex-cache metadata (frames,
    // verts, fps, duration, storage) read from the Alembic header without
    // decoding all frames. Only meaningful for .abc; other formats fall through
    // to the normal anim modes.
    if (infoMode && QFileInfo(filePath).suffix().compare("abc", Qt::CaseInsensitive) == 0) {
        SentryReporter::addBreadcrumb("cli.anim",
            QString("Anim info .abc %1").arg(QFileInfo(filePath).fileName()));
        if (!AlembicImporter::available()) {
            err() << "Error: Alembic support not compiled in (rebuild with "
                     "-DENABLE_ALEMBIC=ON)." << Qt::endl;
            return 1;
        }
        const AlembicImporter::InfoResult info = AlembicImporter::readInfo(filePath);
        if (!info.ok) {
            err() << "Error: " << info.error << Qt::endl;
            return 1;
        }
        if (jsonOutput) {
            QJsonObject o;
            o["file"]        = QFileInfo(filePath).fileName();
            o["mesh"]        = info.meshName;
            o["frames"]      = info.frameCount;
            o["vertices"]    = info.vertexCount;
            o["triangles"]   = info.faceCount;
            o["fps"]         = info.fps;
            o["durationSec"] = info.durationSec;
            o["storage"]     = info.storage;
            cliWrite(QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)) + "\n");
        } else {
            cliWrite(QString("Alembic vertex cache: %1\n").arg(QFileInfo(filePath).fileName()));
            cliWrite(QString("  mesh:      %1\n").arg(info.meshName));
            cliWrite(QString("  frames:    %1\n").arg(info.frameCount));
            cliWrite(QString("  vertices:  %1\n").arg(info.vertexCount));
            cliWrite(QString("  triangles: %1\n").arg(info.faceCount));
            cliWrite(QString("  fps:       %1\n").arg(info.fps));
            cliWrite(QString("  duration:  %1s\n").arg(info.durationSec, 0, 'f', 3));
            cliWrite(QString("  storage:   %1\n").arg(info.storage));
        }
        return 0;
    }

    // #411: text-to-motion (template-clip MVP). Self-contained — load → match a
    // motion-library clip → retarget → export. Handled before the other modes.
    if (generateUseModel && !generateBackend.isEmpty() && generateBackend != QLatin1String("model")) {
        err() << "Error: --model selects the model backend; it conflicts with --backend " << generateBackend << "." << Qt::endl;
        return 2;
    }
    // Before the Kimodo branch: that one also takes --apply-motion, which QtMesh T2M refuses.
    if (generateBackend == QLatin1String("qtmesh_t2m") || generateBackend == QLatin1String("qtmesh-t2m")) {
        if (!generateMode) {
            err() << "Error: --backend qtmesh_t2m needs --generate \"<prompt>\"." << Qt::endl;
            return 2;
        }
        kimodoReq.armSpaceDeg = armSpaceDeg;
        kimodoReq.rigPath = filePath;
        kimodoReq.outputPath = outputPath;
        kimodoReq.prompt = generatePrompt;
        // An explicit --duration goes through as given (so -1 or "abc" is rejected), only an absent one defaults.
        kimodoReq.duration = !generateDurationSet ? 2.0 : (generateDurationValid ? double(generateDuration) : -1.0);
        kimodoReq.smoothFps = generateSmoothFps;
        kimodoReq.footPin = generateFootPin;
        kimodoReq.json = jsonOutput;
        return AIMotion::runT2MCli(kimodoReq);
    }
    if (generateBackend == QLatin1String("kimodo") || !kimodoReq.applyMotion.isEmpty()) {
        kimodoReq.armSpaceDeg = armSpaceDeg;
        if (!kimodoReq.applyMotion.isEmpty() && generateMode) {
            err() << "Error: --apply-motion and --generate are exclusive." << Qt::endl;
            return 2;
        }
        kimodoReq.rigPath = filePath;
        kimodoReq.outputPath = outputPath;
        kimodoReq.prompt = generatePrompt;
        // An explicit --duration goes through as given (0, -1 or "abc" is rejected), only an absent one defaults.
        kimodoReq.duration = 5.0;
        if (generateDurationSet) kimodoReq.duration = generateDurationValid ? double(generateDuration) : -1.0;
        kimodoReq.footPin = generateFootPin;
        kimodoReq.json = jsonOutput;
        return AIMotion::runCli(kimodoReq);
    }
    if (!generateBackend.isEmpty() && generateBackend != QLatin1String("template") && generateBackend != QLatin1String("model")) {
        err() << "Error: --backend must be template, model, kimodo or qtmesh_t2m." << Qt::endl;
        return 2;
    }
    if (const QString flag = generateMode ? AIMotion::kimodoOnlyOption(kimodoReq) : QString(); !flag.isEmpty()) {
        err() << "Error: " << flag << " is a Kimodo option: add --backend kimodo." << Qt::endl;
        return 2;
    }
    if (generateBackend == QLatin1String("model")) generateUseModel = true;
    if (generateMode) {
        if (generatePrompt.trimmed().isEmpty()) {
            err() << "Error: --generate requires a prompt, e.g. --generate \"walking\"." << Qt::endl;
            return 2;
        }
        return cmdAnimGenerate(filePath, generatePrompt, generateDuration,
                               outputPath.isEmpty() ? filePath : outputPath, jsonOutput,
                               generateUseModel, armSpaceDeg, generateFootPin,
                               generateSmoothFps, generateVariant, generateDescent);
    }

    // #837 parity harness: apply a canonical clip JSON through the pure
    // bind-referenced retarget (no model, no conditioning, no smooth/pin/
    // arm-space) and export. Used only for retarget self-parity testing.
    if (applyCanonicalMode) {
        if (!initOgreHeadless()) return 1;
        QFile jf(applyCanonicalPath);
        if (!jf.open(QIODevice::ReadOnly)) {
            err() << "Error: cannot open " << applyCanonicalPath << Qt::endl;
            return 1;
        }
        const QJsonObject root =
            QJsonDocument::fromJson(jf.readAll()).object();
        const QJsonArray clips = root.value("clips").toArray();
        if (clips.isEmpty()) { err() << "Error: no clips in json" << Qt::endl; return 1; }
        const QJsonObject clip = clips.first().toObject();
        std::vector<std::vector<std::array<float, 4>>> q;
        for (const QJsonValue& fv : clip.value("quats").toArray()) {
            const QJsonArray fa = fv.toArray();
            std::vector<std::array<float, 4>> frame;
            for (const QJsonValue& jv : fa) {
                const QJsonArray a = jv.toArray();
                frame.push_back({float(a[0].toDouble()), float(a[1].toDouble()),
                                 float(a[2].toDouble()), float(a[3].toDouble())});
            }
            q.push_back(std::move(frame));
        }
        std::vector<std::array<float, 4>> rw;
        for (const QJsonValue& v : clip.value("restWorld").toArray()) {
            const QJsonArray a = v.toArray();
            rw.push_back({float(a[0].toDouble()), float(a[1].toDouble()),
                          float(a[2].toDouble()), float(a[3].toDouble())});
        }
        std::vector<std::array<float, 3>> rd;
        for (const QJsonValue& v : clip.value("restDir").toArray()) {
            const QJsonArray a = v.toArray();
            rd.push_back({float(a[0].toDouble()), float(a[1].toDouble()),
                          float(a[2].toDouble())});
        }
        // #954: carry the bind-anchored roll baseline through the parity
        // harness so a self-retarget exercises the same twist path as the
        // library retarget (review: the dump writes refRoll, the reader
        // must consume it).
        std::vector<float> rr;
        for (const QJsonValue& v : clip.value("refRoll").toArray())
            rr.push_back(float(v.toDouble()));
        if (rr.size() < 22) rr.clear();
        const int cfps = root.value("fps").toInt(30);
        MeshImporterExporter::importer({QFileInfo(filePath).absoluteFilePath()});
        Ogre::Entity* ent = nullptr;
        for (auto* e : Manager::getSingleton()->getEntities())
            if (e && e->getMovableType() == "Entity" && e->hasSkeleton()) { ent = e; break; }
        if (!ent) { err() << "Error: no skinned mesh" << Qt::endl; return 1; }
        Ogre::SkeletonPtr skel = ent->getMesh()->getSkeleton();
        const auto res = AnimationMerger::applyMotionClip(
            skel.get(), "generated_parity", q, cfps,
            /*worldFrame=*/true, rw, /*refineWithModel=*/false,
            /*refineStride=*/8, /*yaw180=*/false, rd,
            /*modelClip=*/false, /*clipRootY=*/{},
            /*verticalDescent=*/false, /*cmuLibraryHandedness=*/true, rr);
        if (!res.ok) { err() << "Error: " << res.error << Qt::endl; return 1; }
        // GROUND-TRUTH self-parity: when the applied json names a source
        // animation that exists on THIS entity (self-retarget), play BOTH the
        // original and generated_parity frame-by-frame on the same skeleton and
        // compare RAW world orientations per bone — no canonicalization, no
        // reference-frame selection, no export. This is the only metric immune
        // to the extraction's per-clip reference/leveling choices (which
        // contaminate dump-based comparisons by 20°+).
        {
            const QString srcAnim = clip.value("animation").toString();
            if (!srcAnim.isEmpty()
                && skel->hasAnimation(srcAnim.toStdString())) {
                Ogre::Animation* aSrc =
                    skel->getAnimation(srcAnim.toStdString());
                Ogre::Animation* aOut =
                    skel->getAnimation("generated_parity");
                const float len = std::min(aSrc->getLength(),
                                           aOut->getLength());
                const int nB = static_cast<int>(skel->getNumBones());
                std::vector<double> sumErr(static_cast<size_t>(nB), 0.0);
                int nSamples = 0;
                // ceil + clamp so the terminal keyframe is always sampled
                // (len is rarely a multiple of the 0.1s stride).
                const int nSteps = std::max(
                    1, static_cast<int>(std::ceil(len / 0.1f)) + 1);
                for (int s = 0; s < nSteps; ++s) {
                    const float t =
                        std::min(len, 0.1f * static_cast<float>(s));
                    std::vector<Ogre::Quaternion> ws(
                        static_cast<size_t>(nB));
                    skel->reset(true);
                    aSrc->apply(skel.get(), t);
                    skel->_updateTransforms();
                    for (int i = 0; i < nB; ++i)
                        ws[static_cast<size_t>(i)] =
                            skel->getBone(static_cast<unsigned short>(i))
                                ->_getDerivedOrientation();
                    skel->reset(true);
                    aOut->apply(skel.get(), t);
                    skel->_updateTransforms();
                    for (int i = 0; i < nB; ++i) {
                        const Ogre::Quaternion d =
                            ws[static_cast<size_t>(i)].Inverse()
                            * skel->getBone(static_cast<unsigned short>(i))
                                  ->_getDerivedOrientation();
                        sumErr[static_cast<size_t>(i)] += 2.0 * std::acos(
                            std::min(1.0, std::abs(double(d.w))));
                    }
                    ++nSamples;
                }
                skel->reset(true);
                cliWrite(QString("GROUND-TRUTH self-parity vs '%1' (%2 samples)\n")
                             .arg(srcAnim).arg(nSamples));
                for (int i = 0; i < nB; ++i) {
                    const double deg = sumErr[static_cast<size_t>(i)]
                                       / std::max(1, nSamples) * 180.0 / M_PI;
                    if (deg > 3.0)
                        cliWrite(QString("  %1: %2 deg\n")
                            .arg(QString::fromStdString(
                                skel->getBone(static_cast<unsigned short>(i))
                                    ->getName()))
                            .arg(deg, 0, 'f', 1));
                }
            }
        }
        // IN-PROCESS parity dump: with --dump-canonical alongside
        // --apply-canonical, re-extract the freshly-applied clip WITHOUT the
        // glTF export→import round-trip. The file round-trip alone measures
        // ~25° mean loss on the arm chain (control: re-dumping an UNRETARGETED
        // original through export/import shows the same loss), which swamps the
        // retarget's own ~0.2° — this flag isolates the retarget.
        if (dumpCanonicalMode && !dumpCanonicalPath.isEmpty()) {
            const auto rclips = AnimationMerger::extractCanonicalClips(
                ent, 30, QStringLiteral("generated_parity"), dumpCanonicalV2);
            if (rclips.empty()) {
                err() << "Error: in-process re-extraction produced no clip."
                      << Qt::endl;
                return 1;
            }
            const auto& c0 = rclips.front();
            QJsonObject r2;
            r2["schema"] = dumpCanonicalV2 ? "qtmesh-canonical-clips-v2"
                                           : "qtmesh-canonical-clips-v1";
            r2["frame"] = "world"; r2["fps"] = 30;
            QJsonObject co; co["animation"] = c0.animation;
            co["frames"] = c0.frames;
            auto quatArr = [](const std::vector<std::array<float,4>>& pose) {
                QJsonArray row;
                for (const auto& qq : pose) {
                    QJsonArray a;
                    for (float v : qq) a.append(double(v));
                    row.append(a);
                }
                return row;
            };
            QJsonArray fr;
            for (const auto& pose : c0.quats) fr.append(quatArr(pose));
            co["quats"] = fr;
            co["restWorld"] = quatArr(c0.restWorld);
            QJsonArray dirs;
            for (const auto& v : c0.restDir) {
                QJsonArray a;
                for (float x : v) a.append(double(x));
                dirs.append(a);
            }
            co["restDir"] = dirs;
            QJsonArray ca; ca.append(co); r2["clips"] = ca;
            QFile of(dumpCanonicalPath);
            if (!of.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                err() << "Error: cannot write parity dump to "
                      << dumpCanonicalPath << Qt::endl;
                return 1;
            }
            of.write(QJsonDocument(r2).toJson(QJsonDocument::Compact));
            cliWrite(QString("in-process parity dump → %1\n")
                         .arg(dumpCanonicalPath));
            return 0;
        }
        const QString out = outputPath.isEmpty()
            ? QStringLiteral("/tmp/parity_out.glb") : outputPath;
        auto* node = ent->getParentSceneNode();
        if (MeshImporterExporter::exporter(node, QFileInfo(out).absoluteFilePath(),
                                           formatForExtension(out)) != 0) {
            err() << "Error: export failed." << Qt::endl; return 1;
        }
        cliWrite(QString("applied canonical → %1 (%2 frames)\n")
                     .arg(QFileInfo(out).fileName()).arg(res.frames));
        return 0;
    }

    // #837 harness: WORLD-space facing readout. Loads the rig, plays
    // `--animation <name>` (or the first anim), and reports the hip bone's
    // mean world forward/left/up over the clip — the ground truth the
    // canonical dump can't provide. Forward is derived as the bone's world
    // orientation applied to the skeleton's own forward convention, inferred
    // from the bind pose (hip→head = up, rhip→lhip = left, fwd = left×up).
    if (facingMode) {
        SentryReporter::addBreadcrumb(QStringLiteral("ai.tool_call"),
                                      QStringLiteral("facing"));
        if (!initOgreHeadless()) return 1;
        MeshImporterExporter::importer({QFileInfo(filePath).absoluteFilePath()});
        Ogre::Entity* ent = nullptr;
        for (auto* e : Manager::getSingleton()->getEntities())
            if (e && e->getMovableType() == "Entity" && e->hasSkeleton()) { ent = e; break; }
        if (!ent) { err() << "Error: no skinned mesh" << Qt::endl; return 1; }
        Ogre::SkeletonInstance* skel = ent->getSkeleton();
        QString an = animationFilter;
        if (an.isEmpty() && skel->getNumAnimations() > 0)
            an = QString::fromStdString(skel->getAnimation(0)->getName());
        if (!skel->hasAnimation(an.toStdString())) {
            err() << "Error: animation '" << an << "' not found." << Qt::endl;
            return 1;
        }
        // hip bone = canonical root (role 0)
        auto boneForRole = [&](int role) -> Ogre::Bone* {
            for (unsigned short i = 0; i < skel->getNumBones(); ++i) {
                const int c = MotionInbetween::canonicalIndexForBone(
                    QString::fromStdString(skel->getBone(i)->getName()));
                if (c == role) return skel->getBone(i);
            }
            return nullptr;
        };
        Ogre::Bone* hip = boneForRole(0);
        if (!hip) { err() << "Error: no hip bone" << Qt::endl; return 1; }
        // Establish the skeleton's own forward at BIND (before animating):
        // up = hip→head, left = rhip→lhip, forward = left × up (right-handed).
        skel->reset(true); skel->_updateTransforms();
        auto pos = [&](int role) -> Ogre::Vector3 {
            Ogre::Bone* b = boneForRole(role);
            return b ? b->_getDerivedPosition() : Ogre::Vector3::ZERO;
        };
        Ogre::Vector3 up = (pos(5) - pos(0));           // head - hip
        if (up.squaredLength() < 1e-9f) up = Ogre::Vector3::UNIT_Y;
        up.normalise();
        Ogre::Vector3 left = pos(19) - pos(15);          // lhip - rhip
        left = left - up * left.dotProduct(up);
        if (left.squaredLength() < 1e-9f) left = Ogre::Vector3::UNIT_X;
        left.normalise();
        const Ogre::Vector3 fwdBind = left.crossProduct(up).normalisedCopy();
        const Ogre::Quaternion hipBindInv = hip->_getDerivedOrientation().Inverse();
        // Play the clip; average the hip's world forward.
        Ogre::Animation* anim = skel->getAnimation(an.toStdString());
        const int N = 30;
        Ogre::Vector3 fwdSum = Ogre::Vector3::ZERO;
        for (int f = 0; f < N; ++f) {
            skel->reset(true);
            anim->apply(skel, anim->getLength() * float(f) / float(N - 1));
            skel->_updateTransforms();
            // world forward = (hipWorld · hipBind⁻¹) applied to the bind forward
            const Ogre::Quaternion delta =
                hip->_getDerivedOrientation() * hipBindInv;
            fwdSum += delta * fwdBind;
        }
        Ogre::Vector3 fwd = fwdSum / float(N);
        const float mag = fwd.length();
        if (mag > 1e-6f) fwd /= mag;
        if (jsonOutput) {
            QJsonObject o;
            o["animation"] = an;
            o["worldForwardX"] = fwd.x; o["worldForwardY"] = fwd.y;
            o["worldForwardZ"] = fwd.z;
            cliWrite(QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)) + "\n");
        } else {
            cliWrite(QString("Animation '%1' hip world-forward: (%2, %3, %4)\n")
                         .arg(an).arg(fwd.x, 0, 'f', 2).arg(fwd.y, 0, 'f', 2)
                         .arg(fwd.z, 0, 'f', 2));
            cliWrite(QString("  → faces %1 (%2)\n")
                .arg(fwd.z >= 0 ? "+Z" : "-Z")
                .arg(fwd.z >= 0 ? "toward +Z (Mixamo/GLTF default forward)"
                                : "toward -Z (reversed vs default)"));
        }
        return 0;
    }

    // #854 standalone: post-adjust the arm space of an EXISTING animation
    // (no --generate). `qtmesh anim <file> --arm-space <deg> --animation <name> -o out`.
    if (armSpaceSet || armSpreadSet) {
        if (animationFilter.isEmpty()) {
            err() << "Error: --arm-space / --arm-spread (standalone) requires --animation <name>."
                  << Qt::endl;
            return 2;
        }
        if (!initOgreHeadless()) return 1;
        MeshImporterExporter::importer({QFileInfo(filePath).absoluteFilePath()});
        Ogre::Entity* entity = nullptr;
        for (auto* e : Manager::getSingleton()->getEntities())
            if (e && e->getMovableType() == "Entity" && e->hasSkeleton()) { entity = e; break; }
        if (!entity) {
            err() << "Error: " << filePath << " has no skinned mesh." << Qt::endl;
            return 1;
        }
        Ogre::SkeletonPtr skel = entity->getMesh()->getSkeleton();
        const std::string an = animationFilter.toStdString();
        if (!skel->hasAnimation(an)) {
            err() << "Error: animation '" << animationFilter << "' not found."
                  << Qt::endl;
            return 1;
        }
        if (armSpaceSet && !AnimationMerger::adjustArmSpace(skel.get(), an, armSpaceDeg)) {
            err() << "Error: arm-space adjustment failed (no arm roles on this rig)."
                  << Qt::endl;
            return 1;
        }
        if (armSpreadSet && !AnimationMerger::adjustArmSpace(skel.get(), an, armSpreadDeg,
                                                             AnimationMerger::ArmSwingAxis::Up)) {
            err() << "Error: arm-spread adjustment failed (no arm roles on this rig)." << Qt::endl;
            return 1;
        }
        SentryReporter::addBreadcrumb(QStringLiteral("ai.tool_call"),
            QStringLiteral("arm_space %1 deg").arg(armSpaceDeg));
        const QString out = outputPath.isEmpty() ? filePath : outputPath;
        auto* node = entity->getParentSceneNode();
        if (MeshImporterExporter::exporter(node, QFileInfo(out).absoluteFilePath(),
                                           formatForExtension(out)) != 0) {
            err() << "Error: export failed." << Qt::endl; return 1;
        }
        cliWrite(QString("Adjusted arms of '%1' (space %2 deg, spread %3 deg) → %4\n")
                     .arg(animationFilter).arg(armSpaceSet ? armSpaceDeg : 0.0f)
                     .arg(armSpreadSet ? armSpreadDeg : 0.0f)
                     .arg(QFileInfo(out).fileName()));
        return 0;
    }

    // #856 standalone: pin the feet of an EXISTING animation (no --generate).
    // `qtmesh anim <file> --foot-pin --animation <name> -o out`.
    if (footPinSet) {
        if (animationFilter.isEmpty()) {
            err() << "Error: --foot-pin (standalone) requires --animation <name>."
                  << Qt::endl;
            return 2;
        }
        if (!initOgreHeadless()) return 1;
        MeshImporterExporter::importer({QFileInfo(filePath).absoluteFilePath()});
        Ogre::Entity* entity = nullptr;
        for (auto* e : Manager::getSingleton()->getEntities())
            if (e && e->getMovableType() == "Entity" && e->hasSkeleton()) { entity = e; break; }
        if (!entity) {
            err() << "Error: " << filePath << " has no skinned mesh." << Qt::endl;
            return 1;
        }
        Ogre::SkeletonPtr skel = entity->getMesh()->getSkeleton();
        const auto fp = AnimationMerger::pinFeet(
            skel.get(), animationFilter.toStdString());
        if (!fp.ok) {
            err() << "Error: foot-pin failed: " << fp.error << Qt::endl;
            return 1;
        }
        SentryReporter::addBreadcrumb(QStringLiteral("ai.tool_call"),
            QStringLiteral("foot_pin %1 spans").arg(fp.spans));
        const QString out = outputPath.isEmpty() ? filePath : outputPath;
        auto* node = entity->getParentSceneNode();
        if (MeshImporterExporter::exporter(node, QFileInfo(out).absoluteFilePath(),
                                           formatForExtension(out)) != 0) {
            err() << "Error: export failed." << Qt::endl; return 1;
        }
        cliWrite(QString("Pinned feet of '%1' (%2 span(s), %3 keyframes) → %4\n")
                     .arg(animationFilter).arg(fp.spans)
                     .arg(fp.keyframesAdjusted)
                     .arg(QFileInfo(out).fileName()));
        return 0;
    }

    if (!listMode && !renameMode && !mergeMode && !resampleMode && !decimateMode
        && !simplifyMode && !analyzeMode && !bakeFpsMode && !inbetweenMode
        && !trimMode && !dumpCanonicalMode && !dumpCreatureMode
        && applyCreaturePath.isEmpty()) {
        err() << "Error: Specify --list, --rename, --merge, --resample, --decimate-step, --trim, --simplify, --bake-fps, --in-between, --generate, or --analyze." << Qt::endl;
        err() << "Usage: qtmesh anim <file> --list [--json]" << Qt::endl;
        err() << "       qtmesh anim <file> --analyze [--json]" << Qt::endl;
        err() << "       qtmesh anim <file> --rename <old> <new> [-o <output>]" << Qt::endl;
        err() << "       qtmesh anim <file> --merge <f1> [f2...] [-o <output>]" << Qt::endl;
        err() << "       qtmesh anim <file> --resample N [-o <output>] [--animation <name>]" << Qt::endl;
        err() << "       qtmesh anim <file> --decimate-step S [-o <output>] [--animation <name>]" << Qt::endl;
        err() << "       qtmesh anim <file> --bake-fps N [-o <output>] [--animation <name>]" << Qt::endl;
        err() << "       qtmesh anim <file> --simplify [--preset {conservative|balanced|aggressive}] [--tolerance T] [--rotation-tolerance-deg D] [-o <output>] [--animation <name>]" << Qt::endl;
        err() << "                          (--tolerance T sets translation+scale tolerance in world units)" << Qt::endl;
        err() << "       qtmesh anim <file> --analyze [--json] [--preset ...] [--tolerance T] [--rotation-tolerance-deg D]" << Qt::endl;
        err() << "       qtmesh anim <file> --in-between --gap-frames N [--start-time S] [--end-time S] [--no-model] [-o <output>] [--animation <name>]" << Qt::endl;
        err() << "       qtmesh anim <file> --dump-canonical <out.json> [--animation <name>]   (#839: 22-joint world-frame clip extraction)" << Qt::endl;
        err() << "       qtmesh anim <rig> --generate \"<prompt>\" [--duration S] [-o <output>]   (template library; --model = experimental model)" << Qt::endl;
        err() << "       qtmesh anim <rig> --generate \"<prompt>\" --backend kimodo [--segment \"TEXT@SEC\"]... [--variations N] [--seed N]" << Qt::endl;
        err() << "                          [--diffusion-steps N] [--no-root-motion] [--no-postprocess] [--runtime auto|native|python]" << Qt::endl;
        err() << "                          [--loop [--loop-mode auto|cut|regenerate]]  (seamless loop; --duration = preferred length)" << Qt::endl;
        err() << "                          [--hands auto|relaxed|open|fist|grip|point]  (finger shape; auto = from the prompt)" << Qt::endl;
        err() << "                          [--download] [--name CLIP] [--json] -o <output>   (NVIDIA Kimodo; --download fetches ~9 GB once)" << Qt::endl;
        err() << "       qtmesh anim <rig> --apply-motion motion_00.npz [...] -o <output>   (re-apply a saved Kimodo motion)" << Qt::endl;
        return 2;
    }

    if (inbetweenMode && inbetweenGapFrames < 1) {
        err() << "Error: --in-between requires --gap-frames N (N >= 1)." << Qt::endl;
        return 2;
    }

    if ((renameMode || mergeMode || resampleMode || decimateMode || simplifyMode
         || bakeFpsMode || inbetweenMode || trimMode) && outputPath.isEmpty()) {
        outputPath = filePath;  // overwrite in place
    }

    QFileInfo fi(filePath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << filePath << Qt::endl;
        return 1;
    }

    if (!initOgreHeadless()) return 1;

    QString animOp = listMode      ? "list"
                   : renameMode    ? "rename"
                   : resampleMode  ? "resample"
                   : decimateMode  ? "decimate"
                   : simplifyMode  ? "simplify"
                   : bakeFpsMode   ? "bake-fps"
                   : analyzeMode   ? "analyze"
                                   : "merge";
    SentryReporter::addBreadcrumb("cli.anim", QString("Anim %1 .%2%3")
        .arg(animOp, fi.suffix(), mergeMode ? QString(" files=%1").arg(mergeFiles.size()) : ""));

    // Support animation-only files: importer may populate animOnlySkeletons without creating entities.
    QList<Ogre::SkeletonPtr> animOnlySkeletons;
    MeshImporterExporter::importer({fi.absoluteFilePath()}, 0, &animOnlySkeletons);

    auto& entities = Manager::getSingleton()->getEntities();
    Ogre::Entity* entity = nullptr;
    Ogre::SkeletonPtr skel;

    if (!entities.isEmpty()) {
        entity = entities.first();
        if (entity->hasSkeleton())
            skel = entity->getMesh()->getSkeleton();
    }

    if (!skel && !animOnlySkeletons.isEmpty())
        skel = animOnlySkeletons.first();

    if (!skel) {
        // Distinguish "import failed" from "loaded but non-rigged" so
        // CLI users get an actionable message. The first branch fires
        // when no entity was created AND no anim-only skeleton was
        // returned by the importer.
        const bool importFailed = entities.isEmpty() && animOnlySkeletons.isEmpty();
        SentryReporter::captureMessage(QString("CLI anim: %1 (.%2)")
            .arg(importFailed ? "import failed" : "no skeleton")
            .arg(fi.suffix()), "error");
        if (importFailed) {
            err() << "Error: Failed to load file: " << filePath << Qt::endl;
        } else {
            err() << "Error: No skeleton found." << Qt::endl;
        }
        return 1;
    }

    const bool isAnimOnlyInput = (entity == nullptr);

    if (!applyCreaturePath.isEmpty()) {
        // #1073: play a canonical creature clip onto this rig and export.
        if (isAnimOnlyInput) {
            err() << "Error: --apply-creature needs a mesh with its rig."
                  << Qt::endl;
            return 1;
        }
        QFile jf(applyCreaturePath);
        if (!jf.open(QIODevice::ReadOnly)) {
            err() << "Error: cannot read " << applyCreaturePath << Qt::endl;
            return 1;
        }
        const QJsonObject jroot =
            QJsonDocument::fromJson(jf.readAll()).object();
        jf.close();
        if (jroot.value("schema").toString()
            != QLatin1String("qtmesh-creature-clips-v1")) {
            err() << "Error: not a creature clip file (schema mismatch)."
                  << Qt::endl;
            return 1;
        }
        const bool wingedSrc =
            jroot.value("bodyPlan").toString() == QLatin1String("wingedBiped");
        const CreatureSkeleton::BodyPlan srcPlan =
            wingedSrc ? CreatureSkeleton::BodyPlan::WingedBiped
                      : CreatureSkeleton::BodyPlan::Quadruped;
        const QJsonArray jclips = jroot.value("clips").toArray();
        QJsonObject chosen;
        for (const QJsonValue& cv : jclips) {
            const QJsonObject co = cv.toObject();
            if (applyCreatureClip.isEmpty()
                || co.value("animation").toString().contains(
                       applyCreatureClip, Qt::CaseInsensitive)) {
                chosen = co;
                break;
            }
        }
        if (chosen.isEmpty()) {
            err() << "Error: no matching clip in " << applyCreaturePath
                  << Qt::endl;
            return 1;
        }
        std::vector<std::vector<std::array<float, 4>>> quats;
        for (const QJsonValue& fv : chosen.value("quats").toArray()) {
            std::vector<std::array<float, 4>> pose;
            for (const QJsonValue& qv : fv.toArray()) {
                const QJsonArray q = qv.toArray();
                if (q.size() != 4) continue;
                pose.push_back({static_cast<float>(q.at(0).toDouble()),
                                static_cast<float>(q.at(1).toDouble()),
                                static_cast<float>(q.at(2).toDouble()),
                                static_cast<float>(q.at(3).toDouble())});
            }
            quats.push_back(std::move(pose));
        }
        const QString creatureClipName =
            QStringLiteral("creature_") + chosen.value("animation").toString()
                                              .section(QLatin1Char('|'), -1);
        // Write to the MESH's master skeleton, not the entity's
        // SkeletonInstance: the exporter serialises the master, so a clip
        // added to the instance exports as a skeleton-less mesh with no
        // animations (observed — the glb came out 0 bones, 0 clips).
        Ogre::SkeletonPtr masterSkel = entity->getMesh()->getSkeleton();
        if (!masterSkel) {
            err() << "Error: mesh has no skeleton." << Qt::endl;
            return 1;
        }
        std::vector<std::array<float, 4>> srcRestWorld;
        for (const QJsonValue& rv : chosen.value("restWorld").toArray()) {
            const QJsonArray r4 = rv.toArray();
            if (r4.size() != 4) continue;
            srcRestWorld.push_back({static_cast<float>(r4.at(0).toDouble()),
                                    static_cast<float>(r4.at(1).toDouble()),
                                    static_cast<float>(r4.at(2).toDouble()),
                                    static_cast<float>(r4.at(3).toDouble())});
        }
        // Root translation: parse the clip's channel and measure the TARGET's
        // hip height so the displacement scales to this creature.
        std::vector<std::array<float, 3>> rootOffset;
        for (const QJsonValue& ov : chosen.value("rootOffset").toArray()) {
            const QJsonArray o = ov.toArray();
            if (o.size() != 3) continue;
            rootOffset.push_back({static_cast<float>(o.at(0).toDouble()),
                                  static_cast<float>(o.at(1).toDouble()),
                                  static_cast<float>(o.at(2).toDouble())});
        }
        const float targetHip =
            CreatureMotionRetarget::hipHeightOf(entity, srcPlan);

        const CreatureMotionRetarget::Result rr =
            CreatureMotionRetarget::apply(masterSkel.get(),
                                          creatureClipName.toStdString(), srcPlan,
                                          quats, jroot.value("fps").toInt(30),
                                          srcRestWorld, rootOffset, targetHip);
        if (!rr.ok) {
            err() << "Error: " << rr.error << Qt::endl;
            return 1;
        }
        cliWrite(QString("Retargeted '%1' -> %2 (%3 tracks, %4 roles, %5 frames)\n")
                     .arg(chosen.value("animation").toString(), creatureClipName)
                     .arg(rr.tracksWritten).arg(rr.rolesResolved).arg(rr.frames));
        if (!outputPath.isEmpty()) {
            // The format MUST be passed: an empty format string makes the
            // exporter write the mesh without its skeleton/animations (the
            // glb came out 0 clips), which looks like the retarget failed.
            if (MeshImporterExporter::exporter(
                    entity->getParentSceneNode(),
                    QFileInfo(outputPath).absoluteFilePath(),
                    formatForExtension(outputPath)) != 0) {
                err() << "Error: export failed." << Qt::endl;
                return 1;
            }
            cliWrite(QString("Wrote %1\n").arg(outputPath));
        }
        return 0;
    }

    if (dumpCreatureMode) {
        // #1073: creature rigs (quadruped / winged biped) cannot use the
        // humanoid canonical skeleton — its mapper collapses four legs onto
        // two roles. Extract onto the matching creature skeleton instead,
        // refusing rigs whose bone names no plan can read.
        if (isAnimOnlyInput) {
            err() << "Error: --dump-creature needs a mesh with its rig."
                  << Qt::endl;
            return 1;
        }
        SentryReporter::addBreadcrumb("ai.tool_call",
            QString("anim dump-creature: %1").arg(fi.fileName()));
        const CreatureMotionExtract::Result res =
            CreatureMotionExtract::extract(entity, 30, animationFilter);
        if (!res.ok) {
            err() << "Error: " << res.error << Qt::endl;
            return 1;
        }
        const bool winged =
            res.plan == CreatureSkeleton::BodyPlan::WingedBiped;
        const int nJ = winged ? CreatureSkeleton::WingedBiped::jointCount()
                              : CreatureSkeleton::QuadrupedSkeleton::jointCount();
        QJsonObject root;
        root["schema"] = "qtmesh-creature-clips-v1";
        root["frame"] = "world";
        root["fps"] = 30;
        root["bodyPlan"] = winged ? "wingedBiped" : "quadruped";
        root["jointCount"] = nJ;
        root["source"] = fi.fileName();
        QJsonArray joints;
        for (int j = 0; j < nJ; ++j)
            joints.append(winged ? CreatureSkeleton::WingedBiped::jointName(j)
                                 : CreatureSkeleton::QuadrupedSkeleton::jointName(j));
        root["joints"] = joints;
        QJsonArray clipArr;
        for (const auto& c : res.clips) {
            QJsonObject co;
            co["animation"] = c.animation;
            co["frames"] = c.frames;
            co["resolvedRoles"] = c.resolvedRoles;
            QJsonArray restArr;
            for (const auto& q : c.restWorld) {
                QJsonArray v; v.append(q[0]); v.append(q[1]);
                v.append(q[2]); v.append(q[3]);
                restArr.append(v);
            }
            co["restWorld"] = restArr;
            QJsonArray frames;
            for (const auto& pose : c.quats) {
                QJsonArray fr;
                for (const auto& q : pose) {
                    QJsonArray v; v.append(q[0]); v.append(q[1]);
                    v.append(q[2]); v.append(q[3]);
                    fr.append(v);
                }
                frames.append(fr);
            }
            co["quats"] = frames;
            // Scale-normalised root translation (hip-height units) — what
            // makes jump/death/attack readable; see CreatureMotionExtract.h.
            QJsonArray offArr;
            for (const auto& o : c.rootOffset) {
                QJsonArray v; v.append(o[0]); v.append(o[1]); v.append(o[2]);
                offArr.append(v);
            }
            co["rootOffset"] = offArr;
            co["hipHeight"] = c.hipHeight;
            clipArr.append(co);
        }
        root["clips"] = clipArr;
        QFile cf(dumpCreaturePath);
        if (!cf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            err() << "Error: cannot write " << dumpCreaturePath << Qt::endl;
            return 1;
        }
        cf.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        cf.close();
        cliWrite(QString("Dumped %1 %2 clip(s) (%3/%4 roles) to %5\n")
                     .arg(res.clips.size())
                     .arg(winged ? "wingedBiped" : "quadruped")
                     .arg(res.clips.front().resolvedRoles)
                     .arg(nJ)
                     .arg(dumpCreaturePath));
        return 0;
    }

    if (dumpCanonicalMode) {
        // #839 (t2m-v2 Slice B): extract every skeletal animation onto the
        // 22-joint canonical skeleton as WORLD-frame quats — the same
        // "frame":"world" convention the v3 motion library stores, produced
        // by the same bone-role matcher the retarget consumes.
        if (isAnimOnlyInput) {
            err() << "Error: --dump-canonical needs a mesh with its rig "
                     "(animation-only input has no bind pose)." << Qt::endl;
            return 1;
        }
        SentryReporter::addBreadcrumb("ai.tool_call",
            QString("anim dump-canonical: %1").arg(fi.fileName()));
        const auto clips = AnimationMerger::extractCanonicalClips(
            entity, 30, animationFilter, dumpCanonicalV2);
        if (clips.empty()) {
            err() << "Error: no canonical clips extracted (rig resolves no "
                     "canonical roles, or no matching animation)." << Qt::endl;
            return 1;
        }
        const int nJointsDump = dumpCanonicalV2
            ? MotionInbetween::canonicalJointCountV2()   // 52
            : MotionInbetween::canonicalJointCount();     // 22
        QJsonObject root;
        // v2 (52 joints, fingers folded in) → the library builder emits schema
        // qtmesh-motion-library-v4; v1 (22 body joints) is the existing path.
        root["schema"] = dumpCanonicalV2 ? "qtmesh-canonical-clips-v2"
                                         : "qtmesh-canonical-clips-v1";
        root["frame"]  = "world";
        root["fps"]    = 30;
        root["jointCount"] = nJointsDump;
        root["source"] = fi.fileName();
        QJsonArray joints;
        for (int j = 0; j < nJointsDump; ++j)
            joints.append(dumpCanonicalV2
                ? MotionInbetween::canonicalJointNameV2(j)
                : MotionInbetween::canonicalJointName(j));
        root["joints"] = joints;
        QJsonArray clipArr;
        for (const auto& c : clips) {
            QJsonObject co;
            co["animation"]     = c.animation;
            co["frames"]        = c.frames;
            co["resolvedRoles"] = c.resolvedRoles;
            QJsonArray frames;
            for (const auto& pose : c.quats) {
                QJsonArray row;
                for (const auto& q : pose) {
                    QJsonArray quat;
                    // [x,y,z,w] — the motion-library component order.
                    for (float v : q)
                        quat.append(static_cast<double>(
                            std::round(v * 100000.0f) / 100000.0f));
                    row.append(quat);
                }
                frames.append(row);
            }
            co["quats"] = frames;
            QJsonArray rest;
            for (const auto& q : c.restWorld) {
                QJsonArray quat;
                for (float v : q)
                    quat.append(static_cast<double>(
                        std::round(v * 100000.0f) / 100000.0f));
                rest.append(quat);
            }
            co["restWorld"] = rest;
            QJsonArray dirs;
            for (const auto& v : c.restDir) {
                QJsonArray vec;
                for (float x : v)
                    vec.append(static_cast<double>(
                        std::round(x * 100000.0f) / 100000.0f));
                dirs.append(vec);
            }
            co["restDir"] = dirs;
            // #954: bind→reference roll per role (bind-anchored twist).
            if (!c.refRoll.empty()) {
                QJsonArray rr;
                for (float v : c.refRoll)
                    rr.append(static_cast<double>(
                        std::round(v * 100000.0f) / 100000.0f));
                co["refRoll"] = rr;
            }
            // #838 vertical root descent: per-frame normalised hip Y offset.
            if (!c.rootY.empty()) {
                QJsonArray ry;
                for (float v : c.rootY)
                    ry.append(static_cast<double>(
                        std::round(v * 100000.0f) / 100000.0f));
                co["rootY"] = ry;
            }
            // #838 finger animation: per-frame local curl, kFingerSlots wide.
            // V2 dumps carry fingers as JOINTS 22..51 in `quats`, so the
            // side-channel is redundant and deliberately omitted (a stray copy
            // would double-apply if a v4 clip ever fed applyFingerCurl).
            if (!dumpCanonicalV2 && !c.fingers.empty()) {
                QJsonArray fr;
                for (const auto& frame : c.fingers) {
                    QJsonArray slotArr;
                    for (const auto& q : frame) {
                        QJsonArray qa;
                        for (float v : q)
                            qa.append(static_cast<double>(
                                std::round(v * 100000.0f) / 100000.0f));
                        slotArr.append(qa);
                    }
                    fr.append(slotArr);
                }
                co["fingers"] = fr;
            }
            // #838 finger REST directions (kFingerSlots × 3) — lets the
            // retarget transport RELATIVE finger bend, not the absolute dir
            // (which over-bends across differing rig rest conventions).
            if (!c.fingerRestDir.empty()) {
                QJsonArray fr;
                for (const auto& d : c.fingerRestDir) {
                    QJsonArray da;
                    for (float v : d)
                        da.append(static_cast<double>(
                            std::round(v * 100000.0f) / 100000.0f));
                    fr.append(da);
                }
                co["fingerRestDir"] = fr;
            }
            clipArr.append(co);
        }
        root["clips"] = clipArr;
        QFile out(dumpCanonicalPath);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            err() << "Error: cannot write " << dumpCanonicalPath << Qt::endl;
            return 1;
        }
        out.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        out.close();
        cliWrite(QString("Dumped %1 canonical clip(s) (%2/%3 roles) to %4\n")
                     .arg(clips.size())
                     .arg(clips.front().resolvedRoles)
                     .arg(MotionInbetween::canonicalJointCount())
                     .arg(dumpCanonicalPath));
        return 0;
    }

    if (listMode) {
        if (skel->getNumAnimations() == 0) {
            cliWrite(jsonOutput ? "[]\n" : "No animations found.\n");
            return 0;
        }

        if (jsonOutput) {
            QJsonArray arr;
            for (unsigned short i = 0; i < skel->getNumAnimations(); ++i) {
                auto* anim = skel->getAnimation(i);
                QJsonObject obj;
                obj["name"] = QString::fromStdString(anim->getName());
                obj["duration"] = static_cast<double>(anim->getLength());
                arr.append(obj);
            }
            cliWrite(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Indented)) + "\n");
        } else {
            QString listing = "Animations:\n";
            for (unsigned short i = 0; i < skel->getNumAnimations(); ++i) {
                auto* anim = skel->getAnimation(i);
                listing += QString("  %1  %2s\n")
                    .arg(QString::fromStdString(anim->getName()))
                    .arg(anim->getLength(), 0, 'f', 3);
            }
            cliWrite(listing);
        }

        return 0;
    }

    if (analyzeMode) {
        if (jsonOutput) {
            QJsonObject root;
            root["skeletonName"] = QString::fromStdString(skel->getName());
            root["boneCount"] = static_cast<int>(skel->getNumBones());
            QJsonArray animArr;
            for (unsigned short i = 0; i < skel->getNumAnimations(); ++i) {
                auto* anim = skel->getAnimation(i);
                QJsonObject a;
                a["name"] = QString::fromStdString(anim->getName());
                a["duration"] = static_cast<double>(anim->getLength());
                animArr.append(a);
            }
            root["animations"] = animArr;
            cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)) + "\n");
        } else {
            QString out;
            out += QString("Skeleton: %1 (%2 bones)\n")
                       .arg(QString::fromStdString(skel->getName()))
                       .arg(skel->getNumBones());
            out += QString("Animations: %1\n").arg(skel->getNumAnimations());
            for (unsigned short i = 0; i < skel->getNumAnimations(); ++i) {
                auto* anim = skel->getAnimation(i);
                out += QString("  %1  %2s\n")
                           .arg(QString::fromStdString(anim->getName()))
                           .arg(anim->getLength(), 0, 'f', 3);
            }
            cliWrite(out);
        }
        return 0;
    }

    // Merge mode
    if (mergeMode) {
        if (!entity) {
            err() << "Error: --merge requires a base file with mesh geometry. "
                     "An animation-only file cannot be used as the merge base." << Qt::endl;
            return 1;
        }
        // Load animation files; animation-only files (no mesh) produce a skeleton instead of entity.
        QList<Ogre::SkeletonPtr> mergeAnimOnlySkeletons;
        for (const auto& f : mergeFiles) {
            int entityCountBefore = Manager::getSingleton()->getEntities().size();
            int skelCountBefore = mergeAnimOnlySkeletons.size();
            MeshImporterExporter::importer({f}, 0, &mergeAnimOnlySkeletons);
            bool gotEntity = Manager::getSingleton()->getEntities().size() > entityCountBefore;
            bool gotSkeleton = mergeAnimOnlySkeletons.size() > skelCountBefore;
            if (!gotEntity && !gotSkeleton) {
                SentryReporter::captureMessage(QString("CLI anim: merge input import failed (.%1)").arg(QFileInfo(f).suffix()), "error");
                err() << "Error: Failed to load animation file: " << f << Qt::endl;
                return 1;
            }
        }

        auto& allEntities = Manager::getSingleton()->getEntities();
        // allEntities includes the base entity (already validated above) plus any
        // mesh entities from merge files. If no additional mesh entities AND no
        // animation-only skeletons were collected, there is nothing to merge.
        if (allEntities.size() < 2 && mergeAnimOnlySkeletons.isEmpty()) {
            err() << "Error: Need at least one source file to merge (got none)." << Qt::endl;
            return 1;
        }

        QString mergeErr;
        Ogre::Entity* merged = AnimationMerger::mergeAnimations(allEntities.first(), allEntities, mergeAnimOnlySkeletons, mergeErr);
        if (!merged) {
            SentryReporter::captureMessage("CLI anim: merge failed", "error");
            err() << "Error: Merge failed: " << mergeErr << Qt::endl;
            return 1;
        }

        auto* mergeNode = merged->getParentSceneNode();
        QFileInfo outFi(outputPath);
        int result = MeshImporterExporter::exporter(mergeNode, outFi.absoluteFilePath(), formatForExtension(outputPath));
        if (result != 0) {
            SentryReporter::captureMessage(QString("CLI anim: merge export failed (.%1)").arg(outFi.suffix()), "error");
            err() << "Error: Export failed." << Qt::endl;
            return 1;
        }

        cliWrite(QString("Merged %1 files -> %2\n").arg(allEntities.size()).arg(outFi.fileName()));
        return 0;
    }

    // Resample mode
    // Trim mode: cut the animation to the [--start-time, --end-time] window.
    if (trimMode) {
        if (skel->getNumAnimations() == 0) {
            err() << "Error: File has no skeletal animations to trim." << Qt::endl;
            return 1;
        }
        if (animationFilter.isEmpty() && skel->getNumAnimations() > 1) {
            err() << "Error: --trim on a multi-animation file needs "
                     "--animation <name>." << Qt::endl;
            return 2;
        }
        std::string trimAnim = animationFilter.isEmpty()
            ? skel->getAnimation(static_cast<unsigned short>(0))->getName()
            : animationFilter.toStdString();
        if (!skel->hasAnimation(trimAnim)) {
            err() << "Error: Animation not found: "
                  << QString::fromStdString(trimAnim) << Qt::endl;
            return 1;
        }
        const float len = skel->getAnimation(trimAnim)->getLength();
        const float t0 = inbetweenStart >= 0.0f ? inbetweenStart : 0.0f;
        const float t1 = inbetweenEnd >= 0.0f ? inbetweenEnd : len;
        SentryReporter::addBreadcrumb("cli.anim",
            QString("Trim anim=%1 [%2..%3]")
                .arg(QString::fromStdString(trimAnim)).arg(t0).arg(t1));
        const auto r = AnimationMerger::trimAnimation(skel.get(), trimAnim, t0, t1);
        if (!r.ok) {
            err() << "Error: " << r.error << Qt::endl;
            return 1;
        }
        QFileInfo outFi(outputPath);
        if (isAnimOnlyInput) {
            QString exportErr;
            if (!exportAnimOnly(skel, outFi.absoluteFilePath(), &exportErr)) {
                err() << "Error: Export failed: " << exportErr << Qt::endl;
                return 1;
            }
        } else {
            entity->refreshAvailableAnimationState();
            auto* node = entity->getParentSceneNode();
            if (MeshImporterExporter::exporter(node, outFi.absoluteFilePath(),
                                               formatForExtension(outputPath)) != 0) {
                err() << "Error: Export failed." << Qt::endl;
                return 1;
            }
        }
        cliWrite(QString("Trimmed '%1' to [%2s..%3s] → %4s (%5 keyframes cut)\nOutput: %6\n")
            .arg(QString::fromStdString(trimAnim))
            .arg(t0, 0, 'f', 2).arg(t1, 0, 'f', 2)
            .arg(r.newLength, 0, 'f', 2).arg(r.keyframesRemoved)
            .arg(outFi.fileName()));
        return 0;
    }

    if (resampleMode) {
        if (resampleCount < 2) {
            err() << "Error: --resample requires N >= 2." << Qt::endl;
            return 2;
        }

        SentryReporter::addBreadcrumb("cli.anim", QString("Resample N=%1 anim=%2")
            .arg(resampleCount).arg(animationFilter.isEmpty() ? "(all)" : animationFilter));

        int totalRemoved = 0;
        int animsProcessed = 0;
        unsigned short numAnims = skel->getNumAnimations();

        // Collect animation names first (modifying skeleton invalidates iteration)
        std::vector<std::string> animNames;
        for (unsigned short i = 0; i < numAnims; ++i)
            animNames.push_back(skel->getAnimation(i)->getName());

        for (const auto& name : animNames) {
            if (!animationFilter.isEmpty() && animationFilter.toStdString() != name)
                continue;
            int removed = AnimationMerger::resampleAnimation(skel.get(), name, resampleCount);
            totalRemoved += removed;
            ++animsProcessed;
        }

        if (animsProcessed == 0) {
            err() << "Error: No matching animation found." << Qt::endl;
            if (!animationFilter.isEmpty()) {
                err() << "Available animations:" << Qt::endl;
                for (const auto& name : animNames)
                    err() << "  " << QString::fromStdString(name) << Qt::endl;
            }
            return 1;
        }

        QFileInfo outFi(outputPath);
        if (isAnimOnlyInput) {
            QString exportErr;
            if (!exportAnimOnly(skel, outFi.absoluteFilePath(), &exportErr)) {
                SentryReporter::captureMessage(QString("CLI anim: resample export failed (anim-only)"), "error");
                err() << "Error: Export failed: " << exportErr << Qt::endl;
                return 1;
            }
        } else {
            entity->refreshAvailableAnimationState();
            auto* node = entity->getParentSceneNode();
            int result = MeshImporterExporter::exporter(node, outFi.absoluteFilePath(), formatForExtension(outputPath));
            if (result != 0) {
                SentryReporter::captureMessage(QString("CLI anim: resample export failed (.%1)").arg(outFi.suffix()), "error");
                err() << "Error: Export failed." << Qt::endl;
                return 1;
            }
        }

        cliWrite(QString("Resampled %1 animation(s) to %2 keyframes (removed %3 keyframes)\nOutput: %4\n")
            .arg(animsProcessed).arg(resampleCount).arg(totalRemoved).arg(outFi.fileName()));
        return 0;
    }

    // Decimate mode
    if (decimateMode) {
        if (decimateStep < 2) {
            err() << "Error: --decimate-step requires S >= 2." << Qt::endl;
            return 2;
        }

        SentryReporter::addBreadcrumb("cli.anim", QString("Decimate step=%1 anim=%2")
            .arg(decimateStep).arg(animationFilter.isEmpty() ? "(all)" : animationFilter));

        int totalRemoved = 0;
        int animsProcessed = 0;
        unsigned short numAnims = skel->getNumAnimations();

        // Collect animation names first (modifying skeleton invalidates iteration)
        std::vector<std::string> animNames;
        for (unsigned short i = 0; i < numAnims; ++i)
            animNames.push_back(skel->getAnimation(i)->getName());

        for (const auto& name : animNames) {
            if (!animationFilter.isEmpty() && animationFilter.toStdString() != name)
                continue;
            int removed = AnimationMerger::decimateAnimation(skel.get(), name, decimateStep);
            totalRemoved += removed;
            ++animsProcessed;
        }

        if (animsProcessed == 0) {
            err() << "Error: No matching animation found." << Qt::endl;
            if (!animationFilter.isEmpty()) {
                err() << "Available animations:" << Qt::endl;
                for (const auto& name : animNames)
                    err() << "  " << QString::fromStdString(name) << Qt::endl;
            }
            return 1;
        }

        QFileInfo outFi(outputPath);
        if (isAnimOnlyInput) {
            QString exportErr;
            if (!exportAnimOnly(skel, outFi.absoluteFilePath(), &exportErr)) {
                SentryReporter::captureMessage(QString("CLI anim: decimate export failed (anim-only)"), "error");
                err() << "Error: Export failed: " << exportErr << Qt::endl;
                return 1;
            }
        } else {
            entity->refreshAvailableAnimationState();
            auto* node = entity->getParentSceneNode();
            int result = MeshImporterExporter::exporter(node, outFi.absoluteFilePath(), formatForExtension(outputPath));
            if (result != 0) {
                SentryReporter::captureMessage(QString("CLI anim: decimate export failed (.%1)").arg(outFi.suffix()), "error");
                err() << "Error: Export failed." << Qt::endl;
                return 1;
            }
        }

        cliWrite(QString("Decimated %1 animation(s) with step %2 (removed %3 keyframes)\nOutput: %4\n")
            .arg(animsProcessed).arg(decimateStep).arg(totalRemoved).arg(outFi.fileName()));
        return 0;
    }

    // Bake-FPS mode: re-grid every animation to a uniform N FPS layout.
    if (bakeFpsMode) {
        if (bakeFps < 1) {
            err() << "Error: --bake-fps requires N >= 1." << Qt::endl;
            return 2;
        }

        SentryReporter::addBreadcrumb("cli.anim", QString("Bake fps=%1 anim=%2")
            .arg(bakeFps).arg(animationFilter.isEmpty() ? "(all)" : animationFilter));

        std::vector<std::string> animNames;
        unsigned short numAnims = skel->getNumAnimations();
        for (unsigned short i = 0; i < numAnims; ++i)
            animNames.push_back(skel->getAnimation(i)->getName());

        int totalKeys = 0;
        int animsProcessed = 0;
        for (const auto& name : animNames) {
            if (!animationFilter.isEmpty() && animationFilter.toStdString() != name)
                continue;
            const int kept = AnimationMerger::bakeAnimationAtFps(skel.get(), name, bakeFps);
            totalKeys += kept;
            ++animsProcessed;
        }

        if (animsProcessed == 0) {
            err() << "Error: No matching animation found." << Qt::endl;
            if (!animationFilter.isEmpty()) {
                err() << "Available animations:" << Qt::endl;
                for (const auto& name : animNames)
                    err() << "  " << QString::fromStdString(name) << Qt::endl;
            }
            return 1;
        }

        QFileInfo outFi(outputPath);
        if (isAnimOnlyInput) {
            QString exportErr;
            if (!exportAnimOnly(skel, outFi.absoluteFilePath(), &exportErr)) {
                SentryReporter::captureMessage(QString("CLI anim: bake-fps export failed (anim-only)"), "error");
                err() << "Error: Export failed: " << exportErr << Qt::endl;
                return 1;
            }
        } else {
            entity->refreshAvailableAnimationState();
            auto* node = entity->getParentSceneNode();
            int result = MeshImporterExporter::exporter(node, outFi.absoluteFilePath(), formatForExtension(outputPath));
            if (result != 0) {
                SentryReporter::captureMessage(QString("CLI anim: bake-fps export failed (.%1)").arg(outFi.suffix()), "error");
                err() << "Error: Export failed." << Qt::endl;
                return 1;
            }
        }

        cliWrite(QString("Baked %1 animation(s) at %2 FPS (%3 total keyframes)\nOutput: %4\n")
            .arg(animsProcessed).arg(bakeFps).arg(totalKeys).arg(outFi.fileName()));
        return 0;
    }

    // In-between mode (#409): fill the gap between two keyframes with predicted
    // intermediate poses (RMIB ONNX model when available, spline fallback else).
    if (inbetweenMode) {
        SentryReporter::addBreadcrumb("ai.assist.in_between",
            QString("gap=%1 anim=%2 noModel=%3")
                .arg(inbetweenGapFrames)
                .arg(animationFilter.isEmpty() ? "(all)" : animationFilter)
                .arg(inbetweenNoModel ? "yes" : "no"));

        // Resolve the model once (download on first use unless --no-model / no
        // ONNX build). Empty path → predict() uses the spline fallback.
        QString modelPath;
        if (!inbetweenNoModel)
            modelPath = MotionInbetween::ensureModelBlocking();

        std::vector<std::string> animNames;
        unsigned short numAnims = skel->getNumAnimations();
        for (unsigned short i = 0; i < numAnims; ++i)
            animNames.push_back(skel->getAnimation(i)->getName());

        int totalInserted = 0, animsProcessed = 0;
        bool anyUsedModel = false, anyUsedFallback = false;
        QString lastFallbackReason;
        for (const auto& name : animNames) {
            if (!animationFilter.isEmpty() && animationFilter.toStdString() != name)
                continue;
            Ogre::Animation* anim = skel->getAnimation(name);
            if (!anim) continue;
            // Default window = the whole clip [0, length].
            const float clipLen = anim->getLength();
            const float t0 = (inbetweenStart >= 0.0f) ? inbetweenStart : 0.0f;
            const float t1 = (inbetweenEnd   >= 0.0f) ? inbetweenEnd   : clipLen;

            const auto r = AnimationMerger::inbetweenAnimation(
                skel.get(), name, t0, t1, inbetweenGapFrames, modelPath,
                inbetweenNoModel);
            if (!r.ok) {
                err() << "Warning: in-between skipped for '"
                      << QString::fromStdString(name) << "': " << r.error << Qt::endl;
                continue;
            }
            totalInserted += r.keyframesInserted;
            ++animsProcessed;
            anyUsedModel = anyUsedModel || r.usedModel;
            anyUsedFallback = anyUsedFallback || !r.usedModel;
            if (!r.fallbackReason.isEmpty()) lastFallbackReason = r.fallbackReason;
        }

        if (animsProcessed == 0) {
            err() << "Error: No animation could be in-betweened." << Qt::endl;
            if (!animationFilter.isEmpty()) {
                err() << "Available animations:" << Qt::endl;
                for (const auto& name : animNames)
                    err() << "  " << QString::fromStdString(name) << Qt::endl;
            }
            return 1;
        }

        QFileInfo outFi(outputPath);
        if (isAnimOnlyInput) {
            QString exportErr;
            if (!exportAnimOnly(skel, outFi.absoluteFilePath(), &exportErr)) {
                err() << "Error: Export failed: " << exportErr << Qt::endl;
                return 1;
            }
        } else {
            entity->refreshAvailableAnimationState();
            auto* node = entity->getParentSceneNode();
            int result = MeshImporterExporter::exporter(node, outFi.absoluteFilePath(),
                                                        formatForExtension(outputPath));
            if (result != 0) {
                err() << "Error: Export failed." << Qt::endl;
                return 1;
            }
        }

        // Report the path honestly across all processed clips: model-only,
        // spline-only, or a mix (some clips used the model, others fell back).
        const QString via = (anyUsedModel && anyUsedFallback)
            ? QStringLiteral("RMIB model + spline fallback (mixed)")
            : anyUsedModel ? QStringLiteral("RMIB model")
                           : QStringLiteral("spline fallback");
        cliWrite(QString("In-betweened %1 animation(s): inserted %2 keyframes via %3\nOutput: %4\n")
            .arg(animsProcessed).arg(totalInserted).arg(via).arg(outFi.fileName()));
        if (anyUsedFallback && !lastFallbackReason.isEmpty())
            cliWrite(QString("Note: %1\n").arg(lastFallbackReason));
        return 0;
    }

    // Analyze / Simplify share keyframe redundancy detection.
    if (analyzeMode || simplifyMode) {
        AnimationMerger::SimplifyTolerances tol;
        tol.translation = simplifyTranslationTol;
        tol.rotationDeg = simplifyRotationDegTol;
        tol.scale       = simplifyScaleTol;

        SentryReporter::addBreadcrumb("cli.anim", QString("%1 anim=%2 tol_t=%3 tol_r=%4")
            .arg(simplifyMode ? "Simplify" : "Analyze")
            .arg(animationFilter.isEmpty() ? "(all)" : animationFilter)
            .arg(tol.translation).arg(tol.rotationDeg));

        std::vector<std::string> animNames;
        for (unsigned short i = 0; i < skel->getNumAnimations(); ++i)
            animNames.push_back(skel->getAnimation(i)->getName());

        // Pass 1: analyze every animation (both modes need totals for the report).
        struct AnimReport {
            QString name;
            int original = 0;
            int redundant = 0;
        };
        QList<AnimReport> reports;
        int totalOriginal = 0;
        int totalRedundant = 0;
        int matched = 0;

        for (const auto& name : animNames) {
            if (!animationFilter.isEmpty() && animationFilter.toStdString() != name)
                continue;
            ++matched;
            AnimReport rpt;
            rpt.name = QString::fromStdString(name);
            AnimationMerger::analyzeRedundantKeyframes(skel->getAnimation(name), tol,
                                                      &rpt.original, &rpt.redundant);
            totalOriginal += rpt.original;
            totalRedundant += rpt.redundant;
            reports.append(rpt);
        }

        if (matched == 0) {
            err() << "Error: No matching animation found." << Qt::endl;
            if (!animationFilter.isEmpty()) {
                err() << "Available animations:" << Qt::endl;
                for (const auto& name : animNames)
                    err() << "  " << QString::fromStdString(name) << Qt::endl;
            }
            return 1;
        }

        const qint64 originalSize = QFileInfo(filePath).size();
        const double pctTotal = totalOriginal > 0
            ? (100.0 * totalRedundant / totalOriginal) : 0.0;
        // The whole-file projection only makes sense when we analyzed the
        // whole file. With --animation NAME we only see one clip, so scaling
        // originalSize by its redundancy % would overstate savings. Skip the
        // projection when filtering and let the per-anim percent stand alone.
        const bool wholeFile = animationFilter.isEmpty();
        // Keyframe data dominates animation-only files; project the saved bytes
        // proportionally to the % of redundant keys. This is an estimate — actual
        // savings depend on the exporter and how much non-keyframe data the file
        // contains (mesh, materials, embedded textures).
        const qint64 projectedSize = wholeFile
            ? static_cast<qint64>(originalSize * (1.0 - (pctTotal / 100.0)))
            : originalSize;
        const qint64 savedBytes = wholeFile ? (originalSize - projectedSize) : 0;

        auto formatBytes = [](qint64 bytes) -> QString {
            if (bytes >= 1024 * 1024)
                return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
            if (bytes >= 1024)
                return QString("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
            return QString("%1 B").arg(bytes);
        };

        if (analyzeMode) {
            if (jsonOutput) {
                QJsonObject root;
                root["file"] = QFileInfo(filePath).fileName();
                root["originalSize"] = originalSize;
                if (wholeFile) {
                    // Only include the projection when we analyzed the whole
                    // file — otherwise consumers might scale these numbers
                    // and double-count savings.
                    root["projectedSize"] = projectedSize;
                    root["savedBytes"] = savedBytes;
                }
                root["totalKeyframes"] = totalOriginal;
                root["redundantKeyframes"] = totalRedundant;
                root["redundantPercent"] = pctTotal;
                QJsonObject tolObj;
                tolObj["translation"] = tol.translation;
                tolObj["rotationDeg"] = tol.rotationDeg;
                tolObj["scale"] = tol.scale;
                root["tolerances"] = tolObj;
                QJsonArray arr;
                for (const auto& r : reports) {
                    QJsonObject obj;
                    obj["name"] = r.name;
                    obj["totalKeyframes"] = r.original;
                    obj["redundantKeyframes"] = r.redundant;
                    obj["redundantPercent"] = r.original > 0
                        ? (100.0 * r.redundant / r.original) : 0.0;
                    arr.append(obj);
                }
                root["animations"] = arr;
                cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)) + "\n");
            } else {
                QString report;
                report += QString("Analysis: %1\n").arg(QFileInfo(filePath).fileName());
                report += QString("  Tolerances: translation=%1  rotation=%2°  scale=%3\n")
                    .arg(tol.translation).arg(tol.rotationDeg).arg(tol.scale);
                for (const auto& r : reports) {
                    double pct = r.original > 0 ? (100.0 * r.redundant / r.original) : 0.0;
                    report += QString("  %1: %2/%3 keyframes redundant (%4%)\n")
                        .arg(r.name).arg(r.redundant).arg(r.original).arg(pct, 0, 'f', 1);
                }
                report += QString("  Total: %1/%2 keyframes redundant (%3%)\n")
                    .arg(totalRedundant).arg(totalOriginal).arg(pctTotal, 0, 'f', 1);
                if (wholeFile && totalRedundant > 0 && originalSize > 0) {
                    report += QString("  Simplify to save ~%1. Original size: %2, projected size: %3\n")
                        .arg(formatBytes(savedBytes))
                        .arg(formatBytes(originalSize))
                        .arg(formatBytes(projectedSize));
                } else if (!wholeFile) {
                    report += QString("  (Whole-file size projection skipped because --animation filtered to one clip)\n");
                }
                cliWrite(report);
            }
            return 0;
        }

        // simplifyMode
        int totalRemoved = 0;
        int animsProcessed = 0;
        for (const auto& name : animNames) {
            if (!animationFilter.isEmpty() && animationFilter.toStdString() != name)
                continue;
            int removed = AnimationMerger::simplifyAnimation(skel.get(), name, tol);
            totalRemoved += removed;
            ++animsProcessed;
        }

        entity->refreshAvailableAnimationState();

        QFileInfo outFi(outputPath);
        auto* node = entity->getParentSceneNode();
        int result = MeshImporterExporter::exporter(node, outFi.absoluteFilePath(), formatForExtension(outputPath));
        if (result != 0) {
            SentryReporter::captureMessage(QString("CLI anim: simplify export failed (.%1)").arg(outFi.suffix()), "error");
            err() << "Error: Export failed." << Qt::endl;
            return 1;
        }

        // Compute the percentage from the actual removed count rather than the
        // pre-simplify analysis number — keeps the line internally consistent
        // even if simplifyAnimation and analyzeRedundantKeyframes ever drift.
        const double removedPct = totalOriginal > 0
            ? (100.0 * totalRemoved / totalOriginal) : 0.0;
        cliWrite(QString("Simplified %1 animation(s): removed %2/%3 keyframes (%4%)\nOutput: %5\n")
            .arg(animsProcessed).arg(totalRemoved).arg(totalOriginal)
            .arg(removedPct, 0, 'f', 1).arg(outFi.fileName()));
        return 0;
    }

    // Rename mode
    if (!skel->hasAnimation(oldName.toStdString())) {
        err() << "Error: Animation '" << oldName << "' not found." << Qt::endl;
        err() << "Available animations:" << Qt::endl;
        for (unsigned short i = 0; i < skel->getNumAnimations(); ++i)
            err() << "  " << QString::fromStdString(skel->getAnimation(i)->getName()) << Qt::endl;
        return 1;
    }

    if (oldName != newName && skel->hasAnimation(newName.toStdString())) {
        err() << "Error: Animation '" << newName << "' already exists." << Qt::endl;
        return 1;
    }

    AnimationMerger::renameAnimation(skel.get(), oldName.toStdString(), newName.toStdString());

    QFileInfo outFi(outputPath);
    if (isAnimOnlyInput) {
        QString exportErr;
        if (!exportAnimOnly(skel, outFi.absoluteFilePath(), &exportErr)) {
            SentryReporter::captureMessage(QString("CLI anim: rename export failed (anim-only)"), "error");
            err() << "Error: Export failed: " << exportErr << Qt::endl;
            return 1;
        }
    } else {
        entity->refreshAvailableAnimationState();
        auto* node = entity->getParentSceneNode();
        QString fmt = formatForExtension(outputPath);
        int result = MeshImporterExporter::exporter(node, outFi.absoluteFilePath(), fmt);
        if (result != 0) {
            SentryReporter::captureMessage(QString("CLI anim: rename export failed (.%1)").arg(outFi.suffix()), "error");
            err() << "Error: Export failed." << Qt::endl;
            return 1;
        }
    }

    cliWrite(QString("Renamed animation '%1' -> '%2'\nOutput: %3\n").arg(oldName, newName, outFi.fileName()));

    return 0;
}

int CLIPipeline::cmdValidate(int argc, char* argv[])
{
    // Parse: validate <file> [--json]
    QString filePath;
    bool jsonOutput = false;

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "validate" || arg == "--cli") continue;
        if (arg == "--json") { jsonOutput = true; continue; }
        if (!arg.startsWith("-") && filePath.isEmpty()) { filePath = arg; continue; }
    }

    if (filePath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh validate <file> [--json]" << Qt::endl;
        return 2;
    }

    QFileInfo fi(filePath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << filePath << Qt::endl;
        return 1;
    }

    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb("cli.validate",
        QString("Validate .%1%2").arg(fi.suffix(), jsonOutput ? " json=true" : ""));

    MeshImporterExporter::importer({fi.absoluteFilePath()});

    auto& entities = Manager::getSingleton()->getEntities();
    if (entities.isEmpty()) {
        SentryReporter::captureMessage(
            QString("CLI validate: import failed (.%1)").arg(fi.suffix()), "error");
        err() << "Error: Failed to load file: " << filePath << Qt::endl;
        return 1;
    }

    // Select all loaded entities so MeshValidator can iterate them.
    auto* sel = SelectionSet::getSingleton();
    for (Ogre::Entity* entity : entities)
        sel->append(entity);

    MeshValidator::instance()->doValidate();
    QVariantList issues = MeshValidator::instance()->issues();

    bool hasErrors = false;
    for (const QVariant& v : issues) {
        if (v.toMap().value("type").toString() == "error")
            hasErrors = true;
    }

    if (jsonOutput) {
        QJsonArray arr;
        for (const QVariant& v : issues) {
            QVariantMap map = v.toMap();
            QJsonObject obj;
            obj["type"]        = map.value("type").toString();
            obj["description"] = map.value("description").toString();
            obj["count"]       = map.value("count").toInt();
            obj["fixable"]     = map.value("fixable").toBool();
            arr.append(obj);
        }
        cliWrite(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Indented)) + "\n");
    } else {
        QString output;
        for (const QVariant& v : issues) {
            QVariantMap map = v.toMap();
            QString type = map.value("type").toString();
            QString desc = map.value("description").toString();
            if (type == "ok")
                output += QString("OK: %1\n").arg(desc);
            else
                output += QString("[%1] %2\n").arg(type.toUpper(), desc);
        }
        cliWrite(output);
    }

    return hasErrors ? 1 : 0;
}

int CLIPipeline::cmdLod(int argc, char* argv[])
{
    // Parse: lod <file> --count N [--reductions r,...] [--algo meshopt|ogre] [-o output]
    //    or: lod <file> --auto [-o output]
    //    or: lod <file> --remove [-o output]
    //    or: lod <file> --info [--json]
    QString inputPath, outputPath;
    int lodCount = 0;
    bool autoMode   = false;
    bool removeMode = false;
    bool infoMode   = false;
    bool jsonOutput = false;
    QString algo = "ogre";      // default backend. Meshopt (#398) is opt-in via --algo meshopt.
    bool algoSpecified = false; // whether the caller passed --algo (vs default)
    QVariantList reductions;

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "lod" || arg == "--cli") continue;
        if (arg == "--auto")   { autoMode   = true; continue; }
        if (arg == "--remove") { removeMode = true; continue; }
        if (arg == "--info")   { infoMode   = true; continue; }
        if (arg == "--json")   { jsonOutput = true; continue; }
        if (arg == "--count" && i + 1 < argc) {
            lodCount = QString(argv[++i]).toInt();
            continue;
        }
        if (arg == "--reductions" && i + 1 < argc) {
            for (const QString& p : QString(argv[++i]).split(','))
                reductions.append(p.trimmed().toFloat());
            continue;
        }
        if (arg == "--algo" && i + 1 < argc) {
            const QString val = QString(argv[++i]).toLower();
            if (val != "meshopt" && val != "ogre") {
                err() << "Error: --algo must be 'meshopt' or 'ogre' (got '" << val << "')." << Qt::endl;
                return 2;
            }
            algo = val;
            algoSpecified = true;
            continue;
        }
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputPath = QString(argv[++i]);
            continue;
        }
        if (!arg.startsWith("-") && inputPath.isEmpty()) {
            inputPath = arg;
            continue;
        }
    }

    if (inputPath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh lod <file> --count N [--reductions r,...] [--algo meshopt|ogre] [-o output]" << Qt::endl;
        err() << "       qtmesh lod <file> --auto [-o output]" << Qt::endl;
        err() << "       qtmesh lod <file> --remove [-o output]" << Qt::endl;
        err() << "       qtmesh lod <file> --info [--json]" << Qt::endl;
        return 2;
    }

    if (!autoMode && !removeMode && !infoMode && lodCount <= 0) {
        err() << "Error: Specify --count N, --auto, --remove, or --info." << Qt::endl;
        return 2;
    }

    // --algo is only meaningful for the explicit --count path. The
    // --auto / --remove / --info modes either drive Ogre's
    // auto-config heuristic or don't generate geometry at all, so
    // silently ignoring the flag would let `qtmesh lod model.fbx
    // --auto --algo meshopt` run a different backend than the
    // caller asked for. Fail fast instead.
    if (algoSpecified && (autoMode || removeMode || infoMode)) {
        err() << "Error: --algo is only supported with --count N "
                 "(--auto/--remove/--info ignore it)." << Qt::endl;
        return 2;
    }

    QFileInfo fi(inputPath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << inputPath << Qt::endl;
        return 1;
    }

    if (!initOgreHeadless()) return 1;

    QString lodOp = infoMode   ? "info"
                  : autoMode   ? "auto"
                  : removeMode ? "remove"
                               : QString("count=%1").arg(lodCount);
    SentryReporter::addBreadcrumb("cli.lod",
        QString("LOD %1 .%2").arg(lodOp, fi.suffix()));

    MeshImporterExporter::importer({fi.absoluteFilePath()});

    auto& entities = Manager::getSingleton()->getEntities();
    if (entities.isEmpty()) {
        SentryReporter::captureMessage(
            QString("CLI lod: import failed (.%1)").arg(fi.suffix()), "error");
        err() << "Error: Failed to load file: " << inputPath << Qt::endl;
        return 1;
    }

    // Select all loaded entities so MeshLodController can find them.
    auto* sel = SelectionSet::getSingleton();
    for (Ogre::Entity* entity : entities)
        sel->append(entity);

    Ogre::Entity* entity = entities.first();
    Ogre::MeshPtr mesh   = entity->getMesh();

    // ---- info ----
    if (infoMode) {
        QVariantList lodInfo = MeshLodController::instance()->lodLevelInfo();

        if (jsonOutput) {
            QJsonArray arr;
            for (const QVariant& v : lodInfo) {
                QVariantMap map = v.toMap();
                QJsonObject obj;
                obj["level"]     = map.value("level").toInt();
                obj["label"]     = map.value("label").toString();
                obj["triangles"] = map.value("triangles").toInt();
                arr.append(obj);
            }
            cliWrite(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Indented)) + "\n");
        } else {
            QString output = "LOD levels:\n";
            for (const QVariant& v : lodInfo) {
                QVariantMap map = v.toMap();
                output += QString("  LOD %1 (%2): %3 triangles\n")
                    .arg(map.value("level").toInt())
                    .arg(map.value("label").toString())
                    .arg(map.value("triangles").toInt());
            }
            cliWrite(output);
        }
        return 0;
    }

    // ---- remove ----
    if (removeMode) {
        MeshLodController::instance()->removeLods();

        QString outPath = outputPath.isEmpty() ? inputPath : outputPath;
        QFileInfo outFi(outPath);
        auto* node = entity->getParentSceneNode();

        if (MeshImporterExporter::exporter(node, outFi.absoluteFilePath(),
                                           formatForExtension(outPath)) != 0) {
            SentryReporter::captureMessage(
                QString("CLI lod: remove export failed (.%1)").arg(outFi.suffix()), "error");
            err() << "Error: Export failed." << Qt::endl;
            return 1;
        }

        cliWrite(QString("LOD levels removed. Saved: %1\n").arg(outFi.fileName()));
        return 0;
    }

    // ---- generate (--count N or --auto) ----
    // `--auto` always uses Ogre's auto-config path (count + distances
    // chosen by Ogre's heuristic) — meshoptimizer is invoked only when
    // the caller asked for explicit counts/reductions.
    const auto algoEnum = (algo == "meshopt")
        ? MeshLodController::Algorithm::Meshopt
        : MeshLodController::Algorithm::Ogre;
    if (autoMode) {
        MeshLodController::instance()->generateAutoLods();
    } else {
        lodCount = std::max(1, std::min(lodCount, 4));
        MeshLodController::instance()->generateLods(lodCount, reductions, algoEnum);
    }

    const unsigned int totalLods = mesh->getNumLodLevels();
    if (totalLods <= 1) {
        SentryReporter::captureMessage(
            QString("CLI lod: generation produced no levels (.%1)").arg(fi.suffix()), "error");
        err() << "Error: LOD generation produced no levels." << Qt::endl;
        return 1;
    }

    // Determine output naming
    QString outBaseName, outSuffix, outDir;
    if (outputPath.isEmpty()) {
        outDir      = fi.absolutePath();
        outBaseName = fi.completeBaseName();
        outSuffix   = fi.suffix();
    } else {
        QFileInfo outFi(outputPath);
        outDir      = outFi.absolutePath();
        outBaseName = outFi.completeBaseName();
        outSuffix   = outFi.suffix().isEmpty() ? fi.suffix() : outFi.suffix();
    }

    // Export each reduced LOD level as a separate file.
    // Temporarily swap each submesh's indexData with its LOD face list,
    // export, then restore — identical to MeshLodController::doExportLods.
    //
    // Also temporarily clear the `qtme.faces.<i>` n-gon bindings on the
    // mesh: when an FBX carries a cached EditableMesh ngon layer (set
    // up by quad-migration #326), FBXExporter prefers it over
    // SubMesh::indexData, which would silently emit the base mesh on
    // every LOD level. Save the bindings, erase them, export, restore.
    Ogre::SceneNode* sn = entity->getParentSceneNode();
    const unsigned int numSubs = mesh->getNumSubMeshes();
    int exported = 0;

    auto& userBindings = mesh->getUserObjectBindings();
    std::vector<Ogre::Any> savedNgon(numSubs);
    for (unsigned int s = 0; s < numSubs; ++s) {
        const std::string key = std::string("qtme.faces.") + std::to_string(s);
        savedNgon[s] = userBindings.getUserAny(key);
        userBindings.eraseUserAny(key);
    }

    for (unsigned int lod = 1; lod < totalLods; ++lod) {
        std::vector<Ogre::IndexData*> savedIndex(numSubs, nullptr);

        for (unsigned int s = 0; s < numSubs; ++s) {
            Ogre::SubMesh* sub = mesh->getSubMesh(s);
            savedIndex[s] = sub->indexData;
            if ((lod - 1) < sub->mLodFaceList.size())
                sub->indexData = sub->mLodFaceList[lod - 1];
        }

        const QString outPath = QDir(outDir).filePath(
            QString("%1_lod%2.%3").arg(outBaseName).arg(lod).arg(outSuffix));
        if (MeshImporterExporter::exporter(sn, outPath, formatForExtension(outPath),
                                           /*stripAnimations=*/true) == 0)
            ++exported;

        for (unsigned int s = 0; s < numSubs; ++s)
            mesh->getSubMesh(s)->indexData = savedIndex[s];
    }

    // Restore the cached n-gon bindings now that all LOD exports are
    // done — keeps the live in-memory mesh consistent with how it was
    // loaded (matters for tests that re-use the mesh in-process).
    for (unsigned int s = 0; s < numSubs; ++s) {
        if (!savedNgon[s].has_value()) continue;
        userBindings.setUserAny(
            std::string("qtme.faces.") + std::to_string(s), savedNgon[s]);
    }

    if (exported == 0) {
        SentryReporter::captureMessage(
            QString("CLI lod: all exports failed (.%1)").arg(fi.suffix()), "error");
        err() << "Error: Failed to export LOD files." << Qt::endl;
        return 1;
    }

    QString report = QString("Generated %1 LOD level(s) from %2:\n")
        .arg(totalLods - 1).arg(fi.fileName());
    for (unsigned int lod = 1; lod < totalLods; ++lod)
        report += QString("  LOD %1: %2_lod%3.%4\n").arg(lod).arg(outBaseName).arg(lod).arg(outSuffix);
    cliWrite(report);

    return 0;
}

int CLIPipeline::cmdPose(int argc, char* argv[])
{
    // Two modes:
    //   pose <file> --animation <name> --time <t> -o <output>
    //   pose <file> --animation <name> --count N -o <pattern>
    //     (skeleton-anim frame export — pre-existing path)
    //
    //   pose <library.poselib> --library list [--json]
    //     (list pose names in a `.poselib` sidecar JSON, no mesh
    //     load needed — added with D-Project. Future modes will
    //     extend this with --library apply <name> -o out.fbx
    //     once the round-trip exporter lands.)
    QString filePath, outputPath, animName;
    QString libraryOp;          // "list" or "apply"
    QString libraryApplyName;   // pose name (apply only)
    QString libraryPath;        // sidecar path (apply only; in list mode the positional is the lib)
    bool libraryMode = false;
    bool jsonOutput = false;
    float time = -1.0f;
    int count = 0;

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "pose" || arg == "--cli") continue;
        if (arg == "--animation" && i + 1 < argc) {
            animName = QString(argv[++i]);
            continue;
        }
        if (arg == "--time" && i + 1 < argc) {
            time = QString(argv[++i]).toFloat();
            continue;
        }
        if (arg == "--count" && i + 1 < argc) {
            count = QString(argv[++i]).toInt();
            continue;
        }
        if (arg == "--library" && i + 1 < argc) {
            libraryMode = true;
            libraryOp = QString(argv[++i]);
            continue;
        }
        if (arg == "--apply" && i + 1 < argc) {
            libraryApplyName = QString(argv[++i]);
            continue;
        }
        if (arg == "--lib" && i + 1 < argc) {
            libraryPath = QString(argv[++i]);
            continue;
        }
        if (arg == "--json") { jsonOutput = true; continue; }
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputPath = QString(argv[++i]);
            continue;
        }
        if (!arg.startsWith("-") && filePath.isEmpty()) {
            filePath = arg;
            continue;
        }
    }

    if (libraryMode && libraryOp == QStringLiteral("apply")) {
        // Apply mode: positional is the MESH file, --lib is the
        // sidecar, --apply names the pose, -o is the output mesh.
        //   qtmesh pose <mesh> --library apply --lib <lib.poselib>
        //                      --apply <name> -o <out>
        if (filePath.isEmpty()) {
            err() << "Error: No input mesh specified." << Qt::endl;
            err() << "Usage: qtmesh pose <mesh> --library apply --lib <lib.poselib> --apply <name> -o <out>" << Qt::endl;
            return 2;
        }
        if (libraryPath.isEmpty()) {
            err() << "Error: --lib <library.poselib> is required for --library apply." << Qt::endl;
            return 2;
        }
        if (libraryApplyName.isEmpty()) {
            err() << "Error: --apply <pose-name> is required for --library apply." << Qt::endl;
            return 2;
        }
        if (outputPath.isEmpty()) {
            err() << "Error: -o <output> is required for --library apply." << Qt::endl;
            return 2;
        }
        QFileInfo meshFi(filePath);
        QFileInfo libFi(libraryPath);
        if (!meshFi.exists()) {
            err() << "Error: Mesh file not found: " << filePath << Qt::endl;
            return 1;
        }
        if (!libFi.exists()) {
            err() << "Error: Library file not found: " << libraryPath << Qt::endl;
            return 1;
        }

        if (!initOgreHeadless()) return 1;

        SentryReporter::addBreadcrumb("cli.pose",
            QString("Library apply '%1' on .%2").arg(libraryApplyName).arg(meshFi.suffix()));
        SentryReporter::addBreadcrumb("file.import",
            QString("Importing %1 for pose apply").arg(meshFi.absoluteFilePath()));

        MeshImporterExporter::importer({meshFi.absoluteFilePath()});
        auto& movables = Manager::getSingleton()->getEntities();
        Ogre::Entity* entity = nullptr;
        Ogre::Entity* firstAnyEntity = nullptr;
        // CodeRabbit Major on PR #606: prefer the first SKINNED
        // entity. Multi-entity imports often include an unskinned
        // helper (collision proxy, prop) first; if we picked it,
        // apply would fail with "no skeleton" even though a valid
        // rigged mesh loaded later in the scene. Track both so we
        // can give a precise error: "no entity at all" vs "found
        // entities but none skinned".
        for (auto* obj : movables) {
            if (!obj || obj->getMovableType() != "Entity") continue;
            auto* e = static_cast<Ogre::Entity*>(obj);
            if (!firstAnyEntity) firstAnyEntity = e;
            if (e->hasSkeleton()) {
                entity = e;
                break;
            }
        }
        if (!firstAnyEntity) {
            err() << "Error: Failed to load mesh: " << filePath << Qt::endl;
            return 1;
        }
        if (!entity) {
            err() << "Error: Loaded mesh has no skinned entity — cannot apply a pose." << Qt::endl;
            return 1;
        }

        auto* lib = PoseLibrary::instance();
        if (!lib->loadPoseLibrary(entity, libFi.absoluteFilePath())) {
            err() << "Error: Failed to load pose library: " << libraryPath << Qt::endl;
            return 1;
        }
        if (!lib->hasPose(entity, libraryApplyName)) {
            err() << "Error: Pose '" << libraryApplyName
                  << "' not found in library." << Qt::endl;
            err() << "Available poses:" << Qt::endl;
            for (const QString& n : lib->listPoses(entity))
                err() << "  " << n << Qt::endl;
            return 1;
        }
        if (!lib->applyPose(entity, libraryApplyName)) {
            err() << "Error: Failed to apply pose '" << libraryApplyName << "'." << Qt::endl;
            return 1;
        }

        // Export with skeleton in posed state. exportCurrentPose
        // is the same path the --animation/--time mode uses; for
        // FBX/glTF it preserves the skeleton, for STL/OBJ it
        // bakes the posed mesh down to triangles.
        QFileInfo outFi(outputPath);
        SentryReporter::addBreadcrumb("file.export",
            QString("Exporting posed mesh to %1").arg(outFi.absoluteFilePath()));
        const int result = MeshImporterExporter::exportCurrentPose(entity, outFi.absoluteFilePath());
        if (result != 0) {
            err() << "Error: Export failed: " << outputPath << Qt::endl;
            return 1;
        }
        cliWrite(QStringLiteral("Wrote %1\n").arg(outFi.absoluteFilePath()));
        return 0;
    }

    if (libraryMode) {
        // Library mode: filePath is the .poselib sidecar, not a
        // mesh. The PoseLibrary singleton needs an entity to key
        // poses against; we use a temporary "CLI pose-list anchor"
        // entity for this — no skeleton, just an anchor.
        if (libraryOp != QStringLiteral("list")) {
            err() << "Error: --library supports 'list' or 'apply'." << Qt::endl;
            return 2;
        }
        if (filePath.isEmpty()) {
            err() << "Error: No input file specified." << Qt::endl;
            err() << "Usage: qtmesh pose <library.poselib> --library list [--json]" << Qt::endl;
            return 2;
        }
        QFileInfo libFi(filePath);
        if (!libFi.exists()) {
            err() << "Error: File not found: " << filePath << Qt::endl;
            return 1;
        }
        // Read JSON directly — we don't need an Ogre scene at all.
        QFile f(filePath);
        if (!f.open(QIODevice::ReadOnly)) {
            err() << "Error: Cannot open " << filePath << Qt::endl;
            return 1;
        }
        const QByteArray bytes = f.readAll();
        f.close();
        QJsonParseError pe{};
        const QJsonDocument doc = QJsonDocument::fromJson(bytes, &pe);
        if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
            err() << "Error: malformed JSON in " << filePath << Qt::endl;
            return 1;
        }
        const QJsonObject root = doc.object();
        if (root.value("schema").toString() != QStringLiteral("qtmesheditor.poselib.v1")) {
            err() << "Error: schema mismatch in " << filePath << Qt::endl;
            return 1;
        }
        // Validate `poses` is actually an array — a schema-matching
        // file with `poses` missing or non-array would otherwise
        // silently report "No poses in library" with exit 0,
        // masking corruption (Codex P2 on PR #604, same bug class
        // as the loadPoseLibrary fix in #603).
        const QJsonValue posesV = root.value("poses");
        if (!posesV.isArray()) {
            err() << "Error: malformed 'poses' field in " << filePath << Qt::endl;
            return 1;
        }
        const QJsonArray poses = posesV.toArray();
        QStringList names;
        for (const QJsonValue& v : poses) {
            const QString n = v.toObject().value("name").toString();
            if (!n.isEmpty()) names << n;
        }

        SentryReporter::addBreadcrumb("cli.pose",
            QString("Library list .%1 (%2 poses)").arg(libFi.suffix()).arg(names.size()));

        if (jsonOutput) {
            QJsonArray arr;
            for (const QString& n : names) arr.append(n);
            QJsonObject out;
            out["file"]  = filePath;
            out["count"] = static_cast<int>(names.size());
            out["poses"] = arr;
            cliWrite(QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Indented)));
        } else {
            if (names.isEmpty()) {
                cliWrite(QStringLiteral("No poses in library.\n"));
            } else {
                cliWrite(QStringLiteral("Poses (%1):\n").arg(names.size()));
                for (const QString& n : names)
                    cliWrite(QStringLiteral("  %1\n").arg(n));
            }
        }
        return 0;
    }

    if (filePath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh pose <file> --animation <name> --time <t> -o <output>" << Qt::endl;
        err() << "       qtmesh pose <file> --animation <name> --count N -o <pattern>" << Qt::endl;
        return 2;
    }

    if (animName.isEmpty()) {
        err() << "Error: --animation <name> is required." << Qt::endl;
        return 2;
    }

    if (outputPath.isEmpty()) {
        err() << "Error: -o <output> is required." << Qt::endl;
        return 2;
    }

    if (time < 0.0f && count <= 0) {
        err() << "Error: Specify --time <t> or --count <N>." << Qt::endl;
        return 2;
    }

    QFileInfo fi(filePath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << filePath << Qt::endl;
        return 1;
    }

    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb("cli.pose", QString("Pose export .%1 anim=%2")
        .arg(fi.suffix(), animName));

    MeshImporterExporter::importer({fi.absoluteFilePath()});

    auto& entities = Manager::getSingleton()->getEntities();
    if (entities.isEmpty()) {
        SentryReporter::captureMessage(QString("CLI pose: import failed (.%1)").arg(fi.suffix()), "error");
        err() << "Error: Failed to load file: " << filePath << Qt::endl;
        return 1;
    }

    Ogre::Entity* entity = entities.first();
    if (!entity->hasSkeleton()) {
        err() << "Error: File has no skeleton — cannot export pose." << Qt::endl;
        return 1;
    }

    // Find the animation
    auto* animStates = entity->getAllAnimationStates();
    if (!animStates || !animStates->hasAnimationState(animName.toStdString())) {
        err() << "Error: Animation '" << animName << "' not found." << Qt::endl;
        err() << "Available animations:" << Qt::endl;
        Ogre::SkeletonPtr skel = entity->getMesh()->getSkeleton();
        if (skel) {
            for (unsigned short ai = 0; ai < skel->getNumAnimations(); ++ai)
                err() << "  " << QString::fromStdString(skel->getAnimation(ai)->getName()) << Qt::endl;
        }
        return 1;
    }

    auto* animState = animStates->getAnimationState(animName.toStdString());
    float animLength = animState->getLength();

    if (count > 0 && outputPath.contains('%')) {
        // The pattern is passed to snprintf: reject anything but one integer
        // conversion (a "%s" would read a pointer that was never passed).
        QString patternError;
        if (!validateTurntableSequencePattern(outputPath, &patternError)) {
            err() << "Error: " << patternError << Qt::endl;
            return 1;
        }
    }
    if (count > 0) {
        // Export multiple evenly-spaced frames
        int exported = 0;
        for (int f = 0; f < count; ++f) {
            float t = (count == 1) ? 0.0f : (animLength * f / (count - 1));

            // Enable animation at the desired time
            animState->setEnabled(true);
            animState->setTimePosition(t);

            // Build output path with frame number substitution
            // Support printf-style patterns like pose_%02d.stl
            QString framePath;
            if (outputPath.contains('%')) {
                // printf-style pattern: user input, validated before the loop.
                framePath = formatTurntableFramePath(outputPath, f);
            } else {
                // Insert frame number before extension
                QFileInfo outFi(outputPath);
                framePath = QString("%1/%2_%3.%4")
                    .arg(outFi.path(), outFi.completeBaseName())
                    .arg(f, 2, 10, QChar('0'))
                    .arg(outFi.suffix());
            }

            int result = MeshImporterExporter::exportCurrentPose(entity, framePath);
            if (result == 0) {
                ++exported;
                cliWrite(QString("Exported frame %1/%2 (t=%3s): %4\n")
                    .arg(f + 1).arg(count)
                    .arg(t, 0, 'f', 3)
                    .arg(QFileInfo(framePath).fileName()));
            } else {
                err() << "Error: Failed to export frame " << (f + 1) << Qt::endl;
            }

            animState->setEnabled(false);
        }

        if (exported == 0) {
            err() << "Error: All frame exports failed." << Qt::endl;
            return 1;
        }

        SentryReporter::captureTelemetryEvent(QStringLiteral("animation.exported"), QJsonObject{
            {QStringLiteral("source_surface"), QStringLiteral("cli")},
            {QStringLiteral("output_format"), SentryReporter::extensionOnly(outputPath)},
            {QStringLiteral("frame_count"), exported},
            {QStringLiteral("success"), true}
        });
        return 0;

    } else {
        // Export single frame at specified time
        animState->setEnabled(true);
        animState->setTimePosition(time);

        int result = MeshImporterExporter::exportCurrentPose(entity, outputPath);
        animState->setEnabled(false);

        if (result != 0) {
            SentryReporter::captureMessage(
                QString("CLI pose: export failed (.%1)").arg(fi.suffix()), "error");
            err() << "Error: Export failed." << Qt::endl;
            return 1;
        }

        SentryReporter::captureTelemetryEvent(QStringLiteral("animation.exported"), QJsonObject{
            {QStringLiteral("source_surface"), QStringLiteral("cli")},
            {QStringLiteral("output_format"), SentryReporter::extensionOnly(outputPath)},
            {QStringLiteral("frame_count"), 1},
            {QStringLiteral("success"), true}
        });
        cliWrite(QString("Exported pose (t=%1s): %2\n")
            .arg(time, 0, 'f', 3)
            .arg(QFileInfo(outputPath).fileName()));
        return 0;
    }
}

int CLIPipeline::cmdTurntable(int argc, char* argv[])
{
    // turntable <file> -o <output> [--frames N] [--size WxH] [--width W] [--height H]
    //                     [--columns C] [--axis y|x|z] [--elevation deg] [--camera-height deg]
    //                     [--animation NAME [--orbit]] [--at SECONDS] [--json]
    QString inputPath, outputPath;
    int frameCount = 12;
    int width = 512;
    int height = 512;
    int columns = 0;
    float elevation = 20.0f;
    bool jsonOutput = false;
    TurntableAxis axis = TurntableAxis::Y;
    QString animationName;          // #936: sample a clip over time
    bool orbitWithAnimation = false;   // #936: combine rotation + animation
    float atSeconds = -1.0f;           // #936: single posed frame, normal orbit
    bool studioLighting = false;       // #933: three-point studio preset

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "turntable" || arg == "--cli")
            continue;
        if (arg == "--json") {
            jsonOutput = true;
            continue;
        }
        if (arg == "-o" && i + 1 < argc) {
            outputPath = QString(argv[++i]);
            continue;
        }
        if (arg == "--frames" && i + 1 < argc) {
            if (!parseCliInt(QString(argv[++i]), &frameCount)) {
                err() << "Error: Invalid value for --frames." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--columns" && i + 1 < argc) {
            if (!parseCliInt(QString(argv[++i]), &columns)) {
                err() << "Error: Invalid value for --columns." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--width" && i + 1 < argc) {
            if (!parseCliInt(QString(argv[++i]), &width)) {
                err() << "Error: Invalid value for --width." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--height" && i + 1 < argc) {
            if (!parseCliInt(QString(argv[++i]), &height)) {
                err() << "Error: Invalid value for --height." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--size" && i + 1 < argc) {
            const QString sizeArg = QString(argv[++i]);
            const int xPos = sizeArg.indexOf(QLatin1Char('x'));
            if (xPos > 0) {
                if (!parseCliInt(sizeArg.left(xPos), &width) || !parseCliInt(sizeArg.mid(xPos + 1), &height)) {
                    err() << "Error: Invalid value for --size (expected WxH)." << Qt::endl;
                    return 2;
                }
            } else if (!parseCliInt(sizeArg, &width)) {
                err() << "Error: Invalid value for --size." << Qt::endl;
                return 2;
            } else {
                height = width;
            }
            continue;
        }
        if (arg == "--elevation" && i + 1 < argc) {
            if (!parseCliFloat(QString(argv[++i]), &elevation)) {
                err() << "Error: Invalid value for --elevation." << Qt::endl;
                return 2;
            }
            continue;
        }
        if ((arg == "--camera-height" || arg == "--camera_height") && i + 1 < argc) {
            if (!parseCliFloat(QString(argv[++i]), &elevation)) {
                err() << "Error: Invalid value for --camera-height." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--axis" && i + 1 < argc) {
            TurntableAxis parsed = TurntableAxis::Y;
            if (!ModelTurntableRenderer::parseAxis(QString(argv[++i]), &parsed)) {
                err() << "Error: --axis must be y, x, or z." << Qt::endl;
                return 2;
            }
            axis = parsed;
            continue;
        }
        if (arg == "--animation") {
            // A missing value must be a usage error — silently falling through
            // would render the static pose and still return success.
            if (i + 1 >= argc || QString(argv[i + 1]).startsWith(QLatin1Char('-'))) {
                err() << "Error: --animation requires an animation name." << Qt::endl;
                return 2;
            }
            animationName = QString(argv[++i]);
            continue;
        }
        if (arg == "--orbit") {
            orbitWithAnimation = true;
            continue;
        }
        if (arg == "--studio") {
            studioLighting = true;
            continue;
        }
        if (arg == "--at") {
            bool atOk = i + 1 < argc;
            if (atOk) {
                ++i;
                atOk = parseCliFloat(QString(argv[i]), &atSeconds) && !(atSeconds < 0.0f);
            }
            if (!atOk) {
                err() << "Error: --at requires a time in seconds (>= 0)." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (!arg.startsWith(QLatin1Char('-')) && inputPath.isEmpty()) {
            inputPath = arg;
            continue;
        }
    }

    if (inputPath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh turntable <file> -o <output> [--frames N] [--size WxH]" << Qt::endl;
        return 2;
    }
    if (outputPath.isEmpty()) {
        err() << "Error: Output path required (-o)." << Qt::endl;
        err() << "Usage: qtmesh turntable <file> -o <output.png> [--frames N]" << Qt::endl;
        return 2;
    }

    const bool sequenceOutput = turntableUsesFrameSequencePattern(outputPath);
    if (sequenceOutput) {
        QString patternError;
        if (!validateTurntableSequencePattern(outputPath, &patternError)) {
            err() << "Error: " << patternError << Qt::endl;
            return 2;
        }
    }

    QFileInfo fi(inputPath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << inputPath << Qt::endl;
        return 1;
    }

    if (!initOgreHeadless())
        return 1;

    SentryReporter::addBreadcrumb("cli.turntable",
                                  QString("Turntable .%1 frames=%2").arg(fi.suffix()).arg(frameCount));
    SentryReporter::addBreadcrumb("file.import", fi.absoluteFilePath());

    MeshImporterExporter::importer({fi.absoluteFilePath()});

    QList<Ogre::Entity *> entityList;
    for (auto *obj : Manager::getSingleton()->getEntities()) {
        if (obj && obj->getMovableType() == "Entity")
            entityList.append(static_cast<Ogre::Entity *>(obj));
    }
    if (entityList.isEmpty()) {
        SentryReporter::captureMessage(QString("CLI turntable: import failed (.%1)").arg(fi.suffix()),
                                       "error");
        err() << "Error: Failed to load file: " << inputPath << Qt::endl;
        return 1;
    }

    TurntableOptions options;
    options.width = width;
    options.height = height;
    options.frameCount = qBound(1, frameCount, 360);
    options.axis = axis;
    options.elevationDegrees = elevation;
    options.animationName = animationName;       // #936
    options.orbitWithAnimation = orbitWithAnimation;
    options.atSeconds = atSeconds;
    options.studio = studioLighting;             // #933

    QList<QImage> frames;
    QString renderError;
    if (!ModelTurntableRenderer::renderToImages(entityList, options, &frames, &renderError)) {
        ModelTurntableRenderer::shutdown();
        err() << "Error: " << renderError << Qt::endl;
        return 1;
    }

    QStringList writtenPaths;

    if (sequenceOutput) {
        for (int f = 0; f < frames.size(); ++f) {
            const QString framePath = formatTurntableFramePath(outputPath, f);
            if (!frames.at(f).save(framePath)) {
                ModelTurntableRenderer::shutdown();
                err() << "Error: Failed to write " << framePath << Qt::endl;
                return 1;
            }
            writtenPaths << framePath;
        }
    } else if (frames.size() == 1) {
        if (!frames.first().save(outputPath)) {
            ModelTurntableRenderer::shutdown();
            err() << "Error: Failed to write " << outputPath << Qt::endl;
            return 1;
        }
        writtenPaths << outputPath;
    } else {
        const QImage sheet = ModelTurntableRenderer::composeSpriteSheet(frames, columns);
        if (sheet.isNull() || !sheet.save(outputPath)) {
            ModelTurntableRenderer::shutdown();
            err() << "Error: Failed to write sprite sheet " << outputPath << Qt::endl;
            return 1;
        }
        writtenPaths << outputPath;
    }

    ModelTurntableRenderer::shutdown();

    for (const QString& written : writtenPaths)
        SentryReporter::addBreadcrumb("file.export", written);

    if (jsonOutput) {
        QJsonObject root;
        root["input"] = fi.absoluteFilePath();
        root["frames"] = frames.size();
        root["width"] = width;
        root["height"] = height;
        root["elevation"] = elevation;
        root["axis"] = axis == TurntableAxis::X ? "x" : axis == TurntableAxis::Z ? "z" : "y";
        root["sequence"] = sequenceOutput;
        QJsonArray paths;
        for (const QString &p : writtenPaths)
            paths.append(p);
        root["outputs"] = paths;
        cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)) + "\n");
    } else {
        if (sequenceOutput) {
            cliWrite(QString("Wrote %1 turntable frame(s) to %2\n")
                         .arg(writtenPaths.size())
                         .arg(QFileInfo(outputPath).absolutePath()));
        } else if (frames.size() == 1) {
            cliWrite(QString("Wrote turntable PNG: %1\n").arg(QFileInfo(outputPath).fileName()));
        } else {
            cliWrite(QString("Wrote turntable sprite sheet (%1 frames): %2\n")
                         .arg(frames.size())
                         .arg(QFileInfo(outputPath).fileName()));
        }
    }

    return 0;
}

int CLIPipeline::cmdIsometric(int argc, char* argv[])
{
    IsometricCliParams params;
    if (const int parseRc = parseIsometricCliArgs(argc, argv, &params); parseRc != 0)
        return parseRc;

    const QFileInfo fi(params.inputPath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << params.inputPath << Qt::endl;
        return 1;
    }

    if (!initOgreHeadless())
        return 1;

    SentryReporter::addBreadcrumb("ui.action",
                                  QString("Isometric .%1 dirs=%2 frames=%3 anim=%4")
                                      .arg(fi.suffix())
                                      .arg(params.directionCount)
                                      .arg(params.frameCount)
                                      .arg(params.animationName.isEmpty() ? QStringLiteral("static")
                                                                            : params.animationName));
    SentryReporter::addBreadcrumb("file.import", fi.absoluteFilePath());

    MeshImporterExporter::importer({fi.absoluteFilePath()});

    QList<Ogre::Entity *> entityList;
    for (auto *obj : Manager::getSingleton()->getEntities()) {
        if (obj && obj->getMovableType() == "Entity")
            entityList.append(static_cast<Ogre::Entity *>(obj));
    }
    if (entityList.isEmpty()) {
        SentryReporter::captureMessage(QString("CLI isometric: import failed (.%1)").arg(fi.suffix()),
                                       "error");
        err() << "Error: Failed to load file: " << params.inputPath << Qt::endl;
        return 1;
    }

    Ogre::Entity *animatedEntity = nullptr;
    if (!params.animationName.isEmpty()) {
        animatedEntity =
            ModelIsometricRenderer::findEntityWithAnimation(entityList, params.animationName);
        if (!animatedEntity) {
            err() << "Error: --animation requires a skinned mesh with clip '" << params.animationName
                  << "'." << Qt::endl;
            err() << "Available animations:" << Qt::endl;
            err() << ModelIsometricRenderer::formatAvailableAnimations(entityList);
            return 1;
        }
    }

    IsometricOptions options;
    options.width = params.width;
    options.height = params.height;
    options.elevationDegrees = params.elevation;
    options.directionCount = qBound(1, params.directionCount, 64);
    options.startAzimuthDegrees = params.startAzimuth;
    options.cameraDistance = params.cameraDistance;
    options.cameraPadding = params.cameraPadding;

    QList<QList<QImage>> grid;
    if (QString renderError;
        !ModelIsometricRenderer::renderToGrid(entityList, animatedEntity, params.animationName,
                                              params.frameCount, options, &grid, &renderError)) {
        ModelIsometricRenderer::shutdown();
        err() << "Error: " << renderError << Qt::endl;
        if (renderError.contains(QStringLiteral("not found"))) {
            err() << "Available animations:" << Qt::endl;
            err() << ModelIsometricRenderer::formatAvailableAnimations(entityList);
        }
        return 1;
    }

    const QImage sheet = ModelIsometricRenderer::composeDirectionGrid(grid);
    if (sheet.isNull() || !sheet.save(params.outputPath)) {
        ModelIsometricRenderer::shutdown();
        err() << "Error: Failed to write isometric sprite sheet " << params.outputPath << Qt::endl;
        return 1;
    }

    ModelIsometricRenderer::shutdown();
    SentryReporter::addBreadcrumb("file.export", QFileInfo(params.outputPath).absoluteFilePath());

    const int dirs = static_cast<int>(grid.size());
    const int frames = dirs > 0 ? static_cast<int>(grid.first().size()) : 0;

    if (params.jsonOutput) {
        QJsonObject root;
        root["input"] = fi.absoluteFilePath();
        root["output"] = QFileInfo(params.outputPath).absoluteFilePath();
        root["directions"] = dirs;
        root["frames"] = frames;
        root["cellWidth"] = params.width;
        root["cellHeight"] = params.height;
        if (params.width == params.height)
            root["resolution"] = params.width;
        root["sheetWidth"] = sheet.width();
        root["sheetHeight"] = sheet.height();
        root["elevation"] = params.elevation;
        root["startAzimuth"] = params.startAzimuth;
        if (params.cameraDistance > 0.0f)
            root["cameraDistance"] = params.cameraDistance;
        else
            root["cameraPadding"] = params.cameraPadding;
        root["directionOrder"] = ModelIsometricRenderer::directionOrderConvention();
        if (!params.animationName.isEmpty())
            root["animation"] = params.animationName;
        cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)) + "\n");
    } else {
        cliWrite(QString("Wrote isometric sprite sheet (%1 directions × %2 frames): %3\n")
                     .arg(dirs)
                     .arg(frames)
                     .arg(QFileInfo(params.outputPath).fileName()));
    }

    return 0;
}

namespace {

bool parseEnvTintHex(const QString& hex, QColor& out)
{
    if (hex.isEmpty())
        return false;
    const QColor c(hex);
    if (!c.isValid())
        return false;
    out = c;
    return true;
}

void applyEnvParamsToEntityMaterials(const QList<Ogre::Entity*>& entities,
                                     float intensity,
                                     bool hasIntensity,
                                     const QColor& tint,
                                     bool hasTint)
{
    if (!hasIntensity && !hasTint)
        return;

    QSet<QString> touched;
    for (auto* ent : entities) {
        if (!ent)
            continue;
        for (unsigned short i = 0; i < ent->getNumSubEntities(); ++i) {
            Ogre::SubEntity* sub = ent->getSubEntity(i);
            Ogre::MaterialPtr mat = sub->getMaterial();
            if (!mat)
                continue;
            const QString matName = QString::fromStdString(mat->getName());
            if (touched.contains(matName))
                continue;
            touched.insert(matName);
            if (mat->getNumTechniques() == 0)
                continue;
            Ogre::Technique* tech = mat->getTechnique(0);
            if (!tech || tech->getNumPasses() == 0)
                continue;
            RTShaderHelper::wirePbrSlotsForFFP(mat.get());
            mat->compile(false);
            mat->load();
            if (mat->getNumTechniques() == 0 || mat->getTechnique(0)->getNumPasses() == 0)
                continue;
            Ogre::Pass* pass = mat->getTechnique(0)->getPass(0);
            if (hasIntensity)
                RTShaderHelper::setPbrEnvIntensity(pass, intensity);
            if (hasTint) {
                RTShaderHelper::setPbrEnvTint(
                    pass, Ogre::ColourValue(tint.redF(), tint.greenF(), tint.blueF()));
            }
        }
    }
}

QString serializeMaterialWithEnv(Ogre::MaterialPtr mat, float intensity, const QColor& tint)
{
    if (!mat)
        return {};
    const std::string matName = mat->getName();
    Ogre::MaterialSerializer ms;
    ms.queueForExport(mat, false, false, matName);
    QString text = QString::fromStdString(ms.getQueuedAsString());
    return HdrMaterialScript::injectEnvironmentLines(text, intensity, tint);
}

bool writeTextFile(const QString& path, const QString& text)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    f.write(text.toUtf8());
    return true;
}

QString readTextFileOrEmpty(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    return QString::fromUtf8(f.readAll());
}

bool writeEnvironmentSidecar(const QFileInfo& outFi, const QString& envPath)
{
    if (envPath.isEmpty())
        return true;
    QJsonObject root;
    root[QStringLiteral("environment")] = envPath;
    QFile f(outFi.absoluteDir().filePath(outFi.completeBaseName() + QStringLiteral(".hdr-env.json")));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}

} // namespace

int CLIPipeline::cmdMaterialPreview(const QString& inputPath, const QString& outputPath,
                                    const QString& presetId, const QString& toggleSpec,
                                    bool listOnly, int width, int height)
{
    if (listOnly) {
        QString out;
        for (const auto& p : MaterialPreview::allPresets())
            out += QStringLiteral("%1\t%2\t%3\n").arg(p.id, p.label, p.description);
        cliWrite(out);
        return 0;
    }
    if (inputPath.isEmpty() || outputPath.isEmpty()) {
        err() << "Usage: qtmesh material <file> --preview-apply <preset> -o <preview.png>" << Qt::endl;
        err() << "       qtmesh material <file> --preview-toggle \"pass:0=off,tus:0.1=off\" -o <preview.png>" << Qt::endl;
        err() << "       qtmesh material --preview-list-presets" << Qt::endl;
        return 2;
    }
    if (!outputPath.endsWith(QLatin1String(".png"), Qt::CaseInsensitive)) {
        err() << "Error: the preview output must be a .png (it is an image, never the model)." << Qt::endl;
        return 2;
    }
    // Validate everything BEFORE importing: a typo must not cost a model load.
    MaterialPreview::Preset preset;
    if (!presetId.isEmpty() && !MaterialPreview::findPreset(presetId, preset)) {
        err() << "Error: unknown preview preset '" << presetId << "'. Available:" << Qt::endl;
        for (const auto& p : MaterialPreview::allPresets()) err() << "  " << p.id << Qt::endl;
        return 2;
    }
    QVector<MaterialPreview::SpecOp> ops;
    QString specError;
    if (!toggleSpec.isEmpty() && !MaterialPreview::parseSpec(toggleSpec, ops, &specError)) {
        err() << "Error: --preview-toggle: " << specError << Qt::endl;
        return 2;
    }
    QFileInfo fi(inputPath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << inputPath << Qt::endl;
        return 1;
    }
    if (!initOgreHeadless()) return 1;
    SentryReporter::addBreadcrumb("ai.tool_call",
        QStringLiteral("CLI material --preview preset=%1 toggles=%2").arg(presetId, toggleSpec));
    SentryReporter::addBreadcrumb("file.import", fi.absoluteFilePath());
    MeshImporterExporter::importer({fi.absoluteFilePath()});

    QList<Ogre::Entity*> entities;
    for (auto* obj : Manager::getSingleton()->getEntities())
        if (obj && obj->getMovableType() == "Entity") entities.append(static_cast<Ogre::Entity*>(obj));
    if (entities.isEmpty()) {
        err() << "Error: Failed to load file: " << inputPath << Qt::endl;
        return 1;
    }

    auto* state = MaterialPreviewState::instance();
    QStringList materials;
    for (auto* e : entities)
        for (const QString& m : MaterialPreviewPaintLink::materialsOf(e))
            if (!materials.contains(m)) materials << m;

    // The preset goes first, the explicit toggles on top (the MCP order).
    if (!presetId.isEmpty())
        for (const QString& m : materials) state->applyPreset(m, presetId);
    int applied = 0;
    for (const auto& op : ops) {
        bool any = false;
        for (const QString& m : materials)
            any = (op.isPass ? state->setPassEnabled(m, op.pass, op.enabled)
                             : state->setTextureUnitEnabled(m, op.pass, op.unit, op.enabled)) || any;
        if (!any) {
            err() << "Error: " << (op.isPass ? QStringLiteral("pass:%1").arg(op.pass)
                                              : QStringLiteral("tus:%1.%2").arg(op.pass).arg(op.unit))
                  << " does not exist on any material of this model (or the unit cannot be swapped)." << Qt::endl;
            return 1;
        }
        ++applied;
    }

    TurntableOptions options;
    options.width = qBound(64, width, 4096);
    options.height = qBound(64, height, 4096);
    options.frameCount = 1;
    options.studio = true;
    QList<QImage> frames;
    QString renderError;
    if (!ModelTurntableRenderer::renderToImages(entities, options, &frames, &renderError)
        || frames.isEmpty()) {
        ModelTurntableRenderer::shutdown();
        err() << "Error: " << (renderError.isEmpty() ? QStringLiteral("render failed") : renderError) << Qt::endl;
        return 1;
    }
    ModelTurntableRenderer::shutdown();
    if (!frames.first().save(outputPath)) {
        err() << "Error: Failed to write " << outputPath << Qt::endl;
        return 1;
    }
    SentryReporter::addBreadcrumb("file.export", outputPath);
    cliWrite(QStringLiteral("Wrote preview PNG: %1 (%2 material(s), preset=%3, toggles=%4)\n")
                 .arg(QFileInfo(outputPath).fileName()).arg(materials.size())
                 .arg(presetId.isEmpty() ? QStringLiteral("-") : presetId).arg(applied));
    return 0;
}

int CLIPipeline::cmdMaterial(int argc, char* argv[])
{
    // Parse:
    //   material <file> --preset <name> [-o <output>]
    //   material <file> --env <path-or-bundled-name> [--env-intensity N] [--env-tint "#rrggbb"]
    //   material <file> --generate-texture <prompt> [--model <name>]
    //                   [--controlnet <path>] [--controlnet-strength <0..1>]
    //                   [--width N] [--height N] [-o <output>]
    //   material <file> --list-presets
    //   material --list-presets
    QString inputPath, outputPath, presetName;
    QString envName;
    bool hasEnvIntensity = false;
    float envIntensity = HdrMaterialScript::kDefaultEnvIntensity;
    QString envTintHex;
    bool hasEnvTint = false;
    QString genPrompt, sdModel, controlNetPath;
    double controlStrength = 0.9;
    int genWidth = 512, genHeight = 512;
    bool listPresets = false;
    // #617: non-destructive material preview render.
    bool previewList = false, previewSeen = false;
    QString previewPreset, previewToggle;
    // #406: LLM-assisted material authoring from a natural-language prompt.
    QString describePrompt, llmModel;
    // #404 PBR map synthesis from a diffuse texture.
    QString pbrAlbedo;
    QString photoDepthSrc;   // #1018: photo -> monocular depth map
    bool depthLetterbox = false;
    // #1017: LaMa texture inpainting (shares --texture as the input image).
    bool inpaint = false;
    QString inpaintMask;
    int inpaintDilatePx = -1;   // <0 = keep TextureInpaint's default
    bool generatePbr = false;
    int pbrTileSize = 256;
    bool pbrNoNormal = false, pbrNoRoughness = false, pbrNoHeight = false;
    // #405 Real-ESRGAN upscaling (shares --texture as the input).
    int upscaleFactor = 0;
    // Epic #743: stylized-shader tunables (--tunable key=value, repeatable)
    // and --list-tunables <preset>.
    QStringList tunableArgs;
    QString listTunablesPreset;

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "material" || arg == "--cli") continue;
        if (arg == "--list-presets") { listPresets = true; continue; }
        if (arg == "--tunable" || arg == "--list-tunables") {
            // a trailing option must not be skipped silently (the command would
            // then default its output to the input and overwrite it)
            if (i + 1 >= argc || QString(argv[i + 1]).isEmpty()) {
                err() << "Error: " << arg << " needs a value." << Qt::endl;
                return 2;
            }
            if (arg == "--tunable") tunableArgs << QString(argv[i + 1]);
            else listTunablesPreset = QString(argv[i + 1]);
            ++i;
            continue;
        }
        if (arg == "--preview-list-presets") { previewList = true; continue; }
        if (arg == "--preview-apply" || arg == "--preview-toggle") {
            // A preview option without a value must not fall through to the ordinary
            // material path, which would default its output to the input model.
            if (i + 1 >= argc) {
                err() << "Error: " << arg << " needs a value." << Qt::endl;
                return 2;
            }
            (arg == "--preview-apply" ? previewPreset : previewToggle) = QString(argv[++i]);
            previewSeen = true;
            continue;
        }
        if (arg == "--preset" && i + 1 < argc) {
            presetName = QString(argv[++i]);
            continue;
        }
        if (arg == "--env" && i + 1 < argc) {
            envName = QString(argv[++i]);
            continue;
        }
        if (arg == "--env-intensity" && i + 1 < argc) {
            bool ok = false;
            envIntensity = QString(argv[++i]).toFloat(&ok);
            if (!ok) {
                err() << "Error: --env-intensity must be a number." << Qt::endl;
                return 2;
            }
            hasEnvIntensity = true;
            continue;
        }
        if (arg == "--env-tint" && i + 1 < argc) {
            envTintHex = QString(argv[++i]);
            hasEnvTint = true;
            continue;
        }
        if (arg == "--generate-texture" && i + 1 < argc) {
            genPrompt = QString(argv[++i]);
            continue;
        }
        if (arg == "--describe" && i + 1 < argc) {
            describePrompt = QString(argv[++i]);
            continue;
        }
        if (arg == "--generate-pbr") { generatePbr = true; continue; }
        if (arg == "--photo-depth" && i + 1 < argc) {   // #1018
            photoDepthSrc = QString(argv[++i]);
            continue;
        }
        if (arg == "--depth-letterbox") { depthLetterbox = true; continue; }
        if (arg == "--inpaint") { inpaint = true; continue; }   // #1017
        if (arg == "--mask" && i + 1 < argc) {
            inpaintMask = QString(argv[++i]);
            continue;
        }
        if (arg == "--mask-dilate" && i + 1 < argc) {
            bool mdOk = false;
            inpaintDilatePx = QString(argv[++i]).toInt(&mdOk);
            if (!mdOk || inpaintDilatePx < 0) {
                err() << "Error: --mask-dilate must be a non-negative integer."
                      << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--upscale" && i + 1 < argc) {
            bool usOk = false;
            upscaleFactor = QString(argv[++i]).toInt(&usOk);
            if (!usOk) {
                err() << "Error: --upscale must be an integer (2 or 4)." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--texture" && i + 1 < argc) {
            pbrAlbedo = QString(argv[++i]);
            continue;
        }
        if (arg == "--tile-size" && i + 1 < argc) {
            bool tsOk = false;
            pbrTileSize = QString(argv[++i]).toInt(&tsOk);
            if (!tsOk) {
                err() << "Error: --tile-size must be an integer." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--no-normal")    { pbrNoNormal = true; continue; }
        if (arg == "--no-roughness") { pbrNoRoughness = true; continue; }
        if (arg == "--no-height")    { pbrNoHeight = true; continue; }
        if (arg == "--model" && i + 1 < argc) {
            sdModel = QString(argv[++i]);
            continue;
        }
        if (arg == "--controlnet" && i + 1 < argc) {
            controlNetPath = QString(argv[++i]);
            continue;
        }
        if (arg == "--controlnet-strength" && i + 1 < argc) {
            controlStrength = QString(argv[++i]).toDouble();
            continue;
        }
        if (arg == "--width" && i + 1 < argc) {
            genWidth = QString(argv[++i]).toInt();
            continue;
        }
        if (arg == "--height" && i + 1 < argc) {
            genHeight = QString(argv[++i]).toInt();
            continue;
        }
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputPath = QString(argv[++i]);
            continue;
        }
        if (!arg.startsWith("-") && inputPath.isEmpty()) {
            inputPath = arg;
            continue;
        }
    }

    // Preview options are a PNG-only request: reject them next to anything that
    // would export the model (those paths default their output to the input).
    if (previewList || previewSeen) {
        if (previewSeen && !previewList && previewPreset.isEmpty() && previewToggle.isEmpty()) {
            err() << "Error: --preview-apply / --preview-toggle need a non-empty value." << Qt::endl;
            return 2;
        }
        if (!photoDepthSrc.isEmpty() || inpaint || !inpaintMask.isEmpty() || upscaleFactor != 0
            || generatePbr || !genPrompt.isEmpty() || !describePrompt.isEmpty() || !presetName.isEmpty()
            || listPresets || !envName.isEmpty() || hasEnvIntensity || hasEnvTint) {
            err() << "Error: --preview-* cannot be combined with other material operations "
                     "(they only write a preview PNG)." << Qt::endl;
            return 2;
        }
    }

    // Depth-conditioned mesh-aware texture generation (issue #403). Distinct
    // enough (async SD worker, model loading, depth RTT) to live in its own
    // helper; presets continue below.
    // #1018: monocular depth from a PHOTO (Depth-Anything-V2-Small).
    if (!photoDepthSrc.isEmpty()) {
        return cmdMaterialPhotoDepth(photoDepthSrc, outputPath, depthLetterbox);
    }

    // #1017: LaMa texture inpainting (--texture + --mask in, -o out).
    if (inpaint || !inpaintMask.isEmpty()) {
        return cmdMaterialInpaint(pbrAlbedo, inpaintMask, outputPath,
                                  inpaintDilatePx);
    }

    // #405: Real-ESRGAN texture upscaling (--texture in, -o out).
    if (upscaleFactor != 0) {
        return cmdMaterialUpscale(pbrAlbedo, outputPath, upscaleFactor);
    }

    // #404: PBR map synthesis (normal/roughness/height) from a diffuse via ONNX.
    if (generatePbr) {
        return cmdMaterialGeneratePbr(pbrAlbedo, inputPath, outputPath,
                                      pbrTileSize, !pbrNoNormal,
                                      !pbrNoRoughness, !pbrNoHeight);
    }

    if (!genPrompt.isEmpty()) {
        return cmdMaterialGenerateTexture(inputPath, outputPath, genPrompt,
                                          sdModel, controlNetPath,
                                          controlStrength, genWidth, genHeight);
    }

    // #406: LLM-assisted material from a natural-language description. --model
    // selects the GGUF model (shared flag with the SD path; harmless overlap
    // since the two are never used together in one invocation).
    if (!describePrompt.isEmpty()) {
        llmModel = sdModel;
        return cmdMaterialDescribe(inputPath, outputPath, describePrompt, llmModel);
    }

    if (previewList || !previewPreset.isEmpty() || !previewToggle.isEmpty()) {
        return cmdMaterialPreview(inputPath, outputPath, previewPreset, previewToggle, previewList,
                                  genWidth, genHeight);
    }

    auto* lib = MaterialPresetLibrary::instance();
    const QStringList names = lib->presetNames();

    // --list-presets is a standalone op: dump names and exit.
    if (listPresets) {
        QString out;
        for (const QString& n : names) out += n + "\n";
        cliWrite(out);
        return 0;
    }

    // --list-tunables <preset>: key TAB kind TAB range TAB value TAB label.
    if (!listTunablesPreset.isEmpty()) {
        if (!lib->isStylized(listTunablesPreset)) {
            err() << "Error: '" << listTunablesPreset << "' is not a stylized preset." << Qt::endl;
            return 2;
        }
        if (!initOgreHeadless()) return 1;
        QString out;
        for (const QVariant& v : lib->presetTunables(listTunablesPreset)) {
            const QVariantMap m = v.toMap();
            const bool colour = m["isColour"].toBool();
            out += QStringLiteral("%1\t%2\t%3\t%4\t%5\n")
                       .arg(m["key"].toString(), colour ? QStringLiteral("colour") : QStringLiteral("number"),
                            colour ? QStringLiteral("#rrggbb")
                                   : QStringLiteral("%1..%2").arg(m["min"].toDouble()).arg(m["max"].toDouble()),
                            m["value"].toString(), m["label"].toString());
        }
        cliWrite(out);
        return 0;
    }

    // Validate --tunable up front (a typo must not cost a model load).
    QList<QPair<QString, QString>> tunables;
    if (!tunableArgs.isEmpty()) {
        if (presetName.isEmpty() || !lib->isStylized(presetName)) {
            err() << "Error: --tunable needs --preset <stylized preset> "
                     "(see: qtmesh material --list-presets)." << Qt::endl;
            return 2;
        }
        QStringList validKeys;
        for (const QVariant& v : lib->presetTunables(presetName)) validKeys << v.toMap()["key"].toString();
        for (const QString& t : tunableArgs) {
            const int eq = t.indexOf('=');
            if (eq <= 0 || !validKeys.contains(t.left(eq))) {
                err() << "Error: --tunable expects key=value with a key of '" << presetName
                      << "' (valid: " << validKeys.join(", ") << ")." << Qt::endl;
                return 2;
            }
            tunables.append({t.left(eq), t.mid(eq + 1)});
        }
    }

    const bool hasHdrMaterialOps = !envName.isEmpty() || hasEnvIntensity || hasEnvTint;

    if (inputPath.isEmpty() || (presetName.isEmpty() && !hasHdrMaterialOps)) {
        err() << "Error: Missing required arguments." << Qt::endl;
        err() << "Usage: qtmesh material <file> --preset <name> [-o <output>]" << Qt::endl;
        err() << "       qtmesh material <file> --env <path-or-name> [--env-intensity N]"
                 " [--env-tint \"#rrggbb\"] [-o <output>]" << Qt::endl;
        err() << "       qtmesh material <file> --describe \"<description>\" [--model <name>] [-o <output>]" << Qt::endl;
        err() << "       qtmesh material --list-presets" << Qt::endl;
        return 2;
    }

    if (hasEnvIntensity
        && (envIntensity < HdrMaterialScript::kMinEnvIntensity
            || envIntensity > HdrMaterialScript::kMaxEnvIntensity)) {
        err() << "Error: --env-intensity must be in ["
              << HdrMaterialScript::kMinEnvIntensity << ", "
              << HdrMaterialScript::kMaxEnvIntensity << "]." << Qt::endl;
        return 2;
    }

    QColor envTint;
    if (hasEnvTint && !parseEnvTintHex(envTintHex, envTint)) {
        err() << "Error: Invalid --env-tint color (use #rrggbb or a QColor name)." << Qt::endl;
        return 2;
    }

    if (!presetName.isEmpty() && !names.contains(presetName)) {
        err() << "Error: Unknown preset '" << presetName << "'." << Qt::endl;
        err() << "Available presets:" << Qt::endl;
        for (const QString& n : names)
            err() << "  " << n << Qt::endl;
        return 2;
    }

    QFileInfo fi(inputPath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << inputPath << Qt::endl;
        return 1;
    }

    if (outputPath.isEmpty()) outputPath = inputPath;
    QFileInfo outFi(outputPath);

    if (!initOgreHeadless()) return 1;

    if (!envName.isEmpty()) {
        auto* hdrMgr = HDREnvironmentManager::getSingletonPtr();
        if (hdrMgr)
            hdrMgr->setBackgroundIblPrecomputeEnabled(false);
        if (!hdrMgr || !hdrMgr->loadEnvironment(envName)) {
            err() << "Error: Failed to load environment '" << envName << "'." << Qt::endl;
            return 1;
        }
    }

    SentryReporter::addBreadcrumb("cli.material",
        QString("Apply %1 to .%2 -> .%3")
            .arg(presetName.isEmpty() ? QStringLiteral("HDR env/material") : QStringLiteral("preset '%1'").arg(presetName),
                  fi.suffix(), outFi.suffix()));
    SentryReporter::addBreadcrumb("file.import",
        QString("Importing file %1").arg(fi.absoluteFilePath()));

    MeshImporterExporter::importer({fi.absoluteFilePath()});

    auto& entities = Manager::getSingleton()->getEntities();
    if (entities.isEmpty()) {
        SentryReporter::captureMessage(
            QString("CLI material: import failed (.%1)").arg(fi.suffix()), "error");
        err() << "Error: Failed to load file: " << inputPath << Qt::endl;
        return 1;
    }

    // Select all loaded entities so applyPreset finds them.
    // Manager::getEntities() returns all attached objects including
    // ManualObjects; check the movable type before casting to avoid
    // a crash on non-Entity items.
    auto* sel = SelectionSet::getSingleton();
    int selectedEntityCount = 0;
    for (auto* obj : entities) {
        if (!obj || obj->getMovableType() != "Entity")
            continue;
        sel->append(obj);
        ++selectedEntityCount;
    }
    if (selectedEntityCount == 0) {
        err() << "Error: No Ogre Entity objects found in imported scene." << Qt::endl;
        return 1;
    }

    if (!presetName.isEmpty())
        lib->applyPreset(presetName);
    for (const auto& kv : tunables) {
        if (!lib->setPresetTunable(presetName, kv.first, kv.second)) {
            err() << "Error: invalid value '" << kv.second << "' for tunable '" << kv.first << "'." << Qt::endl;
            return 2;
        }
    }

    // A stylized preset renders through GLSL programs that no model format can
    // carry, so asking for a .png writes a rendered preview instead of a model.
    if (!presetName.isEmpty() && lib->isStylized(presetName)
        && outputPath.endsWith(QLatin1String(".png"), Qt::CaseInsensitive)) {
        QList<Ogre::Entity*> renderEntities;
        for (auto* obj : entities)
            if (obj && obj->getMovableType() == "Entity")
                renderEntities.append(static_cast<Ogre::Entity*>(obj));
        TurntableOptions ropts;
        ropts.width = qBound(64, genWidth, 4096);
        ropts.height = qBound(64, genHeight, 4096);
        ropts.frameCount = 1;
        ropts.studio = true;
        QList<QImage> frames;
        QString renderError;
        const bool rendered = ModelTurntableRenderer::renderToImages(renderEntities, ropts, &frames, &renderError)
                              && !frames.isEmpty();
        ModelTurntableRenderer::shutdown();
        if (!rendered || !frames.first().save(outputPath)) {
            err() << "Error: " << (renderError.isEmpty() ? QStringLiteral("render failed") : renderError) << Qt::endl;
            return 1;
        }
        SentryReporter::addBreadcrumb("file.export", outputPath);
        cliWrite(QStringLiteral("Wrote stylized preview PNG: %1 (preset=%2)\n")
                     .arg(QFileInfo(outputPath).fileName(), presetName));
        return 0;
    }

    auto* matMgr = Ogre::MaterialManager::getSingletonPtr();
    if (!presetName.isEmpty() && matMgr && (hasEnvIntensity || hasEnvTint)) {
        const std::string presetMatName = ("Preset/" + presetName).toStdString();
        if (matMgr->resourceExists(presetMatName)) {
            Ogre::MaterialPtr presetMat = matMgr->getByName(presetMatName);
            if (presetMat && presetMat->getNumTechniques() > 0
                && presetMat->getTechnique(0)->getNumPasses() > 0) {
                RTShaderHelper::wirePbrSlotsForFFP(presetMat.get());
                presetMat->compile(false);
                presetMat->load();
                if (presetMat->getNumTechniques() > 0
                    && presetMat->getTechnique(0)->getNumPasses() > 0) {
                    Ogre::Pass* pass = presetMat->getTechnique(0)->getPass(0);
                    if (hasEnvIntensity)
                        RTShaderHelper::setPbrEnvIntensity(pass, envIntensity);
                    if (hasEnvTint) {
                        RTShaderHelper::setPbrEnvTint(
                            pass,
                            Ogre::ColourValue(envTint.redF(), envTint.greenF(), envTint.blueF()));
                    }
                }
            }
        }
    } else if (hasEnvIntensity || hasEnvTint) {
        applyEnvParamsToEntityMaterials(entities, envIntensity, hasEnvIntensity, envTint, hasEnvTint);
    }

    Ogre::Entity* entity = entities.first();
    Ogre::SceneNode* node = entity->getParentSceneNode();

    SentryReporter::addBreadcrumb("file.export",
        QString("Exporting file %1").arg(outFi.absoluteFilePath()));

    int result = MeshImporterExporter::exporter(node, outFi.absoluteFilePath(),
                                                formatForExtension(outputPath));
    if (result != 0) {
        SentryReporter::captureMessage(
            QString("CLI material: export failed (.%1)").arg(outFi.suffix()), "error");
        err() << "Error: Export failed." << Qt::endl;
        return 1;
    }

    // Write a sidecar .material file alongside the output mesh so that
    // engines/tools that expect Ogre material scripts can pick up the preset
    // or per-material IBL tuning. Sidecar generation is part of the core
    // feature contract — failures here propagate as a non-zero exit code.
    if (!presetName.isEmpty()) {
        const std::string matName = ("Preset/" + presetName).toStdString();
        if (!matMgr || !matMgr->resourceExists(matName)) {
            err() << "Error: Material resource not found for sidecar export: "
                  << QString::fromStdString(matName) << Qt::endl;
            return 1;
        }
        Ogre::MaterialPtr mat = matMgr->getByName(matName);
        if (!mat) {
            err() << "Error: Failed to resolve material for sidecar export: "
                  << QString::fromStdString(matName) << Qt::endl;
            return 1;
        }
        Ogre::Pass* pass = mat->getTechnique(0)->getPass(0);
        const Ogre::ColourValue tintCv = RTShaderHelper::pbrEnvTint(pass);
        const QColor sidecarTint = QColor::fromRgbF(tintCv.r, tintCv.g, tintCv.b);
        const QString matText =
            serializeMaterialWithEnv(mat, RTShaderHelper::pbrEnvIntensity(pass), sidecarTint);

        const QString sidecarPath = QDir(outFi.absolutePath())
            .filePath(outFi.completeBaseName() + ".material");
        if (!writeTextFile(sidecarPath, matText)) {
            err() << "Error: Failed to write material sidecar: " << sidecarPath << Qt::endl;
            return 1;
        }
        SentryReporter::addBreadcrumb("file.export",
            QString("Wrote material sidecar %1").arg(sidecarPath));
    } else if (hasEnvIntensity || hasEnvTint) {
        const QString sidecarPath =
            outFi.absoluteDir().filePath(outFi.completeBaseName() + QStringLiteral(".material"));
        QString script;
        if (QFile::exists(sidecarPath))
            script = readTextFileOrEmpty(sidecarPath);
        if (script.trimmed().isEmpty()) {
            for (auto* ent : entities) {
                if (!ent)
                    continue;
                for (unsigned short i = 0; i < ent->getNumSubEntities(); ++i) {
                    Ogre::MaterialPtr mat = ent->getSubEntity(i)->getMaterial();
                    if (!mat)
                        continue;
                    script += serializeMaterialWithEnv(
                        mat,
                        hasEnvIntensity ? envIntensity : HdrMaterialScript::kDefaultEnvIntensity,
                        hasEnvTint ? envTint : QColor::fromRgbF(1., 1., 1.));
                    script += QLatin1Char('\n');
                }
            }
        } else {
            script = HdrMaterialScript::injectEnvironmentLines(
                script,
                hasEnvIntensity ? envIntensity : HdrMaterialScript::kDefaultEnvIntensity,
                hasEnvTint ? envTint : QColor::fromRgbF(1., 1., 1.));
        }
        if (script.trimmed().isEmpty()) {
            err() << "Error: No material sidecar content to update." << Qt::endl;
            return 1;
        }
        if (!writeTextFile(sidecarPath, script)) {
            err() << "Error: Failed to write material sidecar: " << sidecarPath << Qt::endl;
            return 1;
        }
        SentryReporter::addBreadcrumb(QStringLiteral("file.export"),
                                      QStringLiteral("Wrote material sidecar %1").arg(sidecarPath));
    }

    if (!envName.isEmpty()) {
        if (!writeEnvironmentSidecar(
                outFi, HDREnvironmentManager::getSingletonPtr()->currentEnvironment())) {
            err() << "Error: Failed to write HDR environment sidecar." << Qt::endl;
            return 1;
        }
    }

    QString summary;
    if (!presetName.isEmpty()) {
        summary = QString("Applied preset '%1' to %2 (%3 entit%4). Saved: %5\n")
                      .arg(presetName)
                      .arg(fi.fileName())
                      .arg(selectedEntityCount)
                      .arg(selectedEntityCount == 1 ? "y" : "ies")
                      .arg(outFi.fileName());
    } else {
        summary = QString("Applied HDR material settings to %1 (%2 entit%3). Saved: %4\n")
                      .arg(fi.fileName())
                      .arg(selectedEntityCount)
                      .arg(selectedEntityCount == 1 ? "y" : "ies")
                      .arg(outFi.fileName());
    }
    if (!envName.isEmpty()) {
        summary += QString("Environment: %1\n")
                       .arg(HDREnvironmentManager::getSingletonPtr()->currentEnvironment());
    }
    cliWrite(summary);

    return 0;
}

int CLIPipeline::cmdMaterialGenerateTexture(const QString& inputPath,
                                            QString outputPath,
                                            const QString& prompt,
                                            const QString& modelName,
                                            QString controlNetPath,
                                            double controlStrength,
                                            int width, int height)
{
#ifndef ENABLE_STABLE_DIFFUSION
    Q_UNUSED(inputPath); Q_UNUSED(outputPath); Q_UNUSED(prompt);
    Q_UNUSED(modelName); Q_UNUSED(controlNetPath); Q_UNUSED(controlStrength);
    Q_UNUSED(width); Q_UNUSED(height);
    err() << "Error: this build was compiled without AI texture generation "
             "(rebuild with -DENABLE_STABLE_DIFFUSION=ON)." << Qt::endl;
    return 1;
#else
    if (inputPath.isEmpty()) {
        err() << "Error: missing <file> for --generate-texture." << Qt::endl;
        return 2;
    }
    if (width < 64 || width > 2048 || height < 64 || height > 2048) {
        err() << "Error: --width/--height must be between 64 and 2048." << Qt::endl;
        return 2;
    }
    controlStrength = std::clamp(controlStrength, 0.0, 1.0);

    QFileInfo fi(inputPath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << inputPath << Qt::endl;
        return 1;
    }
    if (outputPath.isEmpty()) outputPath = inputPath;
    const QFileInfo outFi(outputPath);

    if (!controlNetPath.isEmpty() && !QFileInfo(controlNetPath).isFile()) {
        err() << "Error: ControlNet model not found: " << controlNetPath << Qt::endl;
        return 1;
    }

    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.mesh_texture"),
        QStringLiteral("CLI generate-texture .%1 strength=%2 size=%3x%4")
            .arg(fi.suffix()).arg(controlStrength).arg(width).arg(height));

    MeshImporterExporter::importer({fi.absoluteFilePath()});
    auto& entities = Manager::getSingleton()->getEntities();
    Ogre::Entity* entity = nullptr;
    for (auto* obj : entities) {
        if (obj && obj->getMovableType() == "Entity") {
            entity = static_cast<Ogre::Entity*>(obj);
            break;
        }
    }
    if (!entity || !entity->getMesh()) {
        err() << "Error: Failed to load a mesh from: " << inputPath << Qt::endl;
        return 1;
    }

    SDManager* sd = SDManager::instance();
    if (!sd) {
        err() << "Error: AI texture generation unavailable." << Qt::endl;
        return 1;
    }

    // Resolve and load a base SD model synchronously. --model overrides;
    // otherwise fall back to the last-used / first available model.
    sd->scanForModels();
    QString chosenModel = modelName;
    if (chosenModel.isEmpty()) chosenModel = sd->lastModelName();
    if (chosenModel.isEmpty()) {
        const QStringList avail = sd->availableModels();
        if (!avail.isEmpty()) chosenModel = avail.first();
    }
    if (chosenModel.isEmpty()) {
        err() << "Error: no SD model found in the models directory ("
              << sd->modelsDirectory() << "). Place a .safetensors/.ckpt/.gguf "
                 "base model there or pass --model." << Qt::endl;
        return 1;
    }
    if (!sd->isModelLoaded() || sd->currentModelName() != chosenModel) {
        QEventLoop loadLoop;
        bool loadOk = false;
        QString loadErr;
        QObject::connect(sd, &SDManager::modelLoadCompleted, &loadLoop,
            [&](const QString&) { loadOk = true; loadLoop.quit(); });
        QObject::connect(sd, &SDManager::modelLoadError, &loadLoop,
            [&](const QString& e) { loadErr = e; loadLoop.quit(); });
        sd->loadModel(chosenModel);
        loadLoop.exec();
        if (!loadOk) {
            err() << "Error: failed to load SD model '" << chosenModel << "': "
                  << loadErr << Qt::endl;
            return 1;
        }
    }

    // Render the depth map from the front view (same path GUI/MCP use).
    QString depthErr;
    const int depthSize = std::max(width, height);
    const QImage depth = MeshDepthRenderer::renderDepthMap(entity, depthSize, &depthErr);
    if (depth.isNull()) {
        err() << "Error: depth render failed: " << depthErr << Qt::endl;
        return 1;
    }

    // Auto-discover an SD1.5 depth ControlNet if none was given (same heuristic
    // as the MCP tool); missing one degrades to plain txt2img.
    if (controlNetPath.isEmpty()) {
        QDir d(sd->modelsDirectory());
        const QStringList files = d.entryList(
            QStringList() << "*.safetensors" << "*.ckpt", QDir::Files);
        auto isSdxl = [](const QString& l) {
            return l.contains("sdxl") || l.contains("xl_")
                || l.contains("-xl") || l.contains("_xl"); };
        QString fallback;
        for (const QString& f : files) {
            const QString l = f.toLower();
            if (!(l.contains("control") && l.contains("depth")) || isSdxl(l))
                continue;
            if (l.contains("sd15") || l.contains("sd_15") || l.contains("v11")) {
                controlNetPath = d.filePath(f); break;
            }
            if (fallback.isEmpty()) fallback = d.filePath(f);
        }
        if (controlNetPath.isEmpty()) controlNetPath = fallback;
    }

    // Drive generation synchronously: write to a deterministic file next to the
    // output mesh so the result is easy to find and re-bind.
    const QString texName = outFi.completeBaseName() + "_ai.png";
    QEventLoop genLoop;
    QString genPath, genErr;
    QObject::connect(sd, &SDManager::generationCompleted, &genLoop,
        [&](const QString& p) { genPath = p; genLoop.quit(); });
    QObject::connect(sd, &SDManager::generationError, &genLoop,
        [&](const QString& e) { genErr = e; genLoop.quit(); });
    QObject::connect(sd, &SDManager::generationStopped, &genLoop,
        [&]() { genErr = QStringLiteral("generation stopped"); genLoop.quit(); });

    sd->generateMeshTexture(prompt, depth, controlNetPath,
                            static_cast<float>(controlStrength), texName,
                            width, height);
    genLoop.exec();

    if (genPath.isEmpty() || !QFileInfo::exists(genPath)) {
        err() << "Error: texture generation failed: "
              << (genErr.isEmpty() ? QStringLiteral("no output produced") : genErr)
              << Qt::endl;
        return 1;
    }

    // Copy the generated PNG next to the output mesh and bind it as the diffuse
    // texture on every submesh, so the exported asset references a local file.
    const QString localTex = QDir(outFi.absolutePath()).filePath(texName);
    if (QFileInfo(genPath).absoluteFilePath() != QFileInfo(localTex).absoluteFilePath()) {
        QFile::remove(localTex);
        QFile::copy(genPath, localTex);
    }
    Ogre::ResourceGroupManager::getSingleton().addResourceLocation(
        outFi.absolutePath().toStdString(), "FileSystem",
        Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);

    int boundCount = 0;
    for (unsigned int s = 0; s < entity->getNumSubEntities(); ++s) {
        Ogre::SubEntity* sub = entity->getSubEntity(s);
        const auto mat = sub ? sub->getMaterial() : Ogre::MaterialPtr();
        if (!mat || mat->getNumTechniques() == 0) continue;
        auto* pass = mat->getTechnique(0)->getNumPasses() > 0
            ? mat->getTechnique(0)->getPass(0) : nullptr;
        if (!pass) continue;
        Ogre::TextureUnitState* target = nullptr;
        for (unsigned short i = 0; i < pass->getNumTextureUnitStates(); ++i) {
            auto* tus = pass->getTextureUnitState(i);
            if (tus->getName() == "diffuse_map" || tus->getName() == "albedo") {
                target = tus; break;
            }
        }
        if (!target && pass->getNumTextureUnitStates() > 0)
            target = pass->getTextureUnitState(0);
        if (!target)
            target = pass->createTextureUnitState();
        target->setTextureName(texName.toStdString());
        ++boundCount;
    }

    Ogre::SceneNode* node = entity->getParentSceneNode();
    const int result = MeshImporterExporter::exporter(
        node, outFi.absoluteFilePath(), formatForExtension(outputPath));
    if (result != 0) {
        err() << "Error: Export failed." << Qt::endl;
        return 1;
    }

    cliWrite(QString("Generated mesh-aware texture for %1%2.\n"
                     "  texture: %3\n  bound to %4 submesh(es)\n  saved: %5\n")
        .arg(fi.fileName())
        .arg(controlNetPath.isEmpty()
                 ? QStringLiteral(" (no ControlNet — plain txt2img)")
                 : QStringLiteral(" (depth-conditioned via %1)")
                       .arg(QFileInfo(controlNetPath).fileName()))
        .arg(texName).arg(boundCount).arg(outFi.fileName()));
    return 0;
#endif
}

QString CLIPipeline::llmDescribeMaterialToEntity(Ogre::Entity* entity,
                                                 const QString& prompt,
                                                 const QString& modelName,
                                                 QString& error)
{
    error.clear();
    if (!entity || !entity->getMesh()) {
        error = QStringLiteral("no mesh to apply the material to");
        return {};
    }

    LLMManager* llm = LLMManager::instance();
    if (!llm) {
        error = QStringLiteral("local LLM unavailable in this build "
            "(rebuild with -DENABLE_LOCAL_LLM=ON).");
        return {};
    }

    // Resolve + load a GGUF model synchronously. modelName overrides; otherwise
    // fall back to last-used / first available (mirrors the SD texture path).
    llm->scanForModels();
    QString chosen = modelName;
    if (chosen.isEmpty()) chosen = llm->lastModelName();
    if (chosen.isEmpty()) {
        const QStringList avail = llm->availableModels();
        if (!avail.isEmpty()) chosen = avail.first();
    }
    if (chosen.isEmpty()) {
        error = QStringLiteral("no LLM model found in the models directory (%1). "
            "Download a GGUF model from AI Settings or pass --model.")
            .arg(llm->modelsDirectory());
        return {};
    }
    if (!llm->isModelLoaded() || llm->currentModelName() != chosen) {
        QEventLoop loadLoop;
        // `done` guards the case where loadModel() emits its result signal
        // SYNCHRONOUSLY (e.g. an explicit missing-model name fails validation
        // before returning) — quit() before exec() is a no-op, so we must skip
        // exec() entirely or the loop would block forever. A safety timeout
        // covers a worker that neither completes nor errors.
        bool done = false, loadOk = false;
        QString loadErr;
        QObject::connect(llm, &LLMManager::modelLoadCompleted, &loadLoop,
            [&](const QString&) { done = true; loadOk = true; loadLoop.quit(); });
        QObject::connect(llm, &LLMManager::modelLoadError, &loadLoop,
            [&](const QString& e) { done = true; loadErr = e; loadLoop.quit(); });
        llm->loadModel(chosen);
        if (!done) {
            QTimer::singleShot(180000, &loadLoop, [&]() {
                if (!done) { loadErr = QStringLiteral("timed out loading model"); loadLoop.quit(); }
            });
            loadLoop.exec();
        }
        if (!loadOk || !llm->isModelLoaded()) {
            error = QStringLiteral("failed to load LLM model '%1': %2")
                .arg(chosen, loadErr.isEmpty() ? QStringLiteral("unknown error") : loadErr);
            return {};
        }
    }

    // Drive material generation synchronously. generateMaterial guards against
    // an unloaded model itself and would emit generationError in that case —
    // possibly synchronously, so guard exec() with the same `done` flag.
    QEventLoop genLoop;
    bool genDone = false;
    QString script, genErr;
    QObject::connect(llm, &LLMManager::generationCompleted, &genLoop,
        [&](const QString& s) { genDone = true; script = s; genLoop.quit(); });
    QObject::connect(llm, &LLMManager::generationError, &genLoop,
        [&](const QString& e) { genDone = true; genErr = e; genLoop.quit(); });
    QObject::connect(llm, &LLMManager::generationStopped, &genLoop,
        [&]() { genDone = true; genErr = QStringLiteral("generation stopped"); genLoop.quit(); });

    llm->generateMaterial(prompt, QString(), QStringList());
    if (!genDone) {
        QTimer::singleShot(300000, &genLoop, [&]() {
            if (!genDone) { genErr = QStringLiteral("timed out generating material"); genLoop.quit(); }
        });
        genLoop.exec();
    }

    if (script.trimmed().isEmpty()) {
        error = genErr.isEmpty() ? QStringLiteral("LLM produced no material script")
                                 : genErr;
        return {};
    }

    // Strip markdown code fences the model may wrap the script in (same cleanup
    // the GUI's onLLMGenerationCompleted does before applying).
    QString cleaned = script.trimmed();
    if (cleaned.startsWith(QStringLiteral("```"))) {
        const int nl = cleaned.indexOf('\n');
        if (nl != -1) cleaned = cleaned.mid(nl + 1);
    }
    if (cleaned.endsWith(QStringLiteral("```")))
        cleaned = cleaned.left(cleaned.length() - 3);
    cleaned = cleaned.trimmed();

    // Extract the `material <name>` header, then REWRITE it to a unique name
    // before parsing. The LLM often emits a generic name ("material Material"),
    // which would otherwise collide with — and clobber — an unrelated material
    // already in the scene. Rewriting (rather than removing the existing
    // resource) keeps other scene materials intact.
    int nameStart = -1, nameLen = 0;
    QString origName;
    {
        const QRegularExpression re(QStringLiteral(R"(^\s*material\s+([^\s{]+))"),
                                    QRegularExpression::MultilineOption);
        const auto m = re.match(cleaned);
        if (m.hasMatch()) {
            origName  = m.captured(1).trimmed();
            nameStart = static_cast<int>(m.capturedStart(1));
            nameLen   = static_cast<int>(m.capturedLength(1));
        }
    }
    if (origName.isEmpty()) {
        error = QStringLiteral("generated script has no 'material <name>' header");
        return {};
    }
    const QString matName = QStringLiteral("%1_%2")
        .arg(origName, QUuid::createUuid().toString(QUuid::Id128));
    cleaned.replace(nameStart, nameLen, matName);

    // Parse the (now uniquely-named) script into Ogre's MaterialManager.
    try {
        auto& mm = Ogre::MaterialManager::getSingleton();
        const Ogre::String s = cleaned.toStdString();
        Ogre::DataStreamPtr ds(new Ogre::MemoryDataStream(
            (void*)s.c_str(), s.length() * sizeof(char)));
        mm.parseScript(ds, Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);

        Ogre::MaterialPtr mat = mm.getByName(matName.toStdString());
        if (!mat) {
            error = QStringLiteral("failed to parse generated material '%1'")
                .arg(matName);
            return {};
        }
        mat->compile();
        // Honor a pbr_workflow tag if the model emitted one (upgrade to
        // Cook-Torrance), matching the Material Editor's apply path.
        RTShaderHelper::applyPbrIfTagged(mat);

        const std::string stdName = matName.toStdString();
        for (unsigned int s2 = 0; s2 < entity->getNumSubEntities(); ++s2)
            entity->getSubEntity(s2)->setMaterialName(stdName);
        entity->setMaterialName(stdName);
    } catch (const Ogre::Exception& e) {
        error = QStringLiteral("Ogre error applying generated material: %1")
            .arg(e.what());
        return {};
    }

    return matName;
}

int CLIPipeline::cmdMaterialDescribe(const QString& inputPath,
                                     QString outputPath,
                                     const QString& prompt,
                                     const QString& modelName)
{
    if (inputPath.isEmpty()) {
        err() << "Error: missing <file> for --describe." << Qt::endl;
        return 2;
    }
    if (prompt.trimmed().isEmpty()) {
        err() << "Error: --describe requires a non-empty description." << Qt::endl;
        return 2;
    }
    QFileInfo fi(inputPath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << inputPath << Qt::endl;
        return 1;
    }
    if (outputPath.isEmpty()) outputPath = inputPath;
    const QFileInfo outFi(outputPath);

    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.describe_material"),
        QStringLiteral("CLI describe-material .%1 -> .%2")
            .arg(fi.suffix(), outFi.suffix()));
    SentryReporter::addBreadcrumb("file.import",
        QString("Importing file %1").arg(fi.absoluteFilePath()));

    MeshImporterExporter::importer({fi.absoluteFilePath()});
    auto& entities = Manager::getSingleton()->getEntities();
    Ogre::Entity* entity = nullptr;
    for (auto* obj : entities) {
        if (obj && obj->getMovableType() == "Entity") {
            entity = static_cast<Ogre::Entity*>(obj);
            break;
        }
    }
    if (!entity || !entity->getMesh()) {
        err() << "Error: Failed to load a mesh from: " << inputPath << Qt::endl;
        return 1;
    }

    QString error;
    const QString matName =
        llmDescribeMaterialToEntity(entity, prompt, modelName, error);
    if (matName.isEmpty()) {
        err() << "Error: " << error << Qt::endl;
        return 1;
    }

    Ogre::SceneNode* node = entity->getParentSceneNode();
    SentryReporter::addBreadcrumb("file.export",
        QString("Exporting file %1").arg(outFi.absoluteFilePath()));
    const int result = MeshImporterExporter::exporter(
        node, outFi.absoluteFilePath(), formatForExtension(outputPath));
    if (result != 0) {
        err() << "Error: Export failed." << Qt::endl;
        return 1;
    }

    // Persist the generated material next to the mesh (mirrors the preset
    // path). Without this an exported .mesh references `matName` with no
    // material definition on disk.
    QString sidecarPath;
    if (auto* matMgr = Ogre::MaterialManager::getSingletonPtr()) {
        const std::string matNameStd = matName.toStdString();
        Ogre::MaterialPtr mat = matMgr->resourceExists(matNameStd)
            ? matMgr->getByName(matNameStd) : Ogre::MaterialPtr();
        if (mat) {
            Ogre::MaterialSerializer ms;
            ms.queueForExport(mat, false, false, matNameStd);
            const QString matText = QString::fromStdString(ms.getQueuedAsString());
            sidecarPath = QDir(outFi.absolutePath())
                .filePath(outFi.completeBaseName() + ".material");
            QFile matFile(sidecarPath);
            if (matFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
                matFile.write(matText.toUtf8());
                matFile.close();
                SentryReporter::addBreadcrumb("file.export",
                    QString("Wrote material sidecar %1").arg(sidecarPath));
            } else {
                err() << "Error: Failed to write material sidecar: "
                      << sidecarPath << Qt::endl;
                return 1;
            }
        }
    }

    cliWrite(QString("Generated material from description for %1.\n"
                     "  prompt: \"%2\"\n  material: %3\n  saved: %4%5\n")
        .arg(fi.fileName(), prompt, matName, outFi.fileName(),
             sidecarPath.isEmpty()
                 ? QString()
                 : QStringLiteral(" (+ %1)").arg(QFileInfo(sidecarPath).fileName())));
    return 0;
}

int CLIPipeline::cmdMaterialGeneratePbr(const QString& albedoPath,
                                        const QString& meshPath,
                                        QString outputPath,
                                        int tileSize, bool wantNormal,
                                        bool wantRoughness, bool wantHeight)
{
#ifndef ENABLE_ONNX
    Q_UNUSED(albedoPath); Q_UNUSED(meshPath); Q_UNUSED(outputPath);
    Q_UNUSED(tileSize); Q_UNUSED(wantNormal); Q_UNUSED(wantRoughness);
    Q_UNUSED(wantHeight);
    err() << "Error: this build was compiled without AI PBR map synthesis "
             "(rebuild with -DENABLE_ONNX=ON)." << Qt::endl;
    return 1;
#else
    if (albedoPath.isEmpty()) {
        err() << "Error: --generate-pbr requires --texture <albedo.png>." << Qt::endl;
        return 2;
    }
    if (!QFileInfo::exists(albedoPath)) {
        err() << "Error: albedo not found: " << albedoPath << Qt::endl;
        return 1;
    }
    if (tileSize != 0 && (tileSize < 32 || tileSize > 4096)) {
        err() << "Error: --tile-size must be 0 (whole image) or between 32 and 4096." << Qt::endl;
        return 2;
    }

    SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.pbr_synth"),
        QStringLiteral("CLI generate-pbr from %1 (n=%2 r=%3 h=%4)")
            .arg(QFileInfo(albedoPath).fileName())
            .arg(wantNormal).arg(wantRoughness).arg(wantHeight));

    PbrMapSynth::Options opts;
    opts.generateNormal = wantNormal;
    opts.generateRoughness = wantRoughness;
    opts.generateHeight = wantHeight;
    opts.tileSize = tileSize;

    PbrMapSynthResult res =  // non-const: copyBeside() may relocate map paths
        AIAssistManager::instance()->synthesizePbrMaps(albedoPath, opts);
    if (!res.ok) {
        err() << "Error: PBR synthesis failed: "
              << (res.error.isEmpty() ? QStringLiteral("unknown error") : res.error)
              << Qt::endl;
        return 1;
    }

    // If no mesh was given, the maps + an optional .material sidecar are the
    // whole deliverable. Write a minimal sidecar referencing the generated maps.
    if (meshPath.isEmpty()) {
        cliWrite(QString("Generated PBR maps from %1:\n%2%3%4")
            .arg(QFileInfo(albedoPath).fileName())
            .arg(res.normalPath.isEmpty() ? QString()
                 : QStringLiteral("  normal:    %1\n").arg(QFileInfo(res.normalPath).fileName()))
            .arg(res.roughnessPath.isEmpty() ? QString()
                 : QStringLiteral("  roughness: %1\n").arg(QFileInfo(res.roughnessPath).fileName()))
            .arg(res.heightPath.isEmpty() ? QString()
                 : QStringLiteral("  height:    %1\n").arg(QFileInfo(res.heightPath).fileName())));
        return 0;
    }

    // Mesh target: import, bind maps into the canonical slice-E slots, export.
    const QFileInfo meshFi(meshPath);
    if (!meshFi.exists()) {
        err() << "Error: mesh not found: " << meshPath << Qt::endl;
        return 1;
    }
    if (outputPath.isEmpty()) outputPath = meshPath;
    const QFileInfo outFi(outputPath);

    if (!initOgreHeadless()) return 1;
    MeshImporterExporter::importer({meshFi.absoluteFilePath()});
    auto& entities = Manager::getSingleton()->getEntities();
    Ogre::Entity* entity = nullptr;
    for (auto* obj : entities) {
        if (obj && obj->getMovableType() == "Entity") {
            entity = static_cast<Ogre::Entity*>(obj); break;
        }
    }
    if (!entity) {
        err() << "Error: no mesh entity loaded from: " << meshPath << Qt::endl;
        return 1;
    }

    // The maps were written next to the ALBEDO; the bind below references them
    // by basename. When -o writes the mesh to a different directory, copy the
    // maps beside the output mesh so the exported material's texture refs
    // resolve next to it. (No-op when albedo dir == output dir.)
    const QString outDir = outFi.absolutePath();
    auto copyBeside = [&](QString& path) {
        if (path.isEmpty()) return;
        const QString dst = QDir(outDir).filePath(QFileInfo(path).fileName());
        if (QFileInfo(path).absoluteFilePath() != QFileInfo(dst).absoluteFilePath()) {
            QFile::remove(dst);
            if (QFile::copy(path, dst))
                path = dst;
        }
    };
    copyBeside(res.normalPath);
    copyBeside(res.roughnessPath);
    copyBeside(res.heightPath);

    // Register the output directory so the (now co-located) PNGs resolve by name.
    Ogre::ResourceGroupManager::getSingleton().addResourceLocation(
        outDir.toStdString(), "FileSystem",
        Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);

    auto bindSlot = [&](Ogre::Pass* pass, const char* slot, const QString& path) {
        if (path.isEmpty()) return;
        const std::string tex = QFileInfo(path).fileName().toStdString();
        Ogre::TextureUnitState* tus = nullptr;
        for (unsigned short i = 0; i < pass->getNumTextureUnitStates(); ++i)
            if (pass->getTextureUnitState(i)->getName() == slot) { tus = pass->getTextureUnitState(i); break; }
        if (!tus) { tus = pass->createTextureUnitState(); tus->setName(slot); }
        tus->setTextureName(tex);
    };

    int bound = 0;
    for (unsigned int s = 0; s < entity->getNumSubEntities(); ++s) {
        const auto mat = entity->getSubEntity(s)->getMaterial();
        if (!mat || mat->getNumTechniques() == 0) continue;
        auto* tech = mat->getTechnique(0);
        if (tech->getNumPasses() == 0) continue;
        auto* pass = tech->getPass(0);
        bindSlot(pass, "normal_map", res.normalPath);
        bindSlot(pass, "roughness",  res.roughnessPath);
        RTShaderHelper::wirePbrSlotsForFFP(mat.get());
        mat->compile();
        ++bound;
    }

    Ogre::SceneNode* node = entity->getParentSceneNode();
    if (MeshImporterExporter::exporter(node, outFi.absoluteFilePath(),
                                       formatForExtension(outputPath)) != 0) {
        err() << "Error: Export failed." << Qt::endl;
        return 1;
    }

    cliWrite(QString("Generated PBR maps from %1 and bound to %2 submesh(es).\n"
                     "  saved: %3\n")
        .arg(QFileInfo(albedoPath).fileName()).arg(bound).arg(outFi.fileName()));
    return 0;
#endif
}

int CLIPipeline::cmdMaterialPhotoDepth(const QString& srcPath,
                                       QString outputPath, bool letterbox)
{
    // #1018 (epic #818 C4): estimate a depth map from a PHOTO, for use as a
    // ControlNet conditioning image. Distinct from `MeshDepthRenderer`, which
    // renders depth from a mesh already in the scene; both emit the same
    // near=bright grayscale so either can feed the SD texture path.
    const QFileInfo fi(srcPath);
    if (!fi.exists()) {
        err() << "Error: " << srcPath << " not found." << Qt::endl;
        return 1;
    }
    // Honour EXIF orientation: a phone JPEG stores portrait rotation in
    // metadata only, and a plain QImage(path) reads the UNROTATED pixels — the
    // model would then estimate a sideways scene and the PNG we write carries
    // no metadata to compensate.
    QImageReader reader(srcPath);
    reader.setAutoTransform(true);
    const QImage photo = reader.read();
    if (photo.isNull()) {
        err() << "Error: could not read " << srcPath << " as an image ("
              << reader.errorString() << ")." << Qt::endl;
        return 1;
    }
    if (!PhotoDepth::isAvailable()) {
        err() << "Error: photo depth needs an ONNX build "
                 "(rebuild with -DENABLE_ONNX)." << Qt::endl;
        return 1;
    }
    QString why;
    const QString model = PhotoDepth::ensureModelBlocking(&why);
    if (model.isEmpty()) {
        err() << "Error: the Depth-Anything-V2-Small model is unavailable: "
              << (why.isEmpty() ? QStringLiteral("offline, or QTMESH_DEPTH_NO_DOWNLOAD is set") : why)
              << Qt::endl;
        return 1;
    }

    PhotoDepth::Options opts;
    opts.letterbox = letterbox;
    const auto r = PhotoDepth::estimate(photo, model, opts);
    if (!r.ok) {
        err() << "Error: " << r.error << Qt::endl;
        return 1;
    }

    if (outputPath.isEmpty())
        outputPath = QDir(fi.absolutePath())
                         .filePath(fi.completeBaseName() + "_depth.png");
    if (!r.depth.save(outputPath)) {
        err() << "Error: could not write " << outputPath << Qt::endl;
        return 1;
    }
    cliWrite(QString("Wrote depth map: %1 (%2x%3, near = bright)\n")
                 .arg(QFileInfo(outputPath).fileName())
                 .arg(r.depth.width()).arg(r.depth.height()));
    SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.photo_depth"),
                                  QStringLiteral("photo_depth %1x%2")
                                      .arg(photo.width()).arg(photo.height()));
    return 0;
}

int CLIPipeline::cmdMaterialInpaint(const QString& srcPath,
                                    const QString& maskPath,
                                    QString outputPath, int maskDilatePx)
{
    // #1017 (epic #818 C3): fill masked regions of a texture with LaMa. The
    // headless twin of the paint-mode Inpaint brush; also the path a bake's
    // UV-seam fill uses when driven from a script.
    const QFileInfo fi(srcPath);
    if (srcPath.isEmpty() || maskPath.isEmpty()) {
        err() << "Error: inpaint requires --texture <image> and --mask <image>."
              << Qt::endl;
        return 2;
    }
    if (!fi.exists()) {
        err() << "Error: " << srcPath << " not found." << Qt::endl;
        return 1;
    }
    if (!QFileInfo::exists(maskPath)) {
        err() << "Error: " << maskPath << " not found." << Qt::endl;
        return 1;
    }
    const QImage texture(srcPath);
    if (texture.isNull()) {
        err() << "Error: could not read " << srcPath << " as an image."
              << Qt::endl;
        return 1;
    }
    const QImage mask(maskPath);
    if (mask.isNull()) {
        err() << "Error: could not read " << maskPath << " as an image."
              << Qt::endl;
        return 1;
    }
    if (!TextureInpaint::isAvailable()) {
        err() << "Error: texture inpainting needs an ONNX build "
                 "(rebuild with -DENABLE_ONNX)." << Qt::endl;
        return 1;
    }
    QString why;
    const QString model = TextureInpaint::ensureModelBlocking(&why);
    if (model.isEmpty()) {
        err() << "Error: the LaMa inpainting model is unavailable: "
              << (why.isEmpty() ? QStringLiteral("offline, or QTMESH_INPAINT_NO_DOWNLOAD is set") : why)
              << Qt::endl;
        return 1;
    }

    TextureInpaint::Options opts;
    if (maskDilatePx >= 0) opts.maskDilatePx = maskDilatePx;
    const auto r = TextureInpaint::inpaint(texture, mask, model, opts);
    if (!r.ok) {
        err() << "Error: " << r.error << Qt::endl;
        return 1;
    }

    if (outputPath.isEmpty())
        outputPath = QDir(fi.absolutePath())
                         .filePath(fi.completeBaseName() + "_inpainted.png");
    if (!r.image.save(outputPath)) {
        err() << "Error: could not write " << outputPath << Qt::endl;
        return 1;
    }
    cliWrite(QString("Wrote inpainted texture: %1 (%2x%3, %4 texels filled)\n")
                 .arg(QFileInfo(outputPath).fileName())
                 .arg(r.image.width()).arg(r.image.height())
                 .arg(r.maskedTexels));
    SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.texture_inpaint"),
                                  QStringLiteral("inpaint %1x%2 masked=%3")
                                      .arg(texture.width())
                                      .arg(texture.height())
                                      .arg(r.maskedTexels));
    return 0;
}

int CLIPipeline::cmdMaterialUpscale(const QString& srcPath, QString outputPath,
                                    int scale)
{
#ifndef ENABLE_ONNX
    Q_UNUSED(srcPath); Q_UNUSED(outputPath); Q_UNUSED(scale);
    err() << "Error: this build was compiled without AI texture upscaling "
             "(rebuild with -DENABLE_ONNX=ON)." << Qt::endl;
    return 1;
#else
    if (srcPath.isEmpty()) {
        err() << "Error: --upscale requires --texture <image>." << Qt::endl;
        return 2;
    }
    if (scale != 2 && scale != 4) {
        err() << "Error: --upscale must be 2 or 4." << Qt::endl;
        return 2;
    }
    if (!QFileInfo::exists(srcPath)) {
        err() << "Error: texture not found: " << srcPath << Qt::endl;
        return 1;
    }
    const QImage src(srcPath);
    if (src.isNull()) {
        err() << "Error: could not load image: " << srcPath << Qt::endl;
        return 1;
    }

    // The facade handles model download (first-run) + run + cache; it writes
    // <stem>_upscaled.png next to the source. (Breadcrumb emitted there.)
    const QString produced =
        AIAssistManager::instance()->upscaleTexture(srcPath, scale, /*overwrite=*/true);
    if (produced.isEmpty()) {
        err() << "Error: upscale failed (model unavailable or inference error)." << Qt::endl;
        return 1;
    }
    // Honour an explicit -o strictly: move the facade's output there, falling
    // back to copy+remove for cross-device moves. If the requested file can't
    // be produced, fail (exit 1) rather than silently leaving it at the
    // temp <stem>_upscaled_xN.png path — automation relies on -o.
    QString finalPath = produced;
    if (!outputPath.isEmpty()
        && QFileInfo(outputPath).absoluteFilePath() != QFileInfo(produced).absoluteFilePath()) {
        QFile::remove(outputPath);
        bool moved = QFile::rename(produced, outputPath);
        if (!moved && QFile::copy(produced, outputPath)) {
            QFile::remove(produced);
            moved = true;
        }
        if (!moved) {
            err() << "Error: could not write the requested output file: "
                  << outputPath << " (upscaled image is at "
                  << produced << ")" << Qt::endl;
            return 1;
        }
        finalPath = outputPath;
    }
    const QImage outImg(finalPath);
    cliWrite(QString("Upscaled %1 by %2x → %3 (%4×%5 → %6×%7)\n")
        .arg(QFileInfo(srcPath).fileName()).arg(scale)
        .arg(QFileInfo(finalPath).fileName())
        .arg(src.width()).arg(src.height())
        .arg(outImg.width()).arg(outImg.height()));
    return 0;
#endif
}

int CLIPipeline::cmdPackTextures(int argc, char* argv[])
{
    // Parse:
    //   pack-textures --r ao.png --g rough.png --b metal.png [--a path]
    //                 [--rc <0..1>] [--gc <0..1>] [--bc <0..1>] [--ac <0..1>]
    //                 [--invert-r] [--invert-g] [--invert-b] [--invert-a]
    //                 [--width N] [--height N] [--no-alpha] -o out.png
    TextureChannelPacker::PackingSpec spec;
    QString outputPath;

    auto setPath = [](TextureChannelPacker::ChannelSource& dst, const QString& v) {
        dst.path = v;
    };
    auto setConst = [](TextureChannelPacker::ChannelSource& dst, const QString& v) {
        dst.constantValue = v.toFloat();
    };

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "pack-textures" || arg == "--cli") continue;
        if ((arg == "--r" || arg == "--red")     && i + 1 < argc) { setPath(spec.red,   QString(argv[++i])); continue; }
        if ((arg == "--g" || arg == "--green")   && i + 1 < argc) { setPath(spec.green, QString(argv[++i])); continue; }
        if ((arg == "--b" || arg == "--blue")    && i + 1 < argc) { setPath(spec.blue,  QString(argv[++i])); continue; }
        if ((arg == "--a" || arg == "--alpha")   && i + 1 < argc) { setPath(spec.alpha, QString(argv[++i])); continue; }
        if (arg == "--rc" && i + 1 < argc) { setConst(spec.red,   QString(argv[++i])); continue; }
        if (arg == "--gc" && i + 1 < argc) { setConst(spec.green, QString(argv[++i])); continue; }
        if (arg == "--bc" && i + 1 < argc) { setConst(spec.blue,  QString(argv[++i])); continue; }
        if (arg == "--ac" && i + 1 < argc) { setConst(spec.alpha, QString(argv[++i])); continue; }
        if (arg == "--invert-r") { spec.red.invert   = true; continue; }
        if (arg == "--invert-g") { spec.green.invert = true; continue; }
        if (arg == "--invert-b") { spec.blue.invert  = true; continue; }
        if (arg == "--invert-a") { spec.alpha.invert = true; continue; }
        if (arg == "--width"  && i + 1 < argc) { spec.outputWidth  = QString(argv[++i]).toInt(); continue; }
        if (arg == "--height" && i + 1 < argc) { spec.outputHeight = QString(argv[++i]).toInt(); continue; }
        if (arg == "--no-alpha") { spec.includeAlpha = false; continue; }
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputPath = QString(argv[++i]);
            continue;
        }
    }

    if (outputPath.isEmpty()) {
        err() << "Error: missing -o/--output." << Qt::endl;
        err() << "Usage: qtmesh pack-textures --r <img> [--g <img> --b <img> --a <img>]" << Qt::endl;
        err() << "                            [--rc/--gc/--bc/--ac <0..1>]" << Qt::endl;
        err() << "                            [--invert-r/g/b/a]" << Qt::endl;
        err() << "                            [--width N --height N] [--no-alpha]" << Qt::endl;
        err() << "                            -o <output.png>" << Qt::endl;
        return 2;
    }

    SentryReporter::addBreadcrumb("cli.pack-textures",
        QString("Pack textures -> %1").arg(QFileInfo(outputPath).fileName()));

    auto r = TextureChannelPacker::packToFile(spec, outputPath);
    if (!r.ok) {
        err() << "Error: " << r.error << Qt::endl;
        return 1;
    }

    cliWrite(QString("Packed %1x%2 -> %3\n")
                 .arg(r.usedWidth)
                 .arg(r.usedHeight)
                 .arg(QFileInfo(outputPath).fileName()));
    return 0;
}

int CLIPipeline::cmdNormalFromHeight(int argc, char* argv[])
{
    // Parse:
    //   normal-from-height --src <bump.png> [--strength N]
    //                      [--invert-r] [--invert-g]
    //                      [--width N] [--height N]
    //                      -o <out.png>
    NormalMapGenerator::GenSpec spec;
    QString outputPath;

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "normal-from-height" || arg == "--cli") continue;
        if (arg == "--src" && i + 1 < argc) { spec.sourcePath = QString(argv[++i]); continue; }
        if (arg == "--strength" && i + 1 < argc) { spec.strength = QString(argv[++i]).toFloat(); continue; }
        if (arg == "--width"  && i + 1 < argc) { spec.outputWidth  = QString(argv[++i]).toInt(); continue; }
        if (arg == "--height" && i + 1 < argc) { spec.outputHeight = QString(argv[++i]).toInt(); continue; }
        if (arg == "--invert-r") { spec.invertR = true; continue; }
        if (arg == "--invert-g" || arg == "--directx") { spec.invertG = true; continue; }
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputPath = QString(argv[++i]);
            continue;
        }
    }

    if (spec.sourcePath.isEmpty() || outputPath.isEmpty()) {
        err() << "Error: missing --src or -o." << Qt::endl;
        err() << "Usage: qtmesh normal-from-height --src <height.png>" << Qt::endl;
        err() << "                                 [--strength N] [--invert-r] [--invert-g]" << Qt::endl;
        err() << "                                 [--width N --height N]" << Qt::endl;
        err() << "                                 -o <normal.png>" << Qt::endl;
        return 2;
    }

    SentryReporter::addBreadcrumb("cli.normal-from-height",
        QString("Normal map from %1 -> %2")
            .arg(QFileInfo(spec.sourcePath).fileName(),
                 QFileInfo(outputPath).fileName()));

    auto r = NormalMapGenerator::generateToFile(spec, outputPath);
    if (!r.ok) {
        err() << "Error: " << r.error << Qt::endl;
        return 1;
    }
    cliWrite(QString("Normal map %1x%2 -> %3\n")
                 .arg(r.usedWidth)
                 .arg(r.usedHeight)
                 .arg(QFileInfo(outputPath).fileName()));
    return 0;
}

int CLIPipeline::cmdAtlas(int argc, char* argv[])
{
    // Parse:
    //   atlas --inputs a.png,b.png,c.png -o atlas.png
    //         [--size 2048] [--width N] [--height N] [--padding N]
    //         [--manifest atlas.json]
    TextureAtlasPacker::AtlasSpec spec;
    QString outputPath;
    QString manifestPath;
    QString inputsArg;

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "atlas" || arg == "--cli") continue;
        if (arg == "--inputs" && i + 1 < argc) { inputsArg = QString(argv[++i]); continue; }
        if (arg == "--size" && i + 1 < argc) {
            const int n = QString(argv[++i]).toInt();
            spec.atlasWidth = n;
            spec.atlasHeight = n;
            continue;
        }
        if (arg == "--width"   && i + 1 < argc) { spec.atlasWidth   = QString(argv[++i]).toInt(); continue; }
        if (arg == "--height"  && i + 1 < argc) { spec.atlasHeight  = QString(argv[++i]).toInt(); continue; }
        if (arg == "--padding" && i + 1 < argc) { spec.padding      = QString(argv[++i]).toInt(); continue; }
        if (arg == "--manifest" && i + 1 < argc) { manifestPath = QString(argv[++i]); continue; }
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputPath = QString(argv[++i]);
            continue;
        }
        // Accept bare positional inputs too (a.png b.png c.png).
        if (!arg.startsWith("-")) {
            if (inputsArg.isEmpty()) inputsArg = arg;
            else inputsArg += "," + arg;
        }
    }

    if (inputsArg.isEmpty() || outputPath.isEmpty()) {
        err() << "Error: missing --inputs or -o." << Qt::endl;
        err() << "Usage: qtmesh atlas --inputs a.png,b.png,c.png -o atlas.png" << Qt::endl;
        err() << "                    [--size 2048] [--width N --height N]" << Qt::endl;
        err() << "                    [--padding 2] [--manifest atlas.json]" << Qt::endl;
        return 2;
    }

    // Split comma-separated inputs, trim whitespace, drop empties.
    const QStringList parts = inputsArg.split(',', Qt::SkipEmptyParts);
    for (const QString& p : parts) {
        const QString trimmed = p.trimmed();
        if (!trimmed.isEmpty())
            spec.sourcePaths.append(trimmed);
    }
    if (spec.sourcePaths.isEmpty()) {
        err() << "Error: --inputs must list at least one image." << Qt::endl;
        return 2;
    }

    SentryReporter::addBreadcrumb("cli.atlas",
        QString("Atlas %1 inputs -> %2")
            .arg(spec.sourcePaths.size())
            .arg(QFileInfo(outputPath).fileName()));

    auto r = TextureAtlasPacker::packToFile(spec, outputPath);
    if (!r.ok) {
        err() << "Error: " << r.error << Qt::endl;
        return 1;
    }
    SentryReporter::addBreadcrumb("file.export",
        QString("Atlas %1 tiles -> %2").arg(r.tiles.size()).arg(QFileInfo(outputPath).fileName()));

    cliWrite(QString("Packed %1 tiles into %2x%3 atlas (used %4x%5) -> %6\n")
                 .arg(r.tiles.size())
                 .arg(spec.atlasWidth)
                 .arg(spec.atlasHeight)
                 .arg(r.usedWidth)
                 .arg(r.usedHeight)
                 .arg(QFileInfo(outputPath).fileName()));

    if (!manifestPath.isEmpty()) {
        const QString json = TextureAtlasPacker::manifestToJson(r, spec.padding);
        const QByteArray bytes = json.toUtf8();
        QFile mf(manifestPath);
        if (!mf.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            err() << "Error: could not open manifest path: " << manifestPath << Qt::endl;
            return 1;
        }
        const qint64 written = mf.write(bytes);
        mf.close();
        if (written != bytes.size()) {
            err() << "Error: short write to manifest path: " << manifestPath
                  << " (" << written << "/" << bytes.size() << " bytes)" << Qt::endl;
            return 1;
        }
        SentryReporter::addBreadcrumb("file.export",
            QString("Atlas manifest -> %1").arg(QFileInfo(manifestPath).fileName()));
        cliWrite(QString("Manifest -> %1\n").arg(QFileInfo(manifestPath).fileName()));
    }

    return 0;
}

int CLIPipeline::cmdAtlasApply(int argc, char* argv[])
{
    // Parse:
    //   atlas-apply <file> -o <output> --manifest <atlas.json> --atlas <atlas.png>
    //               [--match {basename|fullpath}] [--no-clamp] [--json]
    QString inputPath, outputPath, manifestPath, atlasImagePath;
    QString matchMode = "basename";
    bool noClamp = false;
    bool keepExtras = false;
    bool jsonOutput = false;

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "atlas-apply" || arg == "--cli") continue;
        if (arg == "--manifest" && i + 1 < argc) { manifestPath = QString(argv[++i]); continue; }
        if (arg == "--atlas"    && i + 1 < argc) { atlasImagePath = QString(argv[++i]); continue; }
        if (arg == "--match"    && i + 1 < argc) { matchMode = QString(argv[++i]).toLower(); continue; }
        if (arg == "--no-clamp") { noClamp = true; continue; }
        if (arg == "--keep-extras") { keepExtras = true; continue; }
        if (arg == "--json")     { jsonOutput = true; continue; }
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputPath = QString(argv[++i]); continue;
        }
        if (!arg.startsWith("-") && inputPath.isEmpty()) {
            inputPath = arg; continue;
        }
    }

    if (inputPath.isEmpty() || outputPath.isEmpty()
        || manifestPath.isEmpty() || atlasImagePath.isEmpty()) {
        err() << "Error: missing required arguments." << Qt::endl;
        err() << "Usage: qtmesh atlas-apply <file> -o <output>" << Qt::endl;
        err() << "         --manifest <atlas.json> --atlas <atlas.png>" << Qt::endl;
        err() << "         [--match {basename|fullpath}] [--no-clamp]" << Qt::endl;
        err() << "         [--keep-extras] [--json]" << Qt::endl;
        return 2;
    }
    if (matchMode != "basename" && matchMode != "fullpath") {
        err() << "Error: --match must be 'basename' or 'fullpath' (got '"
              << matchMode << "')" << Qt::endl;
        return 2;
    }

    QFileInfo fi(inputPath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << inputPath << Qt::endl;
        return 1;
    }
    QFile manifestFile(manifestPath);
    if (!manifestFile.exists()) {
        err() << "Error: Manifest not found: " << manifestPath << Qt::endl;
        return 1;
    }
    if (!QFileInfo::exists(atlasImagePath)) {
        err() << "Error: Atlas image not found: " << atlasImagePath << Qt::endl;
        return 1;
    }
    if (!manifestFile.open(QIODevice::ReadOnly)) {
        err() << "Error: Could not read manifest: " << manifestPath << Qt::endl;
        return 1;
    }
    const QByteArray manifestJson = manifestFile.readAll();
    manifestFile.close();

    auto parsed = ApplyAtlas::parseManifestJson(manifestJson);
    if (!parsed.ok) {
        err() << "Error: " << parsed.error << Qt::endl;
        return 1;
    }

    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb("cli.atlas-apply",
        QString("Apply atlas (%1 tiles) to .%2").arg(parsed.manifest.tiles.size())
            .arg(fi.suffix()));
    SentryReporter::addBreadcrumb("file.import",
        QString("Importing %1").arg(fi.absoluteFilePath()));

    MeshImporterExporter::importer({fi.absoluteFilePath()});
    auto& entities = Manager::getSingleton()->getEntities();
    if (entities.isEmpty()) {
        err() << "Error: Failed to load file: " << inputPath << Qt::endl;
        return 1;
    }

    // Register the atlas image directory as a resource location so the
    // material can resolve the texture by leaf name on re-export.
    const QFileInfo atlasFi(atlasImagePath);
    const QString atlasDir = atlasFi.absolutePath();
    const Ogre::String atlasTexName = atlasFi.fileName().toStdString();
    try {
        Ogre::ResourceGroupManager::getSingleton().addResourceLocation(
            atlasDir.toStdString(), "FileSystem",
            Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME, false, true);
    } catch (const Ogre::Exception&) {
        // Already registered — fine, the texture lookup below will still
        // resolve. We swallow the duplicate-location exception only.
    }

    ApplyAtlas::ApplyOptions opts;
    opts.matchMode = (matchMode == "fullpath")
        ? ApplyAtlas::MatchMode::FullPath
        : ApplyAtlas::MatchMode::Basename;
    opts.atlasTextureName = atlasFi.fileName();
    opts.clampOutOfRangeUVs = !noClamp;
    opts.stripNonDiffuseTextures = !keepExtras;

    // Apply to every loaded Entity in turn. Multi-entity scenes (e.g. a
    // scene-export glTF) get every applicable submesh rewritten in one go.
    int totalSubmeshes = 0;
    int totalRewritten = 0;
    int totalOutOfRange = 0;
    QJsonArray perEntity;
    for (auto* obj : entities) {
        if (!obj || obj->getMovableType() != "Entity") continue;
        auto* ent = static_cast<Ogre::Entity*>(obj);
        ApplyAtlas::ApplyReport r = ApplyAtlas::applyToEntity(ent, parsed.manifest, opts);
        if (!r.ok) {
            err() << "Error: " << r.error << Qt::endl;
            return 1;
        }
        totalSubmeshes  += r.submeshCount();
        totalRewritten  += r.rewrittenCount();
        for (const auto& s : r.submeshes) totalOutOfRange += s.outOfRangeUVs;
        QJsonObject e = r.toJson();
        e["entity"] = QString::fromStdString(ent->getName());
        perEntity.append(e);
    }

    // Export the mutated scene.
    Ogre::Entity* firstEntity = nullptr;
    for (auto* obj : entities) {
        if (obj && obj->getMovableType() == "Entity") {
            firstEntity = static_cast<Ogre::Entity*>(obj);
            break;
        }
    }
    if (!firstEntity) {
        err() << "Error: no Entity to export." << Qt::endl;
        return 1;
    }
    SentryReporter::addBreadcrumb("file.export",
        QString("Exporting %1").arg(QFileInfo(outputPath).absoluteFilePath()));
    if (MeshImporterExporter::exporter(firstEntity->getParentSceneNode(),
                                       outputPath,
                                       formatForExtension(outputPath)) != 0) {
        err() << "Error: Export failed." << Qt::endl;
        return 1;
    }

    if (jsonOutput) {
        QJsonObject root;
        root["file"]   = fi.fileName();
        root["output"] = QFileInfo(outputPath).fileName();
        root["atlas"]  = atlasFi.fileName();
        root["manifest"] = QFileInfo(manifestPath).fileName();
        root["submeshes"]      = totalSubmeshes;
        root["rewritten"]      = totalRewritten;
        root["outOfRangeUVs"]  = totalOutOfRange;
        root["entities"]       = perEntity;
        cliWrite(QString::fromUtf8(
            QJsonDocument(root).toJson(QJsonDocument::Indented)) + "\n");
    } else {
        cliWrite(QString("Applied atlas '%1' to %2: %3/%4 submeshes rewritten"
                         "%5 -> %6\n")
                     .arg(atlasFi.fileName())
                     .arg(fi.fileName())
                     .arg(totalRewritten).arg(totalSubmeshes)
                     .arg(totalOutOfRange > 0
                          ? QString(" (%1 UV(s) %2)").arg(totalOutOfRange)
                                .arg(noClamp ? "skipped" : "clamped")
                          : QString())
                     .arg(QFileInfo(outputPath).fileName()));
    }
    return 0;
}

int CLIPipeline::cmdScan(int argc, char* argv[])
{
    // Parse: scan [path] [options]
    QString scanRoot;
    QString configPath;
    QString profileIdArg;
    QString targetIdArg;
    bool listProfiles = false;
    QString tokenArg;
    bool strictUpload = false;
    bool noUpload = false;
    bool jsonOutput = false;
    QString reportPath;
    QString sarifPath;
    bool fix = false;
    bool dryRun = false;
    QString includeArg;
    QString excludeArg;
    QString failOn;
    QString allowedFormatsArg;
    QString forbiddenExtensionsArg;
    QString fileNameCaseOverride;
    QString requiredAnimationNamesArg;
    QString requiredBoneNamesArg;
    bool hasAllowedFormatsOverride = false;
    bool hasForbiddenExtensionsOverride = false;
    bool hasFileNameCaseOverride = false;
    bool hasRequiredAnimationNamesOverride = false;
    bool hasRequiredBoneNamesOverride = false;

    int maxVerticesOverride = -1;
    int minVerticesOverride = -1;
    int maxTrianglesOverride = -1;
    int maxTrianglesPerMeshOverride = -1;
    int maxBonesOverride = -1;
    int maxSubmeshesOverride = -1;
    int maxDrawCallsOverride = -1;
    double maxAcmrOverride = -1.0;
    QString fixMeshArg;
    QString bakeArg, bakeDirArg, bakeFormatArg, bakeTangentsArg;
    int bakeResolutionArg = 0;
    bool bakeResolutionSupplied = false;
    int maxMeshesOverride = -1;
    int minMeshesOverride = -1;
    int maxMaterialsOverride = -1;
    int minMaterialsOverride = -1;
    int maxAnimKeyframesOverride = -1;
    int minAnimKeyframesOverride = -1;
    double maxFileSizeMbOverride = -1.0;
    double minFileSizeMbOverride = -1.0;
    double maxAnimDurationOverride = -1.0;
    double minAnimDurationOverride = -1.0;
    int requireSkeletonOverride = -1;        // -1 = unchanged
    int requireAnimationsOverride = -1;      // -1 = unchanged
    int allowEmbeddedTexturesOverride = -1;  // -1 = unchanged
    int requireTexturesExistOverride = -1;   // -1 = unchanged
    int allowMissingMaterialsOverride = -1;  // -1 = unchanged

    enum class ParseValueResult { NoMatch, Matched, Error };
    auto parseValueArg = [&](const QString& arg, const QString& option, int& argIndex, QString& outValue) -> ParseValueResult {
        if (arg == option) {
            if (argIndex + 1 >= argc) {
                err() << "Error: " << option << " requires a value" << Qt::endl;
                return ParseValueResult::Error;
            }
            outValue = QString::fromUtf8(argv[++argIndex]);
            return ParseValueResult::Matched;
        }
        const QString withEquals = option + "=";
        if (arg.startsWith(withEquals)) {
            outValue = arg.mid(withEquals.size());
            return ParseValueResult::Matched;
        }
        return ParseValueResult::NoMatch;
    };

    auto parseNonNegativeInt = [&](const QString& option, const QString& value, int& outValue) -> bool {
        bool ok = false;
        const int parsed = value.toInt(&ok);
        if (!ok || parsed < 0) {
            err() << "Error: " << option << " must be an integer >= 0" << Qt::endl;
            return false;
        }
        outValue = parsed;
        return true;
    };

    auto parseNonNegativeDouble = [&](const QString& option, const QString& value, double& outValue) -> bool {
        bool ok = false;
        const double parsed = value.toDouble(&ok);
        if (!ok || parsed < 0.0) {
            err() << "Error: " << option << " must be a number >= 0" << Qt::endl;
            return false;
        }
        outValue = parsed;
        return true;
    };

    auto splitCsv = [](const QString& csv) -> QStringList {
        QStringList out;
        for (const auto& part : csv.split(",", Qt::SkipEmptyParts)) {
            QString value = part.trimmed();
            if (!value.isEmpty())
                out.append(value);
        }
        return out;
    };

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "scan" || arg == "--cli" || arg == "--verbose" || arg == "--no-telemetry")
            continue;
        if (arg == "--json")    { jsonOutput = true; continue; }
        if (arg == "--fix")     { fix = true; continue; }
        if (arg == "--dry-run") { dryRun = true; continue; }
        if (arg == "--strict-upload") { strictUpload = true; continue; }
        if (arg == "--no-upload") { noUpload = true; continue; }
        if (arg == "--list-profiles") { listProfiles = true; continue; }
        QString value;
        ParseValueResult parseResult = parseValueArg(arg, "--target", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) { targetIdArg = value; continue; }
        parseResult = parseValueArg(arg, "--profile", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) { profileIdArg = value; continue; }
        parseResult = parseValueArg(arg, "--config", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) { configPath = value; continue; }
        parseResult = parseValueArg(arg, "--report", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) { reportPath = value; continue; }
        parseResult = parseValueArg(arg, "--sarif", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) { sarifPath = value; continue; }
        parseResult = parseValueArg(arg, "--fix-mesh", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) { fixMeshArg = value; fix = true; continue; }
        parseResult = parseValueArg(arg, "--bake", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) { bakeArg = value; continue; }
        parseResult = parseValueArg(arg, "--bake-dir", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) { bakeDirArg = value; continue; }
        parseResult = parseValueArg(arg, "--bake-resolution", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) { bool okRes = false; bakeResolutionArg = value.toInt(&okRes); if (!okRes) bakeResolutionArg = -1; bakeResolutionSupplied = true; continue; }
        parseResult = parseValueArg(arg, "--bake-format", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) { bakeFormatArg = value; continue; }
        parseResult = parseValueArg(arg, "--bake-tangents", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) { bakeTangentsArg = value; continue; }
        parseResult = parseValueArg(arg, "--include", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) { includeArg = value; continue; }
        parseResult = parseValueArg(arg, "--exclude", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) { excludeArg = value; continue; }
        parseResult = parseValueArg(arg, "--fail-on", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) { failOn = value; continue; }
        parseResult = parseValueArg(arg, "--token", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) { tokenArg = value; continue; }
        parseResult = parseValueArg(arg, "--allowed-formats", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            allowedFormatsArg = value;
            hasAllowedFormatsOverride = true;
            continue;
        }
        parseResult = parseValueArg(arg, "--forbidden-extensions", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            forbiddenExtensionsArg = value;
            hasForbiddenExtensionsOverride = true;
            continue;
        }
        parseResult = parseValueArg(arg, "--file-name-case", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            fileNameCaseOverride = value;
            hasFileNameCaseOverride = true;
            continue;
        }
        parseResult = parseValueArg(arg, "--require-animation-names", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            requiredAnimationNamesArg = value;
            hasRequiredAnimationNamesOverride = true;
            continue;
        }
        parseResult = parseValueArg(arg, "--require-bone-names", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            requiredBoneNamesArg = value;
            hasRequiredBoneNamesOverride = true;
            continue;
        }

        parseResult = parseValueArg(arg, "--max-vertices", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeInt("--max-vertices", value, maxVerticesOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--min-vertices", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeInt("--min-vertices", value, minVerticesOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--max-acmr", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeDouble("--max-acmr", value, maxAcmrOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--max-triangles", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeInt("--max-triangles", value, maxTrianglesOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--max-triangles-per-mesh", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeInt("--max-triangles-per-mesh", value, maxTrianglesPerMeshOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--max-bones", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeInt("--max-bones", value, maxBonesOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--max-submeshes", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeInt("--max-submeshes", value, maxSubmeshesOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--max-draw-calls", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeInt("--max-draw-calls", value, maxDrawCallsOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--max-meshes", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeInt("--max-meshes", value, maxMeshesOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--min-meshes", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeInt("--min-meshes", value, minMeshesOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--max-materials", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeInt("--max-materials", value, maxMaterialsOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--min-materials", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeInt("--min-materials", value, minMaterialsOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--max-anim-keyframes", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeInt("--max-anim-keyframes", value, maxAnimKeyframesOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--min-anim-keyframes", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeInt("--min-anim-keyframes", value, minAnimKeyframesOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--max-file-size-mb", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeDouble("--max-file-size-mb", value, maxFileSizeMbOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--min-file-size-mb", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeDouble("--min-file-size-mb", value, minFileSizeMbOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--max-anim-duration", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeDouble("--max-anim-duration", value, maxAnimDurationOverride)) return 2;
            continue;
        }
        parseResult = parseValueArg(arg, "--min-anim-duration", i, value);
        if (parseResult == ParseValueResult::Error) return 2;
        if (parseResult == ParseValueResult::Matched) {
            if (!parseNonNegativeDouble("--min-anim-duration", value, minAnimDurationOverride)) return 2;
            continue;
        }

        if (arg == "--require-skeleton") { requireSkeletonOverride = 1; continue; }
        if (arg == "--no-require-skeleton") { requireSkeletonOverride = 0; continue; }
        if (arg == "--require-animations") { requireAnimationsOverride = 1; continue; }
        if (arg == "--no-require-animations") { requireAnimationsOverride = 0; continue; }
        if (arg == "--allow-embedded-textures") { allowEmbeddedTexturesOverride = 1; continue; }
        if (arg == "--disallow-embedded-textures") { allowEmbeddedTexturesOverride = 0; continue; }
        if (arg == "--require-textures-exist") { requireTexturesExistOverride = 1; continue; }
        if (arg == "--no-require-textures-exist") { requireTexturesExistOverride = 0; continue; }
        if (arg == "--allow-missing-materials") { allowMissingMaterialsOverride = 1; continue; }
        if (arg == "--disallow-missing-materials") { allowMissingMaterialsOverride = 0; continue; }

        if (!arg.startsWith("-") && scanRoot.isEmpty()) { scanRoot = arg; continue; }
    }

    if (listProfiles) {
        const QStringList ids = PlatformProfileLoader::listBuiltinIds();
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                    QStringLiteral("scan --list-profiles count=%1 dir=%2")
                                        .arg(ids.size())
                                        .arg(PlatformProfileLoader::builtinProfilesDirectory()));
        if (ids.isEmpty()) {
            err() << "No built-in platform profiles found (searched "
                 << PlatformProfileLoader::builtinProfilesDirectory() << ")." << Qt::endl;
            return 2;
        }
        cliWrite(QStringLiteral("Built-in platform profiles:\n"));
        for (const QString& id : ids)
            cliWrite(QStringLiteral("  %1\n").arg(id));
        return 0;
    }

    // Load config (precedence):
    // 1) ScanConfig::defaults()
    // 2) Platform profile (--profile or profile: in project file)
    // 3) Project config (--config, cloud rules, or local qtmesh.yml|yaml|json)
    // 4) CLI flags (below)
    ScanConfig config = ScanConfig::defaults();
    QVariantMap projectRoot;
    QString activeProfileId;

    if (!configPath.isEmpty()) {
        if (!QFileInfo::exists(configPath)) {
            err() << "Error: Config file not found: " << configPath << Qt::endl;
            return 2;
        }
        projectRoot = ScanConfig::loadProjectMapFromFile(configPath);
        SentryReporter::addBreadcrumb(QStringLiteral("file.import"),
            QStringLiteral("scan config=%1").arg(QFileInfo(configPath).absoluteFilePath()));
        if (!resolveIngestToken(tokenArg).isEmpty()) {
            err() << "Note: Using --config file; remote cloud rules were not fetched."
                 << " Scan JSON is still uploaded when an ingest token is set (unless --no-upload)."
                 << Qt::endl;
        }
        if (!projectRoot.isEmpty())
            err() << "Note: Using config file " << configPath << "." << Qt::endl;
    } else {
        const QString ingestForRules = resolveIngestToken(tokenArg);
        if (!ingestForRules.isEmpty()) {
            SentryReporter::addBreadcrumb(QStringLiteral("cli.scan"),
                QStringLiteral("QtMesh Cloud fetchRules: requested"));
            const auto rules = QtMeshCloudClient::fetchRules(ingestForRules);
            if (rules.ok) {
                projectRoot = rules.config.toVariantMap();
                err() << "Note: Using QtMesh Cloud rules (source: " << rules.source << ")." << Qt::endl;
                SentryReporter::addBreadcrumb(QStringLiteral("cli.scan"),
                    QStringLiteral("QtMesh Cloud fetchRules: ok source=%1").arg(rules.source));
            } else {
                err() << "Warning: Could not load QtMesh Cloud rules (" << rules.errorString
                     << "). Using built-in defaults." << Qt::endl;
                SentryReporter::addBreadcrumb(QStringLiteral("cli.scan"),
                    QStringLiteral("QtMesh Cloud fetchRules: failed %1").arg(rules.errorString),
                    QStringLiteral("warning"));
            }
        } else {
            QString localAutoPath;
            if (QFileInfo::exists(QStringLiteral("qtmesh.yml")))
                localAutoPath = QStringLiteral("qtmesh.yml");
            else if (QFileInfo::exists(QStringLiteral("qtmesh.yaml")))
                localAutoPath = QStringLiteral("qtmesh.yaml");
            else if (QFileInfo::exists(QStringLiteral("qtmesh.json")))
                localAutoPath = QStringLiteral("qtmesh.json");

            if (!localAutoPath.isEmpty()) {
                projectRoot = ScanConfig::loadProjectMapFromFile(localAutoPath);
                if (!projectRoot.isEmpty()) {
                    SentryReporter::addBreadcrumb(QStringLiteral("file.import"),
                        QStringLiteral("scan config=%1").arg(QFileInfo(localAutoPath).absoluteFilePath()));
                    err() << "Note: Using local " << localAutoPath << "." << Qt::endl;
                }
            }
        }
    }

    QString profileId = profileIdArg.trimmed();
    const QString targetId = targetIdArg.trimmed();
    if (!targetId.isEmpty()) {
        if (!profileId.isEmpty() && profileId != targetId) {
            err() << "Error: --target and --profile both provided with different values ("
                  << targetId << " vs " << profileId << ")" << Qt::endl;
            return 2;
        }
        profileId = targetId;
    }
    if (profileId.isEmpty())
        profileId = projectRoot.value(QStringLiteral("profile")).toString().trimmed();

    if (!profileId.isEmpty()) {
        SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
            QStringLiteral("scan profile=%1").arg(profileId));
        const PlatformProfileScanSetup setup = buildScanConfigWithPlatformProfile(profileId);
        if (!setup.ok) {
            err() << "Error: " << setup.error << Qt::endl;
            return 2;
        }
        for (const QString& w : setup.warnings)
            err() << "Warning: " << w << Qt::endl;
        config = setup.config;
        activeProfileId = setup.profileId;
        err() << "Note: Using platform profile '" << setup.profileId << "'." << Qt::endl;
        SentryReporter::addBreadcrumb(QStringLiteral("cli.scan"),
            QStringLiteral("platform profile=%1").arg(setup.profileId));
    }

    if (!projectRoot.isEmpty())
        ScanConfig::applyProjectConfig(config, projectRoot);

    // When scanning a subtree, explicit config-relative prefixes refer to that same
    // subtree. Keep the override in its original position so CLI flags still win.
    if (!scanRoot.isEmpty() && !configPath.isEmpty()) {
        const auto prefix=QFileInfo(configPath).absoluteDir().relativeFilePath(QDir(scanRoot).absolutePath()) + '/';
        if (prefix!="./" && !prefix.startsWith("../") && !QDir::isAbsolutePath(prefix))
            for (auto &scope:config.scopes)
                if (scope.pathPattern.startsWith(prefix)) scope.pathPattern.remove(0,prefix.size());
    }

    // CLI overrides
    if (fix)     config.fixEnabled = true;
    if (dryRun)  config.dryRun = true;
    if (!bakeArg.isEmpty()) {
        config.bakeMaps = bakeArg.split(QLatin1Char(','), Qt::SkipEmptyParts);
        config.bakeRun = true;
    }
    if (!bakeDirArg.isEmpty()) config.bakeDir = bakeDirArg;
    if (bakeResolutionSupplied) {
        if (bakeResolutionArg < 16 || bakeResolutionArg > 8192) { err() << "Error: --bake-resolution must be an integer 16..8192" << Qt::endl; return 2; }
        config.bakeResolution = bakeResolutionArg;
    }
    if (!bakeFormatArg.isEmpty()) config.bakeFormat = bakeFormatArg;
    if (!bakeTangentsArg.isEmpty()) config.bakeTangents = bakeTangentsArg;
    if (!config.bakeMaps.isEmpty()) {
        ScanBake::Settings bs;
        bs.maps = config.bakeMaps; bs.resolution = config.bakeResolution;
        bs.format = config.bakeFormat; bs.tangents = config.bakeTangents;
        const QString bad = ScanBake::validate(bs);
        if (!bad.isEmpty()) { err() << "Error: " << bad << Qt::endl; return 2; }
        SentryReporter::addBreadcrumb(QStringLiteral("cli.scan"), QStringLiteral("bake=%1").arg(config.bakeMaps.join(QLatin1Char(','))));
    }
    if (!fixMeshArg.isEmpty()) {
        QStringList unknown;
        config.meshFixes = ScanConfig::normalizeMeshFixes({fixMeshArg}, &unknown);
        if (!unknown.isEmpty()) {
            err() << "Error: unknown --fix-mesh value(s): " << unknown.join(", ")
                  << " (known: " << ScanConfig::meshFixIds().join(", ") << ", all)" << Qt::endl;
            return 2;
        }
        SentryReporter::addBreadcrumb(QStringLiteral("cli.scan"),
            QStringLiteral("fix-mesh=%1").arg(config.meshFixes.join(QLatin1Char(','))));
    }

    if (hasAllowedFormatsOverride) {
        config.allowedFormats.clear();
        for (auto fmt : splitCsv(allowedFormatsArg)) {
            if (fmt.startsWith("."))
                fmt.remove(0, 1);
            config.allowedFormats.append(fmt.toLower());
        }
    }
    if (hasForbiddenExtensionsOverride) {
        config.forbiddenExtensions.clear();
        for (auto ext : splitCsv(forbiddenExtensionsArg)) {
            if (ext.startsWith("."))
                ext.remove(0, 1);
            config.forbiddenExtensions.append(ext.toLower());
        }
    }

    if (maxFileSizeMbOverride >= 0.0) config.maxFileSizeMb = maxFileSizeMbOverride;
    if (minFileSizeMbOverride >= 0.0) config.minFileSizeMb = minFileSizeMbOverride;
    if (maxMeshesOverride >= 0) config.maxMeshCount = maxMeshesOverride;
    if (minMeshesOverride >= 0) config.minMeshCount = minMeshesOverride;
    if (maxMaterialsOverride >= 0) config.maxMaterialCount = maxMaterialsOverride;
    if (minMaterialsOverride >= 0) config.minMaterialCount = minMaterialsOverride;
    if (maxVerticesOverride >= 0) config.maxVertexCount = maxVerticesOverride;
    if (minVerticesOverride >= 0) config.minVertexCount = minVerticesOverride;
    if (maxTrianglesOverride >= 0) config.maxTriangleCount = maxTrianglesOverride;
    if (maxTrianglesPerMeshOverride >= 0) config.maxTrianglesPerMesh = maxTrianglesPerMeshOverride;
    if (maxBonesOverride >= 0) config.maxBoneCount = maxBonesOverride;
    if (maxSubmeshesOverride >= 0) config.maxSubmeshCount = maxSubmeshesOverride;
    if (maxDrawCallsOverride >= 0) config.maxDrawCalls = maxDrawCallsOverride;
    if (maxAcmrOverride >= 0.0)   config.maxAcmr        = maxAcmrOverride;
    if (maxAnimKeyframesOverride >= 0) config.maxAnimKeyframes = maxAnimKeyframesOverride;
    if (minAnimKeyframesOverride >= 0) config.minAnimKeyframes = minAnimKeyframesOverride;
    if (maxAnimDurationOverride >= 0.0) config.maxAnimDuration = maxAnimDurationOverride;
    if (minAnimDurationOverride >= 0.0) config.minAnimDuration = minAnimDurationOverride;

    if (requireSkeletonOverride >= 0) config.requireSkeleton = (requireSkeletonOverride == 1);
    if (requireAnimationsOverride >= 0) config.requireAnimations = (requireAnimationsOverride == 1);
    if (allowEmbeddedTexturesOverride >= 0) config.allowEmbeddedTextures = (allowEmbeddedTexturesOverride == 1);
    if (requireTexturesExistOverride >= 0) config.requireTexturesExist = (requireTexturesExistOverride == 1);
    if (allowMissingMaterialsOverride >= 0) config.allowMissingMaterials = (allowMissingMaterialsOverride == 1);

    if (hasFileNameCaseOverride) {
        const QString c = fileNameCaseOverride.trimmed();
        if (!c.isEmpty() && c != "snake_case" && c != "kebab-case" && c != "camelCase" &&
            c != "PascalCase" && c != "lowercase") {
            err() << "Error: --file-name-case must be one of: snake_case, kebab-case, camelCase, PascalCase, lowercase" << Qt::endl;
            return 2;
        }
        config.fileNameCase = c;
    }

    if (hasRequiredAnimationNamesOverride)
        config.requireAnimationNames = splitCsv(requiredAnimationNamesArg);
    if (hasRequiredBoneNamesOverride)
        config.requireBoneNames = splitCsv(requiredBoneNamesArg);

    // Ensure CLI rule overrides have highest precedence even when scoped rules are present.
    // Append a catch-all scope last so withScopeOverrides() reapplies CLI values after file scopes.
    QVariantMap cliRuleOverrides;
    if (hasAllowedFormatsOverride)             cliRuleOverrides["allowed_formats"] = config.allowedFormats;
    if (hasForbiddenExtensionsOverride)        cliRuleOverrides["forbidden_extensions"] = config.forbiddenExtensions;
    if (maxFileSizeMbOverride >= 0.0)          cliRuleOverrides["max_file_size_mb"] = config.maxFileSizeMb;
    if (minFileSizeMbOverride >= 0.0)          cliRuleOverrides["min_file_size_mb"] = config.minFileSizeMb;
    if (maxMeshesOverride >= 0)                cliRuleOverrides["max_mesh_count"] = config.maxMeshCount;
    if (minMeshesOverride >= 0)                cliRuleOverrides["min_mesh_count"] = config.minMeshCount;
    if (maxMaterialsOverride >= 0)             cliRuleOverrides["max_material_count"] = config.maxMaterialCount;
    if (minMaterialsOverride >= 0)             cliRuleOverrides["min_material_count"] = config.minMaterialCount;
    if (maxVerticesOverride >= 0)              cliRuleOverrides["max_vertex_count"] = config.maxVertexCount;
    if (minVerticesOverride >= 0)              cliRuleOverrides["min_vertex_count"] = config.minVertexCount;
    if (maxAcmrOverride >= 0.0)                cliRuleOverrides["max_acmr"] = config.maxAcmr;
    if (maxTrianglesOverride >= 0)             cliRuleOverrides["max_triangle_count"] = config.maxTriangleCount;
    if (maxTrianglesPerMeshOverride >= 0)      cliRuleOverrides["max_triangles_per_mesh"] = config.maxTrianglesPerMesh;
    if (maxBonesOverride >= 0)                 cliRuleOverrides["max_bones"] = config.maxBoneCount;
    if (maxSubmeshesOverride >= 0)            cliRuleOverrides["max_submesh_count"] = config.maxSubmeshCount;
    if (maxDrawCallsOverride >= 0)             cliRuleOverrides["max_draw_calls"] = config.maxDrawCalls;
    if (maxAnimKeyframesOverride >= 0)         cliRuleOverrides["max_anim_keyframes"] = config.maxAnimKeyframes;
    if (minAnimKeyframesOverride >= 0)         cliRuleOverrides["min_anim_keyframes"] = config.minAnimKeyframes;
    if (maxAnimDurationOverride >= 0.0)        cliRuleOverrides["max_anim_duration"] = config.maxAnimDuration;
    if (minAnimDurationOverride >= 0.0)        cliRuleOverrides["min_anim_duration"] = config.minAnimDuration;
    if (requireSkeletonOverride >= 0)          cliRuleOverrides["require_skeleton"] = config.requireSkeleton;
    if (requireAnimationsOverride >= 0)        cliRuleOverrides["require_animations"] = config.requireAnimations;
    if (allowEmbeddedTexturesOverride >= 0)    cliRuleOverrides["allow_embedded_textures"] = config.allowEmbeddedTextures;
    if (requireTexturesExistOverride >= 0)     cliRuleOverrides["require_textures_exist"] = config.requireTexturesExist;
    if (allowMissingMaterialsOverride >= 0)    cliRuleOverrides["allow_missing_materials"] = config.allowMissingMaterials;
    if (hasFileNameCaseOverride)               cliRuleOverrides["file_name_case"] = config.fileNameCase;
    if (hasRequiredAnimationNamesOverride)     cliRuleOverrides["require_animation_names"] = config.requireAnimationNames;
    if (hasRequiredBoneNamesOverride)          cliRuleOverrides["require_bone_names"] = config.requireBoneNames;
    if (!cliRuleOverrides.isEmpty()) {
        ScanScope cliOverrideScope;
        cliOverrideScope.pathPattern = "**/*";
        cliOverrideScope.rules = cliRuleOverrides;
        config.scopes.append(cliOverrideScope);
    }

    if (!failOn.isEmpty()) {
        failOn = failOn.toLower();
        if (failOn != "info" && failOn != "warning" && failOn != "error" && failOn != "never") {
            err() << "Error: --fail-on must be one of: info, warning, error, never" << Qt::endl;
            return 2;
        }
        config.failOn = failOn;
    }

    auto stripOuterQuotesToken = [](QString s) {
        s = s.trimmed();
        if (s.size() >= 2) {
            const QChar a = s.front(), b = s.back();
            if ((a == '"' && b == '"') || (a == '\'' && b == '\''))
                s = s.mid(1, s.size() - 2).trimmed();
        }
        return s;
    };

    if (!includeArg.isEmpty()) {
        config.includePatterns.clear();
        for (const auto& p : includeArg.split(",")) {
            QString pattern = stripOuterQuotesToken(p);
            if (pattern.isEmpty())
                continue;
            // Normalize bare extension patterns: *.fbx → **/*.fbx
            if (!pattern.contains("/") && !pattern.startsWith("**/"))
                pattern = "**/" + pattern;
            config.includePatterns.append(pattern);
        }
    }
    if (!excludeArg.isEmpty()) {
        for (const auto& p : excludeArg.split(",")) {
            QString pattern = stripOuterQuotesToken(p);
            if (pattern.isEmpty())
                continue;
            if (!pattern.contains("/") && !pattern.startsWith("**/"))
                pattern = "**/" + pattern;
            config.excludePatterns.append(pattern);
        }
    }

    // Validate scan root
    if (!scanRoot.isEmpty() && !QFileInfo(scanRoot).isDir()) {
        err() << "Error: Not a directory: " << scanRoot << Qt::endl;
        return 2;
    }

    SentryReporter::addBreadcrumb("cli.scan",
        QString("Scan root=%1 json=%2 fix=%3")
            .arg(scanRoot.isEmpty() ? "(default)" : scanRoot)
            .arg(jsonOutput).arg(fix));

    const bool streamTextOutput = !jsonOutput;
    const bool colorizeTextOutput = streamTextOutput && cliSupportsColor();

    // Run the scan
    ScanResult result = ScanEngine::run(
        config, scanRoot,
        streamTextOutput
            ? ScanEngine::AssetProcessedCallback(
                  [colorizeTextOutput](const AssetInfo& asset, const QList<Finding>& findings) {
                      cliWrite(formatScanAssetLine(asset, findings, colorizeTextOutput));
                  })
            : ScanEngine::AssetProcessedCallback());

    if (jsonOutput) {
        for (const auto& f : result.findings) {
            if (f.rule == QLatin1String("load_error"))
                err() << "Load error (" << f.file << "): " << f.message << Qt::endl;
        }
    }

    QJsonObject reportJson = ScanEngine::scanReportToJsonObject(result);
    if (!activeProfileId.isEmpty())
        reportJson.insert(QStringLiteral("profile"), activeProfileId);

    // Output to terminal
    if (jsonOutput) {
        cliWrite(QString::fromUtf8(QJsonDocument(reportJson).toJson(QJsonDocument::Indented)) + "\n");
    } else {
        if (!activeProfileId.isEmpty())
            cliWrite(QStringLiteral("Profile: %1\n").arg(activeProfileId));
        cliWrite(formatScanSummary(result, colorizeTextOutput));
    }

    // Write report files
    if (!reportPath.isEmpty()) {
        QFile f(reportPath);
        QDir().mkpath(QFileInfo(reportPath).path());
        if (f.open(QIODevice::WriteOnly | QIODevice::Text))
            f.write(QJsonDocument(reportJson).toJson(QJsonDocument::Indented));
        else
            err() << "Warning: Could not write report to " << reportPath << Qt::endl;
    }

    if (!sarifPath.isEmpty()) {
        QFile f(sarifPath);
        QDir().mkpath(QFileInfo(sarifPath).path());
        if (f.open(QIODevice::WriteOnly | QIODevice::Text))
            f.write(ScanEngine::formatSarif(result, activeProfileId).toUtf8());
        else
            err() << "Warning: Could not write SARIF report to " << sarifPath << Qt::endl;
    }

    // Also write reports if configured in the config file
    if (reportPath.isEmpty() && !config.reportOutput.isEmpty()) {
        QFile f(config.reportOutput);
        QDir().mkpath(QFileInfo(config.reportOutput).path());
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            if (config.reportFormat == "text")
                f.write(ScanEngine::formatText(result, config, false, activeProfileId).toUtf8());
            else
                f.write(QJsonDocument(reportJson).toJson(QJsonDocument::Indented));
        }
    }
    if (sarifPath.isEmpty() && !config.sarifOutput.isEmpty()) {
        QFile f(config.sarifOutput);
        QDir().mkpath(QFileInfo(config.sarifOutput).path());
        if (f.open(QIODevice::WriteOnly | QIODevice::Text))
            f.write(ScanEngine::formatSarif(result, activeProfileId).toUtf8());
    }

    bool uploadOk = true;
    const QString ingestToken = resolveIngestToken(tokenArg);
    if (!ingestToken.isEmpty() && !noUpload) {
        SentryReporter::addBreadcrumb(QStringLiteral("cli.scan"),
            QStringLiteral("QtMesh Cloud uploadScan: posting"));
        const QJsonObject reportForUpload = ScanEngine::mergeGithubActionsMetaIntoReport(reportJson);
        const auto up = QtMeshCloudClient::uploadScanReport(ingestToken, reportForUpload);
        uploadOk = up.ok;
        if (up.ok) {
            SentryReporter::addBreadcrumb(QStringLiteral("cli.scan"),
                QStringLiteral("QtMesh Cloud uploadScan: ok HTTP %1").arg(up.httpStatus));
        } else {
            SentryReporter::addBreadcrumb(QStringLiteral("cli.scan"),
                QStringLiteral("QtMesh Cloud uploadScan: failed HTTP %1").arg(up.httpStatus),
                QStringLiteral("warning"));
            const QString prefix = strictUpload ? QStringLiteral("Error: ")
                                                : QStringLiteral("Warning: ");
            err() << prefix << "QtMesh Cloud scan upload failed (HTTP " << up.httpStatus << "): "
                 << up.errorString;
            if (!up.responseBodySnippet.isEmpty()
                && !up.errorString.contains(up.responseBodySnippet)) {
                err() << " — " << up.responseBodySnippet;
            }
            err() << Qt::endl;
        }
    }

    maybePrintCloudPromo(jsonOutput, tokenArg);

    // Exit code from fail_on threshold (scan/lint outcome)
    int scanExit = 0;
    if (config.failOn != "never") {
        if (config.failOn == "error" && result.errors > 0)
            scanExit = 1;
        else if (config.failOn == "warning" && (result.errors > 0 || result.warnings > 0))
            scanExit = 1;
        else if (config.failOn == "info"
                 && (result.errors > 0 || result.warnings > 0 || result.infos > 0))
            scanExit = 1;
    }
    if (strictUpload && !uploadOk)
        return 1;
    return scanExit;
}

namespace {

struct MemoryCmdArgs {
    QString filePath;
    QString tokenArg;
    bool jsonOutput = false;
    bool noCloud = false;
    quint64 budgetBytes = 0;
    bool budgetExplicit = false;
};

// Parse argv into MemoryCmdArgs. Returns:
//   0 = parsed ok, run command
//   1 = print usage + exit 2 (missing file / bad value)
//   2 = print "invalid budget" + exit 2
int parseMemoryArgs(int argc, char* argv[], MemoryCmdArgs& out)
{
    int i = 1;
    while (i < argc) {
        const QString arg(argv[i]);
        ++i;
        if (arg == "memory" || arg == "--cli") continue;
        if (arg == "--json")     { out.jsonOutput = true; continue; }
        if (arg == "--no-cloud") { out.noCloud    = true; continue; }
        if (arg == "--token" && i < argc) {
            out.tokenArg = QString::fromLocal8Bit(argv[i++]);
            continue;
        }
        if (arg == "--budget" && i < argc) {
            out.budgetBytes = MemoryEstimator::parseBudget(argv[i++]);
            if (out.budgetBytes == 0) return 2;
            out.budgetExplicit = true;
            continue;
        }
        if (!arg.startsWith("-") && out.filePath.isEmpty()) {
            out.filePath = arg;
        }
    }
    return out.filePath.isEmpty() ? 1 : 0;
}

// Apply QtMesh Cloud's rules.memory_budget_mb when no explicit --budget was
// given. Mutates budgetBytes and budgetSource; never fails the command.
void applyCloudBudget(const QString& tokenArg, quint64& budgetBytes, QString& budgetSource)
{
    const QString ingest = resolveIngestToken(tokenArg);
    if (ingest.isEmpty()) return;

    SentryReporter::addBreadcrumb(QStringLiteral("cli.memory"),
        QStringLiteral("QtMesh Cloud fetchRules: requested"));
    const auto rules = QtMeshCloudClient::fetchRules(ingest);
    if (!rules.ok) {
        err() << "Warning: Could not load QtMesh Cloud rules ("
              << rules.errorString << "). Continuing without remote budget." << Qt::endl;
        SentryReporter::addBreadcrumb(QStringLiteral("cli.memory"),
            QStringLiteral("QtMesh Cloud fetchRules: failed %1").arg(rules.errorString),
            QStringLiteral("warning"));
        return;
    }

    const QJsonObject rulesObj = rules.config.value("rules").toObject();
    const double mb = rulesObj.value("memory_budget_mb").toDouble(0.0);
    if (mb > 0.0) {
        budgetBytes = static_cast<quint64>(mb * 1024.0 * 1024.0);
        budgetSource = QStringLiteral("cloud:%1").arg(rules.source);
        err() << "Note: Using QtMesh Cloud memory_budget_mb="
              << mb << " (source: " << rules.source << ")." << Qt::endl;
    }
    SentryReporter::addBreadcrumb(QStringLiteral("cli.memory"),
        QStringLiteral("QtMesh Cloud fetchRules: ok source=%1 budget_mb=%2")
            .arg(rules.source).arg(mb));
}

void emitMemoryReport(const SceneMemoryReport& report, const QFileInfo& fi,
                      const QString& budgetSource, bool jsonOutput)
{
    if (jsonOutput) {
        QJsonObject obj = MemoryEstimator::toJson(report);
        obj["file"] = fi.fileName();
        if (!budgetSource.isEmpty())
            obj["budgetSource"] = budgetSource;
        cliWrite(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented)));
    } else {
        cliWrite(MemoryEstimator::toText(report));
    }
}

} // namespace

int CLIPipeline::cmdMemory(int argc, char* argv[])
{
    // Parse: memory <file> [--json] [--budget <size>] [--token <t>] [--no-cloud]
    MemoryCmdArgs cmdArgs;
    const int parseRc = parseMemoryArgs(argc, argv, cmdArgs);
    if (parseRc == 2) {
        err() << "Error: Invalid --budget value. Use a positive size "
                 "(e.g. 50MB, 1GB) or omit --budget for unlimited." << Qt::endl;
        return 2;
    }
    if (parseRc == 1) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh memory <file> [--json] [--budget <size>] [--token <t>] [--no-cloud]"
              << Qt::endl;
        return 2;
    }

    const QFileInfo fi(cmdArgs.filePath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << cmdArgs.filePath << Qt::endl;
        return 1;
    }

    // No explicit --budget: try QtMesh Cloud's memory_budget_mb (token gated).
    QString budgetSource = cmdArgs.budgetExplicit ? QStringLiteral("cli") : QString();
    if (!cmdArgs.budgetExplicit && !cmdArgs.noCloud)
        applyCloudBudget(cmdArgs.tokenArg, cmdArgs.budgetBytes, budgetSource);

    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb("cli.memory",
        QString("Memory .%1%2 source=%3").arg(
            fi.suffix(),
            cmdArgs.budgetBytes > 0 ? QString(" budget=%1B").arg(cmdArgs.budgetBytes) : QString(),
            budgetSource.isEmpty() ? QStringLiteral("none") : budgetSource));

    MeshImporterExporter::importer({fi.absoluteFilePath()}, 0);
    if (const auto& entities = Manager::getSingleton()->getEntities(); entities.isEmpty()) {
        err() << "Error: Failed to load file: " << cmdArgs.filePath << Qt::endl;
        return 1;
    }

    const SceneMemoryReport report = MemoryEstimator::estimateScene(cmdArgs.budgetBytes);
    emitMemoryReport(report, fi, budgetSource, cmdArgs.jsonOutput);
    return report.overBudget() ? 1 : 0;
}

int CLIPipeline::cmdAnalyze(int argc, char* argv[])
{
    // Parse: analyze <file> [--json]
    QString filePath;
    bool jsonOutput = false;

    for (int i = 1; i < argc; ++i) {
        const QString arg(argv[i]);
        if (arg == "analyze" || arg == "--cli") continue;
        if (arg == "--json") { jsonOutput = true; continue; }
        if (!arg.startsWith("-") && filePath.isEmpty()) filePath = arg;
    }

    if (filePath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh analyze <file> [--json]" << Qt::endl;
        return 2;
    }

    const QFileInfo fi(filePath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << filePath << Qt::endl;
        return 1;
    }

    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb("cli.analyze",
        QString("Analyze .%1").arg(fi.suffix()));
    SentryReporter::addBreadcrumb("file.import",
        QString("Importing %1").arg(fi.absoluteFilePath()));

    MeshImporterExporter::importer({fi.absoluteFilePath()}, 0);
    const auto& entities = Manager::getSingleton()->getEntities();
    if (entities.isEmpty()) {
        err() << "Error: Failed to load file: " << filePath << Qt::endl;
        return 1;
    }

    const DrawCallReport report = DrawCallAnalyzer::analyze(entities);

    if (jsonOutput) {
        QJsonObject obj = DrawCallAnalyzer::toJson(report);
        obj["file"] = fi.fileName();
        cliWrite(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented)));
    } else {
        cliWrite(QString("File: %1\n").arg(fi.fileName()));
        cliWrite(DrawCallAnalyzer::toText(report));
    }
    return 0;
}

namespace {

struct VertexCacheCmdArgs {
    QString filePath;
    QString outputPath;
    bool jsonOutput = false;
};

// Parse argv for cmdVertexCache. Returns true on success.
bool parseVertexCacheArgs(int argc, char* argv[], VertexCacheCmdArgs& out)
{
    int i = 1;
    while (i < argc) {
        const QString arg(argv[i]);
        ++i;
        if (arg == "vertex-cache" || arg == "--cli") continue;
        if (arg == "--json")              { out.jsonOutput = true; continue; }
        if (arg == "-o" && i < argc)      { out.outputPath = argv[i++]; continue; }
        if (!arg.startsWith("-") && out.filePath.isEmpty()) out.filePath = arg;
    }
    return !out.filePath.isEmpty();
}

// Export the (potentially mutated) scene rooted at `entities.first()` to
// `outputPath`. Returns 0 on success, 1 on export failure.
int exportRewrittenMesh(const QList<Ogre::Entity*>& entities,
                        const QFileInfo& srcFi, const QString& outputPath)
{
    const Ogre::Entity* entity = entities.first();
    const auto* node = entity->getParentSceneNode();
    const QFileInfo outFi(outputPath);
    const QString fmt = CLIPipeline::formatForExtension(outputPath);
    SentryReporter::addBreadcrumb("file.export",
        QString("Exporting %1").arg(outFi.absoluteFilePath()));
    if (MeshImporterExporter::exporter(node, outFi.absoluteFilePath(), fmt) != 0) {
        SentryReporter::captureMessage(
            QString("CLI vertex-cache: export failed (.%1 -> .%2)")
                .arg(srcFi.suffix(), outFi.suffix()), "error");
        err() << "Error: Export failed." << Qt::endl;
        return 1;
    }
    return 0;
}

void emitVertexCacheReport(const VertexCacheReport& report, const QFileInfo& fi,
                           const QString& outputPath, bool jsonOutput)
{
    const bool rewrite = !outputPath.isEmpty();
    if (jsonOutput) {
        QJsonObject obj = VertexCacheOptimizer::toJson(report);
        obj["file"] = fi.fileName();
        if (rewrite) obj["output"] = QFileInfo(outputPath).fileName();
        cliWrite(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented)));
    } else {
        cliWrite(QString("File: %1%2\n")
                     .arg(fi.fileName(),
                          rewrite ? QString(" -> %1").arg(QFileInfo(outputPath).fileName())
                                  : QString()));
        cliWrite(VertexCacheOptimizer::toText(report));
    }
}

} // namespace

int CLIPipeline::cmdVertexCache(int argc, char* argv[])
{
    VertexCacheCmdArgs cmdArgs;
    if (!parseVertexCacheArgs(argc, argv, cmdArgs)) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh vertex-cache <file> [-o <output>] [--json]" << Qt::endl;
        return 2;
    }

    const QFileInfo fi(cmdArgs.filePath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << cmdArgs.filePath << Qt::endl;
        return 1;
    }

    if (!initOgreHeadless()) return 1;

    const bool rewrite = !cmdArgs.outputPath.isEmpty();
    SentryReporter::addBreadcrumb("cli.vertex-cache",
        QString("Vertex-cache .%1%2").arg(fi.suffix(), rewrite ? " rewrite" : " analyze"));
    SentryReporter::addBreadcrumb("file.import",
        QString("Importing %1").arg(fi.absoluteFilePath()));

    MeshImporterExporter::importer({fi.absoluteFilePath()}, 0);
    const auto& entities = Manager::getSingleton()->getEntities();
    if (entities.isEmpty()) {
        err() << "Error: Failed to load file: " << cmdArgs.filePath << Qt::endl;
        return 1;
    }

    VertexCacheReport aggregate;
    for (Ogre::Entity* entity : entities) {
        VertexCacheOptimizer::mergeReport(
            aggregate, VertexCacheOptimizer::analyzeEntity(entity, rewrite));
    }
    VertexCacheOptimizer::finalize(aggregate);

    if (rewrite) {
        if (const int rc = exportRewrittenMesh(entities, fi, cmdArgs.outputPath); rc != 0)
            return rc;
    }

    emitVertexCacheReport(aggregate, fi, cmdArgs.outputPath, cmdArgs.jsonOutput);
    return 0;
}

namespace {

struct DecimateCmdArgs {
    QString filePath;
    QString outputPath;
    bool jsonOutput = false;
    double reduction = -1.0;  // -1 = unset (only one of reduction / targetTris / targetVerts wins)
    int targetTris = -1;
    int targetVerts = -1;
    QString algo = "ogre";    // "ogre" (default) or "meshopt". Same options as `qtmesh lod --algo`.
};

// Parse a numeric --target-* flag strictly: any non-numeric input (e.g. a
// typo like `--target-tris foo`) is rejected with an error rather than
// silently falling through to 0 (which clampReduction would interpret as a
// 95% reduction — a destructive mismatch). Returns true on success.
bool parseStrictInt(const QString& flag, const QString& raw, int& out)
{
    bool ok = false;
    const int v = raw.toInt(&ok);
    if (!ok) {
        err() << "Error: " << flag << " expects an integer, got: " << raw << Qt::endl;
        return false;
    }
    out = v;
    return true;
}

bool parseStrictDouble(const QString& flag, const QString& raw, double& out)
{
    bool ok = false;
    const double v = raw.toDouble(&ok);
    if (!ok) {
        err() << "Error: " << flag << " expects a number, got: " << raw << Qt::endl;
        return false;
    }
    out = v;
    return true;
}

// Apply one argv[i] token to `out`. `i` is updated when a value-taking flag
// consumes its successor. Returns 1 on success, 0 on parse error.
int applyDecimateArg(const QString& arg, int argc, char* argv[], int& i,
                     DecimateCmdArgs& out)
{
    if (arg == "decimate" || arg == "--cli") return 1;
    if (arg == "--json")          { out.jsonOutput = true; return 1; }
    if (arg == "-o" && i < argc)  { out.outputPath = argv[i++]; return 1; }
    if (arg == "--reduction" && i < argc) {
        return parseStrictDouble("--reduction",
                                 QString::fromLocal8Bit(argv[i++]),
                                 out.reduction) ? 1 : 0;
    }
    if (arg == "--target-tris" && i < argc) {
        return parseStrictInt("--target-tris",
                              QString::fromLocal8Bit(argv[i++]),
                              out.targetTris) ? 1 : 0;
    }
    if (arg == "--target-verts" && i < argc) {
        return parseStrictInt("--target-verts",
                              QString::fromLocal8Bit(argv[i++]),
                              out.targetVerts) ? 1 : 0;
    }
    if (arg == "--algo" && i < argc) {
        const QString val = QString::fromLocal8Bit(argv[i++]).toLower();
        if (val != "ogre" && val != "meshopt") {
            err() << "Error: --algo must be 'ogre' or 'meshopt' (got '" << val << "')." << Qt::endl;
            return 0;
        }
        out.algo = val;
        return 1;
    }
    if (!arg.startsWith("-") && out.filePath.isEmpty()) out.filePath = arg;
    return 1;
}

// Returns 1 on success, 0 on usage error (callers should return 2).
int parseDecimateArgs(int argc, char* argv[], DecimateCmdArgs& out)
{
    int i = 1;
    while (i < argc) {
        const QString arg(argv[i]);
        ++i;
        if (applyDecimateArg(arg, argc, argv, i, out) == 0) return 0;
    }
    if (out.filePath.isEmpty()) return 0;

    // Enforce exactly one target mode — "at least one" lets the user pass
    // ambiguous combinations like --reduction 0.5 --target-tris 1000.
    if (const int modesProvided = (out.reduction >= 0.0 ? 1 : 0)
                                + (out.targetTris >= 0 ? 1 : 0)
                                + (out.targetVerts >= 0 ? 1 : 0);
        modesProvided > 1) {
        err() << "Error: pass exactly one of --reduction / --target-tris / --target-verts."
              << Qt::endl;
        return 0;
    }
    return 1;
}

double resolveReduction(const DecimateCmdArgs& args, int currentTris, int currentVerts)
{
    if (args.reduction >= 0.0)      return MeshDecimator::clampReduction(args.reduction);
    if (args.targetTris >= 0)       return MeshDecimator::reductionFromTargetTris(currentTris, args.targetTris);
    if (args.targetVerts >= 0)      return MeshDecimator::reductionFromTargetVerts(currentVerts, args.targetVerts);
    return 0.0;
}

void emitDecimationReport(const DecimationReport& report, const QFileInfo& fi,
                          const QString& outputPath, bool jsonOutput)
{
    if (jsonOutput) {
        QJsonObject obj = MeshDecimator::toJson(report);
        obj["file"] = fi.fileName();
        obj["output"] = QFileInfo(outputPath).fileName();
        cliWrite(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented)));
    } else {
        cliWrite(QString("File: %1 -> %2\n")
                     .arg(fi.fileName(), QFileInfo(outputPath).fileName()));
        cliWrite(MeshDecimator::toText(report));
    }
}

} // namespace

int CLIPipeline::cmdDecimate(int argc, char* argv[])
{
    DecimateCmdArgs cmdArgs;
    if (parseDecimateArgs(argc, argv, cmdArgs) == 0) {
        // parseDecimateArgs already printed a specific error to err() — only
        // emit the generic usage banner when no file was given at all.
        if (cmdArgs.filePath.isEmpty()) {
            err() << "Error: No input file specified." << Qt::endl;
            err() << "Usage: qtmesh decimate <file> -o <output> "
                     "(--reduction <r> | --target-tris N | --target-verts N) "
                     "[--algo ogre|meshopt] [--json]"
                  << Qt::endl;
        }
        return 2;
    }
    if (cmdArgs.outputPath.isEmpty()) {
        err() << "Error: --output (-o) is required for decimate (this is a destructive op; "
                 "we never overwrite the input)." << Qt::endl;
        return 2;
    }
    if (cmdArgs.reduction < 0 && cmdArgs.targetTris < 0 && cmdArgs.targetVerts < 0) {
        err() << "Error: provide one of --reduction <r>, --target-tris N, --target-verts N." << Qt::endl;
        return 2;
    }

    const QFileInfo fi(cmdArgs.filePath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << cmdArgs.filePath << Qt::endl;
        return 1;
    }

    // Refuse to overwrite the source asset. The earlier error promises we
    // never do this; enforce it by comparing canonical paths (handles
    // symlinks and relative paths). When the output file doesn't exist yet,
    // QFileInfo::canonicalFilePath() returns empty — fall back to absolute.
    const QFileInfo outFi(cmdArgs.outputPath);
    const QString inCanon = fi.canonicalFilePath().isEmpty()
                                ? fi.absoluteFilePath() : fi.canonicalFilePath();
    const QString outCanon = outFi.canonicalFilePath().isEmpty()
                                ? outFi.absoluteFilePath() : outFi.canonicalFilePath();
    if (inCanon == outCanon) {
        err() << "Error: -o points to the input file. Decimation is destructive; "
                 "choose a different output path." << Qt::endl;
        return 2;
    }

    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb("cli.decimate",
        QString("Decimate .%1").arg(fi.suffix()));
    SentryReporter::addBreadcrumb("file.import",
        QString("Importing %1").arg(fi.absoluteFilePath()));

    MeshImporterExporter::importer({fi.absoluteFilePath()}, 0);
    const auto& entities = Manager::getSingleton()->getEntities();
    if (entities.isEmpty()) {
        err() << "Error: Failed to load file: " << cmdArgs.filePath << Qt::endl;
        return 1;
    }
    // Multi-entity scenes: refuse rather than silently decimate the first
    // entity and exporting a partially-reduced scene. Whole-scene decimation
    // is a future-slice feature; today's contract is one entity, one output.
    if (entities.size() > 1) {
        err() << "Error: " << cmdArgs.filePath << " contains "
              << entities.size() << " mesh entities. qtmesh decimate currently "
              << "supports one entity per file — split the source or run a "
              << "follow-up scene-decimation slice when that lands." << Qt::endl;
        return 1;
    }

    Ogre::Entity* entity = entities.first();

    // Count current tris / verts to resolve target-based reductions.
    int currentTris = 0;
    int currentVerts = 0;
    MeshDecimator::countBaseline(entity, currentTris, currentVerts);

    const double reduction = resolveReduction(cmdArgs, currentTris, currentVerts);
    if (reduction <= 0.0) {
        err() << "Note: target equals or exceeds current count; nothing to do." << Qt::endl;
        // Still produce a no-op output file so callers can rely on the path existing.
    }

    const auto algoEnum = (cmdArgs.algo == "meshopt")
        ? MeshDecimator::Algorithm::Meshopt
        : MeshDecimator::Algorithm::Ogre;
    const DecimationReport report = MeshDecimator::decimateEntity(entity, reduction, algoEnum);
    if (!report.applied && reduction > 0.0) {
        err() << "Error: Decimation failed (" << cmdArgs.algo << "). The mesh may not be "
                 "suitable for in-place reduction (e.g. zero index data)." << Qt::endl;
        return 1;
    }

    const auto* node = entity->getParentSceneNode();
    // outFi already declared earlier (canonical-path guard); reuse it.
    const QString fmt = formatForExtension(cmdArgs.outputPath);
    SentryReporter::addBreadcrumb("file.export",
        QString("Exporting %1").arg(outFi.absoluteFilePath()));
    if (MeshImporterExporter::exporter(node, outFi.absoluteFilePath(), fmt) != 0) {
        SentryReporter::captureMessage(
            QString("CLI decimate: export failed (.%1 -> .%2)")
                .arg(fi.suffix(), outFi.suffix()), "error");
        err() << "Error: Export failed." << Qt::endl;
        return 1;
    }

    emitDecimationReport(report, fi, cmdArgs.outputPath, cmdArgs.jsonOutput);
    if (report.applied)
        GamificationManager::noteOperation(
            QStringLiteral("decimate_lod"),
            {{QStringLiteral("tris_before"), report.totalTrianglesBefore},
             {QStringLiteral("tris_after"), report.totalTrianglesAfter}},
            GamificationManager::Surface::Cli);
    return 0;
}

// ─── Phase 6 slice G: qtmesh optimize ────────────────────────────────
//
// Sequences the slice C / C4 / D optimizations end-to-end on a single
// asset and writes the result to `-o <path>`. Reuses the same Ogre
// scene the rest of the CLI flows through, so each stage operates on
// the output of the previous one with no intermediate file I/O.

namespace {

struct OptimizeCmdArgs {
    QString filePath;
    QString outputPath;
    bool jsonOutput = false;
    bool vertexCache = false;       // explicit toggle (-= --vertex-cache)
    bool simplifyAnim = false;      // explicit toggle (-= --simplify-anim)
    bool decimateRequested = false; // any of --reduction/--target-tris/--target-verts
    double reduction = -1.0;
    int targetTris = -1;
    int targetVerts = -1;
    // Animation simplify tolerances (defaults match AnimationMerger Balanced)
    // Defaults match AnimationMerger::SimplifyTolerances{} — Conservative
    // since simplify is destructive. Override via --simplify-translation-tol /
    // --simplify-rotation-deg-tol / --simplify-scale-tol when you want
    // Balanced (1e-3 / 0.5° / 1e-3) or Aggressive (1e-2 / 1° / 1e-2)
    // reduction at the cost of perceptible drift. The shorthand
    // --simplify-preset {conservative|balanced|aggressive} sets all three
    // in one go; reject if combined with an explicit per-axis flag (#509).
    float animTranslationTol = 1e-4f;
    float animRotationDegTol = 0.05f;
    float animScaleTol       = 1e-4f;
    QString simplifyPreset;         // empty when not set; "" / "conservative" / "balanced" / "aggressive"
    bool sawExplicitTol = false;    // any --simplify-*-tol flag explicitly given
    bool explicitFlags = false;     // any optimization flag was supplied?
};

int applyOptimizeArg(const QString& arg, int argc, char* argv[], int& i,
                     OptimizeCmdArgs& out)
{
    if (arg == "optimize" || arg == "--cli") return 1;
    if (arg == "--json")            { out.jsonOutput = true; return 1; }
    if (arg == "-o" && i < argc)    { out.outputPath = argv[i++]; return 1; }
    if (arg == "--vertex-cache")    { out.vertexCache = true; out.explicitFlags = true; return 1; }
    if (arg == "--simplify-anim")   { out.simplifyAnim = true; out.explicitFlags = true; return 1; }
    if (arg == "--all") {
        out.vertexCache = true;
        out.simplifyAnim = true;
        out.explicitFlags = true;
        return 1;
    }
    if (arg == "--reduction" && i < argc) {
        out.decimateRequested = true; out.explicitFlags = true;
        if (!parseStrictDouble("--reduction",
                               QString::fromLocal8Bit(argv[i++]),
                               out.reduction)) return 0;
        if (out.reduction < 0.0) {
            err() << "Error: --reduction must be >= 0 (got " << out.reduction << ")" << Qt::endl;
            return 0;
        }
        return 1;
    }
    if (arg == "--target-tris" && i < argc) {
        out.decimateRequested = true; out.explicitFlags = true;
        if (!parseStrictInt("--target-tris",
                            QString::fromLocal8Bit(argv[i++]),
                            out.targetTris)) return 0;
        if (out.targetTris < 0) {
            err() << "Error: --target-tris must be >= 0 (got " << out.targetTris << ")" << Qt::endl;
            return 0;
        }
        return 1;
    }
    if (arg == "--target-verts" && i < argc) {
        out.decimateRequested = true; out.explicitFlags = true;
        if (!parseStrictInt("--target-verts",
                            QString::fromLocal8Bit(argv[i++]),
                            out.targetVerts)) return 0;
        if (out.targetVerts < 0) {
            err() << "Error: --target-verts must be >= 0 (got " << out.targetVerts << ")" << Qt::endl;
            return 0;
        }
        return 1;
    }
    if (arg == "--simplify-translation-tol" && i < argc) {
        double v = 0.0;
        if (!parseStrictDouble("--simplify-translation-tol",
                               QString::fromLocal8Bit(argv[i++]), v)) return 0;
        out.animTranslationTol = static_cast<float>(v);
        out.sawExplicitTol = true;
        return 1;
    }
    if (arg == "--simplify-rotation-deg-tol" && i < argc) {
        double v = 0.0;
        if (!parseStrictDouble("--simplify-rotation-deg-tol",
                               QString::fromLocal8Bit(argv[i++]), v)) return 0;
        out.animRotationDegTol = static_cast<float>(v);
        out.sawExplicitTol = true;
        return 1;
    }
    if (arg == "--simplify-scale-tol" && i < argc) {
        double v = 0.0;
        if (!parseStrictDouble("--simplify-scale-tol",
                               QString::fromLocal8Bit(argv[i++]), v)) return 0;
        out.animScaleTol = static_cast<float>(v);
        out.sawExplicitTol = true;
        return 1;
    }
    if (arg == "--simplify-preset" && i < argc) {
        out.simplifyPreset = QString::fromLocal8Bit(argv[i++]).toLower();
        return 1;
    }
    if (!arg.startsWith("-") && out.filePath.isEmpty()) out.filePath = arg;
    return 1;
}

int parseOptimizeArgs(int argc, char* argv[], OptimizeCmdArgs& out)
{
    int i = 1;
    while (i < argc) {
        const QString arg(argv[i]);
        ++i;
        if (applyOptimizeArg(arg, argc, argv, i, out) == 0) return 0;
    }
    if (out.filePath.isEmpty()) return 0;

    // Same exactly-one-target rule the decimate subcommand enforces.
    if (const int modes = (out.reduction >= 0.0 ? 1 : 0)
                        + (out.targetTris  >= 0 ? 1 : 0)
                        + (out.targetVerts >= 0 ? 1 : 0);
        modes > 1) {
        err() << "Error: pass at most one of --reduction / --target-tris / --target-verts."
              << Qt::endl;
        return 0;
    }

    // --simplify-preset: shorthand for the three --simplify-*-tol flags.
    // Resolve via AnimationMerger so CLI / Inspector / MCP / scan-engine
    // all consume the same preset table (#509). Reject combining with
    // explicit per-axis flags — letting both through silently picks one
    // over the other and surprises the caller.
    if (!out.simplifyPreset.isEmpty()) {
        if (out.sawExplicitTol) {
            err() << "Error: --simplify-preset cannot be combined with explicit "
                     "--simplify-translation-tol / --simplify-rotation-deg-tol / "
                     "--simplify-scale-tol. Use one or the other." << Qt::endl;
            return 0;
        }
        bool ok = false;
        const auto tol =
            AnimationMerger::tolerancesForPreset(out.simplifyPreset.toStdString(), &ok);
        if (!ok) {
            err() << "Error: --simplify-preset must be one of "
                     "{conservative, balanced, aggressive} (got '"
                  << out.simplifyPreset << "')." << Qt::endl;
            return 0;
        }
        out.animTranslationTol = tol.translation;
        out.animRotationDegTol = tol.rotationDeg;
        out.animScaleTol       = tol.scale;
    }

    // Default selection. The non-destructive optimizations
    // (vertex-cache + simplify-anim) run by default unless the user
    // explicitly disabled them by listing only --vertex-cache or only
    // --simplify-anim. Decimation always requires an explicit target.
    //
    // Heuristic: when at least one *non-decimate* flag was given, we
    // honor the user's exact selection. When only --reduction /
    // --target-* was given (with no --vertex-cache / --simplify-anim /
    // --all), enable the non-destructive defaults too — "decimate this
    // and clean it up" is what users mean.
    const bool anyNonDecimateFlag = out.vertexCache || out.simplifyAnim;
    if (!anyNonDecimateFlag) {
        out.vertexCache = true;
        out.simplifyAnim = true;
    }
    return 1;
}

struct StageReport {
    QString name;
    bool applied = false;
    QString summary;
    QJsonObject details;
};

void emitOptimizeReport(const QFileInfo& srcFi, const QString& outputPath,
                        qint64 srcBytes, qint64 outBytes,
                        const QList<StageReport>& stages, bool jsonOutput)
{
    if (jsonOutput) {
        QJsonObject root;
        root["file"] = srcFi.fileName();
        root["output"] = QFileInfo(outputPath).fileName();
        root["inputBytes"] = srcBytes;
        root["outputBytes"] = outBytes;
        const qint64 delta = srcBytes - outBytes;
        root["bytesDelta"] = delta;
        if (srcBytes > 0)
            root["bytesDeltaPct"] = 100.0 * static_cast<double>(delta) / static_cast<double>(srcBytes);
        QJsonArray stagesArr;
        for (const auto& s : stages) {
            QJsonObject o;
            o["name"] = s.name;
            o["applied"] = s.applied;
            if (!s.summary.isEmpty()) o["summary"] = s.summary;
            if (!s.details.isEmpty()) o["details"] = s.details;
            stagesArr.append(o);
        }
        root["stages"] = stagesArr;
        cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
        return;
    }
    cliWrite(QString("File: %1 -> %2\n")
                 .arg(srcFi.fileName(), QFileInfo(outputPath).fileName()));
    cliWrite(QString("Mesh Optimization\n=================\n\n"));
    for (const auto& s : stages) {
        cliWrite(QString("  [%1] %2: %3\n")
                     .arg(s.applied ? QStringLiteral("OK") : QStringLiteral("--"))
                     .arg(s.name)
                     .arg(s.summary.isEmpty() ? QStringLiteral("skipped") : s.summary));
    }
    const qint64 delta = srcBytes - outBytes;
    const double pct = (srcBytes > 0)
        ? 100.0 * static_cast<double>(delta) / static_cast<double>(srcBytes)
        : 0.0;
    cliWrite(QString("\n  %1 KB -> %2 KB  (%3 KB %4, %5%)\n")
                 .arg(srcBytes / 1024)
                 .arg(outBytes / 1024)
                 .arg(qAbs(delta) / 1024)
                 .arg(delta >= 0 ? QStringLiteral("saved") : QStringLiteral("grew"))
                 .arg(QString::number(pct, 'f', 1)));
}

} // namespace

int CLIPipeline::cmdOptimize(int argc, char* argv[])
{
    OptimizeCmdArgs cmdArgs;
    if (parseOptimizeArgs(argc, argv, cmdArgs) == 0) {
        if (cmdArgs.filePath.isEmpty()) {
            err() << "Error: No input file specified." << Qt::endl;
            err() << "Usage: qtmesh optimize <file> -o <output> [flags] [--json]" << Qt::endl;
            err() << "  Flags: --vertex-cache  --simplify-anim  --all" << Qt::endl;
            err() << "         --reduction <r> | --target-tris N | --target-verts N" << Qt::endl;
            err() << "         --simplify-translation-tol T  --simplify-rotation-deg-tol D  --simplify-scale-tol S" << Qt::endl;
            err() << "         --simplify-preset {conservative|balanced|aggressive}" << Qt::endl;
        }
        return 2;
    }
    if (cmdArgs.outputPath.isEmpty()) {
        err() << "Error: --output (-o) is required for optimize." << Qt::endl;
        return 2;
    }
    const QFileInfo fi(cmdArgs.filePath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << cmdArgs.filePath << Qt::endl;
        return 1;
    }

    // Refuse to overwrite the source asset (same guard as decimate; the
    // optimize pipeline is at least as destructive when --reduction is set).
    const QFileInfo outFi(cmdArgs.outputPath);
    const QString inCanon = fi.canonicalFilePath().isEmpty()
                                ? fi.absoluteFilePath() : fi.canonicalFilePath();
    const QString outCanon = outFi.canonicalFilePath().isEmpty()
                                ? outFi.absoluteFilePath() : outFi.canonicalFilePath();
    if (inCanon == outCanon) {
        err() << "Error: -o points to the input file. optimize is potentially "
                 "destructive (decimation, anim simplify) — choose a different output path." << Qt::endl;
        return 2;
    }

    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb("cli.optimize",
        QString("Optimize .%1 vertex_cache=%2 simplify_anim=%3 decimate=%4")
            .arg(fi.suffix())
            .arg(cmdArgs.vertexCache).arg(cmdArgs.simplifyAnim)
            .arg(cmdArgs.decimateRequested));
    SentryReporter::addBreadcrumb("file.import",
        QString("Importing %1").arg(fi.absoluteFilePath()));

    QList<Ogre::SkeletonPtr> animOnlySkeletons;
    MeshImporterExporter::importer({fi.absoluteFilePath()}, 0, &animOnlySkeletons);
    const auto& entities = Manager::getSingleton()->getEntities();
    if (entities.isEmpty()) {
        err() << "Error: Failed to load file: " << cmdArgs.filePath << Qt::endl;
        return 1;
    }
    // Same one-entity contract as decimate — multi-entity scene support is
    // deferred to a future slice (issue tracker pickup).
    if (cmdArgs.decimateRequested && entities.size() > 1) {
        err() << "Error: " << cmdArgs.filePath << " contains "
              << entities.size() << " mesh entities. qtmesh optimize with "
              << "--reduction / --target-* currently supports one entity per file." << Qt::endl;
        return 1;
    }

    QList<StageReport> stages;

    // Stage 1: vertex-cache reorder (per submesh, every entity in the scene).
    if (cmdArgs.vertexCache) {
        StageReport s;
        s.name = "vertex-cache";
        VertexCacheReport aggregate;
        for (Ogre::Entity* entity : entities) {
            VertexCacheOptimizer::mergeReport(
                aggregate, VertexCacheOptimizer::analyzeEntity(entity, /*rewrite=*/true));
        }
        VertexCacheOptimizer::finalize(aggregate);
        s.applied = aggregate.totalReordered > 0 || aggregate.totalTriangles > 0;
        s.summary = QString("ACMR %1 -> %2 across %3 triangles, %4 submeshes rewritten")
                        .arg(QString::number(aggregate.weightedAcmrBefore, 'f', 3))
                        .arg(QString::number(aggregate.weightedAcmrAfter, 'f', 3))
                        .arg(aggregate.totalTriangles)
                        .arg(aggregate.totalReordered);
        s.details = VertexCacheOptimizer::toJson(aggregate);
        stages.append(s);
    }

    // Stage 2: decimation (single entity, slice D code path).
    if (cmdArgs.decimateRequested) {
        StageReport s;
        s.name = "decimate";
        Ogre::Entity* entity = entities.first();
        int currentTris = 0, currentVerts = 0;
        MeshDecimator::countBaseline(entity, currentTris, currentVerts);

        double reduction = 0.0;
        if (cmdArgs.reduction >= 0.0)
            reduction = MeshDecimator::clampReduction(cmdArgs.reduction);
        else if (cmdArgs.targetTris >= 0)
            reduction = MeshDecimator::reductionFromTargetTris(currentTris, cmdArgs.targetTris);
        else if (cmdArgs.targetVerts >= 0)
            reduction = MeshDecimator::reductionFromTargetVerts(currentVerts, cmdArgs.targetVerts);

        if (reduction <= 0.0) {
            s.applied = false;
            s.summary = "target equals or exceeds current count; nothing to do";
        } else {
            const DecimationReport report = MeshDecimator::decimateEntity(entity, reduction);
            s.applied = report.applied;
            s.summary = QString("%1% triangle reduction (%2 -> %3)")
                            .arg(QString::number(100.0 * report.effectiveReduction(), 'f', 1))
                            .arg(report.totalTrianglesBefore)
                            .arg(report.totalTrianglesAfter);
            s.details = MeshDecimator::toJson(report);
            if (report.applied)
                GamificationManager::noteOperation(
                    QStringLiteral("optimize"),
                    {{QStringLiteral("tris_before"), report.totalTrianglesBefore},
                     {QStringLiteral("tris_after"), report.totalTrianglesAfter}},
                    GamificationManager::Surface::Cli);
            // Mirror cmdDecimate: when a positive reduction was asked for
            // but didn't apply, that's a hard error — the asset isn't
            // suitable for in-place reduction. Don't silently emit a
            // success report.
            if (!report.applied) {
                stages.append(s);
                err() << "Error: Decimation failed (MeshLodGenerator). The mesh may not "
                         "be suitable for in-place reduction (e.g. zero index data)." << Qt::endl;
                emitOptimizeReport(fi, cmdArgs.outputPath, fi.size(), 0, stages, cmdArgs.jsonOutput);
                return 1;
            }
        }
        stages.append(s);
    }

    // Stage 3: animation simplify (same analyzer + same tolerances as
    // `qtmesh anim --simplify` and the Inspector "Simplify" button).
    // Walks *every* skeleton — multi-entity scenes (different mesh files
    // merged into one optimize call, or co-loaded animation-only skeletons)
    // had only the first one simplified before; now they all get the same
    // treatment.
    if (cmdArgs.simplifyAnim) {
        StageReport s;
        s.name = "simplify-anim";
        AnimationMerger::SimplifyTolerances tol;
        tol.translation = cmdArgs.animTranslationTol;
        tol.rotationDeg = cmdArgs.animRotationDegTol;
        tol.scale       = cmdArgs.animScaleTol;

        int totalRemoved = 0;
        long long totalKeysBefore = 0;
        QList<Ogre::SkeletonPtr> skels;
        std::set<std::string> seenSkelNames;
        for (Ogre::Entity* entity : entities) {
            if (!entity || !entity->hasSkeleton()) continue;
            Ogre::SkeletonPtr s2;
            if (auto* mesh = entity->getMesh().get())
                s2 = mesh->getSkeleton();
            if (s2 && seenSkelNames.insert(s2->getName()).second)
                skels.append(s2);
        }
        for (const auto& s2 : animOnlySkeletons) {
            if (s2 && seenSkelNames.insert(s2->getName()).second)
                skels.append(s2);
        }

        for (const Ogre::SkeletonPtr& skel : skels) {
            for (unsigned short ai = 0; ai < skel->getNumAnimations(); ++ai) {
                const Ogre::Animation* a = skel->getAnimation(ai);
                if (!a) continue;
                for (const auto& [handle, track] : a->_getNodeTrackList()) {
                    Q_UNUSED(handle);
                    if (track) totalKeysBefore += track->getNumKeyFrames();
                }
            }
            // Snapshot names first — simplifyAnimation invalidates the
            // animation pointers when it rewrites tracks in place.
            std::vector<std::string> names;
            names.reserve(skel->getNumAnimations());
            for (unsigned short ai = 0; ai < skel->getNumAnimations(); ++ai)
                names.push_back(skel->getAnimation(ai)->getName());
            for (const auto& n : names)
                totalRemoved += AnimationMerger::simplifyAnimation(skel.get(), n, tol);
        }

        s.applied = totalRemoved > 0;
        if (skels.isEmpty())
            s.summary = "no skeleton / animations to simplify";
        else if (totalRemoved <= 0)
            s.summary = "no additional simplification within configured tolerances";
        else
            s.summary = QString("removed %1 / %2 keyframes (%3%) across %4 skeleton(s)")
                            .arg(totalRemoved).arg(totalKeysBefore)
                            .arg(totalKeysBefore > 0
                                ? QString::number(100.0 * totalRemoved / static_cast<double>(totalKeysBefore), 'f', 1)
                                : QString("0.0"))
                            .arg(skels.size());
        QJsonObject d;
        d["removed"] = totalRemoved;
        d["totalKeyframesBefore"] = static_cast<qint64>(totalKeysBefore);
        d["skeletons"] = skels.size();
        s.details = d;
        stages.append(s);
    }

    // Export the (possibly mutated) scene rooted at the first entity. The
    // anim-simplify stage rewrites the skeleton's animation tracks in
    // place; refreshAvailableAnimationState() picks up the new tracks for
    // any per-entity AnimationState cache.
    Ogre::Entity* entity = entities.first();
    if (entity) entity->refreshAvailableAnimationState();
    const auto* node = entity->getParentSceneNode();
    const QString fmt = formatForExtension(cmdArgs.outputPath);
    SentryReporter::addBreadcrumb("file.export",
        QString("Exporting %1").arg(outFi.absoluteFilePath()));
    if (MeshImporterExporter::exporter(node, outFi.absoluteFilePath(), fmt) != 0) {
        err() << "Error: Export failed." << Qt::endl;
        return 1;
    }

    const qint64 srcBytes = fi.size();
    const qint64 outBytes = QFileInfo(cmdArgs.outputPath).size();
    emitOptimizeReport(fi, cmdArgs.outputPath, srcBytes, outBytes, stages, cmdArgs.jsonOutput);
    return 0;
}

bool CLIPipeline::paintBakeToDirectory(const QString& inputPath,
                                       const QString& targetId,
                                       const QString& outputDir,
                                       int resolution,
                                       const QString& namePrefix,
                                       bool writeSidecar,
                                       QStringList& writtenOut,
                                       QStringList& inputChannelsOut,
                                       QString& errorOut)
{
    PaintBakeTargets::Target target{};
    if (!PaintBakeTargets::targetFromId(targetId, target)) {
        errorOut = QStringLiteral("Unknown target '%1'.").arg(targetId);
        return false;
    }
    if (resolution < 0) {
        errorOut = QStringLiteral("Resolution must be 0 (keep source) or positive.");
        return false;
    }
    if (outputDir.trimmed().isEmpty()) {
        errorOut = QStringLiteral("An output directory is required.");
        return false;
    }

    if (!initOgreHeadless()) {
        errorOut = QStringLiteral("Failed to initialise the render system.");
        return false;
    }

    const QFileInfo fi(inputPath);
    if (!fi.exists()) {
        errorOut = QStringLiteral("Input file not found: %1").arg(inputPath);
        return false;
    }
    MeshImporterExporter::importer({fi.absoluteFilePath()});
    auto& entities = Manager::getSingleton()->getEntities();
    if (entities.isEmpty()) {
        errorOut = QStringLiteral("Could not import '%1'.").arg(inputPath);
        return false;
    }

    // Collect the material's PBR slots. Slot names are the canonical ones the
    // importer binds (see MaterialProcessor), so this agrees with what the
    // in-editor channel router uses.
    QMap<QString, QString> slotToTexture;
    for (auto* obj : entities) {
        // getEntities() returns MovableObjects; ManualObjects would crash a
        // blind static_cast (see the Ogre pitfalls note in CLAUDE.md).
        if (!obj || obj->getMovableType() != "Entity") continue;
        auto* ent = static_cast<Ogre::Entity*>(obj);
        for (unsigned int s = 0; s < ent->getNumSubEntities(); ++s) {
            const auto& mat = ent->getSubEntity(s)->getMaterial();
            if (!mat || !mat->getTechnique(0) || !mat->getTechnique(0)->getPass(0))
                continue;
            for (auto* tus : mat->getTechnique(0)->getPass(0)->getTextureUnitStates()) {
                if (tus->getContentType() != Ogre::TextureUnitState::CONTENT_NAMED)
                    continue;
                const QString slot = QString::fromStdString(tus->getName());
                const QString tex = QString::fromStdString(tus->getTextureName());
                if (slot.isEmpty() || tex.isEmpty()) continue;
                if (!slotToTexture.contains(slot)) slotToTexture.insert(slot, tex);
            }
        }
    }

    // Resolve a slot's texture to a QImage through Ogre's resource system, so
    // textures found via resources.cfg work the same as ones beside the mesh.
    const auto loadSlot = [&](const char* slot) -> QImage {
        const auto it = slotToTexture.constFind(QString::fromLatin1(slot));
        if (it == slotToTexture.constEnd()) return {};
        const QString texName = it.value();

        // EMBEDDED textures first. FBX assets routinely carry their textures
        // inline (Rumba Dancing.fbx does), so they are not on disk and Ogre's
        // resource lookup cannot find them — the importer stashes the raw bytes
        // in EmbeddedTextureCache precisely for this case. Trying the resource
        // system alone made every such asset report "no PBR texture slots
        // found" despite the slots being present and correctly named.
        const std::vector<uint8_t> embedded =
            EmbeddedTextureCache::retrieve(texName.toStdString());
        if (!embedded.empty()) {
            QImage img;
            if (img.loadFromData(embedded.data(),
                                 static_cast<int>(embedded.size())))
                return img;
        }

        // Then a plain file, resolved next to the mesh or via resources.cfg.
        QImage direct;
        if (direct.load(texName)) return direct;
        const QString beside = fi.dir().filePath(texName);
        if (direct.load(beside)) return direct;

        // Finally Ogre's resource system, for textures reachable only through a
        // registered location. QImage cannot read Ogre's in-memory pixel
        // formats directly, so this path round-trips through a temp PNG.
        try {
            Ogre::Image oimg;
            oimg.load(texName.toStdString(),
                      Ogre::ResourceGroupManager::AUTODETECT_RESOURCE_GROUP_NAME);
            const QString tmp = QDir(QDir::tempPath())
                .filePath(QStringLiteral("qtmesh_paintbake_%1.png").arg(slot));
            oimg.save(tmp.toStdString());
            QImage img;
            const bool ok = img.load(tmp);
            QFile::remove(tmp);
            if (ok) return img;
        } catch (const Ogre::Exception&) {
            // Not locatable: fall through to a null image, which the caller
            // reports as "this channel had no source".
        }
        return {};
    };

    PaintBakeTargets::ChannelImages channels;
    channels.baseColor = loadSlot("albedo");
    if (channels.baseColor.isNull()) channels.baseColor = loadSlot("diffuse_map");
    channels.normal    = loadSlot("normal_map");
    channels.roughness = loadSlot("roughness");
    channels.metallic  = loadSlot("metallic");
    channels.ao        = loadSlot("ao");
    channels.emissive  = loadSlot("emissive");

    if (channels.empty()) {
        errorOut = QStringLiteral(
            "No PBR texture slots found on '%1'. paint-bake repacks EXISTING "
            "textures; there is nothing to bake.").arg(inputPath);
        return false;
    }

    PaintBakeTargets::Options opt;
    opt.target = target;
    opt.resolution = resolution;
    opt.namePrefix = namePrefix.trimmed();

    const PaintBakeTargets::Result res = PaintBakeTargets::build(channels, opt);
    if (!res.ok) {
        errorOut = res.error.isEmpty() ? QStringLiteral("Bake failed.") : res.error;
        return false;
    }

    QDir dir(outputDir);
    if (!dir.exists() && !QDir().mkpath(outputDir)) {
        errorOut = QStringLiteral("Could not create '%1'.").arg(outputDir);
        return false;
    }

    QStringList& written = writtenOut;
    written.clear();
    for (const auto& t : res.textures) {
        const QString stem = opt.namePrefix.isEmpty()
                                 ? t.suffix
                                 : (opt.namePrefix + QStringLiteral("_") + t.suffix);
        const QString path = dir.filePath(stem + QStringLiteral(".png"));
        if (!t.image.save(path)) {
            errorOut = QStringLiteral("Could not write '%1'.").arg(path);
            return false;
        }
        written << path;
    }
    if (!res.godotResource.isEmpty()) {
        const QString stem = opt.namePrefix.isEmpty() ? QStringLiteral("material")
                                                      : opt.namePrefix;
        QFile f(dir.filePath(stem + QStringLiteral(".tres")));
        if (f.open(QIODevice::WriteOnly | QIODevice::Text))
            f.write(res.godotResource.toUtf8());
    }
    QStringList& inputChannels = inputChannelsOut;
    inputChannels.clear();
    if (!channels.baseColor.isNull()) inputChannels << QStringLiteral("basecolor");
    if (!channels.normal.isNull())    inputChannels << QStringLiteral("normal");
    if (!channels.roughness.isNull()) inputChannels << QStringLiteral("roughness");
    if (!channels.metallic.isNull())  inputChannels << QStringLiteral("metallic");
    if (!channels.ao.isNull())        inputChannels << QStringLiteral("ao");
    if (!channels.emissive.isNull())  inputChannels << QStringLiteral("emissive");

    if (writeSidecar) {
        const QString stem = opt.namePrefix.isEmpty() ? QStringLiteral("paint_bake")
                                                      : opt.namePrefix;
        QFile f(dir.filePath(stem + QStringLiteral(".bake.json")));
        if (f.open(QIODevice::WriteOnly | QIODevice::Text))
            f.write(PaintBakeTargets::sidecarJson(opt, inputChannels, res.textures,
                                                  QFileInfo(inputPath).fileName())
                        .toUtf8());
    }

    return true;
}

int CLIPipeline::cmdPaint(int argc, char* argv[])
{
    // Parse:
    //   paint --list-stamps|--list-presets|--list-palettes [--json]
    //   paint <file> --layer list [--json]
    //   paint <file> --bake --engine <t> [--resolution N] [--prefix P] -o <dir>
    //   paint <file> --apply-stencil <img> --camera "ex,ey,ez,tx,ty,tz"
    //                [--channel <id>] [--fov D] [--resolution N] -o <out.mesh>
    QString inputPath, outputPath, engine = QStringLiteral("generic"), prefix;
    QString stencilPath, cameraSpec, channelId, layerAction;
    int resolution = 0;
    double fov = 45.0;
    bool jsonOutput = false, doBake = false;
    bool listStamps = false, listPresets = false, listPalettes = false;

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "paint" || arg == "--cli") continue;
        if (arg == "--list-stamps")   { listStamps = true; continue; }
        if (arg == "--list-presets")  { listPresets = true; continue; }
        if (arg == "--list-palettes") { listPalettes = true; continue; }
        if (arg == "--json")          { jsonOutput = true; continue; }
        if (arg == "--bake")          { doBake = true; continue; }
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) { outputPath = argv[++i]; continue; }
        // --engine is #553's name for what `paint-bake` calls --target; accept
        // both so the two commands are interchangeable.
        if ((arg == "--engine" || arg == "--target") && i + 1 < argc) { engine = argv[++i]; continue; }
        if (arg == "--prefix" && i + 1 < argc) { prefix = argv[++i]; continue; }
        // QString::toInt/toDouble return 0 on non-numeric text, so an unchecked
        // `--fov abc` would build a DEGENERATE camera that projects nothing but
        // still runs the whole import/export path, and `--resolution abc` would
        // silently keep the source size. Report a usage error instead.
        if (arg == "--resolution" && i + 1 < argc) {
            bool numOk = false;
            const QString raw(argv[++i]);
            resolution = raw.toInt(&numOk);
            if (!numOk) {
                err() << QStringLiteral("Error: --resolution '%1' is not a number.").arg(raw)
                      << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--layer" && i + 1 < argc) { layerAction = QString(argv[++i]).toLower(); continue; }
        if (arg == "--apply-stencil" && i + 1 < argc) { stencilPath = argv[++i]; continue; }
        if (arg == "--camera" && i + 1 < argc) { cameraSpec = argv[++i]; continue; }
        if (arg == "--channel" && i + 1 < argc) { channelId = QString(argv[++i]).toLower(); continue; }
        if (arg == "--fov" && i + 1 < argc) {
            bool numOk = false;
            const QString raw(argv[++i]);
            fov = raw.toDouble(&numOk);
            if (!numOk || fov <= 0.0 || fov >= 180.0) {
                err() << QStringLiteral("Error: --fov must be a number in (0,180), got '%1'.")
                             .arg(raw) << Qt::endl;
                return 2;
            }
            continue;
        }
        if (!arg.startsWith('-') && inputPath.isEmpty()) { inputPath = arg; continue; }
    }

    // ---- pure queries: no mesh, no render system ----
    if (listStamps || listPresets || listPalettes) {
        QJsonObject root;
        if (listStamps) {
            QJsonArray a;
            for (const auto& info : BrushAssetLibrary::listAssets(BrushAssetLibrary::AssetKind::Stamp)) {
                if (jsonOutput) {
                    a.append(QJsonObject{{"name", QString::fromStdString(info.name)},
                                         {"bundled", info.bundled}});
                } else {
                    cliWrite(QStringLiteral("%1%2\n")
                                 .arg(QString::fromStdString(info.name), -28)
                                 .arg(info.bundled ? QStringLiteral("(bundled)")
                                                   : QStringLiteral("(custom)")));
                }
            }
            root["stamps"] = a;
        }
        if (listPresets) {
            QJsonArray a;
            for (const auto& pr : BrushPresetLibrary::allPresets()) {
                const bool b = BrushPresetLibrary::isBundled(pr.name);
                if (jsonOutput) {
                    a.append(QJsonObject{{"name", QString::fromStdString(pr.name)},
                                         {"bundled", b}});
                } else {
                    cliWrite(QStringLiteral("%1%2\n")
                                 .arg(QString::fromStdString(pr.name), -28)
                                 .arg(b ? QStringLiteral("(bundled)")
                                        : QStringLiteral("(custom)")));
                }
            }
            root["presets"] = a;
        }
        if (listPalettes) {
            QJsonArray a;
            for (const auto& pal : ColorPaletteLibrary::allPalettes()) {
                if (jsonOutput) {
                    QJsonArray sw;
                    for (const auto& s : pal.swatches) {
                        sw.append(QStringLiteral("#%1%2%3")
                                      .arg(s.r, 2, 16, QLatin1Char('0'))
                                      .arg(s.g, 2, 16, QLatin1Char('0'))
                                      .arg(s.b, 2, 16, QLatin1Char('0')));
                    }
                    a.append(QJsonObject{{"name", QString::fromStdString(pal.name)},
                                         {"swatches", sw}});
                } else {
                    cliWrite(QStringLiteral("%1%2 swatch(es)\n")
                                 .arg(QString::fromStdString(pal.name), -28)
                                 .arg(pal.swatches.size()));
                }
            }
            root["palettes"] = a;
        }
        if (jsonOutput)
            cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
        return 0;
    }

    // ---- bake: alias onto the Slice I core so the two cannot diverge ----
    if (doBake) {
        if (inputPath.isEmpty() || outputPath.isEmpty()) {
            err() << "Error: --bake needs <file> and -o <dir>." << Qt::endl;
            return 2;
        }
        QStringList written, inputChannels;
        QString error;
        if (!paintBakeToDirectory(inputPath, engine, outputPath, resolution, prefix,
                                  /*writeSidecar=*/true, written, inputChannels, error)) {
            err() << error << Qt::endl;
            return 1;
        }
        if (jsonOutput) {
            QJsonObject root;
            root["engine"] = engine;
            root["outputDir"] = outputPath;
            QJsonArray outs;
            for (const QString& w : written) outs.append(w);
            root["written"] = outs;
            cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
        } else {
            cliWrite(QStringLiteral("Baked %1 texture(s) for '%2' into %3\n")
                         .arg(written.size()).arg(engine, outputPath));
        }
        return 0;
    }

    // ---- layer list ----
    if (!layerAction.isEmpty()) {
        if (layerAction != QLatin1String("list")) {
            err() << QStringLiteral(
                         "Error: only '--layer list' is supported headlessly.\n"
                         "Paint layers live in a live in-memory session and are not "
                         "persisted to a mesh file, so add/merge-down/flatten would "
                         "write nothing. Use --bake to write painted pixels to disk.")
                  << Qt::endl;
            return 2;
        }
        if (inputPath.isEmpty()) {
            err() << "Error: --layer list needs an input <file>." << Qt::endl;
            return 2;
        }
        if (!initOgreHeadless()) {
            err() << "Failed to initialise the render system." << Qt::endl;
            return 1;
        }
        const QFileInfo fi(inputPath);
        if (!fi.exists()) {
            err() << QStringLiteral("Input file not found: %1").arg(inputPath) << Qt::endl;
            return 1;
        }
        MeshImporterExporter::importer({fi.absoluteFilePath()});
        auto& entities = Manager::getSingleton()->getEntities();
        if (entities.isEmpty()) {
            err() << QStringLiteral("Could not import '%1'.").arg(inputPath) << Qt::endl;
            return 1;
        }
        // A freshly imported mesh has no paint session, so paintedChannelIds()
        // (which inspects live/stashed layer stacks) is always empty here. The
        // useful answer is which PBR slots the MATERIAL actually binds — that is
        // what "channels carrying texture data" means for a file on disk.
        QStringList painted;
        {
            // slot name -> channel id. paintChannelForSlotName is file-local to
            // TexturePaintController, so the mapping is spelled out here; both
            // albedo and diffuse_map are the BaseColor channel.
            struct SlotMap { const char* slot; const char* id; };
            static const SlotMap kSlots[] = {
                {"albedo",      "basecolor"},
                {"diffuse_map", "basecolor"},
                {"normal_map",  "normal"},
                {"roughness",   "roughness"},
                {"metallic",    "metallic"},
                {"ao",          "ao"},
                {"emissive",    "emissive"},
            };
            QSet<QString> seen;
            for (auto* obj : entities) {
                if (!obj || obj->getMovableType() != "Entity") continue;
                auto* ent = static_cast<Ogre::Entity*>(obj);
                for (unsigned int si = 0; si < ent->getNumSubEntities(); ++si) {
                    const auto& mat = ent->getSubEntity(si)->getMaterial();
                    if (!mat || !mat->getTechnique(0) || !mat->getTechnique(0)->getPass(0))
                        continue;
                    for (auto* tus : mat->getTechnique(0)->getPass(0)->getTextureUnitStates()) {
                        if (tus->getContentType() != Ogre::TextureUnitState::CONTENT_NAMED)
                            continue;
                        const QString slot = QString::fromStdString(tus->getName());
                        if (slot.isEmpty() || tus->getTextureName().empty()) continue;
                        for (const auto& m : kSlots) {
                            if (slot != QLatin1String(m.slot)) continue;
                            const QString id = QString::fromLatin1(m.id);
                            if (!seen.contains(id)) {
                                seen.insert(id);
                                painted << id;
                            }
                        }
                    }
                }
            }
        }
        if (jsonOutput) {
            QJsonObject root;
            root["layers"] = QJsonArray{};
            QJsonArray ch;
            for (const QString& c : painted) ch.append(c);
            root["paintedChannels"] = ch;
            root["note"] = QStringLiteral(
                "Paint layers are a live-session concept and are not stored in a "
                "mesh file; a freshly imported mesh has none. 'paintedChannels' "
                "lists the PBR slots this material binds.");
            cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
        } else {
            cliWrite(QStringLiteral("Layers: 0 (paint layers are not persisted in a mesh file)\n"));
            cliWrite(QStringLiteral("Painted channels: %1\n")
                         .arg(painted.isEmpty() ? QStringLiteral("(none)")
                                                : painted.join(QStringLiteral(", "))));
        }
        return 0;
    }

    // ---- apply-stencil with an explicit camera ----
    if (!stencilPath.isEmpty()) {
        if (inputPath.isEmpty() || outputPath.isEmpty()) {
            err() << "Error: --apply-stencil needs <file> and -o <out>." << Qt::endl;
            return 2;
        }
        // Validate --channel HERE, before any filesystem or Ogre work: fromId
        // returns Channel::Count for a typo and setActiveChannel silently
        // IGNORES an out-of-range value, so an unvalidated flag would project
        // into whatever channel was active and export a valid-looking but wrong
        // asset. An invalid FLAG is a usage error (2), so it must be reported
        // before a missing-input error (1) can mask it.
        int parsedChannel = -1;
        if (!channelId.isEmpty()) {
            const auto ch = PaintChannelNS::fromId(channelId.toStdString());
            if (ch == PaintChannelNS::Channel::Count
                || channelId != QLatin1String(PaintChannelNS::id(ch))) {
                err() << QStringLiteral("Error: unknown --channel '%1' "
                                        "(basecolor|normal|roughness|metallic|ao|emissive)")
                             .arg(channelId) << Qt::endl;
                return 2;
            }
            if (ch == PaintChannelNS::Channel::Height) {
                err() << "Error: 'height' is not a paintable channel (#547) — it "
                         "shares the Normal session. Use --channel normal."
                      << Qt::endl;
                return 2;
            }
            parsedChannel = static_cast<int>(ch);
        }
        // Six comma-separated floats: eye xyz then target xyz. Required, because
        // there is no viewport camera to fall back on headlessly.
        const QStringList parts = cameraSpec.split(QLatin1Char(','), Qt::SkipEmptyParts);
        if (parts.size() != 6) {
            err() << QStringLiteral(
                         "Error: --camera needs six comma-separated numbers "
                         "\"ex,ey,ez,tx,ty,tz\" (eye then target); got %1.")
                         .arg(parts.size())
                  << Qt::endl;
            return 2;
        }
        bool ok = true;
        double v[6];
        for (int i = 0; i < 6; ++i) {
            v[i] = parts[i].trimmed().toDouble(&ok);
            if (!ok) {
                err() << QStringLiteral("Error: --camera value '%1' is not a number.")
                             .arg(parts[i]) << Qt::endl;
                return 2;
            }
        }
        if (!initOgreHeadless()) {
            err() << "Failed to initialise the render system." << Qt::endl;
            return 1;
        }
        const QFileInfo fi(inputPath);
        if (!fi.exists()) {
            err() << QStringLiteral("Input file not found: %1").arg(inputPath) << Qt::endl;
            return 1;
        }
        if (!QFileInfo::exists(stencilPath)) {
            err() << QStringLiteral("Stencil image not found: %1").arg(stencilPath) << Qt::endl;
            return 1;
        }
        MeshImporterExporter::importer({fi.absoluteFilePath()});
        auto& entities = Manager::getSingleton()->getEntities();
        if (entities.isEmpty()) {
            err() << QStringLiteral("Could not import '%1'.").arg(inputPath) << Qt::endl;
            return 1;
        }
        auto* ctrl = TexturePaintController::instance();
        if (!ctrl) {
            err() << "Paint controller unavailable." << Qt::endl;
            return 1;
        }
        // Select the entity so the controller's session targets it.
        for (auto* obj : entities) {
            if (obj && obj->getMovableType() == "Entity") {
                SelectionSet::getSingleton()->selectOne(static_cast<Ogre::Entity*>(obj));
                break;
            }
        }
        if (!channelId.isEmpty())
            ctrl->setActiveChannel(parsedChannel);
        if (resolution > 0) ctrl->ensurePaintableTexture(resolution);

        if (!ctrl->projectFromPhotoWithCamera(
                stencilPath,
                QVector3D(float(v[0]), float(v[1]), float(v[2])),
                QVector3D(float(v[3]), float(v[4]), float(v[5])),
                QVector3D(), fov)) {
            err() << QStringLiteral(
                         "Stencil projection wrote no texels. The camera may not see "
                         "the mesh, or the mesh may have no UV0.")
                  << Qt::endl;
            return 1;
        }
        // Bake the painted channel into the material, then export, so the
        // projection survives in the written file.
        ctrl->bakeChannel(ctrl->activeChannel());
        // Export the SceneNode (the exporter's unit), format from the output
        // extension — same call shape as cmdConvert/cmdFix.
        const QFileInfo outFi(outputPath);
        Ogre::SceneNode* outNode = entities.first()->getParentSceneNode();
        if (!outNode) {
            err() << "Imported entity has no scene node to export." << Qt::endl;
            return 1;
        }
        if (MeshImporterExporter::exporter(outNode, outFi.absoluteFilePath(),
                                           formatForExtension(outputPath)) != 0) {
            err() << QStringLiteral("Could not write '%1'.").arg(outputPath) << Qt::endl;
            return 1;
        }
        if (jsonOutput) {
            QJsonObject root;
            root["stencil"] = stencilPath;
            root["output"] = outputPath;
            root["camera"] = cameraSpec;
            cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
        } else {
            cliWrite(QStringLiteral("Projected '%1' onto '%2' -> %3\n")
                         .arg(QFileInfo(stencilPath).fileName(),
                              fi.fileName(), outputPath));
        }
        return 0;
    }

    err() << "Usage: qtmesh paint --list-stamps | --list-presets | --list-palettes [--json]" << Qt::endl;
    err() << "       qtmesh paint <file> --layer list [--json]" << Qt::endl;
    err() << "       qtmesh paint <file> --bake --engine <generic|unity|unreal|godot|gltf>" << Qt::endl;
    err() << "                    [--resolution N] [--prefix P] -o <dir> [--json]" << Qt::endl;
    err() << "       qtmesh paint <file> --apply-stencil <img> --camera \"ex,ey,ez,tx,ty,tz\"" << Qt::endl;
    err() << "                    [--channel <id>] [--fov D] [--resolution N] -o <out>" << Qt::endl;
    return 2;
}

int CLIPipeline::cmdPaintBake(int argc, char* argv[])
{
    // Parse:
    //   paint-bake <file> --target <id> -o <dir>
    //              [--resolution N] [--prefix NAME] [--no-sidecar] [--json]
    //
    // Headless, so there is NO live paint session and no layer stack. Channels
    // are read from the mesh's bound texture slots instead — i.e. this repacks
    // an already-textured asset into an engine layout, which is the useful
    // headless half of Slice I. The GUI path bakes the live layer stack.
    QString inputPath, outputDir, targetId = QStringLiteral("generic"), prefix;
    int resolution = 0;
    bool writeSidecar = true;
    bool jsonOutput = false;

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "paint-bake" || arg == "--cli") continue;
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputDir = QString(argv[++i]); continue;
        }
        if (arg == "--target" && i + 1 < argc) { targetId = QString(argv[++i]); continue; }
        if (arg == "--prefix" && i + 1 < argc) { prefix = QString(argv[++i]); continue; }
        if (arg == "--resolution" && i + 1 < argc) {
            resolution = QString(argv[++i]).toInt(); continue;
        }
        if (arg == "--no-sidecar") { writeSidecar = false; continue; }
        if (arg == "--json") { jsonOutput = true; continue; }
        if (arg == "--list-targets") {
            for (const QString& id : PaintBakeTargets::targetIds()) {
                PaintBakeTargets::Target t{};
                PaintBakeTargets::targetFromId(id, t);
                cliWrite(QStringLiteral("%1  %2\n")
                             .arg(id, -10)
                             .arg(QString::fromLatin1(
                                 PaintBakeTargets::targetLabel(t))));
            }
            return 0;
        }
        if (!arg.startsWith('-') && inputPath.isEmpty()) { inputPath = arg; continue; }
    }

    if (inputPath.isEmpty() || outputDir.isEmpty()) {
        err() << "Error: missing required arguments." << Qt::endl;
        err() << "Usage: qtmesh paint-bake <file> --target <id> -o <dir>" << Qt::endl;
        err() << "         [--resolution N] [--prefix NAME] [--no-sidecar] [--json]" << Qt::endl;
        err() << "       qtmesh paint-bake --list-targets" << Qt::endl;
        return 2;
    }

    PaintBakeTargets::Target target{};
    if (!PaintBakeTargets::targetFromId(targetId, target)) {
        err() << QStringLiteral("Unknown --target '%1'. Try --list-targets.").arg(targetId) << Qt::endl;
        return 1;
    }
    if (resolution < 0) {
        err() << QStringLiteral("--resolution must be 0 (keep source) or positive.") << Qt::endl;
        return 1;
    }

    QStringList written, inputChannels;
    QString error;
    if (!paintBakeToDirectory(inputPath, targetId, outputDir, resolution, prefix,
                              writeSidecar, written, inputChannels, error)) {
        err() << error << Qt::endl;
        return 1;
    }

    SentryReporter::addBreadcrumb(
        "paint.bake.done",
        QStringLiteral("cli target=%1 wrote=%2").arg(targetId).arg(written.size()));

    if (jsonOutput) {
        QJsonObject root;
        root["target"] = targetId;
        root["outputDir"] = outputDir;
        root["resolution"] = resolution;
        QJsonArray ins;
        for (const QString& c : inputChannels) ins.append(c);
        root["inputChannels"] = ins;
        QJsonArray outs;
        for (const QString& w : written) outs.append(w);
        root["written"] = outs;
        cliWrite(QString::fromUtf8(
            QJsonDocument(root).toJson(QJsonDocument::Indented)));
    } else {
        cliWrite(QStringLiteral("Baked %1 texture(s) for '%2' into %3\n")
                     .arg(written.size()).arg(targetId, outputDir));
        for (const QString& w : written)
            cliWrite(QStringLiteral("  %1\n").arg(QFileInfo(w).fileName()));
    }
    return 0;
}

int CLIPipeline::cmdBakeVertexColors(int argc, char* argv[])
{
    // Parse:
    //   bake-vertex-colors <file> -o <out.png>
    //                      [--resolution N] [--dilation N] [--json]
    QString inputPath, outputPath;
    int resolution = 1024;
    int dilation = 4;
    bool jsonOutput = false;

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "bake-vertex-colors" || arg == "--cli") continue;
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputPath = QString(argv[++i]); continue;
        }
        if (arg == "--resolution" && i + 1 < argc) {
            bool ok = false;
            const int v = QString(argv[++i]).toInt(&ok);
            if (!ok || v < 16 || v > 8192) {
                err() << "Error: --resolution must be an integer in [16..8192]" << Qt::endl;
                return 2;
            }
            resolution = v; continue;
        }
        if (arg == "--dilation" && i + 1 < argc) {
            bool ok = false;
            const int v = QString(argv[++i]).toInt(&ok);
            if (!ok || v < 0 || v > 64) {
                err() << "Error: --dilation must be an integer in [0..64]" << Qt::endl;
                return 2;
            }
            dilation = v; continue;
        }
        if (arg == "--json") { jsonOutput = true; continue; }
        if (!arg.startsWith("-") && inputPath.isEmpty()) {
            inputPath = arg; continue;
        }
    }

    if (inputPath.isEmpty() || outputPath.isEmpty()) {
        err() << "Error: missing required arguments." << Qt::endl;
        err() << "Usage: qtmesh bake-vertex-colors <file> -o <out.png>" << Qt::endl;
        err() << "         [--resolution N] [--dilation N] [--json]" << Qt::endl;
        return 2;
    }

    const QFileInfo fi(inputPath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << inputPath << Qt::endl;
        return 1;
    }

    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb("cli.bake-vertex-colors",
        QString("Bake vertex colors → %1×%1 PNG (dilation=%2)").arg(resolution).arg(dilation));
    SentryReporter::addBreadcrumb("file.import",
        QString("Importing %1").arg(fi.absoluteFilePath()));

    MeshImporterExporter::importer({fi.absoluteFilePath()}, 0);
    const auto& entities = Manager::getSingleton()->getEntities();
    if (entities.isEmpty()) {
        err() << "Error: Failed to load file: " << inputPath << Qt::endl;
        return 1;
    }

    // Bake the first entity found. Multi-entity scenes get a warning; the
    // caller can pre-split the scene if they need per-entity bakes.
    Ogre::Entity* entity = nullptr;
    int entityCount = 0;
    for (auto* obj : entities) {
        if (!obj || obj->getMovableType() != "Entity") continue;
        if (!entity) entity = static_cast<Ogre::Entity*>(obj);
        ++entityCount;
    }
    if (!entity) {
        err() << "Error: No mesh entity in: " << inputPath << Qt::endl;
        return 1;
    }
    if (entityCount > 1) {
        err() << "Note: " << entityCount
              << " entities in scene; baking the first only." << Qt::endl;
    }

    EditableMesh mesh;
    if (!mesh.loadFromEntity(entity)) {
        err() << "Error: Failed to decompose mesh for: " << inputPath << Qt::endl;
        return 1;
    }

    TexturePaintBuffer buffer;
    VertexColorBaker::Options opts;
    opts.resolution = resolution;
    opts.dilationPixels = dilation;
    const int painted = VertexColorBaker::bake(mesh, buffer, opts);

    if (!buffer.save(outputPath.toStdString())) {
        err() << "Error: Failed to write: " << outputPath << Qt::endl;
        return 1;
    }

    if (jsonOutput) {
        QJsonObject root;
        root["input"] = inputPath;
        root["output"] = outputPath;
        root["resolution"] = resolution;
        root["dilation"] = dilation;
        root["pixels_rasterized"] = painted;
        root["entity"] = QString::fromStdString(entity->getName());
        QJsonDocument doc(root);
        cliWrite(QString::fromUtf8(doc.toJson(QJsonDocument::Compact)) + "\n");
    } else {
        cliWrite(QStringLiteral("Baked %1 pixels into %2×%2 texture: %3\n")
                     .arg(painted).arg(resolution).arg(outputPath));
        cliWrite(QStringLiteral("  dilation: %1 px\n").arg(dilation));
    }
    return 0;
}

namespace {

// Per-vertex signature used to disambiguate same-position vertices
// (UV seams, hard edges, weight-splits) when building the bake↔glTF
// permutation. Position alone is ambiguous on these splits — multiple
// distinct vertices share the same bind-pose position, and matching
// by position only would arbitrarily swap them between vertex slots
// and misroute the normals texture half.
struct BakeVertex {
    Ogre::Vector3 position;
    Ogre::Vector3 normal;
    float         uv0u;
    float         uv0v;
    bool          hasNormal;
    bool          hasUV;
};

// Read Ogre bind-pose vertex signatures from `entity` in vertex-buffer
// order, matching the order `VATBaker::collectPostSkinPositions` walks
// (submesh-index, skip-shared-after-first). Returned vector has length
// equal to the bake's `vertexCount`.
// One submesh's vertex extraction (positions + optional normals/UV0),
// appended to `out`. Split out of readOgreBindVertices to keep each piece
// within cognitive-complexity bounds.
static void appendSubmeshBindVertices(const Ogre::VertexData* vData,
                                      std::vector<BakeVertex>& out)
{
    const auto* posElem = vData->vertexDeclaration->findElementBySemantic(
        Ogre::VES_POSITION);
    if (!posElem) return;

    const auto* normElem = vData->vertexDeclaration->findElementBySemantic(
        Ogre::VES_NORMAL);
    // UV0 specifically (semantic + index 0). Subsequent UV sets are
    // ignored — Assimp's glTF export writes UV0 to TEXCOORD_0 in order.
    const auto* uvElem = vData->vertexDeclaration->findElementBySemantic(
        Ogre::VES_TEXTURE_COORDINATES, 0);

    // Each VES_* may live in a different bound vertex buffer: lock every
    // distinct source once, unlock once.
    std::map<unsigned short, unsigned char*> locked;
    auto bytesFor = [&](unsigned short src) -> unsigned char* {
        auto it = locked.find(src);
        if (it != locked.end()) return it->second;
        auto vbuf = vData->vertexBufferBinding->getBuffer(src);
        unsigned char* b = vbuf
            ? static_cast<unsigned char*>(
                  vbuf->lock(Ogre::HardwareBuffer::HBL_READ_ONLY))
            : nullptr;
        locked[src] = b;
        return b;
    };
    auto strideFor = [&](unsigned short src) -> size_t {
        auto vbuf = vData->vertexBufferBinding->getBuffer(src);
        return vbuf ? vbuf->getVertexSize() : 0;
    };

    unsigned char* posBytes  = bytesFor(posElem->getSource());
    unsigned char* normBytes = normElem ? bytesFor(normElem->getSource()) : nullptr;
    unsigned char* uvBytes   = uvElem   ? bytesFor(uvElem->getSource())   : nullptr;
    const size_t posStride  = strideFor(posElem->getSource());
    const size_t normStride = normElem ? strideFor(normElem->getSource()) : 0;
    const size_t uvStride   = uvElem   ? strideFor(uvElem->getSource())   : 0;

    if (posBytes) {
        for (size_t j = 0; j < vData->vertexCount; ++j) {
            BakeVertex bv{};
            Ogre::Real* pPos = nullptr;
            posElem->baseVertexPointerToElement(posBytes + j * posStride, &pPos);
            bv.position = {pPos[0], pPos[1], pPos[2]};
            if (normElem && normBytes) {
                Ogre::Real* pN = nullptr;
                normElem->baseVertexPointerToElement(normBytes + j * normStride, &pN);
                bv.normal = {pN[0], pN[1], pN[2]};
                bv.hasNormal = true;
            }
            if (uvElem && uvBytes) {
                Ogre::Real* pUV = nullptr;
                uvElem->baseVertexPointerToElement(uvBytes + j * uvStride, &pUV);
                bv.uv0u = pUV[0];
                bv.uv0v = pUV[1];
                bv.hasUV = true;
            }
            out.push_back(bv);
        }
    }

    for (const auto& kv : locked) {
        auto vbuf = vData->vertexBufferBinding->getBuffer(kv.first);
        if (vbuf && kv.second) vbuf->unlock();
    }
}

std::vector<BakeVertex> readOgreBindVertices(Ogre::Entity* entity)
{
    std::vector<BakeVertex> out;
    if (!entity) return out;
    Ogre::MeshPtr mesh = entity->getMesh();
    if (!mesh) return out;

    bool sharedAppended = false;
    for (unsigned short si = 0; si < mesh->getNumSubMeshes(); ++si) {
        Ogre::SubMesh* sub = mesh->getSubMesh(si);
        if (!sub) continue;
        if (sub->useSharedVertices && sharedAppended) continue;

        const Ogre::VertexData* vData = sub->useSharedVertices
            ? mesh->sharedVertexData
            : sub->vertexData;
        if (!vData) continue;
        if (sub->useSharedVertices) sharedAppended = true;

        appendSubmeshBindVertices(vData, out);
    }
    return out;
}

// Read positions + normals + UV0 per primitive from a glTF file. `out`
// is a flat list parallel to `readOgreBindVertices` — concatenated in
// primitive-index order. Returns true on success.
// `why` (optional) receives a one-line reason on failure so the CLI can
// say WHICH gate refused the file instead of a bare "failed to read back".
bool readGltfVertices(const QString& gltfPath,
                      std::vector<BakeVertex>& out,
                      QString* why = nullptr)
{
    out.clear();
    auto fail = [&](const QString& reason) { if (why) { *why = reason; } return false; };
    QFile f(gltfPath);
    if (!f.open(QIODevice::ReadOnly)) return fail(QStringLiteral("cannot open %1").arg(gltfPath));
    const QByteArray jsonBytes = f.readAll();
    f.close();
    QJsonParseError perr;
    QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject())
        return fail(QStringLiteral("JSON parse: %1").arg(perr.errorString()));
    QJsonObject root = doc.object();

    QJsonArray buffers = root.value(QStringLiteral("buffers")).toArray();
    QFileInfo gi(gltfPath);
    QVector<QByteArray> bufData(buffers.size());
    for (int i = 0; i < buffers.size(); ++i) {
        QJsonObject b = buffers.at(i).toObject();
        QString uri = b.value(QStringLiteral("uri")).toString();
        if (uri.isEmpty()) return fail(QStringLiteral("buffer %1 has no uri (GLB-embedded buffers unsupported)").arg(i));
        // `data:` URIs: the exporter appends the morph-weights animation
        // (and any other injected stream) as a base64 buffer AFTER the
        // main `.bin`. Decode it instead of refusing the whole file —
        // a morph bake used to lose its vertex alignment over this.
        if (uri.startsWith(QLatin1String("data:"))) {
            const int comma = uri.indexOf(QLatin1Char(','));
            if (comma < 0 || !uri.left(comma).endsWith(QLatin1String(";base64")))
                return fail(QStringLiteral("buffer %1: unsupported data URI encoding").arg(i));
            bufData[i] = QByteArray::fromBase64(uri.mid(comma + 1).toLatin1());
            continue;
        }
        QFile bf(gi.absoluteDir().filePath(uri));
        if (!bf.open(QIODevice::ReadOnly)) return fail(QStringLiteral("cannot open buffer %1").arg(uri.left(60)));
        bufData[i] = bf.readAll();
    }

    QJsonArray accessors    = root.value(QStringLiteral("accessors")).toArray();
    QJsonArray bufferViews  = root.value(QStringLiteral("bufferViews")).toArray();
    QJsonArray meshes       = root.value(QStringLiteral("meshes")).toArray();
    if (meshes.isEmpty()) return fail(QStringLiteral("no meshes"));

    // Per-accessor reader returning N×3 (or N×2) floats. Returns false on
    // any decoding error so the caller can short-circuit alignment.
    auto readVec = [&](int accIdx, int components, std::vector<float>& dst) -> bool {
        if (accIdx < 0 || accIdx >= accessors.size()) return fail(QStringLiteral("accessor %1 out of range").arg(accIdx));
        QJsonObject acc = accessors.at(accIdx).toObject();
        int bvIdx = acc.value(QStringLiteral("bufferView")).toInt(-1);
        if (bvIdx < 0 || bvIdx >= bufferViews.size()) return fail(QStringLiteral("accessor %1: bufferView out of range").arg(accIdx));
        int count = acc.value(QStringLiteral("count")).toInt(0);
        int byteOffsetAcc = acc.value(QStringLiteral("byteOffset")).toInt(0);
        QJsonObject bv = bufferViews.at(bvIdx).toObject();
        int bufferIdx = bv.value(QStringLiteral("buffer")).toInt(-1);
        int byteOffsetBv = bv.value(QStringLiteral("byteOffset")).toInt(0);
        int byteStride = bv.value(QStringLiteral("byteStride")).toInt(components * 4);
        if (bufferIdx < 0 || bufferIdx >= bufData.size()) return fail(QStringLiteral("accessor %1: buffer out of range").arg(accIdx));
        const QByteArray& bd = bufData[bufferIdx];
        const int start = byteOffsetBv + byteOffsetAcc;
        if (count < 0 || byteStride <= 0 || start < 0
            || static_cast<qint64>(start) + static_cast<qint64>(count) * byteStride > bd.size())
            return fail(QStringLiteral("accessor %1: %2 x %3 B at %4 exceeds buffer (%5 B)")
                            .arg(accIdx).arg(count).arg(byteStride).arg(start).arg(bd.size()));
        const auto* base = reinterpret_cast<const unsigned char*>(bd.constData() + start);
        dst.reserve(dst.size() + static_cast<size_t>(count) * components);
        for (int i = 0; i < count; ++i) {
            const float* p = reinterpret_cast<const float*>(base + i * byteStride);
            for (int c = 0; c < components; ++c) dst.push_back(p[c]);
        }
        return true;
    };

    QJsonObject mesh0 = meshes.first().toObject();
    QJsonArray prims = mesh0.value(QStringLiteral("primitives")).toArray();
    for (const auto& pv : prims) {
        QJsonObject prim = pv.toObject();
        QJsonObject attrs = prim.value(QStringLiteral("attributes")).toObject();
        const int posIdx  = attrs.value(QStringLiteral("POSITION")).toInt(-1);
        const int normIdx = attrs.value(QStringLiteral("NORMAL")).toInt(-1);
        const int uvIdx   = attrs.value(QStringLiteral("TEXCOORD_0")).toInt(-1);

        std::vector<float> posBuf, normBuf, uvBuf;
        if (!readVec(posIdx, 3, posBuf)) return fail(QStringLiteral("POSITION accessor %1 unreadable: %2").arg(posIdx).arg(why ? *why : QString()));
        const size_t n = posBuf.size() / 3;
        const bool hasNormal = (normIdx >= 0) && readVec(normIdx, 3, normBuf);
        const bool hasUV     = (uvIdx   >= 0) && readVec(uvIdx,   2, uvBuf);
        // If a sub-attribute exists but failed to read (count mismatch
        // etc.), treat the primitive's signature as positions-only rather
        // than feed truncated arrays into the matcher.
        const bool useNormal = hasNormal && (normBuf.size() / 3 == n);
        const bool useUV     = hasUV     && (uvBuf.size()   / 2 == n);

        for (size_t i = 0; i < n; ++i) {
            BakeVertex bv{};
            bv.position = {posBuf[i*3 + 0], posBuf[i*3 + 1], posBuf[i*3 + 2]};
            if (useNormal) {
                bv.normal = {normBuf[i*3 + 0], normBuf[i*3 + 1], normBuf[i*3 + 2]};
                bv.hasNormal = true;
            }
            if (useUV) {
                bv.uv0u = uvBuf[i*2 + 0];
                // V convention is exporter-dependent — Assimp's gltf2
                // path has flipped vs not-flipped across engine builds
                // depending on which post-process flags it applied
                // (FlipUVs is bundled into ConvertToLeftHanded and can
                // be re-applied/cancelled inside the exporter). Rather
                // than guess, we keep V as-written here; the matcher
                // (buildVertexPermutation) tries both V conventions
                // and picks the one that resolves all vertices.
                bv.uv0v = uvBuf[i*2 + 1];
                bv.hasUV = true;
            }
            out.push_back(bv);
        }
    }
    return true;
}

// Build a permutation `perm` such that Ogre vertex index `i` should
// be written to texture column `perm[i]`. Matching is per-submesh
// (Assimp's `JoinIdenticalVertices` permutes within a primitive but
// never across primitives — submesh boundaries match glTF primitive
// boundaries 1:1).
//
// The match key is the full bind-pose vertex signature — position,
// normal, and UV0 — not position alone. UV seams, hard edges, and
// weight-splits all introduce multiple distinct vertices that share
// the same bind-pose position but differ in normal/UV; matching by
// position only would arbitrarily swap them between vertex slots and
// silently misroute the normals half of the bake.
//
// Returns empty vector if any Ogre vertex has no unique match in the
// glTF (zero matches, or two glTF candidates with identical
// signatures — both safer to fall back than guess).
// Forward declaration of the inner worker — `buildVertexPermutation`
// calls it twice with `flipV = false` and `flipV = true` so the
// matcher succeeds regardless of whether Assimp's gltf2 exporter
// preserved or flipped V on this engine version.
static std::vector<uint32_t> buildVertexPermutationImpl(
    const std::vector<BakeVertex>& ogre,
    const std::vector<BakeVertex>& gltf,
    const std::vector<size_t>& submeshStarts,
    bool flipGltfV);

std::vector<uint32_t> buildVertexPermutation(
    const std::vector<BakeVertex>& ogre,
    const std::vector<BakeVertex>& gltf,
    const std::vector<size_t>& submeshStarts)
{
    // Try V-as-written first (matches the explicit FlipUVs export
    // path); fall back to V-flipped if any vertex doesn't resolve.
    auto perm = buildVertexPermutationImpl(ogre, gltf, submeshStarts, false);
    if (!perm.empty()) return perm;
    return buildVertexPermutationImpl(ogre, gltf, submeshStarts, true);
}

static std::vector<uint32_t> buildVertexPermutationImpl(
    const std::vector<BakeVertex>& ogre,
    const std::vector<BakeVertex>& gltf,
    const std::vector<size_t>& submeshStarts,
    bool flipGltfV)
{
    std::vector<uint32_t> perm;
    if (ogre.size() != gltf.size() || ogre.empty()) return perm;
    perm.resize(ogre.size(), UINT32_MAX);

    // Two-tier quantization tolerance:
    //   positions: 1e-5 (≈ sub-millimeter on a 1-unit model — these
    //     round-trip exactly through float32 → glTF binary → float32)
    //   normals + UVs: 1e-3 (one part in a thousand — Assimp's glTF
    //     exporter re-normalises normals and may re-encode UVs through
    //     a separate code path, both of which introduce sub-1e-4 drift
    //     that a tighter quantizer would split into separate buckets)
    //
    // The looser normal/UV tolerance is still tight enough to keep
    // genuinely distinct vertices (UV seams, hard edges) in separate
    // buckets — typical seam splits change UVs by ≥1e-2 and normals by
    // ≥1e-2 unit length.
    auto qPos = [](float v) -> int64_t {
        return static_cast<int64_t>(std::lround(static_cast<double>(v) * 1e5));
    };
    auto qLoose = [](float v) -> int64_t {
        return static_cast<int64_t>(std::lround(static_cast<double>(v) * 1e3));
    };
    struct Key {
        int64_t px, py, pz;   // position
        int64_t nx, ny, nz;   // normal (zero if absent)
        int64_t u,  v;        // UV0 (zero if absent)
        int8_t  flags;        // bit 0 = hasNormal, bit 1 = hasUV
        bool operator==(const Key& o) const noexcept {
            return px==o.px && py==o.py && pz==o.pz
                && nx==o.nx && ny==o.ny && nz==o.nz
                && u==o.u   && v==o.v
                && flags==o.flags;
        }
    };
    auto mixHash = [](size_t& h, int64_t v) {
        h ^= std::hash<int64_t>{}(v) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    };
    struct KeyHash {
        size_t operator()(const Key& k) const noexcept {
            size_t h = std::hash<int64_t>{}(k.px);
            auto mix = [&](int64_t v) {
                h ^= std::hash<int64_t>{}(v) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
            };
            mix(k.py); mix(k.pz);
            mix(k.nx); mix(k.ny); mix(k.nz);
            mix(k.u);  mix(k.v);
            mix(k.flags);
            return h;
        }
    };
    auto keyOf = [&](const BakeVertex& v) -> Key {
        Key k{};
        k.px = qPos(v.position.x); k.py = qPos(v.position.y); k.pz = qPos(v.position.z);
        if (v.hasNormal) {
            k.nx = qLoose(v.normal.x); k.ny = qLoose(v.normal.y); k.nz = qLoose(v.normal.z);
            k.flags |= 1;
        }
        if (v.hasUV) {
            k.u = qLoose(v.uv0u); k.v = qLoose(v.uv0v);
            k.flags |= 2;
        }
        return k;
    };
    (void)mixHash; // silence unused-lambda warning on builds without -Wunused-lambda-capture

    // Optional V flip applied only to glTF-side keys, so we can try
    // both V conventions without copying the full BakeVertex array.
    auto gltfKey = [&](const BakeVertex& v) -> Key {
        if (!flipGltfV) return keyOf(v);
        BakeVertex flipped = v;
        if (flipped.hasUV) flipped.uv0v = 1.0f - flipped.uv0v;
        return keyOf(flipped);
    };

    // Walk each submesh in lockstep.
    for (size_t si = 0; si + 1 < submeshStarts.size(); ++si) {
        const size_t a = submeshStarts[si];
        const size_t b = submeshStarts[si + 1];
        std::unordered_map<Key, std::vector<size_t>, KeyHash> bucket;
        for (size_t j = a; j < b; ++j)
            bucket[gltfKey(gltf[j])].push_back(j);

        for (size_t i = a; i < b; ++i) {
            const Key k = keyOf(ogre[i]);
            auto it = bucket.find(k);
            if (it == bucket.end() || it->second.empty()) {
                // No match. Fall back to identity packing — caller
                // suppresses the "mesh matches the bake" claim.
                perm.clear();
                return perm;
            }
            if (it->second.size() > 1) {
                // Two distinct glTF vertices have IDENTICAL position +
                // normal + UV0. That can happen on degenerate splits
                // (e.g. a hard edge with a duplicated UV island) where
                // the only differentiator is skinning weights or vertex
                // colour. Picking either side arbitrarily would misroute
                // normals on one of them and produce subtle shading
                // glitches — refuse instead of guessing.
                perm.clear();
                return perm;
            }
            perm[i] = static_cast<uint32_t>(it->second.front());
            it->second.clear();
        }
    }
    return perm;
}

// Rewrite `gltfPath` so each primitive carries a TEXCOORD_<channel>
// attribute whose value is `(column % texWidth, column / texWidth)`
// for the matching bake column. `permutation` is the same mapping
// `buildVertexPermutation` returns: `permutation[ogre_i] = gltf_j`
// (i.e. Ogre vertex `i` lives at glTF buffer index `j` after Assimp's
// JoinIdenticalVertices reorder). We invert it to `ogreIndexFor[j]`
// per primitive, then write that as the UV2 attribute.
//
// Why a post-pass JSON rewrite instead of seeding UV2 on the Ogre
// side before export: Assimp's gltf2 exporter ALWAYS runs
// JoinIdenticalVertices, which permutes the vertex buffer
// independently of any input UV channel — so the input UV2 would
// land at the wrong vertex indices in the output. Writing UV2 AFTER
// the export, using the permutation we built by reading the
// post-export positions back, sidesteps the issue.
//
// Returns true on success. On any failure the original glTF is left
// untouched so the user still has a valid (if UV2-less) mesh.
// `columnOverride` (optional): when non-null, the column written for
// Ogre vertex `i` is `(*columnOverride)[i]` and the row is 0 - used by
// the rigid-body bake, whose texture columns are CHUNKS, not vertices.
bool emitGltfUv2(const QString& gltfPath,
                 const std::vector<uint32_t>& permutation,
                 const std::vector<size_t>& submeshStarts,
                 int texWidth,
                 int channel,
                 QString& outError,
                 const std::vector<uint32_t>* columnOverride = nullptr)
{
    outError.clear();
    if (columnOverride && columnOverride->size() != permutation.size()) {
        outError = QStringLiteral("column override size (%1) != vertex count (%2)")
            .arg(columnOverride->size()).arg(permutation.size());
        return false;
    }
    if (channel < 0 || channel > 7) {
        outError = QStringLiteral("invalid UV channel %1").arg(channel);
        return false;
    }
    if (permutation.empty()) {
        outError = QStringLiteral("permutation is empty");
        return false;
    }
    if (texWidth <= 0) {
        outError = QStringLiteral("texWidth must be > 0");
        return false;
    }

    // Read + parse the glTF.
    QFile gf(gltfPath);
    if (!gf.open(QIODevice::ReadOnly)) {
        outError = QStringLiteral("cannot open glTF: %1").arg(gltfPath);
        return false;
    }
    const QByteArray gltfBytes = gf.readAll();
    gf.close();
    QJsonParseError perr;
    QJsonDocument doc = QJsonDocument::fromJson(gltfBytes, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject()) {
        outError = QStringLiteral("glTF JSON parse failed: %1")
            .arg(perr.errorString());
        return false;
    }
    QJsonObject root = doc.object();

    // Load the binary buffer that we'll append to.
    QJsonArray buffers = root.value(QStringLiteral("buffers")).toArray();
    if (buffers.isEmpty()) {
        outError = QStringLiteral("glTF has no buffers");
        return false;
    }
    QJsonObject buf0 = buffers.first().toObject();
    const QString binUri = buf0.value(QStringLiteral("uri")).toString();
    if (binUri.isEmpty()) {
        outError = QStringLiteral("buffer 0 has no URI (embedded base64 "
                                  "not supported by this rewrite)");
        return false;
    }
    QFileInfo gi(gltfPath);
    const QString binPath = gi.absoluteDir().filePath(binUri);
    QFile bf(binPath);
    if (!bf.open(QIODevice::ReadWrite)) {
        outError = QStringLiteral("cannot open .bin for append: %1").arg(binPath);
        return false;
    }
    // Append UV2 data at the end. 2× float32 per vertex.
    const qint64 origBinSize = bf.size();
    bf.seek(origBinSize);

    QJsonArray accessors   = root.value(QStringLiteral("accessors")).toArray();
    QJsonArray bufferViews = root.value(QStringLiteral("bufferViews")).toArray();
    QJsonArray meshes      = root.value(QStringLiteral("meshes")).toArray();
    if (meshes.isEmpty()) {
        outError = QStringLiteral("glTF has no meshes");
        bf.close();
        return false;
    }
    QJsonObject mesh0 = meshes.first().toObject();
    QJsonArray prims  = mesh0.value(QStringLiteral("primitives")).toArray();
    if (static_cast<size_t>(prims.size()) + 1 != submeshStarts.size()) {
        outError = QStringLiteral("primitive count (%1) doesn't match "
                                  "submesh starts (%2)")
            .arg(prims.size()).arg(submeshStarts.size() - 1);
        bf.close();
        return false;
    }

    // Invert the permutation: gltfIndexToOgre[j] = i s.t. perm[i] == j.
    // The perm is per-primitive (each primitive's vertices live in
    // submeshStarts[si]..submeshStarts[si+1]); we walk each range.
    const QString texCoordKey = QStringLiteral("TEXCOORD_%1").arg(channel);

    qint64 cursorBytes = origBinSize;

    for (int si = 0; si < prims.size(); ++si) {
        const size_t a = submeshStarts[si];
        const size_t b = submeshStarts[si + 1];
        const size_t count = b - a;

        // Build the UV2 payload for this primitive.
        QByteArray payload;
        payload.resize(static_cast<int>(count * 2 * sizeof(float)));
        auto* fout = reinterpret_cast<float*>(payload.data());
        // Min/max for the accessor (glTF spec requires them for POSITION
        // but they're optional for other accessors — we emit them anyway
        // so importers that validate ranges don't complain).
        float uMin = std::numeric_limits<float>::infinity();
        float uMax = -std::numeric_limits<float>::infinity();
        float vMin = std::numeric_limits<float>::infinity();
        float vMax = -std::numeric_limits<float>::infinity();
        for (size_t i = a; i < b; ++i) {
            // i = Ogre vertex index = bake column index (the bake walks
            // Ogre's vertex buffer in order, so column == Ogre index).
            // gltfIdx = glTF buffer position of the SAME vertex after
            // Assimp's JoinIdenticalVertices reorder.
            const uint32_t gltfIdx = permutation[i];
            const uint32_t ogreIdx = static_cast<uint32_t>(i);
            // The bake column we want this glTF vertex to read is the
            // ORIGINAL Ogre column `i`, not `gltfIdx`. Earlier code
            // mistakenly used `gltfIdx`, which on meshes with non-
            // identity Assimp permutations (e.g. Mixamo Hip Hop Dancing)
            // meant every vertex read animation data from a
            // *different* vertex's column — body parts visibly flew
            // apart on specific frames where the wrong-source motion
            // was large.
            const uint32_t col = columnOverride
                ? (*columnOverride)[i]
                : ogreIdx % static_cast<uint32_t>(texWidth);
            const uint32_t row = columnOverride
                ? 0u
                : ogreIdx / static_cast<uint32_t>(texWidth);
            // The destination is glTF index gltfIdx, which is offset
            // (gltfIdx - a) within this primitive.
            const size_t localDst = static_cast<size_t>(gltfIdx) - a;
            const float u = static_cast<float>(col);
            const float v = static_cast<float>(row);
            fout[localDst * 2 + 0] = u;
            fout[localDst * 2 + 1] = v;
            if (u < uMin) uMin = u;
            if (u > uMax) uMax = u;
            if (v < vMin) vMin = v;
            if (v > vMax) vMax = v;
        }
        // Append payload to the .bin and add a bufferView + accessor.
        // Check the write result: a short write (disk full, FS quota,
        // I/O error mid-stream) would otherwise leave the .bin
        // truncated while the JSON's bufferView still claimed full
        // length, producing a glTF that references data that was
        // never fully written. On failure, truncate back to the
        // original size so the file is left exactly as we found it.
        const qint64 written = bf.write(payload);
        if (written != static_cast<qint64>(payload.size())) {
            const QString errStr = bf.errorString();
            bf.resize(origBinSize);
            bf.close();
            outError = QStringLiteral(
                "short write appending UV2 payload to %1 "
                "(wrote %2 of %3 bytes): %4")
                .arg(binPath).arg(written).arg(payload.size()).arg(errStr);
            return false;
        }
        const qint64 bvOffset = cursorBytes;
        cursorBytes += payload.size();

        QJsonObject bv;
        bv["buffer"]     = 0;
        bv["byteOffset"] = static_cast<double>(bvOffset);
        bv["byteLength"] = static_cast<double>(payload.size());
        bv["byteStride"] = static_cast<double>(2 * sizeof(float));
        bv["target"]     = 34962; // ARRAY_BUFFER
        const int bvIndex = bufferViews.size();
        bufferViews.append(bv);

        QJsonObject acc;
        acc["bufferView"]    = bvIndex;
        acc["byteOffset"]    = 0;
        acc["componentType"] = 5126; // FLOAT
        acc["count"]         = static_cast<int>(count);
        acc["type"]          = QStringLiteral("VEC2");
        QJsonArray jMin {uMin, vMin};
        QJsonArray jMax {uMax, vMax};
        acc["min"]           = jMin;
        acc["max"]           = jMax;
        const int accIndex = accessors.size();
        accessors.append(acc);

        // Wire the accessor into the primitive's attributes.
        QJsonObject prim = prims.at(si).toObject();
        QJsonObject attrs = prim.value(QStringLiteral("attributes")).toObject();
        attrs[texCoordKey] = accIndex;
        prim["attributes"] = attrs;
        prims.replace(si, prim);
    }

    bf.close();

    // Update buffer 0's byteLength to reflect the appended payload.
    buf0["byteLength"] = static_cast<double>(cursorBytes);
    buffers.replace(0, buf0);

    root["buffers"]     = buffers;
    root["bufferViews"] = bufferViews;
    root["accessors"]   = accessors;

    mesh0["primitives"] = prims;
    meshes.replace(0, mesh0);
    root["meshes"]      = meshes;

    QJsonDocument out(root);
    QFile gw(gltfPath);
    if (!gw.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        outError = QStringLiteral("cannot rewrite glTF: %1").arg(gltfPath);
        return false;
    }
    gw.write(out.toJson(QJsonDocument::Indented));
    gw.close();
    return true;
}

} // namespace

int CLIPipeline::cmdVatBoneTexture(int argc, char* argv[])
{
    QString filePath, outDir, basename;
    QString encoding = QStringLiteral("rgba32f");
    QString target = QStringLiteral("agnostic");
    QStringList clips, shaderEngines;
    double fps = 30.0;
    bool jsonOutput = false;
    bool exportMesh = true;

    for (int i = 1; i < argc; ++i) {
        const QString arg(argv[i]);
        if (arg == QLatin1String("vat") || arg == QLatin1String("--cli")) continue;
        // Global flags `run` already handled.
        if (arg == QLatin1String("--verbose") || arg == QLatin1String("--no-telemetry")) continue;
        if (arg == QLatin1String("--json")) { jsonOutput = true; continue; }
        if (arg == QLatin1String("--no-mesh")) { exportMesh = false; continue; }
        // A value-taking option must not swallow the next option
        // (`--include-shaders --no-mesh` would silently drop --no-mesh).
        auto needValue = [&](const char* what) {
            if (i + 1 < argc && !QString(argv[i + 1]).startsWith(QLatin1String("--"))) return true;
            err() << "Error: " << arg << " requires " << what << "." << Qt::endl;
            return false;
        };
        if (arg == QLatin1String("--mode")) { if (!needValue("a value")) { return 2; } ++i; continue; }
        if (arg == QLatin1String("--anim") || arg == QLatin1String("--animation")) {
            if (!needValue("a clip name")) return 2;
            for (const QString& c : QString(argv[++i]).split(QLatin1Char(','), Qt::SkipEmptyParts))
                if (!c.trimmed().isEmpty()) clips << c.trimmed();
            continue;
        }
        if (arg == QLatin1String("--fps")) {
            if (!needValue("a number")) return 2;
            bool ok = false;
            fps = QString(argv[++i]).toDouble(&ok);
            if (!ok || fps <= 0.0) { err() << "Error: --fps must be a positive number" << Qt::endl; return 2; }
            continue;
        }
        if (arg == QLatin1String("--encoding")) {
            if (!needValue("a value (rgba32f, rgba16f)")) return 2;
            if (!BoneTexture::normaliseEncoding(QString(argv[++i]), &encoding)) {
                err() << "Error: --encoding \"" << argv[i]
                      << "\" is not valid for bone-texture (rgba32f, rgba16f)." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == QLatin1String("--target")) {
            if (!needValue("a value (agnostic, godot)")) return 2;
            target = QString(argv[++i]).trimmed().toLower();
            if (!VATBaker::isValidTargetId(target)) {
                err() << "Error: --target \"" << argv[i]
                      << "\" is not one of: agnostic, unity, unreal, godot." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == QLatin1String("--include-shaders")) {
            if (!needValue("a value (godot, all)")) return 2;
            QStringList rejected;
            shaderEngines << VATShaderEmitter::parseEngineList(QString(argv[++i]), &rejected);
            if (!rejected.isEmpty()) {
                err() << "Error: --include-shaders: unknown engine(s) " << rejected.join(QLatin1Char(','))
                      << " (accepted: godot, unity, unreal, all)." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == QLatin1String("--basename")) {
            if (!needValue("a name")) return 2;
            basename = QString(argv[++i]);
            continue;
        }
        if ((arg == QLatin1String("-o") || arg == QLatin1String("--output")) && i + 1 < argc) {
            outDir = QString(argv[++i]);
            continue;
        }
        if (arg == QLatin1String("--emit-uv2") || arg == QLatin1String("--bake-precision")) {
            err() << "Error: " << arg << " applies to the vertex VAT modes, not bone-texture." << Qt::endl;
            return 2;
        }
        if (!arg.startsWith(QLatin1Char('-')) && filePath.isEmpty()) { filePath = arg; continue; }
        if (arg.startsWith(QLatin1Char('-'))) {
            err() << "Error: unknown option " << arg << " for --mode bone-texture." << Qt::endl;
            return 2;
        }
    }
    if (filePath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh vat <file> --mode bone-texture [--anim A[,B...]] [--fps N] "
                 "[--encoding rgba32f|rgba16f] [--target agnostic|godot] [--include-shaders godot] "
                 "[--basename NAME] [--no-mesh] [-o <dir>] [--json]" << Qt::endl;
        return 2;
    }
    const QFileInfo fi(filePath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << filePath << Qt::endl;
        return 1;
    }
    if (outDir.isEmpty())
        outDir = fi.absoluteDir().filePath(fi.completeBaseName() + QStringLiteral("_bones"));
    if (target != QLatin1String("agnostic") && !shaderEngines.contains(target))
        shaderEngines << target;

    if (!initOgreHeadless()) return 1;
    SentryReporter::addBreadcrumb(QStringLiteral("cli.vat"),
        QStringLiteral("Bone texture bake .%1 vat_mode=bone-texture fps=%2 encoding=%3 target=%4")
            .arg(fi.suffix()).arg(fps).arg(encoding, target));
    SentryReporter::addBreadcrumb(QStringLiteral("file.import"),
        QStringLiteral("Importing %1").arg(fi.absoluteFilePath()));
    MeshImporterExporter::importer({fi.absoluteFilePath()});

    Ogre::Entity* entity = nullptr;
    for (auto* obj : Manager::getSingleton()->getEntities()) {
        if (!obj || obj->getMovableType() != "Entity") continue;
        auto* e = static_cast<Ogre::Entity*>(obj);
        if (e->hasSkeleton()) { entity = e; break; }
    }
    if (!entity) {
        err() << "Error: " << filePath << " has no skinned mesh - bone texture baking needs a "
                 "rigged mesh (use the vertex VAT modes for unrigged animation)." << Qt::endl;
        return 1;
    }

    BoneTexture::BakeRequest req;
    req.clips = clips;
    req.fps = fps;
    req.encoding = encoding;
    req.outputDir = outDir;
    req.basename = basename.isEmpty() ? fi.completeBaseName() : basename;
    req.shaderEngines = shaderEngines;
    req.exportMesh = exportMesh;
    const BoneTexture::BakeReport rep = BoneTexture::bakeToDirectory(entity, req);
    if (!rep.ok) {
        SentryReporter::captureMessage(
            QStringLiteral("CLI vat: bone texture bake failed: %1").arg(rep.error), "error");
        err() << "Error: bone texture bake failed: " << rep.error << Qt::endl;
        return 1;
    }
    if (rep.files.ok)
        GamificationManager::noteOperation(QStringLiteral("vat_bake"),
            {{QStringLiteral("frames_baked"), rep.totalFrames},
             {QStringLiteral("bones_baked"), rep.boneCount}}, GamificationManager::Surface::Cli);
    for (const QString& w : rep.warnings) err() << "Warning: " << w << Qt::endl;

    if (jsonOutput) {
        writeOutput(QString::fromUtf8(
            QJsonDocument(BoneTexture::reportToJson(rep)).toJson(QJsonDocument::Indented)));
        return 0;
    }
    QString text;
    QTextStream s(&text);
    s << "Bone texture bake complete\n";
    s << "  texture:  " << rep.files.texturePath << " (" << rep.files.width << "x"
      << rep.files.height << " " << rep.encoding << ")\n";
    s << "  sidecar:  " << rep.files.jsonPath << "\n";
    if (!rep.meshPath.isEmpty()) s << "  mesh:     " << rep.meshPath << "\n";
    s << "  bones:    " << rep.boneCount << "\n";
    for (const auto& c : rep.clips)
        s << "  clip:     " << c.name << "  " << c.frameCount << " frames, "
          << QString::number(c.duration, 'f', 3) << " s, rows " << c.firstRow << ".."
          << (c.firstRow + c.frameCount - 1) << "\n";
    for (const QString& sh : rep.shaders) s << "  shader:   " << sh << "\n";
    writeOutput(text);
    return 0;
}

int CLIPipeline::cmdVat(int argc, char* argv[])
{
    // Parse: vat <file> [--mode skeletal|rigid|mesh-anim|morph] --anim <name> [--fps N] [-o <dir>]
    //            [--encoding rgba8|rgba16|exr] [--target agnostic|unity|unreal|godot]
    //            [--include-shaders {godot,unity,unreal,all}] [--emit-uv2 [N]] [--bake-precision {16,32}] [--json]
    //
    // Output is always OpenVAT (sharpen3d/openvat) - a single packed
    // PNG/EXR (`<basename>_pos.png|exr`, height = 2*frames, top half
    // positions, bottom half normals; rigid: pivots + quaternions per
    // chunk) plus `<basename>-remap_info.json` with the canonical
    // `os-remap` schema and the #522 `_mode`/`_target` extension keys.
    // Consumed unmodified by the openvat reference shaders for Godot /
    // Unity / Unreal / Blender.
    // --mode bone-texture (#1166) writes a different artefact (skinning
    // matrices, not vertex positions) with its own options: route it
    // before the OpenVAT parser rejects the mode id.
    for (int i = 1; i + 1 < argc; ++i) {
        if (QString(argv[i]) == QLatin1String("--mode")
            && BoneTexture::isModeId(QString(argv[i + 1])))
            return cmdVatBoneTexture(argc, argv);
    }

    QString filePath, animName, outDir;
    double fps = 30.0;
    bool jsonOutput = false;
    QString includeShadersArg;
    // --mode (#522): which sampler drives the bake. Default skeletal -
    // the pre-#522 behaviour (plus the last-frame loop-wrap fix).
    VATBaker::Mode vatMode = VATBaker::Mode::Skeletal;
    QString modeArg;
    // --target (#522): engine id recorded in the sidecar; a non-agnostic
    // target also ships that engine's shader template.
    QString targetArg = QStringLiteral("agnostic");
    // --emit-uv2 <channel>: inject the per-vertex bake-column index
    // as TEXCOORD_<channel> into source.gltf. -1 (default) = off.
    // The bake itself doesn't care about UV2 — this exists so
    // engine consumers (Godot/Unity/Unreal) can skip the runtime
    // bind-sidecar matching and just read TEXCOORD_<channel> as
    // (column % tex_width, column / tex_width) directly.
    int emitUv2Channel = -1;
    // --bake-precision {16,32}: per-channel bit depth for the position
    // texture. Default 16 (PNG, ~0.03mm precision over 2m bounds).
    // 32 writes an EXR with raw float32 positions — sidesteps the
    // sub-mm quantization artifact that flickers Mixamo's coplanar
    // eye-sphere/head-plug geometry. ~2× larger file.
    int bakeBitDepth = 16;

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "vat" || arg == "--cli") continue;
        if (arg == "--json") { jsonOutput = true; continue; }
        if ((arg == "--anim" || arg == "--animation") && i + 1 < argc) {
            animName = QString(argv[++i]); continue;
        }
        if (arg == "--mode") {
            if (i + 1 >= argc) {
                err() << "Error: --mode requires a value (skeletal, rigid, mesh-anim, morph)." << Qt::endl;
                return 2;
            }
            modeArg = QString(argv[++i]);
            if (!VATBaker::modeFromId(modeArg, &vatMode)) {
                err() << "Error: --mode \"" << modeArg
                      << "\" is not one of: skeletal, rigid, mesh-anim, morph, bone-texture." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--encoding") {
            if (i + 1 >= argc) {
                err() << "Error: --encoding requires a value (rgba8, rgba16, exr)." << Qt::endl;
                return 2;
            }
            int bd = 16;
            if (!VATBaker::bitDepthFromEncodingId(QString(argv[++i]), &bd)) {
                err() << "Error: --encoding \"" << argv[i]
                      << "\" is not one of: rgba8, rgba16, exr." << Qt::endl;
                return 2;
            }
            bakeBitDepth = bd;
            continue;
        }
        if (arg == "--target") {
            if (i + 1 >= argc) {
                err() << "Error: --target requires a value (agnostic, unity, unreal, godot)." << Qt::endl;
                return 2;
            }
            targetArg = QString(argv[++i]).trimmed().toLower();
            if (!VATBaker::isValidTargetId(targetArg)) {
                err() << "Error: --target \"" << argv[i]
                      << "\" is not one of: agnostic, unity, unreal, godot." << Qt::endl;
                return 2;
            }
            if (targetArg.isEmpty()) targetArg = QStringLiteral("agnostic");
            continue;
        }
        if (arg == "--fps" && i + 1 < argc) {
            bool ok = false;
            const double v = QString(argv[++i]).toDouble(&ok);
            if (!ok || v <= 0.0) {
                err() << "Error: --fps must be a positive number" << Qt::endl;
                return 2;
            }
            fps = v; continue;
        }
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outDir = QString(argv[++i]); continue;
        }
        if (arg == "--bake-precision" && i + 1 < argc) {
            bool ok = false;
            const int v = QString(argv[++i]).toInt(&ok);
            if (!ok || (v != 16 && v != 32)) {
                err() << "Error: --bake-precision must be 16 or 32 "
                         "(got \"" << argv[i] << "\")." << Qt::endl;
                return 2;
            }
            bakeBitDepth = v;
            continue;
        }
        // --include-shaders <list>: comma-separated subset of
        // {godot, unity, unreal} (or "all") — copies the matching
        // drop-in shader templates into the bake's output directory
        // so the consumer has the bake AND the engine glue together.
        if (arg == "--include-shaders") {
            if (i + 1 >= argc) {
                err() << "Error: --include-shaders requires a value "
                         "(godot, unity, unreal, all — comma-separated)."
                      << Qt::endl;
                return 2;
            }
            includeShadersArg = QString(argv[++i]);
            continue;
        }
        if (arg == "--emit-uv2") {
            // Accept either `--emit-uv2` (defaults to channel 1, the
            // OpenVAT convention) or `--emit-uv2 <N>` for a specific
            // channel index. Channel 0 is normally the mesh's
            // diffuse UV so we reject it to avoid clobbering.
            int channel = 1;
            if (i + 1 < argc) {
                // Only consume the next token as a channel if it
                // *looks* like an integer (digits-only or +/- digits).
                // Otherwise it's likely the positional file argument
                // and we leave it alone — the user wanted the bare
                // form `--emit-uv2`.
                const QString peek = QString(argv[i + 1]);
                bool looksNumeric = !peek.isEmpty();
                int start = (peek[0] == '-' || peek[0] == '+') ? 1 : 0;
                if (start >= peek.size()) looksNumeric = false;
                for (int k = start; looksNumeric && k < peek.size(); ++k)
                    if (!peek[k].isDigit()) looksNumeric = false;
                if (looksNumeric) {
                    bool ok = false;
                    const int n = peek.toInt(&ok);
                    if (!ok) {
                        err() << "Error: --emit-uv2 value \"" << peek
                              << "\" is not an integer." << Qt::endl;
                        return 2;
                    }
                    // Consume the token first so we don't fall through
                    // to the positional-arg branch on error.
                    ++i;
                    if (n < 0 || n > 7) {
                        err() << "Error: --emit-uv2 channel " << n
                              << " is out of range (must be 1..7; "
                                 "channel 0 would overwrite the diffuse UV)."
                              << Qt::endl;
                        return 2;
                    }
                    channel = n;
                }
            }
            if (channel == 0) {
                err() << "Error: --emit-uv2 0 would overwrite the "
                         "diffuse UV; use channel 1 or higher."
                      << Qt::endl;
                return 2;
            }
            emitUv2Channel = channel;
            continue;
        }
        if (!arg.startsWith("-") && filePath.isEmpty()) {
            filePath = arg; continue;
        }
    }

    if (filePath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh vat <file> [--mode skeletal|rigid|mesh-anim|morph] --anim <name> [--fps N] [-o <dir>]\n"
                 "                  [--encoding rgba8|rgba16|exr] [--target agnostic|unity|unreal|godot]\n"
                 "                  [--include-shaders {godot,unity,unreal,all}] [--emit-uv2 [N]] [--bake-precision {16,32}] [--json]" << Qt::endl;
        return 2;
    }
    // Morph mode defaults to the editor's weight clip - the clip every
    // GUI key press writes into - so `qtmesh vat face.glb --mode morph`
    // works without knowing the internal name.
    if (animName.isEmpty() && vatMode == VATBaker::Mode::Morph)
        animName = QString::fromLatin1(MorphAnimationManager::kWeightClipName);
    if (animName.isEmpty()) {
        err() << "Error: --anim <name> is required." << Qt::endl;
        return 2;
    }
    const QString vatModeId = VATBaker::modeId(vatMode);
    const bool rigidMode = (vatMode == VATBaker::Mode::Rigid);
    if (outDir.isEmpty()) {
        QFileInfo fi(filePath);
        outDir = fi.absoluteDir().filePath(fi.completeBaseName() + "_vat");
    }

    QFileInfo fi(filePath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << filePath << Qt::endl;
        return 1;
    }

    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb("cli.vat",
        QString("VAT bake .%1 vat_mode=%2 anim=%3 fps=%4 encoding=%5 target=%6")
            .arg(fi.suffix(), vatModeId, animName).arg(fps)
            .arg(VATBaker::encodingId(bakeBitDepth), targetArg));
    SentryReporter::addBreadcrumb("file.import",
        QString("Importing %1").arg(fi.absoluteFilePath()));

    MeshImporterExporter::importer({fi.absoluteFilePath()});

    auto& entities = Manager::getSingleton()->getEntities();
    // Pick the bake target by MODE: skeletal wants the skinned entity;
    // every other mode wants the entity that actually carries the
    // requested clip (multi-entity files split face + body, and the
    // morph clip lives on the face). Fall back to the first entity so
    // the baker's own error names what is missing.
    Ogre::Entity* entity = nullptr;
    Ogre::Entity* firstEntity = nullptr;
    const std::string animStd = animName.toStdString();
    for (auto* obj : entities) {
        if (!obj || obj->getMovableType() != "Entity") continue;
        auto* e = static_cast<Ogre::Entity*>(obj);
        if (!firstEntity) firstEntity = e;
        if (vatMode == VATBaker::Mode::Skeletal) {
            if (e->hasSkeleton()) { entity = e; break; }
        } else {
            auto* states = e->getAllAnimationStates();
            if (states && states->hasAnimationState(animStd)) { entity = e; break; }
        }
    }
    if (!entity) entity = firstEntity;
    if (!entity) {
        SentryReporter::captureMessage(
            QString("CLI vat: import failed (.%1)").arg(fi.suffix()), "error");
        err() << "Error: Failed to load file: " << filePath << Qt::endl;
        return 1;
    }
    if (vatMode == VATBaker::Mode::Skeletal && !entity->hasSkeleton()) {
        err() << "Error: File has no skeleton - cannot bake a skeletal VAT "
                 "(try --mode mesh-anim / morph for vertex clips)." << Qt::endl;
        return 1;
    }

    // Export the source mesh as glTF BEFORE running the bake. Both
    // the bake's vertex walk and the glTF exporter iterate Ogre
    // submeshes in submesh-index order, so writing them from the same
    // entity guarantees the bake's column index `i` corresponds to
    // glTF vertex `i`. Doing this AFTER the bake produced a malformed
    // glTF (the bake's software-skinning request leaves Ogre's
    // animation state in a half-state that the exporter mishandles —
    // we get a meshes dict instead of an array). Doing it BEFORE
    // sidesteps the issue entirely and gives consumers a mesh that
    // matches the bake bit-for-bit on vertex order.
    // VATBaker::bake creates `outDir` itself; we need it now too.
    QDir().mkpath(outDir);
    QString gltfPath = QFileInfo(QDir(outDir).filePath("source.gltf")).absoluteFilePath();
    // Use the display-name format string (matches `cmdConvert`).
    // Short forms like "gltf2" route to a different exporter path
    // that produces a malformed meshes-as-dict glTF.
    int exportResult = MeshImporterExporter::exporter(
        entity->getParentSceneNode(), gltfPath, formatForExtension(gltfPath));

    // Assimp's gltf2 exporter hardcodes `aiProcess_JoinIdenticalVertices`
    // (assimp/code/Common/Exporter.cpp), which permutes per-primitive
    // vertex order even when no duplicates actually get merged. Without
    // a remap the bake's column-index → vertex-index relationship is
    // broken and the consumer renders shattered triangles.
    //
    // Strategy: after the glTF is on disk, read Ogre's bind-pose
    // positions (the same data Assimp wrote, pre-permutation) and the
    // post-export glTF positions; build a `perm[ogre_i] = gltf_j`
    // mapping by quantized-position match per submesh; pass it to the
    // bake so each row's columns land in the glTF's vertex order.
    // Tracks whether source.gltf's vertex order is guaranteed to match the
    // bake's column order. Only set true after a successful permutation
    // match — if alignment fails for ANY reason (export failure, read-back
    // failure, count mismatch, ambiguous position match), the final report
    // must NOT advertise "vertex order matches the bake" because consumers
    // would render shattered triangles when they trust that label.
    bool sourceMeshMatchesBake = false;
    std::vector<uint32_t> vertexPerm;

    // Emit a per-vertex bind-pose sidecar so consumers can re-bind the
    // bake's column order to whatever vertex order their engine loads
    // the mesh in (Godot reorders on import via the resource pipeline;
    // Unity's import does the same; Unreal likewise). Layout: a flat
    // float32 array of `vertexCount * 3` values, in Ogre's vertex-
    // buffer walk order — i.e. matching the bake's column index 1:1.
    // Consumers iterate their imported mesh's vertices and match each
    // bind position back to a column index here. Tiny (5828 × 12 B ≈
    // 70 KB on the Rumba dancer), and worth its weight by being the
    // *only* path that survives every engine importer's reordering.
    // Sidecar layout (little-endian, packed):
    //   uint32  magic         = 0x42565442 ("BTVB" — Bake-To-Vertex Bind)
    //   uint32  version       = 1
    //   uint32  vertexCount
    //   uint32  flags         (bit 0 = positions, bit 1 = normals, bit 2 = uv)
    //   then per-vertex: 3 floats position, 3 floats normal (if flag set),
    //                    2 floats uv0 (if flag set)
    //
    // The consumer matches each loaded mesh vertex against this stream's
    // full signature (pos+normal+uv) to find its bake column index.
    // Position-only matching is ambiguous on UV seams / hard edges /
    // weight splits, which Mixamo characters carry by the hundreds —
    // 17% of verts on Rumba Dancing share a quantized bind position
    // with at least one other vert.
    auto writeOgreBindSidecar = [&](Ogre::Entity* e, const QString& path) {
        std::vector<BakeVertex> verts = readOgreBindVertices(e);
        if (verts.empty()) return false;
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        const uint32_t magic   = 0x42565442;
        const uint32_t version = 1;
        const uint32_t count   = static_cast<uint32_t>(verts.size());
        uint32_t flags = 0x1;
        bool hasN = !verts.empty() && verts[0].hasNormal;
        bool hasU = !verts.empty() && verts[0].hasUV;
        if (hasN) flags |= 0x2;
        if (hasU) flags |= 0x4;
        f.write(reinterpret_cast<const char*>(&magic),   sizeof(magic));
        f.write(reinterpret_cast<const char*>(&version), sizeof(version));
        f.write(reinterpret_cast<const char*>(&count),   sizeof(count));
        f.write(reinterpret_cast<const char*>(&flags),   sizeof(flags));
        for (const auto& v : verts) {
            float xyz[3] = { v.position.x, v.position.y, v.position.z };
            f.write(reinterpret_cast<const char*>(xyz), sizeof(xyz));
            if (hasN) {
                float n[3] = { v.normal.x, v.normal.y, v.normal.z };
                f.write(reinterpret_cast<const char*>(n), sizeof(n));
            }
            if (hasU) {
                float uv[2] = { v.uv0u, v.uv0v };
                f.write(reinterpret_cast<const char*>(uv), sizeof(uv));
            }
        }
        f.close();
        return true;
    };
    const QString bindPath = QDir(outDir).filePath(animName + "_ogre_bind.bin");
    bool bindWritten = writeOgreBindSidecar(entity, bindPath);
    if (!bindWritten) {
        err() << "Warning: failed to write Ogre bind-pose sidecar to "
              << bindPath << " — consumers may not be able to align the "
                             "bake with their imported mesh." << Qt::endl;
    }
    // Kept in scope past the bake so the `--emit-uv2` post-pass can
    // inject TEXCOORD_<channel> into the exported glTF.
    std::vector<size_t> submeshStarts;
    if (exportResult == 0) {
        std::vector<BakeVertex> ogreVerts = readOgreBindVertices(entity);
        std::vector<BakeVertex> gltfVerts;
        QString readbackWhy;
        if (!readGltfVertices(gltfPath, gltfVerts, &readbackWhy)) {
            err() << "Warning: failed to read back source.gltf for VAT "
                     "alignment (" << readbackWhy << ") "
                     " — bake will use Ogre vertex-buffer order; "
                     "the emitted mesh is NOT marked as matching the bake."
                  << Qt::endl;
        } else if (ogreVerts.size() != gltfVerts.size()) {
            err() << "Warning: source.gltf vertex count (" << gltfVerts.size()
                  << ") differs from Ogre bake count (" << ogreVerts.size()
                  << ") — bake will use Ogre vertex-buffer order; the "
                     "emitted mesh is NOT marked as matching the bake."
                  << Qt::endl;
        } else {
            // Build per-submesh start offsets — both Ogre walk and glTF
            // primitive walk iterate submeshes in the same order, with
            // identical per-submesh counts (Assimp can permute within
            // a primitive but cannot move vertices across submeshes).
            submeshStarts.push_back(0);
            Ogre::MeshPtr mesh = entity->getMesh();
            bool sharedAppended = false;
            for (unsigned short si = 0; si < mesh->getNumSubMeshes(); ++si) {
                Ogre::SubMesh* sub = mesh->getSubMesh(si);
                if (!sub) continue;
                if (sub->useSharedVertices && sharedAppended) continue;
                const Ogre::VertexData* vData = sub->useSharedVertices
                    ? mesh->sharedVertexData
                    : sub->vertexData;
                if (!vData) continue;
                submeshStarts.push_back(submeshStarts.back() + vData->vertexCount);
                if (sub->useSharedVertices) sharedAppended = true;
            }
            vertexPerm = buildVertexPermutation(ogreVerts, gltfVerts, submeshStarts);
            if (vertexPerm.empty()) {
                err() << "Warning: failed to align bake columns with glTF "
                         "vertex order — the bake will use Ogre vertex-"
                         "buffer order, and the emitted mesh is NOT marked "
                         "as matching the bake." << Qt::endl;
                submeshStarts.clear();
            } else {
                sourceMeshMatchesBake = true;
            }
        }
    }

    VATBaker::Options opts;
    opts.mode              = vatMode;
    opts.animationName     = animName;
    opts.fps               = fps;
    opts.outputDir         = outDir;
    // The default basename is the clip name; the morph clip's internal
    // name ("MorphAnim") is not what a user wants on disk.
    opts.basename          = (vatMode == VATBaker::Mode::Morph
                              && animName == QLatin1String(MorphAnimationManager::kWeightClipName))
                             ? fi.completeBaseName() + QStringLiteral("_morph")
                             : animName;
    opts.bitDepth          = bakeBitDepth;
    opts.target            = targetArg;
    // Keep a copy for the UV2 post-pass (the move below sinks the
    // original into VATBaker::Options).
    // Rigid bakes index columns by CHUNK, so the per-vertex permutation
    // is not passed to the baker (it still drives the UV2 post-pass).
    std::vector<uint32_t> vertexPermCopy = vertexPerm;
    if (!rigidMode) opts.vertexPermutation = std::move(vertexPerm);

    SentryReporter::addBreadcrumb("file.export",
        QString("Writing OpenVAT bake to %1 (vat_mode=%2 anim=%3)")
            .arg(QDir(outDir).absolutePath(), vatModeId, animName));
    VATBaker::BakeResult result = VATBaker::bake(entity, opts);
    if (!result.ok) {
        SentryReporter::captureMessage(
            QString("CLI vat: bake failed (vat_mode=%1: %2)").arg(vatModeId, result.error), "error");
        err() << "Error: VAT bake failed: " << result.error << Qt::endl;
        return 1;
    }
    // Rigid UV2: column = chunk index of the vertex (its submesh in
    // the bake walk), so a single material can address the chunk
    // texture without per-surface uniforms.
    std::vector<uint32_t> rigidColumnOfVertex;
    if (rigidMode) {
        rigidColumnOfVertex.assign(vertexPermCopy.size(), 0u);
        for (size_t ci = 0; ci < result.chunks.size(); ++ci) {
            const auto& c = result.chunks[ci];
            for (int v = 0; v < c.vertexCount; ++v) {
                const size_t idx = static_cast<size_t>(c.vertexStart) + static_cast<size_t>(v);
                if (idx < rigidColumnOfVertex.size())
                    rigidColumnOfVertex[idx] = static_cast<uint32_t>(ci);
            }
        }
    }

    if (exportResult != 0) {
        // Non-fatal — a consumer can still drive the bake against a
        // separately-converted mesh if they accept the risk. We do
        // log a warning so users notice when it failed.
        SentryReporter::captureMessage(
            QStringLiteral("CLI vat: source.gltf export failed (rc=%1)").arg(exportResult),
            "warning");
        err() << "Warning: source.gltf export failed (rc=" << exportResult
              << "). Bake is still valid; you'll need to provide a "
                 "vertex-order-matching mesh separately." << Qt::endl;
        gltfPath.clear();  // Mark as missing so the post-run report skips it.
    }

    // --emit-uv2: inject the per-vertex column index as
    // TEXCOORD_<channel> into source.gltf so engine consumers can
    // drop the runtime bind-sidecar matcher. Only emitted when:
    //   1. The user asked for it (channel >= 0).
    //   2. The glTF export succeeded.
    //   3. The permutation step actually built a valid mapping —
    //      without it we can't tell which Ogre column each glTF
    //      vertex corresponds to.
    bool uv2Emitted = false;
    if (emitUv2Channel >= 0 && exportResult == 0
        && sourceMeshMatchesBake && !vertexPermCopy.empty()) {
        QString uv2Err;
        uv2Emitted = emitGltfUv2(gltfPath, vertexPermCopy, submeshStarts,
                                 rigidMode ? static_cast<int>(vertexPermCopy.size())
                                           : result.vertexCount,
                                 emitUv2Channel, uv2Err,
                                 rigidMode ? &rigidColumnOfVertex : nullptr);
        if (!uv2Emitted) {
            err() << "Warning: --emit-uv2 failed: " << uv2Err
                  << " — consumers will need the bind-sidecar matcher path."
                  << Qt::endl;
            SentryReporter::addBreadcrumb("file.export",
                QStringLiteral("VAT --emit-uv2 failed: %1").arg(uv2Err));
        } else {
            SentryReporter::addBreadcrumb("file.export",
                QStringLiteral("VAT TEXCOORD_%1 injected into %2")
                    .arg(emitUv2Channel).arg(gltfPath));
        }
    } else if (emitUv2Channel >= 0) {
        err() << "Warning: --emit-uv2 skipped — needs successful glTF "
                 "export AND alignment. Re-run without the warnings above."
              << Qt::endl;
    }

    // --include-shaders: drop the requested engine templates next to
    // the bake so a consumer has everything in one folder.
    QStringList shadersWritten;
    // A non-agnostic --target implies its own engine template.
    if (targetArg != QLatin1String("agnostic")) {
        if (includeShadersArg.isEmpty()) includeShadersArg = targetArg;
        else if (!VATShaderEmitter::parseEngineList(includeShadersArg).contains(targetArg))
            includeShadersArg += QLatin1Char(',') + targetArg;
    }
    if (!includeShadersArg.isEmpty()) {
        QStringList rejectedTokens;
        QStringList engines = VATShaderEmitter::parseEngineList(
            includeShadersArg, &rejectedTokens);
        bool allFilteredForRigid = false;
        if (rigidMode) {
            // Only engines with a rigid template ship one; the
            // per-vertex shader would misread the chunk texture.
            const QStringList rigidCapable = VATShaderEmitter::rigidEngines();
            QStringList kept;
            for (const QString& e : engines) {
                if (rigidCapable.contains(e)) kept << e;
                else err() << "Note: no rigid-body shader template for \"" << e
                           << "\" yet - see OpenVAT_README.md for the per-chunk "
                              "math (Godot template: openvat_rigid.gdshader)." << Qt::endl;
            }
            allFilteredForRigid = !engines.isEmpty() && kept.isEmpty();
            engines = kept;
        }
        // Surface invalid tokens even when SOME of the list was
        // recognised — otherwise `--include-shaders godot,blender`
        // silently drops "blender" and the user discovers the
        // missing template only during engine integration.
        if (!rejectedTokens.isEmpty()) {
            err() << "Warning: --include-shaders ignored unknown engine"
                  << (rejectedTokens.size() == 1 ? " " : "s ")
                  << "\"" << rejectedTokens.join("\", \"")
                  << "\" (accepted: godot, unity, unreal, all)." << Qt::endl;
            SentryReporter::addBreadcrumb("file.export",
                QStringLiteral("VAT shaders: rejected unknown engine(s): %1")
                    .arg(rejectedTokens.join(QStringLiteral(", "))));
        }
        if (allFilteredForRigid) {
            // Every requested engine lacks a rigid template - the
            // per-engine notes above already said so.
        } else if (engines.isEmpty()) {
            err() << "Warning: --include-shaders=\"" << includeShadersArg
                  << "\" did not match any known engine "
                     "(accepted: godot, unity, unreal, all)." << Qt::endl;
            SentryReporter::addBreadcrumb("file.export",
                QStringLiteral("VAT shaders: no valid engines parsed from '%1'")
                    .arg(includeShadersArg));
        } else {
            shadersWritten = VATShaderEmitter::writeShaders(outDir, engines, rigidMode);
            if (shadersWritten.isEmpty()) {
                err() << "Warning: --include-shaders requested "
                      << engines.join(",") << " but no files could be written."
                      << Qt::endl;
                SentryReporter::addBreadcrumb("file.export",
                    QStringLiteral("VAT shaders: write failed for engines: %1")
                        .arg(engines.join(QStringLiteral(", "))));
            } else {
                SentryReporter::addBreadcrumb("file.export",
                    QStringLiteral("VAT shaders written: %1")
                        .arg(shadersWritten.join(QStringLiteral(", "))));
            }
        }
    }

    if (jsonOutput) {
        QJsonObject obj;
        obj["ok"]          = true;
        obj["mode"]        = vatModeId;
        obj["encoding"]    = VATBaker::encodingId(bakeBitDepth);
        obj["target"]      = targetArg;
        obj["texture"]     = result.posTexPath;
        obj["sidecar"]     = result.jsonPath;
        if (rigidMode) {
            obj["chunkCount"]  = result.chunkCount;
            obj["maxResidual"] = static_cast<double>(result.maxRigidResidual);
            QJsonArray chunks;
            for (const auto& c : result.chunks) {
                QJsonObject jc;
                jc["name"] = c.name;
                jc["pivot"] = QJsonArray{ static_cast<double>(c.pivot.x),
                                          static_cast<double>(c.pivot.y),
                                          static_cast<double>(c.pivot.z) };
                jc["vertexStart"] = c.vertexStart;
                jc["vertexCount"] = c.vertexCount;
                jc["maxResidual"] = static_cast<double>(c.maxResidual);
                chunks.append(jc);
            }
            obj["chunks"] = chunks;
        }
        if (!result.trackId.isEmpty()) obj["track"] = result.trackId;
        if (!result.morphTargets.isEmpty()) {
            QJsonArray t;
            for (const auto& n : result.morphTargets) t.append(n);
            obj["morphTargets"] = t;
        }
        if (sourceMeshMatchesBake) {
            obj["sourceMesh"] = gltfPath;
            if (rigidMode) obj["chunkMapping"] = QStringLiteral("primitive index == chunk index");
        }
        if (bindWritten)
            obj["bindSidecar"] = bindPath;
        if (!shadersWritten.isEmpty()) {
            QJsonArray sarr;
            for (const auto& p : shadersWritten) sarr.append(p);
            obj["shaders"] = sarr;
        }
        if (uv2Emitted)
            obj["uv2Channel"] = emitUv2Channel;
        obj["frameCount"]  = result.frameCount;
        obj["vertexCount"] = result.vertexCount;
        obj["animation"]   = animName;
        obj["fps"]         = fps;
        QJsonObject bounds;
        QJsonObject lo, hi;
        lo["x"] = result.minBound.x; lo["y"] = result.minBound.y; lo["z"] = result.minBound.z;
        hi["x"] = result.maxBound.x; hi["y"] = result.maxBound.y; hi["z"] = result.maxBound.z;
        bounds["min"] = lo; bounds["max"] = hi;
        obj["bounds"] = bounds;
        cliWrite(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented)));
    } else {
        cliWrite(QStringLiteral("Baked OpenVAT [%1] for '%2' (%3 frames x %4 %5)\n")
                     .arg(vatModeId, animName).arg(result.frameCount).arg(result.vertexCount)
                     .arg(rigidMode ? QStringLiteral("chunks") : QStringLiteral("vertices")));
        cliWrite(QStringLiteral("  mode:     %1  encoding: %2  target: %3\n")
                     .arg(vatModeId, VATBaker::encodingId(bakeBitDepth), targetArg));
        cliWrite(QStringLiteral("  texture:  %1\n").arg(result.posTexPath));
        cliWrite(QStringLiteral("  sidecar:  %1\n").arg(result.jsonPath));
        if (rigidMode) {
            cliWrite(QStringLiteral("  chunks:   %1 (max rigid-fit residual %2; a large value means a "
                                    "chunk is NOT moving rigidly - use --mode skeletal)\n")
                         .arg(result.chunkCount).arg(result.maxRigidResidual, 0, 'g', 4));
            for (size_t ci = 0; ci < result.chunks.size(); ++ci) {
                const auto& c = result.chunks[ci];
                cliWrite(QStringLiteral("            [%1] %2: %3 verts, pivot=(%4, %5, %6), residual %7\n")
                             .arg(ci).arg(c.name).arg(c.vertexCount)
                             .arg(c.pivot.x, 0, 'f', 3).arg(c.pivot.y, 0, 'f', 3).arg(c.pivot.z, 0, 'f', 3)
                             .arg(c.maxResidual, 0, 'g', 4));
            }
        }
        if (!result.morphTargets.isEmpty())
            cliWrite(QStringLiteral("  targets:  %1\n").arg(result.morphTargets.join(QStringLiteral(", "))));
        if (!result.trackId.isEmpty())
            cliWrite(QStringLiteral("  track:    %1\n").arg(result.trackId));
        if (bindWritten)
            cliWrite(QStringLiteral("  bind:     %1 (per-vertex bind-pose signature; "
                                    "consumers use this to align UV2 to the bake's "
                                    "column order regardless of importer reordering)\n")
                .arg(bindPath));
        if (sourceMeshMatchesBake)
            cliWrite(rigidMode
                ? QStringLiteral("  mesh:     %1 (primitive i == chunk i; columns are CHUNKS, "
                                 "not vertices - use openvat_rigid.gdshader)\n").arg(gltfPath)
                : QStringLiteral("  mesh:     %1 (vertex order matches the bake)\n").arg(gltfPath));
        if (uv2Emitted)
            cliWrite(rigidMode
                ? QStringLiteral("  uv2:      injected as TEXCOORD_%1 - UV%1.x is the vertex's "
                                 "CHUNK column (set chunk_from_uv2 in openvat_rigid.gdshader)\n")
                      .arg(emitUv2Channel)
                : QStringLiteral("  uv2:      injected as TEXCOORD_%1 - consumers can "
                                 "drop the runtime bind-sidecar matcher and read "
                                 "(col, row) from the mesh's UV%1 directly\n")
                      .arg(emitUv2Channel));
        cliWrite(QStringLiteral("  bounds:   min=(%1, %2, %3) max=(%4, %5, %6)\n")
                     .arg(result.minBound.x, 0, 'f', 3)
                     .arg(result.minBound.y, 0, 'f', 3)
                     .arg(result.minBound.z, 0, 'f', 3)
                     .arg(result.maxBound.x, 0, 'f', 3)
                     .arg(result.maxBound.y, 0, 'f', 3)
                     .arg(result.maxBound.z, 0, 'f', 3));
        if (!shadersWritten.isEmpty()) {
            for (const QString& path : shadersWritten)
                cliWrite(QStringLiteral("  shader:   %1\n").arg(path));
        } else {
            cliWrite(QStringLiteral(
                "  shaders:  drop-in Godot/Unity/Unreal templates at tools/vat-shaders/\n"
                "            (re-run with `--include-shaders all` to copy them next to the bake)\n"));
        }
    }
    return 0;
}

int CLIPipeline::cmdUv(int argc, char* argv[])
{
    // Parse:
    //   uv <file> --info [--json] [--channel N]
    //   uv <file> --unwrap [--resolution N] [--padding P] [--channel C] [--no-backup] -o out
    //   uv <file> --project box|cylinder|sphere|reset [--axis N] [--scale S] [--channel C] -o out [--json]
    //   uv <file> --set-seams "0:1-2,0:2-3" -o out
    QString inputPath, outputPath, projectMode, seamSpec;
    bool unwrap = false, infoMode = false, projectModeFlag = false, setSeams = false;
    bool jsonOutput = false;
    int resolution = 1024, padding = 4, channel = 0;
    int axis = 1;
    double scale = 1.0;
    bool preserveBackup = true;

    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == "uv" || arg == "--cli") continue;
        if (arg == "--unwrap") { unwrap = true; continue; }
        if (arg == "--info")   { infoMode = true; continue; }
        if (arg == "--project" && i + 1 < argc) {
            projectModeFlag = true;
            projectMode = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg == "--set-seams" && i + 1 < argc) {
            setSeams = true;
            seamSpec = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg == "--json")   { jsonOutput = true; continue; }
        if (arg == "--no-backup") { preserveBackup = false; continue; }
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputPath = QString::fromLocal8Bit(argv[++i]); continue;
        }
        if (arg == "--resolution" && i + 1 < argc) {
            resolution = QString::fromLocal8Bit(argv[++i]).toInt(); continue;
        }
        if (arg == "--padding" && i + 1 < argc) {
            padding = QString::fromLocal8Bit(argv[++i]).toInt(); continue;
        }
        if (arg == "--channel" && i + 1 < argc) {
            channel = QString::fromLocal8Bit(argv[++i]).toInt(); continue;
        }
        if (arg == "--axis" && i + 1 < argc) {
            axis = QString::fromLocal8Bit(argv[++i]).toInt(); continue;
        }
        if (arg == "--scale" && i + 1 < argc) {
            scale = QString::fromLocal8Bit(argv[++i]).toDouble(); continue;
        }
        if (!arg.startsWith("-") && inputPath.isEmpty()) {
            inputPath = arg; continue;
        }
    }

    const int modeCount = static_cast<int>(unwrap) + static_cast<int>(infoMode)
                          + static_cast<int>(projectModeFlag) + static_cast<int>(setSeams);

    if (inputPath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh uv <file> --info [--json]" << Qt::endl;
        err() << "       qtmesh uv <file> --unwrap [--resolution N] [--padding P] [--channel C] -o <out>" << Qt::endl;
        err() << "       qtmesh uv <file> --project box|cylinder|sphere|reset [--axis N] [--scale S] -o <out>" << Qt::endl;
        err() << "       qtmesh uv <file> --set-seams \"sub:v0-v1,...\" -o <out>" << Qt::endl;
        return 2;
    }
    if (modeCount == 0) {
        err() << "Error: specify --info, --unwrap, --project, or --set-seams." << Qt::endl;
        return 2;
    }
    if (modeCount > 1) {
        err() << "Error: choose one of --info, --unwrap, --project, or --set-seams." << Qt::endl;
        return 2;
    }
    if ((unwrap || projectModeFlag || setSeams) && outputPath.isEmpty()) {
        err() << "Error: this mode requires -o <output>." << Qt::endl;
        return 2;
    }

    QFileInfo fi(inputPath);
    if (!fi.exists()) {
        err() << "Error: file not found: " << inputPath << Qt::endl; return 1;
    }
    if (!initOgreHeadless()) return 1;

    const QString modeLabel = unwrap ? QStringLiteral("unwrap")
                                    : infoMode ? QStringLiteral("info")
                                               : projectModeFlag ? QStringLiteral("project")
                                                                 : QStringLiteral("set_seams");
    SentryReporter::addBreadcrumb(QStringLiteral("cli.uv"),
        QString("uv .%1 mode=%2").arg(fi.suffix(), modeLabel));

    MeshImporterExporter::importer({fi.absoluteFilePath()});
    auto& entities = Manager::getSingleton()->getEntities();
    if (entities.isEmpty()) {
        err() << "Error: failed to load " << inputPath << Qt::endl; return 1;
    }
    Ogre::Entity* entity = entities.first();

    if (infoMode) {
        const auto info = UvPipeline::analyzeEntity(entity, channel);
        if (jsonOutput) {
            cliWrite(QString::fromUtf8(
                QJsonDocument(UvPipeline::infoToJson(fi.fileName(), info))
                    .toJson(QJsonDocument::Indented)) + "\n");
        } else {
            cliWrite(UvPipeline::infoToText(fi.fileName(), info));
        }
        return 0;
    }

    if (projectModeFlag) {
        bool ok = false;
        const UvProject::Mode mode = UvPipeline::parseProjectMode(projectMode, &ok);
        if (!ok) {
            err() << "Error: unknown projection mode '" << projectMode
                  << "'. Use box, cylinder, sphere, or reset." << Qt::endl;
            return 2;
        }

        UvProject::Options opts;
        opts.axis = axis;
        opts.boxScale = static_cast<float>(scale > 0.0 ? scale : 1.0);

        SentryReporter::addBreadcrumb(QStringLiteral("mesh.uv.project"),
            UvProject::modeToString(mode));

        const auto report = UvPipeline::projectEntity(entity, mode, channel, opts);
        if (!report.applied) {
            err() << "Error: UV projection failed — " << report.error << Qt::endl;
            return 1;
        }

        auto* node = entity->getParentSceneNode();
        const QString fmt = formatForExtension(outputPath);
        if (MeshImporterExporter::exporter(node, QFileInfo(outputPath).absoluteFilePath(), fmt) != 0) {
            err() << "Error: export failed." << Qt::endl;
            return 1;
        }

        if (jsonOutput) {
            QJsonObject obj;
            obj[QStringLiteral("applied")] = true;
            obj[QStringLiteral("mode")] = UvProject::modeToString(mode);
            obj[QStringLiteral("vertsChanged")] = report.vertsChanged;
            obj[QStringLiteral("output")] = outputPath;
            cliWrite(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented)) + "\n");
        } else {
            cliWrite(QStringLiteral("Projected %1 vertices (%2)\nWrote: %3\n")
                         .arg(report.vertsChanged)
                         .arg(UvProject::modeToString(mode))
                         .arg(QFileInfo(outputPath).fileName()));
        }
        return 0;
    }

    if (setSeams) {
        std::vector<UvPipeline::SeamEdge> edges;
        QString parseError;
        if (!UvPipeline::parseSeamEdgeList(seamSpec, edges, &parseError)) {
            err() << "Error: invalid --set-seams list — " << parseError << Qt::endl;
            return 2;
        }

        SentryReporter::addBreadcrumb(QStringLiteral("mesh.uv.seam"),
            QStringLiteral("set_seams count=%1").arg(edges.size()));

        QString seamError;
        if (!UvPipeline::setSeamsOnEntity(entity, edges, &seamError)) {
            err() << "Error: set-seams failed — " << seamError << Qt::endl;
            return 1;
        }

        auto* node = entity->getParentSceneNode();
        const QString fmt = formatForExtension(outputPath);
        if (MeshImporterExporter::exporter(node, QFileInfo(outputPath).absoluteFilePath(), fmt) != 0) {
            err() << "Error: export failed." << Qt::endl;
            return 1;
        }

        if (jsonOutput) {
            QJsonObject obj;
            obj[QStringLiteral("applied")] = true;
            obj[QStringLiteral("seamCount")] = static_cast<int>(edges.size());
            obj[QStringLiteral("output")] = outputPath;
            cliWrite(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented)) + "\n");
        } else {
            cliWrite(QStringLiteral("Set %1 seam edges\nWrote: %2\n")
                         .arg(edges.size())
                         .arg(QFileInfo(outputPath).fileName()));
        }
        return 0;
    }

    // --unwrap path
    UvUnwrapOptions opts;
    opts.resolution = std::max(64, resolution);
    opts.padding    = std::max(0, padding);
    opts.channel    = std::max(0, channel);
    opts.preserveOriginalAsBackup = preserveBackup;

    SentryReporter::addBreadcrumb(QStringLiteral("mesh.uv.unwrap"),
        QString("Unwrap %1 (res=%2 pad=%3 ch=%4)")
            .arg(fi.fileName()).arg(opts.resolution).arg(opts.padding).arg(opts.channel));

    const auto report = UvPipeline::unwrapEntity(entity, opts);
    if (!report.applied) {
        err() << "Error: UV unwrap failed — " << report.error << Qt::endl;
        return 1;
    }

    auto* node = entity->getParentSceneNode();
    const QString fmt = formatForExtension(outputPath);
    if (MeshImporterExporter::exporter(node, QFileInfo(outputPath).absoluteFilePath(), fmt) != 0) {
        err() << "Error: export failed." << Qt::endl;
        return 1;
    }

    if (jsonOutput) {
        cliWrite(QString::fromUtf8(
            QJsonDocument(UvUnwrap::reportToJson(report)).toJson(QJsonDocument::Indented)) + "\n");
    } else {
        cliWrite(UvUnwrap::reportToText(report)
                 + QString("Wrote: %1\n").arg(QFileInfo(outputPath).fileName()));
    }
    return 0;
}

int CLIPipeline::cmdRetopo(int argc, char* argv[])
{
    // Parse: retopo <file> [--target-faces N] [--max-angle DEG]
    //        [--shape-tol DEG] [--max-aspect R] -o <out> [--json]
    QString inputPath, outputPath;
    bool jsonOutput = false;
    int targetFaces = -1;
    double maxAngleDeg = 25.0;
    double shapeToleranceDeg = 65.0;
    double maxAspectRatio = 6.0;
    // --algo quadriflow (field-aligned remesh) options.
    QString algo = QStringLiteral("pair");
    QuadRemesh::Options qf;
    bool targetGiven = false;

    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == "retopo" || arg == "--cli") continue;
        if (arg == "--json") { jsonOutput = true; continue; }
        if (arg == "--algo" && i + 1 < argc) {
            algo = QString::fromLocal8Bit(argv[++i]).toLower();
            if (algo == QLatin1String("trianglepair") || algo == QLatin1String("triangle-pair"))
                algo = QStringLiteral("pair");
            if (algo != QLatin1String("pair") && algo != QLatin1String("quadriflow")) {
                err() << "Error: --algo must be pair or quadriflow." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--sharp") { qf.preserveSharp = true; continue; }        // default
        if (arg == "--no-sharp") { qf.preserveSharp = false; continue; }
        if (arg == "--boundary") { qf.preserveBoundary = true; continue; }
        if (arg == "--adaptive") { qf.adaptiveScale = true; continue; }     // default
        if (arg == "--no-adaptive") { qf.adaptiveScale = false; continue; }
        if (arg == "--no-bake") { qf.bakeTextures = false; continue; }
        if (arg == "--no-detail-normal") { qf.bakeDetailNormal = false; continue; }
        if ((arg == "--seed" || arg == "--voxel-res" || arg == "--texture-size" || arg == "--timeout"
             || arg == "--fit-iterations")
            && i + 1 < argc) {
            bool ok = false;
            const int v = QString::fromLocal8Bit(argv[++i]).toInt(&ok);
            if (!ok || v < 0) {
                err() << "Error: " << arg << " must be a non-negative integer." << Qt::endl;
                return 2;
            }
            if (arg == "--seed") qf.seed = v;
            else if (arg == "--voxel-res") qf.voxelResolution = v;
            else if (arg == "--texture-size") qf.textureSize = v;
            else if (arg == "--fit-iterations") qf.reprojectIterations = v;
            else qf.timeoutMs = v * 1000;
            continue;
        }
        if (arg == "--voxel" && i + 1 < argc) {
            bool ok = false;
            qf.voxel = QuadRemeshEntity::voxelModeFromString(QString::fromLocal8Bit(argv[++i]), &ok);
            if (!ok) {
                err() << "Error: --voxel must be auto, on or off." << Qt::endl;
                return 2;
            }
            continue;
        }
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputPath = QString::fromLocal8Bit(argv[++i]); continue;
        }
        if (arg == "--target-faces" && i + 1 < argc) {
            bool ok = false;
            const int v = QString::fromLocal8Bit(argv[++i]).toInt(&ok);
            if (!ok || v <= 0) {
                err() << "Error: --target-faces must be a positive integer." << Qt::endl;
                return 2;
            }
            targetFaces = v; targetGiven = true; continue;
        }
        if (arg == "--max-angle" && i + 1 < argc) {
            bool ok = false;
            const double v = QString::fromLocal8Bit(argv[++i]).toDouble(&ok);
            if (!ok || v < 0.0 || v > 180.0) {
                err() << "Error: --max-angle must be a number in [0, 180]." << Qt::endl;
                return 2;
            }
            maxAngleDeg = v; continue;
        }
        if (arg == "--shape-tol" && i + 1 < argc) {
            bool ok = false;
            const double v = QString::fromLocal8Bit(argv[++i]).toDouble(&ok);
            if (!ok || v < 0.0 || v > 90.0) {
                err() << "Error: --shape-tol must be a number in [0, 90]." << Qt::endl;
                return 2;
            }
            shapeToleranceDeg = v; continue;
        }
        if (arg == "--max-aspect" && i + 1 < argc) {
            bool ok = false;
            const double v = QString::fromLocal8Bit(argv[++i]).toDouble(&ok);
            if (!ok || v < 1.0) {
                err() << "Error: --max-aspect must be a number >= 1." << Qt::endl;
                return 2;
            }
            maxAspectRatio = v; continue;
        }
        if (!arg.startsWith("-") && inputPath.isEmpty()) {
            inputPath = arg; continue;
        }
    }

    if (inputPath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh retopo <file> [--target-faces N] "
                 "[--max-angle DEG] [--shape-tol DEG] [--max-aspect R] -o <out> [--json]"
              << Qt::endl;
        return 2;
    }
    if (outputPath.isEmpty()) {
        err() << "Error: -o <output> required." << Qt::endl;
        return 2;
    }

    QFileInfo fi(inputPath);
    if (!fi.exists()) {
        err() << "Error: file not found: " << inputPath << Qt::endl; return 1;
    }
    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.retopo"),
        QString("retopo .%1 target=%2 maxAngle=%3")
            .arg(fi.suffix()).arg(targetFaces).arg(maxAngleDeg));

    MeshImporterExporter::importer({fi.absoluteFilePath()});
    auto& entities = Manager::getSingleton()->getEntities();
    if (entities.isEmpty()) {
        err() << "Error: failed to load " << inputPath << Qt::endl; return 1;
    }
    if (entities.size() > 1) {
        err() << "Error: " << inputPath
              << " contains multiple mesh entities. `qtmesh retopo` "
                 "currently supports one entity per file."
              << Qt::endl;
        return 1;
    }
    Ogre::Entity* entity = entities.first();

    if (algo == QLatin1String("quadriflow"))
        return retopoQuadriFlow(entity, qf, targetGiven ? targetFaces : -1, outputPath, jsonOutput);

    QuadRetopoOptions opts;
    opts.targetFaces        = targetFaces;
    opts.maxAngleDeg        = maxAngleDeg;
    opts.shapeToleranceDeg  = shapeToleranceDeg;
    opts.maxAspectRatio     = maxAspectRatio;

    const auto report = QuadRetopo::retopologize(entity, opts);
    if (!report.applied) {
        err() << "Error: retopology failed — " << report.error << Qt::endl;
        return 1;
    }

    auto* node = entity->getParentSceneNode();
    const QString fmt = formatForExtension(outputPath);
    if (MeshImporterExporter::exporter(node, QFileInfo(outputPath).absoluteFilePath(), fmt) != 0) {
        err() << "Error: export failed." << Qt::endl;
        return 1;
    }

    if (jsonOutput) {
        cliWrite(QString::fromUtf8(
            QJsonDocument(QuadRetopo::reportToJson(report)).toJson(QJsonDocument::Indented)) + "\n");
    } else {
        cliWrite(QuadRetopo::reportToText(report)
                 + QString("Wrote: %1\n").arg(QFileInfo(outputPath).fileName()));
    }
    GamificationManager::noteOperation(
        QStringLiteral("retopo"),
        {{QStringLiteral("tris_before"), report.totalTrianglesBefore},
         {QStringLiteral("tris_after"), report.totalTrianglesAfterRetopo},
         {QStringLiteral("quad_ratio_after"), report.quadDominance()}},
        GamificationManager::Surface::Cli);
    return 0;
}

int CLIPipeline::retopoQuadriFlow(Ogre::Entity* entity, QuadRemesh::Options opts, int targetFaces,
                                  const QString& outputPath, bool jsonOutput)
{
    int inputTris = 0;
    if (entity && entity->getMesh())
        for (unsigned short i = 0; i < entity->getMesh()->getNumSubMeshes(); ++i) {
            const Ogre::SubMesh* sm = entity->getMesh()->getSubMesh(i);
            if (sm->indexData) inputTris += int(sm->indexData->indexCount / 3);
        }
    // Default budget: QuadRemesh::defaultTargetFaces (0.6x the triangles).
    opts.targetFaces = targetFaces > 0 ? targetFaces : QuadRemesh::defaultTargetFaces(inputTris);
    opts.progress = [](const QString& stage, double f) {
        if (f >= 0 && !stage.isEmpty())
            err() << QStringLiteral("  [%1%] %2").arg(int(f * 100)).arg(stage) << Qt::endl;
        return true;
    };
    SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.retopo"),
        QStringLiteral("quadriflow target=%1 voxel=%2 bake=%3")
            .arg(opts.targetFaces).arg(int(opts.voxel)).arg(opts.bakeTextures));

    const QString texDir = QFileInfo(outputPath).absolutePath();
    QuadRemeshEntity::Outcome out = QuadRemeshEntity::remeshEntity(entity, opts, texDir);
    if (!out.ok) {
        err() << "Error: quad remesh failed — " << out.error << Qt::endl;
        return 1;
    }
    // Swap the mesh in place on the entity's node (the command's swap logic,
    // run directly — there is no undo stack in a CLI run).
    const std::string name = entity->getName();
    ReplaceEntityMeshCommand swap(name, out.mesh, QStringLiteral("Quad Remesh"));
    swap.redo();
    Ogre::Entity* ne = nullptr;
    for (Ogre::Entity* e : Manager::getSingleton()->getEntities())
        if (e && e->getName() == name) ne = e;
    if (!swap.ok() || !ne) {
        err() << "Error: could not apply the remeshed mesh." << Qt::endl;
        return 1;
    }
    const QString fmt = formatForExtension(outputPath);
    if (MeshImporterExporter::exporter(ne->getParentSceneNode(), QFileInfo(outputPath).absoluteFilePath(), fmt) != 0) {
        err() << "Error: export failed." << Qt::endl;
        return 1;
    }
    const QString ext = QFileInfo(outputPath).suffix().toLower();
    const bool keepsQuads = ext == QLatin1String("fbx") || ext == QLatin1String("obj");
    if (jsonOutput) {
        QJsonObject j = QuadRemeshEntity::reportToJson(out.result);
        j[QStringLiteral("output")] = QFileInfo(outputPath).absoluteFilePath();
        j[QStringLiteral("quadsPreservedInOutput")] = keepsQuads;
        QJsonArray tex;
        for (const QString& t : out.texturePaths) tex.append(t);
        j[QStringLiteral("textures")] = tex;
        cliWrite(QString::fromUtf8(QJsonDocument(j).toJson(QJsonDocument::Indented)) + "\n");
    } else {
        QString text = QuadRemeshEntity::reportToText(out.result);
        if (!keepsQuads)
            text += QStringLiteral("  note: .%1 stores triangles — use .fbx or .obj to keep the quads\n").arg(ext);
        cliWrite(text + QStringLiteral("Wrote: %1\n").arg(QFileInfo(outputPath).fileName()));
    }
    GamificationManager::noteOperation(
        QStringLiteral("retopo"),
        {{QStringLiteral("tris_before"), out.result.inputTriangles},
         {QStringLiteral("tris_after"), int(out.result.indices.size() / 3)},
         {QStringLiteral("quad_ratio_after"),
          out.result.quads + out.result.triangles > 0
              ? double(out.result.quads) / (out.result.quads + out.result.triangles) : 0.0}},
        GamificationManager::Surface::Cli);
    return 0;
}

int CLIPipeline::cmdSkin(int argc, char* argv[])
{
    // Parse: skin <file> [--algo geodesic-voxel|inverse-distance|unirig]
    //        [--max-influences N] [--falloff F] [--max-distance D]
    //        [--voxel-res N] [--smooth-iterations N]
    //        [--skip-unweighted] [--merge] -o <out> [--json]
    QString inputPath, outputPath;
    bool jsonOutput = false;
    int  maxInfluences = 4;
    double falloff = 4.0;
    double maxDistance = 0.5;
    bool skipUnweighted = false;
    bool replaceExisting = true;
    QString algoName = QStringLiteral("skintokens");
    bool rigidSkin = false;   // #1013: --rigid → rigidOptions() + inverse-distance
    int voxelRes = 64;
    int smoothIterations = 3;
    bool evaluateMode = false;      // #819 Slice E: metrics, no write
    QString comparePath;            // #819 Slice E: reference-skin diff

    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == "skin" || arg == "--cli") continue;
        if (arg == "--json") { jsonOutput = true; continue; }
        if (arg == "--rigid") { rigidSkin = true; continue; }   // #1013
        if (arg == "--skip-unweighted") { skipUnweighted = true; continue; }
        if (arg == "--merge") { replaceExisting = false; continue; }
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputPath = QString::fromLocal8Bit(argv[++i]); continue;
        }
        if (arg == "--algo" && i + 1 < argc) {
            algoName = QString::fromLocal8Bit(argv[++i]).toLower();
            if (algoName != "skintokens" && algoName != "geodesic-voxel"
                && algoName != "inverse-distance"
                && algoName != "envelope"
                && algoName != "unirig") {   // deprecated alias of skintokens
                err() << "Error: --algo must be 'skintokens', "
                         "'geodesic-voxel', 'inverse-distance', or 'envelope'."
                      << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--voxel-res" && i + 1 < argc) {
            bool ok = false;
            const int v = QString::fromLocal8Bit(argv[++i]).toInt(&ok);
            if (!ok || v < 8 || v > 256) {
                err() << "Error: --voxel-res must be in [8, 256]." << Qt::endl;
                return 2;
            }
            voxelRes = v; continue;
        }
        if (arg == "--smooth-iterations" && i + 1 < argc) {
            bool ok = false;
            const int v = QString::fromLocal8Bit(argv[++i]).toInt(&ok);
            if (!ok || v < 0 || v > 50) {
                err() << "Error: --smooth-iterations must be in [0, 50]." << Qt::endl;
                return 2;
            }
            smoothIterations = v; continue;
        }
        if (arg == "--max-influences" && i + 1 < argc) {
            bool ok = false;
            const int v = QString::fromLocal8Bit(argv[++i]).toInt(&ok);
            if (!ok || v < 1 || v > 8) {
                err() << "Error: --max-influences must be in [1, 8]." << Qt::endl;
                return 2;
            }
            maxInfluences = v; continue;
        }
        if (arg == "--falloff" && i + 1 < argc) {
            bool ok = false;
            const double v = QString::fromLocal8Bit(argv[++i]).toDouble(&ok);
            if (!ok || v < 0.5 || v > 16.0) {
                err() << "Error: --falloff must be in [0.5, 16]." << Qt::endl;
                return 2;
            }
            falloff = v; continue;
        }
        if (arg == "--max-distance" && i + 1 < argc) {
            bool ok = false;
            const double v = QString::fromLocal8Bit(argv[++i]).toDouble(&ok);
            if (!ok || v < 0.0 || v > 10.0) {
                err() << "Error: --max-distance must be in [0, 10]." << Qt::endl;
                return 2;
            }
            maxDistance = v; continue;
        }
        if (arg == "--evaluate") { evaluateMode = true; continue; }
        if (arg == "--compare" && i + 1 < argc) {
            comparePath = QString::fromLocal8Bit(argv[++i]); continue;
        }
        if (!arg.startsWith("-") && inputPath.isEmpty()) {
            inputPath = arg; continue;
        }
    }

    if (inputPath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh skin <file> "
                 "[--algo skintokens|geodesic-voxel|inverse-distance|envelope] "
                 "[--max-influences N] [--falloff F] [--max-distance D] "
                 "[--voxel-res N] [--smooth-iterations N] "
                 "[--skip-unweighted] [--merge] -o <out> [--json]\n"
                 "       qtmesh skin <file> --evaluate [--voxel-res N] [--json]\n"
                 "       qtmesh skin <file> --compare <reference> [--json]"
              << Qt::endl;
        return 2;
    }
    const bool analysisMode = evaluateMode || !comparePath.isEmpty();
    if (outputPath.isEmpty() && !analysisMode) {
        err() << "Error: -o <output> required." << Qt::endl;
        return 2;
    }

    QFileInfo fi(inputPath);
    if (!fi.exists()) {
        err() << "Error: file not found: " << inputPath << Qt::endl; return 1;
    }
    if (!comparePath.isEmpty() && !QFileInfo::exists(comparePath)) {
        err() << "Error: reference file not found: " << comparePath << Qt::endl;
        return 1;
    }
    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb(
        QStringLiteral("ai.assist.skin.%1").arg(algoName),
        QString("skin .%1 maxInf=%2 falloff=%3 voxelRes=%4 smooth=%5")
            .arg(fi.suffix()).arg(maxInfluences).arg(falloff)
            .arg(voxelRes).arg(smoothIterations));
    SentryReporter::addBreadcrumb(QStringLiteral("file.import"),
        QString("Importing %1").arg(fi.absoluteFilePath()));

    MeshImporterExporter::importer({fi.absoluteFilePath()});
    // Filter to real Ogre::Entity objects — Manager::getEntities()
    // can include helper ManualObjects, which would make a
    // single-entity file look multi-entity (and cast wrong).
    QList<Ogre::Entity*> meshEntities;
    for (Ogre::Entity* e : Manager::getSingleton()->getEntities()) {
        if (e && e->getMovableType() == "Entity")
            meshEntities.push_back(e);
    }
    if (meshEntities.isEmpty()) {
        err() << "Error: failed to load " << inputPath << Qt::endl; return 1;
    }
    if (meshEntities.size() > 1) {
        err() << "Error: " << inputPath
              << " contains multiple mesh entities. `qtmesh skin` "
                 "currently supports one entity per file."
              << Qt::endl;
        return 1;
    }
    Ogre::Entity* entity = meshEntities.first();

    // ── #819 Slice E: metrics / reference-comparison modes ─────────
    // Both analyse the EXISTING weights; nothing is written.
    if (analysisMode) {
        QJsonObject evalReport;
        QString evalError;
        if (!comparePath.isEmpty()) {
            SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.skin.compare"),
                QString("skin --compare .%1").arg(fi.suffix()));
            // Import the reference into the same scene and diff the
            // sets to find its entity.
            SentryReporter::addBreadcrumb(QStringLiteral("file.import"),
                QString("Importing %1").arg(QFileInfo(comparePath).absoluteFilePath()));
            MeshImporterExporter::importer(
                {QFileInfo(comparePath).absoluteFilePath()});
            Ogre::Entity* refEntity = nullptr;
            for (Ogre::Entity* e : Manager::getSingleton()->getEntities()) {
                if (e && e->getMovableType() == "Entity"
                    && !meshEntities.contains(e)) {
                    refEntity = e;
                    break;
                }
            }
            if (!refEntity) {
                err() << "Error: failed to load reference " << comparePath
                      << Qt::endl;
                return 1;
            }
            evalReport = SkinEvaluate::compare(entity, refEntity, &evalError);
        } else {
            SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.skin.evaluate"),
                QString("skin --evaluate .%1 voxelRes=%2")
                    .arg(fi.suffix()).arg(voxelRes));
            evalReport = SkinEvaluate::evaluate(entity, voxelRes, &evalError);
        }
        if (evalReport.isEmpty()) {
            err() << "Error: " << (evalError.isEmpty()
                    ? QStringLiteral("evaluation failed") : evalError)
                  << Qt::endl;
            return 1;
        }
        if (jsonOutput) {
            cliWrite(QString::fromUtf8(
                QJsonDocument(evalReport).toJson(QJsonDocument::Indented)) + "\n");
        } else {
            cliWrite(SkinEvaluate::reportToText(evalReport));
        }
        return 0;
    }

    SkinWeightsOptions opts;
    opts.maxInfluencesPerVertex = maxInfluences;
    opts.falloff                = falloff;
    opts.maxInfluenceDistance   = maxDistance;
    opts.skipUnweightedBones    = skipUnweighted;
    opts.replaceExisting        = replaceExisting;
    opts.voxelResolution        = voxelRes;
    opts.smoothIterations       = smoothIterations;

    const auto report = SkinWeights::computeAndApply(
        entity, rigidSkin ? SkinWeights::rigidOptions() : opts,
        rigidSkin ? SkinWeights::Algorithm::InverseDistance : SkinWeights::algorithmFromString(algoName));
    if (!report.applied) {
        err() << "Error: skin weights failed — " << report.error << Qt::endl;
        return 1;
    }

    auto* node = entity->getParentSceneNode();
    const QString fmt = formatForExtension(outputPath);
    SentryReporter::addBreadcrumb(QStringLiteral("file.export"),
        QString("Exporting %1").arg(QFileInfo(outputPath).absoluteFilePath()));
    if (MeshImporterExporter::exporter(node, QFileInfo(outputPath).absoluteFilePath(), fmt) != 0) {
        err() << "Error: export failed." << Qt::endl;
        return 1;
    }

    if (jsonOutput) {
        cliWrite(QString::fromUtf8(
            QJsonDocument(SkinWeights::reportToJson(report)).toJson(QJsonDocument::Indented)) + "\n");
    } else {
        cliWrite(SkinWeights::reportToText(report)
                 + QString("Wrote: %1\n").arg(QFileInfo(outputPath).fileName()));
    }
    GamificationManager::noteOperation(
        QStringLiteral("skin_weights"),
        {{QStringLiteral("verts_weighted"), report.totalVerticesProcessed},
         {QStringLiteral("max_influences"), opts.maxInfluencesPerVertex}},
        GamificationManager::Surface::Cli);
    return 0;
}

int CLIPipeline::cmdRig(int argc, char* argv[])
{
    // Parse: rig <file> [--skeleton humanoid|biped|quadruped|generic]
    //        [--algo pinocchio|unirig] [--skin] [--up-axis x|y|z] -o <out> [--json]
    //   or:  rig <file> --mirror-info [--json]              (slice E #559)
    //   or:  rig <file> --mirror-weights [--plane x|y|z] -o <out> [--json]
    QString inputPath, outputPath, templateName = QStringLiteral("humanoid");
    QString algoName = QStringLiteral("pinocchio");
    QString planeName = QStringLiteral("x");
    bool jsonOutput = false;
    bool alsoSkin = false;
    bool rigid = false;   // #1013: --rigid = skin with SkinWeights::rigidOptions()
    bool mirrorInfo = false;
    bool mirrorWeights = false;
    int upAxis = 1;   // +Y default

    // #564 rig-edit ops, applied in command-line order through RigOps (the
    // same core the MCP tools use). `--parent`/`--pos`/... modify the op
    // that precedes them.
    struct RigEdit {
        QString op;           // add-bone, remove-bone, rename-bone, ...
        QString a, b;         // bone / names
        QString parent;       // add-bone
        QString pos;          // add-bone "x,y,z"
        QString target;       // attach-bone --to
        QString anim;         // capture-rest-pose
        QString bones;        // capture-rest-pose "a,b"
        double time = 0.0;
        int n = 0;            // smooth iterations / limit
        bool transfer = true;  // matches the MCP default (weights go to the parent)
        bool removeChildren = false, keepLocal = false, timeSet = false;
    };
    QList<RigEdit> rigEdits;
    bool listBones = false;
    auto needVal = [&](int i, int count) {
        for (int k = 1; k <= count; ++k)
            if (i + k >= argc || QString::fromLocal8Bit(argv[i + k]).startsWith("-")) return false;
        return true;
    };

    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == "rig" || arg == "--cli") continue;
        if (arg == "--list-bones") { listBones = true; continue; }
        if (arg == "--add-bone" || arg == "--remove-bone" || arg == "--duplicate-bone"
            || arg == "--attach-bone") {
            if (!needVal(i, 1)) { err() << "Error: " << arg << " requires a bone name." << Qt::endl; return 2; }
            RigEdit e; e.op = arg.mid(2); e.a = QString::fromLocal8Bit(argv[++i]);
            rigEdits.push_back(e); continue;
        }
        if (arg == "--rename-bone" || arg == "--reparent") {
            if (!needVal(i, 2)) { err() << "Error: " << arg << " requires two names." << Qt::endl; return 2; }
            RigEdit e; e.op = arg.mid(2);
            e.a = QString::fromLocal8Bit(argv[++i]); e.b = QString::fromLocal8Bit(argv[++i]);
            rigEdits.push_back(e); continue;
        }
        if (arg == "--capture-rest-pose" || arg == "--reset-rest-pose"
            || arg == "--normalize-weights") {
            RigEdit e; e.op = arg.mid(2); rigEdits.push_back(e); continue;
        }
        if (arg == "--paint-weights") {
            if (!needVal(i, 1)) { err() << "Error: --paint-weights requires a strokes .json file." << Qt::endl; return 2; }
            RigEdit e; e.op = arg.mid(2); e.a = QString::fromLocal8Bit(argv[++i]);
            rigEdits.push_back(e); continue;
        }
        if (arg == "--smooth-weights" || arg == "--limit-weights") {
            if (!needVal(i, 1)) { err() << "Error: " << arg << " requires a number." << Qt::endl; return 2; }
            bool ok = false;
            RigEdit e; e.op = arg.mid(2); e.n = QString::fromLocal8Bit(argv[++i]).toInt(&ok);
            if (!ok) { err() << "Error: " << arg << " requires an integer." << Qt::endl; return 2; }
            rigEdits.push_back(e); continue;
        }
        if (!rigEdits.isEmpty()
            && (arg == "--parent" || arg == "--pos" || arg == "--to" || arg == "--animation"
                || arg == "--bones" || arg == "--time" || arg == "--transfer-weights"
                || arg == "--no-transfer-weights" || arg == "--remove-children"
                || arg == "--keep-local" || arg == "--keep-world")) {
            // Modifiers of the preceding op. A modifier that does not belong to
            // that op is an ERROR (silently dropping it ran a different edit).
            RigEdit& last = rigEdits.last();
            auto belongs = [&](const char* op) { return last.op == QLatin1String(op); };
            auto value = [&](bool allowDash) -> QString {
                if (i + 1 >= argc) return QString();
                const QString v = QString::fromLocal8Bit(argv[i + 1]);
                if (!allowDash && v.startsWith("-")) return QString();
                ++i; return v;
            };
            auto bad = [&](const QString& why) { err() << "Error: " << arg << " " << why << Qt::endl; return 2; };
            if (arg == "--parent") {
                if (!belongs("add-bone")) return bad("only applies to --add-bone.");
                last.parent = value(false);
                if (last.parent.isEmpty()) return bad("requires a bone name.");
            } else if (arg == "--pos") {
                if (!belongs("add-bone")) return bad("only applies to --add-bone.");
                last.pos = value(true);     // may start with '-' (negative x)
                if (last.pos.isEmpty()) return bad("requires x,y,z.");
            } else if (arg == "--to") {
                if (!belongs("attach-bone")) return bad("only applies to --attach-bone.");
                last.target = value(false);
                if (last.target.isEmpty()) return bad("requires a target file.");
            } else if (arg == "--animation" || arg == "--bones" || arg == "--time") {
                if (!belongs("capture-rest-pose")) return bad("only applies to --capture-rest-pose.");
                const QString v = value(false);
                if (v.isEmpty()) return bad("requires a value.");
                if (arg == "--animation") last.anim = v;
                else if (arg == "--bones") last.bones = v;
                else {
                    bool ok = false;
                    last.time = v.toDouble(&ok);
                    if (!ok || !std::isfinite(last.time) || last.time < 0.0) return bad("requires a non-negative number of seconds.");
                    last.timeSet = true;
                }
            } else if (arg == "--transfer-weights" || arg == "--no-transfer-weights" || arg == "--remove-children") {
                if (!belongs("remove-bone")) return bad("only applies to --remove-bone.");
                if (arg == "--remove-children") last.removeChildren = true;
                else last.transfer = (arg == "--transfer-weights");
            } else {   // --keep-local / --keep-world
                if (!belongs("reparent")) return bad("only applies to --reparent.");
                last.keepLocal = (arg == "--keep-local");
            }
            continue;
        }
        if (arg == "--json") { jsonOutput = true; continue; }
        if (arg == "--skin") { alsoSkin = true; continue; }
        if (arg == "--rigid") { alsoSkin = true; rigid = true; continue; }
        if (arg == "--mirror-info") { mirrorInfo = true; continue; }
        if (arg == "--mirror-weights") { mirrorWeights = true; continue; }
        if (arg == "--plane") {
            // Reject a missing/absent value rather than silently mirroring
            // across X — a wrong plane produces a plausible but wrong result.
            if (i + 1 >= argc || QString::fromLocal8Bit(argv[i + 1]).startsWith("-")) {
                err() << "Error: --plane requires 'x', 'y', or 'z'." << Qt::endl;
                return 2;
            }
            planeName = QString::fromLocal8Bit(argv[++i]).toLower();
            PoseMirror::Plane parsed;
            if (!PoseMirror::planeFromId(planeName, &parsed)) {
                err() << "Error: --plane must be 'x', 'y', or 'z' (got '"
                      << planeName << "')." << Qt::endl;
                return 2;
            }
            continue;
        }
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputPath = QString::fromLocal8Bit(argv[++i]); continue;
        }
        if ((arg == "--skeleton" || arg == "--template") && i + 1 < argc) {
            templateName = QString::fromLocal8Bit(argv[++i]); continue;
        }
        if (arg == "--algo") {
            // Reject a missing value (e.g. `--algo -o out`) instead of silently
            // swallowing the next flag and falling back to the default.
            if (i + 1 >= argc || QString::fromLocal8Bit(argv[i + 1]).startsWith("-")) {
                err() << "Error: --algo requires 'pinocchio', 'unirig', or 'rignet'."
                      << Qt::endl;
                return 2;
            }
            algoName = QString::fromLocal8Bit(argv[++i]).toLower();
            if (algoName != "pinocchio" && algoName != "unirig" && algoName != "rignet") {
                err() << "Error: --algo must be 'pinocchio' or 'unirig' (got '"
                      << algoName << "')." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--up-axis") {
            if (i + 1 >= argc) {
                err() << "Error: --up-axis requires a value (x, y, or z)." << Qt::endl;
                return 2;
            }
            const QString a = QString::fromLocal8Bit(argv[++i]).toLower();
            if (a == "x") upAxis = 0;
            else if (a == "y") upAxis = 1;
            else if (a == "z") upAxis = 2;
            else { err() << "Error: --up-axis must be x, y, or z." << Qt::endl; return 2; }
            continue;
        }
        if (!arg.startsWith("-") && inputPath.isEmpty()) {
            inputPath = arg; continue;
        }
    }

    if (inputPath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh rig <file> [--skeleton humanoid|biped|quadruped|generic|vehicle] [--rigid] "
                 "[--algo pinocchio|unirig] [--skin] [--up-axis x|y|z] -o <out> [--json]" << Qt::endl;
        err() << "   or: qtmesh rig <file> --mirror-info [--json]" << Qt::endl;
        err() << "   or: qtmesh rig <file> --mirror-weights [--plane x|y|z] -o <out> [--json]"
              << Qt::endl;
        return 2;
    }
    if (mirrorInfo && mirrorWeights) {
        err() << "Error: --mirror-info is a read-only report; it cannot be combined "
                 "with --mirror-weights." << Qt::endl;
        return 2;
    }
    // --mirror-info writes nothing, so -o is not required (and requiring it
    // would make a pure diagnostic look like a mutating command).
    if (outputPath.isEmpty() && !mirrorInfo && !(listBones && rigEdits.isEmpty())) {
        err() << "Error: -o <output> required." << Qt::endl;
        return 2;
    }

    QFileInfo fi(inputPath);
    if (!fi.exists()) {
        err() << "Error: file not found: " << inputPath << Qt::endl; return 1;
    }
    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.auto_rig"),
        QString("rig .%1 template=%2 algo=%3 skin=%4")
            .arg(fi.suffix(), templateName, algoName).arg(alsoSkin));
    // Extension only — absolute paths leak usernames/directory structure
    // into telemetry.
    SentryReporter::addBreadcrumb(QStringLiteral("file.import"),
        QString("Importing .%1 for facerig").arg(fi.suffix()));

    MeshImporterExporter::importer({fi.absoluteFilePath()});
    QList<Ogre::Entity*> meshEntities;
    for (Ogre::Entity* e : Manager::getSingleton()->getEntities()) {
        if (e && e->getMovableType() == "Entity")
            meshEntities.push_back(e);
    }
    if (meshEntities.isEmpty()) {
        err() << "Error: failed to load " << inputPath << Qt::endl; return 1;
    }
    bool hasAttach = false;
    QString attachTargetPath;
    for (const RigEdit& e : rigEdits) {
        if (e.op != "attach-bone") continue;
        hasAttach = true;
        if (e.target.isEmpty()) {
            err() << "Error: --attach-bone requires --to <target file>." << Qt::endl;
            return 2;
        }
        if (!attachTargetPath.isEmpty()
            && QFileInfo(e.target).absoluteFilePath() != QFileInfo(attachTargetPath).absoluteFilePath()) {
            err() << "Error: --attach-bone with different --to files in one command is not supported "
                     "(one export per run)." << Qt::endl;
            return 2;
        }
        attachTargetPath = e.target;
    }
    if (hasAttach) {
        for (const RigEdit& e : rigEdits)
            if (e.op != "attach-bone") {
                // The export is the TARGET file, so edits to the source would be lost.
                err() << "Error: --attach-bone cannot be combined with other rig edits in one run "
                         "(the output is the target file; edit the source first)." << Qt::endl;
                return 2;
            }
    }
    if ((listBones || !rigEdits.isEmpty()) && (mirrorInfo || mirrorWeights || alsoSkin)) {
        err() << "Error: rig edits / --list-bones cannot be combined with --mirror-info, "
                 "--mirror-weights, --skin or --rigid in one run." << Qt::endl;
        return 2;
    }
    if (listBones && !rigEdits.isEmpty()) {
        err() << "Error: --list-bones is read-only; run it without edit operations." << Qt::endl;
        return 2;
    }
    Ogre::Entity* attachTarget = nullptr;
    if (hasAttach) {
        const QString tgt = attachTargetPath;
        if (!QFileInfo::exists(tgt)) { err() << "Error: file not found: " << tgt << Qt::endl; return 1; }
        const int before = meshEntities.size();
        MeshImporterExporter::importer({QFileInfo(tgt).absoluteFilePath()});
        QList<Ogre::Entity*> all;
        for (Ogre::Entity* e : Manager::getSingleton()->getEntities())
            if (e && e->getMovableType() == "Entity") all.push_back(e);
        if (all.size() != before + 1) {
            err() << "Error: " << tgt << " must contain exactly one mesh entity." << Qt::endl;
            return 1;
        }
        attachTarget = all.last();
    }
    if (hasAttach ? meshEntities.size() != 1 : meshEntities.size() > 1) {
        err() << "Error: " << inputPath
              << " contains multiple mesh entities. `qtmesh rig` supports one "
                 "entity per file." << Qt::endl;
        return 1;
    }
    Ogre::Entity* entity = meshEntities.first();

    // ── slice J (#564): bone/rest-pose/weight edits + listing ─────────────
    if (listBones || !rigEdits.isEmpty()) {
        QJsonArray log;
        for (const RigEdit& e : rigEdits) {
            RigOps::Result r;
            const bool undo = false;
            if (e.op == "add-bone") {
                std::optional<Ogre::Vector3> pos;
                if (!e.pos.isEmpty()) {
                    const QStringList p = e.pos.split(',');
                    bool a = false, b = false, c = false;
                    if (p.size() != 3) { err() << "Error: --pos expects x,y,z." << Qt::endl; return 2; }
                    const float x = p[0].toFloat(&a), y = p[1].toFloat(&b), z = p[2].toFloat(&c);
                    if (!a || !b || !c) { err() << "Error: --pos expects numbers." << Qt::endl; return 2; }
                    pos = Ogre::Vector3(x, y, z);
                }
                r = RigOps::addBone(entity, e.a, e.parent, pos, undo);
            } else if (e.op == "remove-bone") {
                r = RigOps::removeBone(entity, e.a, e.removeChildren, e.transfer, undo);
            } else if (e.op == "rename-bone") {
                r = RigOps::renameBone(entity, e.a, e.b, undo);
            } else if (e.op == "duplicate-bone") {
                r = RigOps::duplicateBone(entity, e.a, undo);
            } else if (e.op == "reparent") {
                r = RigOps::reparentBone(entity, e.a, e.b, !e.keepLocal, undo);
            } else if (e.op == "attach-bone") {
                r = RigOps::attachBones(entity, {e.a}, attachTarget, undo);
            } else if (e.op == "capture-rest-pose") {
                QString perr;
                if (e.timeSet && e.anim.isEmpty()) {
                    err() << "Error: --time requires --animation." << Qt::endl; return 2;
                }
                if (!e.anim.isEmpty() && !RigOps::poseAt(entity, e.anim, static_cast<float>(e.time), &perr)) {
                    err() << "Error: " << perr << Qt::endl; return 1;
                }
                r = RigOps::captureRestPose(entity,
                        e.bones.isEmpty() ? QStringList() : e.bones.split(','), undo);
            } else if (e.op == "reset-rest-pose") {
                r = RigOps::resetRestPose(entity, undo);
            } else if (e.op == "normalize-weights") {
                r = RigOps::weightOp(entity, RigOps::WeightOp::Normalize, 0);
            } else if (e.op == "paint-weights") {
                QFile sf(e.a);
                QJsonParseError pe;
                const QJsonDocument sd = sf.open(QIODevice::ReadOnly)
                    ? QJsonDocument::fromJson(sf.readAll(), &pe) : QJsonDocument();
                const QJsonArray strokes = sd.isArray() ? sd.array()
                    : sd.object().value("strokes").toArray();
                if (strokes.isEmpty()) {
                    err() << "Error: " << e.a << " is not a strokes JSON (an array, or {\"strokes\":[...]})." << Qt::endl;
                    return 2;
                }
                r = RigOps::paintStrokes(entity, strokes);
            } else if (e.op == "smooth-weights") {
                r = RigOps::weightOp(entity, RigOps::WeightOp::Smooth, e.n);
            } else if (e.op == "limit-weights") {
                r = RigOps::weightOp(entity, RigOps::WeightOp::Limit, e.n);
            }
            if (!r.ok) {
                err() << "Error: " << e.op << ": " << r.error << Qt::endl;
                return 1;
            }
            QJsonObject entry = r.data;
            entry["op"] = e.op;
            log.append(entry);
        }

        if (listBones && rigEdits.isEmpty()) {
            const RigOps::Result r = RigOps::listBones(entity);
            if (!r.ok) { err() << "Error: " << r.error << Qt::endl; return 1; }
            if (jsonOutput) {
                writeOutput(QString::fromUtf8(QJsonDocument(r.data).toJson(QJsonDocument::Indented)));
            } else {
                QString text = QStringLiteral("Bones: %1\n").arg(r.data["boneCount"].toInt());
                for (const QJsonValue& v : r.data["bones"].toArray()) {
                    const QJsonObject o = v.toObject();
                    text += QStringLiteral("  %1  (parent: %2, children: %3, weighted verts: %4)\n")
                                .arg(o["name"].toString(),
                                     o["parent"].toString().isEmpty() ? QStringLiteral("-") : o["parent"].toString())
                                .arg(o["children"].toInt()).arg(o["weightedVertices"].toInt());
                    const auto fmt = [](const QJsonValue& v) {
                        QStringList p;
                        for (const QJsonValue& c : v.toArray()) p << QString::number(c.toDouble(), 'g', 5);
                        return p.join(',');
                    };
                    text += QStringLiteral("      local: pos [%1] rot(wxyz) [%2] scale [%3]\n")
                                .arg(fmt(o["position"]), fmt(o["rotation"]), fmt(o["scale"]));
                }
                writeOutput(text);
            }
            return 0;
        }

        Ogre::Entity* outEntity = attachTarget ? attachTarget : entity;
        auto* enode = outEntity->getParentSceneNode();
        const QString efmt = formatForExtension(outputPath);
        SentryReporter::addBreadcrumb(QStringLiteral("file.export"),
            QString("Exporting %1").arg(QFileInfo(outputPath).suffix()));
        if (MeshImporterExporter::exporter(
                enode, QFileInfo(outputPath).absoluteFilePath(), efmt) != 0) {
            err() << "Error: export failed." << Qt::endl;
            return 1;
        }
        if (jsonOutput) {
            QJsonObject root;
            root["operations"] = log;
            root["output"] = outputPath;
            writeOutput(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
        } else {
            writeOutput(QStringLiteral("Applied %1 rig edit(s) -> %2\n")
                            .arg(rigEdits.size()).arg(outputPath));
        }
        return 0;
    }

    // ── slice E (#559): mirror modes ──────────────────────────────────────
    if (mirrorInfo || mirrorWeights) {
        if (!entity->hasSkeleton()) {
            err() << "Error: " << inputPath << " has no skeleton — nothing to mirror."
                  << Qt::endl;
            return 1;
        }
        Ogre::SkeletonInstance* skel = entity->getSkeleton();
        QStringList boneNames;
        for (unsigned short i = 0; i < skel->getNumBones(); ++i)
            boneNames.push_back(QString::fromStdString(skel->getBone(i)->getName()));

        const BoneNaming::Map naming(BoneNaming::loadCustomRules());
        const BoneNaming::PairingReport rep = naming.pair(boneNames);

        if (mirrorInfo) {
            if (jsonOutput) {
                QJsonArray pairs;
                for (const auto& p : rep.pairs) {
                    QJsonObject o;
                    o["left"] = p.left;
                    o["right"] = p.right;
                    o["convention"] = p.convention;
                    pairs.append(o);
                }
                QJsonObject root;
                root["boneCount"] = boneNames.size();
                root["pairCount"] = rep.pairCount();
                root["pairs"] = pairs;
                root["centerBones"] = QJsonArray::fromStringList(rep.centerBones);
                root["unpairedSided"] = QJsonArray::fromStringList(rep.unpairedSided);
                root["collisions"] = QJsonArray::fromStringList(rep.collisions);
                writeOutput(QString::fromUtf8(
                    QJsonDocument(root).toJson(QJsonDocument::Indented)));
            } else {
                QString text;
                text += QStringLiteral("Bones: %1  Pairs: %2\n")
                            .arg(boneNames.size()).arg(rep.pairCount());
                for (const auto& p : rep.pairs)
                    text += QStringLiteral("  %1  <->  %2   [%3]\n")
                                .arg(p.left, p.right, p.convention);
                if (!rep.centerBones.isEmpty())
                    text += QStringLiteral("Centre (mirrored in place): %1\n")
                                .arg(rep.centerBones.join(QStringLiteral(", ")));
                if (!rep.unpairedSided.isEmpty())
                    text += QStringLiteral("Side-named but UNPAIRED (partner missing): %1\n")
                                .arg(rep.unpairedSided.join(QStringLiteral(", ")));
                if (!rep.collisions.isEmpty())
                    text += QStringLiteral("COLLISIONS (two bones map onto one): %1\n")
                                .arg(rep.collisions.join(QStringLiteral(", ")));
                if (rep.pairCount() == 0)
                    text += QStringLiteral("No left/right pairs detected — this rig's "
                                           "names follow no recognised convention.\n");
                writeOutput(text);
            }
            return 0;
        }

        // --mirror-weights: bone-pair-aware weight mirror, then export.
        PoseMirror::Plane plane = PoseMirror::Plane::X;
        PoseMirror::planeFromId(planeName, &plane);
        const int axis = (plane == PoseMirror::Plane::X) ? 0
                       : (plane == PoseMirror::Plane::Y) ? 1 : 2;

        SkinEvaluate::EvalData data;
        QString extractErr;
        if (!SkinEvaluate::extract(entity, data, &extractErr)) {
            err() << "Error: could not read skinning — " << extractErr << Qt::endl;
            return 1;
        }
        if (data.weights.empty()) {
            err() << "Error: no skin weights on " << inputPath << Qt::endl;
            return 1;
        }
        // Handle → counterpart handle, via the SHARED builder the GUI
        // controller also uses, so the two surfaces cannot pair differently.
        const std::vector<int> pairTable =
            BoneNaming::buildPairTable(data.boneNames, naming);

        SentryReporter::addBreadcrumb(QStringLiteral("scene.skel.mirror.weights"),
            QString("cli mirror-weights plane=%1 pairs=%2")
                .arg(planeName).arg(rep.pairCount()));

        const int changed = WeightPaintOps::mirrorByPositionWithBonePairs(
            data.positions.data(), static_cast<int>(data.weights.size()),
            data.weights, axis, /*pivot=*/0.0, /*tolerance=*/0.001, pairTable);
        if (changed <= 0) {
            err() << "Error: no vertices had a mirror partner within tolerance — "
                     "is the mesh symmetric about the " << planeName << " axis?"
                  << Qt::endl;
            return 1;
        }
        QString applyErr;
        if (!SkinEvaluate::applyWeights(entity, data, &applyErr)) {
            err() << "Error: failed to write mirrored weights — " << applyErr << Qt::endl;
            return 1;
        }

        auto* mnode = entity->getParentSceneNode();
        const QString mfmt = formatForExtension(outputPath);
        SentryReporter::addBreadcrumb(QStringLiteral("file.export"),
            QString("Exporting %1").arg(QFileInfo(outputPath).absoluteFilePath()));
        if (MeshImporterExporter::exporter(
                mnode, QFileInfo(outputPath).absoluteFilePath(), mfmt) != 0) {
            err() << "Error: export failed." << Qt::endl;
            return 1;
        }
        if (jsonOutput) {
            QJsonObject root;
            root["mirroredVertices"] = changed;
            root["bonePairs"] = rep.pairCount();
            root["plane"] = planeName;
            root["output"] = outputPath;
            writeOutput(QString::fromUtf8(
                QJsonDocument(root).toJson(QJsonDocument::Indented)));
        } else {
            QString text = QStringLiteral("Mirrored %1 vertices across %2 using "
                                          "%3 bone pair(s) -> %4\n")
                               .arg(changed).arg(planeName.toUpper())
                               .arg(rep.pairCount()).arg(outputPath);
            if (rep.pairCount() == 0)
                text += QStringLiteral("Note: no left/right bone pairs were detected, "
                                       "so bone handles were not swapped.\n");
            writeOutput(text);
        }
        return 0;
    }

    AutoRig::Options opts;
    opts.tmpl      = AutoRig::templateFromString(templateName);
    opts.algorithm = AutoRig::algorithmFromString(algoName);
    opts.upAxis    = upAxis;

    AutoRig::Report report = AutoRig::rigEntity(entity, opts);
    // Surface a RigNet→Pinocchio fallback so the user knows why the result is
    // template-based (e.g. offline / model not yet hosted / non-ONNX build).
    if (!report.fallbackReason.isEmpty())
        err() << "Note: " << report.fallbackReason << Qt::endl;
    if (!report.applied) {
        err() << "Error: auto-rig failed — " << report.error << Qt::endl;
        return 1;
    }

    // Optionally chain skin weights so the exported asset deforms.
    bool skinned = false;
    if (alsoSkin) {
        // #1013: --rigid, or a vehicle template, binds each vertex to ONE bone.
        const bool useRigid = rigid || AutoRig::templateIsRigid(opts.tmpl);
        const auto sw = useRigid
            ? SkinWeights::computeAndApply(entity, SkinWeights::rigidOptions(),
                                           SkinWeights::Algorithm::InverseDistance)
            : SkinWeights::computeAndApply(entity, {});
        skinned = sw.applied;
        if (!sw.applied) {
            err() << "Error: rigged, but skinning failed — " << sw.error << Qt::endl;
            return 1;
        }
    }

    auto* node = entity->getParentSceneNode();
    const QString fmt = formatForExtension(outputPath);
    SentryReporter::addBreadcrumb(QStringLiteral("file.export"),
        QString("Exporting %1").arg(QFileInfo(outputPath).absoluteFilePath()));
    if (MeshImporterExporter::exporter(node, QFileInfo(outputPath).absoluteFilePath(), fmt) != 0) {
        err() << "Error: export failed." << Qt::endl;
        return 1;
    }

    if (jsonOutput) {
        QJsonObject j = AutoRig::reportToJson(report);
        j["skinned"] = skinned;
        cliWrite(QString::fromUtf8(
            QJsonDocument(j).toJson(QJsonDocument::Indented)) + "\n");
    } else {
        cliWrite(AutoRig::reportToText(report)
                 + (alsoSkin ? QString("  skinned: %1\n").arg(skinned ? "yes" : "no")
                             : QString())
                 + QString("Wrote: %1\n").arg(QFileInfo(outputPath).fileName()));
    }
    GamificationManager::noteOperation(
        QStringLiteral("auto_rig"),
        {{QStringLiteral("bones_created"), report.boneCount},
         {QStringLiteral("meshes_skinned"), skinned ? 1 : 0}},
        GamificationManager::Surface::Cli);
    return 0;
}

int CLIPipeline::cmdFaceRig(int argc, char* argv[])
{
    // Parse: facerig <file> [-o out] [--max-shapes N] [--max-residual PCT]
    //        [--json]
    QString inputPath, outputPath;
    bool jsonOutput = false;
    FaceRig::FaceRigOptions opts;

    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == "facerig" || arg == "--cli") continue;
        if (arg == "--json") { jsonOutput = true; continue; }
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputPath = QString::fromLocal8Bit(argv[++i]); continue;
        }
        if (arg == "--max-shapes" && i + 1 < argc) {
            opts.maxShapes = QString::fromLocal8Bit(argv[++i]).toInt(); continue;
        }
        if (arg == "--max-residual" && i + 1 < argc) {
            opts.maxFitResidualPct = QString::fromLocal8Bit(argv[++i]).toDouble();
            continue;
        }
        if (!arg.startsWith("-") && inputPath.isEmpty()) {
            inputPath = arg; continue;
        }
    }

    if (inputPath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh facerig <file> [-o out] [--max-shapes N] "
                 "[--max-residual PCT] [--json]" << Qt::endl;
        return 2;
    }
    if (outputPath.isEmpty()) {
        err() << "Error: -o <output> required." << Qt::endl;
        return 2;
    }

    QFileInfo fi(inputPath);
    if (!fi.exists()) {
        err() << "Error: file not found: " << inputPath << Qt::endl; return 1;
    }
    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.face_rig"),
        QString("facerig .%1 max_shapes=%2").arg(fi.suffix()).arg(opts.maxShapes));
    // Extension only — absolute paths leak usernames/directory structure
    // into telemetry.
    SentryReporter::addBreadcrumb(QStringLiteral("file.import"),
        QString("Importing .%1 for facerig").arg(fi.suffix()));

    MeshImporterExporter::importer({fi.absoluteFilePath()});
    QList<Ogre::Entity*> meshEntities;
    for (Ogre::Entity* e : Manager::getSingleton()->getEntities()) {
        if (e && e->getMovableType() == "Entity")
            meshEntities.push_back(e);
    }
    if (meshEntities.isEmpty()) {
        err() << "Error: failed to load " << inputPath << Qt::endl; return 1;
    }
    if (meshEntities.size() > 1) {
        err() << "Error: " << inputPath
              << " contains multiple mesh entities. `qtmesh facerig` supports "
                 "one entity per file." << Qt::endl;
        return 1;
    }
    Ogre::Entity* entity = meshEntities.first();

    FaceRig::AttachReport rep;
    if (qEnvironmentVariableIntValue("QTMESH_FACERIG_MARKER_SIM")) {
        // Diagnostic: exercise the GUI's MARKER path headlessly — seed the
        // markers, force-place them at their seeded/default positions, and rig
        // from those anchors (RBF warp + anchored fit), printing per-shape
        // delta stats. Mirrors FaceRigController::rigFromMarkers.
        const QString tpath = FaceRig::ArkitTemplate::ensureModelBlocking();
        FaceRig::ArkitTemplate tmpl;
        QString terr;
        if (tpath.isEmpty() || !tmpl.load(tpath, &terr)) {
            err() << "Error: template unavailable: " << terr << Qt::endl;
            return 1;
        }
        FaceRig::FaceRigGeometry geo = FaceRig::extractGeometry(entity);
        // per-submesh head-mask coverage (eye/teeth submeshes skinned to
        // non-body-region bones can be silently excluded from the mask).
        for (const auto& o : geo.owners) {
            int inMask = 0;
            for (int i = 0; i < o.count; ++i)
                if (int(geo.headMask.size()) > int(o.base) + i
                    && geo.headMask[size_t(o.base) + size_t(i)]) ++inMask;
            err() << "[sim] submesh handle=" << o.handle << " verts=" << o.count
                  << " inHeadMask=" << inMask << Qt::endl;
        }
        std::vector<float> headV; std::vector<int> headF;
        FaceRig::headSubmesh(geo, headV, headF);
        bool confident = false;
        auto markers = FaceRig::seedFaceMarkers(entity, headV, headF, tmpl, &confident);
        if (qEnvironmentVariableIntValue("QTMESH_FACERIG_MARKER_SIM") == 2) {
            // sim mode 2: ignore the detection seeds and place every marker at
            // its head-box-projected template position — approximates a user
            // placing markers carefully on a proportional face.
            float lo[3]={1e30f,1e30f,1e30f}, hi[3]={-1e30f,-1e30f,-1e30f};
            const int unv = int(headV.size()/3);
            for (int i = 0; i < unv; ++i)
                for (int a = 0; a < 3; ++a) {
                    lo[a]=std::min(lo[a],headV[size_t(i)*3+a]);
                    hi[a]=std::max(hi[a],headV[size_t(i)*3+a]);
                }
            const auto& tn = tmpl.neutral();
            float tlo[3]={1e30f,1e30f,1e30f}, thi[3]={-1e30f,-1e30f,-1e30f};
            for (int i = 0; i < tmpl.vertexCount(); ++i)
                for (int a = 0; a < 3; ++a) {
                    tlo[a]=std::min(tlo[a],tn[size_t(i)*3+a]);
                    thi[a]=std::max(thi[a],tn[size_t(i)*3+a]);
                }
            for (auto& m : markers) {
                if (m.tmplVertex < 0) continue;
                for (int a = 0; a < 3; ++a) {
                    const float tv = tn[size_t(m.tmplVertex)*3+a];
                    const float f = (thi[a]-tlo[a])>1e-6f ? (tv-tlo[a])/(thi[a]-tlo[a]) : 0.5f;
                    m.userPos[size_t(a)] = lo[a] + f*(hi[a]-lo[a]);
                }
            }
        }
        for (auto& m : markers) m.placed = true;   // simulate the user placing all
        const auto anchors = FaceRig::anchorsFromMarkers(markers, tmpl);
        err() << "[sim] markers=" << markers.size() << " anchors=" << anchors.size()
              << " seedConfident=" << confident << Qt::endl;
        // seed-accuracy probe: when the rig target IS the template geometry
        // (the ARKit reference), each marker's true position is its template
        // vertex — print the seeding error per marker.
        if (qEnvironmentVariableIntValue("QTMESH_FACERIG_MARKER_SIM") == 1) {
            for (const auto& m : markers) {
                if (!m.placed || m.tmplVertex < 0) continue;
                const auto& tv = tmpl.neutral();
                const float dx = tv[size_t(m.tmplVertex)*3]   - m.userPos[0];
                const float dy = tv[size_t(m.tmplVertex)*3+1] - m.userPos[1];
                const float dz = tv[size_t(m.tmplVertex)*3+2] - m.userPos[2];
                err() << "[sim] seederr '" << m.label << "' = "
                      << std::sqrt(dx*dx + dy*dy + dz*dz) << Qt::endl;
            }
        }
        // surface-distance probe: how far does each seeded marker float off
        // the head mesh? (box-mapped defaults used to hover off the face when
        // protrusions inflate the head box)
        for (const auto& m : markers) {
            if (!m.placed) continue;
            float best = 1e30f;
            for (size_t i = 0; i + 2 < headV.size(); i += 3) {
                const float dx = headV[i]   - m.userPos[0];
                const float dy = headV[i+1] - m.userPos[1];
                const float dz = headV[i+2] - m.userPos[2];
                best = std::min(best, dx*dx + dy*dy + dz*dz);
            }
            err() << "[sim] surfdist '" << m.label << "' = "
                  << std::sqrt(best) << Qt::endl;
        }
        // side probe: character faces -Z, up +Y => character-LEFT = -X.
        for (const auto& m : markers)
            if (m.tmplVertex >= 0)
                err() << "[sim] marker '" << m.label << "' tmplX="
                      << tmpl.neutral()[size_t(m.tmplVertex)*3]
                      << (tmpl.neutral()[size_t(m.tmplVertex)*3] < 0
                          ? "  (character-LEFT side)" : "  (character-RIGHT side)")
                      << Qt::endl;
        // warp diagnostics: how big is the warped template vs the user head?
        {
            std::vector<float> w = FaceRig::rbfWarpByAnchors(tmpl.neutral(), anchors);
            auto diagOf = [](const std::vector<float>& v){
                float lo[3]={1e30f,1e30f,1e30f}, hi[3]={-1e30f,-1e30f,-1e30f};
                for (size_t i=0;i+2<v.size();i+=3) for(int a=0;a<3;a++){lo[a]=std::min(lo[a],v[i+a]);hi[a]=std::max(hi[a],v[i+a]);}
                double s=0; for(int a=0;a<3;a++) s+=double(hi[a]-lo[a])*(hi[a]-lo[a]);
                return std::sqrt(s); };
            err() << "[sim] diag: tmpl=" << diagOf(tmpl.neutral())
                  << " warped=" << (w.empty()? -1.0 : diagOf(w))
                  << " head=" << diagOf(headV) << Qt::endl;
        }
        const FaceRig::FaceRigResult res = FaceRig::buildFaceRig(
            geo.userV, geo.userF, tmpl, opts, geo.headMask, anchors);
        if (!res.ok) {
            err() << "Error: marker-sim fit failed — "
                  << QString::fromStdString(res.error) << Qt::endl;
            return 1;
        }
        err() << "[sim] fit mean=" << res.fitMeanResidualPct
              << "% max=" << res.fitMaxResidualPct << "%" << Qt::endl;
        for (const auto& sh : res.shapes)
            if (sh.name == "jawOpen" || sh.name == "mouthSmileLeft"
                || sh.name == "eyeBlinkLeft" || sh.name == "browInnerUp")
                err() << "[sim] " << sh.name << ": nonZero=" << sh.nonZeroVerts
                      << " maxDisp=" << sh.maxDisp << Qt::endl;
        rep.userVertexCount = res.userVertexCount;
        rep.fitMeanResidualPct = res.fitMeanResidualPct;
        rep.fitMaxResidualPct = res.fitMaxResidualPct;
        FaceRig::attachShapes(entity, geo, res, rep);
        if (!rep.ok) {
            err() << "Error: marker-sim attach failed — " << rep.error << Qt::endl;
            return 1;
        }
    } else {
        rep = FaceRig::attachFaceRigWithBundledTemplate(entity, opts);
        if (!rep.ok) {
            err() << "Error: face-rig failed — " << rep.error << Qt::endl;
            return 1;
        }
    }

    auto* node = entity->getParentSceneNode();
    const QString fmt = formatForExtension(outputPath);
    SentryReporter::addBreadcrumb(QStringLiteral("file.export"),
        QString("Exporting %1").arg(QFileInfo(outputPath).absoluteFilePath()));
    if (MeshImporterExporter::exporter(node, QFileInfo(outputPath).absoluteFilePath(), fmt) != 0) {
        err() << "Error: export failed." << Qt::endl;
        return 1;
    }
    // Sidecar with the ordered ARKit names for formats that cannot carry them.
    // glTF/glb carry `mesh.extras.targetNames` natively since #921 (and FBX
    // names each blend-shape channel), so only the remaining formats need it;
    // the importer still honours sidecars written by older builds.
    {
        const QString ext = QFileInfo(outputPath).suffix().toLower();
        if (ext != QLatin1String("glb") && ext != QLatin1String("gltf"))
            FaceRig::writeArkitSidecar(QFileInfo(outputPath).absoluteFilePath(),
                                       rep.shapeNames);
    }

    if (jsonOutput) {
        QJsonObject j;
        j["shapes_attached"] = rep.shapesAttached;
        j["user_vertex_count"] = rep.userVertexCount;
        j["fit_mean_residual_pct"] = rep.fitMeanResidualPct;
        j["orientation_source"] = rep.orientationSource;
        j["orientation_angle_deg"] = rep.orientationAngleDeg;
        j["fit_max_residual_pct"] = rep.fitMaxResidualPct;
        j["output"] = QFileInfo(outputPath).fileName();
        cliWrite(QString::fromUtf8(
            QJsonDocument(j).toJson(QJsonDocument::Indented)) + "\n");
    } else {
        cliWrite(QString("Face-rig: attached %1 ARKit blendshape(s)\n"
                         "  user vertices: %2\n"
                         "  fit residual: mean %3%  max %4%\n"
                         "Wrote: %5\n")
                     .arg(rep.shapesAttached)
                     .arg(rep.userVertexCount)
                     .arg(rep.fitMeanResidualPct, 0, 'f', 3)
                     .arg(rep.fitMaxResidualPct, 0, 'f', 3)
                     .arg(QFileInfo(outputPath).fileName()));
    }
    GamificationManager::noteOperation(
        QStringLiteral("auto_rig"),
        {{QStringLiteral("blendshapes_attached"), rep.shapesAttached}},
        GamificationManager::Surface::Cli);
    return 0;
}

int CLIPipeline::generateSourceImageFromPrompt(const QString& prompt,
                                               const QString& modelOverride,
                                               const QString& outPng,
                                               const QString& refImagePath)
{
#ifndef ENABLE_STABLE_DIFFUSION
    Q_UNUSED(prompt); Q_UNUSED(modelOverride); Q_UNUSED(outPng);
    Q_UNUSED(refImagePath);
    err() << "Error: --prompt needs a stable-diffusion build "
             "(rebuild with -DENABLE_STABLE_DIFFUSION=ON)." << Qt::endl;
    return 1;
#else
    SDManager* sd = SDManager::instance();
    if (!sd) {
        err() << "Error: image generation unavailable." << Qt::endl;
        return 1;
    }
    sd->scanForModels();
    // Model resolution: explicit override → the FLUX.2-klein set (the
    // recommended prompt-to-3D model, downloadable in AI Model Settings) →
    // last-used / first available SD checkpoint.
    QString chosenModel = modelOverride;
    if (chosenModel.isEmpty()
        && SDWorker::detectFlux2Set(SDManager::flux2KleinDirectory()).valid())
        chosenModel = SDManager::flux2KleinModelName();
    // The remembered model may have been deleted since — verify before
    // trusting it, or valid entries found by scanForModels never get a turn.
    if (chosenModel.isEmpty() && !sd->lastModelName().isEmpty()
        && sd->modelFileExists(sd->lastModelName()))
        chosenModel = sd->lastModelName();
    if (chosenModel.isEmpty()) {
        const QStringList avail = sd->availableModels();
        if (!avail.isEmpty()) chosenModel = avail.first();
    }
    if (chosenModel.isEmpty() || !sd->modelFileExists(chosenModel)) {
        err() << "Error: no image model found. Download FLUX.2-klein-4B in AI "
                 "Model Settings, or place an SD checkpoint in "
              << sd->modelsDirectory() << " (or pass --image-model)." << Qt::endl;
        return 1;
    }

    // Edit mode (image + prompt) needs FLUX.2's reference conditioning —
    // check BEFORE the (multi-GB, minutes-long) model load, not after.
    if (!refImagePath.isEmpty()
        && !SDManager::isFluxKleinModelName(chosenModel)) {
        err() << "Error: editing an image with a prompt needs FLUX.2-klein-4B "
                 "or FLUX.3 Image Klein (download one in AI Model Settings)." << Qt::endl;
        return 1;
    }

    if (!sd->isModelLoaded() || sd->currentModelName() != chosenModel) {
        QEventLoop loadLoop;
        bool loadOk = false;
        QString loadErr;
        QObject::connect(sd, &SDManager::modelLoadCompleted, &loadLoop,
            [&](const QString&) { loadOk = true; loadLoop.quit(); });
        QObject::connect(sd, &SDManager::modelLoadError, &loadLoop,
            [&](const QString& e) { loadErr = e; loadLoop.quit(); });
        // A stalled new_sd_ctx() emits no terminal signal — don't hang the
        // CLI forever.
        QTimer::singleShot(10 * 60 * 1000, &loadLoop, [&]() {
            loadErr = QStringLiteral("timed out after 10 minutes");
            loadLoop.quit();
        });
        sd->loadModel(chosenModel);
        loadLoop.exec();
        if (!loadOk) {
            err() << "Error: failed to load image model '" << chosenModel
                  << "': " << loadErr << Qt::endl;
            return 1;
        }
    }
    // Fresh generation gets the subject steering the reconstruction wants;
    // an EDIT keeps the reference image's composition, so no suffix there.
    // Same wording as the GUI path (MeshGenController::generateSourceImage):
    // "full body"/"single subject" caption HUMAN figure photography, and on a
    // short prompt that beat the subject — "capybara" produced a person.
    const QString fullPrompt = refImagePath.isEmpty()
        ? prompt.trimmed()
              + QStringLiteral(", the entire subject fully visible, centered, "
                               "isolated on a plain light gray background")
        : prompt.trimmed();
    // Native training resolution: klein AND SDXL are 1024² models; SD 1.x is
    // 512² (bigger makes SD 1.5 duplicate the subject). Treating every
    // non-klein checkpoint as 512 ran SDXL at a quarter of its pixel count.
    const QString lowerModel = chosenModel.toLower();
    const bool is1024Model =
        SDManager::isFluxKleinModelName(chosenModel)
        || lowerModel.contains(QLatin1String("sdxl"))
        || lowerModel.contains(QLatin1String("sd_xl"));
    const int genSize = is1024Model ? 1024 : 512;
    QEventLoop genLoop;
    QString genPath, genErr;
    QObject::connect(sd, &SDManager::generationCompleted, &genLoop,
        [&](const QString& p) { genPath = p; genLoop.quit(); });
    QObject::connect(sd, &SDManager::generationError, &genLoop,
        [&](const QString& e) { genErr = e; genLoop.quit(); });
    QObject::connect(sd, &SDManager::generationStopped, &genLoop,
        [&]() { genErr = QStringLiteral("generation stopped"); genLoop.quit(); });
    QTimer::singleShot(30 * 60 * 1000, &genLoop, [&]() {
        genErr = QStringLiteral("timed out after 30 minutes");
        genLoop.quit();
    });
    sd->generateImage(fullPrompt, genSize, genSize,
                      QFileInfo(outPng).fileName(), refImagePath);
    genLoop.exec();
    if (genPath.isEmpty() || !QFileInfo::exists(genPath)) {
        err() << "Error: image generation failed: "
              << (genErr.isEmpty() ? QStringLiteral("no output produced") : genErr)
              << Qt::endl;
        return 1;
    }
    if (QFileInfo(genPath).absoluteFilePath()
        != QFileInfo(outPng).absoluteFilePath()) {
        QFile::remove(outPng);
        if (!QFile::copy(genPath, outPng)) {
            err() << "Error: cannot write " << outPng << Qt::endl;
            return 1;
        }
    }
    return 0;
#endif
}

int CLIPipeline::cmdGenerate3d(int argc, char* argv[])
{
    // Parse: generate3d <image> [-o out.glb] [--resolution N] [--no-color]
    //                    [--remove-bg] [--quality fp32|fp16|int8]
    QString inputPath, outputPath;
    int resolution = 256;
    bool vertexColor = true;
    bool noModel = false;
    bool removeBg = false;
    bool mattingBest = true;    // #1016 BiRefNet tier (default; --matting fast opts out)
    bool smooth = true;         // quality pass defaults ON
    bool refine = true;
    bool bake = true;
    bool inpaintSeams = false;   // #1017: opt-in UV-seam fill
    bool partUvIslands = true;   // --uv-layout parts|xatlas
    bool removeDegenerates = true; // drop zero-area/duplicate triangles
    bool upscaleTex = false;    // optional Real-ESRGAN 2x on the baked texture
    bool generatePbr = true;    // #404 normal+roughness synthesis on the baked diffuse
    int textureSize = 1024;
    int flowSteps = 25;         // TripoSG rectified-flow steps
    float guidance = 7.0f;      // TripoSG CFG scale (0 disables CFG)
    bool resolutionSet = false; // TripoSplat has its own grid/target defaults
    bool flowStepsSet = false;  // TripoSplat keeps its own 20 / 3.0 defaults
    bool guidanceSet = false;   //   unless these are passed explicitly
    int numGaussians = 262144;  // TripoSplat splat count
    QString splatOut;           // TripoSplat .ply side output ("" = default)
    bool writeSplats = true;
    bool splatOptionGiven = false;  // --gaussians / --splat-out / --no-splats
    unsigned seed = 42;         // TRELLIS.2 generation seed
    QString preset = QStringLiteral("balanced");  // TRELLIS.2 fast|balanced|high
    int targetTris = 0;         // game-ready simplification target (all backends)
    bool targetTrisSet = false; // explicit --target-tris (conflicts with --game-preset)
    bool targetTrisStrict = false; // the target is a hard ceiling (platform presets)
    int  textureMaxSize = 0;    // platform cap on the FINAL images (0 = none)
    bool textureSizeSet = false; // explicit --texture-size (overrides a preset's)
    QString gamePreset;         // --game-preset <id> (GameReadyPresets.h)
    bool listGamePresets = false;
    int textureSupersample = 1; // 2 = 2x2 subsamples per texel (speckle fix)
    int texVolumeRes = 0;       // 0 = sidecar auto | 512 | 1024
    bool keepSource = true;     // write the .qtm3d full-res source sidecar
    // Pixal3D camera knobs. 0 leaves trellis-cli on its own default (49.13,
    // the value Pixal3D was trained with) — guessing a FOV would silently
    // mis-place the projection camera that the whole backend depends on.
    float pixalFovDeg = 0.0f;
    bool  pixalNoNaf  = false;
    MeshGenPredictor::Quality quality = MeshGenPredictor::Quality::Fp32;
    MeshGenPredictor::Backend backend = MeshGenPredictor::Backend::TripoSR;
    QString rodinDownload;
    QString unsupportedRodinFlag;
    QStringList providerPairs;      // --provider-option key=value (cloud providers; schema in CloudProvider.h)
    QString listProviderOptions;    // --list-provider-options <provider>
    bool confirmRodinUpload = false;
    bool allowRodinCharges = false;
    bool backendSet = false;    // explicit --backend beats the auto default
    QString genPrompt;          // --prompt: generate the source image from text
    QString imageModel;         // --image-model: SD model override for --prompt
    // Shape guide (TRELLIS.2 / Pixal3D, src/ImageTo3D/ShapeGuide.h).
    QString guideSpec;          // --guide preset|mesh file|scene mesh
    float guideStrength = 0.33f;
    bool guideStrengthSet = false;
    QString editRegion;         // --edit-region SPEC (with --guide: the guide is the mesh being edited)
    float editMargin = 0.0f;    // --edit-margin F
    bool bakeOntoGuide = false;
    float guideReach = 0.08f;
    bool listGuides = false;
    QString exportGuide;        // --export-guide <preset> -o file.obj

    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == "generate3d" || arg == "--cli") continue;
        if (arg == "--rodin-download") {
            if (i + 1 >= argc || !rodinDownload.isEmpty()) {
                err() << "Error: --rodin-download requires one existing task UUID." << Qt::endl;
                return 2;
            }
            rodinDownload = QString::fromLocal8Bit(argv[++i]);
            if (rodinDownload.size() != 36 || QUuid(rodinDownload).isNull()) {
                err() << "Error: invalid Rodin task UUID." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg.startsWith("--") && arg != "--backend" && arg != "--output" && arg != "--no-color"
            && arg != "--no-bake-texture" && arg != "--target-tris" && arg != "--confirm-rodin-upload"
            && arg != "--allow-rodin-charges" && arg != "--prompt" && arg != "--game-preset"
            && arg != "--provider-option" && arg != "--list-provider-options")
            unsupportedRodinFlag = arg;
        if (arg == "--provider-option") {
            if (i + 1 >= argc) { err() << "Error: --provider-option requires key=value." << Qt::endl; return 2; }
            providerPairs << QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg == "--list-provider-options") {
            if (i + 1 >= argc) { err() << "Error: --list-provider-options requires a provider (" << CloudProviderRegistry::instance().ids().join('|') << ")." << Qt::endl; return 2; }
            listProviderOptions = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg == "--no-color") { vertexColor = false; continue; }
        if (arg == "--no-model") { noModel = true; continue; }
        if (arg == "--remove-bg" || arg == "--rembg") { removeBg = true; continue; }
        // #1016: matting tier. Default is BiRefNet Best; --matting fast opts
        // out to U²-Net 320². Explicit --matting best also implies --remove-bg
        // so the flag alone does what it says.
        if (arg == "--matting" && i + 1 < argc) {
            const QString v = QString(argv[++i]).toLower();
            if (v == "best") { mattingBest = true; removeBg = true; }
            else if (v == "fast") { mattingBest = false; }
            else {
                err() << "Error: --matting must be 'fast' or 'best'." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--no-smooth") { smooth = false; continue; }
        if (arg == "--no-refine") { refine = false; continue; }
        if (arg == "--no-bake-texture") { bake = false; continue; }
        if (arg == "--inpaint-seams") { inpaintSeams = true; continue; }   // #1017
        if (arg == "--uv-layout") {
            const QString v = i + 1 < argc ? QString::fromLocal8Bit(argv[++i]) : QString();
            if (!MeshGenPredictor::parseUvLayout(v, &partUvIslands)) {
                err() << "Error: --uv-layout must be 'parts' or 'xatlas'." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--keep-degenerates") { removeDegenerates = false; continue; }
        if (arg == "--upscale-texture") { upscaleTex = true; continue; }
        if (arg == "--no-pbr") { generatePbr = false; continue; }
        if (arg == "--no-splats") { writeSplats = false; splatOptionGiven = true; continue; }
        if (arg == "--splat-out") {
            // An option token is not a file name: `--splat-out --no-splats`
            // must not write splats to a file called "--no-splats".
            if (i + 1 >= argc || QString::fromLocal8Bit(argv[i + 1]).startsWith('-')
                || QString::fromLocal8Bit(argv[i + 1]).trimmed().isEmpty()) {
                err() << "Error: --splat-out requires a .ply path." << Qt::endl;
                return 2;
            }
            splatOut = QString::fromLocal8Bit(argv[++i]);
            splatOptionGiven = true;
            continue;
        }
        if (arg == "--gaussians") {
            if (i + 1 >= argc) { err() << "Error: --gaussians requires a number." << Qt::endl; return 2; }
            bool okNum = false;
            numGaussians = QString::fromLocal8Bit(argv[++i]).toInt(&okNum);
            splatOptionGiven = true;
            if (!okNum || numGaussians < 32768 || numGaussians > 262144) {
                err() << "Error: --gaussians must be in [32768..262144]." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--allow-rodin-charges") {
            allowRodinCharges = true;
            continue;
        }
        if (arg == "--confirm-rodin-upload") {
            confirmRodinUpload = true;
            continue;
        }
        if (arg == "--backend") {
            if (i + 1 >= argc) {
                err() << "Error: --backend requires trellis2, pixal3d, triposr, triposg, triposplat, meshy or rodin." << Qt::endl;
                return 2;
            }
            const QString b = QString::fromLocal8Bit(argv[++i]).toLower();
            if (b == "triposr")      backend = MeshGenPredictor::Backend::TripoSR;
            else if (b == "triposg") backend = MeshGenPredictor::Backend::TripoSG;
            else if (b == "trellis2" || b == "trellis.2" || b == "trellis")
                backend = MeshGenPredictor::Backend::Trellis2;
            else if (b == "pixal3d" || b == "pixal")
                backend = MeshGenPredictor::Backend::Pixal3D;
            else if (b == "triposplat" || b == "splat")
                backend = MeshGenPredictor::Backend::TripoSplat;
            else if (b == "rodin")
                backend = MeshGenPredictor::Backend::Rodin;
            else if (b == "meshy")
                backend = MeshGenPredictor::Backend::Meshy;
            else { err() << "Error: --backend must be trellis2, pixal3d, triposr, triposg, triposplat, meshy or rodin." << Qt::endl; return 2; }
            backendSet = true;
            continue;
        }
        if (arg == "--seed") {
            if (i + 1 >= argc) { err() << "Error: --seed requires a number." << Qt::endl; return 2; }
            bool ok = false;
            seed = QString::fromLocal8Bit(argv[++i]).toUInt(&ok);
            if (!ok) { err() << "Error: --seed must be a non-negative integer." << Qt::endl; return 2; }
            continue;
        }
        if (arg == "--preset") {
            if (i + 1 >= argc) { err() << "Error: --preset requires fast, balanced or high." << Qt::endl; return 2; }
            preset = QString::fromLocal8Bit(argv[++i]).toLower();
            if (preset != "fast" && preset != "balanced" && preset != "high") {
                err() << "Error: --preset must be fast, balanced or high." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--texture-supersample" || arg == "--supersample") {
            if (i + 1 >= argc) {
                err() << "Error: --texture-supersample requires 1 or 2." << Qt::endl; return 2; }
            bool ok = false;
            textureSupersample = QString::fromLocal8Bit(argv[++i]).toInt(&ok);
            if (!ok || (textureSupersample != 1 && textureSupersample != 2)) {
                err() << "Error: --texture-supersample must be 1 or 2." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--tex-res") {
            if (i + 1 >= argc) {
                err() << "Error: --tex-res requires 512 or 1024." << Qt::endl; return 2; }
            bool ok = false;
            texVolumeRes = QString::fromLocal8Bit(argv[++i]).toInt(&ok);
            if (!ok || (texVolumeRes != 512 && texVolumeRes != 1024)) {
                err() << "Error: --tex-res must be 512 or 1024." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--no-source") { keepSource = false; continue; }
        if (arg == "--list-guides") { listGuides = true; continue; }
        if (arg == "--bake-onto-guide") { bakeOntoGuide = true; continue; }
        if (arg == "--guide" || arg == "--export-guide") {
            if (i + 1 >= argc) {
                err() << "Error: " << arg << " requires a value (see --list-guides)." << Qt::endl;
                return 2;
            }
            (arg == "--guide" ? guideSpec : exportGuide) = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg == "--edit-region") {
            if (i + 1 >= argc) {
                err() << "Error: --edit-region requires a region (box or side[:fraction])." << Qt::endl;
                return 2;
            }
            editRegion = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg == "--edit-margin") {
            bool ok = false;
            const float v = i + 1 < argc ? QString::fromLocal8Bit(argv[++i]).toFloat(&ok) : 0.0f;
            if (!ok || v < 0.0f || v > 0.5f) {
                err() << "Error: --edit-margin must be a number in [0, 0.5]." << Qt::endl;
                return 2;
            }
            editMargin = v;
            continue;
        }
        if (arg == "--guide-strength" || arg == "--guide-reach") {
            bool ok = false;
            const float v = i + 1 < argc ? QString::fromLocal8Bit(argv[++i]).toFloat(&ok) : 0.0f;
            if (!ok || v < 0.0f || v > 1.0f) {
                err() << "Error: " << arg << " must be a number in [0, 1]." << Qt::endl;
                return 2;
            }
            if (arg == "--guide-strength") { guideStrength = v; guideStrengthSet = true; }
            else guideReach = v;
            continue;
        }
        if (arg == "--pixal-fov") {
            if (i + 1 >= argc) {
                err() << "Error: --pixal-fov requires degrees." << Qt::endl; return 2; }
            bool ok = false;
            pixalFovDeg = QString::fromLocal8Bit(argv[++i]).toFloat(&ok);
            if (!ok || pixalFovDeg <= 0.0f || pixalFovDeg >= 180.0f) {
                err() << "Error: --pixal-fov must be in (0, 180) degrees." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--no-naf") { pixalNoNaf = true; continue; }
        if (arg == "--target-tris") {
            if (i + 1 >= argc) { err() << "Error: --target-tris requires a number." << Qt::endl; return 2; }
            bool ok = false;
            targetTris = QString::fromLocal8Bit(argv[++i]).toInt(&ok);
            if (!ok || targetTris < 0 || targetTris > 10000000) {
                err() << "Error: --target-tris must be in [0, 10000000] (0 = original)." << Qt::endl;
                return 2;
            }
            targetTrisSet = true;
            continue;
        }
        // Named game-ready budget — the same table as the Inspector "Mesh"
        // picker and MCP `game_preset`. The Roblox presets turn the target
        // into a hard ceiling and clamp the bake size to the platform's
        // 1024 px texture limit (applied after the loop, once every flag
        // has been read).
        if (arg == "--list-game-presets") { listGamePresets = true; continue; }
        if (arg == "--game-preset") {
            if (i + 1 >= argc) {
                err() << "Error: --game-preset requires one of: "
                      << GameReady::ids().join(", ") << Qt::endl;
                return 2;
            }
            const QString requested = QString::fromLocal8Bit(argv[++i]);
            const GameReady::Preset* gp = GameReady::find(requested);
            if (!gp) {
                err() << "Error: unknown --game-preset '" << requested
                      << "'. Use one of: " << GameReady::ids().join(", ")
                      << " (see --list-game-presets)." << Qt::endl;
                return 2;
            }
            gamePreset = gp->id;
            continue;
        }
        if (arg == "--flow-steps") {
            if (i + 1 >= argc) {
                err() << "Error: --flow-steps requires a value (e.g. 10, 25, 50)." << Qt::endl;
                return 2;
            }
            bool okNum = false;
            flowSteps = QString::fromLocal8Bit(argv[++i]).toInt(&okNum);
            flowStepsSet = true;
            if (!okNum || flowSteps < 1 || flowSteps > 200) {
                err() << "Error: --flow-steps must be an integer in [1..200]." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--guidance") {
            if (i + 1 >= argc) {
                err() << "Error: --guidance requires a value (e.g. 7.0; 0 disables CFG)." << Qt::endl;
                return 2;
            }
            bool okNum = false;
            guidance = QString::fromLocal8Bit(argv[++i]).toFloat(&okNum);
            guidanceSet = true;
            if (!okNum || guidance < 0.0f || guidance > 30.0f) {
                err() << "Error: --guidance must be in [0..30]." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--texture-size") {
            if (i + 1 >= argc) {
                err() << "Error: --texture-size requires a value (e.g. 512, 1024, 2048)." << Qt::endl;
                return 2;
            }
            bool okNum = false;
            textureSize = QString::fromLocal8Bit(argv[++i]).toInt(&okNum);
            if (!okNum || textureSize < 64 || textureSize > 8192) {
                err() << "Error: --texture-size must be an integer in [64..8192]." << Qt::endl;
                return 2;
            }
            textureSizeSet = true;
            continue;
        }
        if (arg == "--quality") {
            if (i + 1 >= argc) {
                err() << "Error: --quality requires fp32 or int8." << Qt::endl;
                return 2;
            }
            const QString q = QString::fromLocal8Bit(argv[++i]).toLower();
            if (q == "fp32")      quality = MeshGenPredictor::Quality::Fp32;
            else if (q == "int8") quality = MeshGenPredictor::Quality::Int8;
            else { err() << "Error: --quality must be fp32 or int8." << Qt::endl; return 2; }
            continue;
        }
        if (arg == "-o" || arg == "--output") {
            if (i + 1 >= argc) {
                err() << "Error: " << arg << " requires a value." << Qt::endl;
                return 2;
            }
            outputPath = QString::fromLocal8Bit(argv[++i]); continue;
        }
        if (arg == "--resolution") {
            if (i + 1 >= argc) {
                err() << "Error: --resolution requires a value (e.g. 128, 256)." << Qt::endl;
                return 2;
            }
            bool okNum = false;
            resolution = QString::fromLocal8Bit(argv[++i]).toInt(&okNum);
            resolutionSet = true;
            if (!okNum || resolution < 16 || resolution > 1024) {
                err() << "Error: --resolution must be an integer in [16..1024]." << Qt::endl;
                return 2;
            }
            if (resolution > 512)
                err() << "Note: resolution " << resolution << " needs a large density grid ("
                      << "res^3 floats: ~"
                      << QString::number(double(qint64(resolution) * resolution * resolution * 4)
                                             / (1024.0 * 1024.0 * 1024.0), 'f', 1)
                      << " GB) and is slow; the encoder input is fixed at 512^2 so detail "
                         "gains taper off above 512." << Qt::endl;
            continue;
        }
        if (arg == "--prompt") {
            if (i + 1 >= argc) {
                err() << "Error: --prompt requires the text to generate from." << Qt::endl;
                return 2;
            }
            genPrompt = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg == "--image-model") {
            if (i + 1 >= argc) {
                err() << "Error: --image-model requires a model name." << Qt::endl;
                return 2;
            }
            imageModel = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (!arg.startsWith("-") && inputPath.isEmpty()) { inputPath = arg; continue; }
    }

    if (!rodinDownload.isEmpty()) {
        if (backend != MeshGenPredictor::Backend::Rodin || !inputPath.isEmpty() || !genPrompt.isEmpty()
            || confirmRodinUpload || allowRodinCharges || !unsupportedRodinFlag.isEmpty() || !gamePreset.isEmpty()
            || targetTrisSet || !vertexColor || !bake || !providerPairs.isEmpty() || !listProviderOptions.isEmpty()
            || !RodinPredictor::validateOutput(outputPath).isEmpty()) {
            err() << "Usage: qtmesh generate3d --backend rodin --rodin-download <task-uuid> -o model.glb" << Qt::endl;
            return 2;
        }
        const auto result = RodinPredictor::download(rodinDownload, RodinSettings::desktopKey());
        if (!result.ok) {
            err() << result.error << " Check the original task and credential. No new task was created." << Qt::endl;
            return 1;
        }
        QSaveFile file(outputPath);
        if (!file.open(QIODevice::WriteOnly) || file.write(result.glbData) != result.glbData.size()
            || !file.commit()) {
            err() << "Error: could not write recovered Rodin GLB: " << file.errorString() << Qt::endl;
            return 1;
        }
        cliWrite(QStringLiteral("Wrote: %1\n").arg(outputPath));
        return 0;
    }

    // Shape-guide standalone ops: list the presets / write one as an OBJ the
    // user can edit (in QtMeshEditor or any DCC) and pass back via --guide.
    if (!listProviderOptions.isEmpty()) {
        const CloudProvider* cp = CloudProviderRegistry::instance().find(listProviderOptions);
        if (!cp) { err() << "Error: unknown cloud provider '" << listProviderOptions << "' (" << CloudProviderRegistry::instance().ids().join('|') << ")." << Qt::endl; return 2; }
        QString text = cp->displayName() + QStringLiteral(" options (use --provider-option key=value):\n");
        for (const CloudOption& o : cp->options()) {
            QStringList vals;
            for (const auto& c : o.choices) vals << c.first;
            const QString kind = o.type == CloudOption::Type::Toggle ? QStringLiteral("true|false")
                               : o.type == CloudOption::Type::Integer ? QStringLiteral("%1..%2%3").arg(o.minValue).arg(o.maxValue).arg(o.zeroMeansAuto ? QStringLiteral(" (0 = auto)") : QString())
                               : vals.join('|');
            text += QStringLiteral("  %1  [%2]  default %3\n      %4\n").arg(o.id, kind, o.defaultValue.toString(), o.help);
        }
        cliWrite(text);
        return 0;
    }
    if (listGuides) {
        QString listing;
        for (const ShapeGuide::PresetInfo& p : ShapeGuide::presets())
            listing += p.id.leftJustified(12) + p.category.leftJustified(12)
                       + p.hint + QLatin1Char('\n');
        listing += ShapeGuide::kTripoSGGuideId.leftJustified(12)
                   + QStringLiteral("Generated").leftJustified(12)
                   + QStringLiteral("TripoSG geometry of the same image (grid %1, default "
                                    "strength %2); add --bake-onto-guide to keep it as the mesh\n")
                         .arg(ShapeGuide::kTripoSGGuideResolution)
                         .arg(ShapeGuide::kTripoSGGuideDefaultStrength);
        listing += QStringLiteral(
            "\nuse: --guide <id | triposg | mesh file | .obj> [--guide-strength 0.33] "
            "[--bake-onto-guide] [--guide-reach 0.08]\n"
            "     --export-guide <id> -o guide.obj   writes a preset to edit\n");
        cliWrite(listing);
        return 0;
    }
    if (!exportGuide.isEmpty()) {
        if (!ShapeGuide::isPreset(exportGuide) || outputPath.isEmpty()) {
            err() << "Error: --export-guide needs a preset id (see --list-guides) and -o <file.obj>."
                  << Qt::endl;
            return 2;
        }
        QString werr;
        if (!ShapeGuide::writeObj(outputPath, ShapeGuide::preset(exportGuide),
                                  exportGuide, &werr)) {
            err() << "Error: " << werr << Qt::endl;
            return 1;
        }
        cliWrite(QStringLiteral("Wrote shape guide '%1': %2\n").arg(exportGuide, outputPath));
        return 0;
    }
    if (!editRegion.isEmpty() && (guideSpec.isEmpty() || ShapeGuide::isTripoSGGuide(guideSpec) || bakeOntoGuide)) {
        err() << "Error: --edit-region edits the mesh given with --guide (a mesh file or scene mesh; not 'triposg',"
                 " not --bake-onto-guide)." << Qt::endl;
        return 2;
    }
    if (guideSpec.isEmpty() && (bakeOntoGuide || guideStrengthSet)) {
        err() << "Error: --bake-onto-guide / --guide-strength need --guide." << Qt::endl;
        return 2;
    }
    // Baking onto the guide outputs the guide mesh, so without an explicit
    // strength use the one from which the generation hugs it.
    const bool tripoSGGuide = ShapeGuide::isTripoSGGuide(guideSpec);
    if (tripoSGGuide && !guideStrengthSet)
        guideStrength = ShapeGuide::kTripoSGGuideDefaultStrength;
    else if (bakeOntoGuide && !guideStrengthSet)
        guideStrength = ShapeGuide::kBakeOnGuideMinStrength;
    // Reject a guide that cannot be used BEFORE a prompt image is generated or
    // a backend is prepared (minutes of work). Presets, .obj files and missing
    // paths resolve without a scene; other mesh files are imported later.
    ShapeGuide::Mesh earlyGuide;
    bool guideResolvedEarly = false;
    if (!guideSpec.isEmpty()) {
        const MeshGenPredictor::Backend effective =
            backendSet ? backend : MeshGenPredictor::defaultBackend();
        if (!MeshGenPredictor::isTrellisRuntime(effective)) {
            err() << "Error: --guide needs the trellis2 or pixal3d backend." << Qt::endl;
            return 2;
        }
        const QFileInfo gfi(guideSpec);
        if (tripoSGGuide) {
            // Generated from the input image later (MeshGenPredictor).
            if (!TripoSGPredictor::isAvailable()) {
                err() << "Error: --guide triposg needs an ONNX-enabled build "
                         "(rebuild with -DENABLE_ONNX)." << Qt::endl;
                return 2;
            }
            guideResolvedEarly = true;
        } else if (!gfi.exists() || gfi.suffix().compare(QLatin1String("obj"), Qt::CaseInsensitive) == 0) {
            QString gerr;
            if (!ShapeGuideScene::resolve(guideSpec, earlyGuide, &gerr)) {
                err() << "Error: " << gerr << Qt::endl;
                return 2;
            }
            guideResolvedEarly = true;
        }
    }

    // --list-game-presets is a standalone op (no image needed): one line per
    // preset — id, budget, and the platform limits it enforces.
    if (listGamePresets) {
        QString listing;
        for (const GameReady::Preset& p : GameReady::presets()) {
            QString line = p.id.leftJustified(18);
            line += p.targetTriangles > 0
                ? QStringLiteral("%1%2 tris")
                      .arg(p.strictTriangles ? QStringLiteral("<= ") : QStringLiteral("~"))
                      .arg(p.targetTriangles)
                : QStringLiteral("original density");
            if (p.maxTextureSize > 0)
                line += QStringLiteral(", textures <= %1 px").arg(p.maxTextureSize);
            if (p.id == GameReady::defaultId())
                line += QStringLiteral(" (GUI default)");
            if (!p.note.isEmpty())
                line += QStringLiteral("  - ") + p.note;
            listing += line + QLatin1Char('\n');
        }
        listing += QStringLiteral(
            "\ncustom values (any number in range; alone, or with --game-preset to override its number):\n"
            "  --target-tris N       0 = original density, else 1..10000000 "
            "(border locking sets a floor around ~500; TRELLIS.2 raw decodes are "
            "~150k at res 512 / ~300k cascade / up to several million uncapped)\n"
            "  --texture-size N      64..8192 px for the baked maps (xatlas treats it as a hint)\n"
            "  --tex-res 512|1024    TRELLIS.2 texture VOLUME resolution (separate from the bake size)\n"
            "  a roblox-* preset with a custom value past its platform limit is honoured and warned about\n");
        cliWrite(listing);
        return 0;
    }
    if (!gamePreset.isEmpty()) {
        // A preset is a BASE: explicit --target-tris / --texture-size override
        // its numbers with any value in the supported range (headless
        // pipelines know their numbers; the GUI keeps the preset-only
        // picker). Roblox presets keep the strict ceiling; a custom value
        // past a platform limit is honoured and warned about, not clamped.
        const GameReady::Preset* gp = GameReady::find(gamePreset);
        targetTrisStrict = gp->strictTriangles;
        if (targetTrisSet) {
            if (gp->strictTriangles && targetTris > gp->targetTriangles)
                err() << "Warning: --target-tris " << targetTris << " exceeds the '"
                      << gp->id << "' preset's " << gp->targetTriangles
                      << "-triangle platform limit — honoured as requested (still "
                         "enforced as a ceiling at " << targetTris << ")." << Qt::endl;
        } else {
            targetTris = gp->targetTriangles;
        }
        if (textureSizeSet) {
            textureMaxSize = textureSize;   // the cap follows the user's number
            if (gp->maxTextureSize > 0 && textureSize > gp->maxTextureSize)
                err() << "Warning: --texture-size " << textureSize << " exceeds the '"
                      << gp->id << "' preset's " << gp->maxTextureSize
                      << " px platform limit — honoured as requested." << Qt::endl;
        } else {
            textureMaxSize = gp->maxTextureSize;
            if (gp->maxTextureSize > 0 && textureSize > gp->maxTextureSize)
                textureSize = gp->maxTextureSize;
        }
    }

    if (inputPath.isEmpty() && genPrompt.trimmed().isEmpty()) {
        err() << "Error: No input image (or --prompt) specified." << Qt::endl;
        err() << "Usage: qtmesh generate3d <image> [-o out.glb] [--resolution 256] "
                 "[--no-color] [--remove-bg] [--matting best|fast] [--quality fp32|int8] "
                 "[--no-smooth] [--no-refine] [--no-bake-texture] [--texture-size 1024] [--uv-layout parts|xatlas] "
                 "[--upscale-texture] [--no-pbr] [--keep-degenerates] "
                 "[--backend trellis2|pixal3d|triposr|triposg|triposplat|meshy|rodin] [--flow-steps 25] [--guidance 7.0] "
                 "[--gaussians 262144] [--splat-out file.ply] [--no-splats] "
                 "[--seed 42] [--preset fast|balanced|high] [--game-preset ID] [--target-tris 0|1..10000000]"
                 " [--texture-supersample 1|2] [--tex-res 512|1024] [--no-source]"
                 " [--pixal-fov DEG] [--no-naf]"
                 " [--guide ID|triposg|mesh] [--guide-strength 0.33] [--bake-onto-guide] [--guide-reach 0.08]"
                 " [--edit-region top:0.25|minx,miny,minz,maxx,maxy,maxz [--edit-margin 0..0.5]]"
              << Qt::endl;
        err() << "       qtmesh generate3d --prompt \"a goblin warrior\" -o out.glb "
                 "[--image-model FLUX.2-klein-4B] [...same options]" << Qt::endl;
        err() << "       qtmesh generate3d --backend rodin --rodin-download <task-uuid> -o model.glb" << Qt::endl;
        err() << "       qtmesh generate3d --list-game-presets" << Qt::endl;
        err() << "       qtmesh generate3d --list-guides | --export-guide house -o house.obj" << Qt::endl;
        err() << "  Default backend: trellis2 when its runtime is installed "
                 "(ai/trellis2/install.py), else triposr. --seed/--preset "
                 "apply to trellis2; --target-tris (game-ready simplify + "
                 "detail-normal bake) applies to the local backends, as does "
                 "--game-preset (" << GameReady::ids().join("|") << "; the "
                 "roblox-* presets enforce Roblox's 4k / 20k triangle and "
                 "1024 px texture upload limits). Custom values: --target-tris "
                 "(0 = original, else any 1..10000000) and --texture-size "
                 "(any 64..8192) work alone or override a preset's numbers; "
                 "see --list-game-presets. --prompt "
                 "generates the source image first (FLUX.2-klein-4B via "
                 "stable-diffusion.cpp — download it in AI Model Settings, or "
                 "any SD checkpoint via --image-model)." << Qt::endl;
        err() << "  --backend rodin --confirm-rodin-upload uploads one image to Hyper3D for a limited "
                 "public trial without a key. RODIN_API_KEY or a saved key takes priority and "
                 "requires --allow-rodin-charges (may spend credits). GLB only, --target-tris 500..1000000." << Qt::endl;
        err() << "  --backend meshy uses MESHY_API_KEY (or a key in AI Model Settings), uploads the image, "
                 "and uses Meshy credits. --no-color or --no-bake-texture requests mesh only; "
                 "--target-tris 100..300000 opts into Meshy remeshing." << Qt::endl;
        return 2;
    }
    const bool useRodin = backendSet && backend == MeshGenPredictor::Backend::Rodin;
    if (useRodin) {
        const bool personalKey = RodinSettings::personal();
        err() << RodinPredictor::modeNotice(personalKey) << Qt::endl;
        if (!confirmRodinUpload) {
            err() << "Error: --confirm-rodin-upload is required to upload this image to Hyper3D." << Qt::endl;
            return 2;
        }
        if (allowRodinCharges != personalKey) {
            err() << (allowRodinCharges
                ? "Error: no personal key. Omit --allow-rodin-charges to confirm the public trial."
                : "Error: add --allow-rodin-charges only if you approve using personal credits for this image.")
                  << Qt::endl;
            return 2;
        }
        if (!unsupportedRodinFlag.isEmpty()) {
            err() << "Error: unsupported Rodin option " << unsupportedRodinFlag << Qt::endl;
            return 2;
        }
        if (!genPrompt.trimmed().isEmpty() || !gamePreset.isEmpty()) {
            err() << "Error: rodin requires an input image and GLB output, without --prompt or --game-preset." << Qt::endl;
            return 2;
        }
    }
    // Validate cloud settings BEFORE any prompt-image generation or model preparation (no wasted work on a bad value).
    QVariantMap providerOptionsResolved;
    if (backend == MeshGenPredictor::Backend::Meshy || backend == MeshGenPredictor::Backend::Rodin) {
        const CloudProvider* cp = CloudProviderRegistry::instance().forBackend(backend);
        QString optError;
        QVariantMap raw;
        for (const QString& pair : providerPairs) {
            const int eq = pair.indexOf('=');
            if (eq <= 0) { err() << "Error: --provider-option '" << pair << "' must be key=value." << Qt::endl; return 2; }
            raw.insert(pair.left(eq).trimmed(), pair.mid(eq + 1));
        }
        providerOptionsResolved = cp ? cp->resolve(raw, &optError) : QVariantMap();
        if (!optError.isEmpty()) { err() << "Error: " << optError << Qt::endl; return 2; }
    } else if (!providerPairs.isEmpty()) {
        err() << "Error: --provider-option applies only to cloud backends (meshy, rodin)." << Qt::endl;
        return 2;
    }
    // Prompt mode: generate the source image first, then run the normal
    // pipeline on it. With BOTH an input image and --prompt, the image is
    // EDITED by the prompt (FLUX.2 reference conditioning) and the edit
    // becomes the pipeline input. Needs -o in prompt-only mode (no input
    // filename to derive the output from).
    if (!genPrompt.trimmed().isEmpty()) {
        if (outputPath.isEmpty() && inputPath.isEmpty()) {
            err() << "Error: --prompt needs -o <out.glb> (no input filename to "
                     "derive the output from)." << Qt::endl;
            return 2;
        }
        QString refImage;
        if (!inputPath.isEmpty()) {
            const QFileInfo inFi(inputPath);
            if (!inFi.exists()) {
                err() << "Error: image not found: " << inputPath << Qt::endl;
                return 1;
            }
            refImage = inFi.absoluteFilePath();
            if (outputPath.isEmpty())
                outputPath = inFi.absolutePath() + "/"
                             + inFi.completeBaseName() + "_edited.glb";
        }
        const QFileInfo outFi(outputPath);
        const QString srcPng = QDir(outFi.absolutePath())
            .filePath(outFi.completeBaseName() + QStringLiteral("_source_prompt.png"));
        const int rc = generateSourceImageFromPrompt(genPrompt, imageModel,
                                                     srcPng, refImage);
        if (rc != 0) return rc;
        inputPath = srcPng;
        cliWrite(QString("%1 source image: %2\n")
                     .arg(refImage.isEmpty() ? QStringLiteral("Generated")
                                             : QStringLiteral("Edited"))
                     .arg(srcPng));
    }

    QFileInfo fi(inputPath);
    if (!fi.exists()) {
        err() << "Error: image not found: " << inputPath << Qt::endl; return 1;
    }
    // Default output: <image>.glb next to the input.
    if (outputPath.isEmpty())
        outputPath = fi.absolutePath() + "/" + fi.completeBaseName() + ".glb";

    if (useRodin) {
        const QString error = RodinPredictor::validateOutput(outputPath);
        if (!error.isEmpty()) {
            err() << "Error: " << error << Qt::endl;
            return 2;
        }
    }

    // Resolve the default backend when none was requested: TRELLIS.2 when its
    // sidecar runtime is installed on this machine, else TripoSR.
    if (!backendSet) {
        backend = MeshGenPredictor::defaultBackend();
        if (backend == MeshGenPredictor::Backend::Trellis2)
            err() << "Using backend: trellis2 (runtime detected; pass "
                     "--backend triposr|triposg to override)." << Qt::endl;
    }
    // Pixal3D rides the SAME trellis-cli runtime as TRELLIS.2 — same sidecar,
    // same game-ready pass, same native PBR bake; only the flow weights differ.
    // Everything gated on this flag applies to both.
    const bool useTrellis2 =
        MeshGenPredictor::isTrellisRuntime(backend);
    const bool useMeshy = backend == MeshGenPredictor::Backend::Meshy;
    const bool remote = useMeshy || useRodin;
    if (useMeshy && !gamePreset.isEmpty()) {
        err() << "Error: --game-preset applies only to local backends; use --target-tris with meshy." << Qt::endl;
        return 2;
    }

    // Report invalid options before probing local runtime availability.
    const bool useSG = (backend == MeshGenPredictor::Backend::TripoSG);
    const bool useSplat = (backend == MeshGenPredictor::Backend::TripoSplat);
    if (!useSplat && splatOptionGiven) {
        err() << "Error: --gaussians / --splat-out / --no-splats apply to "
                 "--backend triposplat only." << Qt::endl;
        return 2;
    }
    if (useSplat && flowStepsSet && flowSteps > 100) {
        err() << "Error: --flow-steps must be in [1..100] for triposplat." << Qt::endl;
        return 2;
    }
    if (useSplat && writeSplats) {
        // The .ply must not overwrite the mesh export or the input image.
        const QString splatPath = !splatOut.isEmpty()
            ? QFileInfo(splatOut).absoluteFilePath()
            : QFileInfo(outputPath).absolutePath() + "/"
                  + QFileInfo(outputPath).completeBaseName() + "_splats.ply";
        if (splatPath == QFileInfo(outputPath).absoluteFilePath()
            || splatPath == fi.absoluteFilePath()) {
            err() << "Error: the splat .ply path " << splatPath
                  << " collides with the mesh output or the input image." << Qt::endl;
            return 2;
        }
    }

#ifndef ENABLE_ONNX
    // Cloud backends and the TRELLIS.2 sidecar run independently of ONNX.
    if (!useTrellis2 && !remote) {
        Q_UNUSED(resolution); Q_UNUSED(vertexColor); Q_UNUSED(noModel);
        err() << "Error: this build was compiled without AI image-to-3D generation "
                 "(rebuild with -DENABLE_ONNX=ON, or install the TRELLIS.2 runtime "
                 "and use --backend trellis2)." << Qt::endl;
        return 1;
    }
#endif
    if (noModel) {
        err() << "Error: --no-model given but TripoSR has no non-model fallback "
                 "(unlike segmentation/in-betweening). Remove --no-model." << Qt::endl;
        return 2;
    }
    QImage image(fi.absoluteFilePath());
    if (image.isNull()) {
        err() << "Error: failed to read image: " << inputPath << Qt::endl; return 1;
    }

    const QString backendName = MeshGenPredictor::backendName(backend);
    SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.image_to_3d"),
        QString("generate3d .%1 res=%2 color=%3 backend=%4")
            .arg(fi.suffix()).arg(resolution).arg(vertexColor)
            .arg(backendName));

    // Download the chosen backend's models on first use (blocks; clear
    // message when not hosted).
    if (useTrellis2) {
        if (!Trellis2Predictor::runtimeAvailable()) {
            err() << "Error: " << Trellis2Predictor::runtimeDescription() << Qt::endl;
            return 1;
        }
    } else if (useSplat) {
        QString dlErr;
        if (!TripoSplatPredictor::ensureModelsBlocking(&dlErr)) {
            err() << "Error: TripoSplat models unavailable: " << dlErr << Qt::endl;
            err() << "  (looked for models in: " << TripoSplatPredictor::modelDir()
                  << ")" << Qt::endl;
            return 1;
        }
    } else if (useSG) {
        if (quality == MeshGenPredictor::Quality::Int8)
            err() << "Note: --quality int8 is not available for the triposg "
                     "backend (the quantized DiT degrades geometry); using fp32."
                  << Qt::endl;
        const QString enc = TripoSGPredictor::ensureModelBlocking(false);
        if (enc.isEmpty()) {
            err() << "  (looked for models in: "
                  << QFileInfo(TripoSGPredictor::imageEncoderPath()).absolutePath()
                  << ")" << Qt::endl;
            err() << "Error: TripoSG models unavailable. They download on first use "
                     "from the QtMeshEditor models repo; if not hosted yet, export "
                     "them with scripts/export-triposg-onnx.py and point "
                     "QTMESH_TRIPOSG_MODEL_BASE_URL (or ai/triposgModelBaseUrl) at "
                     "them, or drop the files in the ai_models/triposg/ cache."
                  << Qt::endl;
            return 1;
        }
        // TripoSG's colour bake queries TripoSR's image-conditioned colour
        // field — ensure those models too (best-effort: absent models fall
        // back to the untextured clay result with a warning).
        if (bake)
            MeshGenPredictor::ensureModelBlocking(quality);
    } else if (!remote) {
        const QString enc = MeshGenPredictor::ensureModelBlocking(quality);
        if (enc.isEmpty() || !MeshGenPredictor::modelsPresent(quality)) {
            err() << "  (looked for models in: "
                  << QFileInfo(MeshGenPredictor::encoderModelPath(quality)).absolutePath()
                  << ")" << Qt::endl;
            err() << "Error: TripoSR model unavailable. It downloads on first use from "
                     "the QtMeshEditor models repo; if it is not hosted yet, export it "
                     "with scripts/export-triposr-onnx.py and point "
                     "QTMESH_TRIPOSR_MODEL_BASE_URL (or ai/triposrModelBaseUrl) at it, "
                     "or drop the files in the ai_models/triposr/ cache." << Qt::endl;
            return 1;
        }
    }

    if (!remote && !initOgreHeadless()) return 1;

    MeshGenPredictor::Options opts;
    opts.sdfResolution   = resolution;
    opts.vertexColor     = vertexColor;
    opts.removeBackground = removeBg;
    opts.mattingQuality = mattingBest
        ? BackgroundRemover::Quality::Best
        : BackgroundRemover::Quality::Fast;
    opts.quality         = quality;
    opts.smoothMesh      = smooth;
    opts.refineSurface   = refine;
    opts.bakeTexture     = bake;
    opts.inpaintSeams    = inpaintSeams;
    opts.partUvIslands   = partUvIslands;
    opts.removeDegenerates = removeDegenerates;
    opts.textureSize     = textureSize;
    opts.backend         = backend;
    opts.providerOptions = providerOptionsResolved;
    if (useRodin) {
        const auto rodinKey = RodinSettings::desktopKey();
        if (rodinKey.isEmpty() || RodinPredictor::isTrial(rodinKey) == allowRodinCharges) {
            err() << "Error: Rodin credentials unavailable or changed. Check AI Model Settings and confirm again." << Qt::endl;
            return 1;
        }
        opts.rodinApiKey = rodinKey;
        opts.rodinTaskCreated = [](const QString& id) {
            cliWrite(QStringLiteral("Rodin task: %1\n").arg(id));
        };
    }
    if (useMeshy) {
        opts.meshyTaskCreated = [](const QString& id) {
            cliWrite(QStringLiteral("Meshy task: %1\n").arg(id));
        };
    }
    opts.flowSteps       = flowSteps;
    opts.guidanceScale   = guidance;
    opts.seed            = seed;
    opts.trellis2Preset  = preset;
    opts.targetTriangles = targetTris;
    opts.targetTrianglesStrict = targetTrisStrict;
    opts.maxTextureSize  = textureMaxSize;
    opts.bakeNormalMap   = generatePbr && bake;
    opts.textureSupersample = textureSupersample;
    opts.texVolumeRes       = texVolumeRes;
    opts.pixal3dFovDeg      = pixalFovDeg;
    opts.pixal3dNoNaf       = pixalNoNaf;
    if (useSplat) {
        // TripoSplat defaults (see TripoSplatPredictor::kDefault*): a 1024^3
        // splat->mesh grid simplified to a game-ready budget with a detail
        // normal map. Any explicit --resolution / --target-tris /
        // --texture-size / --game-preset wins.
        if (!resolutionSet)
            opts.sdfResolution = TripoSplatPredictor::kDefaultMeshResolution;
        if (!targetTrisSet && gamePreset.isEmpty())
            opts.targetTriangles = TripoSplatPredictor::kDefaultTargetTriangles;
        if (!textureSizeSet && gamePreset.isEmpty())
            opts.textureSize = TripoSplatPredictor::kDefaultTextureSize;
        if (flowStepsSet) opts.splatFlowSteps = flowSteps;
        if (guidanceSet)  opts.splatGuidance  = guidance;
        opts.numGaussians = numGaussians;
        if (writeSplats)
            opts.splatPlyPath = !splatOut.isEmpty()
                ? QFileInfo(splatOut).absoluteFilePath()
                : QFileInfo(outputPath).absolutePath() + "/"
                      + QFileInfo(outputPath).completeBaseName() + "_splats.ply";
    }
    if (!guideSpec.isEmpty()) {
        if (!useTrellis2) {
            err() << "Error: --guide needs the trellis2 or pixal3d backend." << Qt::endl;
            return 2;
        }
        ShapeGuide::Mesh guide = std::move(earlyGuide);
        QString gerr;
        if (tripoSGGuide) {
            opts.guideFromTripoSG = true;
            if (TripoSGPredictor::ensureModelBlocking(false).isEmpty()) {
                err() << "Error: --guide triposg: TripoSG models unavailable (looked in "
                      << QFileInfo(TripoSGPredictor::imageEncoderPath()).absolutePath()
                      << ")." << Qt::endl;
                return 1;
            }
        } else if (!guideResolvedEarly && !ShapeGuideScene::resolve(guideSpec, guide, &gerr)) {
            err() << "Error: " << gerr << Qt::endl;
            return 2;
        }
        opts.guidePositions = std::move(guide.positions);
        opts.guideIndices = std::move(guide.indices);
        opts.guideStrength = guideStrength;
        opts.bakeOntoGuide = bakeOntoGuide;
        opts.guideRayReach = guideReach;
        if (!editRegion.isEmpty()) {
            std::vector<float> regionBox;
            const QString rerr = MeshVariants::parseRegion(editRegion, opts.guidePositions, regionBox);
            if (!rerr.isEmpty()) {
                err() << "Error: --edit-region: " << rerr << Qt::endl;
                return 2;
            }
            opts.editRegion = editRegion;
            opts.editMargin = editMargin;
        }
        if (guideStrength > 0.0f || !editRegion.isEmpty()) {
            opts.guideEncoderPath = ShapeGuide::ensureEncoderBlocking(&gerr);
            if (opts.guideEncoderPath.isEmpty())
                err() << "Warning: shape-guide encoder unavailable (" << gerr
                      << ") — the guide will not steer the generation." << Qt::endl;
        }
        SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.shape_guide"),
            QStringLiteral("cli strength=%1 bake=%2 tris=%3 triposg=%4")
                .arg(guideStrength).arg(bakeOntoGuide).arg(opts.guideIndices.size() / 3)
                .arg(tripoSGGuide));
    }
    if (useTrellis2) {
        opts.removeBackground = true;   // trellis2 needs an alpha matte; the
                                        // predictor skips it when the input
                                        // already carries one
        // Phase 9: keep the raw full-res generation next to the export so
        // textures/LODs can be re-baked without re-running inference. It is
        // the WHOLE generation (verts + faces + sparse PBR volume) and can
        // dwarf the .glb, so a bulk run that never re-bakes should pass
        // --no-source rather than filling the disk. Nothing reads it
        // automatically — only an explicit QTMESH_TRELLIS2_IMPORT=<file>.
        if (keepSource) {
            opts.trellis2SourceKeepDir = QFileInfo(outputPath).absolutePath();
            opts.trellis2SourceKeepBaseName = QFileInfo(outputPath).completeBaseName();
        }
    }
    MeshGenPredictor::ProgressFn progress;
    if (qEnvironmentVariableIsSet("QTMESH_CANVAS_PROGRESS")) {
        const QString cancelFile = qEnvironmentVariable("QTMESH_CANVAS_CANCEL_FILE");
        progress = [cancelFile, useRodin](MeshGenPredictor::Stage stage, int done, int total) {
            // Some samplers poll this callback per texel. Limit filesystem probes per worker.
            thread_local QElapsedTimer poll;
            if (!cancelFile.isEmpty() && (!poll.isValid() || poll.elapsed() >= 100)) {
                poll.start();
                if (QFileInfo::exists(cancelFile)) return false;
            }
            if (total > 0) {
                const char *label = "";
                switch (stage) {
                case MeshGenPredictor::Stage::Encode: label = "Encode"; break;
                case MeshGenPredictor::Stage::Denoise: label = "Denoise"; break;
                case MeshGenPredictor::Stage::Decode: label = "Decode"; break;
                case MeshGenPredictor::Stage::Refine: label = "Refine"; break;
                case MeshGenPredictor::Stage::Bake: label = "Bake"; break;
                case MeshGenPredictor::Stage::Color: label = "Color"; break;
                case MeshGenPredictor::Stage::Remote: label = useRodin ? "Rodin" : "Meshy"; break;
                }
                cliWrite(QStringLiteral("canvas-progress %1 %2 %3\n").arg(QString::fromLatin1(label)).arg(done).arg(total));
            }
            return true;
        };
    }
    MeshGenPredictor::Result res = MeshGenPredictor::predict(
        image, MeshGenPredictor::encoderModelPath(quality),
        MeshGenPredictor::decoderModelPath(), opts, progress);
    if (!res.ok) {
        err() << "Error: image-to-3D failed: " << res.error << Qt::endl;
        return 1;
    }
    if (remote) {
        const QFileInfo output(outputPath);
        if (output.suffix().compare(QStringLiteral("glb"), Qt::CaseInsensitive) == 0) {
            QSaveFile file(output.absoluteFilePath());
            if (!file.open(QIODevice::WriteOnly) || file.write(res.glbData) != res.glbData.size()
                || !file.commit()) {
                err() << "Error: could not write " << (useRodin ? "Rodin" : "Meshy") << " GLB: " << file.errorString() << Qt::endl;
                return 1;
            }
        } else {
            QTemporaryDir temp;
            if (!temp.isValid()) {
                err() << "Error: could not create a temporary directory for the Meshy GLB." << Qt::endl;
                return 1;
            }
            QFile file(temp.filePath(QStringLiteral("meshy.glb")));
            if (!file.open(QIODevice::WriteOnly) || file.write(res.glbData) != res.glbData.size()
                || !file.flush()) {
                err() << "Error: could not stage Meshy GLB: " << file.errorString() << Qt::endl;
                return 1;
            }
            file.close();
            if (!initOgreHeadless()) return 1;
            MeshImporterExporter::importer({file.fileName()});
            const auto& entities = Manager::getSingleton()->getEntities();
            if (entities.size() != 1
                || MeshImporterExporter::exporter(entities.first()->getParentSceneNode(),
                       output.absoluteFilePath(), formatForExtension(outputPath)) != 0) {
                err() << "Error: could not convert Meshy GLB; try a .glb output." << Qt::endl;
                return 1;
            }
        }
        cliWrite(QStringLiteral("Wrote: %1\n").arg(outputPath));
        return 0;
    }
    if (!res.warning.isEmpty())
        err() << "Warning: " << res.warning << Qt::endl;
    if (!res.guideNote.isEmpty())
        err() << "Shape guide: " << res.guideNote << Qt::endl;

    // Optional Real-ESRGAN 2x on the baked diffuse (reuses the #405 upscaler +
    // its on-demand model download) — sharpens the decoder's soft colours.
    if (upscaleTex && (res.uvs.empty() || res.texture.isNull())) {
        // No silent no-op: the user asked for an upscale but nothing was baked
        // (--no-bake-texture, --no-color, or the bake fell back).
        err() << "Warning: --upscale-texture ignored — no baked texture to "
                 "upscale (was the bake disabled or did it fall back?)." << Qt::endl;
    }
    // A platform preset caps the FINAL image (Roblox: 1024 px); a 2x that
    // would cross it is skipped rather than upscaled and thrown away.
    if (upscaleTex && textureMaxSize > 0 && !res.texture.isNull()
        && (res.texture.width() * 2 > textureMaxSize
            || res.texture.height() * 2 > textureMaxSize)) {
        err() << "Note: --upscale-texture skipped — the '" << gamePreset
              << "' preset caps textures at " << textureMaxSize << " px." << Qt::endl;
        upscaleTex = false;
    }
    if (upscaleTex && !res.uvs.empty() && !res.texture.isNull()) {
#ifdef ENABLE_ONNX
        const QString upModel = AIAssistManager::instance()->ensureUpscaleModel(2);
        if (upModel.isEmpty()) {
            err() << "Warning: upscale model unavailable — keeping the "
                     "un-upscaled texture." << Qt::endl;
        } else {
            const TextureUpscaler::Result ur =
                TextureUpscaler::upscale(res.texture, upModel);
            if (ur.ok && !ur.image.isNull())
                res.texture = ur.image;
            else
                err() << "Warning: texture upscale failed (" << ur.error
                      << ") — keeping the un-upscaled texture." << Qt::endl;
        }
#else
        // Reachable on non-ONNX builds via the TRELLIS.2 backend (which has
        // no ONNX dependency) — the Real-ESRGAN upscaler is ONNX-only.
        err() << "Warning: --upscale-texture requires an ONNX build "
                 "(rebuild with -DENABLE_ONNX=ON) — keeping the un-upscaled "
                 "texture." << Qt::endl;
#endif
    }

    // Baked texture (+ synthesized PBR maps) land next to the exported mesh
    // (registered as a resource location inside buildSceneNode so the
    // exporters can resolve/embed them).
    MeshGenBuilder::BuildOptions buildOpts;
    buildOpts.textureDir      = QFileInfo(outputPath).absolutePath();
    buildOpts.generatePbrMaps = generatePbr && bake && vertexColor;
    Ogre::SceneNode* node = MeshGenBuilder::buildSceneNode(
        res, QStringLiteral("qtmesh_gen3d"), buildOpts);
    if (!node) {
        err() << "Error: failed to build mesh from prediction." << Qt::endl;
        return 1;
    }

    const QString fmt = formatForExtension(outputPath);
    SentryReporter::addBreadcrumb(QStringLiteral("file.export"),
        QString("Exporting %1").arg(QFileInfo(outputPath).absoluteFilePath()));
    if (MeshImporterExporter::exporter(node, QFileInfo(outputPath).absoluteFilePath(), fmt) != 0) {
        err() << "Error: export failed." << Qt::endl;
        return 1;
    }

    QString topo;
    if (res.degeneratesRemoved > 0)
        topo += QStringLiteral("Removed %1 degenerate triangles\n").arg(res.degeneratesRemoved);
    cliWrite(topo + QString("Generated 3D mesh: %1 verts, %2 tris%3\nWrote: %4\n%5")
                 .arg(res.vertexCount).arg(res.triangleCount)
                 .arg(!res.uvs.empty()
                          ? QStringLiteral(" (+baked %1px diffuse texture, %2 UV islands%3)")
                                .arg(res.texture.width()).arg(res.uvCharts)
                                .arg(res.partUvIslands ? QStringLiteral(", part layout") : QString())
                          : (res.colors.empty() ? QString()
                                                : QStringLiteral(" (+vertex color)")))
                 .arg(QFileInfo(outputPath).fileName())
                 .arg(res.sourceInterchangePath.isEmpty()
                          ? QString()
                          : QStringLiteral("Kept full-res source: %1\n")
                                .arg(QFileInfo(res.sourceInterchangePath).fileName()))
             + (res.splatPlyPath.isEmpty()
                    ? QString()
                    : QStringLiteral("Wrote Gaussian splats: %1\n")
                          .arg(QFileInfo(res.splatPlyPath).fileName())));
    return 0;
}

int CLIPipeline::cmdSegment(int argc, char* argv[])
{
    // Parse: segment <file> [--json] [--no-model] [--up-axis x|y|z]
    //                        [--category auto|body|vegetation|vehicle|building|generic]
    //                        [--granularity coarse|medium|fine] [--views N]   (generic only)
    //                        [--dump-training-data <out.json>]
    QString inputPath;
    QString dumpPath;
    QString writeLabelsPath;   // PartOps #864: dump face/vertex labels to JSON
    QString outputPath;        // PartOps #864: --split-parts output mesh
    bool splitParts = false;   // PartOps #861/#864
    bool explodeParts = false; // PartOps #864: split then explode into N nodes
    float explodeDistance = 0.15f; // PartOps #864
    bool solidify = false;     // #863 follow-up: give thin-shell parts wall volume
    bool jsonOutput = false;
    bool noModel = false;
    bool noIslandCleanup = false;  // #863: raw labels, skip the split-cleanup pass
    int upAxis = 1;   // +Y default
    MeshSegmenter::Category category = MeshSegmenter::Category::Auto;
    QString granularity;       // generic only (#1179)
    int genericViews = 0;      // generic only; 0 = default

    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == "segment" || arg == "--cli") continue;
        if (arg == "--json")     { jsonOutput = true; continue; }
        if (arg == "--no-model") { noModel = true; continue; }
        if (arg == "--no-island-cleanup") { noIslandCleanup = true; continue; }
        if (arg == "--split-parts") { splitParts = true; continue; }
        if (arg == "--explode-parts") { explodeParts = true; continue; }
        if (arg == "--explode-distance") {
            if (i + 1 >= argc) {
                err() << "Error: --explode-distance requires a value." << Qt::endl;
                return 2;
            }
            bool okv = false;
            explodeDistance = QString::fromLocal8Bit(argv[++i]).toFloat(&okv);
            if (!okv || explodeDistance < 0.0f) {
                err() << "Error: --explode-distance must be a non-negative number." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--solidify") { solidify = true; continue; }
        if (arg == "--write-labels") {
            if (i + 1 >= argc) {
                err() << "Error: --write-labels requires an output path." << Qt::endl;
                return 2;
            }
            writeLabelsPath = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg == "-o" || arg == "--output") {
            if (i + 1 >= argc) {
                err() << "Error: -o requires an output path." << Qt::endl;
                return 2;
            }
            outputPath = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg == "--category") {
            if (i + 1 >= argc) {
                err() << "Error: --category requires a value (auto, body, "
                         "vegetation, vehicle, building, or generic)." << Qt::endl;
                return 2;
            }
            bool ok = false;
            category = MeshSegmenter::categoryFromName(
                QString::fromLocal8Bit(argv[++i]), &ok);
            if (!ok) {
                err() << "Error: --category must be auto, body, vegetation, "
                         "vehicle, building, or generic." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--granularity") {
            if (i + 1 >= argc) {
                err() << "Error: --granularity requires a value (coarse, medium, or fine)." << Qt::endl;
                return 2;
            }
            granularity = QString::fromLocal8Bit(argv[++i]).trimmed().toLower();
            bool okg = false;
            GenericSeg::granularityFromName(granularity, &okg);
            if (!okg) {
                err() << "Error: --granularity must be coarse, medium, or fine." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--views") {
            bool okv = false;
            genericViews = (i + 1 < argc) ? QString::fromLocal8Bit(argv[++i]).toInt(&okv) : 0;
            if (!okv || genericViews < 4 || genericViews > 64) {
                err() << "Error: --views must be a number from 4 to 64." << Qt::endl;
                return 2;
            }
            continue;
        }
        if (arg == "--dump-training-data") {
            if (i + 1 >= argc) {
                err() << "Error: --dump-training-data requires an output path." << Qt::endl;
                return 2;
            }
            dumpPath = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg == "--up-axis") {
            if (i + 1 >= argc) {
                err() << "Error: --up-axis requires a value (x, y, or z)." << Qt::endl;
                return 2;
            }
            const QString a = QString::fromLocal8Bit(argv[++i]).toLower();
            if (a == "x") upAxis = 0;
            else if (a == "y") upAxis = 1;
            else if (a == "z") upAxis = 2;
            else { err() << "Error: --up-axis must be x, y, or z." << Qt::endl; return 2; }
            continue;
        }
        if (!arg.startsWith("-") && inputPath.isEmpty()) { inputPath = arg; continue; }
    }

    if (inputPath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh segment <file> [--json] [--no-model] [--up-axis x|y|z] "
                 "[--category auto|body|vegetation|vehicle|building|generic] "
                 "[--granularity coarse|medium|fine] [--views N] "
                 "[--no-island-cleanup] "
                 "[--dump-training-data <out.json>] [--write-labels <out.json>] "
                 "[--split-parts [--solidify] -o <out.glb>] "
                 "[--explode-parts [--explode-distance <d>] [--solidify] -o <scene.glb>]" << Qt::endl;
        return 2;
    }
    QFileInfo fi(inputPath);
    if (!fi.exists()) { err() << "Error: file not found: " << inputPath << Qt::endl; return 1; }
    if (splitParts && outputPath.isEmpty()) {
        err() << "Error: --split-parts requires -o <output mesh>." << Qt::endl;
        return 2;
    }
    // Fail fast BEFORE the (possibly model-downloading) segmentation, same as
    // --split-parts above (CodeRabbit).
    if (explodeParts && outputPath.isEmpty()) {
        err() << "Error: --explode-parts requires -o <output scene>." << Qt::endl;
        return 2;
    }
    const bool generic = category == MeshSegmenter::Category::Generic;
    if (!generic && (!granularity.isEmpty() || genericViews > 0)) {
        err() << "Error: --granularity and --views apply to --category generic only." << Qt::endl;
        return 2;
    }
    if (generic && noModel) {
        err() << "Error: --category generic needs the SAM 2.1 model; it has no --no-model fallback."
              << Qt::endl;
        return 2;
    }
    if (generic && !dumpPath.isEmpty()) {
        err() << "Error: --dump-training-data mines body labels from a rig; it does not apply to "
                 "--category generic." << Qt::endl;
        return 2;
    }
    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.segment"),
        QString("segment .%1 noModel=%2 category=%3")
            .arg(fi.suffix()).arg(noModel)
            .arg(MeshSegmenter::categoryName(category)));
    MeshImporterExporter::importer({fi.absoluteFilePath()});
    Ogre::Entity* entity = nullptr;
    for (Ogre::Entity* e : Manager::getSingleton()->getEntities()) {
        if (e && e->getMovableType() == "Entity") { entity = e; break; }
    }
    if (!entity) { err() << "Error: failed to load " << inputPath << Qt::endl; return 1; }

    std::vector<float> verts;
    std::vector<uint32_t> indices;
    if (!AutoRig::gatherGeometry(entity, verts, indices) || verts.empty()) {
        err() << "Error: no readable geometry in " << inputPath << Qt::endl; return 1;
    }
    const int vertexCount = static_cast<int>(verts.size() / 3);
    int rigResolved = 0;
    std::vector<int> rigLabels = AutoRig::rigPriorPartLabels(entity, vertexCount, &rigResolved);

    // --- Training-data miner ------------------------------------------------
    // `--dump-training-data out.json` writes the mesh's point cloud + EXACT
    // per-vertex part labels derived from the rig (bone weights → bone name →
    // part, via the same AutoRig::rigPriorPartLabels the GUI uses). Every
    // rigged mesh becomes one free, exactly-labelled training sample — the
    // segmentation model is retrained on a mix of synthetic humanoids + these
    // mined real meshes (scripts/export-meshseg-onnx.py --real-data), so the
    // MODEL path (used on UNrigged meshes) keeps improving as more rigged
    // assets are mined. Requires a skinned mesh.
    if (!dumpPath.isEmpty()) {
        if (rigLabels.empty()) {
            err() << "Error: --dump-training-data needs a SKINNED mesh (no skeleton in "
                  << inputPath << ")." << Qt::endl;
            return 1;
        }
        if (rigResolved < (vertexCount + 1) / 2) {
            err() << "Error: rig resolved only " << rigResolved << " / " << vertexCount
                  << " vertices to body parts — too sparse to be reliable training data."
                  << Qt::endl;
            return 1;
        }
        // Normalise positions into a centred unit box (the model's input frame),
        // matching MeshSegmenter::predict's normalisation so mined samples and
        // inference see the same coordinate convention.
        float mn[3] = { verts[0], verts[1], verts[2] }, mx[3] = { verts[0], verts[1], verts[2] };
        for (int v = 0; v < vertexCount; ++v)
            for (int a = 0; a < 3; ++a) {
                mn[a] = std::min(mn[a], verts[3*v+a]);
                mx[a] = std::max(mx[a], verts[3*v+a]);
            }
        const float ctr[3] = { 0.5f*(mn[0]+mx[0]), 0.5f*(mn[1]+mx[1]), 0.5f*(mn[2]+mx[2]) };
        float half = 0.0f;
        for (int a = 0; a < 3; ++a) half = std::max(half, 0.5f*(mx[a]-mn[a]));
        const float invs = half > 1e-6f ? 1.0f/half : 1.0f;

        QJsonArray pts, labs;
        for (int v = 0; v < vertexCount; ++v) {
            pts.append((verts[3*v+0]-ctr[0])*invs);
            pts.append((verts[3*v+1]-ctr[1])*invs);
            pts.append((verts[3*v+2]-ctr[2])*invs);
            labs.append(rigLabels[v] < 0 ? 0 : rigLabels[v]);   // bone-but-non-body → unknown(0)
        }
        QJsonObject root;
        root["schema"]      = "qtmesh-meshseg-training-v1";
        root["mesh"]        = fi.fileName();
        root["upAxis"]      = upAxis;     // miner records the source up axis
        root["vertexCount"] = vertexCount;
        root["resolved"]    = rigResolved;
        // Body-label channel count (the miner dumps BODY rig labels 0..6), not
        // the global multi-category vocabulary size.
        root["partCount"]   = MeshSegmenter::categoryChannelCount(
                                  MeshSegmenter::Category::Body);
        root["points"]      = pts;        // flat [x,y,z, …] normalised to unit box
        root["labels"]      = labs;       // per-vertex part index (0=unknown)
        QFile out(dumpPath);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            err() << "Error: cannot write " << dumpPath << Qt::endl; return 1;
        }
        out.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        out.close();
        cliWrite(QString("Wrote training sample %1 — %2 verts, %3 resolved (%4%)\n")
                     .arg(dumpPath).arg(vertexCount).arg(rigResolved)
                     .arg(100.0 * rigResolved / std::max(1, vertexCount), 0, 'f', 1));
        return 0;
    }

    QElapsedTimer segmentTimer;
    segmentTimer.start();
    const QString requestedCategory = MeshSegmenter::categoryName(category);
    SentryReporter::captureTelemetryEvent(QStringLiteral("segmentation.started"),
        QJsonObject{{QStringLiteral("source_surface"), QStringLiteral("cli")},
                    {QStringLiteral("requested_category"), requestedCategory},
                    {QStringLiteral("automatic"), category == MeshSegmenter::Category::Auto},
                    {QStringLiteral("manual"), category != MeshSegmenter::Category::Auto},
                    {QStringLiteral("capability"), QStringLiteral("segmentation")}});

    MeshSegmenter::Options opts;
    opts.upAxis = upAxis;
    opts.forceFallback = noModel;
    opts.category = category;
    opts.cleanupIslands = !noIslandCleanup;   // #863 opt-out
    if (!granularity.isEmpty()) opts.granularity = granularity;
    if (genericViews > 0) opts.genericViews = genericViews;
    // Auto → run the category classifier (first-use download); an explicit
    // --category skips it. --no-model keeps everything offline (Auto → body).
    if (!noModel)
        opts.category = MeshSegmenter::resolveCategoryBlocking(
            verts.data(), vertexCount, opts);
    else if (opts.category == MeshSegmenter::Category::Auto)
        opts.category = MeshSegmenter::Category::Body;

    QString modelPath;
    if (!noModel) modelPath = MeshSegmenter::ensureModelBlocking(opts.category);

    // Generic runs SAM on ~40 renders (about a minute): report progress on
    // stderr, at most once per 10 %.
    int lastPct = -1;
    const MeshSegmenter::ProgressFn progress = [&](int done, int total) {
        if (!generic || total <= 0) return true;
        const int pct = std::clamp(100 * done / total, 0, 100);
        if (pct / 10 != lastPct / 10) {
            lastPct = pct;
            err() << "Segmenting: " << pct << "%" << Qt::endl;
        }
        return true;
    };
    const MeshSegmenter::Result r = MeshSegmenter::predict(
        verts.data(), vertexCount, indices.data(), static_cast<int>(indices.size()),
        modelPath, opts, rigLabels.empty() ? nullptr : rigLabels.data(), progress);
    if (!r.ok) {
        SentryReporter::captureTelemetryEvent(QStringLiteral("segmentation.failed"),
            QJsonObject{{QStringLiteral("source_surface"), QStringLiteral("cli")},
                        {QStringLiteral("requested_category"), requestedCategory},
                        {QStringLiteral("resolved_category"), MeshSegmenter::categoryName(opts.category)},
                        {QStringLiteral("automatic"), category == MeshSegmenter::Category::Auto},
                        {QStringLiteral("manual"), category != MeshSegmenter::Category::Auto},
                        {QStringLiteral("ai"), !noModel},
                        {QStringLiteral("geometric_fallback"), noModel},
                        {QStringLiteral("duration_ms"), segmentTimer.elapsed()},
                        {QStringLiteral("success"), false},
                        {QStringLiteral("failure_category"), SentryReporter::sanitizedErrorCategory(r.error)},
                        {QStringLiteral("capability"), QStringLiteral("segmentation")}},
            QStringLiteral("error"));
        err() << "Error: " << (r.error.isEmpty() ? QStringLiteral("segmentation failed") : r.error)
              << Qt::endl;
        return 1;
    }

    // Per-part counts. Generic labels are instances named by the result.
    const int P = r.labelNames.empty() ? MeshSegmenter::partCount()
                                       : static_cast<int>(r.labelNames.size());
    std::vector<int> vCount(P, 0), fCount(P, 0);
    for (int l : r.vertexLabels) if (l >= 0 && l < P) ++vCount[l];
    for (int l : r.faceLabels)   if (l >= 0 && l < P) ++fCount[l];

    int resultPartCount = 0;
    for (int p = 0; p < P; ++p)
        if (vCount[p] > 0 || fCount[p] > 0)
            ++resultPartCount;
    if (generic)
        SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.segment"),
            QStringLiteral("generic parts=%1 granularity=%2 views=%3 ms=%4")
                .arg(resultPartCount).arg(opts.granularity)
                .arg(opts.genericViews > 0 ? QString::number(opts.genericViews) : QStringLiteral("auto"))
                .arg(segmentTimer.elapsed()));
    SentryReporter::captureTelemetryEvent(QStringLiteral("segmentation.completed"),
        QJsonObject{{QStringLiteral("source_surface"), QStringLiteral("cli")},
                    {QStringLiteral("requested_category"), requestedCategory},
                    {QStringLiteral("resolved_category"), MeshSegmenter::categoryName(r.category)},
                    {QStringLiteral("automatic"), category == MeshSegmenter::Category::Auto},
                    {QStringLiteral("manual"), category != MeshSegmenter::Category::Auto},
                    {QStringLiteral("ai"), r.usedModel},
                    {QStringLiteral("geometric_fallback"), !r.usedModel},
                    {QStringLiteral("result_part_count"), resultPartCount},
                    {QStringLiteral("duration_ms"), segmentTimer.elapsed()},
                    {QStringLiteral("success"), true},
                    {QStringLiteral("capability"), QStringLiteral("segmentation")}});

    // --- PartOps: write labels (#864) --------------------------------------
    if (!writeLabelsPath.isEmpty()) {
        QJsonObject root;
        root["schema"] = QStringLiteral("qtmesh-partops-labels-v1");
        root["mesh"] = fi.fileName();
        root["category"] = MeshSegmenter::categoryName(r.category);
        root["vertexCount"] = vertexCount;
        root["faceCount"] = static_cast<int>(r.faceLabels.size());
        QJsonArray vl, fl;
        for (int l : r.vertexLabels) vl.append(l);
        for (int l : r.faceLabels)   fl.append(l);
        root["vertexLabels"] = vl;
        root["faceLabels"] = fl;
        QJsonObject names;
        for (int p = 0; p < P; ++p)
            if (vCount[p] > 0 || fCount[p] > 0)
                names[QString::number(p)] = r.labelName(p);
        root["partNames"] = names;
        if (!r.labelNames.empty()) {   // generic: index = label value
            QJsonArray ln;
            for (const QString& n : r.labelNames) ln.append(n);
            root["labelNames"] = ln;
        }
        QFile lf(writeLabelsPath);
        if (!lf.open(QIODevice::WriteOnly)) {
            err() << "Error: cannot write labels to " << writeLabelsPath << Qt::endl;
            return 1;
        }
        lf.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        lf.close();
        SentryReporter::addBreadcrumb(QStringLiteral("mesh.parts.segment_preview"),
                                      QStringLiteral("write-labels faces=%1")
                                          .arg(r.faceLabels.size()));
        if (!splitParts && !jsonOutput)
            cliWrite(QString("Wrote labels: %1 (%2 faces)\n")
                         .arg(QFileInfo(writeLabelsPath).fileName())
                         .arg(r.faceLabels.size()));
    }

    // --- PartOps: split into per-part submeshes (#861/#864) ----------------
    if (splitParts) {
        auto groups = SubMeshOps::groupFacesByLabel(r.faceLabels, r.labelNames);
        SubMeshOps::SplitOptions sopts; // default "Body" prefix, preserve material
        sopts.solidifyParts = solidify; // --solidify: wall volume for thin shells
        PartOpsMesh::SplitOutcome so = PartOpsMesh::splitEntity(
            entity, r.faceLabels, groups, sopts, fi.completeBaseName().toStdString());
        if (!so.ok) {
            err() << "Error: split failed — "
                  << (so.error.isEmpty() ? QStringLiteral("unknown") : so.error) << Qt::endl;
            return 1;
        }
        auto* mgr = Manager::getSingletonPtr();
        Ogre::SceneNode* node = mgr ? mgr->addSceneNode("PartOpsSplit") : nullptr;
        Ogre::Entity* splitEnt = (node && mgr) ? mgr->createEntity(node, so.mesh) : nullptr;
        if (!splitEnt) {
            err() << "Error: could not build scene node for split mesh." << Qt::endl;
            return 1;
        }

        const QString fmt = formatForExtension(outputPath);
        if (MeshImporterExporter::exporter(
                node, QFileInfo(outputPath).absoluteFilePath(), fmt) != 0) {
            err() << "Error: export failed for " << outputPath << Qt::endl;
            return 1;
        }
        SentryReporter::addBreadcrumb(
            QStringLiteral("mesh.parts.split_segments"),
            QStringLiteral("parts=%1 dupVerts=%2")
                .arg(so.createdSubMeshes).arg(so.duplicatedBoundaryVertices));
        if (jsonOutput) {
            QJsonObject root;
            root["mesh"] = fi.fileName();
            root["output"] = QFileInfo(outputPath).fileName();
            root["createdSubMeshes"] = so.createdSubMeshes;
            root["duplicatedBoundaryVertices"] = so.duplicatedBoundaryVertices;
            QJsonArray pn;
            for (const QString& n : so.partNames) pn.append(n);
            root["partNames"] = pn;
            cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact)) + "\n");
        } else {
            cliWrite(QString("Split %1 into %2 part submeshes → %3\n")
                         .arg(fi.fileName()).arg(so.createdSubMeshes)
                         .arg(QFileInfo(outputPath).fileName()));
            for (const QString& n : so.partNames)
                cliWrite(QString("  %1\n").arg(n));
        }
        return 0; // split path produces its own output; skip the label dump below
    }

    // --- PartOps: split then EXPLODE into separate nodes (#864) -------------
    if (explodeParts) {
        // (-o was validated up-front, before segmentation.)
        // 1) Split the source mesh into per-part submeshes (one fused entity).
        auto groups = SubMeshOps::groupFacesByLabel(r.faceLabels, r.labelNames);
        SubMeshOps::SplitOptions sopts;
        sopts.solidifyParts = solidify;
        PartOpsMesh::SplitOutcome so = PartOpsMesh::splitEntity(
            entity, r.faceLabels, groups, sopts, fi.completeBaseName().toStdString());
        if (!so.ok) {
            err() << "Error: split failed — "
                  << (so.error.isEmpty() ? QStringLiteral("unknown") : so.error) << Qt::endl;
            return 1;
        }
        auto* mgr = Manager::getSingletonPtr();
        Ogre::SceneNode* srcNode = mgr ? mgr->addSceneNode("PartOpsExplodeSrc") : nullptr;
        Ogre::Entity* splitEnt = (srcNode && mgr) ? mgr->createEntity(srcNode, so.mesh) : nullptr;
        if (!splitEnt) {
            err() << "Error: could not build scene node for split mesh." << Qt::endl;
            return 1;
        }
        // 2) Explode: build one single-submesh mesh + outward offset per part.
        PartOpsScene::ExplodeResult ex =
            PartOpsScene::explodeEntity(splitEnt, explodeDistance,
                                        fi.completeBaseName().toStdString() + "_part");
        if (!ex.ok) {
            err() << "Error: explode failed — "
                  << (ex.error.isEmpty() ? QStringLiteral("unknown") : ex.error) << Qt::endl;
            return 1;
        }
        // 3) Capture the ORIGINAL imported node's world transform so each part
        //    keeps the source placement/rotation/scale (glTF/FBX store transforms
        //    on nodes — a non-identity source node would otherwise snap the parts
        //    to the origin), then remove BOTH the temporary split node AND the
        //    original source node. sceneExporter walks every entity-bearing node,
        //    so leaving the original would overlay an un-exploded mesh on the
        //    parts, doubling geometry (CodeRabbit).
        Ogre::SceneNode* origNode = entity ? entity->getParentSceneNode() : nullptr;
        Ogre::Vector3 srcPos = Ogre::Vector3::ZERO;
        Ogre::Quaternion srcOrient = Ogre::Quaternion::IDENTITY;
        Ogre::Vector3 srcScale = Ogre::Vector3::UNIT_SCALE;
        if (origNode) {
            srcPos = origNode->_getDerivedPosition();
            srcOrient = origNode->_getDerivedOrientation();
            srcScale = origNode->_getDerivedScale();
        }
        mgr->destroyAllAttachedMovableObjects(srcNode);
        mgr->destroySceneNode(srcNode);
        if (origNode) {
            mgr->destroyAllAttachedMovableObjects(origNode);
            mgr->destroySceneNode(origNode);
        }
        QStringList partNodeNames;
        int idx = 0;
        for (const PartOpsScene::ExplodePart& p : ex.parts) {
            Ogre::SceneNode* pn =
                mgr->addSceneNode(QString("PartOpsExplode_%1_%2").arg(idx++).arg(p.name));
            if (!pn) {
                err() << "Error: could not create scene node for part '"
                      << p.name << "'." << Qt::endl;
                return 1;
            }
            // Compose the source transform with the outward explode offset (the
            // offset is in the source node's local frame — same as the GUI
            // ExplodePartsCommand): world = srcPos + srcOrient·(srcScale∘offset).
            pn->setPosition(srcPos + srcOrient * (srcScale * p.offset));
            pn->setOrientation(srcOrient);
            pn->setScale(srcScale);
            if (!mgr->createEntity(pn, p.mesh)) {
                err() << "Error: could not create entity for part '"
                      << p.name << "'." << Qt::endl;
                return 1;
            }
            partNodeNames << p.name;
        }
        // 4) Export the whole multi-node scene. sceneExporter/sceneImporter is the
        //    matched pair for multi-entity glTF scenes.
        const QString outUri = QFileInfo(outputPath).absoluteFilePath();
        if (MeshImporterExporter::sceneExporter(outUri) != 0) {
            err() << "Error: scene export failed for " << outputPath << Qt::endl;
            return 1;
        }
        SentryReporter::addBreadcrumb(
            QStringLiteral("mesh.parts.explode"),
            QStringLiteral("parts=%1 distance=%2")
                .arg(partNodeNames.size()).arg(explodeDistance));
        if (jsonOutput) {
            QJsonObject root;
            root["mesh"] = fi.fileName();
            root["output"] = QFileInfo(outputPath).fileName();
            root["explodedParts"] = static_cast<int>(partNodeNames.size());
            root["explodeDistance"] = explodeDistance;
            QJsonArray pn;
            for (const QString& n : partNodeNames) pn.append(n);
            root["partNames"] = pn;
            cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact)) + "\n");
        } else {
            cliWrite(QString("Exploded %1 into %2 parts (distance %3) → %4\n")
                         .arg(fi.fileName()).arg(partNodeNames.size())
                         .arg(explodeDistance).arg(QFileInfo(outputPath).fileName()));
            for (const QString& n : partNodeNames)
                cliWrite(QString("  %1\n").arg(n));
        }
        return 0;
    }

    if (jsonOutput) {
        QJsonObject root;
        root["mesh"] = fi.fileName();
        root["method"] = r.usedModel ? "model" : "geometric_fallback";
        root["category"] = MeshSegmenter::categoryName(r.category);
        if (!r.usedModel && !r.fallbackReason.isEmpty())
            root["fallbackReason"] = r.fallbackReason;
        root["vertexCount"] = vertexCount;
        root["faceCount"] = static_cast<int>(r.faceLabels.size());
        QJsonObject parts;
        for (int p = 0; p < P; ++p) {
            QJsonObject pc;
            pc["vertices"] = vCount[p];
            pc["faces"] = fCount[p];
            parts[r.labelName(p)] = pc;
        }
        root["parts"] = parts;
        if (!r.labelNames.empty()) {
            QJsonArray ln;
            for (const QString& n : r.labelNames) ln.append(n);
            root["labelNames"] = ln;
            root["granularity"] = opts.granularity;
        }
        QJsonArray vl, fl;
        for (int l : r.vertexLabels) vl.append(l);
        for (int l : r.faceLabels)   fl.append(l);
        root["vertexLabels"] = vl;
        root["faceLabels"] = fl;
        cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact)) + "\n");
    } else {
        cliWrite(QString("Segmented %1 — %2 verts, %3 faces via %4 (category: %5)\n")
                     .arg(fi.fileName()).arg(vertexCount).arg(r.faceLabels.size())
                     .arg(r.usedModel ? "model" : "geometric fallback")
                     .arg(MeshSegmenter::categoryName(r.category)));
        for (int p = 0; p < P; ++p) {
            if (vCount[p] == 0 && fCount[p] == 0) continue;
            cliWrite(QString("  %1: %2 verts, %3 faces\n")
                         .arg(r.labelName(p), -10).arg(vCount[p]).arg(fCount[p]));
        }
        if (!r.usedModel && !r.fallbackReason.isEmpty())
            cliWrite(QString("Note: %1\n").arg(r.fallbackReason));
    }
    return 0;
}

int CLIPipeline::cmdMorph(int argc, char* argv[])
{
    // Parse: morph <file> --list [--json]
    QString filePath;
    bool listMode = false;
    bool jsonOutput = false;

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "morph" || arg == "--cli") continue;
        if (arg == "--list") { listMode = true; continue; }
        if (arg == "--json") { jsonOutput = true; continue; }
        if (!arg.startsWith("-") && filePath.isEmpty()) {
            filePath = arg; continue;
        }
    }

    if (filePath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh morph <file> --list [--json]" << Qt::endl;
        return 2;
    }
    if (!listMode) {
        err() << "Error: morph subcommand requires --list (other modes land in follow-up slices)." << Qt::endl;
        return 2;
    }

    QFileInfo fi(filePath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << filePath << Qt::endl;
        return 1;
    }

    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb("cli.morph",
        QString("Morph list .%1").arg(fi.suffix()));
    SentryReporter::addBreadcrumb("file.import",
        QString("Importing %1 for morph list").arg(fi.absoluteFilePath()));

    MeshImporterExporter::importer({fi.absoluteFilePath()});

    // Walk every imported entity, not just the first — multi-entity
    // files (e.g. FBX with separate body + head meshes that both
    // carry blend shapes) would otherwise lose the targets on the
    // entities the loop missed.
    auto& movables = Manager::getSingleton()->getEntities();
    QList<Ogre::Entity*> entities;
    for (auto* obj : movables) {
        if (obj && obj->getMovableType() == "Entity")
            entities.append(static_cast<Ogre::Entity*>(obj));
    }
    if (entities.isEmpty()) {
        err() << "Error: Failed to load file: " << filePath << Qt::endl;
        return 1;
    }

    QStringList targets;
    QSet<QString> seen;
    for (Ogre::Entity* entity : entities) {
        const QStringList ents = MorphAnimationManager::instance()->morphTargetsFor(entity);
        for (const QString& n : ents) {
            if (!seen.contains(n)) {
                seen.insert(n);
                targets.append(n);
            }
        }
    }

    // Diagnostic (env-gated): verify a target actually PLAYS after import —
    // enable it at weight 1 and measure the software-animated displacement.
    // Distinguishes "targets listed but dead" (importer clip/pose bug) from a
    // GUI-side playback issue.
    if (!targets.isEmpty()
        && qEnvironmentVariableIsSet("QTMESH_MORPH_PLAYTEST")) {
        const QByteArray want = qgetenv("QTMESH_MORPH_PLAYTEST");
        QString name = QString::fromUtf8(want);
        if (name == "1" || name.isEmpty()) name = targets.first();
        for (Ogre::Entity* entity : entities) {
            auto* states = entity->getAllAnimationStates();
            const bool hasState = states
                && states->hasAnimationState(name.toStdString());
            err() << "[playtest] entity=" << QString::fromStdString(entity->getName())
                  << " target=" << name
                  << " hasAnimState=" << hasState
                  << " meshHasVertexAnim=" << entity->getMesh()->hasVertexAnimation()
                  << Qt::endl;
            if (!hasState) continue;
            auto* st = states->getAnimationState(name.toStdString());
            st->setEnabled(true);
            st->setWeight(1.0f);
            st->setTimePosition(0.0f);
            entity->addSoftwareAnimationRequest(false);
            entity->_updateAnimation();
            // measure displacement on each subentity's software-animated data
            double maxDisp = 0;
            for (unsigned int si = 0; si < entity->getNumSubEntities(); ++si) {
                Ogre::SubEntity* se = entity->getSubEntity(si);
                Ogre::VertexData* animVd = se->_getSoftwareVertexAnimVertexData();
                Ogre::VertexData* baseVd = se->getSubMesh()->vertexData;
                if (!animVd || !baseVd) continue;
                auto readPos = [](Ogre::VertexData* vd, std::vector<float>& out) {
                    const auto* pe = vd->vertexDeclaration->findElementBySemantic(Ogre::VES_POSITION);
                    if (!pe) return;
                    auto vb = vd->vertexBufferBinding->getBuffer(pe->getSource());
                    const size_t stride = vb->getVertexSize();
                    auto* base = static_cast<unsigned char*>(vb->lock(Ogre::HardwareBuffer::HBL_READ_ONLY));
                    out.resize(vd->vertexCount * 3);
                    for (size_t i = 0; i < vd->vertexCount; ++i) {
                        float* fp = nullptr;
                        pe->baseVertexPointerToElement(base + i*stride, &fp);
                        out[i*3] = fp[0]; out[i*3+1] = fp[1]; out[i*3+2] = fp[2];
                    }
                    vb->unlock();
                };
                std::vector<float> a, b;
                readPos(animVd, a); readPos(baseVd, b);
                for (size_t i = 0; i + 2 < std::min(a.size(), b.size()); i += 3) {
                    const double dx = a[i]-b[i], dy = a[i+1]-b[i+1], dz = a[i+2]-b[i+2];
                    maxDisp = std::max(maxDisp, std::sqrt(dx*dx+dy*dy+dz*dz));
                }
            }
            err() << "[playtest] maxDisp after weight=1: " << maxDisp << Qt::endl;
            entity->removeSoftwareAnimationRequest(false);
        }
    }

    if (jsonOutput) {
        QJsonArray arr;
        for (const QString& n : targets) arr.append(n);
        QJsonObject root;
        root["file"]  = filePath;
        root["count"] = static_cast<int>(targets.size());
        root["morphTargets"] = arr;
        cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
    } else {
        if (targets.isEmpty()) {
            cliWrite(QStringLiteral("No morph targets / blend shapes found.\n"));
        } else {
            cliWrite(QStringLiteral("Morph targets (%1):\n").arg(targets.size()));
            for (const QString& n : targets)
                cliWrite(QStringLiteral("  %1\n").arg(n));
        }
    }
    return 0;
}

int CLIPipeline::cmdNodeAnim(int argc, char* argv[])
{
    // Parse:
    //   nodeanim <file> --list [--json]
    //   nodeanim <file> --add <node>:<channel> --keyframes "t:v,v,v;t:v,v,v"
    //                   [--clip NAME] [--length SECONDS] -o out
    // <channel> is position | rotation | scale. rotation values are Euler
    // degrees (x,y,z). Multiple --add/--keyframes pairs may be given to author
    // several channels/nodes into one clip. (#520)
    QString filePath, outputPath, clipName;
    bool listMode = false;
    bool jsonOutput = false;
    double clipLength = 0.0;
    struct AddSpec { QString node; QString channel; QString keyframes; };
    std::vector<AddSpec> adds;
    QString pendingAddSpec;   // "<node>:<channel>" awaiting its --keyframes

    for (int i = 1; i < argc; ++i) {
        QString arg(argv[i]);
        if (arg == "nodeanim" || arg == "--cli") continue;
        if (arg == "--list") { listMode = true; continue; }
        if (arg == "--json") { jsonOutput = true; continue; }
        if (arg == "--add" && i + 1 < argc) { pendingAddSpec = QString::fromUtf8(argv[++i]); continue; }
        if (arg == "--keyframes" && i + 1 < argc) {
            const QString kf = QString::fromUtf8(argv[++i]);
            const int colon = pendingAddSpec.indexOf(':');
            if (pendingAddSpec.isEmpty() || colon < 0) {
                err() << "Error: --keyframes must follow --add <node>:<channel>." << Qt::endl;
                return 2;
            }
            adds.push_back({pendingAddSpec.left(colon), pendingAddSpec.mid(colon + 1), kf});
            pendingAddSpec.clear();
            continue;
        }
        if (arg == "--clip" && i + 1 < argc) { clipName = QString::fromUtf8(argv[++i]); continue; }
        if (arg == "--length" && i + 1 < argc) {
            bool okLen = false;
            clipLength = QString::fromUtf8(argv[++i]).toDouble(&okLen);
            if (!okLen || clipLength <= 0.0) {
                err() << "Error: --length must be a positive number." << Qt::endl;
                return 2;
            }
            continue;
        }
        if ((arg == "-o" || arg == "--output") && i + 1 < argc) { outputPath = QString::fromUtf8(argv[++i]); continue; }
        if (!arg.startsWith("-") && filePath.isEmpty()) {
            filePath = arg; continue;
        }
    }

    // An --add with no following --keyframes leaves pendingAddSpec unconsumed —
    // it would otherwise be silently dropped (and a lone --add would misreport as
    // "requires --list or --add").
    if (!pendingAddSpec.isEmpty()) {
        err() << "Error: --add " << pendingAddSpec << " has no matching --keyframes." << Qt::endl;
        return 2;
    }

    const bool addMode = !adds.empty();
    if (filePath.isEmpty()) {
        err() << "Error: No input file specified." << Qt::endl;
        err() << "Usage: qtmesh nodeanim <file> --list [--json]" << Qt::endl;
        err() << "       qtmesh nodeanim <file> --add <node>:<position|rotation|scale> "
                 "--keyframes \"0:0,0,0;1:5,0,0\" [--clip NAME] [--length S] -o out" << Qt::endl;
        return 2;
    }
    if (!listMode && !addMode) {
        err() << "Error: nodeanim requires --list or --add." << Qt::endl;
        return 2;
    }
    if (addMode && outputPath.isEmpty()) {
        err() << "Error: --add requires -o <output>." << Qt::endl;
        return 2;
    }

    QFileInfo fi(filePath);
    if (!fi.exists()) {
        err() << "Error: File not found: " << filePath << Qt::endl;
        return 1;
    }

    if (!initOgreHeadless()) return 1;

    SentryReporter::addBreadcrumb("cli.nodeanim",
        QString("NodeAnim %1 .%2").arg(addMode ? "add" : "list", fi.suffix()));
    SentryReporter::addBreadcrumb("file.import",
        QString("Importing %1 for nodeanim").arg(fi.absoluteFilePath()));

    // Import path depends on the mode:
    //  - --list (glTF/glb): sceneImporter retains the aiScene and reconstructs
    //    node clips reliably (the flag-less re-read in importer() can miss them
    //    on rigged multi-anim files). FBX/.mesh fall through to importer(), which
    //    also reads the .nodeanim.json sidecar.
    //  - --add: importer() names the scene node after the entity (e.g. "out_body")
    //    so `--add <node>` resolves to the name the user sees; sceneImporter uses
    //    a different internal node naming that wouldn't match. (#520)
    const QString suffix = fi.suffix().toLower();
    const bool sceneCapable = (suffix == "glb" || suffix == "gltf" || suffix == "gltf2");
    if (!addMode && sceneCapable)
        MeshImporterExporter::sceneImporter(fi.absoluteFilePath());
    else
        MeshImporterExporter::importer({fi.absoluteFilePath()});

    // ── Authoring path: create a clip, add keyframes, export ──────────────
    if (addMode) {
        auto* nam = NodeAnimationManager::instance();
        if (!nam) { err() << "Error: node-animation subsystem unavailable." << Qt::endl; return 1; }

        // Parse a "t:v,v,v;t:v,v,v" spec into (time, [values]) pairs.
        auto parseKeyframes = [](const QString& spec, QString& parseErr)
            -> std::vector<std::pair<double, QVector<double>>> {
            std::vector<std::pair<double, QVector<double>>> out;
            const auto keys = spec.split(';', Qt::SkipEmptyParts);
            for (const QString& k : keys) {
                const int c = k.indexOf(':');
                if (c < 0) { parseErr = QStringLiteral("keyframe '%1' missing ':'").arg(k); return {}; }
                bool okT = false;
                const double t = k.left(c).toDouble(&okT);
                if (!okT || t < 0.0) { parseErr = QStringLiteral("bad time in '%1'").arg(k); return {}; }
                QVector<double> vals;
                for (const QString& v : k.mid(c + 1).split(',', Qt::SkipEmptyParts)) {
                    bool okV = false; const double d = v.toDouble(&okV);
                    if (!okV) { parseErr = QStringLiteral("bad value in '%1'").arg(k); return {}; }
                    vals.push_back(d);
                }
                out.emplace_back(t, vals);
            }
            return out;
        };

        // Determine the clip length: max keyframe time across all --add specs,
        // unless the user pinned it with --length.
        double maxT = 0.0;
        for (const AddSpec& a : adds) {
            QString perr;
            for (const auto& [t, vals] : parseKeyframes(a.keyframes, perr)) maxT = std::max(maxT, t);
        }
        const double length = clipLength > 0.0 ? clipLength : (maxT > 0.0 ? maxT : 1.0);
        if (clipName.isEmpty()) clipName = QStringLiteral("NodeClip");
        if (!nam->createClip(clipName, length)) {
            err() << "Error: could not create clip '" << clipName << "'." << Qt::endl;
            return 1;
        }

        // Accumulate all channels per (node, time) BEFORE writing, so multiple
        // --add specs on the same node/time (e.g. position AND rotation) MERGE
        // into one keyframe instead of the later spec clobbering the earlier
        // one's channels. Each keyframe starts from the node's current TRS, then
        // every spec touching that (node,time) overrides its own channel.
        struct TRS { Ogre::Vector3 pos; Ogre::Quaternion rot; Ogre::Vector3 scl; };
        // node → (time → TRS). Ordered by time within a node via std::map.
        std::map<QString, std::map<double, TRS>> pending;
        auto* mgr = Manager::getSingletonPtr();
        auto* scene = mgr ? mgr->getSceneMgr() : nullptr;

        int channelsWritten = 0;
        for (const AddSpec& a : adds) {
            const QString ch = a.channel.toLower();
            if (ch != "position" && ch != "rotation" && ch != "scale") {
                err() << "Error: channel must be position|rotation|scale (got '" << a.channel << "')." << Qt::endl;
                return 2;
            }
            Ogre::SceneNode* node =
                (scene && scene->hasSceneNode(a.node.toStdString()))
                    ? scene->getSceneNode(a.node.toStdString()) : nullptr;
            if (!node) {
                err() << "Error: node '" << a.node << "' not found in scene." << Qt::endl;
                return 1;
            }
            QString perr;
            auto kfs = parseKeyframes(a.keyframes, perr);
            if (!perr.isEmpty()) { err() << "Error: " << perr << Qt::endl; return 2; }

            auto& nodeMap = pending[a.node];
            for (const auto& [t, vals] : kfs) {
                // Seed this (node,time) from the node's current TRS the first
                // time it's touched; later specs mutate the accumulated entry.
                // Coalesce by the SAME 1ms epsilon NodeAnimationManager::addKeyframe
                // uses to merge keyframes — otherwise two spec times within 1ms
                // stay separate here but collapse in the manager, so the later
                // full-TRS write would drop the earlier channel. (#520 review)
                constexpr double kMergeEps = 1e-3;
                auto it = nodeMap.end();
                for (auto cand = nodeMap.begin(); cand != nodeMap.end(); ++cand) {
                    if (std::abs(cand->first - t) < kMergeEps) { it = cand; break; }
                }
                if (it == nodeMap.end())
                    it = nodeMap.emplace(t, TRS{ node->getPosition(),
                                                 node->getOrientation(),
                                                 node->getScale() }).first;
                TRS& trs = it->second;
                if (ch == "position") {
                    if (vals.size() < 3) { err() << "Error: position needs 3 values." << Qt::endl; return 2; }
                    trs.pos = Ogre::Vector3(vals[0], vals[1], vals[2]);
                } else if (ch == "scale") {
                    if (vals.size() < 3) { err() << "Error: scale needs 3 values." << Qt::endl; return 2; }
                    trs.scl = Ogre::Vector3(vals[0], vals[1], vals[2]);
                } else { // rotation: Euler degrees x,y,z → quaternion (XYZ order)
                    if (vals.size() < 3) { err() << "Error: rotation needs 3 Euler-degree values." << Qt::endl; return 2; }
                    Ogre::Quaternion qx, qy, qz;
                    qx.FromAngleAxis(Ogre::Degree(static_cast<Ogre::Real>(vals[0])), Ogre::Vector3::UNIT_X);
                    qy.FromAngleAxis(Ogre::Degree(static_cast<Ogre::Real>(vals[1])), Ogre::Vector3::UNIT_Y);
                    qz.FromAngleAxis(Ogre::Degree(static_cast<Ogre::Real>(vals[2])), Ogre::Vector3::UNIT_Z);
                    trs.rot = qx * qy * qz;
                    trs.rot.normalise();
                }
            }
            ++channelsWritten;
        }

        // Write the merged keyframes.
        for (const auto& [nodeName, nodeMap] : pending) {
            for (const auto& [t, trs] : nodeMap) {
                if (!nam->addKeyframe(clipName, nodeName, t, trs.pos, trs.rot, trs.scl)) {
                    err() << "Error: failed to add keyframe at t=" << t << " on '" << nodeName << "'." << Qt::endl;
                    return 1;
                }
            }
        }

        // Export the whole scene (node clips ride sceneExporter — glTF native,
        // FBX/.mesh via the .nodeanim.json sidecar).
        const QFileInfo outFi(outputPath);
        if (MeshImporterExporter::sceneExporter(outFi.absoluteFilePath()) != 0) {
            err() << "Error: export failed: " << outputPath << Qt::endl;
            return 1;
        }
        if (jsonOutput) {
            QJsonObject root;
            root["ok"] = true;
            root["clip"] = clipName;
            root["length"] = length;
            root["channels"] = channelsWritten;
            root["output"] = outputPath;
            cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
        } else {
            cliWrite(QStringLiteral("Wrote clip '%1' (%2 channel(s), %3s) to %4\n")
                     .arg(clipName).arg(channelsWritten).arg(length, 0, 'f', 3).arg(outputPath));
        }
        return 0;
    }

    // The NodeAnimationManager reads from the SceneManager's animation
    // table, which is what `importer()` populated. Round-trip the
    // listClips() Q_INVOKABLE so the CLI output matches whatever an
    // MCP agent would see on the same file via list_node_animations.
    auto* m = NodeAnimationManager::instance();
    QStringList clips = m ? m->listClips() : QStringList();

    // Soft "import failed" guard: node-animation clips are scene-level
    // data and CAN exist independently of entities (animated empties,
    // pure transform-only scenes). So we can't use cmdMorph's strict
    // "no entities" check — that would false-positive on a valid
    // load that just happens to have neither meshes nor clips. The
    // softer signal is "neither dimension produced anything": no
    // entities AND no clips, which only happens for corrupt /
    // unsupported files. Valid empty scenes still exit 0 with
    // "No node animations found".
    if (clips.isEmpty()) {
        auto& movables = Manager::getSingleton()->getEntities();
        bool hasAnyEntity = false;
        for (auto* obj : movables) {
            if (obj && obj->getMovableType() == "Entity") {
                hasAnyEntity = true;
                break;
            }
        }
        if (!hasAnyEntity) {
            err() << "Error: Failed to load file: " << filePath << Qt::endl;
            return 1;
        }
    }

    if (jsonOutput) {
        QJsonArray arr;
        for (const QString& n : clips) arr.append(n);
        QJsonObject root;
        root["file"]  = filePath;
        root["count"] = static_cast<int>(clips.size());
        root["clips"] = arr;
        cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
    } else {
        if (clips.isEmpty()) {
            cliWrite(QStringLiteral("No node animations found.\n"));
        } else {
            cliWrite(QStringLiteral("Node animations (%1):\n").arg(clips.size()));
            for (const QString& n : clips)
                cliWrite(QStringLiteral("  %1\n").arg(n));
        }
    }
    return 0;
}

int CLIPipeline::cmdHdri(int argc, char* argv[])
{
    bool listOnly = false;
    bool downloadAll = false;
    QString downloadName;

    for (int i = 2; i < argc; ++i) {
        const QString arg(argv[i]);
        if (arg == QStringLiteral("--list"))
            listOnly = true;
        else if (arg == QStringLiteral("--download-all"))
            downloadAll = true;
        else if (arg == QStringLiteral("--download") && i + 1 < argc)
            downloadName = QString::fromUtf8(argv[++i]);
        else if (arg == QStringLiteral("--help") || arg == QStringLiteral("-h")) {
            cliWrite(QStringLiteral(
                "Usage:\n"
                "  qtmesh hdri --list\n"
                "  qtmesh hdri --download <name>\n"
                "  qtmesh hdri --download-all\n"
                "\n"
                "Downloads optional CC0 HDRIs from Poly Haven into the user\n"
                "AppData hdri folder. Bundled release HDRIs ship under media/hdri/.\n"));
            return 0;
        }
    }

    if (listOnly || (!downloadAll && downloadName.isEmpty())) {
        QString out = QStringLiteral("Bundled HDRI catalog:\n");
        for (const QString& fileName : HdrBundledLibrary::catalogFileNames()) {
            const QString resolved = HdrBundledLibrary::resolveHdriPath(fileName);
            const QString status = resolved.isEmpty() ? QStringLiteral("missing")
                                                      : QStringLiteral("ready");
            out += QStringLiteral("  %1 [%2]\n").arg(fileName, status);
        }
        out += QStringLiteral("\nUser folder: %1\n").arg(HdrBundledLibrary::userHdriDirectory());
        cliWrite(out);
        return 0;
    }

    QStringList targets;
    if (downloadAll) {
        for (const QString& fileName : HdrBundledLibrary::catalogFileNames())
            targets.append(QFileInfo(fileName).completeBaseName());
    } else {
        targets.append(downloadName);
    }

    int failures = 0;
    for (const QString& name : targets) {
        QString error;
        if (HdrBundledLibrary::downloadHdri(name, &error)) {
            cliWrite(QStringLiteral("Downloaded %1\n").arg(name));
        } else {
            err() << "Error: " << error << Qt::endl;
            ++failures;
        }
    }
    return failures > 0 ? 1 : 0;
}

// ---------------------------------------------------------------------------
// #431 — headless PS1 runtime ripper CLI
// ---------------------------------------------------------------------------
#ifdef ENABLE_PS1_RIP
namespace {

// Pump the Qt event loop for `ms` while the PS1 worker thread runs. The CLI
// never calls a.exec(), so signals from the worker (sessionStarted, meshBuilt,
// vramDumped, error) only get delivered when we drain the event queue here.
// Mirrors MCPServer::ps1PumpEventLoop.
void ps1CliPump(int ms)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(2);
    }
}

// Map an input-script button name to a libretro joypad id. Accepts the common
// PlayStation names plus dpad/shoulder aliases; returns UINT_MAX for unknown.
unsigned ps1ButtonId(const QString& raw)
{
    const QString n = raw.trimmed().toLower();
    if (n == "start")  return PsxJoypadButton::Start;
    if (n == "select") return PsxJoypadButton::Select;
    if (n == "cross" || n == "x" || n == "b") return PsxJoypadButton::B;
    if (n == "circle" || n == "a") return PsxJoypadButton::A;
    if (n == "square" || n == "y") return PsxJoypadButton::Y;
    if (n == "triangle") return PsxJoypadButton::X;
    if (n == "up")    return PsxJoypadButton::Up;
    if (n == "down")  return PsxJoypadButton::Down;
    if (n == "left")  return PsxJoypadButton::Left;
    if (n == "right") return PsxJoypadButton::Right;
    if (n == "l" || n == "l1") return PsxJoypadButton::L;
    if (n == "r" || n == "r1") return PsxJoypadButton::R;
    return UINT_MAX;
}

} // namespace
#endif // ENABLE_PS1_RIP

int CLIPipeline::cmdPs1(int argc, char* argv[])
{
#ifndef ENABLE_PS1_RIP
    (void)argc;
    (void)argv;
    err() << "Error: PS1 runtime ripper not compiled in. Rebuild with "
             "-DENABLE_PS1_RIP=ON." << Qt::endl;
    return 1;
#else
    // ---- parse ------------------------------------------------------------
    QString action;      // "capture" | "dump-vram"
    QString isoPath;
    QString biosPath;
    QString scriptPath;
    QString outputPath;
    int frames = 600;            // default run length before capture
    int sceneSeconds = 0;        // > 0 → multi-second scene capture
    bool autoInput = false;
    bool trackedOnly = false;
    bool smooth = false;
    bool dropSlivers = false;
    bool mergeObjects = true; // #412: on by default; --no-merge-objects opts out
    bool rigidAnim = false;
    bool dedupeStrict = false;
    bool jsonOut = false;

    for (int i = 2; i < argc; ++i) {
        const QString arg(argv[i]);
        if (arg == QStringLiteral("--help") || arg == QStringLiteral("-h")) {
            cliWrite(QStringLiteral(
                "Usage:\n"
                "  qtmesh ps1 capture <iso> --bios <bios> [options] -o out.gltf\n"
                "  qtmesh ps1 dump-vram <iso> --bios <bios> [--frames N] -o vram.png\n"
                "\n"
                "Options (capture):\n"
                "  --bios <file>       PS1 BIOS (required; you supply your own)\n"
                "  --frames N          Emulate N frames before capture (default 600)\n"
                "  --scene Ns          Accumulate an N-second scene instead of one frame\n"
                "  --script <json>     Input script: [{\"frame\":60,\"button\":\"start\"}, ...]\n"
                "  --auto-input        Mash Start/Cross to get past menus (no script)\n"
                "  --tracked-only      Keep only in-core tracked+depth 3D geometry\n"
                "  --smooth            Weld verts + recompute normals\n"
                "  --drop-slivers      Remove zero-area triangles (#428 cleanup)\n"
                "  --no-merge-objects  Keep the raw per-frame sparse parts (disables the default\n"
                "                      same-object merge that unions each object's triangles\n"
                "                      across the captured frames)\n"
                "  --rigid-animation   Extract per-object rigid animation (scene capture;\n"
                "                      in-editor preview — node tracks don't export yet)\n"
                "  --dedupe-strict     Bit-exact instance dedupe\n"
                "  -o <file>           Output mesh/scene (gltf/glb/fbx/obj/…)\n"
                "  --json              Machine-readable result\n"
                "\n"
                "Requires Xvfb on Linux for the libretro core's GL context.\n"));
            return 0;
        }
        if (arg == QStringLiteral("--bios") && i + 1 < argc) { biosPath = QString::fromUtf8(argv[++i]); continue; }
        if (arg == QStringLiteral("--script") && i + 1 < argc) { scriptPath = QString::fromUtf8(argv[++i]); continue; }
        if ((arg == QStringLiteral("-o") || arg == QStringLiteral("--output")) && i + 1 < argc) {
            outputPath = QString::fromUtf8(argv[++i]); continue;
        }
        if (arg == QStringLiteral("--frames") && i + 1 < argc) { frames = QString::fromUtf8(argv[++i]).toInt(); continue; }
        if (arg == QStringLiteral("--scene") && i + 1 < argc) {
            QString s = QString::fromUtf8(argv[++i]);
            if (s.endsWith(QLatin1Char('s'), Qt::CaseInsensitive)) s.chop(1);
            sceneSeconds = s.toInt();
            continue;
        }
        if (arg == QStringLiteral("--auto-input")) { autoInput = true; continue; }
        if (arg == QStringLiteral("--tracked-only")) { trackedOnly = true; continue; }
        if (arg == QStringLiteral("--smooth")) { smooth = true; continue; }
        if (arg == QStringLiteral("--drop-slivers")) { dropSlivers = true; continue; }
        if (arg == QStringLiteral("--no-merge-objects")) { mergeObjects = false; continue; }
        if (arg == QStringLiteral("--merge-objects")) { mergeObjects = true; continue; } // now the default; kept for back-compat
        if (arg == QStringLiteral("--rigid-animation")) { rigidAnim = true; continue; }
        if (arg == QStringLiteral("--dedupe-strict")) { dedupeStrict = true; continue; }
        if (arg == QStringLiteral("--json")) { jsonOut = true; continue; }
        if (arg == QStringLiteral("--cli") || arg == QStringLiteral("--verbose")
            || arg == QStringLiteral("--no-telemetry"))
            continue;
        if (arg.startsWith(QLatin1Char('-'))) {
            err() << "Error: unknown ps1 option '" << arg << "'" << Qt::endl;
            return 2;
        }
        // positionals: first is the action, second is the ISO
        if (action.isEmpty()) { action = arg; continue; }
        if (isoPath.isEmpty()) { isoPath = arg; continue; }
    }

    if (action.isEmpty() || (action != QStringLiteral("capture") && action != QStringLiteral("dump-vram"))) {
        err() << "Error: ps1 requires an action: capture | dump-vram" << Qt::endl;
        return 2;
    }
    if (isoPath.isEmpty()) { err() << "Error: no ISO/cue supplied" << Qt::endl; return 2; }
    if (biosPath.isEmpty()) { err() << "Error: --bios <file> is required" << Qt::endl; return 2; }
    if (!QFileInfo::exists(isoPath)) { err() << "Error: ISO not found: " << isoPath << Qt::endl; return 1; }
    if (!QFileInfo::exists(biosPath)) { err() << "Error: BIOS not found: " << biosPath << Qt::endl; return 1; }
    if (action == QStringLiteral("dump-vram") && outputPath.isEmpty()) {
        err() << "Error: dump-vram requires -o <file.png>" << Qt::endl; return 2;
    }

    // ---- parse the optional input script ---------------------------------
    struct ScriptEvent { int frame; unsigned button; };
    QVector<ScriptEvent> script;
    if (!scriptPath.isEmpty()) {
        QFile sf(scriptPath);
        if (!sf.open(QIODevice::ReadOnly)) {
            err() << "Error: cannot read input script: " << scriptPath << Qt::endl; return 1;
        }
        QJsonParseError perr{};
        const QJsonDocument doc = QJsonDocument::fromJson(sf.readAll(), &perr);
        if (perr.error != QJsonParseError::NoError || !doc.isArray()) {
            err() << "Error: input script must be a JSON array of {frame, button}" << Qt::endl;
            return 1;
        }
        for (const QJsonValue& v : doc.array()) {
            const QJsonObject o = v.toObject();
            const unsigned bid = ps1ButtonId(o.value(QStringLiteral("button")).toString());
            if (bid == UINT_MAX) {
                err() << "Error: unknown button in script: "
                      << o.value(QStringLiteral("button")).toString() << Qt::endl;
                return 1;
            }
            script.append({o.value(QStringLiteral("frame")).toInt(), bid});
        }
        std::sort(script.begin(), script.end(),
                  [](const ScriptEvent& a, const ScriptEvent& b) { return a.frame < b.frame; });
    }

    SentryReporter::addBreadcrumb(QStringLiteral("ps1.rip.cli.start"),
                                  QStringLiteral("%1 iso=%2").arg(action, QFileInfo(isoPath).fileName()));

    // The reconstructor attaches captured meshes to the live Ogre scene, so we
    // need a headless SceneManager even for a file-out capture (dump-vram
    // doesn't, but initialising is cheap and harmless).
    if (!initOgreHeadless()) {
        err() << "Error: headless Ogre init failed" << Qt::endl;
        return 1;
    }

    // ---- boot -------------------------------------------------------------
    PS1RipManager* mgr = PS1RipManager::getSingleton();
    if (!mgr) { err() << "Error: could not create PS1 ripper" << Qt::endl; return 1; }
    if (!mgr->loadBios(biosPath)) { err() << "Error: BIOS load failed" << Qt::endl; return 1; }
    if (!mgr->loadIso(isoPath)) { err() << "Error: ISO load failed" << Qt::endl; return 1; }

    bool inCoreActive = false;
    QObject::connect(mgr, &PS1RipManager::inCoreHooksState, mgr,
                     [&inCoreActive](bool a) { inCoreActive = a; });
    QString sessionError;
    QObject::connect(mgr, &PS1RipManager::error, mgr,
                     [&sessionError](const QString& m) { sessionError = m; });

    if (!mgr->start()) { err() << "Error: emulator start failed" << Qt::endl; return 1; }

    // Wait for boot (bounded). sessionStarted flips isSessionActive().
    {
        QElapsedTimer boot; boot.start();
        while (!mgr->isSessionActive() && boot.elapsed() < 60000 && sessionError.isEmpty())
            ps1CliPump(50);
    }
    if (!mgr->isSessionActive()) {
        err() << "Error: emulator did not boot"
              << (sessionError.isEmpty() ? QString() : QStringLiteral(" — ") + sessionError) << Qt::endl;
        return 1;
    }
    err() << "Booted core '" << mgr->activeCoreId() << "'; in-core hooks: "
          << (inCoreActive ? "active" : "unavailable (stock core)") << Qt::endl;

    mgr->setDedupeStrict(dedupeStrict);
    {
        Ps1NormalizerSettings ns = mgr->normalizerSettings();
        ns.trackedGeometryOnly = trackedOnly;
        ns.cleanupWeldNormals = smooth;
        ns.cleanupRemoveZeroArea = dropSlivers;
        ns.mergeSameObjectParts = mergeObjects;
        ns.captureRigidAnimation = rigidAnim;
        mgr->setNormalizerSettings(ns);
    }

    // ---- run frames, applying input (script > auto-input > none) ----------
    const int totalFrames = qBound(1, frames, 20000);
    int scriptCursor = 0;
    for (int f = 0; f < totalFrames; ++f) {
        // Fire any scripted events due at this frame (30ms press pulse).
        while (scriptCursor < script.size() && script[scriptCursor].frame <= f) {
            const unsigned bid = script[scriptCursor].button;
            mgr->setJoypadPressed(0, bid, true);
            ps1CliPump(30);
            mgr->setJoypadPressed(0, bid, false);
            ++scriptCursor;
        }
        if (autoInput && script.isEmpty() && (f % 60) < 4) {
            const unsigned bid = ((f / 60) % 2 == 0) ? PsxJoypadButton::B : PsxJoypadButton::Start;
            mgr->setJoypadPressed(0, bid, true);
            ps1CliPump(16);
            mgr->setJoypadPressed(0, bid, false);
        } else {
            ps1CliPump(16); // ~one frame at 60Hz
        }
        if (!sessionError.isEmpty()) {
            err() << "Error: " << sessionError << Qt::endl;
            mgr->stop(); ps1CliPump(200);
            return 1;
        }
    }

    // ---- dump-vram action -------------------------------------------------
    if (action == QStringLiteral("dump-vram")) {
        QString pngOut; bool dumped = false;
        QMetaObject::Connection c = QObject::connect(
            mgr, &PS1RipManager::vramDumped, mgr,
            [&](const QString&, const QString& png, const QVector<uint16_t>&, const QImage&) {
                pngOut = png; dumped = true;
            });
        SentryReporter::addBreadcrumb(QStringLiteral("ps1.rip.cli.dump_vram"),
                                      QStringLiteral("frames=%1").arg(totalFrames));
        mgr->dumpVRAM();
        QElapsedTimer w; w.start();
        while (!dumped && w.elapsed() < 30000) ps1CliPump(50);
        QObject::disconnect(c);
        mgr->stop(); ps1CliPump(200);
        if (!dumped || pngOut.isEmpty()) {
            err() << "Error: VRAM dump produced no image" << Qt::endl; return 1;
        }
        // Move the dump to the requested output path.
        QFile::remove(outputPath);
        if (!QFile::copy(pngOut, outputPath)) {
            err() << "Error: could not write " << outputPath << Qt::endl; return 1;
        }
        if (jsonOut) {
            QJsonObject o{{"action", "dump-vram"}, {"output", outputPath}, {"source", pngOut}};
            cliWrite(QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)) + "\n");
        } else {
            cliWrite(QStringLiteral("VRAM dumped to %1\n").arg(outputPath));
        }
        return 0;
    }

    // ---- capture action ---------------------------------------------------
    QJsonObject built; bool done = false;
    QMetaObject::Connection c = QObject::connect(
        mgr, &PS1RipManager::meshBuilt, mgr,
        [&](const QString& id, int parts, int uniq, int inst, int verts, int tris, int matrices,
            uint32_t, bool, int inversePct, int trackedPct, int depthPct, bool slabLike,
            int primsMat, int primsTotal, PsxVramMirrorMode, const Gp0CaptureStats&) {
            built = QJsonObject{
                {"captureId", id}, {"capturedParts", parts}, {"uniqueMeshes", uniq},
                {"instances", inst}, {"vertices", verts}, {"triangles", tris},
                {"matrices", matrices}, {"trackedPercent", trackedPct},
                {"depthPercent", depthPct}, {"trustedPercent", inversePct},
                {"slabLike", slabLike}, {"primsWithMatrix", primsMat}, {"primsTotal", primsTotal}};
            done = true;
        });

    if (sceneSeconds > 0)
        mgr->captureScene(sceneSeconds);
    else {
        mgr->armCapture(true);
        ps1CliPump(200);
        mgr->captureFrame();
    }

    {
        const int budget = 30000 + sceneSeconds * 1000;
        QElapsedTimer w; w.start();
        while (!done && w.elapsed() < budget && sessionError.isEmpty()) ps1CliPump(50);
    }
    QObject::disconnect(c);

    if (!done) {
        err() << "Error: capture produced no mesh"
              << (sessionError.isEmpty() ? QString() : QStringLiteral(" — ") + sessionError) << Qt::endl;
        mgr->stop(); ps1CliPump(200);
        return 1;
    }

    // ---- export the reconstructed scene -----------------------------------
    int exportRc = 0;
    if (!outputPath.isEmpty()) {
        const int ok = MeshImporterExporter::sceneExporter(outputPath);
        if (ok != 0) {
            err() << "Error: scene export failed (" << outputPath << ")" << Qt::endl;
            exportRc = 1;
        } else {
            built["output"] = outputPath;
        }
    }

    SentryReporter::addBreadcrumb(
        QStringLiteral("ps1.rip.cli.capture"),
        QStringLiteral("tris=%1 tracked=%2%%").arg(built.value("triangles").toInt())
            .arg(built.value("trackedPercent").toInt()));

    mgr->stop();
    ps1CliPump(200);

    if (jsonOut) {
        cliWrite(QString::fromUtf8(QJsonDocument(built).toJson(QJsonDocument::Compact)) + "\n");
    } else {
        cliWrite(QStringLiteral("Captured: %1 tris, %2 verts, %3 meshes, %4%% tracked%5\n")
                     .arg(built.value("triangles").toInt())
                     .arg(built.value("vertices").toInt())
                     .arg(built.value("uniqueMeshes").toInt())
                     .arg(built.value("trackedPercent").toInt())
                     .arg(outputPath.isEmpty() ? QString()
                                               : QStringLiteral(" → ") + outputPath));
    }
    return exportRc;
#endif // ENABLE_PS1_RIP
}

// ---------------------------------------------------------------------------
// qtmesh lattice — lattice (free-form) deformation
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// SceneOps (epic #623, Slice G): `qtmesh submesh`
// ---------------------------------------------------------------------------
int CLIPipeline::cmdSubmesh(int argc, char* argv[])
{
    QString inputPath, outputPath, targetPath, splitBy, material, facesArg;
    QString joinArg, moveArg, splitArg, removeArg;
    bool list = false, jsonOutput = false;

    auto need = [&](int& i, const char* flag) -> const char* {
        if (i + 1 >= argc) {
            err() << "Error: " << flag << " requires a value." << Qt::endl;
            return nullptr;
        }
        return argv[++i];
    };
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == "submesh" || arg == "--cli") continue;
        if (arg == "--list") { list = true; continue; }
        if (arg == "--json") { jsonOutput = true; continue; }
        struct Opt { const char* name; QString* dst; };
        const Opt opts[] = {
            {"-o", &outputPath}, {"--output", &outputPath}, {"--to", &targetPath},
            {"--by", &splitBy}, {"--material", &material}, {"--faces", &facesArg},
            {"--join", &joinArg}, {"--move", &moveArg}, {"--split", &splitArg},
            {"--remove", &removeArg},
        };
        bool matched = false;
        for (const Opt& o : opts) {
            if (arg == o.name) {
                const char* v = need(i, o.name);
                if (!v) return 2;
                *o.dst = QString::fromLocal8Bit(v);
                matched = true;
                break;
            }
        }
        if (matched) continue;
        if (arg.startsWith('-')) {
            err() << "Error: unknown option " << arg << Qt::endl;
            return 2;
        }
        if (inputPath.isEmpty()) inputPath = arg;
    }

    const int ops = int(!joinArg.isEmpty()) + int(!moveArg.isEmpty())
                  + int(!splitArg.isEmpty()) + int(!removeArg.isEmpty());
    if (inputPath.isEmpty() || (!list && ops != 1)) {
        err() << "Usage: qtmesh submesh <file> --list [--json]\n"
                 "       qtmesh submesh <file> --join 0,1,2 [--material M] -o out\n"
                 "       qtmesh submesh <file> --split <i> --by material|selection|connected "
                 "[--faces 1,2,3] -o out\n"
                 "       qtmesh submesh <file> --remove <i> -o out\n"
                 "       qtmesh submesh <file> --move <i> --to <target mesh> -o out "
                 "(writes the TARGET with the submesh added)\n";
        return 2;
    }
    if (!list && outputPath.isEmpty()) {
        err() << "Error: -o <output> is required." << Qt::endl;
        return 2;
    }
    if (!moveArg.isEmpty() && targetPath.isEmpty()) {
        err() << "Error: --move needs --to <target mesh file>." << Qt::endl;
        return 2;
    }
    const QFileInfo fi(inputPath);
    if (!fi.exists()) { err() << "Error: file not found: " << inputPath << Qt::endl; return 1; }
    if (!targetPath.isEmpty() && !QFileInfo::exists(targetPath)) {
        err() << "Error: file not found: " << targetPath << Qt::endl;
        return 1;
    }
    auto parseList = [](const QString& s, std::vector<int>* out) {
        for (const QString& p : s.split(',', Qt::SkipEmptyParts)) {
            bool ok = false;
            const int v = p.trimmed().toInt(&ok);
            if (!ok || v < 0) return false;
            out->push_back(v);
        }
        return !out->empty();
    };
    auto parseOne = [](const QString& s, int* out) {
        bool ok = false;
        *out = s.toInt(&ok);
        return ok && *out >= 0;
    };

    if (!initOgreHeadless()) return 1;
    SentryReporter::addBreadcrumb(QStringLiteral("mesh.submesh.cli"),
                                  QStringLiteral("op=%1").arg(list ? "list" : "edit"));

    auto firstNewEntity = [](const std::vector<Ogre::Entity*>& before) -> Ogre::Entity* {
        for (Ogre::Entity* e : Manager::getSingleton()->getEntities())
            if (e && e->getMovableType() == "Entity"
                && std::find(before.begin(), before.end(), e) == before.end())
                return e;
        return nullptr;
    };
    auto snapshot = []() {
        std::vector<Ogre::Entity*> v;
        for (Ogre::Entity* e : Manager::getSingleton()->getEntities())
            if (e && e->getMovableType() == "Entity") v.push_back(e);
        return v;
    };

    MeshImporterExporter::importer({fi.absoluteFilePath()});
    Ogre::Entity* entity = firstNewEntity({});
    if (!entity) { err() << "Error: failed to load " << inputPath << Qt::endl; return 1; }

    if (list) {
        QJsonArray subs;
        const auto& map = entity->getMesh()->getSubMeshNameMap();
        for (unsigned i = 0; i < entity->getNumSubEntities(); ++i) {
            QString name;
            for (const auto& kv : map) if (kv.second == i) name = QString::fromStdString(kv.first);
            subs.append(QJsonObject{{"index", static_cast<int>(i)}, {"name", name},
                {"material", QString::fromStdString(entity->getSubEntity(i)->getMaterialName())}});
        }
        if (jsonOutput) {
            cliWrite(QString::fromUtf8(QJsonDocument(QJsonObject{{"submeshes", subs}})
                                           .toJson(QJsonDocument::Compact)) + "\n");
        } else {
            for (const QJsonValue& v : subs) {
                const QJsonObject o = v.toObject();
                cliWrite(QString("%1\t%2\t%3\n").arg(o["index"].toInt()).arg(o["name"].toString(),
                                                                              o["material"].toString()));
            }
        }
        return 0;
    }

    SceneOps::Plan plan;
    Ogre::Entity* outEntity = entity;
    if (!joinArg.isEmpty()) {
        std::vector<int> idx;
        if (!parseList(joinArg, &idx)) { err() << "Error: --join needs indices like 0,1,2." << Qt::endl; return 2; }
        plan = SceneOps::planJoin(entity, idx, material.toStdString());
    } else if (!removeArg.isEmpty()) {
        int idx = 0;
        if (!parseOne(removeArg, &idx)) { err() << "Error: --remove needs a submesh index." << Qt::endl; return 2; }
        plan = SceneOps::planRemove(entity, idx);
    } else if (!splitArg.isEmpty()) {
        int idx = 0;
        if (!parseOne(splitArg, &idx)) { err() << "Error: --split needs a submesh index." << Qt::endl; return 2; }
        if (splitBy == "connected" || splitBy == "component") {
            plan = SceneOps::planSplitByComponent(entity, idx);
        } else if (splitBy == "material") {
            plan = SceneOps::planSplitByMaterial(entity, idx);
        } else if (splitBy == "selection") {
            std::vector<int> faces;
            if (!parseList(facesArg, &faces)) {
                err() << "Error: --by selection needs --faces 1,2,3 (face indices of that submesh)." << Qt::endl;
                return 2;
            }
            plan = SceneOps::planSplitBySelection(entity, idx,
                                                   std::vector<uint32_t>(faces.begin(), faces.end()));
        } else {
            err() << "Error: --by must be material, selection or connected." << Qt::endl;
            return 2;
        }
    } else {
        int idx = 0;
        if (!parseOne(moveArg, &idx)) { err() << "Error: --move needs a submesh index." << Qt::endl; return 2; }
        const std::vector<Ogre::Entity*> before = snapshot();
        MeshImporterExporter::importer({QFileInfo(targetPath).absoluteFilePath()});
        Ogre::Entity* target = firstNewEntity(before);
        if (!target) { err() << "Error: failed to load " << targetPath << Qt::endl; return 1; }
        plan = SceneOps::planMove(entity, idx, target);
        outEntity = target;
    }
    if (!plan.ok) {
        err() << "Error: " << plan.error << Qt::endl;
        return 1;
    }
    const std::string outName = outEntity->getName();
    if (!SceneOps::applyPlan(plan)) {
        err() << "Error: could not apply the edit." << Qt::endl;
        return 1;
    }
    Ogre::Entity* result = SceneOps::findEntity(outName);
    if (!result || !result->getParentSceneNode()) { err() << "Error: edit lost the entity." << Qt::endl; return 1; }
    if (MeshImporterExporter::exporter(result->getParentSceneNode(),
                                       QFileInfo(outputPath).absoluteFilePath(),
                                       formatForExtension(outputPath)) != 0) {
        err() << "Error: export failed for " << outputPath << Qt::endl;
        return 1;
    }
    if (jsonOutput) {
        cliWrite(QString::fromUtf8(QJsonDocument(QJsonObject{
            {"output", QFileInfo(outputPath).fileName()},
            {"submeshes", static_cast<int>(result->getMesh()->getNumSubMeshes())}})
            .toJson(QJsonDocument::Compact)) + "\n");
    } else {
        cliWrite(QString("Wrote %1 (%2 submeshes)\n").arg(QFileInfo(outputPath).fileName())
                     .arg(result->getMesh()->getNumSubMeshes()));
    }
    return 0;
}

int CLIPipeline::cmdWrap(int argc, char* argv[])
{
    // wrap <source> --target <target> -o <out> [--landmarks f.json] [--stiffness-steps N] [--no-rigid-align] [--json]
    QString srcPath, tgtPath, outputPath, landmarksPath;
    int steps = 6;
    double endStiffness = 0.5;
    bool rigid = true, jsonOutput = false;
    auto usage = [&]() {
        err() << "Usage: qtmesh wrap <source> --target <target mesh> -o <out> [--landmarks pairs.json]" << Qt::endl;
        err() << "                   [--stiffness-steps N] [--final-stiffness S] [--no-rigid-align] [--json]" << Qt::endl;
        err() << "--final-stiffness (default 0.5): raise (e.g. 5-20) to keep layered meshes (shirt under vest) from collapsing." << Qt::endl;
        err() << "Deforms <source> onto the target surface keeping its topology, UVs and skin weights." << Qt::endl;
        err() << "Landmarks: [{\"source\": vertexIndex, \"target\": [x,y,z]}, ...] (target in world space)." << Qt::endl;
        return 2;
    };
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == "wrap" || arg == "--cli" || arg == "--verbose" || arg == "--no-telemetry") continue;
        auto next = [&](QString& dst) { if (i + 1 >= argc) { err() << "Error: " << arg << " needs a value." << Qt::endl; return false; } dst = QString::fromLocal8Bit(argv[++i]); return true; };
        if (arg == "--json") jsonOutput = true;
        else if (arg == "--no-rigid-align") rigid = false;
        else if (arg == "--target") { if (!next(tgtPath)) return 2; }
        else if (arg == "-o" || arg == "--output") { if (!next(outputPath)) return 2; }
        else if (arg == "--landmarks") { if (!next(landmarksPath)) return 2; }
        else if (arg == "--final-stiffness") {
            QString v; if (!next(v)) return 2;
            bool ok = false; endStiffness = v.toDouble(&ok);
            if (!ok || endStiffness < 0.1 || endStiffness > 50) { err() << "Error: --final-stiffness must be 0.1..50." << Qt::endl; return 2; }
        }
        else if (arg == "--stiffness-steps") {
            QString v; if (!next(v)) return 2;
            bool ok = false; steps = v.toInt(&ok);
            if (!ok || steps < 1 || steps > 20) { err() << "Error: --stiffness-steps must be 1..20." << Qt::endl; return 2; }
        }
        else if (arg.startsWith('-')) { err() << "Error: unknown option " << arg << Qt::endl; return usage(); }
        else if (srcPath.isEmpty()) srcPath = arg;
        else { err() << "Error: unexpected argument " << arg << Qt::endl; return usage(); }
    }
    if (srcPath.isEmpty() || tgtPath.isEmpty() || outputPath.isEmpty()) return usage();
    MeshWrap::Options opts;
    opts.stiffnessSteps = steps;
    opts.endStiffness = endStiffness;
    opts.rigidAlign = rigid;
    if (!landmarksPath.isEmpty()) {
        QFile f(landmarksPath);
        if (!f.open(QIODevice::ReadOnly)) { err() << "Error: cannot read " << landmarksPath << Qt::endl; return 1; }
        std::string e;
        if (!MeshWrap::parseLandmarksJson(f.readAll().toStdString(), opts.landmarks, e)) { err() << "Error: " << QString::fromStdString(e) << Qt::endl; return 2; }
    }
    for (const QString& p : {srcPath, tgtPath})
        if (!QFileInfo::exists(p)) { err() << "Error: file not found: " << p << Qt::endl; return 1; }
    if (!initOgreHeadless()) return 1;

    auto importOne = [&](const QString& path) -> Ogre::Entity* {
        std::set<Ogre::Entity*> before;
        for (Ogre::Entity* e : Manager::getSingleton()->getEntities())
            if (e && e->getMovableType() == "Entity") before.insert(e);
        MeshImporterExporter::importer({QFileInfo(path).absoluteFilePath()});
        for (Ogre::Entity* e : Manager::getSingleton()->getEntities())
            if (e && e->getMovableType() == "Entity" && e->getMesh() && !before.count(e)) return e;
        return nullptr;
    };
    Ogre::Entity* src = importOne(srcPath);
    if (!src) { err() << "Error: failed to load " << srcPath << Qt::endl; return 1; }
    Ogre::Entity* tgt = importOne(tgtPath);
    if (!tgt) { err() << "Error: failed to load " << tgtPath << Qt::endl; return 1; }

    MeshWrapScene::Report rep;
    QString e;
    if (!MeshWrapScene::wrapEntity(src, tgt, opts, /*undoable=*/false, &rep, &e)) { err() << "Error: " << e << Qt::endl; return 1; }

    // The target was only a reference: leave it out of the exported scene.
    if (Ogre::SceneNode* tn = tgt->getParentSceneNode()) tn->setVisible(false);
    Ogre::SceneNode* node = src->getParentSceneNode();
    if (!node || MeshImporterExporter::exporter(node, QFileInfo(outputPath).absoluteFilePath(), formatForExtension(outputPath)) != 0) {
        err() << "Error: export failed for " << outputPath << Qt::endl;
        return 1;
    }
    if (jsonOutput) {
        QJsonObject root;
        root["source"] = QFileInfo(srcPath).fileName(); root["target"] = QFileInfo(tgtPath).fileName();
        root["output"] = QFileInfo(outputPath).absoluteFilePath();
        root["vertices"] = rep.vertices; root["weldedVertices"] = rep.weldedVertices; root["divergedVertices"] = rep.divergedVertices;
        root["meanResidualPct"] = rep.meanResidualPct; root["maxResidualPct"] = rep.maxResidualPct;
        cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
    } else {
        cliWrite(QString("Wrapped %1 onto %2 (%3 verts, mean residual %4%, max %5%) → %6\n")
                     .arg(QFileInfo(srcPath).fileName(), QFileInfo(tgtPath).fileName()).arg(rep.vertices)
                     .arg(rep.meanResidualPct, 0, 'f', 3).arg(rep.maxResidualPct, 0, 'f', 3).arg(outputPath));
    }
    return 0;
}

int CLIPipeline::cmdVariants(int argc, char* argv[])
{
    // variants <model> -o <pattern> [--count N] [--strength S] [--seed N] [--steps N] [--resolution N]
    //                  [--keep-topology] [--no-smooth] [--no-refine] [--json]
    QString inputPath, outputPath, regionSpec, condPath;
    MeshVariants::Options mo;
    bool keepTopology = false, jsonOutput = false, guidanceSet = false;
    auto usage = [&]() {
        err() << "Usage: qtmesh variants <model> -o <out.glb|out_%02d.glb> [--count N] [--strength 0.3..0.7]" << Qt::endl;
        err() << "                       [--seed N] [--steps N] [--resolution N] [--keep-topology]" << Qt::endl;
        err() << "                       [--no-smooth] [--no-refine] [--region SPEC] [--region-margin F] [--json]" << Qt::endl;
        err() << "Generates N variations of an existing mesh (TripoSG VAE encode + partial re-noise + flow)." << Qt::endl;
        err() << "--image ref.png [--guidance G] steers the result with a picture (a render or photo of what you want, seen from" << Qt::endl;
        err() << "the subject's front; use --faces +z for a subject that faces +Z, e.g. Mixamo/glTF, default -z)." << Qt::endl;
        err() << "--region limits the edit to part of the mesh (localized edit): SPEC is minx,miny,minz,maxx,maxy,maxz in the" << Qt::endl;
        err() << "mesh's own coordinates, or top|bottom|left|right|front|back[:fraction] (e.g. top:0.25 = the head of a figure)." << Qt::endl;
        err() << "--keep-topology wraps the ORIGINAL mesh onto each variant: same UVs, skin weights and rig." << Qt::endl;
        return 2;
    };
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == "variants" || arg == "--cli" || arg == "--verbose" || arg == "--no-telemetry") continue;
        auto next = [&](QString& dst) { if (i + 1 >= argc) { err() << "Error: " << arg << " needs a value." << Qt::endl; return false; } dst = QString::fromLocal8Bit(argv[++i]); return true; };
        QString v;
        bool ok = true;
        if (arg == "--json") jsonOutput = true;
        else if (arg == "--keep-topology") keepTopology = true;
        else if (arg == "--no-smooth") mo.smooth = false;
        else if (arg == "--no-refine") mo.refine = false;
        else if (arg == "--region") { if (!next(regionSpec)) return 2; }
        else if (arg == "--image") { if (!next(condPath)) return 2; }
        else if (arg == "--guidance") { if (!next(v)) return 2; mo.guidance = v.toFloat(&ok); guidanceSet = true; if (!ok || mo.guidance < 0.f || mo.guidance > 20.f) { err() << "Error: --guidance must be 0..20." << Qt::endl; return 2; } }
        else if (arg == "--faces") { if (!next(v)) return 2; if (v != "+z" && v != "-z") { err() << "Error: --faces must be +z or -z." << Qt::endl; return 2; } mo.facesPlusZ = (v == "+z"); }
        else if (arg == "--region-margin") { if (!next(v)) return 2; mo.regionMargin = v.toFloat(&ok); if (!ok || mo.regionMargin < 0.f || mo.regionMargin > 1.f) { err() << "Error: --region-margin must be 0..1." << Qt::endl; return 2; } }
        else if (arg == "-o" || arg == "--output") { if (!next(outputPath)) return 2; }
        else if (arg == "--count") { if (!next(v)) return 2; mo.count = v.toInt(&ok); if (!ok || mo.count < 1 || mo.count > 64) { err() << "Error: --count must be 1..64." << Qt::endl; return 2; } }
        else if (arg == "--strength") { if (!next(v)) return 2; mo.strength = v.toFloat(&ok); if (!ok || !(mo.strength > 0.f && mo.strength <= 1.f)) { err() << "Error: --strength must be in (0, 1]." << Qt::endl; return 2; } }
        else if (arg == "--seed") { if (!next(v)) return 2; mo.seed = v.toUInt(&ok); if (!ok) { err() << "Error: bad --seed." << Qt::endl; return 2; } }
        else if (arg == "--steps") { if (!next(v)) return 2; mo.steps = v.toInt(&ok); if (!ok || mo.steps < 2 || mo.steps > 200) { err() << "Error: --steps must be 2..200." << Qt::endl; return 2; } }
        else if (arg == "--resolution") { if (!next(v)) return 2; mo.resolution = v.toInt(&ok); if (!ok || mo.resolution < 32 || mo.resolution > 512) { err() << "Error: --resolution must be 32..512." << Qt::endl; return 2; } }
        else if (arg.startsWith('-')) { err() << "Error: unknown option " << arg << Qt::endl; return usage(); }
        else if (inputPath.isEmpty()) inputPath = arg;
        else { err() << "Error: unexpected argument " << arg << Qt::endl; return usage(); }
    }
    if (inputPath.isEmpty() || outputPath.isEmpty()) return usage();
    if (!QFileInfo::exists(inputPath)) { err() << "Error: file not found: " << inputPath << Qt::endl; return 1; }
    if (!MeshGenPredictor::isAvailable()) { err() << "Error: variants need an ONNX build (rebuild with -DENABLE_ONNX=ON)." << Qt::endl; return 1; }

    // Output naming: a printf pattern, or <stem>_NN.<ext>. The pattern is user input handed to snprintf:
    // accept exactly one integer conversion (%% is a literal percent) before any model work.
    const bool usePattern = turntableUsesFrameSequencePattern(outputPath);
    if (usePattern) {
        QString patternError;
        if (!validateTurntableSequencePattern(outputPath, &patternError)) { err() << "Error: " << patternError << Qt::endl; return 2; }
    }
    const QFileInfo outInfo(outputPath);
    auto pathFor = [&](int k) {
        if (usePattern) return QString::asprintf(outputPath.toLocal8Bit().constData(), k + 1);
        if (mo.count == 1) return outputPath;
        return outInfo.absolutePath() + "/" + outInfo.completeBaseName() + QString::asprintf("_%02d.", k + 1) + outInfo.suffix();
    };

    if (!initOgreHeadless()) return 1;
    MeshImporterExporter::importer({QFileInfo(inputPath).absoluteFilePath()});
    Ogre::Entity* entity = nullptr;
    for (Ogre::Entity* e : Manager::getSingleton()->getEntities())
        if (e && e->getMovableType() == "Entity" && e->getMesh()) { entity = e; break; }
    if (!entity) { err() << "Error: failed to load " << inputPath << Qt::endl; return 1; }

    MeshWrapScene::Job job;
    QString e;
    if (!MeshWrapScene::prepareSource(entity, job, &e)) { err() << "Error: " << e << Qt::endl; return 1; }
    std::vector<int> srcIdx = job.srcF;
    if (!regionSpec.isEmpty()) {
        // prepareSource reads WORLD space; the region is given in the mesh's own (world) coordinates.
        const QString re = MeshVariants::parseRegion(regionSpec, job.srcV, mo.regionBox);
        if (!re.isEmpty()) { err() << "Error: " << re << Qt::endl; return 2; }
    }

    SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.variants"),
        QStringLiteral("CLI count=%1 strength=%2 keepTopology=%3").arg(mo.count).arg(mo.strength).arg(keepTopology));

    if (!TripoSGPredictor::encoderPresent()) TripoSGPredictor::ensureEncoderBlocking();
    if (!TripoSGPredictor::modelsPresent(false)) TripoSGPredictor::ensureModelBlocking(false);

    QImage cond;
    if (!condPath.isEmpty()) {
        cond = QImage(condPath);
        if (cond.isNull()) { err() << "Error: cannot read --image " << condPath << Qt::endl; return 1; }
        if (!guidanceSet) mo.guidance = 7.0f;   // an explicit --guidance 0 is kept (image conditioning without CFG)
    }
    QJsonArray written;
    int lastVariant = -1;
    const QString genErr = MeshVariants::generate(
        job.srcV, srcIdx, mo, cond,
        [&](int k, MeshGenPredictor::Result&& r) {
            const QString outPath = QFileInfo(pathFor(k)).absoluteFilePath();
            const QString fmt = formatForExtension(outPath);
            QString we;
            if (keepTopology) {
                std::vector<int> vi(r.indices.begin(), r.indices.end());
                MeshWrapScene::Job j = job;
                j.tgtV = r.positions; j.tgtF = std::move(vi);
                MeshWrap::Options wo;
                const MeshWrap::Result wr = MeshWrapScene::compute(j, wo);
                MeshWrapScene::Report rep;
                if (!MeshWrapScene::commit(entity, j, wr, /*undoable=*/false, &rep, &we)) { err() << "Error: wrap failed: " << we << Qt::endl; return false; }
                Ogre::SceneNode* node = entity->getParentSceneNode();
                const int rc = node ? MeshImporterExporter::exporter(node, outPath, fmt) : 1;
                MeshWrapScene::restore(entity, job, &we);
                if (rc != 0) { err() << "Error: export failed for " << outPath << Qt::endl; return false; }
            } else {
                // The builder turns generations 180 degrees about Y; hand it the positions pre-turned so
                // the variant lands where the source is (and at the source's size: nodeScale 1).
                for (size_t v = 0; v + 2 < r.positions.size(); v += 3) { r.positions[v] = -r.positions[v]; r.positions[v+2] = -r.positions[v+2]; }
                r.bakeTripoSROrientation = false;
                r.nodeScale = 1.0f;
                MeshGenBuilder::BuildOptions bo;
                bo.textureDir = QFileInfo(outPath).absolutePath();
                Ogre::SceneNode* node = MeshGenBuilder::buildSceneNode(r, QStringLiteral("qtmesh_variant"), bo);
                if (!node || MeshImporterExporter::exporter(node, outPath, fmt) != 0) { err() << "Error: export failed for " << outPath << Qt::endl; return false; }
            }
            written.append(outPath);
            if (jsonOutput) err() << "Variant " << (k + 1) << "/" << mo.count << " -> " << outPath << Qt::endl;   // keep stdout parseable
            else cliWrite(QString("Variant %1/%2 -> %3\n").arg(k + 1).arg(mo.count).arg(outPath));
            return true;
        },
        [&](int k, int n, MeshGenPredictor::Stage, int done, int total) {
            if (k != lastVariant && total > 1) { lastVariant = k; err() << "variant " << (k + 1) << "/" << n << "..." << Qt::endl; }
            Q_UNUSED(done);
            return true;
        });
    if (!genErr.isEmpty()) { err() << "Error: " << genErr << Qt::endl; return 1; }
    if (jsonOutput) {
        QJsonObject root;
        root["input"] = QFileInfo(inputPath).fileName();
        root["count"] = mo.count; root["strength"] = double(mo.strength); root["seed"] = qint64(mo.seed);
        root["keepTopology"] = keepTopology; root["outputs"] = written;
        cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
    }
    return 0;
}

int CLIPipeline::cmdEnhance(int argc, char* argv[])
{
    // enhance <model> -o <out.glb> [--image ref.png] [--seed N] [--steps N] [--guidance G] [--resolution N]
    //                [--smooth] [--no-refine] [--save-reference ref.png] [--json]
    QString inputPath, outputPath, imagePath, saveRef;
    MeshVariants::EnhanceOptions eo;
    bool jsonOutput = false;
    auto usage = [&]() {
        err() << "Usage: qtmesh enhance <model> -o <out.glb> [--image ref.png] [--seed N] [--steps N] [--guidance G]" << Qt::endl;
        err() << "                      [--resolution N] [--smooth] [--no-refine] [--faces +z|-z] [--save-reference ref.png] [--json]" << Qt::endl;
        err() << "Adds surface detail to a coarse mesh (DetailGen3D, MIT). The reference image is a photo of the subject" << Qt::endl;
        err() << "(isolated, seen from the same side as the mesh front); without --image a front render of the mesh is used." << Qt::endl;
        err() << "Different --seed values give different detail." << Qt::endl;
        return 2;
    };
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == "enhance" || arg == "--cli" || arg == "--verbose" || arg == "--no-telemetry") continue;
        auto next = [&](QString& dst) { if (i + 1 >= argc) { err() << "Error: " << arg << " needs a value." << Qt::endl; return false; } dst = QString::fromLocal8Bit(argv[++i]); return true; };
        QString v;
        bool ok = true;
        if (arg == "--json") jsonOutput = true;
        else if (arg == "--smooth") eo.smooth = true;
        else if (arg == "--faces") { if (!next(v)) return 2; if (v != "+z" && v != "-z") { err() << "Error: --faces must be +z or -z." << Qt::endl; return 2; } eo.facesPlusZ = (v == "+z"); }
        else if (arg == "--no-refine") eo.refine = false;
        else if (arg == "-o" || arg == "--output") { if (!next(outputPath)) return 2; }
        else if (arg == "--image") { if (!next(imagePath)) return 2; }
        else if (arg == "--save-reference") { if (!next(saveRef)) return 2; }
        else if (arg == "--seed") { if (!next(v)) return 2; eo.seed = v.toUInt(&ok); if (!ok) { err() << "Error: bad --seed." << Qt::endl; return 2; } }
        else if (arg == "--steps") { if (!next(v)) return 2; eo.steps = v.toInt(&ok); if (!ok || eo.steps < 1 || eo.steps > 100) { err() << "Error: --steps must be 1..100." << Qt::endl; return 2; } }
        else if (arg == "--guidance") { if (!next(v)) return 2; eo.guidance = v.toFloat(&ok); if (!ok || eo.guidance < 0.f || eo.guidance > 20.f) { err() << "Error: --guidance must be 0..20." << Qt::endl; return 2; } }
        else if (arg == "--resolution") { if (!next(v)) return 2; eo.resolution = v.toInt(&ok); if (!ok || eo.resolution < 64 || eo.resolution > 512) { err() << "Error: --resolution must be 64..512." << Qt::endl; return 2; } }
        else if (arg.startsWith('-')) { err() << "Error: unknown option " << arg << Qt::endl; return usage(); }
        else if (inputPath.isEmpty()) inputPath = arg;
        else { err() << "Error: unexpected argument " << arg << Qt::endl; return usage(); }
    }
    if (inputPath.isEmpty() || outputPath.isEmpty()) return usage();
    if (!QFileInfo::exists(inputPath)) { err() << "Error: file not found: " << inputPath << Qt::endl; return 1; }
    if (!imagePath.isEmpty() && !QFileInfo::exists(imagePath)) { err() << "Error: image not found: " << imagePath << Qt::endl; return 1; }
    if (!MeshGenPredictor::isAvailable()) { err() << "Error: enhance needs an ONNX build (rebuild with -DENABLE_ONNX=ON)." << Qt::endl; return 1; }

    if (!initOgreHeadless()) return 1;
    MeshImporterExporter::importer({QFileInfo(inputPath).absoluteFilePath()});
    Ogre::Entity* entity = nullptr;
    for (Ogre::Entity* e : Manager::getSingleton()->getEntities())
        if (e && e->getMovableType() == "Entity" && e->getMesh()) { entity = e; break; }
    if (!entity) { err() << "Error: failed to load " << inputPath << Qt::endl; return 1; }

    MeshWrapScene::Job job;
    QString e;
    if (!MeshWrapScene::prepareSource(entity, job, &e)) { err() << "Error: " << e << Qt::endl; return 1; }

    QImage ref;
    if (!imagePath.isEmpty()) ref = QImage(imagePath);
    else ref = MeshWrapScene::renderFrontView(entity, 512, &e, eo.facesPlusZ);
    if (ref.isNull()) { err() << "Error: no reference image (" << (e.isEmpty() ? QStringLiteral("could not load it") : e) << ")." << Qt::endl; return 1; }
    if (!saveRef.isEmpty() && !ref.save(saveRef)) { err() << "Error: cannot write --save-reference " << saveRef << Qt::endl; return 1; }

    SentryReporter::addBreadcrumb(QStringLiteral("ai.assist.enhance"),
        QStringLiteral("CLI steps=%1 guidance=%2 image=%3").arg(eo.steps).arg(eo.guidance).arg(!imagePath.isEmpty()));

    if (!TripoSGPredictor::detailModelsPresent()) TripoSGPredictor::ensureDetailModelsBlocking();
    MeshGenPredictor::Result r;
    int lastStage = -1;
    const QString genErr = MeshVariants::enhance(job.srcV, job.srcF, eo, ref, r,
        [&](int, int, MeshGenPredictor::Stage st, int, int) {
            if (int(st) != lastStage) { lastStage = int(st); err() << "stage " << lastStage << "..." << Qt::endl; }
            return true;
        });
    if (!genErr.isEmpty()) { err() << "Error: " << genErr << Qt::endl; return 1; }

    const QString outPath = QFileInfo(outputPath).absoluteFilePath();
    for (size_t v = 0; v + 2 < r.positions.size(); v += 3) { r.positions[v] = -r.positions[v]; r.positions[v+2] = -r.positions[v+2]; }
    r.bakeTripoSROrientation = false;
    r.nodeScale = 1.0f;
    MeshGenBuilder::BuildOptions bo;
    bo.textureDir = QFileInfo(outPath).absolutePath();
    Ogre::SceneNode* node = MeshGenBuilder::buildSceneNode(r, QStringLiteral("qtmesh_enhanced"), bo);
    if (!node || MeshImporterExporter::exporter(node, outPath, formatForExtension(outPath)) != 0) {
        err() << "Error: export failed for " << outPath << Qt::endl; return 1;
    }
    if (jsonOutput) err() << "Enhanced -> " << outPath << " (" << r.triangleCount << " triangles)" << Qt::endl;   // keep stdout parseable
    else cliWrite(QString("Enhanced -> %1 (%2 triangles)\n").arg(outPath).arg(r.triangleCount));
    if (jsonOutput) {
        QJsonObject root;
        root["input"] = QFileInfo(inputPath).fileName();
        root["output"] = outPath; root["triangles"] = int(r.triangleCount); root["seed"] = qint64(eo.seed);
        root["steps"] = eo.steps; root["guidance"] = double(eo.guidance); root["referenceImage"] = imagePath.isEmpty() ? "render" : "photo";
        cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
    }
    return 0;
}

int CLIPipeline::cmdLattice(int argc, char* argv[])
{
    // Parse: lattice <mesh> --apply <lattice.json> -o <out> [--json]
    //        lattice <mesh> --info [--resolution nx,ny,nz] [--interpolation m] [--json]
    //        lattice --info <lattice.json> [--json]
    QString inputPath, latticePath, outputPath;
    bool info = false, jsonOutput = false;
    int res[3] = {3, 3, 3};
    Lattice::Interpolation interp = Lattice::Interpolation::Smooth;

    auto usage = [&]() {
        err() << "Usage: qtmesh lattice <mesh> --apply <lattice.json> -o <out> [--json]" << Qt::endl;
        err() << "       qtmesh lattice <mesh> --info [--resolution nx,ny,nz] [--interpolation linear|smooth|bezier] [--json]" << Qt::endl;
        err() << "       qtmesh lattice --info <lattice.json> [--json]" << Qt::endl;
        err() << "The lattice JSON (qtmesh-lattice-v1) is what the GUI's Lattice Deform section saves with" << Qt::endl;
        err() << "'Save Lattice…' and what MCP lattice_get returns; its box is in MESH-LOCAL space." << Qt::endl;
        return 2;
    };

    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == "lattice" || arg == "--cli") continue;
        if (arg == "--json") { jsonOutput = true; continue; }
        if (arg == "--info") { info = true; continue; }
        if (arg == "--apply") {
            if (i + 1 >= argc) { err() << "Error: --apply requires a lattice JSON path." << Qt::endl; return 2; }
            latticePath = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg == "-o" || arg == "--output") {
            if (i + 1 >= argc) { err() << "Error: -o requires an output path." << Qt::endl; return 2; }
            outputPath = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg == "--resolution") {
            if (i + 1 >= argc) { err() << "Error: --resolution requires nx,ny,nz." << Qt::endl; return 2; }
            const QStringList parts = QString::fromLocal8Bit(argv[++i]).split(',');
            bool ok = parts.size() == 3;
            for (int a = 0; ok && a < 3; ++a) { res[a] = parts[a].trimmed().toInt(&ok); }
            if (!ok || res[0] < 2 || res[1] < 2 || res[2] < 2 || res[0] > 16 || res[1] > 16 || res[2] > 16) {
                err() << "Error: --resolution must be nx,ny,nz with each in 2..16." << Qt::endl; return 2;
            }
            continue;
        }
        if (arg == "--interpolation") {
            if (i + 1 >= argc || !Lattice::interpolationFromId(QString::fromLocal8Bit(argv[i + 1]), interp)) {
                err() << "Error: --interpolation must be linear, smooth or bezier." << Qt::endl; return 2;
            }
            ++i;
            continue;
        }
        if (arg.startsWith('-')) { err() << "Error: unknown option " << arg << Qt::endl; return usage(); }
        if (inputPath.isEmpty()) inputPath = arg;
        else { err() << "Error: unexpected argument " << arg << Qt::endl; return usage(); }
    }
    if (inputPath.isEmpty()) return usage();

    auto readLattice = [&](const QString& path, Lattice::Grid& grid) -> bool {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) { err() << "Error: cannot read " << path << Qt::endl; return false; }
        QJsonParseError perr{};
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &perr);
        if (perr.error != QJsonParseError::NoError || !doc.isObject()) {
            err() << "Error: " << path << " is not a lattice JSON document (" << perr.errorString() << ")" << Qt::endl;
            return false;
        }
        QString e;
        if (!Lattice::Grid::fromJson(doc.object(), grid, &e)) { err() << "Error: " << e << Qt::endl; return false; }
        return true;
    };
    auto describe = [&](const Lattice::Grid& g, const QString& source) {
        if (jsonOutput) {
            QJsonObject root = g.toJson();
            root["source"] = source;
            root["atRest"] = g.isAtRest();
            cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
            return;
        }
        int moved = 0;
        for (int k = 0; k < g.nz; ++k) for (int j = 0; j < g.ny; ++j) for (int i = 0; i < g.nx; ++i)
            if (g.points[static_cast<size_t>(g.index(i, j, k))].squaredDistance(g.restPoint(i, j, k)) > 1e-12f) ++moved;
        cliWrite(QString("Lattice: %1\n  resolution:    %2 x %3 x %4 (%5 control points, %6 displaced)\n"
                         "  interpolation: %7\n  box origin:    %8 %9 %10\n  box size:      %11 %12 %13\n")
                     .arg(source).arg(g.nx).arg(g.ny).arg(g.nz).arg(g.pointCount()).arg(moved)
                     .arg(Lattice::interpolationId(g.interpolation))
                     .arg(g.origin.x).arg(g.origin.y).arg(g.origin.z).arg(g.size.x).arg(g.size.y).arg(g.size.z));
    };

    // `lattice --info <lattice.json>`: describe a saved lattice, no mesh needed.
    if (info && inputPath.endsWith(".json", Qt::CaseInsensitive)) {
        Lattice::Grid g;
        if (!readLattice(inputPath, g)) return 1;
        describe(g, QFileInfo(inputPath).fileName());
        return 0;
    }
    if (!info && latticePath.isEmpty()) { err() << "Error: --apply <lattice.json> or --info is required." << Qt::endl; return usage(); }
    if (!info && outputPath.isEmpty()) { err() << "Error: --apply requires -o <output mesh>." << Qt::endl; return 2; }

    const QFileInfo fi(inputPath);
    if (!fi.exists()) { err() << "Error: file not found: " << inputPath << Qt::endl; return 1; }
    if (!initOgreHeadless()) return 1;

    MeshImporterExporter::importer({fi.absoluteFilePath()});
    Ogre::Entity* entity = nullptr;
    for (Ogre::Entity* e : Manager::getSingleton()->getEntities())
        if (e && e->getMovableType() == "Entity" && e->getMesh()) { entity = e; break; }
    if (!entity) { err() << "Error: failed to load " << inputPath << Qt::endl; return 1; }

    if (info) {
        // The REST lattice boxing the mesh — the same grid the GUI's Add Lattice
        // builds — as a starting point for scripted edits.
        EditableMesh mesh;
        if (!mesh.loadFromEntity(entity)) { err() << "Error: could not read vertex data." << Qt::endl; return 1; }
        Lattice::Grid g = Lattice::Grid::fromBounds(mesh.calculateBounds(), res[0], res[1], res[2]);
        g.interpolation = interp;
        describe(g, fi.fileName());
        return 0;
    }

    Lattice::Grid grid;
    if (!readLattice(latticePath, grid)) return 1;
    if (grid.isAtRest()) err() << "Warning: the lattice is at rest — the mesh is written unchanged." << Qt::endl;

    SentryReporter::addBreadcrumb(QStringLiteral("mesh.lattice.apply"),
                                  QStringLiteral("CLI %1x%2x%3 %4").arg(grid.nx).arg(grid.ny).arg(grid.nz)
                                      .arg(Lattice::interpolationId(grid.interpolation)));
    QString e;
    if (!LatticeController::deformEntityWithGrid(entity, grid, &e)) { err() << "Error: " << e << Qt::endl; return 1; }

    Ogre::SceneNode* node = entity->getParentSceneNode();
    const QString fmt = formatForExtension(outputPath);
    if (!node || MeshImporterExporter::exporter(node, QFileInfo(outputPath).absoluteFilePath(), fmt) != 0) {
        err() << "Error: export failed for " << outputPath << Qt::endl;
        return 1;
    }
    if (jsonOutput) {
        QJsonObject root;
        root["input"] = fi.fileName();
        root["output"] = QFileInfo(outputPath).absoluteFilePath();
        root["lattice"] = QFileInfo(latticePath).fileName();
        root["resolution"] = QJsonArray{grid.nx, grid.ny, grid.nz};
        root["interpolation"] = Lattice::interpolationId(grid.interpolation);
        cliWrite(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)));
    } else {
        cliWrite(QString("Applied lattice %1 (%2x%3x%4, %5) to %6 → %7\n")
                     .arg(QFileInfo(latticePath).fileName()).arg(grid.nx).arg(grid.ny).arg(grid.nz)
                     .arg(Lattice::interpolationId(grid.interpolation)).arg(fi.fileName()).arg(outputPath));
    }
    return 0;
}
