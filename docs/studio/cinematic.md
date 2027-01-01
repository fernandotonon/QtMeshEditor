# QtMesh Cinematic (Ogre3D)

## Try the forge shot

Copy [the entire fixture folder](../../examples/cinematic/) to a writable directory. The geometry,
clips, scene and Studio project are original MIT-licensed test assets. The checked-in models
are ready to use. Only rebuilding the models with `fixture.mjs` needs Node.

1. Open `forge.qtstudio` in Studio. The source is `forge.qmscene`. Choose **Edit scene**.
   Alternatively open the scene directly or use **Cinematic scene** in Editor's Camera tools.
2. Select the smith. Scrub to frame 59, then 72 and 85. Release the slider to preview.
   The Strike animation moves the hammer on the Hand bone. At frame 72 (3 seconds)
   an impact adds debris, camera shake and a synthesized strike. Its `material` chooses what is
   struck: `metal` (default: glowing sparks, a light flash and a ringing anvil hit), `flesh` (a dull
   thump with a faint dust puff), `wood` (a hollow knock and splinters), `stone` (a gritty crunch
   and rock chips) or `earth` (a low boom and dirt clods). `volume` (0–2) scales its sound.
   Recover takes over during the next second. Use **Play** to review motion. Play the generated take for audio.
3. Save the scene. In Studio choose **Generate take**, review the result, then approve it.
   Change the camera ID from `CloseUp` to `Wide` and generate again. The previous selection
   stays approved. Use the take list to switch back. An empty ID follows the scene's cuts.
4. Export the approved shot. English and Brazilian Portuguese use the same five seconds of
   picture with different subtitles. Speech is disabled in this fixture. Effects volume
   controls the impact independently of narration. The visual master is silent.

## Stage your own scene

Add the actor before any props. Select the animation by name (glTF clip names are listed),
choose a parent on the prop and type the bone name exactly. Transform values are local to
the parent or bone. Add transform keys at different frames. Use Undo and Redo for edits.
Use **Relink** when the file has moved. Saving checks references and writes atomically.
Keep referenced assets with the project, including external texture and buffer files.

Select a camera, edit its path and use **Cut here** at a frame. Set a cut at frame zero to
keep the first camera independent of the default. **Thirds** shows guides only in preview.
**Copy Editor lights** snapshots the current light rig. **Studio lights** restores the
renderer preset. Preview uses a temporary scene and a separate QtMesh process.

### Edit motion and light

**Play** buffers up to 120 silent frames per worker invocation at standard sampling and
640 × 360. It plays at the scene rate when frames are ready. Complex scenes can buffer or
play more slowly. **Stop** interrupts playback. **Preview** requests one 800 × 450 still
and refreshes the cache after an external asset change. The editor shares the export
evaluator and leaves the active modeling viewport untouched.

Drag a diamond on the transform, cut, effect or light row to change its frame. Click to
seek. An occupied transform, light or cut frame is protected. **Undo** reverses a move.
The transform track follows the selected object. The camera track changes camera path timing. Use **Blend (s)** to set crossfade length.
**Path map** overlays a top view. Drag blue camera or orange target handles in X/Z.
Use **Key here** to copy the nearest camera key at the playhead, then drag its handles.
The text field controls height and key times in seconds. The overlay connects control
points with straight lines even when the final motion uses spline interpolation.

**Light keys…** adds up to four directional lights. Set the vector toward the source
and RGB intensity at each key. The renderer eases between keys in scene time and holds
the first and last values outside the keyed range. These lights supplement the base rig.
Use **Remove key** on the last remaining key to delete a light.

### Local direction

**Direct…** takes a brief and a local GGUF model. Use an inference-enabled build or set
`QTMESH_DIRECTOR_EXECUTABLE` to the absolute path of a trusted inference-enabled QtMesh
binary with the same `canvas-plan` protocol. Only the brief and stage metadata are sent
to that local process. Review and edit the JSON before applying. The proposal can change
the selected actor and other unparented actors, clips, offsets, camera path and duration,
and add cuts and effects. Actor IDs, clips, cut cameras, event targets and times are
validated. Camera timestamps are seconds, cuts and events use frame numbers.
Keyed transforms still take precedence. Applying is one undoable edit. Save and generate
separately. A valid result can still miss artistic directions, so preview before approval.

In Canvas search **Import scene** → **Assign clip** → **Render shot**. Enter
`smith:Strike` for the clip and optionally `Wide` for the camera. Scene artifacts rebase
relative paths. Re-running rereads external assets. Select a scene or movie from Canvas
in Studio. The movie is a flattened clip. Use the scene for editable settings and event audio.

### Conditioning passes

