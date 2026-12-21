#!/system/bin/sh
MODDIR=${0%/*}
CONFIG=$MODDIR/config.json
JQ=$MODDIR/local/bin/jq

sync_prop() {
    [ "$(getprop "$1")" = "$2" ] || resetprop -n "$1" "$2"
}

sync_props() {
    while [ "$#" -ge 2 ]; do
        sync_prop "$1" "$2"
        shift 2
    done
}

contains_prop() {
    case "$(getprop "$1")" in
        *"$2"*) resetprop -n "$1" "$3" ;;
    esac
}

if [ "${1:-}" != --susfs-only ]; then
    resetprop -w sys.user.0.ce_available false

    pm list packages -s | sed 's/^package://' | sort -u |
        "$JQ" -Rs --slurpfile cfg "$CONFIG" \
            '. as $raw | $cfg[0] | .system_packages = ($raw | split("\n") | map(select(length > 0)))' \
            > "$CONFIG.tmp" &&
        mv "$CONFIG.tmp" "$CONFIG"
    rm -f "$CONFIG.tmp"

    sync_props \
        ro.boot.verifiedbootstate green \
        ro.debuggable 0 \
        ro.force.debuggable 0 \
        ro.secure 1 \
        ro.adb.secure 1 \
        ro.build.type user \
        ro.build.tags release-keys \
        init.svc.adb_root "" \
        ro.boot.flash.locked 1 \
        ro.config.ringtone unknown \
        ro.boot.vbmeta.device_state locked \
        ro.boot.vbmeta.avb_version 1.4 \
        ro.boot.vbmeta.hash_alg sha256 \
        ro.boot.vbmeta.size 4096

    contains_prop ro.bootmode recovery unknown

    getprop | awk -F '\\[|\\]: \\[|\\]' '/[Ll]ineage/ {
        key = $2
        value = $3
        if (key ~ /[Ll]ineage/) {
            system("exec resetprop -d \"" key "\"")
        } else if (value ~ /[Ll]ineage/) {
            gsub(/[Ll]ineage_?/, "", value)
            system("exec resetprop -n \"" key "\" \"" value "\"")
        }
    }'
fi

if [ -e /sys/module/susfs_guard_lkm ]; then
    ksu_susfs() {
        case "$1" in
            add_sus_path*) printf 'add %s\n' "$2" > /proc/susfs_path ;;
            add_sus_map) printf 'add %s\n' "$2" > /proc/susfs_map ;;
            *) command ksu_susfs "$@" ;;
        esac
    }
elif [ -x /data/adb/ksu/bin/ksu_susfs ]; then
    ksu_susfs() { /data/adb/ksu/bin/ksu_susfs "$@"; }
else
    ksu_susfs() { command ksu_susfs "$@"; }
fi

susfs_roots=$("$JQ" -r '.susfs_find_roots[]' "$CONFIG")
susfs_patterns=$("$JQ" -r '.susfs_find_patterns[]' "$CONFIG")
printf '%s\n' "$susfs_roots" | while IFS= read -r root; do
    [ -e "$root" ] || continue
    printf '%s\n' "$susfs_patterns" | while IFS= read -r pattern; do
        find "$root" -iname "$pattern" 2>/dev/null
    done
done | sort -u | while IFS= read -r line; do
    ksu_susfs add_sus_path_loop "$line"
    [ -f "$line" ] && ksu_susfs add_sus_map "$line"
done

"$JQ" -r '.susfs_hide_paths[]' "$CONFIG" | while IFS= read -r path; do
    ksu_susfs add_sus_path_loop "$path"
done

find_zygisk() {
    _pid=$(pidof "$1" 2>/dev/null)
    [ -n "$_pid" ] || return 0
    awk '$6 ~ /\/libzygisk\.so$/ && !seen[$6]++ {print $6}' "/proc/$_pid/maps" 2>/dev/null
}

{
    find_zygisk zygote
    find_zygisk zygote64
    find "$MODDIR/zygisk" -type f
} | while IFS= read -r path; do
    ksu_susfs add_sus_map "$path"
done
