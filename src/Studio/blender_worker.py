"""Blender background worker. The only input is a data file written by Studio."""
import json
from math import cos, floor, radians, sin
from pathlib import Path

import bpy
from mathutils import Vector


def accelerator(scene):
    scene.cycles.device = "CPU"
    cycles = bpy.context.preferences.addons.get("cycles")
    if not cycles:
        return
    prefs = cycles.preferences
    for backend in ("METAL", "OPTIX", "CUDA", "HIP", "ONEAPI"):
        try:
            prefs.compute_device_type = backend
            prefs.refresh_devices()
        except (TypeError, RuntimeError, ValueError):
            continue
        if any(d.type == backend for d in prefs.devices):
            for device in prefs.devices:
                device.use = device.type == backend
            scene.cycles.device = "GPU"
            return


def select_action(scene, name):
    if not name:
        return
    found = False
    for obj in scene.objects:
        data = obj.animation_data
        if not data:
            continue
        for track in data.nla_tracks:
            track.mute = track.name != name
            if not track.mute:
                data.action = None
                found = True
    if not found:
        names = sorted({track.name for obj in scene.objects if obj.animation_data
                        for track in obj.animation_data.nla_tracks})
        raise ValueError("No matching animation. Available tracks: " + ", ".join(names))


def stage(path, params, fps):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.fps = fps
    if path.suffix.lower() == ".obj":
        bpy.ops.wm.obj_import(filepath=str(path))
    else:
        bpy.ops.import_scene.gltf(filepath=str(path))
    select_action(scene, params.get("action", "").strip())
    scene.frame_set(scene.frame_start)
    deps = bpy.context.evaluated_depsgraph_get()
    points = [obj.matrix_world @ Vector(p) for obj in deps.objects
              if obj.type == "MESH" and not obj.hide_render for p in obj.bound_box]
    if not points:
        raise ValueError("The scene has no visible mesh")
    low = Vector(map(min, zip(*points)))
    high = Vector(map(max, zip(*points)))
    center = (high + low) / 2
    radius = max((p - center).length for p in points)
    if radius < 0.00001:
        raise ValueError("The mesh has no extent")
    scene.world = bpy.data.worlds.new("Studio sky")
    scene.world.color = (0.026, 0.038, 0.07)
    bpy.ops.mesh.primitive_plane_add(size=radius * 90, location=(center.x, center.y, low.z - radius * 0.002))
    floor_material = bpy.data.materials.new("Slate")
    floor_material.diffuse_color = (0.04, 0.046, 0.065, 1)
    bpy.context.object.data.materials.append(floor_material)
    palettes = {"studio": ((1, .87, .72), (.53, .7, 1), (1, .91, .75)),
                "fire": ((1, .34, .075), (.25, .47, 1), (1, .14, .03)),
                "moon": ((.39, .63, 1), (.23, .35, .62), (1, .48, .2))}
    colors = palettes[params.get("lighting", "studio")]
    for color, delta, energy in zip(colors, [(-2, -2.6, 2.5), (2, -2, 1), (1, 2, 2)], [236, 120, 350]):
        pos = center + Vector(delta) * radius
        bpy.ops.object.light_add(type="AREA", location=pos)
        light = bpy.context.object
        light.rotation_euler = (center - pos).to_track_quat("-Z", "Y").to_euler()
        light.data.color = color
        light.data.energy = energy * radius ** 2
        light.data.size = 2 * radius
    bpy.ops.object.camera_add()
    scene.camera = bpy.context.object
    scene.camera.data.clip_start = radius * .005
    scene.camera.data.clip_end = radius * 120
    scene.camera.data.lens = 55
    return scene, center, radius


def position_camera(scene, center, radius, camera, movement, t):
    sweep = {"still": 0, "orbit": 360, "arc": 60, "push": 0, "pull": 0}[movement]
    yaw = radians(camera.get("azimuth", 25) + sweep * t)
    pitch = radians(camera.get("elevation", 12))
    view = Vector((sin(yaw) * cos(pitch), -cos(yaw) * cos(pitch), sin(pitch)))
    cam = scene.camera
    frame = cam.data.view_frame(scene=scene)[0]
    slope = min(abs(frame.x), abs(frame.y)) / abs(frame.z)
    distance = radius * (1 + 1 / slope ** 2) ** .5 * 1.045
    if movement in ("push", "pull"):
        distance *= 1 + .4 * (t if movement == "pull" else 1 - t)
    cam.location = center + view * distance
    cam.rotation_euler = (-view).to_track_quat("-Z", "Y").to_euler()


MAX_FRAMES = 3600


def main():
    config = Path(__file__).with_name("render.json")
    job = json.loads(config.read_text(encoding="utf-8"))
    count = job["frames"]
    if type(count) is not int or not 1 <= count <= MAX_FRAMES:
        raise ValueError("Expected 1 to 3600 Blender frames")
    output = Path(job["output"])
    source = Path(job["source"])
    settings, params = job["settings"], job["params"]
    fps = settings["fps"]
    authored = source.suffix.lower() == ".blend"
    if authored:
        bpy.ops.wm.open_mainfile(filepath=str(source), load_ui=False, use_scripts=False)
        scene = bpy.context.scene
        if not scene.camera:
            raise ValueError("Add an active camera to the Blender scene")
    else:
        scene, center, radius = stage(source, params, fps)
    render = scene.render
    render.engine = "CYCLES"
    render.use_compositing = False
    render.use_sequencer = False
    render.use_border = False
    render.use_multiview = False
    render.use_persistent_data = True
    render.resolution_x, render.resolution_y = settings["width"], settings["height"]
    render.resolution_percentage = 100
    render.pixel_aspect_x = render.pixel_aspect_y = 1
    render.image_settings.file_format = "PNG"
    render.image_settings.color_mode = "RGB"
    render.image_settings.color_depth = "8"
    render.use_file_extension = True
    scene.cycles.samples = params.get("samples", 8)
    scene.cycles.use_denoising = True
    if not authored:
        scene.cycles.max_bounces = 3
    scene.cycles.device = "CPU"
    if not params.get("cpu", False):
        accelerator(scene)
        if scene.cycles.device == "GPU" and hasattr(scene.cycles, "denoising_use_gpu"):
            scene.cycles.denoising_use_gpu = True
            scene.cycles.denoising_prefilter = "FAST"
    start = scene.frame_start + params.get("offset", 0)
    for i in range(MAX_FRAMES):
        if i >= count:
            break
        frame = start + i * render.fps / render.fps_base / fps
        scene.frame_set(floor(frame), subframe=frame - floor(frame))
        if not authored:
            position_camera(scene, center, radius, job["camera"], params.get("move", "arc"), i / max(1, count - 1))
        render.filepath = str(output / f"render-{i:04}.png")
        bpy.ops.render.render(write_still=True)
        print(f"QTMESH_FRAME {i+1} {count}", flush=True)


main()
