#!/usr/bin/env python3
"""Pack the MPFB / MakeHuman CC0 body data into ONE bundle (offline developer tool, NOT shipped).

  mpfb_body.qmcb   base mesh hm08 (all 19158 vertices: the helper joint cubes move with the targets and place the skeleton),
                   body topology + UVs, the 1258 .target files (fp16 deltas), macro.json, the `game_engine` rig and its weights.

INPUT   --mpfb-data  <mpfb2 checkout>/src/mpfb/data   (github.com/makehumancommunity/mpfb2)
LICENCE The data packed here is CC0 (mpfb2 LICENSE.md / LICENSE.ASSETS.md). The mpfb2 *code* is GPLv3 and is not used.

CONTAINER "QMCB1" (see build-character-assets.py). Blobs:
  base.positions f32 [V,3] (decimetres, MakeHuman space, +Y up, +Z front)   base.texcoords f32 [T,2]
  body.face_size i32 [F]   body.face_vertex i32 [sum]   body.face_uv i32 [sum]
  groups.names u8 (newline joined)  groups.start i32 [G+1]  groups.ranges i32 [R,2] (inclusive vertex ranges)
  targets.names u8 (newline joined, "macrodetails/universal-female-young-...")  targets.start i32 [N+1]
  targets.index i32 [M]  targets.delta f16 [M,3]
  macro u8 (macro.json)  rig u8 (compact JSON: bones with parent/head/tail)  weights u8 (JSON {bone: [[v,w]..]})  meta u8 (JSON)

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
        rel = os.path.relpath(p, root)[: -len(".target.gz")]
        idx, d = [], []
        for line in gzip.open(p, "rt"):
            s = line.split()
            if len(s) == 4 and not line.startswith("#"):
                idx.append(int(s[0])); d.append([float(s[1]), float(s[2]), float(s[3])])
        tnames.append(rel); tidx += idx; tdel += d; tstart.append(len(tidx))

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


if __name__ == "__main__":
    main()