Use **Render conditioning** in place of **Render shot** for an RGB movie with sidecars.
Connect **RGB frame**, **Depth frame**, **Normal frame**, **Instance mask** or **Pose and
camera** to extract a zero-based frame as an image or JSON artifact. Only RGB works on
a plain Render shot. Extracting another frame reuses the existing render. Rerun the
render node or the full graph to pick up externally edited assets. No data is automatically submitted to an AI provider.
Studio also exposes **Export conditioning passes** (`generation.conditioning`).
Select **Open take frames…** to inspect files for the reviewed cinematic take.
The equivalent command for a two-frame inspection is

```sh
qtmesh render-scene forge.qmscene --start 72 --end 74 --passes all -o inspection
```

| Output | Convention |
| --- | --- |
| frame_000072.png | Graded RGB at output resolution |
| depth_000072.png | 16-bit grayscale, positive eye depth × 1000, saturated at 65535, background 0 |
| normal_000072.png | Visible surface normal from depth gradients in view space, RGB encodes −1 to 1, +Z toward camera |
| mask_000072.png | 16-bit grayscale, 0 for background, object labels start at 1 in scene order |
| pose_000072.json | Camera ID, world position and orientation, vertical FOV, frame, fps, dimensions and object transforms with bone poses from each first skeleton |

World rotations are quaternions ordered W,X,Y,Z. Read consecutive JSON files to recover
the sampled camera path. Auxiliary outputs use shutter-open poses. Isolated depth passes
cost one additional render per object per frame. Transparent particles have no instance
label. Preserve the original 16-bit files, since display previews may look nearly black.
OpenGL depth access is required. Missing depth stops a conditioning export.

## Lighting and finish

In the cinematic scene window, choose **Look…** next to **Thirds**. Pick **Daylight**
for a soft overcast fill or **Firelight** for warm highlights, sunset lighting and a
soft background. **Clean** resets the look and retains authored lights and animation.
**Apply** adds one undoable change and previews the current frame. Cancel discards all
changes in the dialog. Save the scene, then generate a new Studio take to review it
next to an approved version.

Use **Environment fill** to balance the HDR map against the existing light rig. The
worker uses the bundled HDR catalog and waits for the editor's irradiance and specular
maps before rendering. It does not download files. PBR-tagged materials use the editor's
IBL path where supported. Six directional lights sampled from the cubemap also light
legacy diffuse materials. Set fill to zero to remove those extra lights. The environment
lights the scene without replacing the sky or background mesh.

The **Cinematic** preset enables **Ambient fill**. This averages the six
compressed HDR face colors into the scene ambient light instead of creating
six directional lights. Use it when point lights such as a forge or a brazier
appear too faint with an environment enabled. The average loses directional
detail but leaves the available light slots for the scene rig. Older scenes
retain the six-light setup until you enable this option.

For a glTF or GLB actor, choose **Material → Packed PBR** when its metallic and
roughness slots reference the same image. This uses the green channel for
roughness and blue for metalness. Select an HDR environment in **Look…** and
adjust **PBR reflections**. Try 0.65 for a moonlit exterior. The worker copies
the base color and packed texture into a private material using Cook–Torrance
lighting and mesh normals. It deliberately omits tangent-space normal maps
and other texture layers. Submeshes without a compatible texture pair retain
their imported material and the worker logs a warning.

Choose **Packed PBR + normals** to retain an imported tangent-space normal
map alongside the packed texture. This adds shading detail without changing
the silhouette. Use **Packed PBR** if a rig has unreliable tangents. In either
packed mode, adjust the actor’s **Reflections** slider to catch highlights
on metal without brightening other actors. Double-click to inherit the scene
value. An HDR environment is required for these reflections.

To light an exterior, enable **Ambient fill** and place a cool light above
and behind the roof. Add a warm point light in front of the doorway and
adjust its range to limit spill onto nearby actors. Check both camera angles
before raising exposure, especially when a close-up shares the same lights.

If a rigged character shows patches of false color, select the actor and
choose **Material → Lit base color**. This keeps a single diffuse or albedo
texture, lighting and mesh normals. It bypasses normal maps, metallic and
roughness maps, other texture layers and surface polish for that actor.
It affects the whole material, including any armor sharing the skin texture.
Materials without a named diffuse or albedo texture are left alone. Choose
**Original** to restore the imported shading. Neither mode rewrites the GLB.

For metal props using older lit materials, select the actor and raise **Surface
polish**. Start at 40% for an anvil. Directional and point lights need a nonzero
specular color to produce highlights. The worker rebuilds the shader on a private
material copy. A value of zero preserves the original response. Unlit and
metallic-roughness materials retain their authored shading. The slider controls
the whole actor, including any skin or leather using legacy materials.

