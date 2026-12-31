#!/bin/sh
set -eu
export TZ=UTC

ROOT_DIR=$(CDPATH= cd "$(dirname "$0")/.." && pwd)
OUT_DIR="$ROOT_DIR/out"
STAGE="$OUT_DIR/Lineage_Hide"
ZIP_PATH="$OUT_DIR/Lineage_Hide.zip"

rm -rf "$OUT_DIR"
mkdir -p "$STAGE/bin" "$STAGE/lib64" "$STAGE/zygisk"

cp "$ROOT_DIR/modules/module.prop" "$STAGE/module.prop"
cp "$ROOT_DIR/modules/customize.sh" "$STAGE/customize.sh"
cp "$ROOT_DIR/modules/boot-completed.sh" "$STAGE/boot-completed.sh"
cp "$ROOT_DIR/modules/post-fs-data.sh" "$STAGE/post-fs-data.sh"
cp "$ROOT_DIR/modules/uninstall.sh" "$STAGE/uninstall.sh"
cp "$ROOT_DIR/modules/post-mount.sh" "$STAGE/post-mount.sh"
cp "$ROOT_DIR/modules/service.sh" "$STAGE/service.sh"
cp "$ROOT_DIR/modules/config.json" "$STAGE/config.json"
cp "$ROOT_DIR/modules/sepolicy.rule" "$STAGE/sepolicy.rule"

cp "$ROOT_DIR/modules/bin/ksu_susfs" "$STAGE/bin/ksu_susfs"
for abi in arm64-v8a armeabi-v7a; do
    lib="$ROOT_DIR/build/$abi/out/liblineage_hide.so"
    [ -f "$lib" ] || { echo "missing built Zygisk library: $lib" >&2; exit 1; }
    cp "$lib" "$STAGE/zygisk/$abi.so"
done
for binary in jq AndKittyInjector; do
    src="$ROOT_DIR/modules/bin/$binary"
    [ -f "$src" ] || { echo "missing helper binary: $src" >&2; exit 1; }
    cp "$src" "$STAGE/bin/$binary"
done

# The servicemanager and system_server hooks are built from modules/lib64.
for lib in libservicemanager libsystem_server; do
    src="$ROOT_DIR/modules/lib64/$lib.so"
    [ -f "$src" ] || { echo "missing built library: $src" >&2; exit 1; }
    cp "$src" "$STAGE/lib64/$lib.so"
done

# The installer uses the arm64 helpers; package them at the paths expected by
# customize.sh.
for pair in \
    "rename_symbol_arm64:rename_symbol" \
    "patch_osversion_arm64:patch_osversion" \
    "patch_system_files_arm64:patch_system_files"
do
    src="${pair%%:*}"
    dst="${pair##*:}"
    src_path="$ROOT_DIR/build/arm64-v8a/out/$src"
    [ -f "$src_path" ] || { echo "missing built tool: $src_path" >&2; exit 1; }
    cp "$src_path" "$STAGE/bin/$dst"
done

chmod 0755 \
    "$STAGE/customize.sh" "$STAGE/boot-completed.sh" "$STAGE/post-fs-data.sh" \
    "$STAGE/uninstall.sh" "$STAGE/post-mount.sh" "$STAGE/service.sh" \
    "$STAGE/bin/ksu_susfs" "$STAGE/bin/jq" "$STAGE/bin/AndKittyInjector" \
    "$STAGE/bin/rename_symbol" "$STAGE/bin/patch_osversion" "$STAGE/bin/patch_system_files" \
    "$STAGE/lib64/libservicemanager.so" "$STAGE/lib64/libsystem_server.so" "$STAGE/zygisk/"*.so
chmod 0644 "$STAGE/module.prop" "$STAGE/config.json" "$STAGE/sepolicy.rule"

for entry in \
    module.prop customize.sh boot-completed.sh post-fs-data.sh uninstall.sh post-mount.sh service.sh config.json sepolicy.rule \
    bin/ksu_susfs bin/jq bin/AndKittyInjector bin/rename_symbol bin/patch_osversion bin/patch_system_files \
    lib64/libservicemanager.so lib64/libsystem_server.so zygisk/arm64-v8a.so zygisk/armeabi-v7a.so
do
    [ -f "$STAGE/$entry" ] || { echo "staged module is missing $entry" >&2; exit 1; }
done

find "$STAGE" -depth -exec touch -t 198001010000.00 {} +
(cd "$STAGE" && zip -9 -q -r "$ZIP_PATH" .)
touch -t 198001010000.00 "$ZIP_PATH"
[ -s "$ZIP_PATH" ] || { echo "ZIP was not produced" >&2; exit 1; }
echo "Packaged $ZIP_PATH"
