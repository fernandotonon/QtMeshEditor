# Third-party AI models

QtMeshEditor downloads optional ML model files on first use (never bundled in
the binary). Attribution + licenses for the models and their training data.
For a one-page overview of every model and what it does in the app, see
[`docs/AI_MODELS.md`](docs/AI_MODELS.md):

> **Hosting layout:** the app downloads everything from the aggregate
> [`fernandotonon/QtMeshEditor-models`](https://huggingface.co/fernandotonon/QtMeshEditor-models)
> HF repo. Each converted model also has a **dedicated mirror repo** with the
> full standalone model card, per-model license, and I/O contract —
> [`QtMeshEditor-unirig-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-unirig-onnx),
> [`QtMeshEditor-skintokens-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-skintokens-onnx),
> [`QtMeshEditor-triposr-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-triposr-onnx),
> [`QtMeshEditor-triposg-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-triposg-onnx),
> [`QtMeshEditor-triposplat-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-triposplat-onnx),
> [`QtMeshEditor-trellis-ss-encoder-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-trellis-ss-encoder-onnx),
> [`QtMeshEditor-pbrify-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-pbrify-onnx),
> [`QtMeshEditor-realesrgan-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-realesrgan-onnx),
> [`QtMeshEditor-u2net-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-u2net-onnx),
> [`QtMeshEditor-smolvlm-gguf`](https://huggingface.co/fernandotonon/QtMeshEditor-smolvlm-gguf),
> and the five performance-capture (#869) MediaPipe graphs
> [`QtMeshEditor-blazeface-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-blazeface-onnx),
> [`QtMeshEditor-facemesh-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-facemesh-onnx),
> [`QtMeshEditor-faceblendshapes-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-faceblendshapes-onnx),
> [`QtMeshEditor-blazepose-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-blazepose-onnx),
> [`QtMeshEditor-poselandmarks-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-poselandmarks-onnx),
> [`QtMeshEditor-depthanything-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-depthanything-onnx),
> [`QtMeshEditor-sam2-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-sam2-onnx)
> (plus the in-house
> [`QtMeshEditor-rmib-inbetween`](https://huggingface.co/fernandotonon/QtMeshEditor-rmib-inbetween),
> [`QtMeshEditor-mesh-segmentation`](https://huggingface.co/fernandotonon/QtMeshEditor-mesh-segmentation),
> [`QtMeshEditor-t2m`](https://huggingface.co/fernandotonon/QtMeshEditor-t2m)).
> Mirrors are refreshed with `scripts/sync-hf-model-repos.sh`.

## UniRig — auto-rig skeleton prediction (issue #408)

- **Model:** UniRig skeleton-prediction (autoregressive transformer + Michelangelo
  shape encoder), exported to ONNX.
- **Source:** VAST-AI-Research / Tsinghua — *"One Model to Rig Them All: Diverse
  Skeleton Rigging with UniRig"*, SIGGRAPH 2025.
  https://github.com/VAST-AI-Research/UniRig — code **MIT**.
  Weights: https://huggingface.co/VAST-AI/UniRig — **MIT**.
- **Training data:** Articulation-XL2.0
  (https://huggingface.co/datasets/Seed3D/Articulation-XL2.0) — **CC-BY-4.0**.
  Attribution: Seed3D / the Articulation-XL2.0 authors.
- The ONNX export is produced by `scripts/export-unirig-onnx.py` (a one-time,
  offline developer tool — not shipped). The app runs the resulting
  `encoder.onnx` + `decoder.onnx` via ONNX Runtime (`src/UniRigPredictor.cpp`),
  downloading them on first use to `AppData/ai_models/unirig/`.

### UniRig skinning head (issue #819 Slice C) — decision record

- **Status: not exported.** UniRig's second stage (skin-weight prediction,
  the Bone-Point Cross Attention head) runs its mesh geometry through a
  **PTv3 (Point Transformer V3) backbone built on spconv sparse
  convolutions**, plus flash-attn MHA modules (verified against
  `src/model/unirig_skin.py` upstream, 2026-07). spconv ops have **no ONNX
  operator lowering** — the skeleton-stage export only worked because that
  stage never executes the PTv3/spconv path (it was stubbed out). A faithful
  `skin.onnx` therefore requires re-implementing the PTv3 forward densely, a
  research task, not an export chore.
- **SkinTokens / TokenRig evaluated as the issue's decision gate asks**
  (https://github.com/VAST-AI-Research/SkinTokens): code **MIT**; predicts
  the full rig (skeleton + skinning) as one token sequence via an FSQ-CVAE
  weight tokenizer + a Qwen3-0.6B autoregressive transformer — **no spconv**,
  so it is ONNX-exportable with the same KV-cache decoder pattern as the
  #408 skeleton export. It *is* the preferred ML-skinning path, but it is a
  full new integration (its own weight tokenizer + AR decode + a different
  skeleton representation), not a drop-in head on our predicted skeletons.
  Weights-license confirmation on its HF release is part of that follow-up.
- **What ships today:** `SkinWeights::Algorithm::UniRigML` exists on every
  surface (GUI/CLI/MCP) and falls back to GeodesicVoxel with a clear
  `fallbackReason` — the fallback the issue specifies. The ML path is
  implemented via SkinTokens (next section).

## SkinTokens / TokenRig — ML skin-weight prediction (issue #819 Slice C)

- **Model:** SkinTokens ("a learned, compact, discrete representation for
  skinning weights") + TokenRig, the unified autoregressive rig transformer
  built on it. We run it SKELETON-TEACHER-FORCED: the existing skeleton
  (ours, #407's, or #408's) is tokenized as the prefix and only the skin
  tokens are generated.
- **Source:** VAST-AI-Research — https://github.com/VAST-AI-Research/SkinTokens
  — code **MIT**. Weights: https://huggingface.co/VAST-AI/SkinTokens —
  **MIT** (license tag verified 2026-07, ungated). The AR backbone is
  Qwen3-0.6B (**Apache-2.0**).
- **Components** (exported by `scripts/export-skintokens-onnx.py`, a
  one-time offline developer tool — not shipped): `mesh_cond.onnx`
  (Michelangelo shape encoder + projection), `vae_cond.onnx` (FSQ-CVAE
  conditioning encoder), `embed.onnx` + `decoder.onnx` (Qwen3-0.6B causal
  step with explicit KV cache), `skin_decode.onnx` (FSQ code lookup + the
  CVAE weight decoder), plus `skintokens.json` (the config manifest the
  C++ runtime reads — vocab layout, tokens-per-skin, point count,
  normalisation). Export parity vs the torch reference validated to ~1e-5
  relative on every graph.
- The app runs the graphs via ONNX Runtime (`src/SkinTokensPredictor.cpp`),
  downloading them on first use to `AppData/ai_models/skintokens/`
  (~2.3 GB — the decoder alone is 1.66 GB fp32). Base URL override
  `QTMESH_SKINTOKENS_MODEL_BASE_URL` / `QSettings ai/skintokensModelBaseUrl`;
  offline guard `QTMESH_SKINTOKENS_NO_DOWNLOAD`. Any failure (non-ONNX
  build, models absent, invalid hierarchy) falls back to GeodesicVoxel with
  a reported reason.

## TripoSR — image-to-3D mesh generation (epic #764)

- **Model:** TripoSR single-image 3D reconstruction (DINO ViT tokenizer +
  triplane transformer + NeRF decoder), exported to ONNX as an encoder
  (image → triplane) + decoder (triplane + points → density/color) pair.
- **Source:** Tripo AI + Stability AI — *"TripoSR: Fast 3D Object Reconstruction
  from a Single Image"* (arXiv 2403.02151).
  https://github.com/VAST-AI-Research/TripoSR — code **MIT**.
  Weights: https://huggingface.co/stabilityai/TripoSR — **MIT** (code AND weights).
- MIT code+weights is the deciding factor: it clears QtMeshEditor's permissive-
  redistribution bar (Homebrew / Snap / WinGet / Docker), the same reason UniRig
  (#408) passed. Non-commercial SF3D / Stable-Fast-3D was rejected on license.
- The host-side iso-surface step (density grid → mesh) is a native, from-scratch
  Lorensen marching cubes (`src/ImageTo3D/MarchingCubes.{h,cpp}`, public-domain
  tables — no vendored/GPL dependency); TripoSR's own `torchmcubes` is torch/GPU-only.
- The ONNX export is produced by `scripts/export-triposr-onnx.py` (one-time,
  offline developer tool — not shipped). The app runs the resulting encoder +
  `triposr_decoder.onnx` via ONNX Runtime (`src/ImageTo3D/MeshGenPredictor.cpp`),
  downloading them on first use to `AppData/ai_models/triposr/`.
- **Encoder size tiers** (all the SAME MIT weights, just re-precisioned by the
  export script — no separate license): `triposr_encoder.onnx` (fp32, ~1.68 GB) and
  `triposr_encoder_int8.onnx` (~430 MB, ORT dynamic quantization). The user picks
  the tier; each downloads on demand. (fp16 was dropped — TripoSR's attention has a
  hardcoded Cast-to-float32 the ONNX fp16 converters can't rewrite into a loadable
  graph; int8 is smaller anyway.)
- **Hosted** on the `fernandotonon/QtMeshEditor-models` HF repo:
  `triposr/triposr_encoder.onnx`, `triposr/triposr_encoder_int8.onnx`,
  `triposr/triposr_decoder.onnx`, `rembg/u2net.onnx` (uploaded via
  `scripts/upload-triposr-models.sh`). First use downloads them; if ever absent the
  feature reports a clean "not yet hosted" state (no crash) — the RigNet precedent.

## DetailGen3D — mesh detail enhancement (epic #845, Slice G #852)

- **Model:** VAST-AI-Research *DetailGen3D: Generative 3D Geometry Enhancement via Data-Dependent Flow*
  (arXiv 2411.16820), https://github.com/VAST-AI-Research/DetailGen3D — code **MIT**; weights
  https://huggingface.co/VAST-AI/DetailGen3D — **MIT**. Built on TripoSG (same module layout); its own shape
  VAE, 24-layer DiT and DINOv2-large image encoder. Exported by `scripts/export-detailgen3d-onnx.py` (offline dev
  tool, not shipped) to five fp32 graphs (~3.6 GB), verified against PyTorch (relative max diff <= 4e-4).
- **Use:** `qtmesh enhance`, MCP `enhance_mesh`, Inspector "Enhance Detail": coarse mesh + reference image to a
  detailed mesh. Local only.
- **Hosting:** `detailgen3d/*.onnx` + `LICENSE-DetailGen3D.txt` in the models repo (overrides
  `QTMESH_DETAILGEN_MODEL_BASE_URL` / `ai/detailgenModelBaseUrl`, guard `QTMESH_DETAILGEN_NO_DOWNLOAD`), mirrored with
  its model card to `fernandotonon/QtMeshEditor-detailgen3d-onnx` (`scripts/upload-detailgen3d-models.sh`).

## TripoSG VAE encoder — mesh variants (epic #845, Slice A #846)

- **Model:** the encoder half (`encoder.*` + `quant.*`, 125 tensors) of the TripoSG shape VAE, from the
  checkpoint already used by the TripoSG backend: https://huggingface.co/VAST-AI/TripoSG — code and
  weights **MIT** (VAST-AI-Research). Exported by `scripts/export-triposg-encoder-onnx.py` (offline dev tool,
  not shipped) to `triposg_vae_encoder.onnx` (~110 MB, fp32, no new weights beyond the MIT checkpoint).
- **Use:** encodes a surface point cloud of an existing mesh into the latent the flow model denoises
  (`qtmesh variants`, MCP `generate_mesh_variants`, Inspector "AI: Variations"). Local only.
- **Hosting:** `triposg/triposg_vae_encoder.onnx` in the models repo (same overrides as the other TripoSG
  graphs: `QTMESH_TRIPOSG_MODEL_BASE_URL`, `QTMESH_TRIPOSG_NO_DOWNLOAD`). Hosted (also mirrored with its card to `fernandotonon/QtMeshEditor-triposg-vae-encoder-onnx`); sha256
  `d17dd742d19da63d1260576b485779bd994c31fdf677545e462f84d6d1917926`.

## TripoSplat — image-to-3D Gaussian splats (native ONNX backend)

- **Model:** VAST-AI TripoSplat — *"Generative 3D Gaussians with Learned
  Density Control"* (arXiv 2605.16355). One image → up to 262,144 3D Gaussians.
  Code https://github.com/VAST-AI-Research/TripoSplat — **MIT**; weights
  https://huggingface.co/VAST-AI/TripoSplat — **MIT** (pinned rev
  `56a96e603204ec410c4da60c13ea4fa09a2169a9`, code `d8db9e01`).
- **Bundled third-party weights** inside the checkpoint set:
  - **DINOv3 ViT-H** image encoder (`dino_v3_vit_h.safetensors`) — Meta's
    **DINOv3 License**: commercial use permitted; §1.b.i requires a copy of the
    licence with any redistribution of the weights or derivatives. Our
    `triposplat_dinov3.onnx` is such a derivative, so `LICENSE-DINOv3.txt` is
    hosted next to it and downloaded with the models. Not MIT — the stack must
    not be described as "entirely MIT".
  - **FLUX.2 VAE** encoder (`flux2-vae.safetensors`) — **Apache-2.0** (Black
    Forest Labs released the FLUX.2 autoencoder separately under Apache-2.0;
    the FLUX.2 [dev] *model* is non-commercial and is NOT used).
  - Upstream's **BiRefNet** matte (`birefnet.safetensors`, MIT) is not used or
    hosted: QtMeshEditor mattes with its own `BackgroundRemover`.
- **Runtime:** native C++ over ONNX Runtime, no Python
  (`src/ImageTo3D/TripoSplatPredictor.{h,cpp}`): five graphs exported by
  `scripts/export-triposplat-onnx.py` (offline developer tool, not shipped);
  parity checked with `scripts/verify_triposplat_native.py` (C++ vs the
  numpy+ORT replay: 262,144 splats within 3e-6 position / 3e-4 opacity; the
  replay itself matches upstream's sampler, corr 0.996 under fp16 MPS).
  Gaussians → mesh is QtMeshEditor-native (`SplatToMesh`).
- **Hosted** on `fernandotonon/QtMeshEditor-models` under `triposplat/`
  (~6.1 GB fp32: `triposplat_{dinov3,vae,flow,octree,gs}.onnx` + `.onnx.data`,
  `LICENSE-TripoSplat.txt`, `LICENSE-DINOv3.txt`), mirrored to the dedicated
  [`QtMeshEditor-triposplat-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-triposplat-onnx)
  card. Uploaded with `scripts/upload-triposplat-models.sh`; mirrors refreshed
  with `scripts/sync-hf-model-repos.sh triposplat`. Every file's SHA-256 is
  pinned in `TripoSplatPredictor.cpp` and verified on download and on an
  existing file (default hosting only). Overrides:
  `QTMESH_TRIPOSPLAT_MODEL_BASE_URL` / QSettings `ai/triposplatModelBaseUrl`;
  `QTMESH_TRIPOSPLAT_NO_DOWNLOAD`.

## TRELLIS.2 — image-to-3D generation, sidecar backend (default when installed)

- **Model:** Microsoft TRELLIS.2 — sparse-voxel "O-Voxel" flexible-dual-grid
  representation with volumetric PBR attributes (base color / metallic /
  roughness / alpha), 4B-parameter flow stack. NOT an ONNX consumer: it runs as
  an out-of-process **Python sidecar** (`ai/trellis2/`, Linux + NVIDIA CUDA,
  ≥24 GB VRAM recommended) because the custom sparse CUDA kernels
  (FlexGEMM/o-voxel/CuMesh) have no ONNX lowering. First runtime-Python
  component in the project; nothing is bundled — the user installs the isolated
  environment with `ai/trellis2/install.py`.
- **Source:** Microsoft — *"Native and Compact Structured Latents for 3D
  Generation"* (arXiv 2512.14692). https://github.com/microsoft/TRELLIS.2 —
  code **MIT**, pinned `75fbf0183001ed9876c8dbb35de6b68552ee08bd`. Weights:
  https://huggingface.co/microsoft/TRELLIS.2-4B — **MIT**, rev `af44b45f…`,
  ≈18.9 GB, downloaded on first generation under the user's HF account (plus
  the MIT `microsoft/TRELLIS-image-large` sparse-structure decoder).
  Companion libs JeffreyXiang/CuMesh + FlexGEMM — **MIT**, pinned in install.py.
- **License boundary (the deciding work of this integration):** upstream's
  texture bake + preview renderers use NVIDIA **nvdiffrast/nvdiffrec** (NVIDIA
  Source Code License — research/evaluation only) — both are **excluded
  entirely** (not installed/imported/invoked; `install.py` patches the MIT file
  `o_voxel/__init__.py` so the package imports without them; CI gate
  `scripts/check-trellis2-restricted-deps.sh` + `Trellis2GuardTest`). Their
  functionality is QtMeshEditor-native code: `src/ImageTo3D/Trellis2Bake.{h,cpp}`
  (xatlas unwrap + UV-space barycentric rasterizer + Ericson closest-point +
  trilinear sparse-volume sampling + meshoptimizer game-ready pipeline).
  The upstream default background remover `briaai/RMBG-2.0` is **CC BY-NC** and
  is never downloaded — the loader is stubbed and the alpha matte comes from
  the project's own U²-Net (`BackgroundRemover` keepAlpha). The conditioning
  encoder is **DINOv3** (`facebook/dinov3-vitl16-pretrain-lvd1689m`) under
  Meta's custom **DINOv3 License** — commercial use permitted, gated download,
  "Built with DINOv3" attribution; NOT MIT, so the stack must never be
  described as "entirely MIT". Full audit table + pins:
  `docs/trellis2-dependencies.md`; user guide: `docs/TRELLIS2.md`.
- Sidecar contract: `generate.py` emits raw vertices/faces + the sparse
  attribute volume as a **QTM3D interchange** file
  (`src/ImageTo3D/Trellis2Interchange.{h,cpp}`); `Trellis2Predictor` drives the
  process (JSON-line progress, cancellation, runtime discovery via
  `QTMESH_TRELLIS2_ENV`/`ai/trellis2Env`, mock mode for GPU-less e2e tests) and
  is the **default backend** (`MeshGenPredictor::defaultBackend()`) whenever
  the runtime resolves; every surface reports a clean "runtime not installed"
  message otherwise (no crash).

## TRELLIS sparse-structure encoder — shape guide (TRELLIS.2 / Pixal3D)

- **Model:** the sparse-structure VAE ENCODER `ss_enc_conv3d_16l8_fp16` from
  `microsoft/TRELLIS-image-large` (TRELLIS-1) — **MIT** (code and weights).
  TRELLIS.2 reuses TRELLIS-1's sparse-structure VAE; trellis.cpp ships only
  its decoder, so QtMeshEditor runs the encoder itself.
- **Method:** SpaceControl (training-free blockout control, **MIT**): the guide
  mesh's 64³ surface voxels are encoded and the sparse-structure flow starts
  from that latent (trellis-cli `--ss-control`, added in our trellis.cpp fork,
  pinned by `cmake/TrellisCpp.cmake`).
- **Export:** `scripts/export-trellis-ss-encoder-onnx.py` (offline, not shipped;
  fp32, opset 17; refuses a graph off torch by more than 1e-3,
  measured max error 1.8e-5). Hosted as
  `trellis2/ss_encoder.onnx` (~237 MB, SHA-256 pinned in
  `src/ImageTo3D/ShapeGuide.cpp`), downloads on first use of a guide.
  Overrides `QTMESH_SHAPE_GUIDE_MODEL_BASE_URL` / `ai/shapeGuideModelBaseUrl`,
  guard `QTMESH_SHAPE_GUIDE_NO_DOWNLOAD`. Upload: `scripts/upload-shape-guide-encoder.sh`
  (aggregate repo `trellis2/` + the MIT licence text, and the dedicated mirror
  [`QtMeshEditor-trellis-ss-encoder-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-trellis-ss-encoder-onnx)
  with its model card); mirror refresh: `scripts/sync-hf-model-repos.sh ssencoder`.
- The preset blockouts (house, car, bus, ...) are generated in code by
  `ShapeGuide::preset` — no third-party assets.

## NVIDIA Kimodo — text-to-motion diffusion (native runtime + Python sidecar)

- **Model:** NVIDIA **Kimodo**, `nvidia/Kimodo-SOMA-RP-v1.2` (~1.1 GB
  safetensors) — text (and multi-segment timeline) to whole-body motion on the
  SOMA skeleton. NOT an ONNX consumer: it runs as an out-of-process **Python
  sidecar** (`ai/kimodo/`), the TRELLIS.2 pattern. Nothing is bundled or
  mirrored; the user installs the isolated environment with
  `ai/kimodo/install.py` and weights download from their publishers on the
  first generation, with the user's own Hugging Face login.
- **Licences:** code https://github.com/nv-tlabs/kimodo — **Apache-2.0**,
  pinned `e1c219c99b4b94ba48be1fb6a1cbc64ecee4c954`. Weights — **NVIDIA Open
  Model License** (commercial use permitted; keep the licence/notice with any
  redistribution — we do not redistribute). Text encoder: LLM2Vec LoRA
  adapters `McGill-NLP/LLM2Vec-Meta-Llama-3-8B-Instruct-mntp(-supervised)` —
  **MIT** — on `meta-llama/Meta-Llama-3-8B-Instruct`, **Meta Llama 3 Community
  License, GATED** (~16 GB): the user accepts Meta's licence on Hugging Face
  themselves. ARM builds only: `sse2neon` v1.8.0 (**MIT**, SHA-256 pinned in
  `install.py`) to compile Kimodo's x86-SIMD MotionCorrection extension.
- **Native runtime (no Python, `src/AIMotion/KimodoNative.cpp`) and the files we host** (decision 2026-10-29):
  - `fernandotonon/QtMeshEditor-models` `kimodo/` (+ mirror `QtMeshEditor-kimodo-onnx`): an ONNX conversion of
    `Kimodo-SOMA-RP-v1.2` (`scripts/export-kimodo-onnx.py`) — **NVIDIA Open Model License** §3.1 is met by
    shipping `LICENSE-NVIDIA-OML.txt` and `NOTICE-Kimodo.txt` ("Licensed by NVIDIA Corporation under the NVIDIA
    Open Model License") with the files, and the app downloads both with the graphs.
  - `fernandotonon/Llama-3-LLM2Vec-8B-Kimodo-TextEncoder-GGUF`: Meta-Llama-3-8B-Instruct with the LLM2Vec LoRA
    merged, Q8_0 GGUF (`scripts/export-kimodo-text-encoder-gguf.py`) — a **Meta Llama 3 derivative**, distributed
    under the Meta Llama 3 Community License: §1.b.i(A) a copy of the licence (`LICENSE-Llama-3.txt`) travels
    with it, §1.b.i(B) "Built with Meta Llama 3" is displayed on the model card, in the Inspector's Kimodo block,
    in the MCP tool description and in `ai/kimodo/README.md`, §1.b.i the model name begins with "Llama-3",
    §1.b.iii the attribution "Meta Llama 3 is licensed under the Meta Llama 3 Community License, Copyright ©
    Meta Platforms, Inc. All Rights Reserved." is in the `NOTICE` file, §1.b.iv the Acceptable Use Policy
    (`USE_POLICY-Llama-3.md`) ships alongside. The merged LLM2Vec adapters are MIT (`LICENSE-LLM2Vec-MIT.txt`).
  - Nothing downloads until the user asks (CLI `--download`, MCP `download:true`, the Inspector's Download
    button); the app pins the hosted revisions and SHA-256 digests.
  - Vendored code: NVIDIA MotionCorrection (`src/dependencies/kimodo_motion_correction`, **Apache-2.0**, licence
    file beside it), sse2neon v1.8.0 (**MIT**), Eigen 3.4.0 (**MPL-2.0**, SparseLU only). No PyTorch.
- **Quantized text encoder (sidecar, local derivative):** by default the sidecar
  quantizes the Llama 3 encoder to int8 ONCE on the user's machine, from the
  user's own gated download (`ai/kimodo/textenc_quant.py`). That checkpoint is a
  derivative of Meta Llama 3: it stays local and QtMeshEditor never bundles,
  mirrors or uploads it.
- **Training on outputs:** Kimodo outputs are not Derivative Models (NVIDIA Open
  Model License §1.1; NVIDIA claims no ownership of outputs, §2.4), so they may
  train our own text-to-motion model (`scripts/build-kimodo-t2m-corpus.py`).
  Llama 3 embeddings are never stored or used as training data.
- **Excluded:** the research-only `Kimodo-SMPLX-RP` checkpoint (NVIDIA R&D
  licence) and anything SMPL/SMPL-X — `generate.py` refuses any non-SOMA model.
- **Credentials:** QtMeshEditor never reads, stores, passes on a command line,
  or logs a Hugging Face token; the Hugging Face libraries in the sidecar read
  the user's own login (`hf auth login` / `HF_TOKEN` in their environment).
- **Interchange:** the sidecar writes a versioned motion NPZ (SOMA-77 local
  rotations, root path, foot contacts, rest skeleton); everything after it —
  the explicit versioned SOMA -> standard bone map (`somaskel77-standard-v1`),
  retarget (#523 incompatible-skeleton retargeter), foot pinning, undo,
  export — is QtMeshEditor C++ (`src/AIMotion/`). Saved motions re-apply with
  no Python (`--apply-motion`, MCP `motion_files`, panel "Apply saved motion…").

## QtMesh T2M — our own text-to-motion model (experimental, small)

- **Model:** `t2m-text.onnx` (~98 MB, 22.6 M parameters) — a flow-matching transformer trained from scratch by us
  (`scripts/train-t2m-text.py`, cache built by `scripts/prep-t2m-text.py`). Output: 22-role canonical world-frame
  clips, up to 5 s (root travel is estimated in the editor from the planted foot). Runs natively (ONNX Runtime,
  CPU), no Python. Selectable next to Kimodo in the Animation panel (Kimodo stays the default), CLI
  `--backend qtmesh_t2m`, MCP `backend:"qtmesh_t2m"`.
- **Training data:** (1) 3,400 clips WE generated with NVIDIA Kimodo (`scripts/build-kimodo-t2m-corpus.py`) —
  Kimodo outputs are not Derivative Models under the NVIDIA Open Model License (see the Kimodo entry), so they may
  train our model; (2) the windows behind the v8 action-label model: the curated template library
  (`motion-library-v2.json`) and the scraped motion corpus (`QtMeshEditor-motion-corpus`) — **CC0 and CC-BY-4.0**.
  The CC-BY credits of both travel with the model as `ATTRIBUTION.md` (downloaded with it). Kimodo's Llama 3 text
  embeddings were never stored or trained on: our model is conditioned on Qwen3 embeddings computed separately.
- **Text encoder:** **Qwen3-Embedding-0.6B** (Qwen team, Alibaba Cloud) — **Apache-2.0** (declared on the model
  card; the repository ships no LICENSE file, so we ship the Apache-2.0 text with an attribution header as
  `LICENSE-Qwen3-Embedding.txt`). Used as a Q8_0 GGUF (~640 MB) through the bundled llama.cpp.
- **Hosting:** `fernandotonon/QtMeshEditor-models` `qtmesh_t2m/` (the app's source, pinned to a hub commit with
  SHA-256 digests) and `fernandotonon/QtMeshEditor-t2m` `qtmesh_t2m/` (model card with Kimodo comparison GIFs):
  `t2m-text.onnx`, `t2m-text.json`, `Qwen3-Embedding-0.6B-Q8_0.gguf`, `LICENSE-Qwen3-Embedding.txt`,
  `ATTRIBUTION.md`. Downloads only on request. Overrides `QTMESH_QTMESH_T2M_BASE_URL` / QSettings
  `ai/qtmeshT2mBaseUrl`, guard `QTMESH_QTMESH_T2M_NO_DOWNLOAD`.

## U²-Net — background removal for image-to-3D (epic #764)

- **Model:** U²-Net salient-object detection (`u2net.onnx`) — the default
  foreground-segmentation model shipped by [rembg](https://github.com/danielgatis/rembg).
- **Source:** Qin et al., *"U²-Net: Going Deeper with Nested U-Structure for
  Salient Object Detection"* (Pattern Recognition 2020),
  https://github.com/xuebinqin/U-2-Net — code **Apache-2.0**; the released ONNX
  weights are redistributed by rembg under the same permissive terms.
- Used only as a **pre-process** for TripoSR image-to-3D (`src/BackgroundRemover.cpp`):
  isolate the subject so the reconstruction sees a clean background. Downloads on
  first use to `AppData/ai_models/rembg/u2net.onnx` (override
  `QTMESH_REMBG_MODEL_BASE_URL` / `QSettings ai/rembgModelBaseUrl`; offline guard
  `QTMESH_REMBG_NO_DOWNLOAD`). Falls back to the raw image when unavailable.

## Depth-Anything-V2-Small — photo depth estimation (issue #1018, epic #818 C4)

- **Model:** `depth-anything/Depth-Anything-V2-Small-hf` exported to ONNX
  (`depth/da2_small.onnx`, ~99 MB), monocular relative-depth estimation from a
  single photograph.
- **Licence: Apache-2.0 — the Small variant ONLY.**
  **Depth-Anything-V2 Base and Large are `cc-by-nc-4.0` and must NEVER be
  shipped** (non-commercial, fails the project's permissive-redistribution bar
  the same way SF3D and Hunyuan3D did). This is not left to reviewer vigilance:
  `scripts/export-depth-anything-onnx.py` queries the HF model API at export
  time and **hard-fails** on any licence outside its allow-list, before
  downloading a single weight.
- **Mirror repo:**
  [`QtMeshEditor-depthanything-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-depthanything-onnx)
  (standalone model card + I/O contract; the runtime downloads from the
  aggregate repo under `depth/`). Refresh with
  `scripts/sync-hf-model-repos.sh depthanything`.
- **Used by** `src/PhotoDepth.{h,cpp}`: CLI `qtmesh material --photo-depth
  <img> [-o out.png] [--depth-letterbox]`. Produces an 8-bit grayscale map with
  **near = bright**, the same convention `MeshDepthRenderer` emits, so a photo
  and a rendered mesh can feed `SDWorker::generateTextureControlled`
  interchangeably. Downloads on first use to `AppData/ai_models/depth/`
  (override `QTMESH_DEPTH_MODEL_BASE_URL` / `QSettings ai/depthModelBaseUrl`;
  offline guard `QTMESH_DEPTH_NO_DOWNLOAD`).
- **Export contract:** input `pixel_values` float32 `[1,3,518,518]`
  ImageNet-normalised; output `predicted_depth` float32 `[1,518,518]`, larger =
  nearer. The spatial dims are **pinned, not dynamic**: a dynamic-axis export
  traces cleanly but drifts from the traced resolution (measured 2.3e-02
  relative error at 462² and 4.9e-02 at 392², versus 2.7e-06 at 518²) because
  the ViT position-embedding interpolation is only partly captured. The
  reference preprocessor resizes every input to 518 anyway, so pinning costs
  nothing and removes a silent-wrong-answer failure mode.
- **Parity-verified before upload:** the export script asserts torch-vs-ORT
  agreement on both noise and a smooth structured image (measured 4.1e-06 and
  6.9e-06 max abs difference) and refuses to write a graph with any non-finite
  output. This exists because the UniRig export (#1025) shipped a graph
  emitting 100% NaN latents that went unnoticed for months.

## Audio2Face-3D — audio-driven ARKit lipsync (issue #1019, epic #818 C1)

- **Model:** NVIDIA **Audio2Face-3D v2.3 "Mark"** — `network.onnx` (~76 MB),
  `model_data.npz` (~204 MB, the PCA basis), `bs_skin.npz` (~39 MB, the
  character's ARKit-52 blendshape deltas), plus two small JSON configs. Audio
  in, 301 coefficients out, reconstructed to a mesh deformation and solved
  into ARKit blendshape weights.
- **Licence: NVIDIA Open Model License — commercial use and redistribution
  explicitly permitted, NOTICE file REQUIRED.** `A2FPredictor::load` writes
  that NOTICE beside the weights on first fetch so the attribution travels
  with any copy of the directory.
  <https://www.nvidia.com/en-us/agreements/enterprise-software/nvidia-open-model-license/>
- **Audio2Emotion is DELIBERATELY NOT SHIPPED.** NVIDIA licenses those weights
  separately, permitting use only together with Audio2Face — a use-restriction
  that fails this project's bar. Emotion is therefore a **user-supplied
  26-dimensional vector** (`--emotion joy=0.6`), never a predicted one. Do not
  add the A2E model to the fetch list to "complete" the feature.
- **Hosting — the one model we do NOT mirror.** Every other entry here is
  re-hosted on `fernandotonon/QtMeshEditor-models`; this one is fetched
  directly from NVIDIA's own repo
  [`nvidia/Audio2Face-3D-v2.3-Mark`](https://huggingface.co/nvidia/Audio2Face-3D-v2.3-Mark),
  because re-hosting would take on a redistribution obligation for no benefit.
  Overridable via `QTMESH_A2F_MODEL_BASE_URL` / `ai/a2fModelBaseUrl`; offline
  guard `QTMESH_A2F_NO_DOWNLOAD`.
- **Integrity:** the three large files carry NVIDIA's published Git-LFS oids,
  pinned in `kFiles` and verified by `ModelFetch` on download AND on files
  already on disk (the #1025 lesson: a corrupted model is byte-identical in
  size, loads without complaint, and produces garbage). Pinning is applied
  only for the default base URL, since a mirror override may legitimately
  serve a different export. The two JSON files are not LFS-tracked and carry
  no published oid, so they stay unpinned rather than pinned to a value we
  invented.
- **Why no mesh correspondence is needed:** the network emits a deformation of
  NVIDIA's own character, but NVIDIA also ships that character's ARKit-52
  deltas — so the weights are recovered by projecting the predicted motion
  onto those 52 shapes. Weights carry no topology, so they drive any mesh with
  ARKit targets, including the ones `qtmesh facerig` generates. 51 of our 52
  names match NVIDIA's verbatim (they spell `_neutral` as `neutral` and add a
  bonus `tongueOut`).
- **Convention trap — `mouthClose`.** ARKit defines it as a counter-shape to
  `jawOpen`; NVIDIA's character authors it with the OPPOSITE sign (cosine with
  `jawOpen` +0.41 on their basis vs −0.46 on a true ARKit rig), so the solved
  weight over-drives the lower lip on replay. Corrected by a 0.5 multiplier
  through NVIDIA's own `bsWeightMultipliers` table, keyed by pose NAME — the
  npz is a zip, so its entry order is arbitrary and the `poseNames` array
  inside it is authoritative.

## LaMa — texture inpainting (issue #1017, epic #818 C3)

- **Model:** LaMa (large-mask inpainting) exported to ONNX, hosted as
  `pbr/lama.onnx` (~200 MB). Fills masked regions of a texture with plausible,
  seamlessly continued content.
- **Algorithm/paper:** Suvorov et al., *"Resolution-robust Large Mask Inpainting
  with Fourier Convolutions"*, WACV 2022.
- **Licence: Apache-2.0 — code AND weights**, so it clears the project's
  permissive-redistribution bar (the same test TripoSR / UniRig / BiRefNet
  passed). Source graph: [`Carve/LaMa-ONNX`](https://huggingface.co/Carve/LaMa-ONNX).
  `scripts/export-lama-onnx.py` queries the HF model API and **hard-fails** on
  any licence outside its allow-list before downloading a weight.
- **WHICH FILE — the plainly-named `lama.onnx` in that repo is BROKEN.** It
  fails ONNX Runtime shape inference on a `DFT` node (LaMa's Fourier
  convolution) and cannot be loaded at all:
  `Op (DFT) [ShapeInferenceError] one-sided DFT requires real input`. The
  sibling **`lama_fp32.onnx` loads and runs correctly**, and is what we fetch
  and re-host under the plain name. The export script asserts this by loading
  the graph and printing an actionable message if it is the broken one — the
  trap is otherwise invisible until first use in the field.
- **Mirror repo:**
  [`QtMeshEditor-lama-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-lama-onnx)
  (standalone model card + I/O contract; the runtime downloads from the
  aggregate repo under `pbr/`). Refresh with
  `scripts/sync-hf-model-repos.sh lama`.
- **Used by** `src/TextureInpaint.{h,cpp}`: CLI `qtmesh material --texture
  <img> --inpaint --mask <mask.png> [-o out.png] [--mask-dilate N]`, MCP
  `inpaint_texture`, and the texture-paint **Inpaint** button (fills the current
  smart selection). Downloads on first use to `AppData/ai_models/pbr/`
  (override `QTMESH_INPAINT_MODEL_BASE_URL` / `QSettings ai/inpaintModelBaseUrl`;
  offline guard `QTMESH_INPAINT_NO_DOWNLOAD`).
- **Export contract (measured, not documented upstream):**
  input `image` float32 `[1,3,512,512]` RGB **scaled to [0,1]**;
  input `mask` float32 `[1,1,512,512]`, 1 = inpaint, 0 = keep;
  output `output` float32 `[1,3,512,512]` RGB **already in 0..255**.
  Note the **asymmetry** — in [0,1], out 0..255. Feeding an un-scaled image
  produces a near-white result (measured mean 246.6 vs a correct 128.6) with no
  error raised, so both the export script and `TextureInpaint_test.cpp` assert
  it. The spatial dims are pinned, so larger textures are processed in
  overlapping 512² tiles with a feathered seam blend (the `PbrMapSynth`
  approach).
- **Verified before upload:** the export script refuses to host a graph that
  does not load, emits non-finite values, alters unmasked texels (measured
  leakage MAE 0.0000), or leaves the masked region unchanged (a pass-through
  would satisfy every other check). Measured on a thin-seam mask — the real
  UV-bleed case — LaMa reconstructs held-out ground truth to **MAE 9.15 / 255
  (3.6%)** with zero leakage.

## PBRify_Remix — PBR map synthesis (issue #404)

- Three SPAN models from https://github.com/Kim2091/PBRify_Remix — **CC0-1.0**,
  trained on CC0 AmbientCG / Poly Haven textures.

## Real-ESRGAN — texture upscaling (issue #405)

- Real-ESRGAN x2plus / x4plus from https://github.com/xinntao/Real-ESRGAN —
  **BSD-3-Clause**.

## RMIB — animation in-betweening (issue #409)

- **Model:** an RMIB-style (Robust Motion In-betweening) transformer that
  predicts intermediate poses between two keyframes, exported to ONNX (~13 MB).
- **Algorithm/paper:** Harvey, Yurick, Nowrouzezahrai, Pal — *"Robust Motion
  In-betweening"*, SIGGRAPH 2020 (Ubisoft La Forge). The *algorithm* (a
  transition transformer over a fixed skeleton/feature layout) is published and
  unencumbered; the app ships a from-scratch ONNX runtime for it
  (`src/MotionInbetween.cpp`), not Ubisoft's research code — and the shipped
  weights are **our own**, trained from scratch (see below), NOT Ubisoft's.
- **Training data:** **CMU Graphics Lab Motion Capture Database**
  (mocap.cs.cmu.edu) — permissively licensed: free to use/modify/redistribute
  *including in commercial products*; the only restriction is you may not RESELL
  the motion data itself. Credit: mocap.cs.cmu.edu. This is what makes our
  weights redistributable under the project's permissive bar — the rest of the
  in-betweening field standardizes on **LAFAN1** (Ubisoft LaForge), which is
  **CC-BY-NC-ND** (non-commercial / no-derivatives) and was therefore rejected,
  same posture as RigNet for #408.
- **Skeleton:** trained on the 22 CMU core-body joints (hips/spine/neck/head +
  both arms + both legs). At runtime `MotionInbetween::canonicalIndexForBone()`
  maps arbitrary rig bones (Mixamo / generic / CMU naming) onto these 22 roles;
  rigs that don't resolve a strong majority fall back to the spline.
- **Export tool:** `scripts/export-rmib-onnx.py` (one-time, offline, NOT shipped
  — the app never runs Python). Produces `rmib.onnx` (input `[1,2,220]` →
  output `[1,8,220]`).
- **Hosting:** `rmib.onnx` is hosted in the
  [`fernandotonon/QtMeshEditor-models`](https://huggingface.co/fernandotonon/QtMeshEditor-models)
  HF repo under `inbetween/` and downloads on first use to
  `AppData/ai_models/inbetween/` (override `QTMESH_INBETWEEN_MODEL_BASE_URL` /
  `QSettings ai/inbetweenModelBaseUrl`; offline guard `QTMESH_INBETWEEN_NO_DOWNLOAD`).
- **Fallback:** when ONNX is disabled, the model can't be fetched, or a rig
  doesn't map to the canonical skeleton, the feature uses its deterministic
  spline fallback (cubic-Hermite + shortest-arc slerp) — always present, needs
  no model, and visibly smoother than naive linear interpolation. The trained
  model measurably beats slerp on held-out CMU motion (rotation error < half).

## Mesh part segmentation (issue #410, categories #818 B2)

- **Models:** a family of PointNet++-style point-cloud part-segmentation
  networks, one small ONNX per mesh CATEGORY, plus a tiny category classifier
  for Auto dispatch — all exported to ONNX and run by `src/MeshSegmenter.cpp`
  (the fourth ONNX consumer):
  - `meshseg.onnx` — body (head / torso / left+right arm / left+right leg);
  - `meshseg_vegetation.onnx` — trunk / branch / foliage / root / flower;
  - `meshseg_vehicle.onnx` — vehicle_body / wheel / window / wing / rotor;
  - `meshseg_building.onnx` — wall / roof / window / door / chimney / foundation;
  - `meshseg_category.onnx` — point-cloud → {body, vegetation, vehicle,
    building} (PointNet max-pool classifier, ~0.1 MB).
  The non-body models are trained on **procedurally generated synthetic
  shapes we own** (parametric trees / vehicles / buildings with exact
  by-construction labels — CC0, ours); the classifier trains on the same
  generators + the mined body corpus. No third-party data at all in those
  four files.
- **Training data — synthetic / permissively derived.** The standard
  part-segmentation datasets (**ShapeNet-Part**, **PartNet**) are
  **non-commercial research-only** and so were rejected (same bar as #408
  RigNet / #409 LAFAN1). The shipped v2 model is trained on a mix of
  **synthetic surface-sampled bodies we own** (three parametric body plans —
  humanoid incl. chibi proportions, quadruped, biped-with-tail — with exact
  by-construction labels; CC0, ours) and **CC0 rigged characters mined for
  exact rig-derived labels** (Quaternius packs; provenance ledger kept with
  the corpus). The derivation + labels are ours, all sources are CC0, so the
  weights are redistributable. See `docs/MESH_SEGMENTATION_STRATEGY.md` for
  the v1 failure analysis, the canonicalisation pipeline, and the
  multi-category roadmap.
- **Mined real data (continual improvement) — CC0 / CC-BY only.** Synthetic
  primitives can't capture real surface distributions, so the corpus is
  optionally augmented with REAL rigged characters mined for exact labels via
  `qtmesh segment <mesh> --dump-training-data` (rig bone-weight → bone name →
  part; `AutoRig::rigPriorPartLabels`). **Because the shipped weights are a
  derived work of the training data, only sources that clear the project's
  permissive-redistribution bar may be mined:** CC0 (Quaternius / Poly Pizza /
  Kenney rigged characters) or CC-BY with attribution recorded in the corpus
  `SOURCES.md`. **Mixamo (Adobe) is explicitly NOT used** — its EULA does not
  clearly permit training a redistributable commercial model, and "trained on"
  obligations are an unsettled legal frontier; shipping Mixamo-derived weights
  would be the first asset in the repo resting on "probably fine" rather than
  "provably clean", inconsistent with every other AI asset here. `scripts/
  fetch-training-rigs.sh` (curated CC0 source ledger) + `scripts/
  mine-training-data.sh` assemble + mine the corpus; `export-meshseg-onnx.py
  --real-data <dir>` mixes it into the synthetic set.
- **Model architecture:** a PointNet++-style segmenter with two kNN
  local-aggregation blocks (~1 MB ONNX), trained at the app's inference
  sample size (4096 points). Validated against EXACT rig-derived ground truth
  on held-out CC0 rigs and on out-of-distribution rigged characters kept out
  of training; accuracy figures live in `docs/MESH_SEGMENTATION_STRATEGY.md`.
- **Export tool:** `scripts/export-meshseg-onnx.py` (one-time, offline, NOT
  shipped — the app never runs Python; it synthesises the data + trains + exports).
- **Hosting:** every `meshseg*.onnx` (body + the category models + the
  classifier) is hosted in the
  [`fernandotonon/QtMeshEditor-models`](https://huggingface.co/fernandotonon/QtMeshEditor-models)
  HF repo under `segment/` (the app's download source) and downloads on first
  use to `AppData/ai_models/segment/` (one shared override
  `QTMESH_SEGMENT_MODEL_BASE_URL` / `QSettings ai/segmentModelBaseUrl`;
  offline guard `QTMESH_SEGMENT_NO_DOWNLOAD` covers the whole family).
  Each model also has a dedicated standalone HF repo with its own model card
  (`QtMeshEditor-mesh-segmentation` for body, plus
  `…-mesh-segmentation-{vegetation,vehicle,building,category}`), refreshed
  from the aggregate via `scripts/sync-hf-model-repos.sh`.
- **Fallback:** when ONNX is disabled, the model can't be fetched, or inference
  fails, the feature uses a deterministic **geometric** segmenter (connected-
  component islands + an up-axis/lateral spatial heuristic, refined by rig
  bone-proximity when available) — always present, no model needed, and good
  enough for reasonable head/torso/limb labels on upright humanoids.

## SAM 2.1 Hiera-Small — generic (any-object) part segmentation (issue #1179)

- **Model:** Meta's [SAM 2](https://github.com/facebookresearch/sam2)
  (*"SAM 2: Segment Anything in Images and Videos"*, Ravi et al. 2024),
  checkpoint `sam2.1_hiera_small.pt`. **Code and weights: Apache-2.0.** All
  credit for the model goes to Meta AI / FAIR.
- **What is hosted** (`fernandotonon/QtMeshEditor-models` under `segment/`,
  mirrored with a model card at
  [`QtMeshEditor-sam2-onnx`](https://huggingface.co/fernandotonon/QtMeshEditor-sam2-onnx)):
  `sam2.1_hiera_small_encoder.onnx` (138 MB, image encoder) and
  `sam2.1_hiera_small_decoder.onnx` (21 MB, prompt encoder + mask decoder),
  plus Meta's licence text as `LICENSE-SAM2.txt`, which the app downloads next
  to the graphs. A format conversion only (no fine-tuning):
  `scripts/export-sam2-onnx.py` (SAM 2 commit `2b90b9f5`), which refuses to
  finish unless the graphs match Meta's `SAM2ImagePredictor` (mask IoU ≥ 0.99,
  measured ≥ 0.9995). Uploaded with `scripts/upload-sam2-models.sh`.
- **Download:** first use, ~160 MB, to `ai_models/segment/`. The default URL is
  pinned to an HF commit and every file is checked against its SHA-256 (also an
  existing file), in `src/GenericSeg/SamMaskProvider.cpp`; re-exporting means
  updating the revision and the digests together. Overrides shared with the
  segmentation models above: QSettings `ai/segmentModelBaseUrl`,
  `QTMESH_SEGMENT_MODEL_BASE_URL` (a mirror is not digest-checked),
  `QTMESH_SEGMENT_NO_DOWNLOAD`.
- **Method:** the SAMesh pipeline (Tang et al., arXiv 2408.13679) is our own
  implementation, not SAMesh's code (that repository has no licence). See
  `docs/GENERIC_SEGMENTATION_DESIGN.md`.

## Text-to-motion template library (issue #411)

- **Not a learned model — a curated motion CLIP LIBRARY.** The #411 spike (see
  `docs/TEXT_TO_MOTION_SPIKE_411.md`) found that off-the-shelf generative text-to-
  motion models (MDM, T2M-GPT, MotionGPT) are all trained on **HumanML3D / KIT-ML**,
  which derive from **AMASS** = **academic / non-commercial** (the same wall as
  #409 LAFAN1). A from-scratch generative model proved feasible-but-hard (collapses
  without multi-day ML effort), so the shipped MVP is a **template-clip** approach.
- **Data:** a curated set of clips from the **CMU Graphics Lab Motion Capture
  Database** (mocap.cs.cmu.edu) — **permissively licensed, commercial-OK** (the same
  source as the #409 RMIB model). Built offline by `scripts/build-motion-library.py`
  into a `qtmesh-motion-library-v3` JSON (per-frame, per-joint canonical WORLD-frame
  quaternions on the 22-joint CMU core-body skeleton) — no model weights, no AMASS.
  The v4 library build selects each clip's **active window** (max motion energy,
  snapped to a calm near-neutral start frame — the retarget deltas against clip
  frame 0), replacing the first-4-seconds slices that mostly captured idle
  lead-ins, and covers **13 actions** (walk, run, jump, dance, march, kick,
  punch, wave, climb, sit, throw, boxing, idle, sweep, wash) with SEVERAL
  takes per action — the matcher picks among them at random so repeat
  generates vary while every result is real mocap.
- **Hosting:** `motion/motion-library.json` (~4 MB, 47 clips / 15 actions) in the
  [`fernandotonon/QtMeshEditor-models`](https://huggingface.co/fernandotonon/QtMeshEditor-models)
  HF repo, downloaded on first use to `AppData/ai_models/motion/` (override
  `QTMESH_MOTION_LIBRARY_BASE_URL` / `QSettings ai/motionLibraryBaseUrl`; offline
  guard `QTMESH_MOTION_NO_DOWNLOAD`).
- **Retargeting:** `AnimationMerger::applyMotionClip` maps the canonical clip onto
  the user's rig via `MotionInbetween::canonicalIndexForBone` (shared with #409).
- **Generative path (opt-in, experimental) — trained by us.** `motion/t2m.onnx`
  (+ `t2m-vocab.json`), a CVAE transformer trained **from scratch on the same
  CMU source** by `scripts/prep-t2m-v4.py` + `scripts/train-t2m-onnx-v4.py`
  (offline dev tools, not shipped): 30 fps world-frame windows with neutral
  starts, absolute-pose decoder, per-sample + rotation-space velocity matching,
  derived-local supervision (what the retarget renders), and z=0 latent
  supervision (the app's inference condition). The vocab json declares
  `"frame":"world"` so model clips ride the same retarget path as the template
  library. Selected via `--model` (CLI) / `model:true` (MCP) / the GUI
  checkbox; the template library remains the default and the automatic
  fallback. Same CMU licensing basis as above.

## ICT-FaceKit — ARKit blendshape template for face auto-rig (epic #889)

- **Asset (not a learned model):** the ICT-FaceKit generic neutral head
  (`generic_neutral_mesh.obj`) + its per-expression meshes named after the
  ARKit blendshapes (`jawOpen`, `mouthSmile_L`, `eyeBlink_L`, `browInnerUp_L`,
  …), all sharing one topology (26,719 verts) so each shape = expr − neutral.
- **Source / license:** [USC-ICT/ICT-FaceKit](https://github.com/USC-ICT/ICT-FaceKit)
  — **MIT** (Copyright 2020 USC Institute for Creative Technologies). The
  standard/released model is MIT; a separate "full model" tier under a
  USC-specific license is **REJECTED** (we ship only the MIT tier). MIT clears
  the permissive-redistribution bar, so the template + shapes are hostable on
  the `fernandotonon/QtMeshEditor-models` HF repo (Slice B, #890) — packed by
  `scripts/export-arkit-template.py` into `facerig/arkit_template.bin` and
  uploaded by `scripts/upload-facerig-template.sh`; it downloads on first use.
- **How it is used:** the template is the *source* for **deformation transfer**
  (Sumner & Popović 2004) — QtMeshEditor fits it to the user's neutral head via
  native non-rigid ICP (Amberg 2007), then transfers each of the 52 ARKit
  expressions onto the user's topology, attaching them as `Ogre::Pose` morph
  targets so face performance capture (#869) works on the mesh. **No ML model,
  no ONNX** — it is a deterministic geometry algorithm (sparse linear solve),
  implemented natively in `src/FaceRig/` (Slices C/D/E). The offline spike
  (`scripts/spike-facerig.py`, not shipped) validated the approach first
  (see `docs/FACE_RIG_SPIKE.md`). Verified end-to-end on
  a decimated, different-topology face: mean 0.008% / max 0.61% NRICP fit and
  51 attached shapes. Surfaced via `qtmesh facerig`, MCP `add_arkit_blendshapes`,
  and the Inspector "Add ARKit Blendshapes" button. See `docs/FACE_RIG.md`.
- **Facial-landmark anchoring (landmark pass):** the NRICP fit is anchored to
  real face features by **MediaPipe Face Mesh V2** (`face_landmarks.onnx`,
  **Apache-2.0** — the same model the mocap face-capture uses, #869). We render
  the head front-on, detect the 478 landmarks, back-project them to the mesh
  surface, and pin the matching template vertices — so the template lands on the
  actual eyes/nose/mouth instead of a low-residual-but-mis-oriented drape. Hosted
  under `facerig/face_landmarks.onnx` (a copy of the mocap graph); downloads on
  first use; `ENABLE_ONNX`-guarded with a graceful unanchored-fit fallback.
- **Rejected alternatives:** Wrap3D (commercial, used by the reference impl for
  NRICP — we implement NRICP natively instead), FLAME-based 3DMMs
  (research-only), any generative expression model on non-commercial data.
  Landmark detectors trained on 300W / WFLW / InsightFace (dlib, PIPNet,
  2d106det) were rejected — their weights carry research-only / non-commercial
  terms; MediaPipe FaceMesh (Apache-2.0) is the clean choice.

## Performance capture (epic #869)

### MediaPipe Face Landmarker + Pose Landmarker — face/pose capture (#870/#872/#874)

- **Models:** Google MediaPipe `face_landmarker.task` (BlazeFace short-range
  detector + Face Mesh V2 478-landmark model + 52-blendshape MLP-Mixer) and
  `pose_landmarker_full.task` (BlazePose detector + 39-landmark model with
  world coordinates), converted TFLite → ONNX.
- **License:** **Apache-2.0, code AND models** (Google's MediaPipe release —
  the stack the entire VTuber ecosystem builds on). Ship the Apache-2.0
  notice next to the hosted weights.
- The ONNX export is produced by `scripts/export-facecap-onnx.py` (one-time,
  offline dev tool — not shipped), which also **asserts numerical parity**
  against the Python `mediapipe` reference (landmarks ≤ 0.59 px, blendshapes
  ≤ 0.0148 abs, pose world landmarks ≤ 1.02 cm on the test set). Conversion
  recipe, pre/post-processing contracts and measured latencies:
  `docs/MOCAP_SPIKE.md`. The app runs the five graphs via ONNX Runtime,
  downloading them on first use to `AppData/ai_models/mocap/{face,pose}/`.
- **Rejected face alternatives:** DECA / EMOCA / SPECTRE (all regress the
  FLAME 3DMM — research-only license), ARKit (iOS-only), OpenSeeFace (MIT
  code but weaker blendshape story).

### SAM 3D Body + MHR — body capture quality path (#870/#874) — decision record

- **MHR (Momentum Human Rig)** — the 127-joint parametric rig SAM 3D Body
  poses — is **Apache-2.0** (https://github.com/facebookresearch/MHR, assets
  v1.0.1). Skeleton definition (names, hierarchy, pre-rotations, derived rest
  world pose) extracted to `mhr_skeleton.json` by
  `scripts/export-bodycap-onnx.py --mhr-assets`. Apache-2.0 permits use,
  modification, and redistribution (including our derived `mhr_skeleton.json`)
  for any purpose incl. commercial, provided the LICENSE + NOTICE are retained
  and modifications are marked — we ship the Apache-2.0 notice next to the
  derived skeleton on the HF repo. No copyleft, no field-of-use restriction.
- **SAM 3D Body checkpoints** (`facebook/sam-3d-body-dinov3`, 2.1 GB) are
  under the **SAM License** (2025-11-19 text reviewed in full, 2026-07-12).
  **Verdict: PASS with conditions** — usable as an OPTIONAL,
  downloaded-on-first-use backend, never bundled:
  - §1.a grants use/reproduction/distribution/modification (ONNX conversion
    is a permitted modification, not the prohibited "reverse engineering" of
    §1.b.iv). §1.b.i permits redistributing derivatives **only under the SAM
    License with a copy attached** — rehosting converted ONNX on our HF repo
    is compliant with the license file shipped next to the weights.
  - **No non-commercial clause; model outputs are unrestricted** (§3 only
    disclaims warranty over outputs). No EU exclusion (unlike Hunyuan3D).
  - Conditions/risks recorded: the SAM backend is NOT permissive-equivalent —
    users of that one optional feature are bound by the SAM License
    (AUP-style trade-controls/military restrictions pass through); Meta may
    unilaterally amend the terms (§8); upstream access is gated (HF
    click-through sharing contact info with Meta).
  - **Status:** checkpoint download blocked pending the gated-access
    acceptance on the HF model page (our token is not yet on the authorized
    list). Export recipe proven by the community port
    (AmmarkoV/SAM3DBody-cpp: DINOv3-H+ backbone ~4.8 GB fp32 + 93 MB decoder
    → 519 MHR params). Until unblocked the body path ships **MediaPipe Pose +
    analytic IK only** (Apache-2.0, zero conditions).
- **Rejected body alternatives:** WHAM / GVHMR / TRAM / 4D-Humans (all regress
  **SMPL** — weights non-commercial, Meshcapade sells the commercial
  license), OpenPose (CMU non-commercial), FreeMoCap (AGPL).

All of the above clear QtMeshEditor's permissive-redistribution bar (MIT app,
distributed via Homebrew / WinGet / Snap / Docker). GPL/CC-BY-NC/unlicensed
models are deliberately excluded (e.g. RigNet was rejected for #408 — GPL code +
unlicensed weights — in favour of UniRig; ShapeNet-Part/PartNet were rejected
for #410 — non-commercial — in favour of synthetic bone-weight-derived labels).

## SAM 3D Body + MHR — photo to body (issue #1100, epic #1095)

`qtmesh body photo.jpg -o body.obj`, MCP `generate_body_from_photo`: one photo → a human body mesh (MHR, 18,439
vertices) whose shape/proportions come from the person.

- **What is hosted** (`fernandotonon/QtMeshEditor-models` under `sam3dbody/`, mirrored at
  `fernandotonon/QtMeshEditor-sam3dbody-onnx`): `sam3d_backbone.onnx` (+ `.data`, fp32, DINOv3-ViT-H+/16),
  `sam3d_decoder.onnx` (ray conditioning + promptable decoder + pose/camera heads), `mhr_body.onnx` (MHR forward, no
  correctives, no face model), `mhr_faces.i32`, `mhr_uv.bin` (MHR UV layout), the three **hand-refinement** graphs
  (`sam3d_decoder_v2.onnx`, `sam3d_hand_decoder.onnx`, `sam3d_hand_fuse.onnx`: Meta's "full" inference; optional downloads,
  capture falls back to body-only fingers without them), and **both licence texts**. Produced by
  `scripts/export-sam3dbody-onnx.py` from the user's own copy of Meta's checkpoint (access to the gated HF repo
  `facebook/sam-3d-body-dinov3` is required to re-export); uploaded with `scripts/upload-sam3dbody-models.sh`. No Meta
  source file is redistributed — the script imports Meta's package from a local clone.
- **Licences, per file.** The backbone, decoder and hand-refinement graphs are derivative works of the SAM Materials and are under the
  **SAM License** (2025-11-19). §1.b.i permits redistributing derivatives under that licence with a copy attached
  (`LICENSE-SAM.txt` is downloaded next to the graphs and sits in both repos). The MHR body graph, topology and UV layout derive from the
  **Apache-2.0** MHR release (`LICENSE-MHR.txt`). Accepted, recorded risks (same list as the #870 decision record above):
  indemnity (§5.b), litigation-termination, trade-controls pass-through, Meta's right to amend the terms (§8). The feature
  is optional and downloaded on first use, never bundled; the maintainer accepted the hosting risk knowingly (2026-10-20).
- **DINOv3 backbone code** is NOT used at runtime: the ONNX graph contains only operators and weights, so the application
  has no dependency on `facebookresearch/dinov3`. (The export script's torch.hub fetch of that code is a developer-machine
  step; its licence should be read by whoever re-exports.)
- **Fidelity** (vs Meta's PyTorch on the same inputs): decoder ~1e-6, backbone ~2e-5 (fp32 here vs bf16 there), MHR ~1e-4 cm;
  the full C++ pipeline reproduces Meta's body-only shape parameters to 0.015. **Not reproduced:** MHR pose correctives (664 MB;
  mean 2 mm / max 25 mm on a posed body) and the face-expression model.
- **Integrity:** every hosted file's SHA-256 is pinned in `SamBodyPredictor.cpp` and verified on download AND on an existing
  file (default hosting only; a mirror override may serve a different export). Overrides: `QTMESH_SAM3DBODY_MODEL_BASE_URL` /
  QSettings `ai/sam3dbodyModelBaseUrl`; `QTMESH_SAM3DBODY_NO_DOWNLOAD`.
- **Not used:** the community C++ port `AmmarkoV/SAM3DBody-cpp` and its ONNX files were studied for the export recipe only
  (its detector is YOLO11 = AGPL, and it vendors GPL sources — nothing from it is bundled).

## Prompt-to-3D image generation (FLUX.2-klein-4B)

- **FLUX.2-klein-4B** (Black Forest Labs) — text-to-image model used to
  GENERATE the source image for image-to-3D from a prompt. **Apache-2.0
  weights** (the open klein release; unlike FLUX.2-dev, which is
  non-commercial and NOT used). Downloaded on demand from the official/
  community conversions: diffusion GGUF (leejet/FLUX.2-klein-4B-GGUF, Q4_0),
  VAE (Comfy-Org flux2-klein split files), text encoder **Qwen3-4B**
  (Apache-2.0, unsloth GGUF Q4_K_M). ~5.2 GB total, installed under
  `ai_models/flux2_klein/`; runs on the same stable-diffusion.cpp backend as
  texture generation (distilled flow: cfg 1.0, euler, `flux2Steps` steps —
  default 8, clamped [4,20]; 4 is the distillation's MINIMUM, and the extra
  steps are what resolve anatomy, i.e. the extra-limb / malformed-hand
  artifacts users hit on character prompts).
- **SDXL Base 1.0** (Stability AI) — offered ALONGSIDE klein as a modern
  non-distilled option. The two DISTILLED entries (klein: guidance-distilled;
  SDXL Turbo: adversarial-distilled) are the ones whose few-step schedules
  cost limb/finger coherence; SDXL Base runs the full 30-step schedule with
  real classifier-free guidance and a negative prompt. (SD 1.5 is also
  non-distilled, just an older and weaker model.) **CreativeML OpenRAIL++-M**
  — verified 2026-09-18 against the HF API: `license: openrail++`, ungated,
  `content-length` 6938078334 matching the catalog entry. Slower per image
  and ~6.9 GB, so it is a user choice rather than the default.
- **SDXL Turbo — REMOVED from the catalog (2026-09-18).** Verified against
  the HF API: `license: other`, `license_name: sai-nc-community` — the
  Stability AI **Non-Commercial** Community License. QtMeshEditor is **MIT**,
  so users reasonably assume anything the app offers them is safe for
  commercial work; shipping a non-commercial model in the download list is a
  trap they have no reason to check for. It also failed the exact bar that
  rejected SF3D, FLUX.2-dev and LAFAN1, so keeping it was inconsistent.
  SDXL Base 1.0 (openrail++) is the permissive replacement, and is the
  better anatomy model anyway since Turbo is adversarial-distilled.
  **FLUX.2-dev is NOT an option** despite being the obvious quality jump: it
  is non-commercial, which fails the redistribution bar (Homebrew / Snap /
  WinGet / Docker) that klein's Apache-2.0 release was chosen to clear.
- **FLUX.3 Image Klein (5.6B) — runs OUT OF PROCESS, NOT permissive, and has
  NO download entry in AI Model Settings (support added 2026-10-21; catalog
  entry removed 2026-10-22).** Generated by sd.cpp's own `sd-cli`, shipped as the
  `qtmesh_sdcli` helper next to the editor (`src/SdCliHelper.*`,
  `cmake/SdCliHelper.cmake`, pin sd.cpp `b13a482`, `ENABLE_SD_CLI_HELPER`, ON by
  default on macOS/Linux with `ENABLE_STABLE_DIFFUSION`). **Why not in-process:**
  the editor's sd.cpp shares llama.cpp's ggml (`SD_USE_UPSTREAM_GGML`), and a
  sd.cpp new enough for FLUX.3 aborts on that shared ggml in
  `ggml_backend_sched_split_graph` — a 512-element int32 input arrives with
  stride 0 and the scheduler rejects it — on EVERY model, FLUX.2 included
  (measured on llama.cpp b9267, b11600 and b11770 with sd.cpp `8cd731e` and
  `b13a482`; root cause of the stride not found). The same sd.cpp built with its
  OWN ggml fork generates FLUX.3 correctly, hence the helper (same pattern as
  `qtmesh_trelliscpp`, whose vendored ggml also collides with llama.cpp's). The
  in-process sd.cpp stays on `545fac4` for texture generation and FLUX.2.
  FLUX.3 is offered only when the helper binary exists
  (`SDWorker::flux3Available`); it has no ControlNet, so mesh-aware depth
  texturing still needs an SD 1.5 model. **Using it (user-placed files only):**
  the user obtains the three files themselves — having accepted the licence on
  Black Forest Labs' repo — and puts them in `<AppData>/ai_models/flux3_klein/`:
  a FLUX.3 Image Klein diffusion GGUF (file name must contain "flux"), the FLUX.2
  VAE (name contains "vae", e.g. `flux2-vae.safetensors`) and a Qwen3-VL-4B
  text-encoder GGUF (name contains "qwen"; Apache-2.0). Same three-part shape as
  FLUX.2; ~6.4 GB at Q4_0. Sampling per sd.cpp: distilled, cfg 1.0, euler, 16 steps
  (`flux3Steps`, clamped [8,30]). Model name `FLUX.3-Image-Klein`; reachable via
  `--image-model` or by loading it — `imageGenModelName` still prefers a loaded
  model, and the auto-pick for prompt-to-3D stays FLUX.2-klein.
  **License: FLUX Kommunity License v1.0, NOT Apache-2.0** (read from the
  model repo's LICENSE.md, 2026-10-20): the license is personal and may not be
  assigned/sublicensed (§2.a); free commercial use of OUTPUTS only for
  "Qualifying Users" (gross annualized revenue incl. affiliates < US$5M, §1.e);
  quantized/GGUF conversions count as Derivatives, distribution limited to
  non-commercial use (§2.b); Qualifying Users must filter or review outputs
  (§2.e); use with "impact on end users" is not Non-Commercial (§1.c), so we
  must NOT bundle or mirror the weights. **Why there is no catalog download:**
  a short-lived entry pulled the GGUF from an ungated community mirror, which
  would have skipped the licence click-through Black Forest Labs' own repo
  enforces (login + accept), and the mirror is itself a quantized Derivative
  whose distribution we cannot vouch for. It is the same class as FLUX.2-dev /
  SDXL Turbo, removed or refused earlier for being a trap in an MIT app whose
  users reasonably assume everything offered is commercial-safe. So the editor
  neither hosts, bundles, mirrors nor offers to fetch these weights; the
  loader and the helper are licence-neutral and simply work on a set the user
  has placed (and is licensed to use) themselves. Not legal advice: whether a
  catalog download would have been permitted was not settled.

## OpenRigLogic — MetaHuman DNA reader / RigLogic (epic #1095)

- **Library (code, not a model):** [EpicGames/OpenRigLogic](https://github.com/EpicGames/OpenRigLogic),
  **MIT** (verified 2026-10-17 via the GitHub API and the repo `LICENSE`).
  Built from source by `cmake/OpenRigLogic.cmake` behind `-DENABLE_OPENRIGLOGIC=ON`
  (default OFF), pinned to the `5.8` stable-branch commit
  `1b20901ec6fcef119eed71a23a60ae10b3c83a44` (RigLogic 13.2.9; re-pinned from `55756aca`, which upstream orphaned when it rewrote the branch history — see `cmake/OpenRigLogic.cmake`). The `main`
  branch is documented upstream as experimental and is not used.
- **Attribution:** MIT requires the copyright notice to accompany copies. The
  static library is linked into the binary; the upstream `LICENSE` text is
  reproduced in the release licence bundle when the flag is on.
- **Character / sample assets are separate and NOT redistributed.** The
  upstream README states sample content ships via Fab under the **Fab
  Standard License**, and MetaHuman characters carry Epic's MetaHuman terms.
  QtMeshEditor bundles no DNA file: unit tests synthesise a tiny DNA with the
  library's own writer, and users supply their own DCC-exported
  `head.dna` / `body.dna`. Groom and clothing data are not part of the DCC
  Export package (upstream README) — a separate pipeline input.

## Character generator data — MHR body + ICT-FaceKit head

- **MHR (Momentum Human Rig):** body mesh, 45 identity shape vectors, skeleton and skin weights, Apache-2.0 (facebookresearch/MHR). Repacked into `character/mhr_character.qmcb`.
- **ICT-FaceKit:** neutral head, 100 identity modes and 51 ARKit expression shapes, MIT (USC-ICT/ICT-FaceKit). Repacked into `character/ict_character.qmcb` (fp16 deltas).
- Both licence texts are hosted beside the bundles (`LICENSE-MHR.txt`, `LICENSE-ICT-FaceKit.txt`) and downloaded with them. Generated characters carry no SAM weights.
- **(Retired with the MHR character generator; the MPFB generator uses the same CC0 pack through `mpfb_assets.qmcb`.) MakeHuman system-assets hairstyles (optional `character/hair_character.qmcb`):** ten hairstyles (afro01, bob01-02, braid01, long01, ponytail01, short01-04) and their diffuse textures, converted by `scripts/build-hair-assets.py` (re-bound to the MHR body, textures resized to 1024²). **CC0 1.0** — every `.mhclo` / `.obj` / `.mhmat` header reads "explicitly released as CC0 in september 2020" (copyright holders at the release: Data Collection AB, Joel Palmius, Jonas Hauquier; hairstyle authors in the pack's metadata). Source: the `makehuman_system_assets_cc0.zip` asset pack (makehumancommunity.org). The CC-BY packs (Hair 02 / 03 and others) are NOT used.

## MPFB / MakeHuman body data (Character Generator, epic #1232)

- **`mpfb_body.qmcb` + `mpfb_assets.qmcb`** (hosted on the `mpfb-assets-v1` GitHub prerelease, downloaded on first use): the MPFB base mesh (hm08), body target files, macro-target definitions, the `game_engine` rig and skin weights, plus the MakeHuman system assets (skins, eyes, eyebrows, eyelashes, teeth, tongue, hair, clothes; textures downscaled to 1024 px) and the `faceunits01` ARKit face-unit targets (Mika Suominen). **CC0 1.0** as stated by MPFB (`LICENSE.md` / `LICENSE.ASSETS.md`) and the asset packs. The MPFB add-on SOURCE CODE is GPLv3 and is not used: only data files are read, by this project's own parser. Licence text shipped beside the data as `LICENSE-MPFB-data.txt`.
