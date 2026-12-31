#!/bin/bash
# check_layering.sh - enforce the layering between src/utils, src/platform, src/core, and the features (src/features,
# src/fixes for the ones that mend the game's own mistakes, src/performance for the ones that make it run faster, and
# src/graphics for the ones that change how it renders)
#
# Usage: scripts/check_layering.sh        (run by `meson test --suite host`)
# Rules (see docs/ARCHITECTURE.md):
#   0. Project headers are included by a path relative to the including file. A path from the repository root
#      ("src/...") also compiles, since meson puts the root on the include path, but rules 1-5 would not see it.
#   1. src/utils/ depends on nothing else in the project: no Windows headers, no platform, core, or features.
#   2. src/platform/ is the base for everything above it: it never includes core or features.
#   3. src/core/ is the machinery: it never includes a Windows header (every call into Windows goes through
#      src/platform/) and never includes a feature (startup.c is what uses them).
#   4. src/features/<name>/, src/fixes/<name>/, src/performance/<name>/, and src/graphics/<name>/ are separate from
#      each other: a feature includes only its own files, core, platform, utils, and other people's code in libs/, never
#      another feature. Each folder's registry.c lists only its own folder's features (startup.c is what puts the
#      lists together). A large one may have parts, in folders of its own (<name>/<part>/), which may include each
#      other and what is beside them. weather's zone_forecast, which decides the weather, never includes
#      weather_effects, which shows it.
# "Features" in rules 1, 2, 3, and 5 means all four folders.
#   5. src/proxy/ knows neither core nor features: it goes through src/startup.h, the one file that uses both.
# A shader's includes go by the same rules.
# Exits non-zero and lists each offending line if a rule is broken.
#
# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

set -uo pipefail
cd "$(dirname "$0")/.."

status=0
INCLUDE='^[[:space:]]*#[[:space:]]*include[[:space:]]*'
WINDOWS_HEADER='[<"](windows|win[a-z0-9_]*)\.h[>"]'

# report <message> <grep hits>: print the rule and the offending lines, and fail
report() {
    echo "layering: $1" >&2
    echo "$2" >&2
    status=1
}

# 0. no include by a path from the repository root
if hits=$(grep -rnE "${INCLUDE}\"(\./)*src/" src --include='*.[ch]' --include='*.hlsl'); then
    report "include project headers relative to the file, not as \"src/...\":" "$hits"
fi

# 1. utils stands alone
if hits=$(grep -nE "${INCLUDE}(${WINDOWS_HEADER}|\"(\.\./)*(platform|core|features|fixes|performance|graphics)/)" src/utils/*.[ch]); then
    report "src/utils/ must not include Windows headers, src/platform/, src/core/, or a feature:" "$hits"
fi

# 2. platform must not depend on core or features
if hits=$(grep -nE "${INCLUDE}\"(\.\./)*(core|features|fixes|performance|graphics)/" src/platform/*.[ch] src/platform/*/*.[ch] src/platform/*/*.hlsl); then
    report "src/platform/ must not include anything from src/core/ or a feature:" "$hits"
fi

# 3. core: no Windows headers, no features
if hits=$(grep -nE "${INCLUDE}${WINDOWS_HEADER}" src/core/*.[ch]); then
    report "src/core/ must not include Windows headers (use src/platform/ instead):" "$hits"
fi
if hits=$(grep -nE "${INCLUDE}\"(\.\./)*(features|fixes|performance|graphics)/" src/core/*.[ch]); then
    report "src/core/ must not include a feature (startup.c is what uses them):" "$hits"
fi

# 4. a feature may reach only core, platform, utils, and libs/ (and its own files): anything else going up a folder is
#    another feature
if hits=$(grep -nE "${INCLUDE}\"\.\./" src/features/*/*.[ch] src/fixes/*/*.[ch] src/performance/*/*.[ch] src/graphics/*/*.[ch] src/performance/*/*.hlsl src/graphics/*/*.hlsl | grep -vE "\"\.\./\.\./((core|platform|utils)|\.\./libs)/"); then
    report "a feature in src/features/<name>/, src/fixes/<name>/, src/performance/<name>/, or src/graphics/<name>/ must not include another feature (only its own files, core, platform, utils, libs/):" "$hits"
fi
# (one folder further down, one folder up is still the same feature)
if hits=$(grep -nE "${INCLUDE}\"\.\./" src/graphics/*/*/*.[ch] src/graphics/*/*/*.hlsl | grep -vE "\"\.\./(\.\./\.\./((core|platform|utils)|\.\./libs)/|[a-z])"); then
    report "a part of a feature in src/graphics/<name>/<part>/ must not include another feature (only its own feature's files, core, platform, utils, libs/):" "$hits"
fi
if hits=$(grep -nE "${INCLUDE}\"[^\"]*weather_effects/" src/graphics/weather/zone_forecast/*.[ch]); then
    report "weather's zone_forecast decides the weather and must not include weather_effects, which shows it:" "$hits"
fi
if hits=$(grep -nE "${INCLUDE}\"\.\./" src/features/registry.[ch] src/fixes/registry.[ch] src/performance/registry.[ch] src/graphics/registry.[ch] | grep -vE "\"\.\./core/"); then
    report "a registry lists only its own folder's features (startup.c puts the lists together):" "$hits"
fi

# 5. the proxy goes through startup.h only
if hits=$(grep -nE "${INCLUDE}\"(\.\./)*(core|features|fixes|performance|graphics)/" src/proxy/*.[ch]); then
    report "src/proxy/ must not include anything from src/core/ or a feature (go through src/startup.h):" "$hits"
fi

[ $status -eq 0 ] && echo "layering ok"
exit $status
