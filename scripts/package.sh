#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="$ROOT_DIR/out"
ZIP_PATH="$OUT_DIR/Lineage_Hide.zip"
STAGE="$OUT_DIR/Lineage_Hide"
ABIS=(arm64-v8a armeabi-v7a)

find_native_library() {
  local abi="$1"
  local candidates=(
    "$ROOT_DIR/module/build/intermediates/stripped_native_libs/release/out/lib/$abi/liblineage_hide.so"
    "$ROOT_DIR/module/build/intermediates/stripped_native_libs/release/out/lib/$abi/lineage_hide.so"
    "$ROOT_DIR/module/build/intermediates/stripped_native_libs/release/stripReleaseDebugSymbols/out/lib/$abi/liblineage_hide.so"
    "$ROOT_DIR/module/build/intermediates/stripped_native_libs/release/stripReleaseDebugSymbols/out/lib/$abi/lineage_hide.so"
    "$ROOT_DIR/module/build/intermediates/merged_native_libs/release/mergeReleaseNativeLibs/out/lib/$abi/liblineage_hide.so"
    "$ROOT_DIR/module/build/intermediates/cxx/Release"/*/obj/"$abi"/liblineage_hide.so
    "$ROOT_DIR/module/build/intermediates/cxx/Release"/*/obj/"$abi"/lineage_hide.so
    "$ROOT_DIR/module/.cxx/Release"/*/"$abi"/liblineage_hide.so
    "$ROOT_DIR/module/.cxx/Release"/*/"$abi"/lineage_hide.so
  )

  local candidate
  for candidate in "${candidates[@]}"; do
    if [ -f "$candidate" ]; then
      printf '%s\n' "$candidate"
      return 0
    fi
  done
  return 1
}

find_rename_symbol() {
  local abi="$1"
  local candidates=(
    "$ROOT_DIR/module/build/intermediates/cxx/Release"/*/obj/"$abi"/rename_symbol
    "$ROOT_DIR/module/.cxx/Release"/*/"$abi"/rename_symbol
    "$ROOT_DIR/module/build/intermediates/cxx/Release"/*/"$abi"/rename_symbol
  )

  local candidate
  for candidate in "${candidates[@]}"; do
    if [ -f "$candidate" ]; then
      printf '%s\n' "$candidate"
      return 0
    fi
  done

  local dir
  for dir in "$ROOT_DIR/module/build" "$ROOT_DIR/module/.cxx"; do
    [ -d "$dir" ] || continue
    candidate="$(find "$dir" -type f -path "*/$abi/rename_symbol" 2>/dev/null | head -n 1 || true)"
    if [ -n "$candidate" ]; then
      printf '%s\n' "$candidate"
      return 0
    fi
  done
  return 1
}

rm -rf "$STAGE" "$ZIP_PATH"
mkdir -p "$STAGE/zygisk" "$OUT_DIR"
cp "$ROOT_DIR/module/module.prop" "$STAGE/module.prop"
cp "$ROOT_DIR/module/service.sh" "$STAGE/service.sh"
cp "$ROOT_DIR/module/customize.sh" "$STAGE/customize.sh"
cp "$ROOT_DIR/module/post-mount.sh" "$STAGE/post-mount.sh"
cp -a "$ROOT_DIR/module/system" "$STAGE/system"
chmod 0755 "$STAGE/service.sh" "$STAGE/customize.sh" "$STAGE/post-mount.sh"
chmod 0755 "$STAGE/system/bin/pm" "$STAGE/system/bin/service"

test -f "$STAGE/system/bin/pm"
test -f "$STAGE/system/bin/service"
test -f "$STAGE/post-mount.sh"

for abi in "${ABIS[@]}"; do
  NATIVE_LIBRARY="$(find_native_library "$abi" || true)"
  if [ -z "$NATIVE_LIBRARY" ]; then
    echo "error: $abi liblineage_hide.so was not produced" >&2
    find "$ROOT_DIR/module/build" -type f \( -name 'liblineage_hide.so' -o -name 'lineage_hide.so' \) -print >&2 || true
    exit 1
  fi

  RENAME_SYMBOL="$(find_rename_symbol "$abi" || true)"
  if [ -z "$RENAME_SYMBOL" ]; then
    echo "error: $abi rename_symbol was not produced" >&2
    for dir in "$ROOT_DIR/module/build" "$ROOT_DIR/module/.cxx"; do
      [ -d "$dir" ] && find "$dir" -type f -name 'rename_symbol' -print >&2 || true
    done
    exit 1
  fi

  cp "$NATIVE_LIBRARY" "$STAGE/zygisk/$abi.so"
  case "$abi" in
    arm64-v8a)
      cp "$RENAME_SYMBOL" "$STAGE/rename_symbol"
      ;;
    armeabi-v7a)
      cp "$RENAME_SYMBOL" "$STAGE/rename_symbol32"
      ;;
  esac
  echo "  $abi: $NATIVE_LIBRARY, $RENAME_SYMBOL"
done
chmod 0755 "$STAGE/rename_symbol" "$STAGE/rename_symbol32"

(
  cd "$STAGE"
  zip -9 -r "$ZIP_PATH" .
)

test -s "$ZIP_PATH"
unzip -l "$ZIP_PATH" | grep -q 'module.prop'
unzip -l "$ZIP_PATH" | grep -q 'zygisk/arm64-v8a.so'
unzip -l "$ZIP_PATH" | grep -q 'zygisk/armeabi-v7a.so'
unzip -l "$ZIP_PATH" | grep -q 'customize.sh'
unzip -l "$ZIP_PATH" | grep -q 'post-mount.sh'
unzip -l "$ZIP_PATH" | grep -q 'rename_symbol$'
unzip -l "$ZIP_PATH" | grep -q 'rename_symbol32$'
echo "Packaged $ZIP_PATH"
