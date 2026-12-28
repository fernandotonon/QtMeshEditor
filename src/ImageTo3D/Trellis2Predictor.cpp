#include "Trellis2Predictor.h"

#include "BackgroundRemover.h"
#include "PillowResample.h"
#include "Trellis2Bake.h"
#include "Trellis2Interchange.h"
#include "ShapeGuide.h"
#include "MeshVariants.h"

#include <QCoreApplication>
#include <QThread>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>
#include <QTemporaryDir>
#include "AppStorage.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <optional>

namespace {

// ---- one generation at a time (process-wide) -------------------------------
// A TRELLIS.2/Pixal3D run holds ~3-11 GB resident for minutes. Two concurrent
// runs on a shared-memory Mac push the machine into sustained swap while the
// GPU is saturated: a real session was captured with TWO trellis-cli processes
// alive at once (3.2 GB + 4.3 GB, both blocked in Metal) at
// ThermalPressureLevelHeavy, immediately before watchdogd restarted the
// graphical session for a missed check-in. Nothing downstream serialises
// these: the GUI runs generation on a worker thread, and CLI/MCP can be
// driven concurrently, so the guard lives here at the single shared funnel.
//
// Deliberately an atomic flag rather than a mutex: a second request must be
// REFUSED with a message the user can act on, not silently queued behind a
// multi-minute run that looks like a hang.
std::atomic<bool> g_generationActive{false};

class GenerationSlot {
public:
    GenerationSlot()
        : m_acquired(!g_generationActive.exchange(true)) {}
    ~GenerationSlot() { if (m_acquired) g_generationActive.store(false); }
    GenerationSlot(const GenerationSlot&) = delete;
    GenerationSlot& operator=(const GenerationSlot&) = delete;
    bool acquired() const { return m_acquired; }
private:
    bool m_acquired;
};

constexpr const char* kEnvDirVar     = "QTMESH_TRELLIS2_ENV";
constexpr const char* kEnvPythonVar  = "QTMESH_TRELLIS2_PYTHON";
constexpr const char* kDirSettingsKey    = "ai/trellis2Env";
constexpr const char* kPythonSettingsKey = "ai/trellis2Python";
constexpr const char* kEnvCliVar        = "QTMESH_TRELLIS2_CLI";
constexpr const char* kEnvCliModelsVar  = "QTMESH_TRELLIS2_CLI_MODELS";
constexpr const char* kCliSettingsKey       = "ai/trellis2Cli";
constexpr const char* kCliModelsSettingsKey = "ai/trellis2CliModels";

QJsonObject runtimeManifest(const QString& dir)
{
    QFile f(QDir(dir).filePath(QStringLiteral("runtime.json")));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    return doc.isObject() ? doc.object() : QJsonObject{};
}

MeshGenPredictor::Result failResult(const QString& message)
{
    MeshGenPredictor::Result r;
    r.error = message;
    return r;
}

QString collapseTrellisCliStderr(const QByteArray& errBuf)
{
    QString detail = QString::fromLocal8Bit(errBuf).trimmed();
    // Keep the FRONT, not the tail. trellis-cli prints its reason first and
    // then dumps ~2 KB of usage text, so tailing the buffer threw away the
    // only informative line and surfaced boilerplate ("--gss F --gsh F
    // guidance strengths …") as the error — an unreadable report that says
    // nothing about what went wrong.
    //
    // The usage block is pure noise once we have the reason, so cut it at the
    // "usage:" banner when trellis-cli emitted one.
    const int usageAt = detail.indexOf(QLatin1String("usage:"));
    if (usageAt > 0)
        detail = detail.left(usageAt).trimmed();
    detail.replace(QLatin1Char('\n'), QLatin1Char(' '));
    while (detail.contains(QLatin1String("  ")))
        detail.replace(QLatin1String("  "), QLatin1String(" "));
    if (detail.size() > 400)
        detail = detail.left(399) + QStringLiteral("…");
    return detail;
}

// Flattened exit/crash reporting — keeps cpp:S134 nesting under the limit
// inside Trellis2Predictor::predict's large control-flow tree.
MeshGenPredictor::Result failFromTrellisCliProcess(const QProcess& proc,
                                                   const QByteArray& errBuf)
{
    // 127 = dynamic linker "command/library not found" on Linux — the
    // classic symptom when packaging ships trellis-cli without libggml*.
    if (proc.exitCode() == 127)
        return failResult(QStringLiteral(
            "trellis2: trellis-cli failed to load (exit 127 — usually a "
            "missing libggml shared library next to the bundled binary). "
            "Reinstall a build that ships the self-contained trellis.cpp "
            "runtime."));

    const QString detail = collapseTrellisCliStderr(errBuf);
    // QProcess does not expose the terminating signal on CrashExit — do not
    // infer SIGILL from exitCode 4/132 (undefined / platform-specific).
    if (proc.exitStatus() == QProcess::CrashExit) {
        if (detail.isEmpty())
            return failResult(QStringLiteral(
                "trellis2: trellis-cli crashed (status %1) — if this is an "
                "illegal-instruction fault, update to a portable trellis.cpp "
                "build (AVX without FMA/AVX2).")
                                  .arg(proc.exitCode()));
        return failResult(QStringLiteral(
            "trellis2: trellis-cli crashed (status %1): %2 — if this is an "
            "illegal-instruction fault, update to a portable trellis.cpp "
            "build (AVX without FMA/AVX2).")
                              .arg(proc.exitCode())
                              .arg(detail));
    }

    if (detail.isEmpty())
        return failResult(QStringLiteral(
            "trellis2: trellis-cli exited with code %1.")
                              .arg(proc.exitCode()));
    return failResult(QStringLiteral(
        "trellis2: trellis-cli exited with code %1: %2")
                          .arg(proc.exitCode())
                          .arg(detail));
}

} // namespace

Trellis2Predictor::Options::Options() = default;

bool Trellis2Predictor::isAvailable()
{
    return true;   // no ONNX requirement; the runtime probe is what gates it
}

QString Trellis2Predictor::runtimeDir()
{
    QString dir = qEnvironmentVariable(kEnvDirVar);
    if (dir.isEmpty())
        dir = QSettings().value(QLatin1String(kDirSettingsKey)).toString();
    if (dir.isEmpty()) {
        const QString base = AppStorage::persistentRoot();
        dir = QDir(base).filePath(QStringLiteral("trellis2"));
    }
    return QDir(dir).exists() ? dir : QString();
}

QString Trellis2Predictor::resolvePython(const QString& dir)
{
    QString py = qEnvironmentVariable(kEnvPythonVar);
    if (py.isEmpty())
        py = QSettings().value(QLatin1String(kPythonSettingsKey)).toString();
    if (!py.isEmpty())
        return QFileInfo::exists(py) ? py : QString();
    if (dir.isEmpty())
        return {};
    const QJsonObject manifest = runtimeManifest(dir);
    py = manifest.value(QStringLiteral("python")).toString();
    if (!py.isEmpty() && QFileInfo::exists(py))
        return py;
#ifdef Q_OS_WIN
    py = QDir(dir).filePath(QStringLiteral("env/Scripts/python.exe"));
#else
    py = QDir(dir).filePath(QStringLiteral("env/bin/python"));
#endif
    return QFileInfo::exists(py) ? py : QString();
}

QString Trellis2Predictor::pythonPath()
{
    return resolvePython(runtimeDir());
}

QString Trellis2Predictor::generateScriptPath()
{
    const QString dir = runtimeDir();
    if (dir.isEmpty())
        return {};
    const QJsonObject manifest = runtimeManifest(dir);
    QString gen = manifest.value(QStringLiteral("generate")).toString();
    if (!gen.isEmpty() && QFileInfo::exists(gen))
        return gen;
    gen = QDir(dir).filePath(QStringLiteral("generate.py"));
    return QFileInfo::exists(gen) ? gen : QString();
}

