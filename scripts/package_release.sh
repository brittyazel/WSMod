#!/bin/bash
# package_release.sh - build the release zip and its SHA-256 checksum file
#
# Usage: scripts/package_release.sh BUILD_DIR OUT_DIR
# Takes BUILD_DIR/version.dll (from `meson compile`) and writes into OUT_DIR:
#   WSMod-<version>-win64.zip   version.dll, LICENSE, THIRD_PARTY_NOTICES.txt, README.md
#   SHA256SUMS                  checksums of the zip and of the bare version.dll
# <version> is read from meson.build, so the zip name can never disagree with the code.
#
# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

set -euo pipefail
[ $# -eq 2 ] || { echo "usage: $0 BUILD_DIR OUT_DIR" >&2; exit 2; }
cd "$(dirname "$0")/.."
BUILD=$(realpath "$1"); mkdir -p "$2"; OUT=$(realpath "$2")

VERSION=$(sed -n "s/^ *version *: *'\([^']*\)'.*/\1/p" meson.build | head -1)
[ -n "$VERSION" ] || { echo "cannot read the version from meson.build" >&2; exit 1; }
[ -f "$BUILD/version.dll" ] || { echo "$BUILD/version.dll not found: build first" >&2; exit 1; }

STAGE=$(mktemp -d); trap 'rm -rf "$STAGE"' EXIT
NAME="WSMod-$VERSION-win64"
mkdir "$STAGE/$NAME"
cp "$BUILD/version.dll" LICENSE THIRD_PARTY_NOTICES.txt README.md "$STAGE/$NAME/"
# Python's zipfile (no extra tool needed) with sorted entries, a fixed timestamp, and fixed permissions,
# so the same inputs always give the same zip
python3 - "$STAGE" "$NAME" "$OUT/$NAME.zip" <<'PY'
import os, sys, zipfile
stage, name, out = sys.argv[1:]
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for fn in sorted(os.listdir(os.path.join(stage, name))):
        info = zipfile.ZipInfo(f"{name}/{fn}", date_time=(2026, 1, 1, 0, 0, 0))
        info.external_attr = 0o644 << 16
        info.compress_type = zipfile.ZIP_DEFLATED
        with open(os.path.join(stage, name, fn), "rb") as f:
            z.writestr(info, f.read())
PY

cp "$BUILD/version.dll" "$OUT/version.dll"
(cd "$OUT" && sha256sum "$NAME.zip" version.dll > SHA256SUMS && rm version.dll)
echo "wrote $OUT/$NAME.zip and $OUT/SHA256SUMS"; cat "$OUT/SHA256SUMS"
