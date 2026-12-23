#!/bin/sh
set -eu
export TZ=UTC

ZIP_EPOCH=198001010000.00
ROOT_DIR=$(CDPATH= cd "$(dirname "$0")/.." && pwd)
OUT_DIR=$ROOT_DIR/out
ZIP_PATH=$OUT_DIR/Lineage_Hide.zip
STAGE=$OUT_DIR/lineage_hide
CHECK_LIST=$OUT_DIR/.lineage_hide.sha256
HASH_LIST=$OUT_DIR/.lineage_hide.hashlist
ENTRY_LIST=$OUT_DIR/.lineage_hide.entries
trap 'rm -f "$CHECK_LIST" "$HASH_LIST" "$ENTRY_LIST"' EXIT

die() {
    echo "error: $*" >&2
    exit 1
}

abi_suffix() {
    case "$1" in
        arm64-v8a) echo arm64 ;;
        armeabi-v7a) echo arm ;;
        *) return 1 ;;
    esac
}

find_native_library() {
    _abi=$1
    for _candidate in \
        "$ROOT_DIR/modules/build/intermediates/stripped_native_libs/release/out/lib/$_abi/liblineage_hide.so" \
        "$ROOT_DIR/modules/build/intermediates/stripped_native_libs/release/out/lib/$_abi/lineage_hide.so" \
        "$ROOT_DIR/modules/build/intermediates/stripped_native_libs/release/stripReleaseDebugSymbols/out/lib/$_abi/liblineage_hide.so" \
        "$ROOT_DIR/modules/build/intermediates/stripped_native_libs/release/stripReleaseDebugSymbols/out/lib/$_abi/lineage_hide.so" \
        "$ROOT_DIR/modules/build/intermediates/merged_native_libs/release/mergeReleaseNativeLibs/out/lib/$_abi/liblineage_hide.so" \
        "$ROOT_DIR"/modules/build/intermediates/cxx/Release/*/obj/"$_abi"/liblineage_hide.so \
        "$ROOT_DIR"/modules/build/intermediates/cxx/Release/*/obj/"$_abi"/lineage_hide.so \
        "$ROOT_DIR"/modules/.cxx/Release/*/"$_abi"/liblineage_hide.so \
        "$ROOT_DIR"/modules/.cxx/Release/*/"$_abi"/lineage_hide.so
    do
        if [ -f "$_candidate" ]; then
            printf '%s\n' "$_candidate"
            return 0
        fi
    done
    for _dir in "$ROOT_DIR/modules/build" "$ROOT_DIR/modules/.cxx"; do
        [ -d "$_dir" ] || continue
        _candidate=$(find "$_dir" -type f -path "*/$_abi/liblineage_hide.so" 2>/dev/null | head -n 1 || true)
        if [ -n "$_candidate" ]; then
            printf '%s\n' "$_candidate"
            return 0
        fi
    done
    return 1
}

find_tool() {
    _abi=$1
    _tool=$2
    _suffix=$(abi_suffix "$_abi") || return 1
    _filename=${_tool}_${_suffix}
    for _candidate in \
        "$ROOT_DIR"/modules/build/intermediates/cxx/Release/*/obj/"$_abi/$_filename" \
        "$ROOT_DIR"/modules/.cxx/Release/*/"$_abi/$_filename"
    do
        if [ -f "$_candidate" ]; then
            printf '%s\n' "$_candidate"
            return 0
        fi
    done
    for _dir in "$ROOT_DIR/modules/build" "$ROOT_DIR/modules/.cxx"; do
        [ -d "$_dir" ] || continue
        _candidate=$(find "$_dir" -type f -path "*/$_abi/$_filename" 2>/dev/null | head -n 1 || true)
        if [ -n "$_candidate" ]; then
            printf '%s\n' "$_candidate"
            return 0
        fi
    done
    return 1
}

rm -rf "$STAGE" "$ZIP_PATH"
mkdir -p "$STAGE" "$OUT_DIR"

for entry in "$ROOT_DIR"/modules/* "$ROOT_DIR"/modules/.[!.]*; do
    [ -e "$entry" ] || continue
    case "${entry##*/}" in
        build.gradle.kts|build|.cxx|.gradle|local) continue ;;
    esac
    cp -aL "$entry" "$STAGE/"
done

