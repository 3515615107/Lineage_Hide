#!/system/bin/sh
MODDIR=${0%/*}
. "$MODDIR/common.sh"

remove_copies

# Puts back FILE if it still is the version the installer wrote.  An OTA or an
# update of the other module replaced it otherwise, and the backup is outdated.
restore() {
    local FILE="$1" BACKUP="$STATE_DIR/backup$1"
    [ -f "$BACKUP" ] && [ -f "$FILE" ] || return 1
    [ "$(sha256sum < "$FILE")" = "$(cat "$BACKUP.patched" 2>/dev/null)" ] || return 1
    replace_file "$BACKUP" "$FILE"
}

find "$STATE_DIR/backup" -name build.prop 2>/dev/null | while IFS= read -r prop; do
    prop=${prop#"$STATE_DIR/backup"}
    mp=$(df "$prop" | awk 'NR==2 {print $6}')
    /system/bin/mount -o remount,rw "$mp" 2>/dev/null || continue
    restore "$prop"
    /system/bin/mount -o remount,ro "$mp"
done
restore "/data/adb/modules/tricky_store/classes.dex"

rm -rf "$STATE_DIR"