**Contrast** adjusts linear luminance around 18% grey after bloom and before
exposure and tone mapping. Larger values deepen shadows and brighten highlights.
Try 1.05 first and check the shadows on faces.

Choose **Look… → Cinematic** to enable floating-point capture and linear-light
processing. The worker decodes the display-referred material output before sampling,
combines shutter samples, filters shadows with a 5×5 kernel, composites volumes,
and gathers one screen-space light bounce. It applies focus blur and two scales
of highlight bloom before the final tone curve. Output is SDR. This mode requires
a floating-point render target. Disable **Linear light** for the older finish.

**Light bounce** gathers color from nearby visible pixels using depth and a
reconstructed surface normal. Start at 0.5 and check the entire camera move.
Reduce it if edges shimmer or colors bleed through thin objects. Off-screen and
occluded surfaces cannot contribute. **PBR reflections** scales environment
lighting on supported tagged materials. It requires an HDR environment and does
not reflect moving actors or change a mesh's original textures.

**Soft shadows** adds one extra depth view per animated directional light. With no
animated lights, the renderer uses one virtual key controlled by **Shadow key angle**.
Each map is centered on the subject. Shadow attenuation is weighted by lamp intensity
and applied to the composite, so it approximates per-light visibility. **Ambient
occlusion** adds small contact details from the visible depth buffer. **Focus distance**
uses scene units along the camera axis. Zero automatically follows the look-at distance.
**Motion blur** takes three camera and animation samples during the specified fraction
of a frame. Cuts and impact events stay locked to the output frame. It costs two extra
renders. Leave it off for quick revisions.

The optional version 1 `look` object supports these fields. Omitting the object keeps
the original output.

| Field | Range or values |
| --- | --- |
| hdr, volumes | Optional booleans for floating-point capture and bounded fire/smoke volumes. Both default off. |
| ambientFill | Boolean, default false. Average environment fill without extra directional lights. |
| contrast | 0.5–1.5, default 1. Values other than 1 activate linear light. |
| linearLight | Boolean, default false. Requests a float target even if hdr is omitted. |
| bounce | Screen-space bounce strength 0–3, default 0. Positive values require linear light and activate it automatically. |
| reflections | HDR environment intensity 0–2. Omit to keep material settings. |
| environment, fill | Bundled HDR filename, e.g. `sunset_outdoor.hdr`. Fill 0–2, default 0.5 when enabled. |
| curve, exposure | Off, ACES, AgX or Reinhard. Exposure −3 to +3 EV. |
| saturation, warmth | Saturation 0–2, default 1. Warmth −1 to +1. |
| shadows, occlusion | Each 0–1. Optional keyDirection is a nonzero XYZ vector toward the virtual light. |
| bloom, fog | Bloom 0–3. Fog density 0–0.3 per scene unit. |
| aperture, focus, shutter | Focus blur 0–4, focus distance 0–10000, shutter fraction 0–1. |

### Head turns and breathing

Select a rigged actor, move the playhead and choose **Key head turn…**.
Set yaw, pitch, roll and spine twist in degrees. Add a second key where
the character finishes turning. Drag a diamond on **Head turn** to retime
the movement. **Delete turn** removes the key at the current frame.

The worker samples the animation clip before applying the rotations.
It requires a bone named `Head`, shares the turn with `Neck` when present,
and uses `Spine1` and `Spine2` for twist and optional breathing. The breathing
slider sets a shot-wide sine amplitude in degrees (0–5) at 0.24 Hz while
the track has keys. This moves the spine without expanding the rib cage.
Angles use the rig axes. The track does not automatically follow a target.

Example actor fields for a one-second glance at 24 fps

```json
{
  "headTurns": [
    {"frame": 0, "yaw": -17, "pitch": -13, "roll": -4, "twist": -5},
    {"frame": 24, "yaw": 15, "pitch": 4, "roll": -4, "twist": 5}
  ],
  "breathing": 1.5
}
```

Keys must be in ascending frame order. Missing angles default to zero.
The first and last values hold outside the keyed interval.

For actors with head turns, displacement or banner wind, the renderer keeps
the highest-detail mesh when the asset defines separate manual levels of
detail. This keeps deformations visible across camera cuts. Automatically
generated levels continue to share the animated mesh.

### Animated lattices

Select an actor and open **Animate lattice…**. The chest preset assumes an
upright, Y-up bind pose. Start with 0.7 strength, 0.24 breaths per second and
zero phase. A cycle starts at rest and reaches full expansion halfway through.
Set the frequency to zero for a constant deformation.

