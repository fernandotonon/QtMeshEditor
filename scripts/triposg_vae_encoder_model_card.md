---
license: mit
library_name: onnx
pipeline_tag: image-to-3d
tags:
  - onnx
  - image-to-3d
  - 3d
  - triposg
  - vae
  - mesh-variants
  - qtmesheditor
base_model:
  - VAST-AI/TripoSG
---

# TripoSG shape-VAE encoder: ONNX export (mesh variants)

**ONNX export of the shape-VAE *encoder* of [VAST-AI/TripoSG](https://huggingface.co/VAST-AI/TripoSG)**
(MIT code and weights). All credit for the original weights goes to VAST-AI Research.

TripoSG's published pipeline only needs the VAE *decoder* (latent to surface), so the encoder half
(`encoder.*` and `quant.*` tensors, which are already inside the original checkpoint) is not
normally exported. **[QtMeshEditor](https://github.com/fernandotonon/QtMeshEditor)** runs it to
turn an **existing mesh** into the 2048 x 64 latent the TripoSG flow model denoises. Re-noising that
latent part of the way and denoising it again (SDEdit, "3D img2img") produces **variants of the
mesh** that keep its pose, size and overall shape while changing details:

```
qtmesh variants model.glb -o variant_%02d.glb --count 4 --strength 0.4
qtmesh variants model.glb -o variant_%02d.glb --keep-topology     # wrap the original onto each variant
```

It is also available as the MCP tool `generate_mesh_variants` and as the **AI: Variations** section
of the Inspector.

> The file QtMeshEditor downloads at runtime lives in the shared
> [`fernandotonon/QtMeshEditor-models`](https://huggingface.co/fernandotonon/QtMeshEditor-models)
> repo under `triposg/`. This repo is the standalone model card + mirror. The other TripoSG graphs
> are in [`QtMeshEditor-triposg-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-triposg-onnx).

## Graph

| | name | shape | |
|---|---|---|---|
| input | `cloud` | `[1, N, 6]` | surface points: xyz in [-1, 1] and unit normals; **N is dynamic** (32k to 65k works well) |
| input | `queries` | `[1, 2048, 6]` | the farthest-point-sampled subset of `cloud` rows |
| output | `mean` | `[1, 2048, 64]` | latent mean (use it directly as the latent; TripoSG has no scaling factor) |
| output | `logvar` | `[1, 2048, 64]` | latent log-variance |

Farthest-point sampling is deliberately **outside** the graph: upstream's `torch_cluster.fps` has no
ONNX lowering, so the caller picks the 2048 query rows. fp32, opset 17, about 110 MB.

## Verification

* ONNX Runtime vs PyTorch: max abs difference about 5e-6, checked at two different N.
* Round trip: a sphere of radius 0.6 encoded with this graph and decoded with TripoSG's VAE decoder
  puts the zero crossing at r = 0.6000.

## Files

| file | role |
|---|---|
| `triposg_vae_encoder.onnx` | the encoder, fp32, ~110 MB |
| `LICENSE-TripoSG.txt` | the MIT licence of the original code and weights |

SHA-256 of `triposg_vae_encoder.onnx`:
`d17dd742d19da63d1260576b485779bd994c31fdf677545e462f84d6d1917926`

## Reproducing

`scripts/export-triposg-encoder-onnx.py` in the QtMeshEditor repository (needs a clone of
VAST-AI-Research/TripoSG and the `VAST-AI/TripoSG` snapshot):

```
python export-triposg-encoder-onnx.py --triposg ./TripoSG --weights <snapshot dir> --out dist --verify
```

## Licence

MIT, same as the original TripoSG code and weights (Copyright VAST-AI Research and contributors).
