#!/system/bin/sh
MODDIR=${0%/*}
. "$MODDIR/common.sh"

check_config "$MODDIR"
susfs_quiet # the service.sh of the SUSFS module switches the log on

# --- The filter in system_server --------------------------------------------

boot=$(cat "$MODDIR/boot_id" 2>/dev/null)
case "$(cat "$MODDIR/system_filter" 2>/dev/null) " in
    "off "[0-9]*" $boot "*) log "system_server did not finish a start with the filter; apps filter for themselves in this boot" ;;
    "unsupported "[0-9]*" $boot "*) log "system_server cannot filter on this version of Android; apps filter for themselves" ;;
esac

# The apps stop filtering for themselves only if an ordinary app really gets
# filtered answers, whatever the reason might be.  Every app that starts before this is
# known filters twice, so it comes first.
check_system_filter() {
    # shellcheck disable=SC2046 # numbers
    rom_facts "$MODDIR" --check $(cat "$MODDIR/visible_uids")
    case $? in
        0) cp "$MODDIR/boot_id" "$MODDIR/system_filter_checked" ;;
        1) echo no > "$MODDIR/system_filter_checked" ;;
    esac
    [ -s "$MODDIR/system_filter_checked" ] && [ "$(cat "$MODDIR/system_filter_checked")" != no ] ||
        log "the answers of system_server are not known to be filtered; apps filter for themselves"
    rm -f "$MODDIR/.errors"
}
check_system_filter < "$MODDIR/hidden_packages.txt" &

# --- Properties and package lists --------------------------------------------

# Refreshed on every boot, because an OTA can add system apps.
update_lists() {
    wait # for the check, which uses the same files
    resetprop -w sys.user.0.ce_available "false" # until the unlock
    write_rom_lists "$MODDIR" || log "PackageManager did not answer; the package lists may be outdated"
}

# The properties change before the unlock, and so before the user can open an app, with the
# lists of the last boot, unless the build or a name in the configuration is new.  Tools with
# their own list of ROMs then find nothing to do; some damage the names of other properties.
if [ -f "$MODDIR/framework_names" ] && config_list "$MODDIR" rom_names | cmp -s - "$MODDIR/names_used"; then
    . "$MODDIR/properties.sh"
    update_lists
else
    update_lists
    . "$MODDIR/properties.sh"
fi

# --- Services ---------------------------------------------------------------

hide_services 0 || log "the ROM's services stay on the list of services"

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

# After an OTA, or if NoMount or Hybrid Mount is new.
patch_libraries "$MODDIR"
exit 0
