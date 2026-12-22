#!/system/bin/sh
MODDIR=${0%/*}
. "$MODDIR/common.sh"

index_time= # set by properties.sh
resetprop -w sys.user.0.ce_available "false"
rm -f "$MODDIR/locked_starts" # see post-fs-data.sh

# --- Package lists ----------------------------------------------------------

# Refreshed on every boot, because an OTA can add system apps.
write_package_lists "$MODDIR" || log "PackageManager did not answer; the package lists may be outdated"

. "$MODDIR/properties.sh"

# --- Services ---------------------------------------------------------------

boot=$(cat "$MODDIR/boot_id" 2>/dev/null)
case "$(cat "$MODDIR/system_filter" 2>/dev/null) " in
    "off "[0-9]*" $boot "*) log "system_server did not finish a start with the filter; apps filter for themselves in this boot" ;;
    "unsupported "[0-9]*" $boot "*) log "system_server cannot filter on this version of Android; apps filter for themselves" ;;
esac

# shellcheck disable=SC2046 # names without spaces
set -- $(/system/bin/service list 2>/dev/null | rom_services)
[ $# -eq 0 ] || CLASSPATH="$MODDIR/classes.dex" /system/bin/app_process /system/bin \
    com.lineage_hide.module.HideServices "$@" >/dev/null 2>&1 ||
    log "the ROM's services stay on the list of services"

# --- Files ------------------------------------------------------------------

# The change of the index also shows in its ctime, which touch cannot set.
if [ -n "$index_time" ]; then
    # shellcheck disable=SC2086 # seconds and nanoseconds
    ksu_susfs add_sus_kstat_statically "$INDEX" default default default default \
        $index_time $index_time $index_time default default >/dev/null
fi

sh "$MODDIR/hide-files.sh"

# An OTA or an update of the media module has replaced them.
[ ! -s "$MODDIR/stale_libraries" ] || sort -u "$MODDIR/stale_libraries" | while IFS= read -r line; do
    if patch_library "$MODDIR" "$MODDIR/local/bin/rename_symbol" "$line" >/dev/null 2>&1; then
        log "$line has changed; the new version is patched from the next restart on"
    else
        log "$line has changed, and the new version cannot be patched; it stays as it is"
    fi
done
rm -f "$MODDIR/stale_libraries"
exit 0
