"""Process-isolated, offline Qwen3-TTS and Whisper workers."""
from pathlib import Path
import os
import sys

os.environ["HF_HUB_OFFLINE"] = "1"
os.environ["TRANSFORMERS_OFFLINE"] = "1"
root = Path(__file__).resolve().parent


LANGUAGES = {"en-US": "english", "pt-BR": "portuguese", "es": "spanish", "it": "italian",
             "de": "german", "fr": "french", "ru": "russian"}


def speak_takes(make, text, output, retries):
    """Run make() up to `retries` times. Sampling occasionally runs away
    (long breaths, invented words): a take far longer than its text needs is
    re-rolled and the shortest is kept. Seeds are fixed, so an export repeats."""
    import mlx.core as mx
    import numpy as np
    import soundfile as sf

    expected = max(1.0, len(text) / 11.0)
    best, rate = None, 24000
    for attempt in range(retries):
        mx.random.seed(7 + attempt)
        parts = []
        for result in make():
            parts.append(np.asarray(result.audio).reshape(-1))
            rate = result.sample_rate
        samples = np.concatenate(parts) if parts else np.zeros(0)
        if not samples.size or not np.isfinite(samples).all():
            continue
        if best is None or samples.size < best.size:
            best = samples
        if samples.size / rate <= 1.6 * expected:
            break
    if best is None:
        raise ValueError("Empty or invalid Qwen audio")
    sf.write(output, best, rate, subtype="PCM_16")


def clone(language, sample, sample_text, script, output):
    """Speak in the voice of a narrator sample (Base model), so every line of a
    film has the same voice. The sample's delivery carries over."""
    from mlx_audio.tts.utils import load_model

    model = load_model(str(root / "model"))
    text = Path(script).read_text(encoding="utf-8")
    reference = Path(sample_text).read_text(encoding="utf-8").strip()
    speak_takes(lambda: model.generate(text=text, ref_audio=sample, ref_text=reference,
                                       lang_code=LANGUAGES[language], temperature=0.7, max_tokens=1200),
                text, output, 3)


def narrate(language, speaker, script, output, direction=None):
    from mlx_audio.tts.utils import load_model

    model = load_model(str(root / "model"))
    languages = LANGUAGES
    text = Path(script).read_text(encoding="utf-8")
    # A delivery direction (emotion, pace, pitch) is honoured by the 1.7B model.
    instruct = Path(direction).read_text(encoding="utf-8").strip() if direction else ""
    speak_takes(lambda: model.generate_custom_voice(text=text, speaker=speaker, instruct=instruct or None,
                                                    temperature=0.7 if instruct else None,
                                                    language=languages[language], max_tokens=1200),
                text, output, 3 if instruct else 1)


def transcribe(language, audio):
    from faster_whisper import WhisperModel

    model = WhisperModel(str(root / "model"), device="cpu", compute_type="int8",
                         local_files_only=True, cpu_threads=4)
    segments, _ = model.transcribe(audio, language=language.split("-")[0], beam_size=5)
    print(" ".join(segment.text.strip() for segment in segments).strip(), flush=True)


if __name__ == "__main__":
    {"speak": narrate, "clone": clone, "transcribe": transcribe}[sys.argv[1]](*sys.argv[2:])
