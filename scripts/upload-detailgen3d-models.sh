#!/usr/bin/env bash
# Upload the DetailGen3D ONNX graphs (epic #845 Slice G #852) to the QtMeshEditor HF repos.
# ONE-TIME, run by a maintainer with write access. The app downloads them on first use of
# `qtmesh enhance` from
#   https://huggingface.co/fernandotonon/QtMeshEditor-models/resolve/main/detailgen3d/<file>
# and they are mirrored, with their own model card (scripts/detailgen3d_model_card.md) and the MIT
# licence, to QtMeshEditor-detailgen3d-onnx.
#
# Usage: OUT_DIR=path/to/dist ./scripts/upload-detailgen3d-models.sh      (DRY_RUN=1 to only check)
set -euo pipefail
AGG="${AGG:-fernandotonon/QtMeshEditor-models}"
DED="${DED:-fernandotonon/QtMeshEditor-detailgen3d-onnx}"
OUT_DIR="${OUT_DIR:?set OUT_DIR to the folder holding the exported graphs}"
HFCLI="${HFCLI:-$(command -v hf || command -v huggingface-cli || echo hf)}"
HERE="$(cd "$(dirname "$0")" && pwd)"
FILES="detailgen3d_image_encoder.onnx detailgen3d_dit_step.onnx detailgen3d_vae_encoder.onnx detailgen3d_vae_latents.onnx detailgen3d_vae_decoder.onnx"
for f in $FILES; do [ -f "$OUT_DIR/$f" ] || { echo "ABORT: missing $OUT_DIR/$f"; exit 1; }; done
[ -f "$HERE/detailgen3d_model_card.md" ] && [ -f "$HERE/LICENSE-DetailGen3D.txt" ] || { echo "ABORT: card or licence missing"; exit 1; }
STAGE=$(mktemp -d); trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/agg" "$STAGE/ded"
for d in agg ded; do
    for f in $FILES; do ln -s "$(cd "$OUT_DIR" && pwd)/$f" "$STAGE/$d/$f"; done
    cp "$HERE/LICENSE-DetailGen3D.txt" "$STAGE/$d/"
    (cd "$STAGE/$d" && shasum -a 256 $FILES > SHA256SUMS)
done
cp "$HERE/detailgen3d_model_card.md" "$STAGE/ded/README.md"
cat "$STAGE/ded/SHA256SUMS"
[ "${DRY_RUN:-0}" = "1" ] && { echo "dry run ok"; exit 0; }
retry() { local n=0; until "$@"; do n=$((n+1)); [ $n -ge 8 ] && return 1; echo "retry $n..."; sleep 10; done; }
"$HFCLI" repo create "$DED" --type model 2>/dev/null || true
retry "$HFCLI" upload "$AGG" "$STAGE/agg" detailgen3d --commit-message "Add DetailGen3D ONNX graphs (mesh enhance, MIT)"
retry "$HFCLI" upload "$DED" "$STAGE/ded" . --commit-message "Add DetailGen3D ONNX graphs (MIT)"
echo done