For other shapes, save a grid from the Editor lattice tool and use **Import
cage…**. The scene embeds the grid in mesh coordinates, so it should come
from the same model. A grayscale **Mask…** uses UV0. Black pins rigid parts,
white applies the full deformation, and gray blends them. A mask can keep
a breastplate rigid while the existing spine animation lifts it.

**Key strength** stores the influence at the current frame. Add another key
and drag diamonds on the Lattice row to adjust timing. Keys override the
cycle until the last key is deleted. The outside values hold. For example,
these actor fields make a single inhale and exhale over 96 frames.

```json
{
  "latticeMask": "torso.png",
  "lattice": {
    "strength": 0.7, "frequency": 0.24, "phase": 0,
    "keys": [
      {"frame": 0, "strength": 0},
      {"frame": 48, "strength": 1},
      {"frame": 96, "strength": 0}
    ]
  }
}
```

The optional `lattice.grid` is a complete `qtmesh-lattice-v1` document.
Studio evaluates the deformed shape once after height displacement. Each
sample interpolates from the same rest positions before skinning. The
influence is animated, while cage topology and the target shape stay fixed.
Authored normals are preserved. Use either lattice or banner wind per actor.
Vertex morph animation is unsupported on a deformed actor.

### Ray tracing

In **Look… → Renderer**, choose **Ogre + ray reflections**, apply, then select
a reflective actor. Try **Ray reflection** 0.5 and **Ray roughness** 0.04 for
polished steel. Set the emissive object's **Ray emission** to 4 for a stronger
reflection. Try four samples and one bounce. A zero-roughness one-bounce
mirror only needs one ray and is never filtered, whatever the sample count. The faster default Ogre renderer remains available.

| Setting | Scene field | Meaning |
|---|---|---|
| Renderer | `look.tracing` | `raster` (default), `reflections` or `path` |
| Trace device | `look.traceBackend` | `auto` (default), `cpu`, `metal`, or experimental `vulkan` |
| Denoise | `look.traceDenoise` | `filter` (default: small edge-aware filter), `auto` (best available), `atrous` (edge-avoiding wavelet filter with the albedo divided out, so textures stay sharp), `oidn` (Intel Open Image Denoise in builds that include it, else `atrous`), `off`. The CLI prints the method that ran as `QTMESH_TRACE_DENOISE` |
| Adaptive sampling | `look.adaptiveSampling` | Stop at low luminance variance after at least 16 samples. May miss rare highlights |
| Normal maps | `look.traceNormals` | Apply tangent-space normal maps using the triangle UV basis |
| Sample emitters | `look.sampleEmitters` | Sample emissive triangles by area and brightness to light diffuse surfaces |
| Volume density | `look.traceDensity` | 0–1 per scene unit. Uniform fog between the camera and surfaces and on secondary hit segments |
| Volume bounces | `look.traceVolumeBounces` | 0–8, default 0. Scattering events per path in fog and noise volumes. 0 is single scattering; more lets light diffuse through thick media (path mode) |
| Noise volume | `look.traceVolume` | Optional box of procedural fBm density added to the uniform fog: `min`, `max` (world corners), `resolution` (2–128 per axis, default 32), `density` (0–20, default 1), `coverage` (0–0.9, default 0.4: empty space between clouds), `frequency` (0.05–32, default 2: detail), `octaves` (1–6), `seed`, `fadeEdges` (default true). Path mode only |
| Scatter distance | actor `scatterDistance` | 0–1 scene units. Scattering inside closed, single-material meshes |
| Scatter steps | `look.traceScatterSteps` | 1–16, default 1. Random-walk events inside actors with a scatter distance. 1 is single scattering; more gives a softer, deeper look (skin, wax, marble) |
| Samples | `look.raySamples` | 1–256 paths per pixel, default 4 |
| Bounces | `look.rayBounces` | 1–8 secondary hits, default 2 |
| Ray reflection | actor `rayReflection` | 0–1, default 0. A nonzero value opts the actor into hybrid reflections |
| Ray roughness | actor `rayRoughness` | 0–1, default 0.15. Zero gives a sharp reflection |
| Ray emission | actor `rayEmission` | 0–64 multiplier on existing emission in traced light, default 1 |

Automatic selection tries Metal on supported Macs and otherwise uses CPU.
Vulkan requires a build with ray queries enabled. Unsupported scene preferences
remain portable and fall back to CPU. Studio reports the device in render
progress. The CLI prints `QTMESH_TRACE_BACKEND` on stderr. Set that environment
variable to override the scene for one run.

