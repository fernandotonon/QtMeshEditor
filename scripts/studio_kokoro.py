"""Optional offline QtMesh Studio speech worker. No model downloads."""
from pathlib import Path
import sys
import wave

import numpy as np
from kokoro_onnx import Kokoro


def main(voice, speed, script, output):
    root = Path(__file__).resolve().parent
    languages = {"a": "en-us", "b": "en-gb", "p": "pt-br", "e": "es", "i": "it", "f": "fr-fr"}
    model = Kokoro(str(root / "kokoro-v1.0.onnx"), str(root / "voices-v1.0.bin"))
    samples, rate = model.create(Path(script).read_text(encoding="utf-8"), voice=voice,
                                 speed=int(speed) / 100, lang=languages[voice[0]])
    if not samples.size or not np.isfinite(samples).all():
        raise ValueError("Kokoro returned invalid audio")
    with wave.open(output, "wb") as audio:
        audio.setparams((1, 2, rate, 0, "NONE", "NONE"))
        audio.writeframes((np.clip(samples, -1, 1) * 32767).astype("<i2").tobytes())


if __name__ == "__main__":
    main(*sys.argv[1:])
