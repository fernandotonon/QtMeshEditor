#!/usr/bin/env bash
# Upload the TRELLIS.2 shape encoder GGUF (localized mesh edits) to the
# QtMeshEditor HF repos. ONE-TIME, run by a maintainer with write access.
#   aggregate: QtMeshEditor-models/trellis2/shape_enc.gguf (the app downloads it)
#   dedicated: QtMeshEditor-trellis2-shape-encoder-gguf (model card + mirror)
# Usage: GGUF=path/to/shape_enc.gguf ./scripts/upload-trellis2-shape-encoder.sh
set -euo pipefail
AGG="${AGG:-fernandotonon/QtMeshEditor-models}"
DED="${DED:-fernandotonon/QtMeshEditor-trellis2-shape-encoder-gguf}"
GGUF="${GGUF:?set GGUF to shape_enc.gguf}"
HFCLI="${HFCLI:-huggingface-cli}"
HERE="$(cd "$(dirname "$0")" && pwd)"
retry() { local n=0; until "$@"; do n=$((n+1)); [ $n -ge 8 ] && return 1; echo "retry $n..."; sleep 10; done; }
"$HFCLI" repo create "$DED" --type model -y >/dev/null 2>&1 || true
STAGE=$(mktemp -d); trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/agg" "$STAGE/ded"
for d in agg ded; do
  ln -s "$(cd "$(dirname "$GGUF")" && pwd)/$(basename "$GGUF")" "$STAGE/$d/shape_enc.gguf"
  cp "$HERE/LICENSE-TRELLIS.txt" "$STAGE/$d/"
done
cp "$HERE/trellis2_shape_encoder_model_card.md" "$STAGE/ded/README.md"
retry "$HFCLI" upload "$AGG" "$STAGE/agg" trellis2 --commit-message "Add TRELLIS.2 shape encoder GGUF (localized edits, MIT)"
retry "$HFCLI" upload "$DED" "$STAGE/ded" . --commit-message "Add TRELLIS.2 shape encoder GGUF (localized edits, MIT)"
