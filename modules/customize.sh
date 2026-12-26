#!/system/bin/sh
SKIPUNZIP=1
PATH="/system/bin:$PATH"
trap 'sleep 0.618' EXIT

LOCALE=$(getprop persist.sys.locale)
case "${LOCALE:-$(getprop ro.product.locale)}" in
    zh*) say() { ui_print "$2"; } ;;
    *) say() { ui_print "$1"; } ;;
esac

stop() {
    say "$@"
    abort
}

# extract DIR ENTRY...
extract() {
    local DIR="$1" ENTRY
    shift
    unzip -qo "$ZIPFILE" "$@" -d "$DIR" >/dev/null
    for ENTRY in "$@"; do
        [ -f "$DIR/$ENTRY" ] || stop "! Missing file in ZIP: $ENTRY" "! ZIP 中缺少文件：$ENTRY"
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
    *) stop "! Unsupported architecture: $ARCH" "! 不支持的架构：$ARCH" ;;
esac
# Magisk runs neither boot-completed.sh nor post-mount.sh.
[ "$KSU" = true ] || [ "$APATCH" = true ] ||
    stop "! This module needs KernelSU or APatch, or one of their forks." "! 此模块需要 KernelSU、APatch 或其分支。"

[ "$API" -ge 35 ] ||
    say "W The module is untested on versions before Android 15." "W 此模块未在 Android 15 之前的版本上测试。"

extract "$MODPATH" module.prop common.sh config.json defaults_legacy.json post-fs-data.sh post-mount.sh \
    service.sh boot-completed.sh properties.sh hide-files.sh uninstall.sh sepolicy.rule classes.dex \
    webroot/index.html zygisk/arm64-v8a.so zygisk/armeabi-v7a.so
. "$MODPATH/common.sh"
susfs_is_available ||
    say "W SUSFS does not answer, so the ROM's files stay visible.  Does the kernel include it, and is the module of SUSFS installed, which brings the tool ksu_susfs?" \
        "W SUSFS 无响应，ROM 文件将保持可见。请确认内核已集成 SUSFS，并已安装提供 ksu_susfs 工具的 SUSFS 模块。"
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
        say "W The configuration of the installed version is not valid. It is kept as config.json.invalid, and the defaults apply." \
            "W 已安装版本的配置无效，已保留为 config.json.invalid，并使用默认配置。"
    }
fi
rm -f "$MODPATH/defaults_legacy.json"

# --- What belongs to the ROM ------------------------------------------------

say "* Finding out what belongs to the ROM." "* 正在识别属于 ROM 的内容。"
write_rom_lists "$MODPATH" || stop "! PackageManager does not answer." "! PackageManager 无响应。"
say "* Packages hidden from apps: $(grep -c . "$MODPATH/hidden_packages.txt").  To let an app see them, exclude it in the WebUI and reboot." \
    "* 对应用隐藏的软件包：$(grep -c . "$MODPATH/hidden_packages.txt")。如需让某个应用可见，请在 WebUI 中将其排除并重启手机。"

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
    say "* The browser of LineageOS is on again.  An earlier version of this module had switched it off." \
        "* 已重新启用 LineageOS 浏览器；此前由本模块的旧版本停用。"
fi

# --- Files of the ROM --------------------------------------------------------

say "* Searching for the ROM's files." "* 正在搜索 ROM 文件。"
sh "$MODPATH/hide-files.sh" --search

# An update stays off if the old version was.  That is right if the user has done so,
# but not if the module has, in service.sh.
if grep -q '^description=\[Off: ' "$old_module/module.prop" 2>/dev/null; then
    rm -f "$old_module/disable"
fi