All the optional shading, sampling and medium controls above default to off,
zero or one, which keeps existing scenes unchanged. Noise volumes use Woodcock
delta tracking for free flights and ratio tracking for shadow rays, on CPU, Metal
and Vulkan alike. Each extra scatter step or volume bounce adds rays: raise the
sample count with them, and use **Denoise → Best available** for fewer samples.
Start with one control at a time. Use path mode to evaluate scattering. Turn
off post-process fog when judging traced volume density. Very small scatter
distances relative to mesh size can absorb most of the transmitted light.

Both tracing modes require floating-point capture. The worker takes an Ogre
triangle snapshot per shutter sample and updates an acceleration structure. Rays
can hit objects behind the camera. The hybrid mode adds local reflected
radiance to the existing Ogre image. Reduce the actor's environment
reflections if both contributions together make the surface too bright.

**Path tracing** is experimental. It shades mesh hits with direct lights,
shadow rays, stochastic diffuse and glossy bounces, emission and an optional
HDR environment. Start at low resolution with 16–32 samples. A small
edge-aware filter reduces sampling noise. The worker still uses Ogre for
scene evaluation, depth, the background and post-processing. The HDR
environment lights path-traced surfaces directly, so the six directional
lights that approximate it for raster materials are not created in this mode.
With **Fine** quality the tracer runs at the doubled capture resolution before
downsampling, so traced edges are antialiased like raster ones.

The tracer handles opaque triangle lists. It approximates material response
using vertex normals, base color and compatible packed maps. It does not
reproduce refractive transmission, transparency or all Blender shader
nodes. Particle sprites (sparks, embers, fire, smoke) are drawn by Ogre and
kept: each shutter sample renders once more with the sprites hidden, and the
difference between the two frames is added over the traced image, so sprites
stay occluded by geometry. This is exact for additive effects (sparks, embers,
fire); alpha-blended smoke and dust are approximated, since the difference is
taken against the raster background: smoke over a surface the tracer lights
much more brightly than raster hides it a little less than it should. They are not lit by the tracer and do not appear
in traced reflections or volumes. Scattering is isotropic. By default it is a single
event per segment; raise **Volume bounces** or **Scatter steps** for multiple
scattering, and use **Noise volume** for a procedural density grid (one box per
scene, no imported volume files). The original volumetric post-process remains independent. Bright small
emitters can cause noise, and the filter can soften fine detail. The full
mode does not guarantee matching Cycles lighting or convergence. Path mode
lights surfaces physically, so actor `emission` and scene lights can read much
brighter than in raster: lower them for the traced shot. Use the hybrid mode
for shots that rely on complex raster materials.

### Height displacement

Select an actor, choose **Height map…** and load a grayscale PNG aligned
with the first UV set. Adjust **Displacement** and preview the silhouette.
Black keeps a vertex fixed. White moves it along its normal by the slider
value as a percentage of local mesh height. Negative values move inward.
Use **Clear** to remove the map. For example, add `"heightMap": "armor.png"`
and `"displacement": 0.018` to a scene object for 1.8% outward displacement.

Studio samples the nearest texel at each existing vertex, clamping UVs to
the image edges. It deforms a private mesh copy before skeletal animation.
Use matching heights across UV seams and enough vertices for the detail.
This pass preserves authored shading normals and does not subdivide faces.
Large offsets can stretch textures or separate hard edges. Morph animation
is unsupported. Keep the height image with the scene when moving projects.

### Moving banners

Select a static actor and adjust **Banner wind**. Try 100% and preview a few
frames apart. The scene stores `"bannerWind": 1` on that actor, with 0 for rigid
and 2 for maximum strength. Use an upright mesh with local Y up, width along X,
depth along Z and subdivisions across the fabric. Rotate the actor to orient it
in the scene. The upper crossbar, center pole and base stay pinned by a smooth
position mask. Interleaved float normals follow the folds. Each frame starts
from the original positions, so a direct seek matches a continuous render.
The worker clones the mesh for the moving actor. Other instances and source
assets stay unchanged.

The mask assumes a centered pole. Separate unrelated geometry before importing.
This is procedural wind for static banners. It does not classify fabric, simulate
collisions or deform a skinned or morph-animated actor.

## Performance, materials, lights and sound

These scene fields are generic: any project can use them, and none of them changes a scene
that does not mention them. Frames are scene frames; seconds are noted where used.

### Clip sequences, speed and look-at

