#!/usr/bin/env bash
# Copy the vintage patch and its simulator tests into a gipfel_mpe checkout,
# so scripts/build-image.sh there can check, build and verify it. This script
# only copies files: it never builds and never flashes.
#
#   summit-vintage/scripts/copy-into-gipfel.sh <gipfel_mpe checkout>
#
# summit-vintage was tested against gipfel_mpe at TESTED below; the script
# refuses any other commit, because the MPE patch it combines with could
# have changed.
set -euo pipefail

TESTED=25e2f56cd3a4d0ac25784f142584fc46754a855c

die() { echo "copy-into-gipfel: $*" >&2; exit 1; }

[[ $# == 1 ]] || die "usage: copy-into-gipfel.sh <gipfel_mpe checkout>"
here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
dest="$(cd "$1" && pwd)"
[[ -f "$dest/patches/mpe/patch.py" && -f "$dest/scripts/build-image.sh" ]] \
    || die "$dest is not a gipfel_mpe checkout"
head="$(git -C "$dest" rev-parse HEAD)"
[[ "$head" == "$TESTED" ]] \
    || die "gipfel_mpe is at ${head:0:12}, summit-vintage was tested at ${TESTED:0:12}. Run: git -C \"$dest\" checkout ${TESTED:0:12}"

mkdir -p "$dest/patches/vintage"
for f in patch.py with_mpe.py vintage.h vintage_model.c vintage_hooks.c \
         vintage_inner_stock.c vintage_inner_mpe.c; do
    cp "$here/patches/vintage/$f" "$dest/patches/vintage/$f"
done
cp "$here/tests/sim/test_vintage.py" "$here/tests/sim/vintage_as_mpe.py" "$dest/tests/"

echo "copied summit-vintage into $dest"
echo "  patches/vintage/ (7 files), tests/test_vintage.py, tests/vintage_as_mpe.py"
