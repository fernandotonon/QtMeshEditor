#!/usr/bin/env python3
"""Export DetailGen3D (coarse mesh + image -> detail-enhanced mesh) to ONNX graphs
(epic #845, Slice G #852).

ONE-TIME, OFFLINE developer tool, not shipped, not wired into CMake/CI. Companion to
export-triposg-onnx.py (TripoSG DiT / image encoder / VAE decoder) and
export-triposg-encoder-onnx.py (TripoSG VAE encoder); the wrappers are reused.

MODEL: DetailGen3D (VAST-AI-Research/DetailGen3D, "Generative 3D Geometry Enhancement via
Data-Dependent Flow", arXiv 2411.16820). Code MIT, weights MIT (HF `VAST-AI/DetailGen3D`, license:
mit). Built on TripoSG: its own shape VAE (width 512/1024), its own 24-layer 768-wide DiT and its
own DINOv2-large image encoder, all with the TripoSG module layout, so the TripoSG recipe applies.

HOW IT DIFFERS FROM TRIPOSG (the contract the C++ side targets)
  * the flow does NOT start from Gaussian noise: the coarse mesh is encoded with the VAE encoder,
    z = mean + exp(0.5*logvar)*eps (`latent_dist.sample()`), and the 10-step rectified-flow loop
    (sigma_i = 1 - i/N, timestep 1000*sigma, shift 1.0) starts from that latent (noise_aug_level 0
    adds nothing), conditioned on a DINOv2 embedding of a reference image; CFG scale 4;
  * input cloud is 20480 surface points (xyz + normal), the mesh normalised to a 1.9 box;
  * decoding is TripoSG's (kv-cache latents graph + chunked query graph), query box +-1.005.

GRAPHS (names are what DetailGenPredictor looks for)
  detailgen3d_image_encoder.onnx   image [1,3,224,224] -> image_embeds [1,257,1024]
  detailgen3d_dit_step.onnx        latents [B,2048,64], timestep [B], image_embeds [B,257,1024] -> velocity
  detailgen3d_vae_encoder.onnx     cloud [1,N,6], queries [1,2048,6] -> mean, logvar [1,2048,64]
  detailgen3d_vae_latents.onnx     latents [1,2048,64] -> kv_cache [1,2048,1024]
  detailgen3d_vae_decoder.onnx     kv_cache, points [1,P,3] -> sdf [1,P,1]

Usage:
  python export-detailgen3d-onnx.py --code <DetailGen3D checkout or HF space dir> \
      --weights <snapshot dir> --out dist --verify
"""
import argparse
import importlib.util
import os
import sys
import types

import numpy as np
import torch
import torch.nn as nn

HERE = os.path.dirname(os.path.abspath(__file__))


def _load(name, file):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, file))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


exp = _load("exp", "export-triposg-onnx.py")          # wrappers + export_onnx + log
enc = _load("enc", "export-triposg-encoder-onnx.py")  # VaeEncoderWrapper, fps_numpy, sphere_cloud
log = exp.log


