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
  # shellcheck disable=SC2086 # several options
  "$CXX" -std=c++20 -g -O1 -Wall -Wextra -Werror ${CXXFLAGS:-} -pthread \
    -fsanitize="${SANITIZERS:-address,undefined}" -fno-sanitize-recover=all \
    -I"$CPP_DIR" "$ROOT_DIR/tests/unit/${name}_test.cpp" "${@/#/$CPP_DIR/}" -o "$WORK_DIR/${name}_test"
}

# The second run prefers the applets of BusyBox to the tools of the host, as root
# managers do.
for standalone in 0 1; do
  mkdir "$WORK_DIR/shell$standalone"
  [ "$standalone" = 0 ] || export ASH_STANDALONE=1
  "${BUSYBOX:-busybox}" sh "$ROOT_DIR/tests/unit/common_test.sh" "$ROOT_DIR" "$WORK_DIR/shell$standalone"
done
unset ASH_STANDALONE
if command -v shellcheck >/dev/null; then
  shellcheck -s dash -S warning -e SC1091,SC2034 "$ROOT_DIR"/modules/*.sh "$ROOT_DIR"/tests/unit/*.sh
fi

build parcel_codec parcel_codec.cpp &
pids=($!)
build config config.cpp &
pids+=($!)
build start_guard start_guard.cpp &
pids+=($!)
build shell_filter shell_filter.cpp rom_packages.cpp &
pids+=($!)
build cert_scrub cert_scrub.cpp &
pids+=($!)
# It reads the whole code segment, red zones between constants included.
SANITIZERS=undefined build code_mapping code_mapping.cpp &
pids+=($!)
build rom_packages rom_packages.cpp environment.cpp &
pids+=($!)
build zygisk_record zygisk_record.cpp &
pids+=($!)
# Compiled like the library, if this compiler has the option.
option=$(grep -o -- '-fno-c++-static-destructors' "$CPP_DIR/CMakeLists.txt")
exits=
if "$CXX" "$option" -Werror -x c++ -fsyntax-only /dev/null 2>/dev/null; then
  exits=1
  CXXFLAGS="$option" SANITIZERS=undefined build exit rom_packages.cpp &
  pids+=($!)
fi
build fd_alias fd_alias.cpp
for pid in "${pids[@]}"; do wait "$pid"; done
"$WORK_DIR/parcel_codec_test"
"$WORK_DIR/config_test"
"$WORK_DIR/cert_scrub_test"
mkdir "$WORK_DIR/exit" "$WORK_DIR/zygisk_record" "$WORK_DIR/fd_alias" "$WORK_DIR/rom_packages" "$WORK_DIR/start_guard" "$WORK_DIR/code_mapping"
"$WORK_DIR/code_mapping_test" "$WORK_DIR/code_mapping"
"$WORK_DIR/start_guard_test" "$WORK_DIR/start_guard"
"$WORK_DIR/shell_filter_test" "$WORK_DIR/rom_packages"
"$WORK_DIR/fd_alias_test" "$WORK_DIR/fd_alias"
"$WORK_DIR/zygisk_record_test" "$WORK_DIR/zygisk_record"
"$WORK_DIR/rom_packages_test" "$WORK_DIR/rom_packages"
if [ -n "$exits" ]; then
  for _ in 1 2 3 4 5; do "$WORK_DIR/exit_test" "$WORK_DIR/exit"; done
fi
echo "All host tests passed."