rm -rf "$STAGE/zygisk"
mkdir -p "$STAGE/zygisk" "$STAGE/local/bin" "$STAGE/scripts"
cp -aL "$ROOT_DIR/modules/local/bin/." "$STAGE/local/bin/"
cp -aL "$ROOT_DIR/modules/local/README.md" "$ROOT_DIR/modules/local/README.zh-CN.md" "$STAGE/local/"
cp -aL "$ROOT_DIR/LICENSE" "$ROOT_DIR/README.md" "$ROOT_DIR/README.zh-CN.md" "$ROOT_DIR/changelog.md" "$STAGE/"
cp -aL "$ROOT_DIR/scripts/." "$STAGE/scripts/"
rm -f "$STAGE/scripts/package.sh" "$STAGE/scripts/verify_stealth.sh"
chmod 0755 "$STAGE"/*.sh
chmod 0755 \
    "$STAGE/local/bin/curl_arm" "$STAGE/local/bin/jq_arm" "$STAGE/local/bin/yq_arm" \
    "$STAGE/local/bin/curl_arm64" "$STAGE/local/bin/jq_arm64" "$STAGE/local/bin/yq_arm64"

for path in \
    module.prop customize.sh common.sh post-fs-data.sh post-mount.sh \
    boot-completed.sh properties.sh uninstall.sh \
    config.json defaults_4.0.json webroot/index.html \
    local/README.md local/README.zh-CN.md
do
    [ -f "$STAGE/$path" ] || die "missing packaged file: $path"
done
for tool in curl jq yq; do
    for suffix in arm arm64; do
        [ -f "$STAGE/local/bin/${tool}_${suffix}" ] || die "missing helper: ${tool}_${suffix}"
    done
done
[ ! -e "$STAGE/scripts/package.sh" ] || die "development script was packaged: scripts/package.sh"
[ ! -e "$STAGE/scripts/verify_stealth.sh" ] || die "development script was packaged: scripts/verify_stealth.sh"
[ ! -e "$STAGE/local/src" ] || die "C++ tool sources were packaged: local/src"

# What system_server loads, from modules/zygisk/main/java.
apk=$(find "$ROOT_DIR/modules/build/outputs/apk/release" -type f -name '*.apk' 2>/dev/null | head -n 1 || true)
[ -n "$apk" ] || die "the APK with classes.dex was not produced"
unzip -p "$apk" classes.dex > "$STAGE/classes.dex"
grep -aqF 'Lcom/lineage_hide/module/FilteredService;' "$STAGE/classes.dex" || die "classes.dex is incomplete"

for abi in arm64-v8a armeabi-v7a; do
    suffix=$(abi_suffix "$abi")
    native_library=$(find_native_library "$abi" || true)
    if [ -z "$native_library" ]; then
        find "$ROOT_DIR/modules/build" -type f \( -name liblineage_hide.so -o -name lineage_hide.so \) -print >&2 || true
        die "$abi liblineage_hide.so was not produced"
    fi
    rename_symbol=$(find_tool "$abi" rename_symbol || true)
    if [ -z "$rename_symbol" ]; then
        for dir in "$ROOT_DIR/modules/build" "$ROOT_DIR/modules/.cxx"; do
            [ -d "$dir" ] && find "$dir" -type f -name 'rename_symbol*' -print >&2 || true
        done
        die "$abi rename_symbol was not produced"
    fi
    patch_osversion=$(find_tool "$abi" patch_osversion || true)
    if [ -z "$patch_osversion" ]; then
        for dir in "$ROOT_DIR/modules/build" "$ROOT_DIR/modules/.cxx"; do
            [ -d "$dir" ] && find "$dir" -type f -name 'patch_osversion*' -print >&2 || true
        done
        die "$abi patch_osversion was not produced"
    fi
    cp "$native_library" "$STAGE/zygisk/$abi.so"
    cp "$rename_symbol" "$STAGE/local/bin/rename_symbol_$suffix"
    cp "$patch_osversion" "$STAGE/local/bin/patch_osversion_$suffix"
    chmod 0755 "$STAGE/local/bin/rename_symbol_$suffix" "$STAGE/local/bin/patch_osversion_$suffix"
    echo "  $abi: $native_library, $rename_symbol, $patch_osversion"
done

find "$STAGE" -type f -name '*.sha256' -exec rm -f {} +
find "$STAGE" -type f ! -name '*.sha256' -exec sha256sum {} + > "$HASH_LIST"
: > "$CHECK_LIST"
while IFS= read -r line; do
    hash=${line%% *}
    file=${line#*  }
    printf '%s' "$hash" > "$file.sha256"
    printf '%s  %s\n' "$hash" "$file" >> "$CHECK_LIST"
done < "$HASH_LIST"
[ -s "$CHECK_LIST" ] || die "no files found to checksum"
sha256sum -c "$CHECK_LIST" >/dev/null || die "checksum verification failed"

find "$STAGE" -depth -exec touch -t "$ZIP_EPOCH" {} +
(cd "$STAGE" && zip -9 -q -r "$ZIP_PATH" .)
touch -t "$ZIP_EPOCH" "$ZIP_PATH"
[ -s "$ZIP_PATH" ] || die "ZIP was not produced"

unzip -Z1 "$ZIP_PATH" > "$ENTRY_LIST"
for required in \
    module.prop module.prop.sha256 customize.sh.sha256 LICENSE \
    README.md README.zh-CN.md local/README.md local/README.zh-CN.md \
    config.json defaults_4.0.json webroot/index.html changelog.md customize.sh \
    common.sh post-fs-data.sh post-mount.sh boot-completed.sh properties.sh \
    uninstall.sh classes.dex classes.dex.sha256 \
    local/bin/curl_arm local/bin/jq_arm local/bin/yq_arm \
    local/bin/curl_arm64 local/bin/jq_arm64 local/bin/yq_arm64 \
    local/bin/rename_symbol_arm local/bin/rename_symbol_arm64 \
    local/bin/patch_osversion_arm local/bin/patch_osversion_arm64 \
    scripts/kernel_patch/add_sus_lineage_hide.sh \
    scripts/kernel_patch/selinux_hide_expand.sh \
    zygisk/arm64-v8a.so zygisk/arm64-v8a.so.sha256 \
    zygisk/armeabi-v7a.so zygisk/armeabi-v7a.so.sha256
do
    grep -Fxq "$required" "$ENTRY_LIST" || die "packaged module is missing $required"
done
if grep -Fxq build.gradle.kts "$ENTRY_LIST"; then
    die "build.gradle.kts must not be packaged"
fi
if grep -Exq 'scripts/(package|verify_stealth)\.sh' "$ENTRY_LIST"; then
    die "development scripts must not be packaged"
fi
if grep -Eq '^(local/src|zygisk/main)(/|$)' "$ENTRY_LIST"; then
    die "sources must not be packaged"
fi
echo "Packaged $ZIP_PATH"
