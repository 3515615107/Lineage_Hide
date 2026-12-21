#!/usr/bin/env bash
set -euo pipefail
export TZ=UTC

ZIP_EPOCH="198001010000.00"
SCRIPT_PATH="$(readlink -f "${BASH_SOURCE[0]}")"
ROOT_DIR="$(cd "$(dirname "$SCRIPT_PATH")/.." && pwd)"
OUT_DIR="$ROOT_DIR/out"
ZIP_PATH="$OUT_DIR/Lineage_Hide.zip"
STAGE="$OUT_DIR/lineage_hide"
ABIS=(arm64-v8a armeabi-v7a)

find_native_library() {
  local abi="$1"
  local candidates=(
    "$ROOT_DIR/modules/build/intermediates/stripped_native_libs/release/out/lib/$abi/liblineage_hide.so"
    "$ROOT_DIR/modules/build/intermediates/stripped_native_libs/release/out/lib/$abi/lineage_hide.so"
    "$ROOT_DIR/modules/build/intermediates/stripped_native_libs/release/stripReleaseDebugSymbols/out/lib/$abi/liblineage_hide.so"
    "$ROOT_DIR/modules/build/intermediates/stripped_native_libs/release/stripReleaseDebugSymbols/out/lib/$abi/lineage_hide.so"
    "$ROOT_DIR/modules/build/intermediates/merged_native_libs/release/mergeReleaseNativeLibs/out/lib/$abi/liblineage_hide.so"
    "$ROOT_DIR/modules/build/intermediates/cxx/Release"/*/obj/"$abi"/liblineage_hide.so
    "$ROOT_DIR/modules/build/intermediates/cxx/Release"/*/obj/"$abi"/lineage_hide.so
    "$ROOT_DIR/modules/.cxx/Release"/*/"$abi"/liblineage_hide.so
    "$ROOT_DIR/modules/.cxx/Release"/*/"$abi"/lineage_hide.so
  )

  local candidate
  for candidate in "${candidates[@]}"; do
    if [ -f "$candidate" ]; then
      printf '%s\n' "$candidate"
      return 0
    fi
  done

  local dir
  for dir in "$ROOT_DIR/modules/build" "$ROOT_DIR/modules/.cxx"; do
    [ -d "$dir" ] || continue
    candidate="$(find "$dir" -type f -path "*/$abi/liblineage_hide.so" 2>/dev/null | head -n 1 || true)"
    if [ -n "$candidate" ]; then
      printf '%s\n' "$candidate"
      return 0
    fi
  done
  return 1
}

find_tool() {
  local abi="$1"
  local tool="$2"
  local suffix
  case "$abi" in
    arm64-v8a) suffix=arm64 ;;
    armeabi-v7a) suffix=arm ;;
    *) return 1 ;;
  esac
  local filename="${tool}_${suffix}"
  local candidates=(
    "$ROOT_DIR/modules/build/intermediates/cxx/Release"/*/obj/"$abi/$filename"
    "$ROOT_DIR/modules/.cxx/Release"/*/"$abi/$filename"
  )

  local candidate
  for candidate in "${candidates[@]}"; do
    if [ -f "$candidate" ]; then
      printf '%s\n' "$candidate"
      return 0
    fi
  done

  local dir
  for dir in "$ROOT_DIR/modules/build" "$ROOT_DIR/modules/.cxx"; do
    [ -d "$dir" ] || continue
    candidate="$(find "$dir" -type f -path "*/$abi/$filename" 2>/dev/null | head -n 1 || true)"
    if [ -n "$candidate" ]; then
      printf '%s\n' "$candidate"
      return 0
    fi
  done
  return 1
}

rm -rf "$STAGE" "$ZIP_PATH"
mkdir -p "$STAGE" "$OUT_DIR"

# Package the whole modules directory together with documentation and
# development scripts copied from the repository root, excluding the Gradle
# build script, generated build directories and development-only scripts.
while IFS= read -r -d '' entry; do
  name="${entry##*/}"
  case "$name" in
    build.gradle.kts|build|.cxx|.gradle|local) continue ;;
  esac
  cp -aL "$entry" "$STAGE/"
