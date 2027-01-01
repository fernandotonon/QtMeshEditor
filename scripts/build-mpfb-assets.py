#!/usr/bin/env python3
"""Pack the MPFB / MakeHuman CC0 body data into ONE bundle (offline developer tool, NOT shipped).

  mpfb_body.qmcb   base mesh hm08 (all 19158 vertices: the helper joint cubes move with the targets and place the skeleton),
                   body topology + UVs, the 1258 .target files (fp16 deltas), macro.json, the `game_engine` rig and its weights.

INPUT   --mpfb-data  <mpfb2 checkout>/src/mpfb/data   (github.com/makehumancommunity/mpfb2)
LICENCE The data packed here is CC0 (mpfb2 LICENSE.md / LICENSE.ASSETS.md). The mpfb2 *code* is GPLv3 and is not used.

CONTAINER "QMCB1" (u32 blobCount, then per blob name, dtype, dims, bytes; read by QmcBundle). Blobs:
  base.positions f32 [V,3] (decimetres, MakeHuman space, +Y up, +Z front)   base.texcoords f32 [T,2]
  body.face_size i32 [F]   body.face_vertex i32 [sum]   body.face_uv i32 [sum]
  groups.names u8 (newline joined)  groups.start i32 [G+1]  groups.ranges i32 [R,2] (inclusive vertex ranges)
  targets.names u8 (newline joined, "macrodetails/universal-female-young-...")  targets.start i32 [N+1]
  targets.index i32 [M]  targets.delta f16 [M,3]
  macro u8 (macro.json)  rig u8 (compact JSON: bones with parent/head/tail)  weights u8 (JSON {bone: [[v,w]..]})  meta u8 (JSON)
With --faceunits (the CC0 "faceunits01" ARKit pack) its 52 targets are added as targets "faceunits/<arkitName>".

A second file, mpfb_assets.qmcb (--assets-out, needs --system-assets = the unzipped makehuman_system_assets_cc0.zip), carries the CC0 fitted assets:
  "index" u8 JSON {skins:[..], eyes:[..], eyebrows:[..], eyelashes:[..], hair:[..], clothes:[..], teeth:[..], tongue:[..]}
  "f/<type>/<name>/<file>" u8 (the .mhclo / .obj / texture PNG files; textures are downsized to <= 1024 px)

USAGE  python scripts/build-mpfb-assets.py --mpfb-data /path/to/mpfb2/src/mpfb/data --out mpfb_body.qmcb
"""
import argparse, glob, gzip, json, os, struct
import numpy as np

DT = {np.dtype("<f4"): 0, np.dtype("<f2"): 1, np.dtype("<i4"): 2, np.dtype("u1"): 3}


