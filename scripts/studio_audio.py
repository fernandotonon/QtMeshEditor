"""Process-isolated, offline Qwen3-TTS and Whisper workers."""
from pathlib import Path
import os
import sys

os.environ["HF_HUB_OFFLINE"] = "1"
os.environ["TRANSFORMERS_OFFLINE"] = "1"
root = Path(__file__).resolve().parent


def narrate(language, speaker, script, output):
    import numpy as np
    import soundfile as sf
    from mlx_audio.tts.utils import load_model

    model = load_model(str(root / "model"))
    languages = {"en-US": "english", "pt-BR": "portuguese", "es": "spanish", "it": "italian"}
    text = Path(script).read_text(encoding="utf-8")
    parts = []
    for result in model.generate_custom_voice(text=text, speaker=speaker,
                                              language=languages[language], max_tokens=1200):
        parts.append(np.asarray(result.audio).reshape(-1))
    samples = np.concatenate(parts)
    if not samples.size or not np.isfinite(samples).all():
        raise ValueError("Empty or invalid Qwen audio")
    sf.write(output, samples, result.sample_rate, subtype="PCM_16")


def transcribe(language, audio):
    from faster_whisper import WhisperModel

    model = WhisperModel(str(root / "model"), device="cpu", compute_type="int8",
                         local_files_only=True, cpu_threads=4)
    segments, _ = model.transcribe(audio, language=language.split("-")[0], beam_size=5)
    print(" ".join(segment.text.strip() for segment in segments).strip(), flush=True)


if __name__ == "__main__":
    {"speak": narrate, "transcribe": transcribe}[sys.argv[1]](*sys.argv[2:])
