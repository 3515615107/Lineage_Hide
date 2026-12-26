#!/bin/sh
set -eu
export TZ=UTC

ROOT_DIR=$(CDPATH= cd "$(dirname "$0")/.." && pwd)
OUT_DIR="$ROOT_DIR/out"
STAGE="$OUT_DIR/Lineage_Hide"
ZIP_PATH="$OUT_DIR/Lineage_Hide.zip"

rm -rf "$OUT_DIR"
mkdir -p "$STAGE/bin" "$STAGE/webroot" "$STAGE/zygisk" "$STAGE/locales/strings"

cp "$ROOT_DIR/modules/"*.sh "$ROOT_DIR/modules/"*.json "$ROOT_DIR/modules/module.prop" \
    "$ROOT_DIR/modules/sepolicy.rule" "$STAGE/"
cp "$ROOT_DIR/modules/webroot/index.html" "$STAGE/webroot/index.html"
cp "$ROOT_DIR/locales/languages.json" "$STAGE/locales/languages.json"
cp "$ROOT_DIR/locales/strings/"*.xml "$STAGE/locales/strings/"

dex="$ROOT_DIR/build/classes.dex"
[ -f "$dex" ] || { echo "missing $dex: run scripts/build_dex.sh" >&2; exit 1; }
cp "$dex" "$STAGE/classes.dex"

for abi in arm64-v8a armeabi-v7a; do
    lib="$ROOT_DIR/build/$abi/out/liblineage_hide.so"
    [ -f "$lib" ] || { echo "missing built library: $lib" >&2; exit 1; }
    cp "$lib" "$STAGE/zygisk/$abi.so"
done

# The installer keeps those for the processor of the device.
for tool in \
    "$ROOT_DIR/modules/bin/jq_arm64" "$ROOT_DIR/modules/bin/jq_arm" \
    "$ROOT_DIR/build/arm64-v8a/out/rename_symbol_arm64" "$ROOT_DIR/build/armeabi-v7a/out/rename_symbol_arm" \
    "$ROOT_DIR/build/arm64-v8a/out/patch_osversion_arm64" "$ROOT_DIR/build/armeabi-v7a/out/patch_osversion_arm"
do
    [ -f "$tool" ] || { echo "missing tool: $tool" >&2; exit 1; }
    cp "$tool" "$STAGE/bin/"
done

chmod 0644 "$STAGE/"* "$STAGE/webroot/index.html" "$STAGE/locales/languages.json" \
    "$STAGE/locales/strings/"*.xml 2>/dev/null || true
chmod 0755 "$STAGE/bin" "$STAGE/webroot" "$STAGE/zygisk" "$STAGE/locales" "$STAGE/locales/strings" \
    "$STAGE/"*.sh "$STAGE/bin/"*
chmod 0755 "$STAGE/zygisk/"*.so

for entry in \
    module.prop customize.sh common.sh post-fs-data.sh post-mount.sh service.sh \
    boot-completed.sh properties.sh hide-files.sh uninstall.sh sepolicy.rule \
    config.json defaults_legacy.json webroot/index.html classes.dex \
    locales/languages.json \
    locales/strings/ar.xml locales/strings/bn.xml locales/strings/de.xml \
    locales/strings/en.xml locales/strings/fr.xml locales/strings/id.xml \
    locales/strings/it.xml locales/strings/ja.xml locales/strings/pt-BR.xml \
    locales/strings/ru.xml locales/strings/tr.xml locales/strings/uk.xml \
    locales/strings/zh-CN.xml locales/strings/zh-HK.xml locales/strings/zh-TW.xml \
    zygisk/arm64-v8a.so zygisk/armeabi-v7a.so
do
    [ -f "$STAGE/$entry" ] || { echo "staged module is missing $entry" >&2; exit 1; }
done

find "$STAGE" -depth -exec touch -t 198001010000.00 {} +
(cd "$STAGE" && zip -9 -q -r "$ZIP_PATH" .)
touch -t 198001010000.00 "$ZIP_PATH"
[ -s "$ZIP_PATH" ] || { echo "ZIP was not produced" >&2; exit 1; }
echo "Packaged $ZIP_PATH"
