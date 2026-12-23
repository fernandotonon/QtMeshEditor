#include "VideoModels.h"
#include "../SdCliHelper.h"
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QLockFile>
#include <QStandardPaths>

namespace Studio {
using namespace QtMesh;

const QList<VideoModel> &videoModels()
{
    // Only the Wan package has verified download sources. Other profiles use
    // separately installed files. Projects never specify executables or weights.
    static const QList<VideoModel> models{
        {"wan2.2-5b", "Wan 2.2 TI2V 5B", "Apache-2.0", {
            {"--diffusion-model", "Wan2.2-TI2V-5B-Q4_K_M.gguf", 3433116000LL,
             "https://huggingface.co/QuantStack/Wan2.2-TI2V-5B-GGUF/resolve/57437632ddd08bdcbd1508c866aa22e126ed51d2/Wan2.2-TI2V-5B-Q4_K_M.gguf",
             "95b19697b7f98e65b0a543640e9ca7b4dfec32e2a6e3731e8e10708be52655e2"},
            {"--t5xxl", "umt5-xxl-encoder-Q4_K_M.gguf", 3655145312LL,
             "https://huggingface.co/city96/umt5-xxl-encoder-gguf/resolve/b535255bee98c2b0a59ea7c0ae2dcd0c6657b3b7/umt5-xxl-encoder-Q4_K_M.gguf",
             "17cf97a5bbbc60a646d6105b832b6f657ce904a8a1ad970e4b59df0c67584a40"},
            {"--vae", "wan2.2_vae.safetensors", 1409400960LL,
             "https://huggingface.co/Comfy-Org/Wan_2.2_ComfyUI_Repackaged/resolve/5df3a4a3ed0628002308022198249dbbbd045d09/split_files/vae/wan2.2_vae.safetensors",
             "e40321bd36b9709991dae2530eb4ac303dd168276980d3e9bc4b6e2b75fed156"}}},
        {"ltx-2.3", "LTX 2.3 Dev 22B", "LTX-2 Community + Gemma terms", {
            {"--diffusion-model", "ltx-2.3-22b-dev-UD-Q4_K_M.gguf"},
            {"--llm", "gemma-3-12b-it-UD-Q4_K_XL.gguf"},
            {"--embeddings-connectors", "ltx-2.3-22b-dev_embeddings_connectors.safetensors"},
            {"--vae", "ltx-2.3-22b-dev_video_vae.safetensors"},
            {"--audio-vae", "ltx-2.3-22b-dev_audio_vae.safetensors"}}},
        {"minimax-h3", "MiniMax H3 FL2VA", "MiniMax-H3 Community", {
            {"--diffusion-model", "minimax_h3_fl2va-Q4_K_M.gguf"},
            {"--llm", "qwen3vl_32b_minimax_h3-Q4_K_M.gguf"},
            {"--vae", "minimax_h3_video_vae_fp16.safetensors"},
            {"--audio-vae", "minimax_h3_audio_vae_fp32.safetensors"}}}
    };
    return models;
}

QString VideoModel::directory() const
{
    const auto base = qEnvironmentVariable("QTMESH_STUDIO_MODELS",
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/studio/models");
    return QDir(base).absoluteFilePath(id);
}

QStringList VideoModel::missing() const
{
    QStringList files;
    for (const auto &weight : weights) {
        const QFileInfo file(QDir(directory()).filePath(weight.filename));
        if (!file.isFile() || !file.isReadable() || !file.size() || (weight.bytes && file.size() != weight.bytes))
            files.append(weight.filename);
    }
    return files;
}

QString videoRuntime(const QString &renderer)
{
    auto helper = SdCliHelper::defaultHelperPath();
    if (helper.isEmpty() && !renderer.isEmpty())
        helper = QStandardPaths::findExecutable("qtmesh_sdcli", {QFileInfo(renderer).absolutePath()});
    if (helper.isEmpty()) helper = executable("sd-cli");
    return !helper.isEmpty() && QFileInfo(helper).isExecutable() ? helper : QString();
}

QJsonObject videoParameters(const VideoModel &model, const QJsonObject &options)
{
    const auto generation = options["generation"].toObject();
    const auto settings = options["settings"].toObject();
    const int seconds = options["seconds"].toInt();
    const int w = settings["width"].toInt(), h = settings["height"].toInt();
    // Keep inference dimensions independent from the delivery preset.
    const bool wan = model.id == "wan2.2-5b";
    const int legacy = generation["large"].toBool() ? 640 : 384;
    const int size = generation["size"].toInt(wan && !generation.contains("large") ? 640 : legacy);
    const bool detail = wan && size == 832;
    int width = detail ? 832 : size == 640 ? 640 : 384;
    int height = detail ? 480 : size == 640 ? 352 : 224;
    if (w == h) width = height = detail ? 640 : size == 640 ? 480 : 288;
    else if (h > w) std::swap(width, height);
    // Wan uses 4n+1 frames, LTX uses 8n+1 and H3 uses 17n+5.
    const int frames = model.id == "minimax-h3" ? ((24 * seconds - 5 + 16) / 17 * 17 + 5) : 24 * seconds + 1;
    const bool cpuVae = wan &&
        generation["cpuVae"].toBool(QSysInfo::productType() == "macos");
    const bool conditioned = !options["source"].toString().isEmpty();
    const double guidance = model.id == "minimax-h3" ? 1.0 : 6.0;
    const bool anchor = wan && conditioned && generation["anchor"].toBool();
    // A full 832 x 480 CPU decode graph alone exceeded 14 GiB on the M5.
    // Split long axes with overlap, keeping each region near draft area.
    const auto tile = [](int axis) { return axis > 384 ? (axis / 2 + 32) : axis; };
    const bool tiled = wan && size > 384;
    QJsonArray files;
    for (const auto &weight : model.weights) files.append(weight.filename);
    return {{"width", width}, {"height", height}, {"frames", frames}, {"fps", 24},
            {"seed", generation["seed"].toInt(42)}, {"steps", generation["steps"].toInt(detail ? 24 : size == 640 ? 20 : 12)},
            {"size", size}, {"anchor", anchor}, {"lowMemory", wan && generation["lowMemory"].toBool(true)},
            {"compressionQuality", 98},
            {"tileSize", tiled ? QString("%1x%2").arg(tile(width)).arg(tile(height)) : QString()}, {"temporalTileFrames", wan ? 1 : 0},
            {"weights", files}, {"license", model.license}, {"cpuVae", cpuVae}, {"guidance", guidance}};
}

QStringList videoArguments(const VideoModel &model, const QJsonObject &options, const QString &output)
{
    const auto parameters = videoParameters(model, options);
    QStringList args{"-M", "vid_gen"};
    for (const auto &weight : model.weights)
        args << weight.flag << QDir(model.directory()).filePath(weight.filename);
    args << "-p" << options["prompt"].toString().trimmed()
         << "-W" << QString::number(parameters["width"].toInt())
         << "-H" << QString::number(parameters["height"].toInt())
         << "--steps" << QString::number(parameters["steps"].toInt())
         << "-s" << QString::number(parameters["seed"].toInt())
         << "--video-frames" << QString::number(parameters["frames"].toInt())
         << "--fps" << "24" << "--compression-quality" << QString::number(parameters["compressionQuality"].toInt());
    // Read parameter groups from the installed weights on demand. Avoid
    // retaining the text encoder and denoiser in RAM through VAE decoding.
    if (parameters["lowMemory"].toBool()) args << "--params-backend" << "disk";
    else args << "--offload-to-cpu";
    args << "--cfg-scale" << QString::number(parameters["guidance"].toDouble());
    if (model.id == "minimax-h3") args << "--rng" << "cpu";
    else args << "--sampling-method" << "euler";
    if (parameters["cpuVae"].toBool()) args << "--backend" << "vae=cpu";
    if (model.id == "wan2.2-5b") {
        // Decode in stateful temporal groups to bound the VAE working set.
        // Verbose mode reports the start of every group for the progress bar.
        args << "--flow-shift" << "3.0" << "--temporal-tiling" << "--extra-tiling-args"
             << QString("temporal_tile_frames=%1,temporal_tile_overlap=0").arg(parameters["temporalTileFrames"].toInt())
             << "-v";
        if (!parameters["tileSize"].toString().isEmpty())
            args << "--vae-tiling" << "--vae-tile-size" << parameters["tileSize"].toString()
                 << "--vae-tile-overlap" << "0.20";
    }
    const auto negative = options["negativePrompt"].toString().trimmed();
    if (!negative.isEmpty()) args << "-n" << negative;
    const auto source = options["source"].toString();
    if (!source.isEmpty()) args << "--init-img" << source;
    if (parameters["anchor"].toBool()) args << "--end-img" << source;
    args << "-o" << output;
    return args;
}

void registerVideoModels(Providers &providers, const QString &renderer, const Operation &normalize)
{
    for (const auto &model : videoModels()) {
        for (auto input : {Media::Text, Media::Image}) {
            const auto id = model.id + (input == Media::Image ? ".i2v" : ".t2v");
            providers.add({id, model.title, input, Media::Clip, {"qtmesh_sdcli", "ffmpeg"},
                           "Local inference accelerator and model memory", model.license,
                           {{"fps", 24}, {"seconds", QJsonArray{1, 6}}, {"steps", QJsonArray{1, 50}},
                            {"seed", "nonnegative integer"},
                            {"size", model.id == "wan2.2-5b" ? QJsonArray{384,640,832} : QJsonArray{384,640}},
                            {"supportsEndAnchor", model.id == "wan2.2-5b" && input == Media::Image},
                            {"supportsLowMemory", model.id == "wan2.2-5b"}}},
                [model, input, renderer, normalize](const QJsonObject &options, const QString &output,
                                                     const Execution &exec) -> QString {
                    const auto runtime = videoRuntime(renderer);
                    const auto prompt = options["prompt"].toString().trimmed();
                    const auto parameters = videoParameters(model, options);
                    if (prompt.isEmpty()) return "Enter a video prompt";
                    if (prompt.size() > 4000 || options["negativePrompt"].toString().size() > 4000)
                        return "Video prompts must be at most 4000 characters";
                    if ((input == Media::Image) != !options["source"].toString().isEmpty())
                        return "Reference image does not match generation mode";
                    if (options["seconds"].toInt() < 1 || options["seconds"].toInt() > 6 ||
                        parameters["steps"].toInt() < 1 || parameters["steps"].toInt() > 50 ||
                        parameters["seed"].toInt() < 0)
                        return "Use 1–6 seconds, 1–50 steps and a nonnegative seed";
                    const int size = parameters["size"].toInt();
                    if (size != 384 && size != 640 && !(size == 832 && model.id == "wan2.2-5b"))
                        return "Unsupported generation size for this model";
                    if (runtime.isEmpty()) return "Install the QtMesh video helper or set QTMESH_SDCLI_HELPER";
                    const auto missing = model.missing();
                    if (!missing.isEmpty()) return "Missing or incomplete model files in " + model.directory()
                                                 + " • " + missing.join(", ");
                    QLockFile lock(QDir(model.directory()).absoluteFilePath("../inference.lock"));
                    lock.setStaleLockTime(0);
                    if (!lock.tryLock()) return "Another Studio inference is running or the models folder is read-only";
                    const auto raw = output + ".avi";
                    exec.progress("Loading " + model.title);
                    auto error = exec.run(runtime, videoArguments(model, options, raw));
                    if (!error.isEmpty()) return error;
                    if (!QFileInfo(raw).size()) return "The model produced no video";
                    exec.progress("Encoding " + model.title + " take");
                    auto converted = options;
                    converted["source"] = raw;
                    converted["video"] = true;
                    converted["motion"] = "Fit";
                    converted["trim"] = 0;
                    return normalize(converted, output, exec);
                });
        }
    }
}
}
