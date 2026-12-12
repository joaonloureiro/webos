#!/bin/bash
# tests/subpick/run.sh : file-aware automatic subtitle selection, 28-track/BCP-47 Matroska, and subs transport
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$ROOT/build/subpick"
mkdir -p "$OUT"
CC_FLAGS="-std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-misleading-indentation -Wno-unused-parameter -Wno-deprecated-declarations -O1 -g ${SB_ASAN:+-fsanitize=address,undefined}"
cc $CC_FLAGS -I"$ROOT/src" -I"$ROOT/third_party/cjson" -I"$ROOT/tests/subpick/stub" \
  "$ROOT/tests/subpick/test_subpick.c" "$ROOT/src/core/subpick.c" "$ROOT/src/core/subs.c" "$ROOT/src/core/forcedsubs.c" \
  "$ROOT/src/core/textenc.c" "$ROOT/src/core/addons.c" "$ROOT/third_party/cjson/cJSON.c" \
  -lz -lm -lpthread -o "$OUT/test_subpick"
"$OUT/test_subpick"
cc $CC_FLAGS -Wno-format-truncation -I"$ROOT/src" -I"$ROOT/third_party/cjson" -I"$ROOT/tests/subpick/stub" \
  "$ROOT/tests/subpick/test_subs_mkv.c" "$ROOT/src/core/subs.c" "$ROOT/src/core/mkvsubs.c" "$ROOT/src/core/forcedsubs.c" \
  "$ROOT/src/core/textenc.c" "$ROOT/src/core/addons.c" "$ROOT/third_party/cjson/cJSON.c" \
  -lz -lm -lpthread -o "$OUT/test_subs_mkv"
"$OUT/test_subs_mkv"
