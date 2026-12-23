#!/system/bin/sh
MODDIR=${0%/*}
. "$MODDIR/common.sh"

set_note "$MODDIR" # the module is on again

# In KernelSU, this runs before the metamodule mounts anything.
# After an OTA, boot-completed.sh patches the new ones.
drop_stale_libraries "$MODDIR" >> "$MODDIR/stale_libraries"

remove_old_wrappers

# An OTA replaces the framework, and the new one may use other parts of the ROM.
# Without this list the filter in system_server stays off for one boot, in which
# the apps filter for themselves.
build_id > "$MODDIR/framework_build"
[ "$(head -n 1 "$MODDIR/framework_names" 2>/dev/null)" = "# $(cat "$MODDIR/framework_build")" ] ||
    rm -f "$MODDIR/framework_names"

# Who gets unfiltered answers from system_server; see zygisk/main/cpp/server_filter.h.
visible_app_ids "$MODDIR" > "$MODDIR/visible_uids"

# The ROM's own apps get these values back; see zygisk/main/cpp/property_restore.h.
newline='
'
{
    rom_constants
    echo ro.build.version.incremental
} | while IFS= read -r name; do
    # A value of several lines does not fit in this list.
    value=$(getprop "$name")
    case "$value" in ''|*"$newline"*) ;; *) echo "$name=$value" ;; esac
done > "$MODDIR/rom_properties"

# An OTA replaces the originals, so check the copies before zygote starts.
# boot-completed.sh hides an original only if this ran in the same boot.
if [ -s "$MODDIR/fd_aliases" ]; then
    cut -f1 "$MODDIR/fd_aliases" > "$MODDIR/.fd_originals"
    refresh_aliases "$MODDIR/fd_aliases" < "$MODDIR/.fd_originals"
    rm -f "$MODDIR/.fd_originals"
fi
remove_copies "$MODDIR/fd_aliases" "$CLEAN_COPIES"
cat /proc/sys/kernel/random/boot_id > "$MODDIR/boot_id"
rm -f "$MODDIR/system_filter_checked"

# Zygisk loads the library into anonymous memory, which detectors look for.  In
# this boot it may map its code from the file instead; see
# zygisk/main/cpp/code_mapping.h.
rm -f "$MODDIR/hidden_library"
if [ ! -e /sys/module/susfs_guard_lkm ] && susfs_has SUS_MAP && susfs_reports_errors &&
    ksu_susfs add_sus_map "$MODDIR/zygisk/arm64-v8a.so" >/dev/null 2>&1 &&
    ksu_susfs add_sus_map "$MODDIR/zygisk/armeabi-v7a.so" >/dev/null 2>&1; then
    cp "$MODDIR/boot_id" "$MODDIR/hidden_library"
fi