done < <(find "$ROOT_DIR/modules" -mindepth 1 -maxdepth 1 -print0)

mkdir -p "$STAGE/local/bin" "$STAGE/scripts"
cp -aL "$ROOT_DIR/modules/local/bin/." "$STAGE/local/bin/"
cp -aL "$ROOT_DIR/modules/local/README.md" "$ROOT_DIR/modules/local/README.zh-CN.md" "$STAGE/local/"
cp -aL "$ROOT_DIR/LICENSE" "$ROOT_DIR/README.md" "$ROOT_DIR/README.zh-CN.md" "$ROOT_DIR/changelog.md" "$STAGE/"
cp -aL "$ROOT_DIR/scripts/." "$STAGE/scripts/"
rm -f "$STAGE/scripts/package.sh" "$STAGE/scripts/verify_stealth.sh"
mkdir -p "$STAGE/local/bin" "$STAGE/scripts" "$STAGE/zygisk"
chmod 0755 "$STAGE/customize.sh" "$STAGE/post-mount.sh" "$STAGE/boot-completed.sh"
chmod 0755 "$STAGE/system/bin/pm" "$STAGE/system/bin/service"
chmod 0755 \
  "$STAGE/local/bin/curl_arm" "$STAGE/local/bin/jq_arm" "$STAGE/local/bin/yq_arm" \
  "$STAGE/local/bin/curl_arm64" "$STAGE/local/bin/jq_arm64" "$STAGE/local/bin/yq_arm64"

test -f "$STAGE/module.prop"
test -f "$STAGE/customize.sh"
test -f "$STAGE/post-mount.sh"
test -f "$STAGE/boot-completed.sh"
test -f "$STAGE/system/bin/pm"
test -f "$STAGE/system/bin/service"
test -f "$STAGE/config.json"
test -f "$STAGE/webroot/index.html"
test -f "$STAGE/local/README.md"
test -f "$STAGE/local/README.zh-CN.md"
for tool in curl jq yq; do
  test -f "$STAGE/local/bin/${tool}_arm"
  test -f "$STAGE/local/bin/${tool}_arm64"
done
test ! -e "$STAGE/scripts/package.sh"
test ! -e "$STAGE/scripts/verify_stealth.sh"
test ! -e "$STAGE/local/src"

for abi in "${ABIS[@]}"; do
  NATIVE_LIBRARY="$(find_native_library "$abi" || true)"
  if [ -z "$NATIVE_LIBRARY" ]; then
    echo "error: $abi liblineage_hide.so was not produced" >&2
    find "$ROOT_DIR/modules/build" -type f \( -name 'liblineage_hide.so' -o -name 'lineage_hide.so' \) -print >&2 || true
    exit 1
  fi
  case "$abi" in
    arm64-v8a) ARCH_SUFFIX=arm64 ;;
    armeabi-v7a) ARCH_SUFFIX=arm ;;
  esac
  RENAME_SYMBOL="$(find_tool "$abi" rename_symbol || true)"
  if [ -z "$RENAME_SYMBOL" ]; then
    echo "error: $abi rename_symbol was not produced" >&2
    for dir in "$ROOT_DIR/modules/build" "$ROOT_DIR/modules/.cxx"; do
      [ -d "$dir" ] && find "$dir" -type f -name "rename_symbol*" -print >&2 || true
    done
    exit 1
  fi
  PATCH_OSVERSION="$(find_tool "$abi" patch_osversion || true)"
  if [ -z "$PATCH_OSVERSION" ]; then
    echo "error: $abi patch_osversion was not produced" >&2
    for dir in "$ROOT_DIR/modules/build" "$ROOT_DIR/modules/.cxx"; do
      [ -d "$dir" ] && find "$dir" -type f -name "patch_osversion*" -print >&2 || true
    done
    exit 1
  fi
  cp "$NATIVE_LIBRARY" "$STAGE/zygisk/$abi.so"
  cp "$RENAME_SYMBOL" "$STAGE/local/bin/rename_symbol_${ARCH_SUFFIX}"
  cp "$PATCH_OSVERSION" "$STAGE/local/bin/patch_osversion_${ARCH_SUFFIX}"
  chmod 0755 "$STAGE/local/bin/rename_symbol_${ARCH_SUFFIX}" "$STAGE/local/bin/patch_osversion_${ARCH_SUFFIX}"
  echo "  $abi: $NATIVE_LIBRARY, $RENAME_SYMBOL, $PATCH_OSVERSION"
