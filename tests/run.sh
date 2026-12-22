#!/usr/bin/env bash
# Host tests: no device, SDK or NDK needed.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK_DIR="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR"' EXIT
CPP_DIR="$ROOT_DIR/modules/zygisk/main/cpp"
CXX="${CXX:-c++}"

# build TEST SOURCE...
build() {
  local name="$1"
  shift
  "$CXX" -std=c++20 -g -O1 -Wall -Wextra -Werror \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I"$CPP_DIR" "$ROOT_DIR/tests/unit/${name}_test.cpp" "${@/#/$CPP_DIR/}" -o "$WORK_DIR/${name}_test"
}

build parcel_codec parcel_codec.cpp &
pids=($!)
build config config.cpp
for pid in "${pids[@]}"; do wait "$pid"; done
"$WORK_DIR/parcel_codec_test"
"$WORK_DIR/config_test"
echo "All host tests passed."
