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
# What init notes about services has to wait; see rename_service().
services=$(echo "$removed" | grep -E '^(init[.]svc|init[.]svc_debug_pid|ro[.]boottime)[.]')
removed=$(echo "$removed" | grep -vxF -e "$services")
getprop -Z | awk -F '[][]' -v list="$removed $services" '
    BEGIN {
        count = split(list, name, /[ \n]+/)
        for (i = 1; i <= count; i++) rom[name[i]] = 1
    }
    !($2 in rom) { print $4 }' | sort -u > "$MODDIR/.shared_types"
: > "$MODDIR/.renamed"

# remove_property NAME VALUE: a deleted entry leaves a gap that no stock device has.  So if
# others share its area, the entry stays, with this value, and clean_area() takes the ROM
# out of its name.
remove_property() {
    local TYPE
    TYPE=$(getprop -Z "$1")
    if [ -f "$TEST_ROOT/dev/__properties__/$TYPE" ] && grep -qxF -- "$TYPE" "$MODDIR/.shared_types" &&
        set_prop "$1" "$2" && [ "$(getprop "$1")" = "$2" ]; then
        echo "$1" >> "$MODDIR/.renamed"
    else
        resetprop -d "$1"
    fi
}
for prop in $removed; do remove_property "$prop" ""; done
# Rebuilding an area moves its entries, and processes keep pointers to them, so only an
# area without other entries is rebuilt.  Tools without this option print their usage and
# change nothing.
for prop in $removed; do
    getprop -Z | grep -qF "]: [$(getprop -Z "$prop")]" || resetprop -Z -c "$prop" >/dev/null 2>&1
done

# --- Values of a stock build -----------------------------------------------

JQ="${JQ:-$MODDIR/bin/jq}"

# What the user has added to sync_props applies as it is.  An entry that the module
# comes with must not create a property that a stock build does not have either.
sync_props() {
    local ORIGIN PROP VALUE
    "$JQ" -r --slurpfile defaults "$MODDIR/config_defaults.json" '
        .sync_props // {} | to_entries[] | select(.value | scalars != null) |
        [(if .key as $name | $defaults[0].sync_props | has($name) then "default" else "own" end), .key, .value] |
        map(tostring) | join("\t")' "$MODDIR/config.json" |
        while IFS="$(printf '\t')" read -r ORIGIN PROP VALUE; do
            case "$ORIGIN:$PROP" in
                own:* | default:ro.boot.*) set_prop "$PROP" "$VALUE" ;;
                *) fix_prop "$PROP" "$VALUE" ;;
            esac
        done
}

contains_props() {
    local PROP PART VALUE
    "$JQ" -r '.contains_props // {} | to_entries[] | select(.value | type == "array" and length == 2 and .[0] != "") |
        [.key] + .value | map(tostring) | join("\t")' "$MODDIR/config.json" |
        while IFS="$(printf '\t')" read -r PROP PART VALUE; do
            case "$(getprop "$PROP")" in *"$PART"*) set_prop "$PROP" "$VALUE" ;; esac
        done
}

# Before the user's entries can change it.
device=$(rom_device)
prefix=$(product_prefix "$(getprop ro.build.flavor)" "$device")

sync_props
contains_props
fill_prop ro.boot.vbmeta.avb_version 1.4
fill_prop ro.boot.vbmeta.hash_alg sha256
fill_prop ro.boot.vbmeta.size 4096

# These exist on OPLUS builds only; anywhere else they would stand out.
case "$(getprop ro.product.manufacturer | tr '[:upper:]' '[:lower:]')" in
    oneplus|oppo|realme)
        fill_prop ro.rom.version 1
        fill_prop ro.build.version.ota 1
        fill_prop ro.build.ota.versionname 1
        # fill_prop ro.build.version.opporom 1
    ;;
esac

# One model, one fingerprint and what goes with it, instead of a mixture of the values of
# the ROM and of the manufacturer.
fix_build() {
    getprop | awk -F '[][]' '$4 ~ /userdebug|test-keys|dev-keys/ { print $2 }' | while read -r prop; do
        set_prop "$prop" "$(getprop "$prop" |
            sed -E 's/userdebug/user/g; s/(test|dev)-keys/release-keys/g')"
    done

    model=$(getprop ro.product.model)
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
}
[ "$("$JQ" .prop_fix_switch "$MODDIR/config.json")" != true ] || fix_build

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

# The user has the last word.
sync_props

# --- What the properties leave behind --------------------------------------

