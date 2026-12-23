# Vertex Paint — shading modes, fills, palettes, bakes (epic #631)

QtMesh Editor can paint per-vertex colour with two shading models on the same mesh:

| Mode | Meaning | PS1 MAT |
|------|---------|---------|
| **Smooth** (default) | each corner has its own colour, interpolated across the face | `G` |
| **Flat** | one solid colour per face; never bleeds into neighbours | `C` / `F` |
| **Textured** | texture with a flat tint | `D` |
| **Textured smooth** | texture with a smooth per-corner tint | `H` |

## How flatness works

The per-vertex diffuse stream is always what renders. A **flat face owns its corner vertices
exclusively**: turning a face flat duplicates every corner it shares with a neighbour, so the
face can carry one colour and the neighbours can be painted without disturbing it. Turning it
smooth again merges back exactly the vertices that were created (and only if nobody changed
them in the meantime). Smooth → Flat → Smooth with nothing in between gives back the original
mesh, and every operation is one undo step.

glTF / FBX export writes the split mesh as-is, so the viewport look survives. The modes
themselves live in the open mesh (bindings `qtme.shading.<i>`), in a `<name>.shading.json` file written beside
single-mesh exports (glTF, FBX, …) and read back on import, and in PS1 RSD/MAT files.
Multi-mesh scene saves do not write the sidecar yet.

## In the editor

Vertex painting lives in the paint toolbar, **Material mode**, with the paint target set to *Vertex*:

* **Brush** (brush portal) — *Stroke mode*: *Inherit* (a stroke writes one colour on flat faces,
  per-corner colours on smooth faces), *Paint as Flat*, *Paint as Smooth*. *Channel*: all / colour /
  alpha / R / G / B. Snap-to-palette and the palettes are in the same portal. Radius, strength,
  falloff, shape, symmetry, stabiliser, gradient colour source and stamp footprints come from the
  regular brush settings.
* **Wand** (arrow menu) — selects faces: *Face*, *Island*, *Material*, *Island (stop at sharp
  edges)* or *By colour* (connected faces whose colour is within the tolerance of the clicked
  face). Hold and drag horizontally to widen / narrow the tolerance (sharp-edge angle or colour
  distance) live. Click outside the mesh to clear.
* **Bucket** (arrow menu) — fills the wand selection, or the region the Wand mode selects under the
  cursor, with a solid colour, a random palette colour per face, or a linear / radial FG → BG
  gradient.
* **Pick** — the eyedropper: a flat face's single colour, or the blended colour under the cursor on
  a smooth face.

Per-face shading modes, palette extraction / quantisation, the AO and dirt bakes and alpha reset
have no GUI panel; use the command line or the MCP tools below.

## Command line

```bash
qtmesh vertex-paint model.fbx --list-shading
qtmesh vertex-paint model.fbx --set-shading 0,2,5-8 --mode flat -o out.fbx
qtmesh vertex-paint model.fbx --fill 0,1 --colour "#a0aabb" -o out.fbx
qtmesh vertex-paint model.fbx --extract-palette 16 --save "My palette"
qtmesh vertex-paint model.fbx --quantize-palette "My palette" --metric ciede2000 -o out.fbx
qtmesh vertex-paint model.fbx --quantize-ps1 -o out.fbx
qtmesh vertex-bake  model.fbx --ao --target rgb -o out.fbx
qtmesh vertex-bake  model.fbx --dirt --colour "#2a1a0a" --strength 0.5 -o out.fbx
```

Face lists are in the **global face space**: every submesh's faces concatenated; a face is a
polygon when the mesh has n-gons, otherwise a triangle.

## MCP

`set_face_shading_mode`, `get_face_shading_summary`, `fill_vertex_color`, `extract_palette`,
`quantize_to_palette`, `bake_ao_to_vertex`, `bake_dirt_to_vertex`, `reset_vertex_alpha`,
`eyedropper_sample`, `set_vertex_paint_brush`.

## PS1 RSD / MAT

Importing an RSD maps each MAT entry's type letter to a shading mode; exporting writes the
authored mode back (`G`/`H` for smooth, `C`/`D` for flat), even when the corner colours of a
smooth face happen to agree. Set `QTMESH_PS1_QUANTIZE15=1` (or the `ps1/quantize15` setting) to
round written colours to the PS1's 5 bits per channel — the same rounding as the editor's
*PS1 15-bit* button, so the preview is exactly what is exported.

Not carried: `T` (textured, no colour) returns as `D` with a white tint.

## Limits

* Symmetry mirrors about the mesh-local origin only (no world-space / topology-aware mirror).
* Tablet pressure has no input plumbing yet (the setting and the maths exist).
* A topology edit that deletes faces from the middle of a submesh can misalign the stored modes.
* The viewport right-click fill menu is not implemented; use the Wand + Bucket tools.
