resetprop -w sys.user.0.ce_available "false"

MODDIR=${0%/*}
CONFIG="$MODDIR/config.json"
JQ="$MODDIR/local/bin/jq"

pm list packages -s | sed 's/^package://' | sort -u |
    "$JQ" -Rs --slurpfile cfg "$CONFIG" \
        '. as $raw | $cfg[0] | .system_packages = ($raw | split("\n") | map(select(length > 0)))' \
        > "$MODDIR/config.json.tmp" &&
    mv "$MODDIR/config.json.tmp" "$CONFIG"
rm -f "$MODDIR/config.json.tmp"

check_reset_prop() {
    [ $# -ne 2 ] && return 1
    local NAME=$1
    local EXPECTED=$2
    local VALUE
    VALUE=$(getprop "$NAME")
    [ "$VALUE" = "$EXPECTED" ] || resetprop -n "$NAME" "$EXPECTED"
}

contains_reset_prop() {
    [ $# -ne 3 ] && return 1
    local NAME=$1
    local CONTAINS=$2
    local NEWVAL=$3
    case "$(getprop "$NAME")" in
        *"$CONTAINS"*) resetprop -n "$NAME" "$NEWVAL" ;;
    esac
}

check_reset_prop "ro.boot.verifiedbootstate" "green"
check_reset_prop "ro.debuggable" "0"
check_reset_prop "ro.force.debuggable" "0"
check_reset_prop "ro.secure" "1"
check_reset_prop "ro.adb.secure" "1"
check_reset_prop "ro.build.type" "user"
check_reset_prop "ro.build.tags" "release-keys"
check_reset_prop "init.svc.adb_root" ""
check_reset_prop "ro.boot.flash.locked" "1"
check_reset_prop "ro.config.ringtone" "unknown"

contains_reset_prop "ro.bootmode" "recovery" "unknown"

check_reset_prop "ro.boot.vbmeta.device_state" "locked"
check_reset_prop "ro.boot.vbmeta.avb_version" "1.4"
check_reset_prop "ro.boot.vbmeta.hash_alg" "sha256"
check_reset_prop "ro.boot.vbmeta.size" "4096"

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

[ -e "/sys/module/susfs_guard_lkm" ] && ksu_susfs() {
    case "$1" in
        "add_sus_path"*)
            echo "add $2" > "/proc/susfs_path"
        ;;
        "add_sus_map")
            echo "add $2" > "/proc/susfs_map"
        ;;
        *)
            command ksu_susfs "$@"
        ;;
    esac
}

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

"$JQ" -r '.susfs_hide_paths[]' "$CONFIG" | while IFS= read -r i; do
    ksu_susfs add_sus_path_loop "$i"
done

find_zygisk() {
    awk '$6 ~ /\/libzygisk\.so$/ && !seen[$6]++ {print $6}' \
    "/proc/$(pidof "$1")/maps"
}

{
    find_zygisk zygote
    find_zygisk zygote64
    find "$MODDIR/zygisk" -type f
} | while IFS= read -r line; do
    ksu_susfs add_sus_map "$line"
done
