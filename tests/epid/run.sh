#!/bin/bash
# tests/epid/run.sh : episode identity preservation and TMDB season compatibility
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$ROOT/build/epid"
mkdir -p "$OUT/store/cache/loc"
cat > "$OUT/sbkeys.h" <<'EOF'
#define SBK_TMDB_API_KEY_LEN 0
static const unsigned char SBK_TMDB_API_KEY[] = { 0 };
static const unsigned char SBK_TMDB_API_KEY_PAD[32] = { 0 };
EOF
awk '/^\/\* ---- metadata cache/{on=1} /^\/\* ---- library/{on=0} on' "$ROOT/src/core/stremio.c" > "$OUT/meta-section.inc"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-format-truncation -Wno-misleading-indentation -Wno-unused-parameter -Wno-unused-function -Wno-deprecated-declarations -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$OUT" -I"$ROOT/src" -I"$ROOT/third_party/cjson" -I"$ROOT/tests/subpick/stub" \
  "$ROOT/tests/epid/test_epid.c" "$ROOT/src/core/tmdb.c" "$ROOT/src/core/addons.c" "$ROOT/third_party/cjson/cJSON.c" \
  -lpthread -o "$OUT/test_epid"
"$OUT/test_epid" "$OUT/store"