done

# Generate a sibling <file>.sha256 (64 lowercase hex characters, no newline)
# for every packaged file so the installer can verify each extracted file.
find "$STAGE" -type f -name '*.sha256' -delete
CHECK_LIST="$OUT_DIR/.lineage_hide.sha256"
: > "$CHECK_LIST"
while IFS= read -r LINE; do
  HASH="${LINE%% *}"
  FILE="${LINE#*  }"
  printf '%s' "$HASH" > "${FILE}.sha256"
  printf '%s  %s\n' "$HASH" "$FILE" >> "$CHECK_LIST"
done < <(find "$STAGE" -type f ! -name '*.sha256' -exec sha256sum {} +)
if [ ! -s "$CHECK_LIST" ]; then
  echo "error: no files found to checksum" >&2
  exit 1
fi
if ! sha256sum -c "$CHECK_LIST" >/dev/null; then
  echo "error: checksum verification failed" >&2
  exit 1
fi
rm -f "$CHECK_LIST"

# Normalize all file and directory timestamps inside the ZIP to UTC 1980-01-01 00:00:00.
find "$STAGE" -depth -exec touch -t "$ZIP_EPOCH" {} +

(
  cd "$STAGE"
  zip -9 -q -r "$ZIP_PATH" .
)
touch -t "$ZIP_EPOCH" "$ZIP_PATH"

test -s "$ZIP_PATH"
entries="$(unzip -Z1 "$ZIP_PATH")"
for required in \
  module.prop \
  module.prop.sha256 \
  customize.sh.sha256 \
  LICENSE \
  README.md \
  README.zh-CN.md \
  local/README.md \
  local/README.zh-CN.md \
  config.json \
  webroot/index.html \
  changelog.md \
  customize.sh \
  post-mount.sh \
  boot-completed.sh \
  system/bin/pm \
  system/bin/service \
  local/bin/curl_arm \
  local/bin/jq_arm \
  local/bin/yq_arm \
  local/bin/curl_arm64 \
  local/bin/jq_arm64 \
  local/bin/yq_arm64 \
  local/bin/rename_symbol_arm \
  local/bin/rename_symbol_arm64 \
  local/bin/patch_osversion_arm \
  local/bin/patch_osversion_arm64 \
  scripts/kernel_patch/add_sus_lineage_hide.sh \
  scripts/kernel_patch/selinux_hide_expand.sh \
  zygisk/arm64-v8a.so \
  zygisk/arm64-v8a.so.sha256 \
  zygisk/armeabi-v7a.so \
  zygisk/armeabi-v7a.so.sha256
do
  if ! grep -Fxq "$required" <<< "$entries"; then
    echo "error: packaged module is missing $required" >&2
    exit 1
  fi
done
if grep -Fxq "build.gradle.kts" <<< "$entries"; then
  echo "error: build.gradle.kts must not be packaged" >&2
  exit 1
fi
if grep -Fxq "scripts/package.sh" <<< "$entries" || grep -Fxq "scripts/verify_stealth.sh" <<< "$entries"; then
  echo "error: development scripts must not be packaged" >&2
  exit 1
fi
if grep -Eq "^local/src(/|$)" <<< "$entries"; then
  echo "error: local C++ tool sources must not be packaged" >&2
  exit 1
fi
echo "Packaged $ZIP_PATH"
