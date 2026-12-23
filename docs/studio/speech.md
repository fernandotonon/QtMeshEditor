# Local neural narration

The optional [Kokoro ONNX runtime](https://github.com/thewh1teagle/kokoro-onnx) runs in a dedicated process. No model or Python environment ships with Studio. Check the [model card](https://huggingface.co/hexgrad/Kokoro-82M), [voices](https://huggingface.co/hexgrad/Kokoro-82M/blob/main/VOICES.md) and runtime dependency licenses before distribution.

## Optional manual setup

Use the application data directory under `studio/tools/kokoro`, or set `QTMESH_STUDIO_KOKORO` to an absolute directory before launching the app or CLI. For example, from the repository on macOS with Python 3.12 installed, create an isolated environment and install the worker.

```sh
folder="$HOME/Library/Application Support/QtMeshEditor/QtMeshEditor/studio/tools/kokoro"
mkdir -p "$folder"
python3.12 -m venv "$folder/venv"
"$folder/venv/bin/python" -m pip install kokoro-onnx==0.6.1
cp scripts/studio_kokoro.py "$folder/"
```

From the [v1.0 release](https://github.com/thewh1teagle/kokoro-onnx/releases/tag/model-files-v1.0), place the full precision `kokoro-v1.0.onnx` and `voices-v1.0.bin` files in that folder. These total approximately 354 MB in addition to the runtime. Restart Studio and select a Kokoro voice in **Language → Narrator**. Only the standard v1.0 pack is recognized. File sizes are checked for completeness, so use a trusted source. To remove the worker, switch affected projects to another voice and remove this dedicated directory.

## How it works

Studio keeps a provider, voice ID and speed percentage per language under `tracks.narrators`. The worker takes a voice ID, speed, UTF-8 script path and WAV destination. It loads the model for each line, generates audio locally and exits. The export process converts each recording to 48 kHz audio and reports lines that overrun their shot. Preview and export call the same provider. Speaker settings are independent of the shared music and effects track. Missing voices cause an error instead of automatic substitution.