def write_bundle(path, blobs):
    with open(path, "wb") as f:
        f.write(b"QMCB1\0\0\0")
        f.write(struct.pack("<I", len(blobs)))
        for name, arr in blobs.items():
            arr = np.ascontiguousarray(arr)
            if arr.dtype == np.float32: arr = arr.astype("<f4")
            if arr.dtype in (np.int32, np.int64): arr = arr.astype("<i4")
            if arr.dtype == np.float16: arr = arr.astype("<f2")
            nb = name.encode()
            f.write(struct.pack("<I", len(nb))); f.write(nb)
            f.write(struct.pack("<B", DT[arr.dtype])); f.write(struct.pack("<I", arr.ndim))
            for d in arr.shape: f.write(struct.pack("<Q", d))
            raw = arr.tobytes(); f.write(struct.pack("<Q", len(raw))); f.write(raw)
    print("wrote", path, os.path.getsize(path) // 1024, "KB")


def text_blob(s):
    return np.frombuffer(s.encode(), dtype="u1")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mpfb-data", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--rig", default="game_engine")
    ap.add_argument("--faceunits", help="unzipped faceunits01.zip (CC0 ARKit face units)")
    ap.add_argument("--system-assets", help="unzipped makehuman_system_assets_cc0.zip")
    ap.add_argument("--assets-out", help="where to write mpfb_assets.qmcb")
    a = ap.parse_args()
    D = a.mpfb_data

    pos, uv, fv, fu, fs = [], [], [], [], []
    grp = None
    for line in open(f"{D}/3dobjs/base.obj"):
        if line.startswith("v "): pos.append([float(x) for x in line.split()[1:4]])
        elif line.startswith("vt "): uv.append([float(x) for x in line.split()[1:3]])
        elif line.startswith("g "): grp = line.split()[1]
        elif line.startswith("f ") and grp == "body":
            c = [p.split("/") for p in line.split()[1:]]
            fs.append(len(c)); fv += [int(p[0]) - 1 for p in c]; fu += [int(p[1]) - 1 for p in c]
    groups = json.load(open(f"{D}/mesh_metadata/basemesh_vertex_groups.json"))
    names = sorted(groups)
    gstart, granges = [0], []
    for n in names:
        granges += groups[n]; gstart.append(len(granges))

    tnames, tstart, tidx, tdel = [], [0], [], []
    root = f"{D}/targets/"
    for p in sorted(glob.glob(root + "**/*.target.gz", recursive=True)):
        rel = os.path.relpath(p, root)[: -len(".target.gz")].replace(os.sep, "/")
        idx, d = [], []
        for line in gzip.open(p, "rt"):
            s = line.split()
            if len(s) == 4 and not line.startswith("#"):
                idx.append(int(s[0])); d.append([float(s[1]), float(s[2]), float(s[3])])
        tnames.append(rel); tidx += idx; tdel += d; tstart.append(len(tidx))

    if a.faceunits:
        for p in sorted(glob.glob(f"{a.faceunits}/targets/faceunits/*.target")):
            idx, d = [], []
            for line in open(p):
                t = line.split()
                if len(t) == 4 and not line.startswith("#"):
                    idx.append(int(t[0])); d.append([float(t[1]), float(t[2]), float(t[3])])
            tnames.append("faceunits/" + os.path.basename(p)[: -len(".target")]); tidx += idx; tdel += d; tstart.append(len(tidx))

    rig = json.load(open(f"{D}/rigs/standard/rig.{a.rig}.json"))
    compact = {n: {"parent": b["parent"], "head": b["head"], "tail": b["tail"]} for n, b in rig.items()}
    weights = json.load(open(f"{D}/rigs/standard/weights.{a.rig}.json"))["weights"]
    meta = {"source": "makehumancommunity/mpfb2 data", "license": "CC0-1.0", "rig": a.rig, "units": "decimetres",
            "bodyVertices": 13380}
    blobs = {
        "base.positions": np.array(pos, np.float32), "base.texcoords": np.array(uv, np.float32),
        "body.face_size": np.array(fs, np.int32), "body.face_vertex": np.array(fv, np.int32), "body.face_uv": np.array(fu, np.int32),
        "groups.names": text_blob("\n".join(names)), "groups.start": np.array(gstart, np.int32),
        "groups.ranges": np.array(granges, np.int32).reshape(-1, 2),
        "targets.names": text_blob("\n".join(tnames)), "targets.start": np.array(tstart, np.int32),
        "targets.index": np.array(tidx, np.int32), "targets.delta": np.array(tdel, np.float16).reshape(-1, 3),
        "macro": text_blob(open(f"{D}/targets/macrodetails/macro.json").read()),
        "rig": text_blob(json.dumps(compact, separators=(",", ":"))),
        "weights": text_blob(json.dumps(weights, separators=(",", ":"))),
        "meta": text_blob(json.dumps(meta)),
    }
    write_bundle(a.out, blobs)
    if a.system_assets and a.assets_out:
        pack_assets(a.system_assets, a.assets_out)


