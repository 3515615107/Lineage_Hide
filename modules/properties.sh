# shellcheck shell=dash
# Gives the system properties the values of a stock build.  Part of
# boot-completed.sh.  Sets index_time if the property index has changed.

PROPS=$(getprop)
has_prop() {
    case "$PROPS" in
        *"[$1]: ["*) return 0 ;;
    esac
    return 1
}
# Writing a property leaves traces in its area, so only write real changes.
set_prop() {
    [ "$(getprop "$1")" = "$2" ] || resetprop -n "$1" "$2"
}
# Changes a property that exists; stock builds may not define it at all.
fix_prop() {
    has_prop "$1" && set_prop "$1" "$2"
}
# Supplies a value the bootloader omits when unlocked; a real one wins.
fill_prop() {
    [ -n "$(getprop "$1")" ] || resetprop -n "$1" "$2"
}
props_matching() {
    getprop | awk -F '[][]' -v pattern="$1" '$2 ~ pattern { print $2 }'
}

# These exist on OPLUS builds only; anywhere else they would stand out.
case "$(getprop ro.product.manufacturer | tr '[:upper:]' '[:lower:]')" in
    oneplus|oppo|realme)
        fill_prop ro.rom.version 1
        fill_prop ro.build.version.ota 1
        fill_prop ro.build.ota.versionname 1
        # fill_prop ro.build.version.opporom 1
    ;;
esac

set_prop ro.boot.flash.locked 1
set_prop ro.boot.verifiedbootstate green
set_prop ro.boot.vbmeta.device_state locked
fill_prop ro.boot.vbmeta.avb_version 1.4
fill_prop ro.boot.vbmeta.hash_alg sha256
fill_prop ro.boot.vbmeta.size 4096
fix_prop ro.debuggable 0
fix_prop ro.force.debuggable 0
fix_prop ro.secure 1
fix_prop ro.adb.secure 1
fix_prop ro.build.type user
fix_prop ro.build.tags release-keys
case "$(getprop ro.bootmode)" in
    *recovery*) set_prop ro.bootmode unknown ;;
esac

getprop | awk -F '[][]' '$4 ~ /userdebug|test-keys|dev-keys/ { print $2 }' | while read -r prop; do
    set_prop "$prop" "$(getprop "$prop" |
        sed -E 's/userdebug/user/g; s/(test|dev)-keys/release-keys/g')"
done

model=$(getprop ro.product.model)
device=$(sed -n 's/^ro.lineage.device=//p' "/system/build.prop")
[ -n "$device" ] || device=$(getprop ro.lineage.device)
[ -n "$device" ] || device=$(getprop ro.product.device)
release=$(getprop ro.build.version.release)
id=$(getprop ro.build.id)
incremental=$(getprop ro.build.version.incremental)
fingerprint=$(
    for partition in "" vendor. odm. product. system_ext. system. bootimage.; do
        getprop "ro.${partition}build.fingerprint"
    done | choose_fingerprint "$(generate_fingerprint "$(getprop ro.product.brand)" \
        "$(getprop ro.product.name)" "$device" "$release" "$id" "$incremental")"
)

props_matching '^ro[.]product[.][^.]+[.]model$' | while read -r prop; do
    [ "$(getprop "$prop")" = "mainline" ] || set_prop "$prop" "$model"
done
props_matching '[.]build[.]fingerprint$' | while read -r prop; do
    set_prop "$prop" "$fingerprint"
done

# On a stock build the fingerprint embeds the build id and incremental.  The
# ROM's own values differ from the certified fingerprint it ships.  system_server
# read these long ago; they must not change earlier, because LineageOS uses the
# incremental to notice an OTA.
build=${fingerprint#*:}
if [ "${build%%/*}" = "$release" ]; then
    build=${build#*/}
    build=${build%%:*}
    stock_id=${build%%/*}
    stock_incremental=${build#*/}
    props_matching '^ro[.](.*[.])?build[.](display[.])?id$' | while read -r prop; do
        [ "$(getprop "$prop")" != "$id" ] || set_prop "$prop" "$stock_id"
    done
    props_matching '^ro[.](.*[.])?build[.]version[.]incremental$' | while read -r prop; do
        [ "$(getprop "$prop")" != "$incremental" ] || set_prop "$prop" "$stock_incremental"
    done
fi

fix_prop ro.build.description "$(describe_build "$fingerprint")"
fix_prop ro.product.product.device "$device"
fix_prop ro.vendor.build.security_patch "$(getprop ro.build.version.security_patch)"
fix_prop ro.config.ringtone "unknown"

# Values can hold any character, so they must not become part of a command.
getprop | awk -F '[][]' '$2 !~ /[Ll]ineage/ && /: \[.*[Ll]ineage/ { print $2 }' | while IFS= read -r prop; do
    set_prop "$prop" "$(getprop "$prop" | sed 's/[Ll]ineage_\{0,1\}//g')"
done
removed=$(props_matching '[Ll]ineage|^init[.]svc[.]adb_root$')
for prop in $removed; do resetprop -d "$prop"; done
# A deleted entry leaves a gap that no stock device has.  Rebuilding an area
# moves its entries, and processes keep pointers to them, so only an area without
# other entries is rebuilt.  Tools without this option print their usage and
# change nothing.
for prop in $removed; do
    getprop -Z | grep -qF "]: [$(getprop -Z "$prop")]" || resetprop -Z -c "$prop" >/dev/null 2>&1
done

# What is left is the index that maps names to SELinux types.
PROPERTIES=/dev/__properties__
INDEX="$PROPERTIES/property_info"
if [ -z "$(props_matching '[Ll]ineage')" ] && [ -f "$INDEX" ]; then
    # Seconds and nanoseconds; busybox handles seconds only.
    index_time=$(/system/bin/stat -c '%Y %y' "$INDEX" | sed -E 's/^([0-9]+) .*[.]([0-9]+) .*/\1 \2/')
    /system/bin/touch -r "$INDEX" "$MODDIR/.index_time"
    rename_in_index "$INDEX" lineage license linemap linkage ||
        log "the property index still names the ROM"
    if ! getprop -Z | grep -q ':custom_version_prop:'; then
        drop_property_type "$PROPERTIES" custom_version_prop || log "the property type of the ROM stays visible"
    fi
    /system/bin/touch -r "$MODDIR/.index_time" "$INDEX"
    rm -f "$MODDIR/.index_time"
fi
