#!/system/bin/sh
MODDIR=${0%/*}
. "$MODDIR/common.sh"

remove_copies
remove_old_files

find "$STATE_DIR/backup" -type f ! -name '*.patched' 2>/dev/null | while IFS= read -r file; do
    file=${file#"$STATE_DIR/backup"}
    if is_patched "$file"; then
        # Test versions of 4.0 have changed build.prop where the partitions were writable.
        mount_point=
        case "$file" in /data/*) ;; *) mount_point=$(df "$file" | awk 'NR == 2 { print $6 }') ;; esac
        [ -z "$mount_point" ] || /system/bin/mount -o remount,rw "$mount_point" 2>/dev/null || continue
        restore "$file" && restored=1 || restored=
        [ -z "$mount_point" ] || /system/bin/mount -o remount,ro "$mount_point"
        [ -n "$restored" ] || continue
    fi
    rm -f "$STATE_DIR/backup$file" "$STATE_DIR/backup$file.patched"
done
# An original that could not be put back stays there.
find "$STATE_DIR" -mindepth 1 -maxdepth 1 ! -name backup -exec rm -rf {} +
find "$STATE_DIR" -depth -type d -exec rmdir {} + 2>/dev/null
exit 0