def bleed_colour(im, rounds=12):
    """Cutout textures (hair, lashes, brows) carry white RGB under alpha 0: bilinear filtering then pulls a white halo into every
    edge. Spread the colour of the opaque texels into the transparent ones so the fringe keeps the right colour."""
    a = np.array(im.convert("RGBA"), dtype=np.float32)
    rgb, alpha = a[..., :3], a[..., 3]
    known = alpha > 8
    for _ in range(rounds):
        acc = np.zeros_like(rgb); cnt = np.zeros(alpha.shape, np.float32)
        for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (1, -1), (-1, 1), (-1, -1)):
            k = np.roll(known, (dy, dx), (0, 1)); c = np.roll(rgb, (dy, dx), (0, 1))
            acc += c * k[..., None]; cnt += k
        fill = (~known) & (cnt > 0)
        if not fill.any(): break
        rgb[fill] = acc[fill] / cnt[fill][:, None]
        known = known | fill
    from PIL import Image
    return Image.fromarray(np.dstack([rgb, alpha]).clip(0, 255).astype(np.uint8), "RGBA")


def png_bytes(path, maxpx=1024, bleed=False):
    from PIL import Image
    import io
    im = Image.open(path)
    im.load()
    if bleed and "A" in im.mode: im = bleed_colour(im)
    if max(im.size) > maxpx:
        k = maxpx / max(im.size)
        im = im.resize((max(1, int(im.width * k)), max(1, int(im.height * k))), Image.LANCZOS)
    if im.mode not in ("RGB", "RGBA", "L"): im = im.convert("RGBA")
    out = io.BytesIO(); im.save(out, "PNG", optimize=True)
    return np.frombuffer(out.getvalue(), dtype="u1")


def diffuse_of(folder):
    pngs = sorted(f for f in os.listdir(folder) if f.lower().endswith(".png"))
    good = [f for f in pngs if "diffuse" in f.lower()] or [f for f in pngs if not any(k in f.lower() for k in ("normal", "_ao", "spec", "bump", "thumb"))]
    return good[0] if good else None


def pack_assets(root, out):
    blobs, index = {}, {}
    def add(kind, name, fname, arr):
        blobs[f"f/{kind}/{name}/{fname}"] = arr
        index.setdefault(kind, {}).setdefault(name, []).append(fname)
    def raw(path): return np.frombuffer(open(path, "rb").read(), dtype="u1")
    for kind in ("hair", "clothes", "eyebrows", "eyelashes", "teeth", "tongue"):
        for name in sorted(os.listdir(f"{root}/{kind}")):
            d = f"{root}/{kind}/{name}"
            if not os.path.isdir(d): continue
            for f in sorted(os.listdir(d)):
                if f.endswith((".mhclo", ".obj")): add(kind, name, f, raw(f"{d}/{f}"))
            tex = diffuse_of(d)
            if tex: add(kind, name, tex, png_bytes(f"{d}/{tex}", bleed=kind in ("hair", "eyebrows", "eyelashes")))
            # the pickers' thumbnail (MakeHuman ships a 256 px PNG as <name>.thumb): 128 px, stored as "thumb.thumb" so that
            # a lookup of the texture by the ".png" suffix never picks it
            thumb = next((f for f in sorted(os.listdir(d)) if f.endswith(".thumb")), None)
            if thumb and kind in ("hair", "clothes", "eyebrows"): add(kind, name, "thumb.thumb", png_bytes(f"{d}/{thumb}", 128))
    d = f"{root}/eyes/high-poly"
    for f in ("high-poly.mhclo", "high-poly.obj"): add("eyes", "high-poly", f, raw(f"{d}/{f}"))
    for f in sorted(os.listdir(f"{root}/eyes/materials")):
        if f.endswith("_eye.png"): add("eyes", "high-poly", "materials/" + f, png_bytes(f"{root}/eyes/materials/{f}", 512))
    for name in sorted(os.listdir(f"{root}/skins")):
        if not any(k in name for k in ("young_", "middleage_", "old_")) or "special" in name or name.endswith("2"): continue
        d = f"{root}/skins/{name}"
        tex = diffuse_of(d)
        if tex: add("skins", name, "diffuse.png", png_bytes(f"{d}/{tex}"))
    blobs["index"] = text_blob(json.dumps(index, separators=(",", ":")))
    write_bundle(out, blobs)


if __name__ == "__main__":
    main()