```json
{"id": "Lead", "asset": "units/security.glb", "clip": "Idle",
 "clips": [{"frame": 0, "clip": "Idle"},
           {"frame": 72, "clip": "Walk", "blend": 0.35, "speed": 1.0, "offset": 0, "loop": true},
           {"frame": 116, "clip": "Idle", "blend": 0.45}],
 "speed": 1.0,
 "speedKeys": [{"frame": 80, "speed": 1}, {"frame": 84, "speed": 0}],
 "lookAt": [{"frame": 0, "target": "Operator", "weight": 0},
            {"frame": 30, "position": [0, 1.6, 6], "weight": 1, "offset": [0, 0.1, 0]}],
 "lookForward": "-z", "lookLimit": 80}
```

- `clips`: each entry crossfades in over the previous one for `blend` seconds. Entries may
  reuse a clip (Idle, Walk, Idle). Clip time starts at each entry's frame.
- `speed` / `speedKeys`: clip playback rate over time (0 freezes the pose where it is).
  Clip time is the integral of the speed curve, so freezing and resuming never jumps.
  Combine with `offset` for crowd phase variation.
- `lookAt`: aims the Head bone at another object or a point, on top of `headTurns`, with
  a weight per key; yaw is limited to `lookLimit` degrees and pitch to 35.
- Root motion in clips plays as authored (the actor's keys move the node; the clip moves the
  skeleton), so clips generated with root motion walk without sliding.
- `qtmesh anim <file> --diagnose [--json]` reports per clip: untracked and constant bones,
  arm/spine versus leg motion range, root travel, animated scale and non-root translation,
  and flags a clip whose legs swing while the upper body barely moves (a weapon-carry or
  partial clip). Run it before blaming the renderer for a stiff character.

### Attachments

`parent` + `bone` attach an object to a bone. `"boneFollow": "position"` follows the bone's
position only and keeps the parent model's axes, so offsets mean the same on every rig
(eye lights on a head, a light on a hand); the default `full` also takes the bone's rotation.

### Animated materials and visibility

```json
"materialKeys": [{"frame": 0, "emission": [0.4, 1.4, 1.8]},
                 {"frame": 82, "emission": [0, 0, 0], "step": true},
                 {"frame": 125, "color": [1, 0.9, 0.9], "emission": [5, 0.3, 0.1], "opacity": 1}],
"visibility": [{"frame": 40, "visible": false}]
```

`color` multiplies the diffuse, `emission` sets self-illumination, `opacity` fades. Only keys
carrying a field take part for that field; `step` holds the previous value until the key.
The edit applies to a per-instance copy of the materials, so other objects sharing a
material are untouched.

### Light tracks

`lightTracks` holds up to 4 `directional` and up to 12 tracks in total; `point` lights have
`position`, `color` and `range` per key and are hidden while black. `flicker`
(`amount`, `rate`, `seed`) adds deterministic flicker.

### Groups, tracks and presets

Effects that drive many objects at once are written once:

```json
"groups": {"eyes": ["Eye", "Eye2"], "units": ["Worker", "Worker2"]},
"tracks": [{"targets": "@units", "stagger": 0.2,
            "speedKeys": [{"frame": 80, "speed": 1}, {"frame": 84, "speed": 0}]}],
"presets": [
  {"type": "flicker",   "targets": ["Relay core", "light:relay"], "frame": 62, "duration": 0.8, "seed": 7, "end": "off"},
  {"type": "powerDown", "targets": "@units", "frame": 80, "duration": 0.15, "freeze": true},
  {"type": "powerUp",   "targets": "light:relay", "frame": 125, "duration": 0.2, "color": [1, 0.06, 0.02], "emission": 2.4},
  {"type": "activate",  "targets": "@eyes", "frame": 129, "duration": 0.3, "stagger": 0.18, "color": [1, 0.06, 0.02], "emission": 5},
  {"type": "pulse",     "targets": "light:alarm", "frame": 139, "duration": 2, "period": 1.25, "low": 0.2, "color": [1, 0, 0], "emission": 3}
]
```

Targets are object ids, `@group` and `light:<id>`. `stagger` (seconds) offsets each target
in order. `flicker` is seeded (the same seed gives the same flicker on every render and
seek); `powerDown` fades to black and, with `freeze` (default), stops the objects' clips;
`powerUp` brings them back (and resumes clips with `resume`); `activate` flashes on;
`pulse` alternates between full and `low`. The expansion happens before validation and
rendering (`src/Core/ScenePresets.{h,cpp}`), so presets are plain keys underneath.

### Camera

```json
{"id": "Order", "path": "0:0,0.8,4.6>0,1.5,-6;6:0,1,1.4>0,1.8,-4.5", "spline": true,
 "track": "Operator", "trackBone": "Head", "targetOffset": [0, -0.1, 0],
 "fovKeys": [{"time": 0, "fov": 34}, {"time": 6, "fov": 28}],
 "focusTarget": "Operator", "focusKeys": [{"time": 0, "distance": 4}],
 "shake": {"amplitude": 0.05, "frequency": 0.6, "seed": 3}}
```

