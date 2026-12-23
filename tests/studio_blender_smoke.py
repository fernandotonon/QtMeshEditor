"""Run with the Studio CLI path and an installed Blender. No downloads."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def run(*args, **kwargs):
    return subprocess.run(args, check=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, timeout=180, **kwargs).stdout


def main(renderer, work):
    blender = os.environ.get("QTMESH_BLENDER") or shutil.which("blender")
    assert blender, "Set QTMESH_BLENDER to an installed executable"
    scene = work / "camera cut.blend"
    script = work / "scene.py"
    script.write_text("""
import bpy, sys
scene = bpy.context.scene
cube = scene.objects["Cube"]
cube.location.x = -1
cube.keyframe_insert(data_path="location", frame=1)
cube.location.x = 1
cube.keyframe_insert(data_path="location", frame=25)
bpy.ops.wm.save_as_mainfile(filepath=sys.argv[-1])
""", encoding="utf-8")
    run(blender, "--background", "--factory-startup", "--disable-autoexec",
        "--python-exit-code", "1", "--python", script, "--", scene)
    before = scene.read_bytes()
    (work / "model.obj").write_text("v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\n"
                                    "f 1 3 2\nf 1 2 4\nf 1 4 3\nf 2 3 4\n", encoding="utf-8")
    shots = [dict(id=str(i), source=source, seconds=1, motion="Fit", selected="", takes=[],
                  lines={}, characterIds=[], generation={"provider": "blender.cycles",
                  "blender": {"samples": 4, "move": "arc", "cpu": True}})
             for i, source in enumerate((scene.name, "model.obj"))]
    doc = dict(id="blender", version=1, shots=shots, settings=dict(width=320, height=180, fps=4),
               tracks=dict(speech=False), languages=["en-US"], characters=[], exports=[], jobs=[])
    path = work / "test.qtstudio"
    path.write_text(json.dumps(doc), encoding="utf-8")
    missing = dict(os.environ, QTMESH_BLENDER=str(work / "absent"))
    failure = subprocess.run([renderer, path, "--approve-missing"], env=missing,
                             capture_output=True, text=True, timeout=15)
    assert failure.returncode == 1 and "Blender unavailable" in failure.stderr
    log = run(renderer, path, "--approve-missing", env=dict(os.environ, QTMESH_BLENDER=blender))
    assert log.count("frame 4 of 4") >= 2
    assert scene.read_bytes() == before
    for shot in json.loads(path.read_text(encoding="utf-8"))["shots"]:
        take = shot["takes"][0]
        assert take["provider"] == "blender.cycles" and shot["selected"] == take["id"]
        folder = work / take["generation"]["frames"]
        assert len(list(folder.glob("render-*.png"))) == 4
        frames = run("ffmpeg", "-v", "error", "-i", work / take["file"], "-f", "framemd5", "-")
        hashes = [row.split(",")[-1] for row in frames.splitlines() if not row.startswith("#")]
        assert len(hashes) == 4 and len(set(hashes)) > 1
    print("Blender discovery, animated scene, camera arc, frame preservation and take export passed")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Studio Blender ") as directory:
        main(Path(sys.argv[1]).resolve(), Path(directory))
