---
license: mit
library_name: onnx
pipeline_tag: image-to-3d
tags:
  - onnx
  - 3d
  - mesh-enhancement
  - detailgen3d
  - triposg
  - qtmesheditor
base_model:
  - VAST-AI/DetailGen3D
---

# DetailGen3D: ONNX export (mesh detail enhancement)

**ONNX export of [VAST-AI/DetailGen3D](https://huggingface.co/VAST-AI/DetailGen3D)**
(*DetailGen3D: Generative 3D Geometry Enhancement via Data-Dependent Flow*, MIT code and weights).
All credit for the original model goes to VAST-AI Research.

DetailGen3D takes a **coarse mesh** and a **reference image** and returns the same shape with
much more surface detail: it fixes blobby image-to-3D output (TripoSR class), and adds detail to
photogrammetry or captured geometry. It is built on [TripoSG](https://huggingface.co/VAST-AI/TripoSG)
and uses the TripoSG module layout, with its own shape VAE, its own DiT and its own DINOv2 image
encoder. Instead of starting from Gaussian noise, the flow starts from the VAE latent of the coarse
mesh (a *data-dependent* flow), which is why a mesh is an input.

**[QtMeshEditor](https://github.com/fernandotonon/QtMeshEditor)** runs these graphs natively with ONNX
Runtime (no Python):

```
qtmesh enhance coarse.glb -o detailed.glb --image photo.png
qtmesh enhance coarse.glb -o detailed.glb --seed 7          # a front render of the mesh is the reference
```

Also as the MCP tool `enhance_mesh` and the **Enhance Detail** button of the Inspector's *AI: Variations*
section. Different seeds give different detail.

> The files QtMeshEditor downloads at runtime live in the shared
> [`fernandotonon/QtMeshEditor-models`](https://huggingface.co/fernandotonon/QtMeshEditor-models)
> repo under `detailgen3d/`. This repo is the standalone model card + mirror.

## Files

| file | role | size |
|---|---|---|
| `detailgen3d_image_encoder.onnx` | DINOv2-large image encoder, ImageNet normalisation baked in | 1.2 GB |
| `detailgen3d_dit_step.onnx` | one denoising step of the 24-layer, 768-wide DiT | 1.5 GB |
| `detailgen3d_vae_encoder.onnx` | surface point cloud to latent (mean, logvar) | 0.11 GB |
| `detailgen3d_vae_latents.onnx` | latent to kv-cache (run once) | 0.8 GB |
| `detailgen3d_vae_decoder.onnx` | kv-cache + query points to SDF (chunked) | 0.05 GB |
| `LICENSE-DetailGen3D.txt` | MIT licence | |

All fp32, opset 18. SHA-256 sums are in `SHA256SUMS`.

## Graph contracts

| graph | inputs | outputs |
|---|---|---|
| image encoder | `image` `[1,3,224,224]` RGB in [0,1] | `image_embeds` `[1,257,1024]` |
| DiT step | `latents` `[B,2048,64]`, `timestep` `[B]` (= 1000 sigma), `image_embeds` `[B,257,1024]` | `velocity` `[B,2048,64]` |
| VAE encoder | `cloud` `[1,N,6]` (N dynamic; xyz in a 1.9 box + unit normals), `queries` `[1,2048,6]` | `mean`, `logvar` `[1,2048,64]` |
| VAE latents | `latents` `[1,2048,64]` | `kv_cache` `[1,2048,1024]` |
| VAE decoder | `kv_cache`, `points` `[1,P,3]` (box +-1.005) | `sdf` `[1,P,1]` |

Inference recipe (what QtMeshEditor does):

1. Sample 20480 surface points + normals of the coarse mesh (box 1.9), pick 2048 queries by farthest-point
   sampling (kept outside the graph: `torch_cluster.fps` has no ONNX lowering).
2. Encode, then sample `z = mean + exp(0.5 logvar) * eps`.
3. 10 rectified-flow Euler steps from `z` (sigma_i = 1 - i/N, timestep 1000 sigma, update
   `x += (sigma_i - sigma_{i+1}) v`), classifier-free guidance 4 against all-zero image embeddings.
4. Decode on a grid with the kv-cache + query graphs and run marching cubes at iso 0.

## Verification

ONNX Runtime vs PyTorch, relative max difference: image encoder 5e-6, DiT step 4e-4, VAE encoder
2e-5 (two different N), VAE latents 8e-5, VAE decoder 9e-5. A radius-0.6 sphere encoded and decoded puts
the zero crossing at r = 0.575 (grid step 0.025).

## Reproducing

`scripts/export-detailgen3d-onnx.py` in the QtMeshEditor repository:

```
python export-detailgen3d-onnx.py --code <DetailGen3D checkout> --weights <snapshot dir> --out dist --verify
```

## Licence

MIT, same as the original DetailGen3D code and weights (Copyright VAST-AI Research and contributors).
The bundled image encoder is `facebook/dinov2-large` fine-tuned by the authors (Apache-2.0 upstream).
