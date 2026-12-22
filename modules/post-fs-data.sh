#!/system/bin/sh
MODDIR=${0%/*}
. "$MODDIR/common.sh"

set_note "$MODDIR" # the module is on again

# Runs before the metamodule mounts anything, so these are the ROM's own files.
# After an OTA, boot-completed.sh patches the new ones.
drop_stale_libraries "$MODDIR" >> "$MODDIR/stale_libraries"

remove_old_wrappers

# An OTA replaces the framework, and the new one may use other parts of the ROM.
# Without this list the filter in system_server stays off for one boot, in which
# the apps filter for themselves.
framework_id > "$MODDIR/framework_id"
[ "$(head -n 1 "$MODDIR/framework_names" 2>/dev/null)" = "# $(cat "$MODDIR/framework_id")" ] ||
    rm -f "$MODDIR/framework_names"

# Who gets unfiltered answers from system_server; see zygisk/main/cpp/server_filter.h.
visible_app_ids "$MODDIR" > "$MODDIR/visible_uids"

# The ROM's own apps get these values back; see zygisk/main/cpp/property_restore.h.
getprop | awk -v pattern="$(rom_name_pattern)" '
    match($0, /^\[ro\.[^]]*\]: \[/) {
        name = substr($0, 2, RLENGTH - 5)
        if (tolower(name) ~ pattern || name == "ro.build.version.incremental")
            print name "=" substr($0, RLENGTH + 1, length($0) - RLENGTH - 1)
    }' > "$MODDIR/rom_properties"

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
if [ ! -e /sys/module/susfs_guard_lkm ] &&
    ksu_susfs add_sus_map "$MODDIR/zygisk/arm64-v8a.so" >/dev/null 2>&1 &&
    ksu_susfs add_sus_map "$MODDIR/zygisk/armeabi-v7a.so" >/dev/null 2>&1; then
    cp "$MODDIR/boot_id" "$MODDIR/hidden_library"
fi