QString Trellis2Predictor::trellisCliPath()
{
    QString cli = qEnvironmentVariable(kEnvCliVar);
    if (cli.isEmpty())
        cli = QSettings().value(QLatin1String(kCliSettingsKey)).toString();
    if (!cli.isEmpty())
        return QFileInfo::exists(cli) ? cli : QString();
    // Bundled runtime: builds with ENABLE_TRELLIS_CPP ship trellis-cli next
    // to the editor binary (macOS: inside Contents/MacOS), so a fresh
    // install needs no runtime setup — only the AI Model Settings weights.
    // Probe BOTH the application dir and the dir of the RESOLVED executable:
    // the Homebrew install launches through a /opt/homebrew/bin symlink,
    // where applicationDirPath() is the symlink's directory while the
    // bundled runtime sits beside the real binary inside the .app (the same
    // trap main.cpp's fixBundlePathsForSymlinkLaunch documents for Qt
    // plugins — and CLI mode returns before that workaround even runs).
    if (QCoreApplication::instance()) {
        const QString exeName =
#ifdef Q_OS_WIN
            QStringLiteral("trellis-cli.exe");
#else
            QStringLiteral("trellis-cli");
#endif
        QStringList dirs{QCoreApplication::applicationDirPath()};
        const QString realExe =
            QFileInfo(QCoreApplication::applicationFilePath())
                .canonicalFilePath();
        if (!realExe.isEmpty())
            dirs << QFileInfo(realExe).absolutePath();
        for (const QString& d : dirs) {
            const QString bundled = QDir(d).filePath(exeName);
            if (QFileInfo::exists(bundled))
                return bundled;
        }
    }
    return QStandardPaths::findExecutable(QStringLiteral("trellis-cli"));
}

QString Trellis2Predictor::trellisCliModelsDir()
{
    QString dir = qEnvironmentVariable(kEnvCliModelsVar);
    if (dir.isEmpty())
        dir = QSettings().value(QLatin1String(kCliModelsSettingsKey)).toString();
    // An EXPLICIT dir (env var / QSettings) is authoritative — returned as-is
    // so error messages point at what the user configured. The IMPLICIT
    // candidates below are only accepted when they actually hold the
    // required model set: a bare/partial <cli>/models directory must not
    // shadow weights downloaded through AI Model Settings.
    if (!dir.isEmpty())
        return QDir(dir).exists() ? dir : QString();

    const auto hasRequiredGgufs = [](const QString& d) {
        const QDir q(d);
        return q.exists(QStringLiteral("ss_flow.gguf"))
            && q.exists(QStringLiteral("shape_flow_512.gguf"))
            && q.exists(QStringLiteral("tex_flow_512.gguf"))
            && q.exists(QStringLiteral("shape_dec.gguf"))
            && q.exists(QStringLiteral("tex_dec.gguf"))
            && q.exists(QStringLiteral("ss_dec.gguf"))
            && q.exists(QStringLiteral("dinov3.gguf"));
    };

    const QString cli = trellisCliPath();
    if (!cli.isEmpty()) {
        const QString sibling = QDir(QFileInfo(cli).absolutePath())
                                    .filePath(QStringLiteral("models"));
        if (hasRequiredGgufs(sibling))
            return sibling;
    }
    // AI Model Settings download location (AIModelCatalog "trellis2-gguf"):
    // models fetched from the Settings dialog land here, so a user who
    // pre-downloaded them only has to install/point at the trellis-cli
    // binary.
    const QString catalogDir =
        QDir(AppStorage::aiModelsRoot()).filePath(QStringLiteral("trellis2"));
    if (QDir(catalogDir).exists())
        return catalogDir;
    return QString();
}

bool Trellis2Predictor::trellisCliAvailable()
{
    const QString cli = trellisCliPath();
    const QString models = trellisCliModelsDir();
    if (cli.isEmpty() || models.isEmpty())
        return false;
    // Minimum 512-pipeline set (the cascade models are optional extras).
    const QDir d(models);
    return d.exists(QStringLiteral("ss_flow.gguf"))
        && d.exists(QStringLiteral("shape_flow_512.gguf"))
        && d.exists(QStringLiteral("tex_flow_512.gguf"))
        && d.exists(QStringLiteral("shape_dec.gguf"))
        && d.exists(QStringLiteral("tex_dec.gguf"))
        && d.exists(QStringLiteral("ss_dec.gguf"))
        && d.exists(QStringLiteral("dinov3.gguf"));
}

Trellis2Predictor::RuntimeKind Trellis2Predictor::runtimeKind()
{
    // trellis.cpp preferred: no Python, quantized weights, Metal/Vulkan/CUDA.
    if (trellisCliAvailable())
        return RuntimeKind::TrellisCpp;
    if (!pythonPath().isEmpty() && !generateScriptPath().isEmpty())
        return RuntimeKind::PythonSidecar;
    return RuntimeKind::None;
}

bool Trellis2Predictor::runtimeAvailable()
{
    return runtimeKind() != RuntimeKind::None;
}

QString Trellis2Predictor::runtimeDescription()
{
    switch (runtimeKind()) {
    case RuntimeKind::TrellisCpp:
        return QStringLiteral("TRELLIS.2 runtime: trellis.cpp (%1, models %2)")
            .arg(trellisCliPath(), trellisCliModelsDir());
    case RuntimeKind::PythonSidecar:
        return QStringLiteral("TRELLIS.2 runtime: Python sidecar (%1)")
            .arg(runtimeDir());
    case RuntimeKind::None:
        break;
    }
    // With a bundled trellis-cli (ENABLE_TRELLIS_CPP builds) the only
    // missing piece is the weights — say exactly that instead of asking the
    // user to install a runtime they already have.
    if (!trellisCliPath().isEmpty())
        return QStringLiteral(
            "TRELLIS.2 models not downloaded yet. Open AI Model Settings → "
            "QtMesh Editor Models and download 'TRELLIS.2 (trellis.cpp)' "
            "(plus 'TRELLIS.2 cascade' for the Balanced/High presets).");
    return QStringLiteral(
        "TRELLIS.2 runtime not installed. Either build trellis.cpp and point "
        "QTMESH_TRELLIS2_CLI / QSettings ai/trellis2Cli at trellis-cli (with "
        "its GGUF models next to it), or run `python3 ai/trellis2/install.py` "
        "(Linux + NVIDIA GPU) for the Python sidecar. See docs/TRELLIS2.md.");
}

