#!/system/bin/sh
MODDIR=${0%/*}
. "$MODDIR/common.sh"

# Both wait, so they must not hold up the scripts of other modules.
sh "$MODDIR/hide-files.sh" --saved &
(
    until [ "$(getprop sys.boot_completed)" = 1 ]; do sleep 5; done
    # Without apps there is no keyboard to unlock the device with.
    if every_app_dies /system/bin/logcat -d -s lineage_hide; then
        touch "$MODDIR/disable"
        set_note "$MODDIR" "Off: no app could start / 已停用：应用无法启动"
        log "no app has survived its start; the module is off from the next restart on"
    fi
) &
