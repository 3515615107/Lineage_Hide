#!/system/bin/sh
MODDIR=${0%/*}
. "$MODDIR/common.sh"

set_note "$MODDIR" # the module is on again

remove_old_files

# An OTA replaces the framework, and the new one may use other parts of the ROM.
# Without this list the filter in system_server stays off for one boot, in which
# the apps filter for themselves.
build_id > "$MODDIR/framework_build"
[ "$(head -n 1 "$MODDIR/framework_names" 2>/dev/null)" = "# $(cat "$MODDIR/framework_build")" ] ||
    rm -f "$MODDIR/framework_names"

system_overlays < /proc/self/mountinfo > "$MODDIR/system_overlays"

# Who gets unfiltered answers from system_server; see zygisk/main/cpp/server_filter.h.
write_visible_packages "$MODDIR"
visible_app_ids "$MODDIR" > "$MODDIR/visible_uids"

# Some apps of the system get these values back; see zygisk/main/cpp/property_restore.h.
newline='
'
{
    rom_constants
    echo ro.build.version.incremental
    echo ro.config.ringtone
} | while IFS= read -r name; do
    # A value of several lines does not fit in this list.
    value=$(getprop "$name")
    case "$value" in ''|*"$newline"*) ;; *) echo "$name=$value" ;; esac
done > "$MODDIR/rom_properties"

# Zygote reads the name of the product now, for Build.PRODUCT in every app, also in those
# that Zygisk leaves out.  The rest waits for properties.sh: with the fingerprint and the
# incremental, for example, Android notices an OTA.
prefix=$(rom_product_prefix)
[ -z "$prefix" ] || rename_product '^ro[.]product[.](.*[.])?name(_for_attestation)?$' "$prefix" "$(rom_device)"

# An OTA replaces the originals, so check the copies before zygote starts.
# boot-completed.sh hides an original only if this ran in the same boot.
if [ -s "$MODDIR/fd_aliases" ]; then
    cut -f1 "$MODDIR/fd_aliases" > "$MODDIR/.fd_originals"
    refresh_aliases "$MODDIR/fd_aliases" < "$MODDIR/.fd_originals"
    rm -f "$MODDIR/.fd_originals"
fi
remove_copies "$MODDIR/fd_aliases" "$CLEAN_COPIES"
# Before Android 15, App Zygotes may not open the aliases; see zygisk/main/cpp/fd_alias.h.
rm -f "$MODDIR/app_zygote_aliases"
if policy_allows app_zygote resourcecache_data_file dir search &&
    policy_allows app_zygote resourcecache_data_file file getattr open read; then
    : > "$MODDIR/app_zygote_aliases"
fi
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
