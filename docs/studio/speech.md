# Local neural narration

The optional [Kokoro ONNX runtime](https://github.com/thewh1teagle/kokoro-onnx) runs in a dedicated process. No model or Python environment ships with Studio. Check the [model card](https://huggingface.co/hexgrad/Kokoro-82M), [voices](https://huggingface.co/hexgrad/Kokoro-82M/blob/main/VOICES.md) and runtime dependency licenses before distribution.

## Install through AI Model Settings

In **QtMesh Models**, select **Install** beside each desired Studio audio pack. The installer
needs Python 3.12 on PATH (also checks Homebrew on macOS). It creates separate virtual
environments, installs runtime dependencies from PyPI and checks downloaded model files
against SHA-256 hashes in `scripts/studio_audio_models.json`. Allow extra disk space for
packages. Once installed, generation and transcription run locally. Remove a pack by closing
Studio and deleting only its folder under the application data directory in `studio/tools`.

* **Kokoro** runs on CPU. Select a narrator per language and preview before exporting.
* **Qwen3-TTS** uses the [MLX 4-bit CustomVoice model](https://huggingface.co/mlx-community/Qwen3-TTS-12Hz-0.6B-CustomVoice-4bit)
  on Apple Silicon. Portuguese pronunciation may differ from Brazilian Portuguese.
  Try short lines and leave room for timing variations between generations.
* **Whisper Tiny** uses [faster-whisper](https://huggingface.co/Systran/faster-whisper-tiny)
  on CPU. Attach a recording to the shot in the correct language, choose **Draft subtitle
  with Whisper**, correct the draft and press **Apply**. This produces one subtitle per
  shot. Attaching a recording overrides generated speech for that shot and language.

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
