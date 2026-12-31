#!/system/bin/sh
MODDIR=${0%/*}
MODID=${MODDIR##*/}
CONFIG=$MODDIR/config.json
JQ=$MODDIR/bin/jq
"$MODDIR/bin/AndKittyInjector" --pid "$(pidof system_server)" --timeout 3000 --libs "/data/$MODID/system/lib64/libsystem_server.so"
resetprop -w sys.user.0.ce_available false
resetprop -d init.svc.adb_root
resetprop -c --force
. "$MODDIR/bin/ksu_susfs"
"$JQ" -r '(.susfs_find_roots // [])[]' "$CONFIG" | while IFS= read -r root; do
    "$JQ" -r '(.susfs_find_patterns // [])[]' "$CONFIG" | while IFS= read -r pattern; do
        find "$root" -iname "$pattern"
    done
done | sort -u | while IFS= read -r line; do
    ksu_susfs add_sus_path_loop "$line"
    [ -f "$line" ] && ksu_susfs add_sus_map "$line"
done
"$JQ" -r '(.susfs_hide_paths // [])[]' "$CONFIG" | while IFS= read -r path; do
    ksu_susfs add_sus_path_loop "$path"
done