def load_pipeline(code_dir, weights_dir):
    sys.path.insert(0, os.path.abspath(code_dir))
    # CUDA-only / unused-at-export modules the package imports at module scope.
    if "torch_cluster" not in sys.modules:
        tc = types.ModuleType("torch_cluster")
        def fps(*a, **k):
            raise RuntimeError("torch_cluster stub: FPS is done outside the graph")
        tc.fps = fps
        sys.modules["torch_cluster"] = tc
        log("note", "stubbed torch_cluster (FPS stays outside the graph)")
    if "diso" not in sys.modules:
        d = types.ModuleType("diso")
        d.DiffDMC = object
        sys.modules["diso"] = d
    from detailgen3d.pipelines.pipeline_detailgen3d import DetailGen3DPipeline
    pipe = DetailGen3DPipeline.from_pretrained(weights_dir, low_cpu_mem_usage=False)
    pipe = pipe.to("cpu", torch.float32)
    for m in (pipe.image_encoder_1, pipe.transformer, pipe.vae):
        m.eval()
    return pipe


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n", 2)[1])
    ap.add_argument("--code", required=True)
    ap.add_argument("--weights", required=True)
    ap.add_argument("--out", default="./out")
    ap.add_argument("--opset", type=int, default=18)
    ap.add_argument("--verify", action="store_true")
    ap.add_argument("--skip-export", action="store_true", help="reuse the graphs already in --out (verify only)")
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    torch.manual_seed(0)

    pipe = load_pipeline(args.code, args.weights)
    vae, dit = pipe.vae, pipe.transformer
    exp.freeze_dinov2_pos_encoding(pipe.image_encoder_1, 224)

    out = lambda n: os.path.join(args.out, n)
    export = (lambda *a, **k: None) if args.skip_export else exp.export_onnx
    img = torch.rand(1, 3, 224, 224)
    emb_w = exp.ImageEncoderWrapper(pipe.image_encoder_1).eval()
    with torch.no_grad():
        embeds = emb_w(img)
    log("contract", f"image_embeds {tuple(embeds.shape)} (expect [1,257,1024])")
    export(emb_w, (img,), out("detailgen3d_image_encoder.onnx"), ["image"], ["image_embeds"], {}, args.opset)

    lat = torch.randn(2, 2048, 64)
    ts = torch.tensor([1000.0, 1000.0])
    e2 = torch.cat([torch.zeros_like(embeds), embeds], 0)
    step = exp.DiTStepWrapper(dit).eval()
    with torch.no_grad():
        vel = step(lat, ts, e2)
    log("contract", f"velocity {tuple(vel.shape)}")
    export(step, (lat, ts, e2), out("detailgen3d_dit_step.onnx"),
                    ["latents", "timestep", "image_embeds"], ["velocity"],
                    {"latents": {0: "B"}, "timestep": {0: "B"}, "image_embeds": {0: "B"}, "velocity": {0: "B"}}, args.opset)

    encw = enc.VaeEncoderWrapper(vae).eval()
    cloud = enc.sphere_cloud(20480, 0.6, 1)
    q = enc.make_queries(cloud, 2)
    tc, tq = torch.from_numpy(cloud)[None], torch.from_numpy(q)[None]
    export(encw, (tc, tq), out("detailgen3d_vae_encoder.onnx"), ["cloud", "queries"], ["mean", "logvar"],
                    {"cloud": {1: "N"}}, args.opset)

    z = torch.randn(1, 2048, 64)
    lw = exp.VaeLatentsWrapper(vae).eval()
    with torch.no_grad():
        kv = lw(z)
    log("contract", f"kv_cache {tuple(kv.shape)}")
    export(lw, (z,), out("detailgen3d_vae_latents.onnx"), ["latents"], ["kv_cache"], {}, args.opset)
    qw = exp.VaeQueryWrapper(vae).eval()
    pts = torch.rand(1, 4096, 3) * 2 - 1
    export(qw, (kv, pts), out("detailgen3d_vae_decoder.onnx"), ["kv_cache", "points"], ["sdf"],
                    {"points": {1: "P"}, "sdf": {1: "P"}}, args.opset)

    if args.verify:
        import onnxruntime as ort
        sess = lambda n: ort.InferenceSession(out(n), providers=["CPUExecutionProvider"])
        def chk(tag, a, b, tol=2e-3):
            # relative to the reference magnitude: kv caches and velocities are not unit scale
            d = float(np.abs(a - b).max()) / max(1.0, float(np.abs(b).max()))
            log("verify" if d < tol else "error", f"{tag}: max|diff|/max(1,|ref|) {d:.2e}")
            if d >= tol:
                sys.exit(1)
        chk("image_encoder", sess("detailgen3d_image_encoder.onnx").run(None, {"image": img.numpy()})[0], embeds.numpy())
        chk("dit_step", sess("detailgen3d_dit_step.onnx").run(None, {"latents": lat.numpy(), "timestep": ts.numpy(), "image_embeds": e2.numpy()})[0], vel.numpy())
        for n in (20480, 9000):
            c = enc.sphere_cloud(n, 0.6, 5 + n)
            qq = enc.make_queries(c, 3)
            om, ol = sess("detailgen3d_vae_encoder.onnx").run(None, {"cloud": c[None], "queries": qq[None]})
            with torch.no_grad():
                tm, tl = encw(torch.from_numpy(c)[None], torch.from_numpy(qq)[None])
            chk(f"vae_encoder mean N={n}", om, tm.numpy(), 1e-3)
            chk(f"vae_encoder logvar N={n}", ol, tl.numpy(), 1e-3)
        chk("vae_latents", sess("detailgen3d_vae_latents.onnx").run(None, {"latents": z.numpy()})[0], kv.numpy())
        p2 = np.random.rand(1, 3000, 3).astype(np.float32) * 2 - 1
        with torch.no_grad():
            ref = vae.decode(z, sampled_points=torch.from_numpy(p2)).sample.numpy()
        got = sess("detailgen3d_vae_decoder.onnx").run(None, {"kv_cache": kv.numpy(), "points": p2})[0]
        # the query graph is inside-positive, vae.decode is the upstream convention: accept either sign
        d = min(float(np.abs(got - ref).max()), float(np.abs(got + ref).max()))
        log("verify" if d < 1e-3 else "error", f"vae_decoder vs vae.decode (sign-agnostic): {d:.2e}; "
            f"sign = {'same' if np.abs(got-ref).max() < np.abs(got+ref).max() else 'negated'}")
        if d >= 1e-3:
            sys.exit(1)

        # Round trip: encode a radius-0.6 sphere, decode, zero crossing must sit at ~0.6.
        c = enc.sphere_cloud(20480, 0.6, 11)
        qq = enc.make_queries(c, 12)
        om, _ = sess("detailgen3d_vae_encoder.onnx").run(None, {"cloud": c[None], "queries": qq[None]})
        kv2 = sess("detailgen3d_vae_latents.onnx").run(None, {"latents": om})[0]
        radii = np.linspace(0.0, 1.0, 41, dtype=np.float32)
        pp = np.zeros((1, radii.size, 3), np.float32)
        pp[0, :, 0] = radii
        sdf = sess("detailgen3d_vae_decoder.onnx").run(None, {"kv_cache": kv2, "points": pp})[0][0, :, 0]
        cross = [radii[i] for i in range(len(sdf) - 1) if sdf[i] * sdf[i + 1] <= 0 and sdf[i] != sdf[i + 1]]
        log("verify", f"round trip: zero crossing at r={cross[0] if cross else None} (true 0.6)")
        if not cross or abs(cross[0] - 0.6) > 0.08:
            log("error", "encode->decode did not reproduce the sphere")
            sys.exit(1)
    log("done", args.out)


if __name__ == "__main__":
    main()
