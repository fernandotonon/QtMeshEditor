#!/usr/bin/env bash
# Upload the TripoSG VAE ENCODER (mesh variants, epic #845 Slice A) to the QtMeshEditor
# HF repos. ONE-TIME, run by a maintainer with write access.
#
# The app downloads it on first use of `qtmesh variants` from
#   https://huggingface.co/fernandotonon/QtMeshEditor-models/resolve/main/triposg/triposg_vae_encoder.onnx
# and it is mirrored, with its own model card (scripts/triposg_vae_encoder_model_card.md) and the
# MIT licence, to the dedicated repo QtMeshEditor-triposg-vae-encoder-onnx.
#
# Usage:
#   ONNX=path/to/triposg_vae_encoder.onnx ./scripts/upload-triposg-vae-encoder.sh
#   DRY_RUN=1 ... checks the digest, licence and card without uploading.
set -euo pipefail
AGG="${AGG:-fernandotonon/QtMeshEditor-models}"
DED="${DED:-fernandotonon/QtMeshEditor-triposg-vae-encoder-onnx}"
ONNX="${ONNX:?set ONNX to the exported triposg_vae_encoder.onnx}"
HFCLI="${HFCLI:-$(command -v hf || command -v huggingface-cli || echo hf)}"
HERE="$(cd "$(dirname "$0")" && pwd)"
CARD="$HERE/triposg_vae_encoder_model_card.md"
LICENSE="$HERE/LICENSE-TripoSG.txt"
WANT="d17dd742d19da63d1260576b485779bd994c31fdf677545e462f84d6d1917926"

have=$(shasum -a 256 "$ONNX" | cut -d' ' -f1)
[ "$have" = "$WANT" ] || { echo "ABORT: sha256 $have != $WANT (re-export? update the card + this script)"; exit 1; }
[ -f "$CARD" ] && [ -f "$LICENSE" ] || { echo "ABORT: missing card or licence"; exit 1; }
[ "${DRY_RUN:-0}" = "1" ] && { echo "dry run ok ($have)"; exit 0; }

retry() { local n=0; until "$@"; do n=$((n+1)); [ $n -ge 8 ] && return 1; echo "retry $n..."; sleep 10; done; }
"$HFCLI" repo create "$DED" --type model 2>/dev/null || true

STAGE=$(mktemp -d); trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/agg" "$STAGE/ded"
for d in agg ded; do
    ln -s "$(cd "$(dirname "$ONNX")" && pwd)/$(basename "$ONNX")" "$STAGE/$d/triposg_vae_encoder.onnx"
    cp "$LICENSE" "$STAGE/$d/LICENSE-TripoSG.txt"
done
cp "$CARD" "$STAGE/ded/README.md"

retry "$HFCLI" upload "$AGG" "$STAGE/agg" triposg --commit-message "Add TripoSG VAE encoder (mesh variants, MIT)"
retry "$HFCLI" upload "$DED" "$STAGE/ded" . --commit-message "Add TripoSG VAE encoder (mesh variants, MIT)"
echo "uploaded ($have)"
