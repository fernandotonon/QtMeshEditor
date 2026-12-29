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
    // Pinned Hugging Face LFS metadata. Projects cannot specify download URLs.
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
            {"--diffusion-model", "ltx-2.3-22b-dev-UD-Q4_K_M.gguf", 16506438688LL,
             "https://huggingface.co/unsloth/LTX-2.3-GGUF/resolve/96e8ed4925ead3db9ff4d0084f165ef6a74f28d0/ltx-2.3-22b-dev-UD-Q4_K_M.gguf",
             "a6983fcf16cda13ec6dc22711dae47fa7cf160204d5a3b42b0c09d1f13fc853b"},
            {"--llm", "gemma-3-12b-it-UD-Q4_K_XL.gguf", 7432229216LL,
             "https://huggingface.co/unsloth/gemma-3-12b-it-GGUF/resolve/d15e4c7dc21dc55d56bf8549db57a71ad8a2a35d/gemma-3-12b-it-UD-Q4_K_XL.gguf",
             "68d0b2d09575a5ad04c71c61598d1a74b63d26db89cc6e379314ade5f3beb0b3"},
            {"--embeddings-connectors", "ltx-2.3-22b-dev_embeddings_connectors.safetensors", 2312144712LL,
             "https://huggingface.co/unsloth/LTX-2.3-GGUF/resolve/96e8ed4925ead3db9ff4d0084f165ef6a74f28d0/text_encoders/ltx-2.3-22b-dev_embeddings_connectors.safetensors",
             "a5c5148788d8d9d5d1e650e4cbf3502a46a2f7f975ce70c59082732c8905a8ae"},
            {"--vae", "ltx-2.3-22b-dev_video_vae.safetensors", 1452256522LL,
             "https://huggingface.co/unsloth/LTX-2.3-GGUF/resolve/96e8ed4925ead3db9ff4d0084f165ef6a74f28d0/vae/ltx-2.3-22b-dev_video_vae.safetensors",
             "8732bb70cf4343541815f45c9f90f5ff0519d679bd63483afc27bf79a08d3f4e"},
            {"--audio-vae", "ltx-2.3-22b-dev_audio_vae.safetensors", 364853140LL,
             "https://huggingface.co/unsloth/LTX-2.3-GGUF/resolve/96e8ed4925ead3db9ff4d0084f165ef6a74f28d0/vae/ltx-2.3-22b-dev_audio_vae.safetensors",
             "d7711812d9387ce940c2cd5d65a4f5a1e57bf6087cf618d89b56dd3c722c4dea"}}},
        {"minimax-h3", "MiniMax H3 FL2VA", "MiniMax-H3 Community", {
            {"--diffusion-model", "minimax_h3_fl2va-Q4_K_M.gguf", 18779848448LL,
             "https://huggingface.co/leejet/MiniMax-H3-GGUF/resolve/eee1dd2f05b755b28bd1b785925cbfeebfcba9d9/minimax_h3_fl2va-Q4_K_M.gguf",
             "a25ee3184dd56e7fc5c8db1508d2e48a7e3c92919b516935c6059e4228e16107"},
            {"--llm", "qwen3vl_32b_minimax_h3-Q4_K_M.gguf", 18218065024LL,
             "https://huggingface.co/leejet/MiniMax-H3-GGUF/resolve/eee1dd2f05b755b28bd1b785925cbfeebfcba9d9/qwen3vl_32b_minimax_h3-Q4_K_M.gguf",
             "11e6efe70a57ce7f4838c47bdbd1a1c4b8ce10e2b7747f1b065990b70f4b05fc"},
            {"--vae", "minimax_h3_video_vae_fp16.safetensors", 5207808496LL,
             "https://huggingface.co/Comfy-Org/MiniMax-H3/resolve/4b53a35191437de05370da548e59aeabe2a5a09a/vae/minimax_h3_video_vae_fp16.safetensors",
             "7c1f131492e7eddacaac9069a61b81bdd39de5cc96561e677c5eab1cdce5e522"},
            {"--audio-vae", "minimax_h3_audio_vae_fp32.safetensors", 605254808LL,
             "https://huggingface.co/Comfy-Org/MiniMax-H3/resolve/4b53a35191437de05370da548e59aeabe2a5a09a/vae/minimax_h3_audio_vae_fp32.safetensors",
             "8e505d95dd1561d47abd43d4238fd40d9bb1ae9e147ed0a4cba778d76ae4db48"}}}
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
    const int size = generation["size"].toInt(wan && !generation.contains("large") ? 832 : legacy);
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
    auto negative = options["negativePrompt"].toString().trimmed();
    if (wan && negative.isEmpty() && generation["avoidArtifacts"].toBool(true))
        negative = QStringLiteral("out of focus, blurry details, low resolution, compression artifacts, "
                                  "overexposure, flicker, warped faces, deformed hands, duplicate limbs, text, watermark");
    QJsonArray files;
    for (const auto &weight : model.weights) files.append(weight.filename);
    int defaultSteps = 12;
    if (detail) defaultSteps = 36;
    else if (size == 640) defaultSteps = 20;
    return {{"width", width}, {"height", height}, {"frames", frames}, {"fps", 24},
            {"seed", generation["seed"].toInt(42)}, {"steps", generation["steps"].toInt(defaultSteps)},
            {"size", size}, {"anchor", anchor}, {"lowMemory", wan && generation["lowMemory"].toBool(true)},
            {"negativePrompt", negative}, {"compressionQuality", 98},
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
    const auto negative = parameters["negativePrompt"].toString();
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
