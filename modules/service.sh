#!/system/bin/sh
MODDIR=${0%/*}
. "$MODDIR/common.sh"

# All of them wait, so they must not hold up the scripts of other modules.
sh "$MODDIR/hide-files.sh" --saved &
# boot-completed.sh does this once more, for services that are new or late.
hide_services 20 &
(
    starts=$MODDIR/.app_starts
    /system/bin/logcat -s lineage_hide -e 'enabled uid=' > "$starts" 2>/dev/null &
    reader=$!
    until [ "$(getprop sys.boot_completed)" = 1 ]; do sleep 5; done
    # Without apps there is no keyboard to unlock the device with.
    if every_app_dies "$starts" /system/bin/logcat -d -b crash; then
        touch "$MODDIR/disable"
        set_note "$MODDIR" "$(locale_string note_disabled_no_app)"
        log "no app has survived its start; the module is off from the next restart on"
    fi
    kill "$reader" 2>/dev/null
    rm -f "$starts"
) &
