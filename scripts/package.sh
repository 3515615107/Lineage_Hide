#!/bin/sh
set -eu
export TZ=UTC

ROOT_DIR=$(CDPATH= cd "$(dirname "$0")/.." && pwd)
OUT_DIR="$ROOT_DIR/out"
STAGE="$OUT_DIR/Lineage_Hide"
ZIP_PATH="$OUT_DIR/Lineage_Hide.zip"

rm -rf "$OUT_DIR"
mkdir -p "$STAGE/bin" "$STAGE/webroot" "$STAGE/zygisk"

cp "$ROOT_DIR/modules/module.prop" "$STAGE/module.prop"
cp "$ROOT_DIR/modules/customize.sh" "$STAGE/customize.sh"
cp "$ROOT_DIR/modules/boot-completed.sh" "$STAGE/boot-completed.sh"
cp "$ROOT_DIR/modules/post-mount.sh" "$STAGE/post-mount.sh"
cp "$ROOT_DIR/modules/config.json" "$STAGE/config.json"
cp "$ROOT_DIR/modules/webroot/index.html" "$STAGE/webroot/index.html"

cp "$ROOT_DIR/modules/bin/ksu_susfs" "$STAGE/bin/ksu_susfs"
cp "$ROOT_DIR/modules/bin/jq" "$STAGE/bin/jq"
cp "$ROOT_DIR/modules/bin/cmd.hijack" "$STAGE/bin/cmd.hijack"
cp "$ROOT_DIR/modules/bin/service.hijack" "$STAGE/bin/service.hijack"
cp "$ROOT_DIR/modules/bin/"*.list "$STAGE/bin/"

for abi in arm64-v8a armeabi-v7a; do
    lib="$ROOT_DIR/build/$abi/out/liblineage_hide.so"
    [ -f "$lib" ] || { echo "missing built library: $lib" >&2; exit 1; }
    cp "$lib" "$STAGE/zygisk/$abi.so"
done

# The installer uses the arm64 helpers on the supported device (the bundled jq
# binary is arm64 as well). Keep both ABIs in the build so the Zygisk libraries
# are available, and package the arm64 helper executables at the paths expected
# by customize.sh.
for pair in \
    "rename_symbol_arm64:rename_symbol" \
    "patch_osversion_arm64:patch_osversion"
do
    src="${pair%%:*}"
    dst="${pair##*:}"
    src_path="$ROOT_DIR/build/arm64-v8a/out/$src"
    [ -f "$src_path" ] || { echo "missing built tool: $src_path" >&2; exit 1; }
    cp "$src_path" "$STAGE/bin/$dst"
done

chmod 0755 \
    "$STAGE/customize.sh" "$STAGE/boot-completed.sh" "$STAGE/post-mount.sh" \
    "$STAGE/bin/ksu_susfs" "$STAGE/bin/jq" \
    "$STAGE/bin/cmd.hijack" "$STAGE/bin/service.hijack" \
    "$STAGE/bin/rename_symbol" "$STAGE/bin/patch_osversion" \
    "$STAGE/bin/"*.list
chmod 0644 "$STAGE/module.prop" "$STAGE/config.json" "$STAGE/webroot/index.html"
chmod 0755 "$STAGE/zygisk/"*.so

for entry in \
    module.prop customize.sh boot-completed.sh post-mount.sh config.json \
    webroot/index.html bin/ksu_susfs bin/jq bin/cmd.hijack bin/service.hijack \
    bin/OnePlus8T.list bin/rename_symbol bin/patch_osversion \
    zygisk/arm64-v8a.so zygisk/armeabi-v7a.so
do
    [ -f "$STAGE/$entry" ] || { echo "staged module is missing $entry" >&2; exit 1; }
done

find "$STAGE" -depth -exec touch -t 198001010000.00 {} +
(cd "$STAGE" && zip -9 -q -r "$ZIP_PATH" .)
touch -t 198001010000.00 "$ZIP_PATH"
[ -s "$ZIP_PATH" ] || { echo "ZIP was not produced" >&2; exit 1; }
echo "Packaged $ZIP_PATH"
