# Local neural narration

The optional [Kokoro ONNX runtime](https://github.com/thewh1teagle/kokoro-onnx) runs in a dedicated process. No model or Python environment ships with Studio. Check the [model card](https://huggingface.co/hexgrad/Kokoro-82M), [voices](https://huggingface.co/hexgrad/Kokoro-82M/blob/main/VOICES.md) and runtime dependency licenses before distribution.

## Languages

Studio narrates English (US), Brazilian Portuguese, German, Russian, French, Polish, Turkish,
Spanish and Italian. Qwen3-TTS speaks all of them except Polish and Turkish, where Studio offers
Kokoro, the Mac's own voices or eSpeak NG instead. Kokoro has English, Portuguese, Spanish,
Italian and French voices.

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
* **Qwen3-TTS 1.7B** uses the [MLX 8-bit 1.7B CustomVoice model](https://huggingface.co/mlx-community/Qwen3-TTS-12Hz-1.7B-CustomVoice-8bit)
  (Apache 2.0, Apple Silicon, 3.1 GB). It is the only voice that follows a **Delivery** direction. Measured on one
  line: "slow, low, grave storyteller" gave 121 Hz and 5.5 s against 141 Hz and 3.5 s with no direction; "shout
  angrily" gave 229 Hz and 3.0 s. The 0.6B model does not follow directions reliably, so Studio never sends it one.
  Its speakers are not native Portuguese speakers: check Brazilian Portuguese pronunciation, or keep Kokoro there.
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
* **Qwen3-TTS 1.7B Base** uses the [MLX 8-bit 1.7B Base model](https://huggingface.co/mlx-community/Qwen3-TTS-12Hz-1.7B-Base-8bit)
  (Apache 2.0, Apple Silicon, 3.1 GB) for the **Narrator sample** voice: every line is cloned from one recording,
  so the whole film keeps one voice.

## One narrator voice for the whole film

Directed voices change a little from line to line: a direction such as "old storyteller" is read as a request for
a different speaker. For one voice across a film, choose **Qwen3 1.7B · Narrator sample** as the narrator.

* **Create sample** records a neutral sentence in the chosen speaker, with the description as its direction
  (needs the Qwen3-TTS 1.7B pack), stores it under `<project>.qtstudio.media/voices/` and switches the narrator to it.
  **Use a recording…** takes your own audio instead; type its exact words in the transcript box.
* Every line copies the sample's voice and its delivery: an expressive sample gives an expressive film, a flat one a
  flat film. Line delivery directions are not used with this voice; pauses are.
* Measured on the six lines of a test film with Qwen's speaker encoder (1.0 = same voice): per-line directions
  0.949 for the least similar pair of lines, one narrator description 0.970, narrator sample 0.980.
* Takes use fixed seeds, so exporting again gives the same narration.
* Create one sample per language. Cloning an English sample into German, French or Russian
  keeps the voice but also its English accent; **Create sample** asks for native pronunciation
  in the sample's language, and the cloned lines keep it.

## Directing a line

* **Delivery** (under the narration, and under each dialogue line) describes emotion, pace and pitch in plain
  words, for example "unhurried, low and sorrowful". Describe a mood, not a character: "old storyteller" changes
  the speaker. English directions work for every language. Only the Qwen3-TTS 1.7B voices use it.
* **Pauses**: write `[pause 0.6]` in the narration or dialogue for an exact silence of that many seconds (up to 10).
  A pause at the start delays the first words. Each phrase is voiced on its own and its own leading and trailing
  silence is trimmed, so the written pause is the real gap. Keep phrases to a clause or a sentence: one-word
  fragments make expressive voices drag. For a short beat inside a sentence, use an ellipsis instead.
  Subtitles never show the markers.
* Directed takes vary in length. A take much longer than its text needs is re-rolled (up to three times, keeping
  the shortest). A line that overruns its shot by up to 15 % is tempo-fitted to the shot without changing pitch;
  the progress log says by how much. Longer overruns still stop the export.
