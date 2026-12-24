#!/system/bin/sh
MODDIR=${0%/*}
CONFIG=$MODDIR/config.json
JQ=$MODDIR/bin/jq
pm list packages -s | sed 's/^package://' | sort -u | "$JQ" -Rs --slurpfile cfg "$CONFIG" '. as $raw | $cfg[0] | .system_packages = ($raw | split("\n") | map(select(length > 0)))' > "$CONFIG.tmp"
mv "$CONFIG.tmp" "$CONFIG"
resetprop -w sys.user.0.ce_available false
sync_prop() {
    [ "$(getprop "$1")" = "$2" ] || resetprop -n "$1" "$2"
}
contains_prop() {
    case "$(getprop "$1")" in
        *"$2"*) resetprop -n "$1" "$3" ;;
    esac
}
"$JQ" -r '(.sync_props // {}) | to_entries[] | [.key, (.value // "")] | @tsv' "$CONFIG" | while IFS=$'\t' read -r prop val; do
    sync_prop "$prop" "$val"
done
"$JQ" -r '(.contains_props // {}) | to_entries[] | [.key, (.value[0] // ""), (.value[1] // "")] | @tsv' "$CONFIG" | while IFS=$'\t' read -r prop match newval; do
    contains_prop "$prop" "$match" "$newval"
done
if "$JQ" -e '.prop_fix_switch == true' "$CONFIG"; then
    release=$(getprop ro.build.version.release)
    model=$(getprop ro.product.model)
    brand=$(getprop ro.product.brand)
    name=$(getprop ro.product.name)
    device=$(getprop ro.product.device)
    build_id=$(getprop ro.build.id)
    incremental=$(getprop ro.build.version.incremental)
    security_patch=$(getprop ro.build.version.security_patch)
    fingerprint="$brand/$name/$device:$release/$build_id/$incremental:user/release-keys"
    description="$(sed -n 's/^ro.lineage.device=//p' "/system/build.prop")-user $release $build_id $incremental release-keys"
    getprop | awk -F '[][]' '$4 ~ /userdebug/ { print $2 }' | while read -r prop; do
        value=$(getprop "$prop")
        resetprop -n "$prop" "$(printf '%s' "$value" | sed 's/userdebug/user/g')"
    done
    getprop | awk -F '[][]' '$2 ~ /^ro\.product\.[^.]+\.model$/ { print $2 }' | while read -r prop; do
        resetprop -n "$prop" "$model"
    done
    getprop | awk -F '[][]' '$2 ~ /\.build\.fingerprint$/ { print $2 }' | while read -r prop; do
        resetprop -n "$prop" "$fingerprint"
    done
    resetprop -n ro.build.description "$description"
    resetprop -n ro.vendor.build.security_patch "$(getprop ro.build.version.security_patch)"
fi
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
resetprop -c --force
. "$MODDIR/bin/ksu_susfs"
ksu_susfs set_sus_path_uid_filter "$("$JQ" -r '((.exclude_packages // []) | join(","))' "$CONFIG")"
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
zygisk_map() {
    for pid in $(pidof zygote zygote64); do
        awk '$6 ~ /\/libzygisk\.so$/ && !seen[$6]++ { print $6 }' "/proc/$pid/maps"
    done
}
{
    # A 64-bit-only device has no process called zygote, and not every Zygisk
    # leaves its library in these maps, so do not wait forever.
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        libraries=$(zygisk_map | sort -u)
        [ -z "$libraries" ] || break
        sleep 1
    done
    [ -z "$libraries" ] || echo "$libraries"
    find "$MODDIR/zygisk" -type f
} | while IFS= read -r path; do
    ksu_susfs add_sus_map "$path"
done