`track`/`trackBone` aim at an actor or one of its bones; `fovKeys` and `focusKeys` (seconds)
ease between keys; `shake` adds a seeded handheld drift, and `shake` events (or impacts with
a `shake` strength) add a decaying jolt at a frame.

### Atmosphere and particles

`look.fogColor` and `look.fogStart` (metres before haze begins) give atmospheric
perspective in any colour. Events add `steam` and `shake` to the existing effects, and keep
their seeded, frame-indexed playback. Per-event controls:

| Field | Used by |
|---|---|
| `scale` | every placed effect |
| `duration` (seconds) | continuous emitters (`fire`, `smoke`, `steam`, `dust`, `magic`) and `shake`; bursts (`impact`, `sparks`) last 0.7 s |
| `strength` | `shake` events; impacts take a `shake` strength of their own |
| `color` | `emberField`, `smoke`, `steam`, `dust` |
| `material`, `volume` | `impact` |

### Sound

```json
"footsteps": {"files": ["audio/step_1.wav", "audio/step_2.wav"], "volume": 0.6,
              "volumeJitter": 2.5, "pitchJitter": 1.2, "bones": ["LeftFoot", "RightFoot"],
              "reference": 4, "kind": "foley"},
"clipSounds": [{"clip": "Attack", "time": 0.35, "files": ["audio/servo.wav"], "volume": 0.4}],
"sounds": [{"frame": 125, "files": ["audio/startup.wav"], "emitter": "Relay", "position": [0, 1.5, 0],
            "volume": 1, "duration": 3, "loop": false, "fadeIn": 0, "fadeOut": 0.1,
            "spatial": true, "reference": 4, "panWidth": 0.85, "kind": "effects"}]
```

- `footsteps` (on an actor) fires when a foot bone lands; contacts are detected from the
  posed bone heights with hysteresis, so a foot resting on the ground does not repeat.
- `clipSounds` fire when the clip's time crosses a mark (loops included).
- `sounds` (on the scene) play at a frame, optionally following an emitter; long sounds on
  moving emitters get gain and pan automation.
- Variation: one file is chosen per event and volume/pitch jitter applied from a hash of
  the event, so the same render and every seek produce the same sounds, never doubled.
- Spatial sounds pan with the active camera's right vector and attenuate with distance
  beyond `reference` metres.

The resolved cues are written to `cues.json` beside the frames and mixed into the take's
movie; Studio mixes them into the export (see [audio.md](audio.md)).

## Worker and provider

Run these examples in a copy of the fixture folder with the QtMesh binaries and FFmpeg on PATH.

```sh
qtmesh render-scene forge.qmscene --camera Wide --start 72 --end 73 -o still
qtmesh render-scene forge.qmscene --camera CloseUp --start 0 --end 120 \
  --fps 24 --resolution 1920x1080 --output forge.mp4
qtmesh-studio-render forge.qtstudio --renderer "$(command -v qtmesh)" --approve-missing
qtmesh-studio-render forge.qtstudio --renderer "$(command -v qtmesh)" --shot 1
```

The range includes start and excludes end, in output frames. For PNG output give a directory.
For movies use a fresh MP4 name. PNGs remain in `NAME.mp4.frames/frame_000072.png` etc.
Rerender any missing range to that directory. The worker reports `QTMESH_FRAME done total`
on stderr. With `--cancel-file PATH`, create PATH to stop and retain complete frames.
Remove the marker before retrying. H.264 encoding needs FFmpeg with libx264. Ogre still
requires a usable graphics backend. No Blender, Python or model download is needed.

Studio registers `qtmesh.cinematic` for Scene → Clip when the host renderer is supplied.
The provider takes source, width, height, fps, duration in seconds, optional
`generation.sceneCamera` and `generation.firstFrame`. It generates an MP4 and thumbnail.
Take metadata includes the scene JSON, frame directory, settings and references. Assets are
not copied or versioned. Keep asset revisions separately for reproducible re-renders.
`--shot N` generates a new unapproved take (one-based). `--approve-missing` explicitly
selects missing takes and exports. Each job gets its own directory.

## Scene version 1

Use the [forge scene](../../examples/cinematic/forge.qmscene) as a starting point.

