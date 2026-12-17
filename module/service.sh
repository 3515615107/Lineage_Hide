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

# Scrub matching runtime properties without constructing shell commands from
# property values (avoids quoting/injection issues with unusual ROM values).
scrub_props() {
    mode=$1
    resetprop 2>/dev/null | while IFS= read -r line; do
        case "$line" in
            \[*\]:\ \[*\]) ;;
            *) continue ;;
        esac
        key=${line#\[}
        key=${key%%\]: \[*}
        value=${line#*\]: \[}
        value=${value%\]}
        if [ "$mode" = "userdebug" ]; then
            case "$value" in
                *userdebug*)
                    new_value=$(printf '%s' "$value" | sed 's/userdebug/user/g')
                    resetprop -n "$key" "$new_value"
                    ;;
            esac
        else
            case "$key" in
                *[Ll]ineage*)
                    resetprop -d "$key"
                    continue
                    ;;
            esac
            case "$value" in
                *[Ll]ineage*)
                    new_value=$(printf '%s' "$value" | sed 's/[Ll]ineage_//g; s/[Ll]ineage//g')
                    resetprop -n "$key" "$new_value"
                    ;;
            esac
        fi
    done
}

# Catch properties that were not covered by the installer's build.prop rewrite.
scrub_props userdebug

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
    if mv -f "$PKG_TMP" "$PKG_FILE"; then
        chmod 0644 "$PKG_FILE" 2>/dev/null || true
    else
        rm -f "$PKG_TMP"
    fi
else
    rm -f "$PKG_TMP"
fi

resetprop -w sys.user.0.ce_available "false"
wait_retries=0
while [ ! -d "/sdcard/Android" ] && [ "$wait_retries" -lt 60 ]
do
    sleep 1
    wait_retries=$((wait_retries + 1))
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

scrub_props lineage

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
                [ -n "$2" ] || return 0
                echo "add $2" > "/proc/susfs_path"
                ;;
            "add_sus_map")
                [ -n "$2" ] || return 0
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

    # Intentionally NOT registered: /system/lib64/libstagefright.so and
    # /system/lib/libstagefright.so.  Hiding this core media library breaks
    # streaming media and can make apps such as Termux:X11 unusable.  Newer
    # SUSFS provides sus_path_uid_filter, but the module keeps this library
    # visible to all UIDs instead of relying on per-UID exclusions.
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

    for path in \
        "/data/adb/modules/zygisksu/lib64/libzygisk.so" \
        "/data/adb/modules/zygisksu/lib/libzygisk.so" \
        "$MODDIR/zygisk/arm64-v8a.so" \
        "$MODDIR/zygisk/armeabi-v7a.so"
    do
        [ -f "$path" ] || continue
        ksu_susfs add_sus_map "$path" >/dev/null 2>&1 || true
    done
fi
