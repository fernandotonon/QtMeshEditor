---
license: mit
library_name: gguf
pipeline_tag: image-to-3d
tags:
  - gguf
  - image-to-3d
  - trellis2
  - trellis-cpp
  - mesh-editing
  - qtmesheditor
base_model:
  - microsoft/TRELLIS.2-4B
---

# TRELLIS.2 shape encoder: GGUF (localized mesh edits)

**GGUF conversion of the shape SLAT encoder `shape_enc_next_dc_f16c32_fp16`
from [microsoft/TRELLIS.2-4B](https://huggingface.co/microsoft/TRELLIS.2-4B)**
(MIT code and weights), converted with the `tools/convert.py` of
[trellis.cpp](https://github.com/pwilkin/trellis.cpp). All credit for the
original weights goes to Microsoft.

The other TRELLIS.2 GGUFs only *decode* shapes. This encoder turns an existing
mesh into shape latents, which is what **localized edits** need: the latents
outside the edited region are pinned (RePaint style) while the region is
regenerated from an image. **[QtMeshEditor](https://github.com/fernandotonon/QtMeshEditor)**
drives it through the `--edit-mesh` / `--edit-region` flags of our trellis.cpp
fork (upstream PR: pwilkin/trellis.cpp#83):

```
qtmesh generate3d head.png --backend trellis2 --guide character.obj \
    --edit-region top:0.25 -o edited.glb
```

or the **Change only** dropdown of the Image to 3D section in the GUI.
Put the file next to the other TRELLIS.2 GGUFs (`shape_enc.gguf`).

- Size: ~0.71 GB
- SHA-256: `0e90f05b02021f82e1998339d250b362871f667a66362164f2898bc4b35e101f`
- Licence: MIT (see `LICENSE-TRELLIS.txt`)

> The file QtMeshEditor downloads at runtime lives in the shared
> [`fernandotonon/QtMeshEditor-models`](https://huggingface.co/fernandotonon/QtMeshEditor-models)
> repo under `trellis2/`. This repo is the standalone model card + mirror.
