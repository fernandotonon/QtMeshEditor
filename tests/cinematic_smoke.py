"""Offline integration test. Pass the QtMesh executable and qtmesh-studio-render."""
import threading
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

os.environ["QTMESH_NO_TELEMETRY"] = "1"
renderer, studio = map(lambda path: Path(path).resolve(), sys.argv[1:])
fixture = Path(__file__).resolve().parents[1] / "examples" / "cinematic"


def run(*cmd, failure=None):
    result = subprocess.run(cmd, capture_output=True, timeout=180)
    if failure:
        assert result.returncode and failure in result.stderr + result.stdout, result
    else:
        assert result.returncode == 0, result.stderr[-800:]
    return result.stdout


def digest(directory):
    return [hashlib.sha256(p.read_bytes()).digest()
            for p in sorted(directory.glob("frame_*.png"))]


def same_picture(left, right):
    # Fine AA and additive particles can differ by a subpixel at raster edges.
    if left.read_bytes() == right.read_bytes():
        return
    def pixels(path):
        return run("ffmpeg", "-v", "error", "-i", path, "-pix_fmt", "rgb24", "-f", "rawvideo", "-")
    a, b = pixels(left), pixels(right)
    assert len(a) == len(b) == 320 * 180 * 3
    diff = [abs(x - y) for x, y in zip(a, b)]
    assert sum(diff) < 500 and sum(x > 3 for x in diff) <= 12, (left, right, sum(diff))


def movie(path, localized=False):
    streams = json.loads(run("ffprobe", "-v", "error", "-show_streams",
                             "-of", "json", path))["streams"]
    video = streams[0]
    assert (video["codec_name"], video["width"], video["height"],
            video["nb_frames"]) == ("h264", 1920, 1080, "120")
    assert float(video["duration"]) == 5
    if localized:
        assert {s["codec_type"] for s in streams} == {"video", "audio", "subtitle"}
        audio = run("ffmpeg", "-v", "error", "-i", path, "-map", "0:a:0",
                    "-ac", "1", "-ar", "48000", "-f", "s16le", "-")
        assert not any(audio[:280000]) and any(audio[288000:300000])
    return run("ffmpeg", "-v", "error", "-i", path, "-map", "0:v:0",
               "-c", "copy", "-f", "hash", "-")


