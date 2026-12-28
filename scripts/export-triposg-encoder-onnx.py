#!/usr/bin/env python3
"""Export the TripoSG VAE *encoder* to ONNX (epic #845, Slice A #846).

ONE-TIME, OFFLINE developer tool — not shipped, not wired into CMake/CI. Companion to
export-triposg-onnx.py (which exports the DiT, image encoder and VAE *decoder* graphs). The encoder
turns a surface point cloud into the 2048x64 vecset latent the flow model denoises, which is what
makes SDEdit-style "variants of an existing mesh" possible (Slice B).

Licence: TripoSG code + weights are MIT (see THIRD_PARTY_AI_MODELS.md); the encoder weights are
already inside the hosted checkpoint (vae/ `encoder.*` + `quant.*`).

GRAPH   triposg_vae_encoder.onnx
  input  cloud    float32 [1, N, 6]     xyz in [-1,1] + unit normals; N dynamic
  input  queries  float32 [1, 2048, 6]  the farthest-point-sampled subset of `cloud` rows
  output mean     float32 [1, 2048, 64]
  output logvar   float32 [1, 2048, 64]
Farthest-point sampling stays OUTSIDE the graph (upstream imports torch_cluster.fps, which is
commented out and has no ONNX lowering); the C++ side picks the queries. Feed 32-65k points:
block-0 cross-attention is 2048 x N x 8 heads, so upstream's 204,800 is a training-time luxury.

Usage:
  python export-triposg-encoder-onnx.py --triposg ./TripoSG --weights <snapshot dir> --out dist --verify
"""
import argparse
import importlib.util
import os
import sys

import numpy as np
import torch
import torch.nn as nn

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("exp", os.path.join(HERE, "export-triposg-onnx.py"))
exp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(exp)   # reuses load_pipeline / export_onnx / log (main() is not run)
log = exp.log

NUM_TOKENS = 2048


class VaeEncoderWrapper(nn.Module):
    """(cloud [1,N,6], queries [1,2048,6]) -> (mean, logvar). Mirrors TripoSGVAEModel._encode with the
    FPS step lifted out: kv = [embed(xyz), normals] of the whole cloud, q = same for the queries."""

    def __init__(self, vae):
        super().__init__()
        self.vae = vae

    def forward(self, cloud, queries):
        vae = self.vae
        c = vae.config.in_channels
        x_kv = torch.cat([vae.embedder(cloud[..., :c]), cloud[..., c:]], dim=-1)
        x_q = torch.cat([vae.embedder(queries[..., :c]), queries[..., c:]], dim=-1)
        h = vae.quant(vae.encoder(x_q, x_kv))
        mean, logvar = h.chunk(2, dim=-1)
        return mean, logvar


def fps_numpy(points, k, start=0):
    """Greedy farthest-point sampling (what torch_cluster.fps(random_start=False) does)."""
    n = points.shape[0]
    idx = np.empty(k, dtype=np.int64)
    idx[0] = start
    d = np.full(n, np.inf)
    for i in range(1, k):
        d = np.minimum(d, ((points - points[idx[i - 1]]) ** 2).sum(1))
        idx[i] = int(d.argmax())
    return idx


def sphere_cloud(n, radius, seed):
    rng = np.random.default_rng(seed)
    v = rng.normal(size=(n, 3))
    v /= np.linalg.norm(v, axis=1, keepdims=True)
    return np.concatenate([v * radius, v], axis=1).astype(np.float32)   # xyz + outward normal


