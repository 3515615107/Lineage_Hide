#!/system/bin/sh
SKIPUNZIP=1
PATH="/system/bin:$PATH"
trap 'sleep 0.618' EXIT

LOCALE_DIR="$MODPATH/locales"
# Unpack the shared functions and the translation catalog first, so every
# message below, including archive errors, uses the system language.
unzip -qo "$ZIPFILE" common.sh locales/languages.json \
    locales/strings/ar.xml locales/strings/bn.xml locales/strings/de.xml \
    locales/strings/en.xml locales/strings/fr.xml locales/strings/id.xml \
    locales/strings/it.xml locales/strings/ja.xml locales/strings/pt-BR.xml \
    locales/strings/ru.xml locales/strings/tr.xml locales/strings/uk.xml \
    locales/strings/zh-CN.xml locales/strings/zh-HK.xml locales/strings/zh-TW.xml \
    -d "$MODPATH" >/dev/null 2>&1 || true
[ -f "$MODPATH/common.sh" ] || {
    ui_print "! Missing file in ZIP: common.sh"
    abort
}
. "$MODPATH/common.sh"
say() {
    ui_print "$(locale_string "$@")"
}
stop() {
    say "$@"
    abort
}
[ -f "$LOCALE_DIR/languages.json" ] || stop missing_file "locales/languages.json"
locale_init

# extract DIR ENTRY...
extract() {
    local DIR="$1" ENTRY
    shift
    unzip -qo "$ZIPFILE" "$@" -d "$DIR" >/dev/null
    for ENTRY in "$@"; do
        [ -f "$DIR/$ENTRY" ] || stop missing_file "$ENTRY"
    done
}

# extract_tool DIR NAME: the one for this processor, as DIR/bin/NAME.
extract_tool() {
    extract "$1" "bin/$2_$ARCH"
    mv "$1/bin/$2_$ARCH" "$1/bin/$2"
    set_perm "$1/bin/$2" 0 0 0755
}

case "$ARCH" in
    arm | arm64) ;;
    *) stop unsupported_arch "$ARCH" ;;
esac
# Magisk runs neither boot-completed.sh nor post-mount.sh.
[ "$KSU" = true ] || [ "$APATCH" = true ] ||
    stop need_root_manager

[ "$API" -ge 35 ] ||
    say untested_android

extract "$MODPATH" module.prop common.sh config.json defaults_legacy.json post-fs-data.sh post-mount.sh \
    service.sh boot-completed.sh properties.sh hide-files.sh uninstall.sh sepolicy.rule classes.dex \
    webroot/index.html zygisk/arm64-v8a.so zygisk/armeabi-v7a.so
. "$MODPATH/common.sh"
susfs_is_available ||
    say susfs_unavailable
set_perm_recursive "$MODPATH" 0 0 0755 0644
set_perm "$MODPATH/hide-files.sh" 0 0 0755 # inotifyd runs it
extract_tool "$MODPATH" jq
extract_tool "$MODPATH" rename_symbol

# --- Configuration ---------------------------------------------------------

old_module=/data/adb/modules/$MODID
cp "$MODPATH/config.json" "$MODPATH/config_defaults.json"
if [ -f "$old_module/config.json" ]; then
    # Older versions did not keep their defaults.
    old_defaults=$old_module/config_defaults.json
    [ -f "$old_defaults" ] || old_defaults=$MODPATH/defaults_legacy.json
    [ ! -f "$old_module/config.json.invalid" ] || cp "$old_module/config.json.invalid" "$MODPATH"
    merge_config "$MODPATH" "$old_module/config.json" "$old_defaults" || {
        cp "$old_module/config.json" "$MODPATH/config.json.invalid"
        say invalid_config
    }
fi
rm -f "$MODPATH/defaults_legacy.json"

# --- What belongs to the ROM ------------------------------------------------

say finding_rom
write_rom_lists "$MODPATH" || stop packagemanager_no_answer
say hidden_packages "$(grep -c . "$MODPATH/hidden_packages.txt")"

# Copies of the resource files that zygote keeps open.
zygote_held_files | rom_files "$MODPATH/hidden_paths.txt" | refresh_aliases "$MODPATH/fd_aliases"

# --- libstagefright.so ------------------------------------------------------

# With the rules of the installed version, its copy would hide the original.  Up to
# version 4.0 the backend had loaded them together with the module.
vfs_unload "$MODID" >/dev/null 2>&1
for directory in "$old_module/libraries" "$old_module"; do
    find "$directory/system" "$directory/apex" -name libstagefright.so -type f 2>/dev/null | while IFS= read -r copy; do
        vfs_rule_del "${copy#"$directory"}" >/dev/null 2>&1
        keep_library "$copy" "$old_module" "$MODPATH" "${copy#"$directory"}"
    done
done
patch_libraries "$MODPATH"

# --- Other modules ----------------------------------------------------------

# Tricky Store reports the version of an old Android if it does not know a newer one.
dex=/data/adb/modules/tricky_store/classes.dex
if [ -f "$dex" ]; then
    extract_tool "$TMPDIR" patch_osversion
    rm -f "$TMPDIR/classes.dex"
    if "$TMPDIR/bin/patch_osversion" "$dex" --value "$(getprop ro.build.version.release)0000" \
        --output "$TMPDIR/classes.dex" >/dev/null 2>&1 && [ -f "$TMPDIR/classes.dex" ]; then
        backup "$dex" "$TMPDIR/classes.dex" && replace_file "$TMPDIR/classes.dex" "$dex"
    fi
fi

# Ordinary apps cannot see the ROM's browser any more.  If no earlier version of this module has
# disabled it, the user has, and it stays so.
browser=org.lineageos.jelly
if switched_browser_off "$old_module" && disabled_by_shell "$browser" && pm enable "$browser" >/dev/null 2>&1; then
    say browser_reenabled
fi

# --- Files of the ROM --------------------------------------------------------

say searching_files
sh "$MODPATH/hide-files.sh" --search

# An update stays off if the old version was.  That is right if the user has done so,
# but not if the module has, in service.sh.
if grep -q '^description=\[Off: ' "$old_module/module.prop" 2>/dev/null; then
    rm -f "$old_module/disable"
fi