# keep_times FILE COMMAND...: runs a command that changes FILE.
keep_times() {
    local FILE="$1" TIME STATUS
    shift
    # Seconds and nanoseconds; busybox handles seconds only.
    TIME=$(/system/bin/stat -c '%Y %y' "$FILE" | sed -E 's/^([0-9]+) .*[.]0*([0-9]+) .*/\1 \2/')
    /system/bin/touch -r "$FILE" "$MODDIR/.time"
    "$@"
    STATUS=$?
    /system/bin/touch -r "$MODDIR/.time" "$FILE"
    rm -f "$MODDIR/.time"
    TIME=$(printf '%s\t%s' "$FILE" "$TIME")
    grep -qsxF -e "$TIME" "$MODDIR/.edited" || echo "$TIME" >> "$MODDIR/.edited"
    return "$STATUS"
}

# Those about the ROM's services become properties of another service of the device that has
# not run yet.  If init starts it one day, it finds them and updates them.
rename_service() {
    local NAME TYPE DIRECTORY
    TYPE=$(getprop -Z "$1")
    [ -f "/dev/__properties__/$TYPE" ] || return 1
    for NAME in $(substitutes "$1"); do
        ! has_prop "$NAME" && [ "$(getprop -Z "$NAME")" = "$TYPE" ] || continue
        case "$1" in
            init.svc.*) set_prop "$1" stopped ;;
            init.svc_debug_pid.*) set_prop "$1" "" ;;
        esac
        # Android 15 and later keep a second set for apps that need other values.
        for DIRECTORY in /dev/__properties__/appcompat_override /dev/__properties__; do
            [ ! -f "$DIRECTORY/$TYPE" ] ||
                keep_times "$DIRECTORY/$TYPE" rename_property "$DIRECTORY/$TYPE" "$1" "$NAME" || continue 2
        done
        return 0
    done
    return 1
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
for prop in $services; do
    rename_service "$prop" || case "$prop" in
        init.svc.*) remove_property "$prop" stopped ;;
        init.svc_debug_pid.*) remove_property "$prop" "" ;;
        *) remove_property "$prop" "$(getprop "$prop")" ;;
    esac
done
shared_labels > "$MODDIR/.shared_labels"
getprop | rom_traces | sed -n 's/^name\t//p' > "$MODDIR/.unreachable"
if [ -s "$MODDIR/.shared_labels" ] && ! awk '
    FILENAME == ARGV[1] { renamed[$0] = 1; next }
    !($0 in renamed)' "$MODDIR/.renamed" "$MODDIR/.unreachable" | any_exists; then
    getprop | awk -F '[][]' -v list="$MODDIR/.unreachable" '
        BEGIN { while ((getline line < list) > 0) unreachable[line] = 1 }
        !($2 in unreachable)' > "$MODDIR/.live"
    awk -F '[][]' '/^\[/ { print $2 }' "$MODDIR/.live" | tr . '\n' | sort -u >> "$MODDIR/.shared_labels"
    # An area holds the values, too.
    property_words < "$MODDIR/.live" | tr -s . '\n' | sort -u > "$MODDIR/.live_labels"
    cat "$ROM_NAME_LIST" "$ROM_WORD_LIST" "$ROM_PRODUCT_LIST" 2>/dev/null | tr . '\n' |
        sort -u | grep -vxF -f "$MODDIR/.live_labels" > "$MODDIR/.rom_labels"
    for directory in /dev/__properties__ /dev/__properties__/appcompat_override; do
        [ -f "$directory/property_info" ] || continue
        keep_times "$directory/property_info" clean_index "$directory"
        "$SYSTEM_GREP" -laiF -f "$MODDIR/.rom_labels" "$directory"/u:* 2>/dev/null | while IFS= read -r file; do
            rom_labels "$file" | grep -vxF -f "$MODDIR/.live_labels" > "$MODDIR/.labels"
            [ ! -s "$MODDIR/.labels" ] || keep_times "$file" clean_area "$file" < "$MODDIR/.labels"
        done
    done
fi
# A gap says less than the name of the ROM.
while IFS= read -r prop; do
    ! resetprop "$prop" >/dev/null 2>&1 || resetprop -d "$prop"
done < "$MODDIR/.renamed"
rm -f "$MODDIR/.unreachable" "$MODDIR/.live" "$MODDIR/.shared_labels" "$MODDIR/.live_labels" \
    "$MODDIR/.rom_labels" "$MODDIR/.labels" "$MODDIR/.shared_types" "$MODDIR/.renamed"