def make_queries(cloud, seed):
    rng = np.random.default_rng(seed)
    pool = rng.choice(cloud.shape[0], NUM_TOKENS * 4, replace=NUM_TOKENS * 4 > cloud.shape[0])
    sub = cloud[pool]
    return sub[fps_numpy(sub[:, :3], NUM_TOKENS)]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n", 2)[1])
    ap.add_argument("--triposg", required=True)
    ap.add_argument("--weights", default=None)
    ap.add_argument("--out", default="./out")
    ap.add_argument("--opset", type=int, default=18)
    ap.add_argument("--verify", action="store_true")
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    torch.manual_seed(0)

    pipe = exp.load_pipeline(args.triposg, args.weights)
    vae = pipe.vae
    enc = VaeEncoderWrapper(vae).eval()

    cloud = sphere_cloud(32768, 0.6, 1)
    queries = make_queries(cloud, 2)
    t_cloud, t_q = torch.from_numpy(cloud)[None], torch.from_numpy(queries)[None]
    with torch.no_grad():
        mean_ref, logvar_ref = enc(t_cloud, t_q)
    log("contract", f"mean={tuple(mean_ref.shape)} logvar={tuple(logvar_ref.shape)} (expect [1,{NUM_TOKENS},64])")

    # Wrapper vs upstream _encode with the FPS step replaced by our queries.
    orig = vae._sample_features
    vae._sample_features = lambda x, num_tokens=2048, seed=None: t_q
    with torch.no_grad():
        h_up = vae._encode(t_cloud)
    vae._sample_features = orig
    up_mean = h_up.chunk(2, dim=-1)[0]
    ok = torch.allclose(mean_ref, up_mean, atol=1e-5)
    log("verify" if ok else "error", f"wrapper vs vae._encode: match={ok} max|diff|={float((mean_ref-up_mean).abs().max()):.3e}")
    if not ok:
        sys.exit(1)

    path = os.path.join(args.out, "triposg_vae_encoder.onnx")
    exp.export_onnx(enc, (t_cloud, t_q), path, ["cloud", "queries"], ["mean", "logvar"],
                    {"cloud": {1: "N"}}, args.opset)

    if args.verify:
        import onnxruntime as ort
        s = ort.InferenceSession(path, providers=["CPUExecutionProvider"])
        # different N than the trace to prove N is dynamic
        for n in (32768, 12000):
            c = sphere_cloud(n, 0.6, 5 + n)
            q = make_queries(c, 3)
            om, ol = s.run(None, {"cloud": c[None], "queries": q[None]})
            with torch.no_grad():
                tm, tl = enc(torch.from_numpy(c)[None], torch.from_numpy(q)[None])
            dm = float(np.abs(om - tm.numpy()).max()); dl = float(np.abs(ol - tl.numpy()).max())
            log("verify" if dm < 1e-3 and dl < 1e-3 else "error", f"ORT vs torch N={n}: mean diff {dm:.2e} logvar diff {dl:.2e}")
            if dm >= 1e-3 or dl >= 1e-3:
                sys.exit(1)

        # Round trip: encode a radius-0.6 sphere, decode, the zero level set must sit at ~0.6.
        c = sphere_cloud(32768, 0.6, 11)
        q = make_queries(c, 12)
        om, _ = s.run(None, {"cloud": c[None], "queries": q[None]})
        radii = np.linspace(0.0, 1.0, 41, dtype=np.float32)
        pts = np.zeros((1, radii.size, 3), np.float32)
        pts[0, :, 0] = radii
        with torch.no_grad():
            sdf = vae.decode(torch.from_numpy(om), sampled_points=torch.from_numpy(pts)).sample.numpy()[0, :, 0]
        # vae.decode here is inside-NEGATIVE (the C++ side negates it); accept either sign convention
        cross = [radii[i] for i in range(len(sdf) - 1) if sdf[i] * sdf[i + 1] <= 0 and sdf[i] != sdf[i + 1]]
        log("verify", f"round trip: sdf(0)={sdf[0]:.3f} sdf(1.0)={sdf[-1]:.3f} zero crossing at r={cross[0] if cross else None} (true 0.6)")
        if not cross or abs(cross[0] - 0.6) > 0.08 or sdf[0] * sdf[-1] >= 0:
            log("error", "encode->decode did not reproduce the sphere")
            sys.exit(1)
    log("done", path)


if __name__ == "__main__":
    main()
