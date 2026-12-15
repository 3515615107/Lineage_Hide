#!/system/bin/sh

resetprop -w init.svc.bootanim "running"

MODDIR=${0%/*}
case "$MODDIR" in
    /*) ;;
    *) MODDIR=/data/adb/modules/lineage_hide ;;
esac

self=
if command -v realpath >/dev/null 2>&1; then
    self=$(realpath "/proc/$$/exe" 2>/dev/null)
fi
case "$self" in
    ''|*/sh|*/mksh|*/ash|*/bash|*/toybox|*/busybox) ;;
    *) exec "/system/bin/sh" "$0" ;;
esac

PROP_FILE="$MODDIR/system.prop"
PROP_TMP="$PROP_FILE.tmp"
: > "$PROP_TMP"

for i in "/system/build.prop" "/product/etc/build.prop" "/system_ext/etc/build.prop" "/system/system_dlkm/etc/build.prop"
do
    mp=$(df "$i" 2>/dev/null | awk 'NR==2 {print $6}')
    [ -n "$mp" ] && mount -o remount,rw "$mp" 2>/dev/null || true
    sed -i 's/userdebug/user/g' "$i" 2>/dev/null || true
    TZ=UTC touch -t 200901010000.00 "$i" 2>/dev/null || true
    restorecon "$i" 2>/dev/null || true
    [ -n "$mp" ] && mount -o remount,ro "$mp" 2>/dev/null || true
    awk '/userdebug/ { gsub(/userdebug/, "user"); print }' "$i" 2>/dev/null
done >> "$PROP_TMP"

if [ -s "$PROP_TMP" ]; then
    if mv -f "$PROP_TMP" "$PROP_FILE"; then
        # Apply the fallback now as well; system.prop is only read at boot.
        while IFS='=' read -r key value
        do
            case "$key" in
                ''|\#*) continue ;;
            esac
            resetprop -n "$key" "$value"
        done < "$PROP_FILE"
    else
        rm -f "$PROP_TMP"
    fi
else
    rm -f "$PROP_TMP" "$PROP_FILE"
fi

# Catch properties that are not present in the four build.prop files above.
resetprop | awk -F '\\[|\\]: \\[' '/userdebug/ {
    key = $2
    value = $3
    sub(/\]$/, "", value)
    gsub(/userdebug/, "user", value)
    system("exec resetprop -n \"" key "\" \"" value "\"")
}'

resetprop -w sys.boot_completed 0

pm disable "org.lineageos.jelly" >/dev/null 2>&1 || true

PKG_FILE="$MODDIR/system_packages.txt"
PKG_TMP="$PKG_FILE.tmp"
n=0
while [ "$n" -lt 30 ]
do
    pm list packages -s 2>/dev/null | sed 's/^package://' | sort -u > "$PKG_TMP"
    [ -s "$PKG_TMP" ] && break
    n=$((n + 1))
    sleep 1
done
if [ -s "$PKG_TMP" ]; then
    mv -f "$PKG_TMP" "$PKG_FILE" || rm -f "$PKG_TMP"
else
    rm -f "$PKG_TMP"
fi

resetprop -w sys.user.0.ce_available "false"
until [ -d "/sdcard/Android" ]
do
    sleep 1
done

resetprop -n "ro.boot.flash.locked" "1"
check_reset_prop() {
    local NAME=$1
    local EXPECTED=$2
    local VALUE
    VALUE=$(resetprop "$NAME")
    [ -z "$VALUE" ] || [ "$VALUE" = "$EXPECTED" ] || resetprop -n "$NAME" "$EXPECTED"
}
contains_reset_prop() {
    local NAME=$1
    local CONTAINS=$2
    local NEWVAL=$3
    case "$(resetprop "$NAME")" in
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

resetprop -n init.svc.adb_root ""

resetprop -n ro.config.ringtone "unknown"

resetprop | awk -F '\\[|\\]: \\[|\\]' '/[Ll]ineage/ {
    key = $2
    value = $3
    if (key ~ /[Ll]ineage/) {
        system("exec resetprop -d \"" key "\"")
    } else if (value ~ /[Ll]ineage/) {
        gsub(/[Ll]ineage_?/, "", value)
        system("exec resetprop -n \"" key "\" \"" value "\"")
    }
}'

if [ -e "/sys/module/susfs_guard_lkm" ]; then
    ksu_susfs() {
        case "$1" in
            "add_sus_path_loop")
                [ -n "$2" ] || return 0
                [ -e "$2" ] || echo "add $2" > "/proc/susfs_path"
                find "$2" -print 2>/dev/null | while IFS= read -r p
                do
                    echo "add $p" > "/proc/susfs_path"
                done
                ;;
            "add_sus_path")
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
fi

SUSFS=0
if command -v ksu_susfs >/dev/null 2>&1 || [ -e "/sys/module/susfs_guard_lkm" ]; then
    SUSFS=1
fi

sus_path() {
    ksu_susfs add_sus_path_loop "$1" >/dev/null 2>&1 && return 0
    ksu_susfs add_sus_path "$1" >/dev/null 2>&1 || true
}

if [ "$SUSFS" = 1 ]; then
    ksu_susfs hide_sus_mnts_for_non_su_procs 1 >/dev/null 2>&1 || true
    ksu_susfs enable_avc_log_spoofing 1 >/dev/null 2>&1 || true

    find "/data/resource-cache" "/system" "/vendor" "/system_ext" "/product" \
        \( -iname "*lineage*" -o -iname "*gapps*" \) 2>/dev/null | while IFS= read -r line
    do
        sus_path "$line"
        [ -f "$line" ] && ksu_susfs add_sus_map "$line" >/dev/null 2>&1 || true
    done

    # Intentionally NOT registered: /system/lib64/libstagefright.so.
    # Hiding this core media library breaks streaming media and can make
    # apps such as Termux:X11 unusable.  Newer SUSFS provides
    # sus_path_uid_filter, but the module keeps this library visible to all
    # UIDs instead of relying on per-UID exclusions.
    for path in \
        "/system/addon.d" \
        "/data/lineageos_updates" \
        "/data/adbroot" \
        "/system/bin/sqlite3" \
        "/data/storage_area" \
        "/data/ssh" \
        "/vendor/etc/selinux/vendor_file_contexts" \
        "/system_ext/etc/selinux/system_ext_sepolicy.cil" \
        "/vendor/etc/selinux/vendor_sepolicy.cil" \
        "/vendor/etc/selinux/vendor_hwservice_contexts" \
        "/system_ext/etc/init/init.lineage-system_ext.rc" \
        "/system_ext/etc/permissions/AudioFX.xml" \
        "/system_ext/etc/permissions/Updater.xml"
    do
        sus_path "$path"
    done

    if [ -f "/data/adb/modules/zygisksu/lib64/libzygisk.so" ]; then
        ksu_susfs add_sus_map "/data/adb/modules/zygisksu/lib64/libzygisk.so" >/dev/null 2>&1 || true
    fi
    if [ -f "$MODDIR/zygisk/arm64-v8a.so" ]; then
        ksu_susfs add_sus_map "$MODDIR/zygisk/arm64-v8a.so" >/dev/null 2>&1 || true
    fi
fi