MeshGenPredictor::Result Trellis2Predictor::predict(
    const QImage& image,
    const Options& opts,
    const MeshGenPredictor::ProgressFn& progress)
{
    using Stage = MeshGenPredictor::Stage;
    if (image.isNull())
        return failResult(QStringLiteral("trellis2: input image is null."));
    RuntimeKind kind = runtimeKind();
    // --mock is a Python-sidecar feature (synthetic generation for GPU-less
    // plumbing tests) — route mock runs there even when trellis.cpp is found,
    // and NEVER silently fall through to a real multi-minute generation when
    // the sidecar isn't there to serve the mock.
    const bool mockRun =
        opts.mock || qEnvironmentVariableIsSet("QTMESH_TRELLIS2_MOCK");
    if (mockRun && kind != RuntimeKind::None) {
        if (!pythonPath().isEmpty() && !generateScriptPath().isEmpty())
            kind = RuntimeKind::PythonSidecar;
        else if (kind == RuntimeKind::TrellisCpp)
            return failResult(QStringLiteral(
                "trellis2: mock generation needs the Python sidecar "
                "(ai/trellis2/generate.py + a python with numpy/Pillow) — "
                "refusing to run a real trellis.cpp generation for a mock "
                "request."));
    }
    // The QTMESH_TRELLIS2_IMPORT re-bake seam (Phase 9) skips inference
    // entirely — it must work with NO runtime installed.
    const QString importPath = qEnvironmentVariable("QTMESH_TRELLIS2_IMPORT");
    if (kind == RuntimeKind::None && importPath.isEmpty())
        return failResult(runtimeDescription());

    // --tex-res is a trellis-cli option; the Python sidecar
    // (ai/trellis2/generate.py) has no equivalent argument, so on that runtime
    // the request could only be silently dropped and the caller would get the
    // sidecar's default volume with no indication why. Refuse instead, in the
    // same spirit as the mock check above: a clear error beats a run that
    // quietly ignored what was asked for.
    //
    // Scoped to a REAL generation: the import seam above re-bakes a saved
    // .qtm3d and never reaches either runtime, so it never reads
    // texVolumeRes — rejecting there would fail a call the flag cannot
    // affect, and would contradict "must work with NO runtime installed".
    // Pixal3D is a trellis.cpp-only family: every Pixal3D argument is passed
    // in the TrellisCpp branch, and the Python sidecar has no --model switch.
    // Silently running plain TRELLIS.2 here would report a SUCCESSFUL Pixal3D
    // generation after minutes of work that used the wrong weights, which is
    // far worse than refusing — the whole reason to pick this backend is that
    // it differs.
    if (opts.pixal3d && kind == RuntimeKind::PythonSidecar
        && importPath.isEmpty()) {
        return failResult(QStringLiteral(
            "trellis2: the pixal3d backend needs the trellis.cpp runtime "
            "(trellis-cli); the Python sidecar has no Pixal3D support and "
            "would silently run ordinary TRELLIS.2. Install trellis-cli, or "
            "choose the trellis2 backend."));
    }
    if ((opts.texVolumeRes == 512 || opts.texVolumeRes == 1024)
        && kind == RuntimeKind::PythonSidecar && importPath.isEmpty()) {
        return failResult(QStringLiteral(
            "trellis2: --tex-res is only supported by the trellis.cpp runtime; "
            "the Python sidecar has no texture-volume-resolution option. "
            "Drop --tex-res (or install trellis-cli) and re-run."));
    }

    // Refuse a SECOND concurrent generation. Held for the whole call (RAII, so
    // every early return and any exception releases it) and taken only after
    // the cheap argument/runtime validation above, so an invalid request still
    // gets its specific error rather than a spurious "already running".
    //
    // The import seam re-bakes a saved .qtm3d without running inference, so it
    // is cheap and stays exempt.
    // std::optional so the import path never even takes the slot (a
    // constructed slot would acquire it and then block a real generation).
    std::optional<GenerationSlot> slot;
    if (importPath.isEmpty())
        slot.emplace();
    if (slot && !slot->acquired()) {
        return failResult(QStringLiteral(
            "trellis2: a generation is already running. Each run holds several "
            "GB for minutes, and two at once drive the machine into swap — "
            "wait for the current one to finish (or cancel it) and re-run."));
    }

    auto report = [&progress](Stage s, int done, int total) -> bool {
        return !progress || progress(s, done, total);
    };

    // ---- 1. alpha matte (QtMeshEditor-side background removal) --------------
    // TRELLIS.2's preprocess uses a supplied alpha channel directly and never
    // touches its rembg model on such input — which is exactly how the
    // non-commercial briaai/RMBG-2.0 stays unused (docs/trellis2-dependencies.md).
    QImage subject = image;
    const bool inputHasMatte = [&image]() {
        if (!image.hasAlphaChannel())
            return false;
        const QImage a = image.convertToFormat(QImage::Format_RGBA8888);
        for (int y = 0; y < a.height(); ++y) {
            const uchar* line = a.constScanLine(y);
            for (int x = 0; x < a.width(); ++x)
                if (line[x * 4 + 3] != 255)
                    return true;
        }
        return false;
    }();
    QString warning;
    QString guideNote;
    const bool guideWanted = opts.guideIndices.size() >= 3 && opts.guidePositions.size() >= 9;
    // Localized edit (#853): the guide mesh is the source, the region is what changes.
    const bool editing = guideWanted && !opts.editRegion.trimmed().isEmpty();
    ShapeGuide::GridPlacement editPlacement;
    if (editing && kind != RuntimeKind::TrellisCpp)
        return failResult(QStringLiteral("trellis2: localized edit needs the trellis.cpp runtime."));
    bool matteReady = inputHasMatte;
    if (!inputHasMatte && opts.removeBackground && !mockRun) {
        if (!report(Stage::Encode, 0, 1))
            return failResult(QStringLiteral("cancelled"));
        if (BackgroundRemover::isAvailable()) {
            // ensureModelBlocking spins a nested QEventLoop — only safe on the
            // main thread. On a worker (the GUI controller's std::thread) the
            // model must have been ensured up front; here we just read it.
            const bool onMainThread =
                QCoreApplication::instance()
                && QThread::currentThread()
                       == QCoreApplication::instance()->thread();
            // #1016: resolve the model FOR THE REQUESTED TIER. Using the
            // default (Fast) path here while asking BackgroundRemover for Best
            // fed a 1024² tensor into U²-Net's fixed 320² graph: inference
            // threw, the matte silently failed, and TRELLIS.2 reconstructed the
            // backdrop as a flat slab behind the subject.
            BackgroundRemover::Quality usedQ = opts.mattingQuality;
            QString model;
            if (onMainThread) {
                model = BackgroundRemover::resolveModelBlocking(
                    opts.mattingQuality, &usedQ);
            } else {
                // A worker thread cannot spin ensureModelBlocking's nested
                // event loop, so only read what is already on disk — and fall
                // back to Fast when the requested tier is not cached, rather
                // than handing back a path for the wrong model.
                if (BackgroundRemover::modelPresent(opts.mattingQuality)) {
                    model = BackgroundRemover::modelPath(opts.mattingQuality);
                } else if (BackgroundRemover::modelPresent(
                               BackgroundRemover::Quality::Fast)) {
                    model = BackgroundRemover::modelPath(
                        BackgroundRemover::Quality::Fast);
                    usedQ = BackgroundRemover::Quality::Fast;
                }
            }
            BackgroundRemover::Options bg;
            bg.keepAlpha = true;
            bg.quality = usedQ;   // #1016: MUST match the model actually loaded
            const BackgroundRemover::Result cut =
                BackgroundRemover::removeBackgroundWithFallback(subject, model, bg);
            if (cut.ok) {
                subject = cut.image;
                matteReady = true;
                // #1016: say which matting model ran. Without this the tier
                // bug was invisible — a failed matte just looked like a mesh
                // with a backdrop slab, with nothing in the log to explain it.
                fprintf(stderr, "[trellis2] matte: %s\n",
                        cut.qualityUsed == BackgroundRemover::Quality::Best
                            ? "BiRefNet 1024" : "U2Net 320");
            } else {
                fprintf(stderr, "[trellis2] matte FAILED (%s) — the whole frame "
                        "is treated as foreground; the background will be "
                        "reconstructed as geometry\n", qPrintable(cut.error));
                warning = QStringLiteral(
                    "background removal unavailable (%1); the whole frame is "
                    "treated as foreground.").arg(cut.error);
            }
        } else {
            warning = QStringLiteral(
                "built without ENABLE_ONNX — no U²-Net background removal; "
                "the whole frame is treated as foreground.");
        }
    }

    // ---- 1b. upstream input preparation (TRELLIS.2 only) ----------------------
    // Microsoft's preprocess_image shrinks the input to a 1024 px long side
    // with Pillow's LANCZOS before cropping. The res-1024 texture flow reacts
    // to that resample: measured over seeds 1-6 on a navy-suit character, this
    // (plus the tight crop below) took the mean suit metallic from 0.69 to
    // 0.48 and gave fully clean seeds where the full-res input gave none.
    // PillowResample is bit-exact with Pillow; skipped when the image already
    // fits (the premultiply round trip would still alter it). Pixal3D was not
    // measured, so it keeps the previous input. trellis.cpp only: the Python
    // sidecar runs upstream's preprocess_image itself, and it decides whether
    // the input carries a matte from the image it receives — a resample could
    // round a barely-translucent alpha up to opaque and make it refuse the input.
    if (!opts.pixal3d && kind == RuntimeKind::TrellisCpp) {
        const QSize fit = PillowResample::fitLongSide(subject.size());
        if (fit != subject.size()) {
            const QImage scaled = PillowResample::resizeLikePillow(subject, fit);
            if (!scaled.isNull())
                subject = scaled;
        }
    }

    // ---- 2. sidecar process --------------------------------------------------
    QTemporaryDir tmp;
    if (!tmp.isValid())
        return failResult(QStringLiteral("trellis2: cannot create temp dir."));
    const QString inputPng = QDir(tmp.path()).filePath(QStringLiteral("input.png"));
    const QString outQtm3d = QDir(tmp.path()).filePath(QStringLiteral("out.qtm3d"));
    if (!subject.save(inputPng, "PNG"))
        return failResult(QStringLiteral("trellis2: cannot write temp input image."));

    Trellis2Interchange::Data srcData;
    QString pythonQtm3dPath;   // set by the Python flavor (for the source copy)

    // Phase 9 hook + long-run test seam: QTMESH_TRELLIS2_IMPORT=<file.qtm3d>
    // skips inference entirely and re-runs the native pipeline (game-ready +
    // bake) on a previously preserved generation — re-bake textures /
    // re-target LODs without paying the model again.
    if (!importPath.isEmpty()) {
        Trellis2Interchange::ReadResult rr = Trellis2Interchange::read(importPath);
        if (!rr.ok)
            return failResult(QStringLiteral(
                "trellis2: cannot import preserved source %1: %2")
                                  .arg(importPath, rr.error));
        srcData = std::move(rr.data);
        pythonQtm3dPath = importPath;   // re-preserve by copying, if asked
    } else if (kind == RuntimeKind::TrellisCpp) {
    // trellis.cpp flavor (#966): run trellis-cli with --dump-post so it emits
    // the RAW decoded mesh + sparse PBR volume and exits before its own
    // remesh/UV/bake — QtMeshEditor keeps the whole asset pipeline (game-ready
    // simplify + native texture bake), exactly like the Python flavor.
    const QString cli = trellisCliPath();
    const QString models = trellisCliModelsDir();
    const QString outDump =
        QDir(tmp.path()).filePath(QStringLiteral("out.trellisraw"));
    int res = 1024;
    const QString presetName = opts.preset.toLower();
    if (presetName == QLatin1String("fast"))
        res = 512;
    else if (presetName == QLatin1String("high"))
        res = 1536;
    if (editing) {
        res = 512;   // the edit runs on the light structure path
        if (!QFileInfo::exists(QDir(models).filePath(QStringLiteral("shape_enc.gguf"))))
            return failResult(QStringLiteral(
                "trellis2: localized edit needs shape_enc.gguf (the shape encoder) in %1. Convert it from "
                "microsoft/TRELLIS.2-4B with the trellis.cpp tools/convert.py (shape_enc) and place it there.")
                                  .arg(models));
    }
    QString models2 = models;
    // Flow-weight filename prefix, mirroring trellis-cli's own
    // `FP = pix ? "/pixal3d_" : "/"` (src/trellis_cli.cpp): the two families
    // share one directory and differ only in the flow/naf filenames.
    const QString flowPrefix = opts.pixal3d ? QStringLiteral("pixal3d_")
                                            : QString();
    const auto hasCascade = [&flowPrefix](const QString& d) {
        // BOTH cascade files, always — launching trellis-cli at 1024/1536
        // with only one of them (e.g. a cancelled two-file download) fails
        // mid-run instead of falling back.
        //
        // Family-aware: checking the UNPREFIXED names for a Pixal3D run
        // downgraded a correctly-installed Pixal3D setup to --res 512, and
        // Pixal3D has no 512 texture flow, so the "high quality" default
        // silently produced an UNTEXTURED mesh unless the user also happened
        // to install the unrelated TRELLIS.2 cascade card.
        const QDir q(d);
        return q.exists(flowPrefix + QStringLiteral("shape_flow_1024.gguf"))
            && q.exists(flowPrefix + QStringLiteral("tex_flow_1024.gguf"));
    };
    if (res > 512 && !hasCascade(models2)) {
        // The resolved dir (often the trellis-cli sibling with the 512 set)
        // has no cascade weights — but the AI Model Settings download
        // location may. The cascade card downloads ONLY the two 1024 files,
        // so the common layout is base set beside trellis-cli + cascade in
        // the catalog dir: merge them into a temp dir of links (copies when
        // linking fails) so trellis-cli sees one complete set. When the
        // catalog holds everything, it is used directly.
        const QString catalogDir =
            QDir(AppStorage::aiModelsRoot()).filePath(QStringLiteral("trellis2"));
        // Decoders + DINOv3 are SHARED byte-for-byte between the families and
        // stay unprefixed; only the flow weights carry the prefix. Pixal3D has
        // no tex_flow_512 at all, so it is not part of its base set.
        static const char* kShared[] = {
            "shape_dec.gguf", "tex_dec.gguf", "ss_dec.gguf", "dinov3.gguf"};
        const QStringList flows =
            opts.pixal3d
                ? QStringList{QStringLiteral("pixal3d_ss_flow.gguf"),
                              QStringLiteral("pixal3d_shape_flow_512.gguf")}
                : QStringList{QStringLiteral("ss_flow.gguf"),
                              QStringLiteral("shape_flow_512.gguf"),
                              QStringLiteral("tex_flow_512.gguf")};
        const auto hasBase = [&](const QString& d) {
            const QDir q(d);
            for (const char* f : kShared)
                if (!q.exists(QLatin1String(f)))
                    return false;
            for (const QString& f : flows)
                if (!q.exists(f))
                    return false;
            return true;
        };
        if (hasCascade(catalogDir)) {
            if (hasBase(catalogDir)) {
                models2 = catalogDir;
            } else if (hasBase(models2)) {
                const QString merged =
                    QDir(tmp.path()).filePath(QStringLiteral("models"));
                QDir().mkpath(merged);
                bool mergedOk = true;
                const auto place = [&](const QString& srcDir, const QString& f) {
                    const QString src = QDir(srcDir).filePath(f);
                    const QString dst = QDir(merged).filePath(f);
                    if (QFile::link(src, dst) || QFile::copy(src, dst))
                        return true;
                    mergedOk = false;
                    return false;
                };
                for (const char* f : kShared)
                    place(models2, QLatin1String(f));
                for (const QString& f : flows)
                    place(models2, f);
                // Prefixed for Pixal3D, bare for TRELLIS.2 — same rule as
                // hasCascade, so a merged dir matches what trellis-cli loads.
                place(catalogDir, flowPrefix + QStringLiteral("shape_flow_1024.gguf"));
                place(catalogDir, flowPrefix + QStringLiteral("tex_flow_1024.gguf"));
                // Pixal3D's shape/texture stages also read the NAF upsampler
                // unless --no-naf; a merged dir without it would fail mid-run.
                if (opts.pixal3d && !opts.noNaf) {
                    const QString naf = QStringLiteral("pixal3d_naf.gguf");
                    if (QDir(models2).exists(naf))      place(models2, naf);
                    else if (QDir(catalogDir).exists(naf)) place(catalogDir, naf);
                }
                if (mergedOk)
                    models2 = merged;
            }
        }
        if (!hasCascade(models2)) {
            if (!warning.isEmpty())
                warning += QStringLiteral(" ");
            // Pixal3D ships NO res-512 texture flow, so its fallback is
            // geometry-only — say so, or a caller reads the successful
            // result as a textured generation that merely lost fine detail.
            warning += QStringLiteral(
                "the '%1' preset needs the 1024-cascade weights, which are "
                "not installed — using the 512 pipeline (thin structures may "
                "be lost%2). Download '%3' in AI Model Settings to enable it.")
                .arg(presetName,
                     opts.pixal3d
                         ? QStringLiteral(", and Pixal3D has no 512 texture "
                                          "flow, so this run is GEOMETRY ONLY")
                         : QString(),
                     opts.pixal3d ? QStringLiteral("Pixal3D")
                                  : QStringLiteral("TRELLIS.2 cascade"));
            res = 512;
        }
    }
    QStringList args{QStringLiteral("--image"),     inputPng,
                     QStringLiteral("--dump-post"), outDump,
                     QStringLiteral("--models"),    models2,
                     QStringLiteral("--res"),       QString::number(res),
                     QStringLiteral("--seed"),      QString::number(opts.seed)};
    // Texture-volume resolution. 0 leaves trellis-cli on its own default; a
    // simple prop (a box, a mat) does not need the larger volume, and the
    // smaller one is markedly faster.
    if (opts.texVolumeRes == 512 || opts.texVolumeRes == 1024)
        args << QStringLiteral("--tex-res")
             << QString::number(opts.texVolumeRes);
    // Upstream crops to the subject bbox with no margin; trellis-cli's
    // default is x1.10. See step 1b for the measurement.
    if (!opts.pixal3d)
        args << QStringLiteral("--crop-margin") << QStringLiteral("1.0");
    if (opts.pixal3d) {
        // Same runtime, same model directory — only the flow weights differ
        // (trellis-cli prefixes them with `pixal3d_`; the decoders are shared).
        args << QStringLiteral("--model") << QStringLiteral("pixal3d");
        // Only pass a FOV when the caller set one: trellis-cli's default is
        // 49.13, the value Pixal3D was trained with, and guessing here would
        // silently mis-place the projection camera.
        if (opts.fovDeg > 0.0f)
            args << QStringLiteral("--fov") << QString::number(opts.fovDeg);
        if (opts.noNaf)
            args << QStringLiteral("--no-naf");
    }
    // Shape guide: start the sparse-structure flow from the guide's latent
    // (the --ss-control flag of the trellis.cpp fork pinned in cmake/TrellisCpp.cmake). A guide that cannot be encoded
    // is reported and the generation continues unguided.
    bool guideControlUsed = false;
    if (editing) {
        // The guide mesh is the source being edited. trellis-cli normalises it as
        // (v - centre) * s, then (x, y, z) -> (x, -z, y); the shape-guide grid is
        // (-X, Z, Y) of the editor frame, so the OBJ handed over is the grid-frame
        // guide mapped back through that normalisation: (gx, gz, -gy). The extent is
        // 1.0 so both frames agree on the cube the 16^3 latent tokens tile.
        ShapeGuide::Mesh gm;
        gm.positions = opts.guidePositions;
        gm.indices = opts.guideIndices;
        std::vector<float> box;
        const QString regionErr = MeshVariants::parseRegion(opts.editRegion, gm.positions, box);
        if (!regionErr.isEmpty() || box.size() != 6)
            return failResult(QStringLiteral("trellis2: edit region: %1").arg(regionErr));
        editPlacement = ShapeGuide::placementFor(gm, 1.0f);
        const ShapeGuide::Mesh g = ShapeGuide::toGrid(gm, editPlacement);
        const QString objPath = QDir(tmp.path()).filePath(QStringLiteral("edit_source.obj"));
        {
            QFile f(objPath);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
                return failResult(QStringLiteral("trellis2: cannot write %1").arg(objPath));
            QTextStream ts(&f);
            ts.setRealNumberPrecision(9);
            for (size_t v = 0; v + 2 < g.positions.size(); v += 3)
                ts << "v " << g.positions[v] << ' ' << g.positions[v + 2] << ' ' << -g.positions[v + 1] << '\n';
            for (size_t i = 0; i + 2 < g.indices.size(); i += 3)
                ts << "f " << g.indices[i] + 1 << ' ' << g.indices[i + 1] + 1 << ' ' << g.indices[i + 2] + 1 << '\n';
        }
        // The region box (editor frame) through the same placement and axis maps.
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        for (int c = 0; c < 8; ++c) {
            const float e[3] = {(c & 1) ? box[3] : box[0], (c & 2) ? box[4] : box[1], (c & 4) ? box[5] : box[2]};
            const float d[3] = {e[0] - editPlacement.centre[0], e[1] - editPlacement.centre[1],
                                e[2] - editPlacement.centre[2]};
            float gv[3];
            ShapeGuide::editorToGridDir(d, gv);
            const float s[3] = {gv[0] * editPlacement.scale, gv[2] * editPlacement.scale, -gv[1] * editPlacement.scale};
            for (int a = 0; a < 3; ++a) { lo[a] = std::min(lo[a], s[a]); hi[a] = std::max(hi[a], s[a]); }
        }
        const QString latentPath = QDir(tmp.path()).filePath(QStringLiteral("edit.ss"));
        QString gerr;
        if (opts.guideEncoderPath.isEmpty()) {
            gerr = QStringLiteral("the shape-guide encoder is not installed or failed verification");
        } else if (ShapeGuide::writeControlLatent(gm, opts.guideEncoderPath, latentPath, &gerr, 1.0f)) {
            args << QStringLiteral("--edit-mesh") << objPath
                 << QStringLiteral("--edit-region")
                 << QStringLiteral("%1,%2,%3,%4,%5,%6").arg(lo[0], 0, 'g', 9).arg(lo[1], 0, 'g', 9)
                        .arg(lo[2], 0, 'g', 9).arg(hi[0], 0, 'g', 9).arg(hi[1], 0, 'g', 9).arg(hi[2], 0, 'g', 9)
                 << QStringLiteral("--edit-margin") << QString::number(std::clamp(opts.editMargin, 0.0f, 0.5f))
                 << QStringLiteral("--ss-control") << latentPath
                 << QStringLiteral("--no-texture");
            guideControlUsed = true;
            guideNote += QStringLiteral("localized edit of the source mesh (%1)").arg(opts.editRegion);
        }
        if (!guideControlUsed)
            return failResult(QStringLiteral("trellis2: localized edit needs the shape-guide encoder: %1").arg(gerr));
    }
    if (!editing && guideWanted && opts.guideStrength > 0.0f) {
        const QString latentPath = QDir(tmp.path()).filePath(QStringLiteral("guide.ss"));
        // Only the path ShapeGuide::ensureEncoderBlocking handed over: it
        // applies the digest policy, and an empty path means the cached file
        // is missing or failed verification, so it must not be picked up here.
        const QString encoder = opts.guideEncoderPath;
        ShapeGuide::Mesh gm;
        gm.positions = opts.guidePositions;
        gm.indices = opts.guideIndices;
        QString gerr;
        if (encoder.isEmpty()) {
            gerr = QStringLiteral("the shape-guide encoder is not installed or failed verification");
        } else if (ShapeGuide::writeControlLatent(gm, encoder, latentPath, &gerr)) {
            const float s = std::clamp(opts.guideStrength, 0.0f, 1.0f);
            args << QStringLiteral("--ss-control") << latentPath
                 << QStringLiteral("--ss-control-strength") << QString::number(s);
            guideControlUsed = true;
            guideNote += QStringLiteral("generation guided (strength %1)").arg(s, 0, 'f', 2);
        }
        if (!guideControlUsed) {
            if (!warning.isEmpty())
                warning += QStringLiteral(" ");
            warning += QStringLiteral("shape guide not applied to the generation (%1).").arg(gerr);
        }
    }
    QProcess proc;
    proc.setProgram(cli);
    proc.setArguments(args);
    // Separate channels: stdout carries "[k/7]" stage lines; stderr is drained
    // here so (a) the pipe cannot fill and stall a long run, (b) failures can
    // surface the real message (e.g. "unknown option: --dump-post") instead of
    // a useless "see stderr log" when the GUI has nowhere to show Forwarded
    // stderr. Mirror stderr to our own stderr for CLI/debug visibility.
    proc.setProcessChannelMode(QProcess::SeparateChannels);
    // Prepend the CLI directory so leftover libggml shared libs next to the
    // bundled binary resolve even when RPATH was stripped (snap/deb private
    // lib dir, macOS SIP, Windows PATH). Static BUILD_SHARED_LIBS=OFF is the
    // primary fix; this is defense in depth for every OS.
    {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.remove("RODIN_API_KEY");
        const QString cliDir = QFileInfo(cli).absolutePath();
#ifdef Q_OS_WIN
        const QLatin1String key("PATH");
        const QLatin1Char sep(';');
#elif defined(Q_OS_MACOS)
        const QLatin1String key("DYLD_LIBRARY_PATH");
        const QLatin1Char sep(':');
#else
        const QLatin1String key("LD_LIBRARY_PATH");
        const QLatin1Char sep(':');
#endif
        const QString cur = env.value(key);
        env.insert(key, cur.isEmpty() ? cliDir : (cliDir + sep + cur));
        proc.setProcessEnvironment(env);
    }
    proc.start();
    if (!proc.waitForStarted(15000))
        return failResult(QStringLiteral("trellis2: failed to start %1").arg(cli));
    Stage lastStage = Stage::Encode;
    int lastDone = 0, lastTotal = 2;
    bool cancelled = false;
    QByteArray pending;
    QByteArray errBuf;
    auto drainStderr = [&]() {
        const QByteArray chunk = proc.readAllStandardError();
        if (chunk.isEmpty())
            return;
        errBuf += chunk;
        // Cap retained stderr so a noisy/long run cannot grow unbounded;
        // the failure message still takes only a short suffix below.
        if (constexpr int kMaxCapturedStderr = 64 * 1024;
            errBuf.size() > kMaxCapturedStderr)
            errBuf = errBuf.right(kMaxCapturedStderr);
        fwrite(chunk.constData(), 1, static_cast<size_t>(chunk.size()), stderr);
        fflush(stderr);
    };
    auto handleLine = [&](const QByteArray& line) {
        if (line.size() >= 5 && line[0] == '[' && line[2] == '/'
            && line[4] == ']' && line[1] >= '1' && line[1] <= '9') {
            const int k = line[1] - '0';
            if (k <= 2) { lastStage = Stage::Encode;  lastDone = k - 1; lastTotal = 2; }
            else if (k <= 6) { lastStage = Stage::Denoise; lastDone = k - 3; lastTotal = 4; }
            else { lastStage = Stage::Decode; lastDone = 0; lastTotal = 1; }
        }
    };
    while (proc.state() != QProcess::NotRunning) {
        proc.waitForReadyRead(300);
        pending += proc.readAllStandardOutput();
        drainStderr();
        int nl;
        while ((nl = pending.indexOf('\n')) >= 0) {
            handleLine(pending.left(nl));
            pending.remove(0, nl + 1);
        }
        if (!report(lastStage, lastDone, lastTotal)) {
            cancelled = true;
            proc.terminate();
            if (!proc.waitForFinished(5000))
                proc.kill();
            proc.waitForFinished(2000);
            break;
        }
    }
    pending += proc.readAllStandardOutput();
    drainStderr();
    if (cancelled)
        return failResult(QStringLiteral("cancelled"));
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        if (errBuf.contains("unknown option: --crop-margin"))
            return failResult(QStringLiteral(
                "trellis2: the trellis-cli at %1 is older than this QtMesh Editor (no --crop-margin). "
                "If that path is an older install set by %2 or the QSettings key %3, clear it to use the "
                "bundled runtime; otherwise rebuild the bundled runtime (cmake/TrellisCpp.cmake).")
                    .arg(QDir::toNativeSeparators(cli), QLatin1String(kEnvCliVar),
                         QLatin1String(kCliSettingsKey)));
        if (guideControlUsed && errBuf.contains("unknown option: --ss-control"))
            // Name the binary that ran: the usual cause is a stale override
            // (QTMESH_TRELLIS2_CLI / QSettings ai/trellis2Cli) pointing at an
            // older install, which wins over the bundled runtime.
            return failResult(QStringLiteral(
                "trellis2: the trellis-cli at %1 has no shape-guide support (--ss-control). "
                "If that path is an older install set by %2 or the QSettings key %3, clear it to use the bundled runtime; "
                "otherwise rebuild the bundled runtime (cmake/TrellisCpp.cmake pins a trellis.cpp with --ss-control), "
                "or, from qtmesh/MCP, pass --guide-strength 0 with --bake-onto-guide to bake onto the guide without shape control "
                "(the Inspector only bakes onto the guide from strength %4).")
                    .arg(QDir::toNativeSeparators(cli), QLatin1String(kEnvCliVar),
                         QLatin1String(kCliSettingsKey),
                         QString::number(ShapeGuide::kBakeOnGuideMinStrength, 'f', 1)));
        return failFromTrellisCliProcess(proc, errBuf);
    }
    Trellis2Interchange::ReadResult rr =
        Trellis2Interchange::readTrellisCppDump(outDump);
    if (!rr.ok)
        return failResult(QStringLiteral("trellis2: bad trellis.cpp dump: %1")
                              .arg(rr.error));
    rr.data.meta.insert(QStringLiteral("seed"),
                        static_cast<int>(opts.seed));
    rr.data.meta.insert(QStringLiteral("preset"), presetName);
    srcData = std::move(rr.data);
    // Stamp the model family so a later QTMESH_TRELLIS2_IMPORT re-bake
    // knows which orientation to apply: only Pixal3D needs the extra
    // -90° about X, and an import-only run has no opts.pixal3d to read.
    srcData.meta.insert(QStringLiteral("modelFamily"),
                        opts.pixal3d ? QStringLiteral("pixal3d")
                                     : QStringLiteral("trellis2"));
    } else {
    const QString python = pythonPath();
    const QString script = generateScriptPath();

    if (guideWanted && opts.guideStrength > 0.0f) {
        if (!warning.isEmpty())
            warning += QStringLiteral(" ");
        warning += QStringLiteral(
            "the Python TRELLIS.2 runtime cannot follow a shape guide; it only "
            "steers the bundled trellis.cpp runtime.");
    }
    QStringList args{script,
                     QStringLiteral("--input"), inputPng,
                     QStringLiteral("--output"), outQtm3d,
                     QStringLiteral("--seed"), QString::number(opts.seed),
                     QStringLiteral("--preset"), opts.preset.toLower()};
    if (opts.steps > 0)
        args << QStringLiteral("--steps") << QString::number(opts.steps);
    // QTMESH_TRELLIS2_MOCK: environment escape hatch so the CLI/e2e harness can
    // exercise the full plumbing (sidecar → interchange → bake → export) on
    // machines without a CUDA GPU.
    if (opts.mock || qEnvironmentVariableIsSet("QTMESH_TRELLIS2_MOCK"))
        args << QStringLiteral("--mock");
    if (!matteReady)
        args << QStringLiteral("--allow-opaque");

    QProcess proc;
    proc.setProgram(python);
    proc.setArguments(args);
    proc.setWorkingDirectory(QFileInfo(script).absolutePath());
    // Child stderr (tqdm, HF download logs) goes straight to our stderr so the
    // pipe can never fill up and stall the sidecar; stdout carries the JSON
    // protocol only.
    proc.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove("RODIN_API_KEY");
    env.insert(QStringLiteral("PYTHONUNBUFFERED"), QStringLiteral("1"));
    env.insert(QStringLiteral("QTMESH_TRELLIS2_ENV"), runtimeDir());
    proc.setProcessEnvironment(env);
    proc.start();
    if (!proc.waitForStarted(15000))
        return failResult(QStringLiteral("trellis2: failed to start %1").arg(python));

    // Sidecar stage → (Stage, done, total). The generation itself is one long
    // coarse step; the native bake below reports fine-grained progress.
    Stage lastStage = Stage::Encode;
    int lastDone = 0, lastTotal = 1;
    QString sidecarError;
    QJsonObject doneInfo;
    bool cancelled = false;

    auto handleLine = [&](const QByteArray& line) {
        const QJsonDocument doc = QJsonDocument::fromJson(line);
        if (!doc.isObject())
            return;
        const QJsonObject o = doc.object();
        const QString event = o.value(QStringLiteral("event")).toString();
        if (event == QLatin1String("stage")) {
            const QString s = o.value(QStringLiteral("stage")).toString();
            if (s == QLatin1String("load_model")) {
                lastStage = Stage::Encode; lastDone = 0; lastTotal = 2;
            } else if (s == QLatin1String("preprocess")) {
                lastStage = Stage::Encode; lastDone = 1; lastTotal = 2;
            } else if (s == QLatin1String("generate")) {
                lastStage = Stage::Denoise; lastDone = 0; lastTotal = 1;
            } else if (s == QLatin1String("extract")) {
                lastStage = Stage::Denoise; lastDone = 1; lastTotal = 1;
            } else if (s == QLatin1String("attributes")) {
                lastStage = Stage::Decode; lastDone = 0; lastTotal = 1;
            } else if (s == QLatin1String("write")) {
                lastStage = Stage::Decode; lastDone = 1; lastTotal = 1;
            }
        } else if (event == QLatin1String("progress")) {
            lastDone = o.value(QStringLiteral("done")).toInt(lastDone);
            lastTotal = o.value(QStringLiteral("total")).toInt(lastTotal);
        } else if (event == QLatin1String("error")) {
            sidecarError = o.value(QStringLiteral("message")).toString();
        } else if (event == QLatin1String("done")) {
            doneInfo = o;
        }
    };

    QByteArray pending;
    while (proc.state() != QProcess::NotRunning) {
        proc.waitForReadyRead(300);
        pending += proc.readAllStandardOutput();
        int nl;
        while ((nl = pending.indexOf('\n')) >= 0) {
            handleLine(pending.left(nl));
            pending.remove(0, nl + 1);
        }
        // Re-report the latest stage so cancellation stays responsive during
        // the long silent stretches of a generation.
        if (!report(lastStage, lastDone, lastTotal)) {
            cancelled = true;
            proc.terminate();
            if (!proc.waitForFinished(5000))
                proc.kill();
            proc.waitForFinished(2000);
            break;
        }
    }
    pending += proc.readAllStandardOutput();
    for (const QByteArray& line : pending.split('\n'))
        if (!line.trimmed().isEmpty())
            handleLine(line);

    if (cancelled)
        return failResult(QStringLiteral("cancelled"));
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        if (!sidecarError.isEmpty())
            return failResult(QStringLiteral("trellis2: %1").arg(sidecarError));
        return failResult(QStringLiteral(
            "trellis2: sidecar exited with code %1 (see stderr log).")
                              .arg(proc.exitCode()));
    }

    // ---- 3. read the interchange ---------------------------------------------
    Trellis2Interchange::ReadResult read =
        Trellis2Interchange::read(outQtm3d);
    if (!read.ok)
        return failResult(QStringLiteral("trellis2: bad interchange: %1")
                              .arg(read.error));
    srcData = std::move(read.data);
    pythonQtm3dPath = outQtm3d;
    }
    const Trellis2Interchange::Data& src = srcData;

    // Phase 9: preserve the full-resolution generation.
    QString keptSourcePath;
    if (!opts.sourceKeepDir.isEmpty()) {
        QDir().mkpath(opts.sourceKeepDir);
        const QString base = opts.sourceKeepBaseName.isEmpty()
            ? QStringLiteral("trellis2") : opts.sourceKeepBaseName;
        keptSourcePath = QDir(opts.sourceKeepDir)
                             .filePath(base + QStringLiteral("_source.qtm3d"));
        QFile::remove(keptSourcePath);
        const bool kept = !pythonQtm3dPath.isEmpty()
            ? QFile::copy(pythonQtm3dPath, keptSourcePath)
            : Trellis2Interchange::write(keptSourcePath, src);
        if (!kept)
            keptSourcePath.clear();
    }

    // ---- 4. native game-ready processing (Phase 8) ----------------------------
    if (!report(Stage::Decode, 0, 1))
        return failResult(QStringLiteral("cancelled"));
    Trellis2Bake::GameReadyOptions gr;
    gr.targetTriangles = opts.targetTriangles;
    gr.strictTriangleBudget = opts.strictTriangleBudget && opts.targetTriangles > 0;
    // "Original" (0) + texture bake: cap the density anyway. xatlas cannot
    // realistically unwrap a raw multi-million-triangle dual-grid mesh (its
    // chart compute is superlinear — a 4.86M-tri source burned 19 CPU-hours
    // without finishing), and upstream trellis.cpp itself always decimates to
    // 150k (res 512) / 300k (cascade) before unwrapping. The uncapped raw
    // mesh is still preserved in the .qtm3d source for later re-baking.
    if (gr.targetTriangles <= 0 && opts.bakeTexture) {
        const int cap = src.resolution > 512 ? 300000 : 150000;
        if (src.triangleCount > cap)
            gr.targetTriangles = cap;
    }
    // Sub-voxel weld at voxelSize/64. The upstream reference welds at /8, but
    // measured on real generations the raw dual-grid mesh is already closed
    // (0 boundary edges, ~1-2k non-manifold edges of ~10M) and a /8 weld is
    // what CREATES the non-manifold edges: 1.8k -> 20k on one 512-res asset,
    // plus extra floating components, and one asset over-collapsed to 19.6k
    // tris against a 25k target. /64 still merges the coincident seam
    // vertices; non-manifold edges after simplify: 7.5k -> 1.2k, 12k -> 3k.
    if (src.voxelSize > 0.0f)
        gr.weldEpsilonAbsolute = src.voxelSize / 64.0f;
    // Pre-smooth: voxel decodes of fuzzy subjects (fur/hair) carry sub-voxel
    // micro-pits that render as dark pepper speckle and derail QEM on thin
    // double-walled features (ear lace). Volume-preserving, so real shape
    // survives; only sub-voxel noise flattens.
    gr.taubinIterations = 5;
    // Manifold remesh (see Options::manifoldRemesh). Run at a FINE grid that
    // does not depend on the budget: the shape-preserving simplifier brings the
    // result down afterwards, so the budget never limits how much detail
    // survives. The grid has to resolve the finest features (finger gaps,
    // eyelids, ear rims) or they fuse — at ~250 cells fingers joined and
    // eyes/ears flattened, at 512 a finger gap is still under one cell. The
    // grid is cropped to the model and capped at ~300M cells (remeshManifold
    // lowers the resolution for bulky objects): a figure peaks around 3 GB at
    // 1024 and 5 GB at 1536 (~35 s). QTMESH_TRELLIS2_REMESH_RES overrides.
    // Keyed on the USER's budget (opts.targetTriangles), not gr.targetTriangles:
    // for "Original" density + bake the latter is an implicit 150k/300k cap, and
    // a user who asked to keep the raw density must not get a marching-cubes
    // rebuild.
    if (opts.manifoldRemesh && opts.targetTriangles > 0
        && src.triangleCount > gr.targetTriangles * 4
        && qEnvironmentVariableIntValue("QTMESH_TRELLIS2_NO_REMESH") == 0) {
        const int envRes = qEnvironmentVariableIntValue("QTMESH_TRELLIS2_REMESH_RES");
        // Match the source: a TRELLIS.2 'high' generation carries a 1536 voxel
        // grid, 'balanced' 1024. A coarser remesh throws that detail away, a
        // finer one has nothing more to resolve.
        const int srcRes = std::clamp(src.resolution, 1024, 1536);
        gr.remeshResolution = envRes > 0 ? std::clamp(envRes, 64, 2048) : srcRes;
    }
    gr.exportWeldedSource = opts.bakeTexture;   // the bake needs a consistently wound source
    Trellis2Bake::GameReadyResult processed =
        Trellis2Bake::makeGameReady(src.positions, src.indices, gr);
    if (!processed.ok)
        return failResult(QStringLiteral("trellis2: %1").arg(processed.error));
    // Shape guide as the bake target: the generation's textures (and its
    // detail as a normal map) land on the user's own low-poly mesh. The guide
    // goes to the grid frame the guide latent used, then a uniform-scale +
    // translation ICP fits it onto the generated surface (the guide drove the
    // generation, but the body still lands a few voxels off, and below 0.67
    // strength the image decides the proportions).
    float guideFitScale = 1.0f;
    float guideFitYaw = 0.0f;
    float guideFitOffset[3] = {0.0f, 0.0f, 0.0f};
    ShapeGuide::GridPlacement guidePlacement;
    // Whether the output IS the guide mesh. Requested, but dropped (keeping
    // the generated mesh, with a warning) when the guide cannot be fitted or
    // would break a hard triangle ceiling.
    bool bakeOnGuide = guideWanted && opts.bakeOntoGuide;
    auto addWarning = [&warning](const QString& w) {
        if (!warning.isEmpty())
            warning += QStringLiteral(" ");
        warning += w;
    };
    if (bakeOnGuide && opts.strictTriangleBudget && opts.targetTriangles > 0
        && static_cast<int>(opts.guideIndices.size() / 3) > opts.targetTriangles) {
        addWarning(QStringLiteral(
            "the shape guide has %1 triangles, over the %2-triangle ceiling of this preset: "
            "kept the generated mesh instead of baking onto the guide.")
                       .arg(opts.guideIndices.size() / 3)
                       .arg(opts.targetTriangles));
        bakeOnGuide = false;
    }
    if (bakeOnGuide) {
        ShapeGuide::Mesh gm;
        gm.positions = opts.guidePositions;
        gm.indices = opts.guideIndices;
        guidePlacement = ShapeGuide::placementFor(gm);
        ShapeGuide::Mesh target = ShapeGuide::toGrid(gm, guidePlacement);
        const bool welded = !processed.weldedPositions.empty();
        const Trellis2Bake::TargetFit fit = Trellis2Bake::fitTargetToSource(
            target.positions, target.indices,
            welded ? processed.weldedPositions : src.positions,
            welded ? processed.weldedIndices : src.indices);
        if (!fit.ok) {
            // A degenerate guide (no area) has nothing to bake onto: never
            // hand it back as a successful result.
            addWarning(QStringLiteral(
                "the shape guide could not be fitted to the generation (no usable surface): "
                "kept the generated mesh instead of baking onto the guide."));
            bakeOnGuide = false;
        } else {
            guideFitScale = fit.scale;
            guideFitYaw = fit.yaw;
            for (int k = 0; k < 3; ++k) guideFitOffset[k] = fit.offset[k];
            const float c = std::cos(fit.yaw), sn = std::sin(fit.yaw);
            for (size_t v = 0; v + 2 < target.positions.size(); v += 3) {
                float* p = &target.positions[v];
                const float x = c * p[0] - sn * p[1], y = sn * p[0] + c * p[1];
                p[0] = fit.scale * x + fit.offset[0];
                p[1] = fit.scale * y + fit.offset[1];
                p[2] = fit.scale * p[2] + fit.offset[2];
            }
            fprintf(stderr,
                    "[trellis2] shape guide as bake target: %zu tris, fit yaw %.1f deg, scale %.3f "
                    "offset (%.3f %.3f %.3f), mean gap %.4f -> %.4f\n",
                    target.indices.size() / 3, guideFitYaw * 57.29578f, guideFitScale,
                    guideFitOffset[0], guideFitOffset[1], guideFitOffset[2],
                    fit.meanDistanceBefore, fit.meanDistanceAfter);
            processed.positions = std::move(target.positions);
            processed.indices = std::move(target.indices);
            processed.outputTriangles = static_cast<int>(processed.indices.size() / 3);
            if (!guideNote.isEmpty())
                guideNote += QStringLiteral("; ");
            guideNote += QStringLiteral("baked onto the guide (%1 triangles, fit scale %2, turned %3°)")
                             .arg(processed.outputTriangles)
                             .arg(guideFitScale, 0, 'f', 3)
                             .arg(guideFitYaw * 57.29578f, 0, 'f', 0);
            // The output IS the guide mesh: at a low strength the generation
            // follows the image, so its texture can stretch over the guide.
            if (opts.guideStrength < ShapeGuide::kBakeOnGuideMinStrength)
                addWarning(QStringLiteral(
                    "baked onto the guide at strength %1: below ~%2 the generation follows the "
                    "image, so the texture may stretch over the guide (raise the strength, or "
                    "drop --bake-onto-guide to keep the generated shape).")
                               .arg(opts.guideStrength, 0, 'f', 2)
                               .arg(ShapeGuide::kBakeOnGuideMinStrength, 0, 'f', 2));
        }
    }
    fprintf(stderr,
            "[trellis2] game-ready: %d -> %d tris (welded %d, dropped %d comps, "
            "simplify err %.4f%s)\n",
            processed.inputTriangles, processed.outputTriangles,
            processed.weldedVertices, processed.removedComponents,
            processed.simplifyError,
            processed.remeshed ? ", manifold remesh" : "");

    Trellis2Bake::SparseVolumeSampler volume;
    if (src.voxelCount > 0)
        volume.build(src.voxelCoords.data(), src.voxelAttrs.data(),
                     src.voxelCount, src.voxelSize, src.origin);

    MeshGenPredictor::Result r;
    r.warning = warning;
    r.sourceInterchangePath = keptSourcePath;
    r.usedModel = !mockRun;
    r.bakeTripoSROrientation = false;   // not the TripoSR frame
    // TRELLIS.2 proper is +Y-up and the 180° turn alone already places it
    // correctly — do NOT rotate it further. Only PIXAL3D lands on its back
    // and needs the extra -90° about X (the fork reconstructs in a different
    // frame; its projection conditioning is the only thing that differs, and
    // it changes the axis convention with it). Applying the rotation to both
    // over-rotated every TRELLIS.2 generation.
    // An import-only re-bake has no opts.pixal3d (the caller just points at
    // a preserved .qtm3d), so prefer the family stamped into the source.
    // Files from before the stamp have no key and fall back to the option.
    const QString srcFamily =
        srcData.meta.value(QStringLiteral("modelFamily")).toString();
    r.bakeTrellisUprightX = srcFamily.isEmpty()
                                ? opts.pixal3d
                                : srcFamily == QLatin1String("pixal3d");
    // A baked guide is put into the TRELLIS grid frame by ShapeGuide::toGrid,
    // whatever the model family, so Pixal3D's extra upright turn must not
    // apply to it.
    if (bakeOnGuide)
        r.bakeTrellisUprightX = false;

    // ---- 5. native multi-channel PBR bake (Phase 7) ----------------------------
    bool baked = false;
    if (opts.bakeTexture && volume.valid()) {
        Trellis2Bake::BakeOptions bo;
        bo.textureSize = opts.textureSize;
        bo.supersample = opts.supersample;
        bo.bakeNormalMap = opts.bakeNormalMap;
        bo.partIslands = opts.partUvIslands;
        if (bakeOnGuide)
            bo.rayProjectFraction = std::clamp(opts.guideRayReach, 0.0f, 1.0f);
        if (const QByteArray rp = qgetenv("QTMESH_TRELLIS2_RAY_PROJECT"); !rp.isEmpty())
            bo.rayProjectFraction = std::clamp(rp.toFloat(), 0.0f, 1.0f);
        // The dense source carries the dual-grid's voxel terracing (the remesh
        // reproduces it faithfully): unsmoothed it bakes into the detail map as
        // contour-line banding on every flat panel, forehead and neck. Each pass
        // averages one ring (~1 cell) and the terraces are several cells wide,
        // so ~8 passes flatten them (0 leaves them in; 32 starts to blur brow-
        // scale detail). The LOW field is what the output vertices are shaded
        // with — the dense model's shape instead of the coarse mesh's own planar
        // facets. QTMESH_TRELLIS2_NORMAL_SMOOTH / QTMESH_TRELLIS2_NORMAL_LOW
        // override (0 / 0 = the old behaviour).
        {
            const QByteArray e = qgetenv("QTMESH_TRELLIS2_NORMAL_SMOOTH");
            const QByteArray l = qgetenv("QTMESH_TRELLIS2_NORMAL_LOW");
            bo.sourceNormalSmoothIterations =
                e.isEmpty() ? 8 : std::clamp(e.toInt(), 0, 64);
            bo.sourceNormalLowIterations =
                l.isEmpty() ? 32 : std::clamp(l.toInt(), 0, 128);
        }
        if (progress) {
            bo.progress = [&progress](int done, int total) {
                return progress(Stage::Bake, done, total);
            };
        }
        // Dense source for the detail normals + closest-triangle search: the
        // welded, winding-unified copy (the raw dual-grid mesh has large
        // flipped patches that invert the baked relief). The colour volume is
        // sampled by position, so it is unaffected.
        const bool unified = !processed.weldedPositions.empty();
        Trellis2Bake::BakeResult bk = Trellis2Bake::bake(
            processed.positions, processed.indices,
            unified ? processed.weldedPositions : src.positions,
            unified ? processed.weldedIndices : src.indices, volume, bo);
        if (bk.cancelled)
            return failResult(QStringLiteral("cancelled"));
        if (bk.ok) {
            r.positions = std::move(bk.positions);
            r.indices = std::move(bk.indices);
            r.uvs = std::move(bk.uvs);
            r.normals = std::move(bk.normals);
            r.vertexCount = bk.vertexCount;
            r.triangleCount = bk.triangleCount;
            r.texture = std::move(bk.baseColor);
            r.roughnessMap = std::move(bk.roughness);
            r.metallicMap = std::move(bk.metallic);
            r.uvCharts = bk.charts;
            r.partUvIslands = bk.partIslands;
            if (opts.partUvIslands && !bk.partIslands)
                r.warning += (r.warning.isEmpty() ? QString() : QStringLiteral(" "))
                    + QStringLiteral("part UV islands unavailable (%1) — used xatlas charts")
                          .arg(bk.partIslandWarning);
            r.normalMap = std::move(bk.normalMap);
            baked = true;
        } else {
            if (!r.warning.isEmpty())
                r.warning += QStringLiteral(" ");
            r.warning += QStringLiteral(
                "texture bake failed (%1) — using per-vertex colours.")
                             .arg(bk.error);
        }
    }

    if (!baked) {
        r.positions = processed.positions;
        r.indices = processed.indices;
        r.vertexCount = static_cast<int>(r.positions.size() / 3);
        r.triangleCount = static_cast<int>(r.indices.size() / 3);
        if (volume.valid()) {
            r.colors.resize(static_cast<size_t>(r.vertexCount) * 3);
            for (int v = 0; v < r.vertexCount; ++v) {
                float attr[6];
                volume.sample(&r.positions[static_cast<size_t>(v) * 3], attr);
                r.colors[static_cast<size_t>(v) * 3 + 0] = attr[0];
                r.colors[static_cast<size_t>(v) * 3 + 1] = attr[1];
                r.colors[static_cast<size_t>(v) * 3 + 2] = attr[2];
            }
        }
    }

    if (r.vertexCount <= 0 || r.triangleCount <= 0)
        return failResult(QStringLiteral("trellis2: generation produced an empty mesh."));

    // Hand the baked guide back in its own coordinates. Positions are still in
    // the grid frame here (the callers rotate grid -> editor), so undo the fit
    // and the placement in grid terms: p' = R(editor) = (p - off)/fit/scale + R(centre).
    if (editing && editPlacement.scale > 0.0f)
        guidePlacement = editPlacement;   // grid frame at extent 1.0 -> back to the source's own units
    if ((editing || bakeOnGuide) && opts.guideKeepPlacement && guidePlacement.scale > 0.0f) {
        r.nodeScale = 1.0f;   // already in the guide's own units
        float rc[3];
        ShapeGuide::editorToGridDir(guidePlacement.centre, rc);
        const float k = 1.0f / (guideFitScale * guidePlacement.scale);
        const float c = std::cos(guideFitYaw), sn = std::sin(guideFitYaw);
        // Undo the fitted turn too (Rz(-yaw)), on normals as well.
        auto unturn = [c, sn](float* p) {
            const float x = c * p[0] + sn * p[1], y = -sn * p[0] + c * p[1];
            p[0] = x; p[1] = y;
        };
        for (size_t v = 0; v + 2 < r.positions.size(); v += 3) {
            float* p = &r.positions[v];
            for (int a = 0; a < 3; ++a) p[a] = (p[a] - guideFitOffset[a]) * k;
            unturn(p);
            for (int a = 0; a < 3; ++a) p[a] += rc[a];
        }
        for (size_t v = 0; v + 2 < r.normals.size(); v += 3)
            unturn(&r.normals[v]);
    }
    r.guideNote = guideNote;

    report(Stage::Decode, 1, 1);
    r.ok = true;
    return r;
}
