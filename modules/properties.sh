# shellcheck shell=dash
# Gives the system properties the values of a stock build.  Part of
# boot-completed.sh.  Notes in .edited the files whose times it had to restore.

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
    getprop | awk -F '[][]' -v pattern="$1" 'tolower($2) ~ pattern { print $2 }'
}

# --- The ROM's own ---------------------------------------------------------

removed=$({
    getprop | rom_traces | sed -n 's/^name\t//p'
    rom_constants
} | sort -u)
for prop in $removed; do resetprop -d "$prop"; done
# A deleted entry leaves a gap that no stock device has.  Rebuilding an area
# moves its entries, and processes keep pointers to them, so only an area without
# other entries is rebuilt.  Tools without this option print their usage and
# change nothing.
for prop in $removed; do
    getprop -Z | grep -qF "]: [$(getprop -Z "$prop")]" || resetprop -Z -c "$prop" >/dev/null 2>&1
done

# --- Values of a stock build -----------------------------------------------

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
device=$(rom_device)
prefix=$(product_prefix "$(getprop ro.build.flavor)" "$device")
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
    # Without a release key, the ID to display ends in the kind of the key.
    props_matching '^ro[.](.*[.])?build[.](display[.])?id$' | while read -r prop; do
        case "$(getprop "$prop")" in "$id"|"$id "*-keys) set_prop "$prop" "$stock_id" ;; esac
    done
    props_matching '^ro[.](.*[.])?build[.]version[.]incremental$' | while read -r prop; do
        [ "$(getprop "$prop")" != "$incremental" ] || set_prop "$prop" "$stock_incremental"
    done
fi

fix_prop ro.build.description "$(describe_build "$fingerprint")"
fix_prop ro.product.product.device "$device"
fix_prop ro.vendor.build.security_patch "$(getprop ro.build.version.security_patch)"
fix_prop ro.config.ringtone "unknown"

# The name of the product that was built, such as lineage_tegu.
[ -z "$prefix" ] || getprop | awk -F '[][]' -v product="$prefix$device" '
    match($0, /: \[/) && index(substr($0, RSTART), product) { print $2 }
' | while IFS= read -r prop; do
    set_prop "$prop" "$(getprop "$prop" | sed "s/$prefix$device/$device/g")"
done

# Values can hold any character, so they must not become part of a command.
getprop | rom_traces | sed -n 's/^value\t//p' | while IFS= read -r prop; do
    set_prop "$prop" "$(getprop "$prop" | without_rom_names)"
done
# --- What the properties leave behind --------------------------------------

# keep_times FILE COMMAND...: runs a command that changes FILE.
keep_times() {
    local FILE="$1" TIME
    shift
    # Seconds and nanoseconds; busybox handles seconds only.
    TIME=$(/system/bin/stat -c '%Y %y' "$FILE" | sed -E 's/^([0-9]+) .*[.]0*([0-9]+) .*/\1 \2/')
    /system/bin/touch -r "$FILE" "$MODDIR/.time"
    "$@"
    /system/bin/touch -r "$MODDIR/.time" "$FILE"
    rm -f "$MODDIR/.time"
    printf '%s\t%s\n' "$FILE" "$TIME" >> "$MODDIR/.edited"
}

# any_exists < names of properties.  If another tool has changed a part of a name in the
# area itself, the property is still listed, but nothing can find or delete it.
any_exists() {
    local NAME
    while IFS= read -r NAME; do ! resetprop "$NAME" >/dev/null 2>&1 || return 0; done
    return 1
}

# clean_index DIR: the index maps names to SELinux types.
clean_index() {
    local LABEL TYPE
    # A type has to disappear as a whole, before its name changes.
    while read -r TYPE _; do
        getprop -Z | sed -n "s/^\[\(.*\)\]: \[u:object_r:$TYPE:.*/\1/p" | any_exists ||
            drop_property_type "$1" "$TYPE" ||
            log "the property type $TYPE stays visible"
    done < "$ROM_TYPE_LIST"
    rom_labels "$1/property_info" | while IFS= read -r LABEL; do
        if grep -qxF -- "$LABEL" "$MODDIR/.shared_labels"; then
            ! grep -qsxF -- "$LABEL" "$ROM_WORD_LIST" ||
                log "the property index still names $LABEL, because other properties do so, too"
        elif ! rename_label "$1/property_info" "$LABEL"; then
            log "the property index still names $LABEL"
        fi
    done
}

# clean_area FILE < parts of the names of deleted properties
clean_area() {
    local LABEL
    while IFS= read -r LABEL; do
        rename_label "$1" "$LABEL" area || log "$1 still names $LABEL"
    done
}

: > "$MODDIR/.edited"
shared_labels > "$MODDIR/.shared_labels"
getprop | rom_traces | sed -n 's/^name\t//p' > "$MODDIR/.unreachable"
if [ -s "$MODDIR/.shared_labels" ] && ! any_exists < "$MODDIR/.unreachable"; then
    getprop | awk -F '[][]' -v list="$MODDIR/.unreachable" '
        BEGIN { while ((getline line < list) > 0) unreachable[line] = 1 }
        !($2 in unreachable)' > "$MODDIR/.live"
    awk -F '[][]' '/^\[/ { print $2 }' "$MODDIR/.live" | tr . '\n' | sort -u >> "$MODDIR/.shared_labels"
    # An area holds the values, too.
    property_words < "$MODDIR/.live" | tr -s . '\n' | sort -u > "$MODDIR/.live_labels"
    cat "$ROM_NAME_LIST" "$ROM_WORD_LIST" "$ROM_PRODUCT_LIST" 2>/dev/null | tr . '\n' |
        sort -u | grep -vxF -f "$MODDIR/.live_labels" > "$MODDIR/.rom_labels"
    # Android 15 and later keep a second set for apps that need other values.
    for directory in /dev/__properties__ /dev/__properties__/appcompat_override; do
        [ -f "$directory/property_info" ] || continue
        keep_times "$directory/property_info" clean_index "$directory"
        "$SYSTEM_GREP" -laiF -f "$MODDIR/.rom_labels" "$directory"/u:* 2>/dev/null | while IFS= read -r file; do
            rom_labels "$file" | grep -vxF -f "$MODDIR/.live_labels" > "$MODDIR/.labels"
            [ ! -s "$MODDIR/.labels" ] || keep_times "$file" clean_area "$file" < "$MODDIR/.labels"
        done
    done
fi
rm -f "$MODDIR/.unreachable" "$MODDIR/.live" "$MODDIR/.shared_labels" "$MODDIR/.live_labels" \
    "$MODDIR/.rom_labels" "$MODDIR/.labels"
