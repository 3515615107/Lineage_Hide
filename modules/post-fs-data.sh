#!/system/bin/sh
MODDIR=${0%/*}
. "$MODDIR/common.sh"

# Nobody has unlocked the device after its last two starts.  This module may be
# the reason, so it steps aside: Zygisk and the mounts look at this file later.
if ! count_start "$MODDIR/locked_starts"; then
    touch "$MODDIR/disable"
    log "two starts without an unlock; the module has disabled itself"
    exit 0
fi

# Runs before the metamodule mounts anything, so these are the ROM's own files.
drop_stale_libraries "$MODDIR" | while IFS= read -r line; do
    log "$line has changed (OTA?); the patched copy is no longer used. Reinstall the module to patch it again."
done

remove_old_wrappers

# Who gets unfiltered answers from system_server; see zygisk/main/cpp/server_filter.h.
visible_app_ids "$MODDIR" > "$MODDIR/visible_uids"

# The ROM's own apps get these values back; see zygisk/main/cpp/property_restore.h.
getprop | sed -nE 's/^\[(ro\.[^]]*[Ll]ineage[^]]*|ro\.build\.version\.incremental)\]: \[(.*)\]$/\1=\2/p' \
    > "$MODDIR/rom_properties"

# An OTA replaces the originals, so check the copies before zygote starts.
# boot-completed.sh hides an original only if this ran in the same boot.
if [ -s "$MODDIR/fd_aliases" ]; then
    cut -f1 "$MODDIR/fd_aliases" > "$MODDIR/.fd_originals"
    refresh_aliases "$MODDIR/fd_aliases" < "$MODDIR/.fd_originals"
    rm -f "$MODDIR/.fd_originals"
fi
remove_copies "$MODDIR/fd_aliases" "$CLEAN_COPIES"
cat /proc/sys/kernel/random/boot_id > "$MODDIR/boot_id"

# Zygisk loads the library into anonymous memory, which detectors look for.  In
# this boot it may map its code from the file instead; see
# zygisk/main/cpp/code_mapping.h.
rm -f "$MODDIR/hidden_library"
if [ ! -e /sys/module/susfs_guard_lkm ] &&
    ksu_susfs add_sus_map "$MODDIR/zygisk/arm64-v8a.so" >/dev/null 2>&1 &&
    ksu_susfs add_sus_map "$MODDIR/zygisk/armeabi-v7a.so" >/dev/null 2>&1; then
    cp "$MODDIR/boot_id" "$MODDIR/hidden_library"
fi
