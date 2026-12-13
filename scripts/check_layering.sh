#!/bin/bash
# check_layering.sh - enforce the layering between src/utils, src/platform and src/features
#
# Usage: scripts/check_layering.sh        (run by `meson test --suite host`)
# Rules (see docs/ARCHITECTURE.md):
#   1. src/features/ never includes a Windows header: every call into Windows goes through src/platform/.
#   2. src/platform/ never includes anything from src/features/.
#   3. src/utils/ depends on nothing else in the project: no Windows headers, no src/platform/, no src/features/.
# Exits non-zero and lists each offending line if a rule is broken.
#
# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

set -uo pipefail
cd "$(dirname "$0")/.."

status=0

# 1. features must not include Windows headers (windows.h, winsock2.h, winnt.h, ...)
if hits=$(grep -nE '^[[:space:]]*#[[:space:]]*include[[:space:]]*[<"](windows|win[a-z0-9_]*)\.h[>"]' src/features/*.[ch]); then
    echo "layering: src/features/ must not include Windows headers (use src/platform/ instead):" >&2
    echo "$hits" >&2
    status=1
fi

# 2. platform must not depend on features
if hits=$(grep -nE '^[[:space:]]*#[[:space:]]*include[[:space:]]*"(\.\./)*features/' src/platform/*.[ch]); then
    echo "layering: src/platform/ must not include anything from src/features/:" >&2
    echo "$hits" >&2
    status=1
fi

# 3. utils stands alone
if hits=$(grep -nE '^[[:space:]]*#[[:space:]]*include[[:space:]]*([<"](windows|win[a-z0-9_]*)\.h[>"]|"(\.\./)*(platform|features)/)' src/utils/*.[ch]); then
    echo "layering: src/utils/ must not include Windows headers, src/platform/ or src/features/:" >&2
    echo "$hits" >&2
    status=1
fi

[ $status -eq 0 ] && echo "layering ok"
exit $status