| Field | Meaning |
| --- | --- |
| version, frames, fps | Version 1, 1–10000 authored frames, 1–240 frames per second. |
| objects | Ordered list of unique IDs and asset paths. Optional parent must precede the child. Bone names resolve on the parent skeleton. |
| surfaceMode | Optional actor setting, `original` (default), `albedo` for lit base color, `packedPbr` for a shared metallic-roughness map, or `packedPbrNormal` to include the normal map. |
| reflections | Optional actor HDR intensity from 0 to 2 for compatible packed materials. Defaults to the scene setting. |
| polish | Optional actor highlight strength from 0 to 1 for legacy lit materials. |
| position, rotation, scale | XYZ triples, Euler degrees composed Y-X-Z, positive scale. Optional keys contain frame and all three triples in increasing order. Smoothstep by default, linear when linear is true. |
| clip, offset, loop | Clip name, seconds added to scene time, loop or hold. blendClip, blendStart and blendSeconds specify a second clip and crossfade. |
| camera, cameras, cuts | Active ID, list of cameras, optional ordered frame/camera pairs. Camera path is a semicolon-separated list of time:px,py,pz>tx,ty,tz in seconds. Vertical fov in degrees. Set linear or spline for interpolation, track to an object ID and orbit in degrees/second. |
| lights, color, emission | SceneLightsIO v1 rig and ambient data. Per-object RGB color replaces the imported material. Optional emission uses that color with strength 0–1. |
| lightTracks | Up to four tracks with ordered keys containing frame, direction and color. Direction Y must be positive. RGB intensities range from 0 to 32. |
| collider | Optional object flag for spark bounces against the upper surface of its world-axis-aligned mesh bounds. |
| quality | standard or fine. Fine uses 2× each dimension with downsampling up to 2048 per output dimension. Larger outputs fall back to standard. |
| events | Frame, type, XYZ position, optional integer seed and emitter object ID. Impact sound defaults on; impacts also take `material` (metal, flesh, wood, stone, earth) and `volume` (0–2). Sparks, impact, smoke, fire, embers, dust, magic and trail use lowercase names. A trail requires an emitter. Use an attached prop as a bone emitter. |

For drifting embers throughout a shot, choose `emberField` in the Effects row,
enter the center in world coordinates (for example `0,3.5,0`) and click **Set FX**.
The field starts at the selected frame and runs through the end of the scene.
Use `embers` for a short local plume. In the scene JSON you can customize the
width, height and depth in scene units with `"fieldSize": [10,7,5.5]` and
the particle population with `"count": 164` (defaults shown). Each field
supports 1–2048 particles, up to 4096 across the scene. Use the same seed to
repeat the drift when rendering a frame range.

## Boundaries and verification

The scene worker reuses CameraObjects, SceneLightsIO and ModelTurntableRenderer. It streams
one frame at a time. Studio mixes 48 kHz cues from the selected take's event snapshot.
The scene editor owns scene tracks. Studio owns cut assembly and approval. Existing
turntable, FFmpeg, local generation and optional Cycles providers remain separate.

Run `python3 tests/cinematic_smoke.py /path/to/qtmesh /path/to/qtmesh-studio-render`
with FFmpeg and ffprobe installed. This compares repeated frames on one machine, tests
seeking, cancellation and errors, checks both localized movies and regenerates one take.
Do not use PNG hashes as cross-GPU reference values.

**Float HDR** uses a half-float target and resolves exposure and tone curves before
8-bit output. Unsupported targets fall back to RGBA8 with a warning. Legacy shaders
can still clamp or encode lighting internally. The movie remains SDR. Depth-aware
focus blur rejects samples across silhouettes. Screen-space occlusion cannot see
hidden geometry. Depth effects are skipped with a warning if depth readback fails.

**Volumetric fire and smoke** integrates animated density through bounded plumes with
opaque depth clipping. Fire adds a flickering point light. **Spark collider** enables
analytic top-face bounces against selected object bounds. These effects do not simulate
fluids, arbitrary triangle collisions or inter-particle forces. Compare results on
NVIDIA before making cross-platform quality or speed claims.

### Local measurement

One Apple M5 release build rendered the five-second forge fixture with Fine AA at 1920 × 1080
and exported both subtitle variants in 11.63 seconds. macOS `/usr/bin/time -l` reported
828,112,896 bytes maximum resident set size for the invocation. This is a single run with
simple test geometry and no speech generation. It is not an aggregate GPU memory measurement.
On a separate 320 × 180 repeat test, a few spark edges varied by a pixel. The smoke test
allows small RGB differences on at most twelve channels per image, and verifies identical
compressed video streams for languages sharing a master.

For the optional linear-light regression check, set `QTMESH_TEST_LINEAR_LIGHT=1`
when running `tests/cinematic_smoke.py` on a float-capable renderer. It compares
a direct seek with a shutter-sampled frame in a continuous render. The static
banner, moving banner, seek and out-of-range wind tests run on the default path.
