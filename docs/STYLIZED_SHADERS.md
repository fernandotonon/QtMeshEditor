# Stylized shaders (epic #743)

Ten one-click **NPR** looks built on real GLSL programs (1.50 where the render system has it, 1.20 otherwise — see below), not fixed-function
approximations. They live in the normal material-preset surface, so the GUI grid,
`qtmesh material --list-presets` and the MCP `list_material_presets` tool pick
them up with no extra wiring.

| Preset | Look |
|---|---|
| Toon | Quantized light bands (1–8) + stepped specular highlight |
| Toon + Outline | Toon + constant-width inverted-hull outline |
| Outline | Flat ink fill + outline |
| Rim Light | Half-lambert shading + Fresnel rim |
| Matcap | Shading from the view-space normal only (procedural, no texture) |
| Hologram | Additive Fresnel, scrolling scanlines, flicker |
| X-Ray | Additive, bright silhouette, see-through core |
| Gooch | Warm→cool technical-illustration shading |
| Flat Shaded | Faceted shading from derivative face normals |
| Vertex Color | Mesh vertex colours with light shading |

## Design (and where it deviates from the epic text)

* **Delivery**: GLSL programs bound directly on `Pass` (`setVertexProgram` /
  `setFragmentProgram`), *not* custom RTSS `SubRenderState`s (out of scope, as in the
  epic).
* **Sources are embedded** in `src/StylizedShaders.cpp` and registered with
  `HighLevelGpuProgramManager` on first use, instead of shipping `.program` / `.glsl`
  files under `media/`. The epic flagged packaging (`.app`, `.deb`, Windows, Docker,
  running outside the dev tree) as its main risk; embedding removes it by
  construction — there is nothing to copy or register, and a preset cannot work in a dev
  build but ship broken.
* **GLSL dialect**: macOS's GL context is a legacy compatibility profile that rejects
  `#version 150` (in the GUI *and* headless — the existing HDR tonemap programs hit the
  same limit). The sources are written once with `ATTR`/`VARY_IN`/`VARY_OUT` macros and a
  preamble selects `#version 150` or `#version 120` from the render system's shader
  profiles. Only GLSL-1.20-safe constructs are used (derivatives for Flat Shaded included).
* **Two techniques per material**: the default scheme and one tagged
  `Ogre::MSN_SHADERGEN`. The viewport renders in the RTSS scheme; a technique already
  present for that scheme is used as-is, so RTSS never regenerates over the programs.
* **Skinned meshes**: the programs do not declare hardware skinning, so Ogre skins the
  entity on the CPU and the shaders receive posed positions/normals (verified on
  Rumba Dancing.fbx). Cost: CPU skinning instead of GPU, acceptable for look-dev.
* **Outline width** is constant on screen: the hull vertex moves along its view-space
  normal *direction in clip space*, so thickness does not depend on mesh scale or camera
  distance (the epic's "mesh-scale dependent" note). Tunable `outlineWidth` is in
  **pixels** (default 2, via the `viewport_size` auto-constant).
* **Lights**: only the light *direction* (scene light 0) drives toon/rim/gooch/flat; the
  look is NPR, not physically lit. With no scene light a fixed headlight direction is used.
* **Vertex Color**: a mesh without a colour attribute reads black and is shown neutral
  grey; genuinely pure-black painted vertices appear grey too.
* **Failure mode**: if the programs cannot compile (unsupported render system),
  `buildMaterial` returns false after building a plain lit material of the look's base
  colour — the preset still applies and a `render.shader.stylized` breadcrumb records why.
* Materials are built with `compile(false)` like the PBR presets.

## Textures are kept

A stylized preset is a shared material, but every submesh keeps its own diffuse
texture: for each distinct original material the library builds a variant
`Preset/<name>/<original>` of the stylized material with that material's diffuse
texture bound (`albedo` / `diffuse_map`, else the first colour texture; normal, roughness,
metallic, AO and emissive maps are skipped). The shaders mix the flat tunable colour and
the texture by **Texture amount** (`textureAmount`, 1 = texture, 0 = flat colour).
Submeshes without a texture use the plain preset material. Variants remember their
source material, so switching presets never chains variants of variants, undo restores
the originals, and tunable edits reach every variant. Hologram, X-Ray and Vertex Color
ignore textures by design.

## Tunables

Every look has a few parameters (colours, `bands`, `softness`, `highlight`,
`outlineWidth`, `rimPower`, `scanlines`, …). They are stored on the shared
`Preset/<name>` material, so a change affects every mesh using the preset.

* GUI: select a preset in *Material Presets → Stylized*; sliders/colour fields appear under the grid.
* CLI: `qtmesh material --list-tunables Toon`; `--tunable key=value` (repeatable).
* MCP: `list_stylized_tunables {preset}`, `set_stylized_tunable {preset,key,value}`
  (number, `#rrggbb`, or `[r,g,b]`).

## CLI

```bash
qtmesh material --list-presets
qtmesh material --list-tunables "Toon + Outline"
qtmesh material character.fbx --preset "Toon + Outline" -o toon.png          # rendered PNG preview
qtmesh material character.fbx --preset "Rim Light" --tunable rimColour=#ff8040 --tunable rimPower=4 -o rim.png
```

A `.png` output writes a preview (studio-lit, `--width/--height`), because no model
format can carry GLSL programs. Exporting a model with `-o x.fbx` writes the pass
colours / `.material` sidecar only; engines need to re-create the look themselves.

## Tests

`StylizedShaders_test.cpp`: catalogue/tunable data (pure), every GLSL program compiles,
every look builds the expected techniques/passes, tunable round-trip + clamping, every
look renders a non-flat image on a sphere (proves programs link), undo + idempotent
re-apply, library tunable API, and a skinned-mesh render.
