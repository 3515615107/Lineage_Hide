resetprop -w sys.user.0.ce_available "false"

# Missing attributes filled in.
resetprop -n ro.rom.version 1
resetprop -n ro.build.version.ota 1
resetprop -n ro.build.ota.versionname 1
# resetprop -n ro.build.version.opporom 1 # * OPPO/OnePlus *

resetprop -n init.svc.adb_root ""

resetprop -n "ro.boot.flash.locked" "1"
check_reset_prop() {
    local NAME=$1
    local EXPECTED=$2
    local VALUE
    VALUE=$(getprop "$NAME")
    [ "$VALUE" = "$EXPECTED" ] || resetprop -n "$NAME" "$EXPECTED"
}
contains_reset_prop() {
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
contains_reset_prop "ro.bootmode" "recovery" "unknown"

resetprop -n ro.boot.vbmeta.device_state "locked"
resetprop -n ro.boot.vbmeta.avb_version "1.4"
resetprop -n ro.boot.vbmeta.hash_alg "sha256"
resetprop -n ro.boot.vbmeta.size "4096"

model=$(getprop ro.product.model)
brand=$(getprop ro.product.brand)
name=$(getprop ro.product.name)
device=$(sed -n 's/^ro.lineage.device=//p' "/system/build.prop")
release=$(getprop ro.build.version.release)
id=$(getprop ro.build.id)
incr=$(getprop ro.build.version.incremental)
fingerprint="${brand}/${name}/${device}:${release}/${id}/${incr}:user/release-keys"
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

resetprop -n ro.product.product.device "$device"

resetprop -n ro.vendor.build.security_patch "$(getprop ro.build.version.security_patch)"

resetprop -n ro.config.ringtone "unknown"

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

find "/data/resource-cache" "/system" "/system_ext" "/vendor" "/product"* -iname "*lineage*" -o -iname '*gapps*' | while IFS= read -r line; do
    ksu_susfs add_sus_path_loop "$line"
    [ -f "$line" ] && ksu_susfs add_sus_map "$line"
done

for i in "/system/addon.d" "/data/lineageos_updates" "/data/adbroot" "/system/bin/sqlite3" "/data/storage_area" "/data/ssh" "/vendor/etc/selinux/vendor_file_contexts" "/system_ext/etc/selinux/system_ext_sepolicy.cil" "/vendor/etc/selinux/vendor_sepolicy.cil" "/vendor/etc/selinux/vendor_hwservice_contexts" "/system_ext/etc/init/init.lineage-system_ext.rc" "/system_ext/etc/permissions/AudioFX.xml" "/system_ext/etc/permissions/Updater.xml" "/apex/com.android.media/lib/libstagefright.so" "/apex/com.android.media/lib64/libstagefright.so" "/system/lib/libstagefright.so" "/system/lib64/libstagefright.so"; do
    ksu_susfs add_sus_path_loop "$i"
done

for i in "/data/adb/modules/zygisksu/lib64/libzygisk.so" "/data/adb/modules/zygisksu/lib/libzygisk.so" "${0%/*}/zygisk/arm64-v8a.so" "${0%/*}/zygisk/armeabi-v7a.so"; do
    [ -f "$i" ] && ksu_susfs add_sus_map "$i"
done
