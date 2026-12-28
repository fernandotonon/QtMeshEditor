"""Explicit QtMesh audio installation. Only the bundled manifest chooses downloads."""
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import urllib.request
import venv


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def install(key, destination):
    if sys.version_info[:2] != (3, 12):
        raise RuntimeError("Choose Python 3.12 to install local audio tools")
    if key.startswith("qwen3-tts") and (sys.platform != "darwin" or platform.machine() != "arm64"):
        raise RuntimeError("The Qwen3-TTS MLX pack requires Apple Silicon")
    resources = Path(__file__).resolve().parent
    pack = json.loads((resources / "studio_audio_models.json").read_text())[key]
    root = Path(destination)
    root.mkdir(parents=True, exist_ok=True)
    env = root / "venv"
    print("Preparing isolated Python environment", flush=True)
    venv.create(env, with_pip=True)
    python = env / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
    subprocess.run([str(python), "-I", "-m", "pip", "install", "--disable-pip-version-check",
                    *pack["packages"]], check=True)
    for name, expected in pack["files"].items():
        target = (root if key == "kokoro" else root / "model") / name
        if target.is_file() and sha(target) == expected:
            continue
        target.parent.mkdir(parents=True, exist_ok=True)
        partial = target.with_name(target.name + ".partial")
        with urllib.request.urlopen(pack["base"] + name, timeout=120) as stream, partial.open("wb") as out:
            total = int(stream.headers.get("Content-Length", 0))
            while chunk := stream.read(2**20):
                out.write(chunk)
                progress = f"{100*out.tell()//total}%" if total else f"{out.tell()//2**20} MiB"
                print(name, progress, flush=True)
        if sha(partial) != expected:
            partial.unlink()
            raise ValueError("Integrity check failed for " + name)
        partial.replace(target)
    worker = "studio_kokoro.py" if key == "kokoro" else "studio_audio.py"
    shutil.copyfile(resources / worker, root / (worker + ".partial"))
    (root / (worker + ".partial")).replace(root / worker)


if __name__ == "__main__":
    if "qtmesh_wait_for_job" in sys._xoptions and sys.stdin.readline().strip() != "start":
        raise SystemExit("Audio installer cancelled before startup")
    install(*sys.argv[1:])
