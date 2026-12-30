#!/bin/bash
# Exercise Continue Watching's real routing and remembered-stream code with an in-memory store.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$ROOT/build/cwstreams"
mkdir -p "$OUT"
awk '/^\/\* a remembered stream/{on=1} /^\/\* ---- search suggestions/{on=0} on' "$ROOT/src/core/stremio.c" > "$OUT/resume.inc"
awk '/^void app_play\(const Stream .*;$/ {on=1} /^\/\* Play from Home/{on=0} on' "$ROOT/src/core/app.c" > "$OUT/open.inc"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-misleading-indentation -I"$ROOT/src" -I"$ROOT/third_party/cjson" -I"$OUT" \
  "$ROOT/tests/cwstreams/test.c" "$ROOT/third_party/cjson/cJSON.c" -o "$OUT/test"
"$OUT/test"
awk '/^static unsigned long long skipped\[/ {on=1} /^void best_tick\(void\)/ {on=0} on' "$ROOT/src/core/best.c" > "$OUT/flow.inc"
cc -std=c11 -D_GNU_SOURCE -DSB_BEST_PURE -Wall -Wextra -Wno-misleading-indentation -I"$ROOT/src" -I"$ROOT/third_party/cjson" -I"$OUT" \
  "$ROOT/tests/cwstreams/chooser.c" "$ROOT/src/core/best.c" -lm -o "$OUT/chooser"
"$OUT/chooser"
