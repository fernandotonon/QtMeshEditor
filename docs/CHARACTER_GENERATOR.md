# Character Generator

A rigged human built from the **MakeHuman / MPFB** body (CC0 data; epic #1232). Inspector, Object mode: **Character Generator**.
CLI `qtmesh character`, MCP `generate_character`.

## What you get
- A 53-bone skeleton (`game_engine` rig), skin weights, and the 52 ARKit face shapes as morph targets (the MakeHuman `faceunit01`
  set), so face capture, lipsync and the animation tools work out of the box.
- Fitted eyes, teeth, tongue, eyelashes, hair and clothes (MakeHuman `.mhclo` assets follow every body shape).
- Eyebrows are **painted into the skin texture** (projected onto the body UVs, 6 mm above the MakeHuman position). They move
  with the brow ARKit shapes because the skin deforms under them.

## Controls
| Setting | Panel | CLI / MCP |
|---|---|---|
| Gender, age, muscle, weight, height, proportions (0..1) | sliders | `--gender` ... / `gender` ... |
| Race mix | three sliders | `--race a,c,f` / `race_weights [a,c,f]` (or `race`) |
| Skin tone | swatches + custom picker (re-colours the skin texture) | `--skin #rrggbb` / `skin` |
| Hair colour | swatches + custom picker (tints hair, eyebrows, lashes) | `--hair-colour NAME|#rrggbb` / `hair_colour` |
| Eyes, eyebrows, hair, outfit, shoes, hat | dropdowns with thumbnails | `--eyes` `--eyebrows` `--hair` `--clothes a,b` |
| Extra body targets | - | `--detail target=weight` / `details` |

Defaults: hair `ponytail01`, eyebrows `eyebrow001`, outfit `female_casualsuit01` (panel). `qtmesh character --list-assets [KIND]` and
`--list-details` list the names.

## Data
`mpfb_body.qmcb` (target deltas, rig, weights, face units) and `mpfb_assets.qmcb` (skins, eyes, hair, clothes, thumbnails) are
hosted on the `mpfb-assets-v1` GitHub release (~135 MB) and downloaded on first use with pinned SHA-256s
(`src/CharacterGen/CharacterAssets.cpp`). Build them with `scripts/build-mpfb-assets.py`; after re-uploading, update the digests.
`QTMESH_CHARACTER_DIR`, `QTMESH_CHARACTER_MODEL_BASE_URL` and `QTMESH_CHARACTER_NO_DOWNLOAD` override the location and the host.

## Licence
Only the **data** of MPFB is used (CC0). MPFB's code is GPLv3 and is never copied: the file formats are documented and read by our
own code (`MpfbBody`, `MhcloFit`). See `THIRD_PARTY_AI_MODELS.md`.

## Code
`MpfbBody` (pure data: macro targets, rig, fitting, `buildRig`), `MhcloFit` (`.mhclo`/`.obj` parsing and fitting), `MpfbCLI`,
`MpfbController` (QML singleton, MCP validator `paramsFromJson`), `qml/MpfbCharacterPanel.qml`.
