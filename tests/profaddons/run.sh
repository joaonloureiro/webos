#!/bin/bash
# tests/profaddons/run.sh : per-profile AIOStreams addon binding, segregation, and cache isolation
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-misleading-indentation -Wno-format-truncation -Wno-unused-parameter -Wno-deprecated-declarations -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/tests/profiles/stub" -I"$ROOT/src" -I"$ROOT/third_party/cjson" -I"$ROOT/third_party/crypto" \
  "$ROOT/tests/profaddons/test_profaddons.c" \
  "$ROOT/src/core/profaddon.c" "$ROOT/src/core/stremio.c" "$ROOT/src/core/notify.c" "$ROOT/src/core/addons.c" \
  "$ROOT/src/core/store.c" "$ROOT/src/core/profiles.c" "$ROOT/src/core/profsync.c" \
  "$ROOT/third_party/cjson/cJSON.c" "$ROOT/third_party/crypto/sha256.c" \
  -lz -lm -lpthread -o "$ROOT/build/profaddons_test"
"$ROOT/build/profaddons_test"
