#!/system/bin/sh
MODDIR=${0%/*}
. "$MODDIR/common.sh"

resetprop -w sys.user.0.ce_available "false"

# --- Package lists ----------------------------------------------------------

# Refreshed on every boot, because an OTA can add system apps.
update_lists() {
    write_rom_lists "$MODDIR" || log "PackageManager did not answer; the package lists may be outdated"
}

# Tools with their own list of ROMs remove properties after the unlock, too, and some
# damage the names of others.  They find nothing to do if this module is first, so it
# uses the lists of the last boot, unless the build is another one.
if [ -f "$MODDIR/framework_names" ]; then
    . "$MODDIR/properties.sh"
    update_lists
else
    update_lists
    . "$MODDIR/properties.sh"
fi

# --- Services ---------------------------------------------------------------

boot=$(cat "$MODDIR/boot_id" 2>/dev/null)
case "$(cat "$MODDIR/system_filter" 2>/dev/null) " in
    "off "[0-9]*" $boot "*) log "system_server did not finish a start with the filter; apps filter for themselves in this boot" ;;
    "unsupported "[0-9]*" $boot "*) log "system_server cannot filter on this version of Android; apps filter for themselves" ;;
esac

# The apps stop filtering for themselves only if an ordinary app really gets
# filtered answers, whatever the reason might be.
# shellcheck disable=SC2046 # numbers
if rom_facts "$MODDIR" --check $(cat "$MODDIR/visible_uids") < "$MODDIR/hidden_packages.txt"; then
    cp "$MODDIR/boot_id" "$MODDIR/system_filter_checked"
else
    log "the answers of system_server are not known to be filtered; apps filter for themselves"
fi
rm -f "$MODDIR/.errors"

# shellcheck disable=SC2046 # names without spaces
set -- $(cat "$MODDIR/hidden_services")
[ $# -eq 0 ] || CLASSPATH="$MODDIR/classes.dex" /system/bin/app_process /system/bin \
    com.lineage_hide.module.HideServices "$@" >/dev/null 2>&1 ||
    log "the ROM's services stay on the list of services"

# --- Files ------------------------------------------------------------------

# The changes that properties.sh made also show in the ctime of these files, which
# touch cannot set.
while IFS="$(printf '\t')" read -r file time; do
    # shellcheck disable=SC2086 # seconds and nanoseconds
    ksu_susfs add_sus_kstat_statically "$file" default default default default \
        $time $time $time default default >/dev/null 2>&1
done < "$MODDIR/.edited"
rm -f "$MODDIR/.edited"

sh "$MODDIR/hide-files.sh"

# system_server starts long before this, and the module notes it there.
grep -qs "^$boot " "$MODDIR/zygisk_in_use" || {
    set_note "$MODDIR" "Zygisk is not active, so apps are not filtered / Zygisk 未启用，应用未被过滤"
    log "Zygisk has not loaded the module in this boot; apps are not filtered"
}

# An OTA or an update of the media module has replaced them.
[ ! -s "$MODDIR/stale_libraries" ] || sort -u "$MODDIR/stale_libraries" | while IFS= read -r line; do
    if ! patch_library "$MODDIR" "$MODDIR/local/bin/rename_symbol" "$line" >/dev/null 2>&1; then
        log "$line has changed, and the new version cannot be patched; it stays as it is"
    elif [ -f "$MODDIR$line" ]; then
        log "$line has changed; the new version is patched from the next restart on"
    else
        # Nothing to patch, unless the old copy is still mounted; the next boot tells.
        echo "$line"
    fi
done > "$MODDIR/.stale"
mv -f "$MODDIR/.stale" "$MODDIR/stale_libraries" 2>/dev/null
exit 0