def packed_pbr_check(root):
    # An opaque, front-facing glTF swatch with a shared roughness/metalness map.
    import base64
    import struct

    def uri(kind, data):
        return f"data:{kind};base64," + base64.b64encode(data).decode()

    def swatch(color):
        png = run("ffmpeg", "-v", "error", "-f", "lavfi", "-i",
                  f"color={color}:s=16x16", "-frames:v", "1", "-c:v", "png", "-f", "image2pipe", "-")
        return {"uri": uri("image/png", png)}

    vertices = [(-1,-1), (1,-1), (1,1), (-1,-1), (1,1), (-1,1)]
    data = b"".join(struct.pack("<8f", x, y, 0, 0, 0, 1, (x+1)/2, (y+1)/2) for x, y in vertices)
    model = {
        "asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0}],
        "buffers": [{"uri": uri("application/octet-stream", data), "byteLength": len(data)}],
        "bufferViews": [{"buffer": 0, "byteLength": len(data), "byteStride": 32}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 6, "type": kind,
                       "byteOffset": offset} for kind, offset in (("VEC3", 0), ("VEC3", 12), ("VEC2", 24))],
        "images": [swatch("0x984325"), swatch("0xffa022")],
        "textures": [{"source": 0}, {"source": 1}],
        "materials": [{"name": "Copper", "pbrMetallicRoughness": {
            "baseColorTexture": {"index": 0}, "metallicRoughnessTexture": {"index": 1}}}],
        "meshes": [{"primitives": [{"material": 0, "attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}}]}],
    }
    model["accessors"][0].update(min=[-1, -1, 0], max=[1, 1, 0])
    (root / "sample.gltf").write_text(json.dumps(model))
    scene = {"version": 1, "camera": "Still", "cameras": [{"id": "Still", "path": "0:0,0,3>0,0,0"}],
             "objects": [{"id": "sample", "asset": "sample.gltf", "surfaceMode": "packedPbr"}],
             "look": {"environment": "studio_neutral.hdr", "linearLight": True, "curve": "Reinhard"}}
    colors = []
    for strength in (0, 1):
        scene["look"]["reflections"] = strength
        path = root / "sample.qmscene"
        path.write_text(json.dumps(scene))
        out = root / f"sample-{strength}"
        run(renderer, "render-scene", path, "--resolution", "128x128", "--end", "1", "-o", out)
        rgb = run("ffmpeg", "-v", "error", "-i", out / "frame_000000.png", "-vf", "crop=2:2",
                  "-pix_fmt", "rgb24", "-f", "rawvideo", "-")
        colors.append(tuple(rgb[:3]))
    assert colors[1][0] > colors[0][0] and colors[1][0] > colors[1][2], colors

    # Actor reflections override the scene without changing the environment.
    scene["objects"][0]["reflections"] = 0
    path.write_text(json.dumps(scene))
    run(renderer, "render-scene", path, "--resolution", "128x128", "--end", "1", "-o", root / "override")
    assert digest(root / "override") == digest(root / "sample-0")
    del scene["objects"][0]["reflections"]

    # Different GLBs commonly use *1 for different packed maps. A second
    # model outside the camera must not change the first model's shading.
    model["materials"][0]["name"] = "Other"
    model["images"][1] = swatch("0xff12ff")
    (root / "other.gltf").write_text(json.dumps(model))
    scene["objects"].append({"id": "other", "asset": "other.gltf",
                             "position": [30, 0, 0], "surfaceMode": "packedPbr"})
    for order in ("first", "last"):
        path.write_text(json.dumps(scene))
        out = root / order
        run(renderer, "render-scene", path, "--resolution", "128x128", "--end", "1", "-o", out)
        assert digest(out) == digest(root / "sample-1"), order
        scene["objects"].reverse()

    # A white map pushes the plane toward the camera, increasing its silhouette.
    # Black and disabled maps must preserve the original image.
    for color, amount in (("white", 0), ("black", .1), ("white", .1)):
        (root / "height.png").write_bytes(base64.b64decode(swatch(color)["uri"].split(",")[1]))
        scene["objects"][0].update(heightMap="height.png", displacement=amount)
        path.write_text(json.dumps(scene))
        out = root / f"height-{color}-{amount}"
        run(renderer, "render-scene", path, "--resolution", "128x128", "--end", "1", "-o", out)
        assert (digest(out) != digest(root / "sample-1")) == (color == "white" and amount != 0)

    # A tilted tangent-space normal changes shading only in the opt-in mode.
    model["images"].append(swatch("0xf080bf"))
    model["textures"].append({"source": 2})
    model["materials"][0]["normalTexture"] = {"index": 2}
    (root / "other.gltf").write_text(json.dumps(model))
    scene["objects"] = [{"asset": "other.gltf", "id": "detail"}]
    for mode in ("packedPbr", "packedPbrNormal"):
        scene["objects"][0]["surfaceMode"] = mode
        path.write_text(json.dumps(scene))
        run(renderer, "render-scene", path, "--resolution", "128x128", "--end", "1", "-o", root / mode)
    assert digest(root / "packedPbr") != digest(root / "packedPbrNormal")


def ray_check(root):
    # The emissive quad is behind the camera. Screen-space reflections and
    # an emissive sprite over the original image cannot pass this test.
    (root / "mirror.obj").write_text("v -1 -1 0\nv 1 -1 0\nv 1 1 0\nv -1 1 0\nf 1 2 3\nf 1 3 4\n")
    mirror = {"id": "mirror", "asset": "mirror.obj", "color": [0, 0, 0],
              "rayReflection": 1, "rayRoughness": 0}
    source = {"id": "lamp", "asset": "mirror.obj", "position": [0, 0, 5],
              "color": [1, 0, 0], "emission": 1}
    path = root / "trace.qmscene"
    scene = {"version": 1, "camera": "Still", "frames": 1,
             "cameras": [{"id": "Still", "path": "0:0,0,3>0,0,0"}],
             "objects": [mirror, source], "lights": {"version": 1, "lights": [], "ambient": [0, 0, 0]}}
    for mode, backend in (("raster", "auto"), ("reflections", "auto"), ("path", "auto"),
                          ("reflections", "cpu"), ("path", "cpu"), ("path", "metal"), ("path", "vulkan")):
        scene["look"] = dict(tracing=mode, raySamples=24, adaptiveSampling=True, sampleEmitters=True, traceNormals=True,
                             rayBounces=1, hdr=True, linearLight=True, traceBackend=backend)
        path.write_text(json.dumps(scene))
        out = root / (mode + backend)
        result = subprocess.run([renderer, "render-scene", path, "--resolution", "128x128", "-o", out],
                                capture_output=True, timeout=180,
                                env={k:v for k,v in os.environ.items() if k != "QTMESH_TRACE_BACKEND"})
        assert result.returncode == 0, result.stderr[-800:]
        if mode != "raster":
            assert b"QTMESH_TRACE_BACKEND " in result.stderr
        if backend == "cpu":
            assert b"QTMESH_TRACE_BACKEND cpu" in result.stderr
        if backend == os.getenv("QTMESH_REQUIRE_GPU"):
            assert b"QTMESH_TRACE_BACKEND cpu" not in result.stderr, result.stderr[-800:]
        pixel = run("ffmpeg", "-v", "error", "-i", out / "frame_000000.png", "-vf", "crop=2:2",
                    "-pix_fmt", "rgb24", "-f", "rawvideo", "-")[:3]
        assert (pixel[0] > 150 and pixel[1] < 30) == (mode != "raster"), (mode, pixel)


def banner_check(root):
    # An upright subdivided strip viewed obliquely, without a camera or object track.
    obj = root / "banner.obj"
    lines = [f"v {x} {y} 0" for y in (0, .5, 1) for x in (-.25, 0, .25)]
    for n in (1, 2, 4, 5):
        lines.extend((f"f {n} {n+1} {n+4}", f"f {n} {n+4} {n+3}"))
    obj.write_text("\n".join(lines) + "\n")
    banner = {"asset": obj.name, "id": "flag", "color": [1, .5, .1], "emission": .4}
    scene = {"version": 1, "frames": 24, "fps": 24, "camera": "Still",
             "cameras": [{"id": "Still", "path": "0:1,.5,1.5>0,.5,0", "fov": 40}],
             "objects": [banner]}
    path = root / "wind.qmscene"
    cmd = [renderer, "render-scene", path, "--resolution", "320x180"]
    path.write_text(json.dumps(scene))
    run(*cmd, "--end", "2", "-o", root / "still")
    same_picture(root / "still/frame_000000.png", root / "still/frame_000001.png")
    # A field persists beyond the 1.5-second local plume and seeks deterministically.
    field = {"type": "emberField", "frame": 0, "position": [0, .5, 0],
             "fieldSize": [2, 2, 2], "count": 128, "seed": 23}
    path.write_text(json.dumps(dict(scene, frames=48, events=[field])))
    run(*cmd, "--start", "40", "--end", "42", "-o", root / "field")
    run(*cmd, "--start", "41", "--end", "42", "-o", root / "field-seek")
    same_picture(root / "field/frame_000041.png", root / "field-seek/frame_000041.png")
    assert len(set(digest(root / "field") + digest(root / "still")[:1])) == 3
    field["fieldSize"][0] = 0
    path.write_text(json.dumps(dict(scene, events=[field])))
    run(*cmd, "--end", "1", "-o", root / "invalid-field", failure=b"ember field size")
    # Translate a cage over a stationary mesh, then return to its rest pose.
    grid = dict(schema="qtmesh-lattice-v1", resolution=[2, 2, 2], origin=[-1, 0, -1], size=[2, 1, 2],
                points=[v for z in (-1, 1) for y in (0, 1) for x in (-1, 1) for v in (x+.2, y, z)])
    banner["lattice"] = dict(grid=grid, keys=[dict(frame=f, strength=w) for f, w in [(0, 0), (2, 1), (4, 0)]])
    path.write_text(json.dumps(scene))
    run(*cmd, "--end", "5", "-o", root / "lattice")
    same_picture(root / "lattice/frame_000000.png", root / "lattice/frame_000004.png")
    assert digest(root / "lattice")[0] != digest(root / "lattice")[2]
    run(*cmd, "--start", "1", "--end", "2", "-o", root / "lattice-seek")
    same_picture(root / "lattice/frame_000001.png", root / "lattice-seek/frame_000001.png")
    del banner["lattice"]
    banner["bannerWind"] = 1.5
    path.write_text(json.dumps(scene))
    run(*cmd, "--end", "7", "-o", root / "wind")
    frames = digest(root / "wind")
    assert len(frames) == 7 and frames[0] != frames[6]
    run(*cmd, "--start", "6", "--end", "7", "-o", root / "wind-seek")
    same_picture(root / "wind/frame_000006.png", root / "wind-seek/frame_000006.png")
    banner["bannerWind"] = 10
    path.write_text(json.dumps(scene))
    run(*cmd, "--end", "1", "-o", root / "wind-invalid", failure=b"banner wind")


with TemporaryDirectory() as tmp:
    root = Path(tmp) / "forge demo"
    shutil.copytree(fixture, root)
    banner_check(root)
    scene = root / "forge.qmscene"
    cmd = [renderer, "render-scene", scene, "--resolution", "320x180", "--camera", "Wide"]
    for name in ("a", "b"):
        run(*cmd, "--output", root / name)
    frames = digest(root / "a")
    assert len(frames) == len(digest(root / "b")) == 120
    for frame in (root / "a").glob("frame_*.png"):
        same_picture(frame, root / "b" / frame.name)
    assert frames[0] != frames[45] != frames[72]
    run(*cmd, "--start", "72", "--end", "73", "-o", root / "seek")
    same_picture(root / "a/frame_000072.png", root / "seek/frame_000072.png")

    run(*cmd, "--start", "72", "--end", "73", "--passes", "all", "-o", root / "passes")
    same_picture(root / "seek/frame_000072.png", root / "passes/frame_000072.png")
    pose = json.loads((root / "passes/pose_000072.json").read_text())
    assert pose["frame"] == 72 and pose["camera"] == "Wide" and pose["fps"] == 24
    actors = {a["id"]: a for a in pose["objects"]}
    hand = next(b for b in actors["smith"]["bones"] if b["name"] == "Hand")
    assert hand["position"] == actors["hammer"]["position"]
    for name in ("depth", "normal", "mask"):
        png = root / f"passes/{name}_000072.png"
        data = run("ffmpeg", "-v", "error", "-i", png, "-pix_fmt",
                   "rgb24" if name == "normal" else "gray16le", "-f", "rawvideo", "-")
        assert len(data) == 320 * 180 * (3 if name == "normal" else 2)
        assert len(set(data)) > 2
        if name == "mask":
            labels = {int.from_bytes(data[i:i+2],"little") for i in range(0,len(data),2)}
            assert {actors[k]["label"] for k in ("hammer","smith","anvil")} <= labels
            assert max(labels) <= len(actors)
    print("Conditioning and attachment checks passed", flush=True)

    run(renderer, "--verbose", "render-scene", scene, "--fps", "30",
        "--resolution", "160x90", "--start", "148", "-o", root / "retimed")
    assert len(digest(root / "retimed")) == 2
    marker = root / "stop"
    with subprocess.Popen([*cmd, "-o", root / "partial", "--cancel-file", marker],
                          stdout=subprocess.DEVNULL, stderr=subprocess.PIPE) as process:
        # Bound the wait even if the renderer never reports its first frame.
        def cancel_after_frame():
            for line in process.stderr:
                if b"QTMESH_FRAME" in line:
                    marker.touch()
                    break
        reader = threading.Thread(target=cancel_after_frame)
        reader.start()
        try:
            process.wait(timeout=60)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
            reader.join()
        assert b"Cancelled" in process.stderr.read()
        assert process.returncode and 0 < len(digest(root / "partial")) < 120

    original = scene.read_text()
    for name, invalid, message in [("hammer.obj", "lost.obj", b"lost.obj"),
                                   ("Hand", "Unknown", b"unknown bone")]:
        scene.write_text(original.replace(name, invalid))
        run(*cmd, "-o", root / "invalid", failure=message)
    variant = json.loads(original)
    variant["events"] += [
        {"frame": 64, "type": preset, "position": [.65, 0, 0], "emitter": "hammer", "seed": 6}
        for preset in ("trail", "fire", "magic", "embers", "dust", "smoke", "sparks")]
    variant["cuts"] = [{"frame": 68, "camera": "Wide"}]
    variant["cameras"][1]["orbit"] = 8
    scene.write_text(json.dumps(variant))
    for first, label in ((64, "effects"), (85, "direct")):
        run(*cmd[:-2], "--start", str(first), "--end", "86", "-o", root / label)
    same_picture(root / "effects/frame_000085.png", root / "direct/frame_000085.png")
    assert digest(root / "direct") != frames[85:86]
    variant["look"] = {"hdr": True, "volumes": True, "shadows": .45, "curve": "Reinhard"}
    variant["objects"][2]["collider"] = True
    variant["lightTracks"] = [
        {"keys": [{"frame": 0, "direction": [1,1,1], "color": [1,.5,.1]},
                  {"frame": 96, "direction": [-1,1,1], "color": [.1,.5,1]}]},
        {"keys": [{"frame": 0, "direction": [-.4,1,-.5], "color": [.2,.1,.3]}]}
    ]
    scene.write_text(json.dumps(variant))
    run(*cmd[:-2], "--start", "84", "--end", "86", "-o", root / "volume")
    run(*cmd[:-2], "--start", "85", "--end", "86", "-o", root / "volume-seek")
    same_picture(root / "volume/frame_000085.png", root / "volume-seek/frame_000085.png")
    assert digest(root / "volume-seek") != digest(root / "direct")
    lit = json.loads(original)
    lit["look"] = {"environment": "studio_neutral.hdr", "curve": "ACES", "shadows": .45,
                   "occlusion": .7, "aperture": 1.3, "fog": .025, "shutter": .4, "bloom": .8}
    scene.write_text(json.dumps(lit))
    run(*cmd, "--start", "70", "--end", "74", "-o", root / "lit")
    run(*cmd, "--start", "72", "--end", "73", "-o", root / "lit-seek")
    assert len(digest(root / "lit")) == 4
    assert digest(root / "lit")[2] != frames[72]
    same_picture(root / "lit/frame_000072.png", root / "lit-seek/frame_000072.png")
    lit["look"]["shutter"] = 0
    scene.write_text(json.dumps(lit))
    run(*cmd, "--start", "70", "--end", "71", "-o", root / "sharp")
    assert digest(root / "sharp")[0] != digest(root / "lit")[0]
    if os.getenv("QTMESH_TEST_LINEAR_LIGHT") == "1":
        ray_check(root)
        packed_pbr_check(root)
        lit["look"].update(linearLight=True, bounce=1.2, reflections=.55, shutter=.4,
                           ambientFill=True, contrast=1.1)
        next(obj for obj in lit["objects"] if obj["id"] == "hammer")["polish"] = .45
        scene.write_text(json.dumps(lit))
        run(*cmd, "--start", "71", "--end", "73", "-o", root / "linear")
        run(*cmd, "--start", "72", "--end", "73", "-o", root / "linear-seek")
        same_picture(root / "linear/frame_000072.png", root / "linear-seek/frame_000072.png")
        assert digest(root / "linear")[1] != digest(root / "lit")[2]
        lit.pop("lights", None)
        for amount in (0, 2):
            lit["look"]["fill"] = amount
            scene.write_text(json.dumps(lit))
            run(*cmd, "--start", "72", "--end", "73", "-o", root / f"fill-{amount}")
        assert digest(root / "fill-0") != digest(root / "fill-2")
    scene.write_text(original)
    print("Repeat, seek, cancellation and reference checks passed", flush=True)

    project = root / "forge.qtstudio"
    produce = [studio, project, "--renderer", renderer]
    run(*produce, "--approve-missing")
    folder = next((root / "forge.qtstudio.media").glob("*/master.mp4")).parent
    master = movie(folder / "master.mp4")
    for language in ("en-US", "pt-BR"):
        assert movie(folder / (language + ".mp4"), True) == master
    print("Localized exports passed", flush=True)
    doc = json.loads(project.read_text())
    shot = doc["shots"][0]
    assert json.loads((folder / "take-1.qmscene").read_text()) == shot["takes"][0]["generation"]["scene"]
    approved = shot["selected"]
    assert approved == shot["takes"][0]["id"]
    shot["generation"]["sceneCamera"] = "Wide"
    project.write_text(json.dumps(doc))
    run(*produce, "--shot", "1")
    updated = json.loads(project.read_text())["shots"][0]
    assert updated["selected"] == approved and len(updated["takes"]) == 2
    assert updated["takes"][0] == shot["takes"][0]
    assert updated["takes"][1]["generation"]["sceneCamera"] == "Wide"
    assert updated["takes"][1]["generation"]["scene"] == json.loads(original)
    print("Regeneration preserved the approved take")
