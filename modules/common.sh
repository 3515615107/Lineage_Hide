# shellcheck shell=dash
# Functions shared by the installer, the boot scripts and the uninstaller.
# Sourcing this file has no side effects; tests/unit/common_test.sh covers it.

RESOURCE_CACHE="${RESOURCE_CACHE:-/data/resource-cache}"
# Survives module updates, unlike the module directory.
STATE_DIR="${STATE_DIR:-/data/adb/lineage_hide}"

# The WebUI shows these messages.
log() {
    /system/bin/log -t lineage_hide "$*"
}

# --- Apps that do not survive ----------------------------------------------

# app_starts < log of the Zygisk part: "PID PROCESS" of every app that has
# started with the module.
app_starts() {
    sed -n 's/.*\[\([0-9]*\)\] enabled uid=[0-9]* process=\([^ ]*\).*/\1 \2/p'
}

# running_apps < output of app_starts: the PIDs that still exist.
running_apps() {
    local ID
    while read -r ID _; do [ ! -d "${PROC_DIR:-/proc}/$ID" ] || echo "$ID"; done
}

# every_app_dies COMMAND...: watches, for up to two minutes, the log that
# COMMAND prints.  True if several apps have started with the module and none has
# lived for ten seconds.  A single app that stays is proof enough of the contrary.
every_app_dies() {
    local ROUND STARTS RUNNING BEFORE='' ID
    for ROUND in 1 2 3 4 5 6 7 8 9 10 11 12; do
        sleep "${WATCH_INTERVAL:-10}"
        STARTS=$("$@" | app_starts)
        RUNNING=" $(echo "$STARTS" | running_apps | tr '\n' ' ')"
        for ID in $BEFORE; do
            case "$RUNNING" in *" $ID "*) return 1 ;; esac
        done
        BEFORE=$RUNNING
        [ "$ROUND" -lt 4 ] || [ "$(echo "$STARTS" | wc -l)" -lt 3 ] ||
            [ "$(echo "$STARTS" | cut -d ' ' -f 2 | sort -u | wc -l)" -lt 2 ] || return 0
    done
    return 1
}

# set_note MODDIR [TEXT]: puts TEXT in front of the description that the module
# manager shows, in place of an earlier one.
set_note() {
    sed -i -e 's/^description=\[[^]]*\] /description=/' ${2:+-e "s|^description=|&[$2] |"} "$1/module.prop"
}

# --- Configuration ---------------------------------------------------------

# config_list DIR KEY...: the entries of these arrays in DIR/config.json.
config_list() {
    local DIR="$1"
    shift
    "${JQ:-$DIR/local/bin/jq}" -r '.[$ARGS.positional[]] | .[]?' "$DIR/config.json" --args "$@"
}

# update_config DIR ARGUMENTS...: runs jq on DIR/config.json.
update_config() {
    local DIR="$1"
    shift
    if "${JQ:-$DIR/local/bin/jq}" "$@" "$DIR/config.json" > "$DIR/config.json.new" &&
        [ -s "$DIR/config.json.new" ] && chmod 0644 "$DIR/config.json.new"; then
        mv -f "$DIR/config.json.new" "$DIR/config.json"
    else
        rm -f "$DIR/config.json.new"
        return 1
    fi
}

HYBRID_MOUNT=/data/adb/metamodule/hybrid-mount
NOMOUNT=/data/adb/metamodule/bin/nm

# --- VFS redirection -------------------------------------------------------

# Prints the available backend: "hybrid" (Hybrid Mount), "nomount" (NoMount)
# or nothing.  Both redirect paths inside the kernel without a visible mount.
vfs_backend() {
    if [ -x "$HYBRID_MOUNT" ]; then
        echo hybrid
    elif [ -x "$NOMOUNT" ] && "$NOMOUNT" version >/dev/null 2>&1; then
        echo nomount
    fi
}

vfs_rule_add() {
    case "$(vfs_backend)" in
        hybrid) "$HYBRID_MOUNT" vfs rule add "$1" "$2" ;;
        nomount) "$NOMOUNT" rule add "$1" "$2" ;;
        *) return 1 ;;
    esac
}

vfs_rule_del() {
    case "$(vfs_backend)" in
        hybrid) "$HYBRID_MOUNT" vfs rule del "$1" ;;
        nomount) "$NOMOUNT" rule del "$1" ;;
        *) return 1 ;;
    esac
}

# vfs_unload MODULE_ID: drops the rules of an installed module.
vfs_unload() {
    case "$(vfs_backend)" in
        hybrid) "$HYBRID_MOUNT" runtime unload "$1" ;;
        nomount) "$NOMOUNT" module unload "/data/adb/modules/$1" ;;
        *) return 1 ;;
    esac
}

# --- Patched libraries -----------------------------------------------------

# patch_library MODDIR TOOL FILE: puts a copy of FILE without the ROM-specific
# symbol into the module.  Also succeeds if there is nothing to change.
patch_library() {
    local STAGED="$1/.staged"
    rm -f "$STAGED" "$1$3"
    "$2" "$3" -o "$STAGED" --skip-unchanged || {
        rm -f "$STAGED"
        return 1
    }
    [ -s "$STAGED" ] || {
        rm -f "$STAGED"
        return 0
    }
    # With the default label the codec and face unlock services cannot load it.
    # The media server then waits for them, and the shared storage for it.
    mkdir -p "$1${3%/*}" && chown 0:0 "$STAGED" && chmod 0644 "$STAGED" &&
        chcon u:object_r:system_lib_file:s0 "$STAGED" &&
        add_library_sum "$1/library_sums" "$3" && mv -f "$STAGED" "$1$3"
}

# add_library_sum LIST FILE: notes which version of FILE has been patched.
add_library_sum() {
    library_sum "$2" "$2" >> "$1"
}

# drop_stale_libraries MODDIR: removes the patched copy of every library that has
# changed since the installation.  An OTA replaces the original together with
# everything it is linked against, and an outdated copy could keep Android from
# booting.  Prints what has been removed.
drop_stale_libraries() {
    local FILE
    find "$1/system" "$1/apex" -type f -name '*.so' 2>/dev/null | while IFS= read -r FILE; do
        FILE="${FILE#"$1"}"
        [ -f "$SYSTEM_ROOT$FILE" ] || continue
        cmp -s "$1$FILE" "$SYSTEM_ROOT$FILE" && continue # already mounted
        library_sum "$SYSTEM_ROOT$FILE" "$FILE" | grep -qsxFf - "$1/library_sums" && continue
        rm -f "$1$FILE"
        echo "$FILE"
    done
}

# library_sum FILE PATH: one line of the list.
library_sum() {
    printf '%s\t%s\n' "$(sha256sum < "$1" | cut -d ' ' -f 1)" "$2"
}

# Versions 2.0 and 2.1 kept their wrappers and the originals in /data/system,
# where any app can look for them.
remove_old_wrappers() {
    local FILE
    for FILE in "$SYSTEM_ROOT/data/system/pm" "$SYSTEM_ROOT/data/system/service"; do
        if grep -qsF 'id -u) -lt 10000' "$FILE"; then rm -f "$FILE" "${FILE}_"; fi
    done
}

# --- Build identity --------------------------------------------------------

# True for a stock release fingerprint:
# brand/product/device:release/id/incremental:user/release-keys
is_stock_fingerprint() {
    case "$1" in
        *[Ll]ineage*|*[[:space:]]*|*/*/*/*/*/*/*) return 1 ;;
        ?*/?*/?*:?*/?*/?*:user/release-keys) return 0 ;;
    esac
    return 1
}

# choose_fingerprint GENERATED < candidates
# Prints the first stock fingerprint, or GENERATED when there is none.  ROMs
# usually ship the vendor's certified fingerprint; replacing it with one made
# up from ro.build.id yields a build that never existed.  A candidate equal to
# GENERATED was written by an earlier version of this module and is skipped.
choose_fingerprint() {
    local CANDIDATE
    while IFS= read -r CANDIDATE; do
        [ "$CANDIDATE" != "$1" ] || continue
        if is_stock_fingerprint "$CANDIDATE"; then
            echo "$CANDIDATE"
            return
        fi
    done
    echo "$1"
}

# generate_fingerprint BRAND PRODUCT DEVICE RELEASE ID INCREMENTAL
generate_fingerprint() {
    echo "$1/${2#lineage_}/${3#lineage_}:$4/$5/$6:user/release-keys"
}

escape_replacement() {
    printf '%s' "$1" | sed 's/[&/\\]/\\&/g'
}

# describe_build FINGERPRINT: the ro.build.description that goes with it.
describe_build() {
    echo "$1" | sed -nE 's#^[^/]*/([^/]*)/[^:]*:([^/]*)/([^/]*)/([^:]*):([^/]*)/(.*)$#\1-\5 \2 \3 \4 \6#p'
}

# normalize_build_prop MODEL DEVICE FINGERPRINT SECURITY_PATCH < build.prop
# "mainline" is what stock images report for ro.product.system.model.
normalize_build_prop() {
    local MODEL DEVICE FINGERPRINT DESCRIPTION
    MODEL=$(escape_replacement "$1")
    DEVICE=$(escape_replacement "$2")
    FINGERPRINT=$(escape_replacement "$3")
    DESCRIPTION=$(escape_replacement "$(describe_build "$3")")
    sed -E \
        -e 's/userdebug/user/g' \
        -e 's/(test|dev)-keys/release-keys/g' \
        -e "/=mainline\$/!s/^(ro\\.product\\..*\\.model=).*/\\1$MODEL/" \
        -e "s/^([^=#]*\\.build\\.fingerprint=).*/\\1$FINGERPRINT/" \
        -e "s/^(ro\\.build\\.description=).*/\\1$DESCRIPTION/" \
        -e "s/^(ro\\.vendor\\.build\\.security_patch=).*/\\1$4/" \
        -e "s/^(ro\\.product\\.product\\.device=).*/\\1$DEVICE/"
}

# replace_file NEW FILE: puts the content of NEW into FILE, keeping owner, mode
# and SELinux label.  FILE is swapped in by rename() after the copy has been
# verified; a write that fails halfway must not leave a truncated build.prop.
replace_file() {
    if cp -a "$2" "$2.new" 2>/dev/null &&
        cat "$1" > "$2.new" 2>/dev/null &&
        cmp -s "$1" "$2.new" &&
        mv -f "$2.new" "$2"; then
        return 0
    fi
    rm -f "$2.new"
    return 1
}

# --- Names of copies -------------------------------------------------------

# Every copy this module ever put into RESOURCE_CACHE, one path per line.
COPIES="$STATE_DIR/copies"
# "original<TAB>copy" for the files whose copy does not mention the ROM.
CLEAN_COPIES="$STATE_DIR/clean_copies"

# Prints an unused path for a copy, and records it.  Any app can probe a path in
# RESOURCE_CACHE, so a name must neither be predictable nor name the ROM.  It
# looks like the idmap of an overlay, which is also what zygote accepts.
new_copy_path() {
    local OVERLAY NAME
    OVERLAY=$(for NAME in "$SYSTEM_ROOT"/product/overlay/*.apk "$SYSTEM_ROOT"/vendor/overlay/*.apk; do
        echo "${NAME#"$SYSTEM_ROOT"/}"
    done | grep -viE "$ROM_NAMES|gms|__|[*]" | sed 's/[0-9]*[.]apk$//' |
        awk -v seed="$(random_number)" 'BEGIN { srand(seed % 1000000) } rand() * NR < 1 { name = $0 } END { print name }')
    NAME="$RESOURCE_CACHE/$(echo "${OVERLAY:-product/overlay/FrameworkOverlay}" | tr / @)$(random_number).apk@idmap"
    mkdir -p "$STATE_DIR"
    echo "$NAME" >> "$COPIES" && echo "$NAME"
}

random_number() {
    head -c 4 /dev/urandom | od -An -tu4 | tr -d ' \n'
}

# copy_path MAP ORIGINAL: the copy that MAP lists for a file, or a new path.
copy_path() {
    awk -F '\t' -v file="$2" '$1 == file { print $2; found = 1; exit } END { exit !found }' "$1" 2>/dev/null ||
        new_copy_path
}

# remove_copies MAP...: deletes the copies that none of the maps lists.  Only
# safe before zygote starts; App Zygotes open their descriptors by path.
remove_copies() {
    local COPY
    [ -f "$COPIES" ] || return 0
    cat /dev/null "$@" 2>/dev/null | cut -f2 > "$COPIES.used"
    while IFS= read -r COPY; do
        if grep -qxF -- "$COPY" "$COPIES.used"; then
            echo "$COPY"
            continue
        fi
        case "$COPY" in
            */../*) ;;
            "$RESOURCE_CACHE"/*.apk@idmap) rm -f "$COPY" "$COPY.tmp" ;;
        esac
    done < "$COPIES" > "$COPIES.new"
    mv -f "$COPIES.new" "$COPIES"
    rm -f "$COPIES.used"
}

# --- Descriptor aliases ----------------------------------------------------
# See zygisk/main/cpp/fd_alias.h for why these copies exist.

# Lists the files that zygote holds open and every app inherits.  None of them
# may be hidden before the apps use a copy; see fd_alias.h.
zygote_held_files() {
    local PID
    for PID in $(pidof zygote64 zygote); do
        ls -l "/proc/$PID/fd" 2>/dev/null
    done | file_targets
}

# file_targets < output of "ls -l /proc/PID/fd": the regular files among them.
file_targets() {
    sed -n 's/^.* -> \(\/.*\)$/\1/p' | sed 's/ (deleted)$//' |
        grep -vE '^/(dev/|proc/|sys/|memfd:)' | sort -u
}

# rom_files HIDDEN_PATHS < files: prints the APKs that belong to the ROM, by
# their name or because they are in the list.
rom_files() {
    awk -v list="$1" -v pattern="$ROM_NAMES" '
        BEGIN { while ((getline path < list) > 0) hidden[++count] = path }
        !/\.apk$/ { next }
        tolower($0) ~ pattern { print; next }
        { for (i = 1; i <= count; i++) if ($0 == hidden[i] || index($0, hidden[i] "/") == 1) { print; next } }'
}

# refresh_aliases MAP < originals
# Creates missing or stale copies and rewrites MAP ("original<TAB>copy").
refresh_aliases() {
    local MAP="$1" ORIGINAL COPY
    : > "$MAP.new"
    while IFS= read -r ORIGINAL; do
        [ -f "$ORIGINAL" ] || continue
        COPY=$(copy_path "$MAP" "$ORIGINAL")
        if ! cmp -s "$ORIGINAL" "$COPY"; then
            rm -f "$COPY.tmp"
            if ! { cp "$ORIGINAL" "$COPY.tmp" &&
                chown 1000:1000 "$COPY.tmp" &&
                chmod 0644 "$COPY.tmp" &&
                chcon u:object_r:resourcecache_data_file:s0 "$COPY.tmp" &&
                touch -r "$ORIGINAL" "$COPY.tmp" &&
                mv -f "$COPY.tmp" "$COPY"; }; then
                rm -f "$COPY.tmp"
                continue
            fi
        fi
        printf '%s\t%s\n' "$ORIGINAL" "$COPY" >> "$MAP.new"
    done
    chmod 0644 "$MAP.new"
    mv -f "$MAP.new" "$MAP"
}

# --- ROM traces ------------------------------------------------------------

# Prefix of the system partitions; tests point it to a scratch tree.
SYSTEM_ROOT="${SYSTEM_ROOT:-}"
SYSTEM_GREP=/system/bin/grep
[ -x "$SYSTEM_GREP" ] || SYSTEM_GREP="grep"

# Names of files, directories and packages: lower case, extended regexp.
ROM_NAMES='lineage|crdroid|aospa|pixelexperience|omnirom|protonaosp|seedvault|calyxos|gapps|adb_root'

# rom_packages < output of "cmd package list packages -f"
# Prints the packages that only exist because of the ROM.  Overlays of AOSP
# packages carry the ROM's product name in their path only.
rom_packages() {
    sed -n 's/^package://p' | awk -v pattern="$ROM_NAMES" '{
        at = match($0, /=[^=]*$/)
        name = substr($0, at + 1)
        # MindTheGapps and the camera that LineageOS ships.
        if (tolower($0) ~ pattern || name ~ /^com\.mtg\.gms|googlecamera\.fishfood$/) print name
    }' | sort -u
}

# rom_services < output of "service list": the names that service_filter.cpp hides.
rom_services() {
    sed -n 's/^[0-9]*[[:space:]]*\([^[:space:]]*\): \[.*/\1/p' |
        grep -iE 'lineage|crdroid|aospa|pixelexperience|omnirom|protonaosp|^(profile|adbroot_service)$'
}

# Writes the package lists of the Zygisk part to directory $1.  Fails, and
# keeps the previous lists, if PackageManager does not answer.  The list of
# system packages is part of config.json.
write_package_lists() {
    local INSTALLED LIST
    INSTALLED=$(/system/bin/cmd package list packages -s -f -u 2>/dev/null)
    [ -n "$INSTALLED" ] || return 1
    echo "$INSTALLED" | rom_packages > "$1/hidden_packages.txt.new" || return 1
    {
        echo "$INSTALLED"
        /system/bin/cmd package list packages -s -f -u --factory-only 2>/dev/null
    } | package_paths "$1/hidden_packages.txt.new" > "$1/hidden_paths.txt.new" || return 1
    # Packages that see everything: the ROM's own apps would break otherwise,
    # and a launcher has to list all apps.
    {
        echo "$INSTALLED" | sed -n 's/^package:.*=//p'
        /system/bin/cmd role get-role-holders android.app.role.HOME 2>/dev/null | tr ';' '\n'
    } | grep -E '^[A-Za-z][A-Za-z0-9_]*([.][A-Za-z0-9_]+)*$' | sort -u > "$1/.system_packages" || return 1
    update_config "$1" --rawfile list "$1/.system_packages" \
        '.system_packages = ($list | split("\n") | map(select(length > 0)))' || return 1
    rm -f "$1/.system_packages"
    for LIST in "$1/hidden_packages.txt" "$1/hidden_paths.txt"; do
        chmod 0644 "$LIST.new"
        mv -f "$LIST.new" "$LIST"
    done
}

# package_paths LIST < output of "cmd package list packages -f --factory-only"
# Prints where the packages in LIST live on the system partitions: the package
# directory, or the file if it shares its directory with others.
package_paths() {
    sed -n 's/^package://p' | awk -v list="$1" '
        BEGIN { while ((getline name < list) > 0) wanted[name] = 1 }
        {
            at = match($0, /=[^=]*$/)
            path = substr($0, 1, at - 1)
            if (!(substr($0, at + 1) in wanted) || path !~ /^\/(system|system_ext|product|vendor|odm)\//) next
            count = split(path, part, "/")
            base = part[count]
            sub(/\.apk$/, "", base)
            if (part[count - 1] == base) sub(/\/[^\/]*$/, "", path)
            print path
        }' | sort -u
}

# Changes with every build of the ROM.
build_id() {
    cat "$SYSTEM_ROOT"/system/build.prop "$SYSTEM_ROOT"/vendor/build.prop \
        "$SYSTEM_ROOT"/system_ext/etc/build.prop "$SYSTEM_ROOT"/product/etc/build.prop 2>/dev/null | cksum
}

# foreign_mounts < mountinfo: what other modules have mounted over files of the
# ROM, the latest first.
foreign_mounts() {
    awk '$5 ~ /^\/(system|system_ext|product|vendor|odm)(\/|$)/ {
            for (i = 7; $i != "-"; i++) if (i > NF) next
            if ($4 != "/" || $(i + 1) == "overlay" || $(i + 1) == "tmpfs") mount[++count] = $5
        }
        END { for (; count > 0; count--) print mount[count] }'
}

# Removes these mounts from the view of the calling script.  Zygisk removes them
# from ordinary apps, too, so what matters is what lies below.
uncover_rom_files() {
    local MOUNT
    [ "$(readlink /proc/self/ns/mnt)" != "$(readlink /proc/1/ns/mnt)" ] &&
        mount --make-rprivate / && ! grep -q ' shared:' /proc/self/mountinfo || return 1
    foreign_mounts < /proc/self/mountinfo | while IFS= read -r MOUNT; do umount -l "$MOUNT"; done
}

# True when the file, or standard input, names a ROM.
mentions_rom() {
    "$SYSTEM_GREP" -qaiF -e lineage -e crdroid -e pixelexperience -e omnirom -e protonaosp \
        -e adbroot -e adb_root -- "$@"
}

# Files and directories named after the ROM, without what lies below a match.
rom_named_paths() {
    local DIR
    for DIR in "$SYSTEM_ROOT/system" "$SYSTEM_ROOT/system_ext" "$SYSTEM_ROOT/vendor" \
        "$SYSTEM_ROOT/product"* "$SYSTEM_ROOT/odm"; do
        [ ! -d "$DIR" ] || find "$DIR" 2>/dev/null
    done | awk -v pattern="$ROM_NAMES" '
        done != "" && index($0, done "/") == 1 { next }
        {
            name = $0
            sub(/.*\//, "", name)
            if (tolower(name) ~ pattern) { print; done = $0 }
        }'
}

# Configuration files that mention the ROM.  build.prop is not readable by apps
# and the hosts file belongs to the user.
rom_config_files() {
    local DIR
    for DIR in system system_ext product vendor odm; do
        DIR="$SYSTEM_ROOT/$DIR/etc"
        [ ! -d "$DIR" ] || "$SYSTEM_GREP" -rlaiF -e lineage -e crdroid -e pixelexperience -e omnirom \
            -e protonaosp -e adbroot -e adb_root "$DIR" 2>/dev/null
    done | grep -vE '(/build\.prop|/etc/hosts)$' | sort -u
}

# Other files that mention the ROM and that no app opens: LineageOS's update
# scripts, compiled code of system_server, whose header lists the class path, a
# debugging tool and compressed licence notices.  A missing file tells less.
rom_unused_files() {
    local FILE
    for FILE in "$SYSTEM_ROOT"/system/bin/backuptool*; do
        [ ! -f "$FILE" ] || echo "$FILE"
    done
    for FILE in "$SYSTEM_ROOT"/system/bin/pbtombstone "$SYSTEM_ROOT"/*/framework/oat/*/apex@*; do
        [ ! -f "$FILE" ] || ! mentions_rom "$FILE" || echo "$FILE"
    done
    for FILE in "$SYSTEM_ROOT"/*/etc/*.gz; do
        [ ! -f "$FILE" ] || ! gzip -dc "$FILE" 2>/dev/null | mentions_rom || echo "$FILE"
    done
}

# True for a configuration file that a stock build would not have, as opposed
# to one that only mentions the ROM, for instance in its copyright notice.
is_rom_only_file() {
    case "$1" in
        */build-manifest.xml|*.rc) return 0 ;;
        *.xml) sed 's/The LineageOS Project//g' "$1" | mentions_rom ;;
        *) return 1 ;;
    esac
}

# Replaces every ROM name by a neutral one of the same length.  That keeps
# binary formats intact, and the size that stat() reports for the original.
neutralize() {
    sed -e 's/The LineageOS Project/The Android Project  /g' \
        -e 's/lineage/android/g; s/Lineage/Android/g; s/LINEAGE/ANDROID/g' \
        -e 's/crdroid/android/g; s/crDroid/Android/g; s/CRDROID/ANDROID/g' \
        -e 's/omnirom/android/g; s/OmniROM/Android/g; s/protonaosp/googleaosp/g' \
        -e 's/pixelexperience/pixeldevelopers/g; s/PixelExperience/PixelDevelopers/g' \
        -e 's/adbroot/adbsync/g; s/ADBRoot/ADBSync/g; s/adb_root/adb_sync/g' \
        -e 's/custom_version_prop/charger_config_prop/g'
}

# Prints COUNT bytes from OFFSET of hexadecimal data; "le" reads a number.
hex_bytes() {
    echo "$1" | cut -c $(($2 * 2 + 1))-$((($2 + $3) * 2))
}
hex_le() {
    printf '%d\n' "0x$(hex_bytes "$1" "$2" "$3" | sed -E 's/(..)(..)?(..)?(..)?/\4\3\2\1/')"
}

# neutralize_otacerts ZIP: the same for /system/etc/security/otacerts.zip, which
# holds one uncompressed PEM certificate.  The names change inside the base64
# text, and with them the checksum in both headers of the entry.  The key does
# not: the ROM's updater reads this copy, too, and checks updates with the key.
neutralize_otacerts() {
    local ZIP SIZE START ENTRY DER NEW OLD_SUM NEW_SUM
    ZIP=$(xxd -p "$1" | tr -d '\n')
    # Local file header without data descriptor, method "stored".
    case "$ZIP" in
        504b0304????00000000*) ;;
        *) return 1 ;;
    esac
    SIZE=$(hex_le "$ZIP" 18 4)
    START=$((30 + $(hex_le "$ZIP" 26 2) + $(hex_le "$ZIP" 28 2)))
    ENTRY=$(hex_bytes "$ZIP" "$START" "$SIZE")
    [ "${#ENTRY}" = $((SIZE * 2)) ] || return 1
    DER=$(echo "$ENTRY" | xxd -r -p | grep -v -e '-----' | base64 -d 2>/dev/null | xxd -p | tr -d '\n')
    case "$DER" in
        *4c696e656167654f53*|*637244726f6964*) ;; # LineageOS, crDroid
        *) return 1 ;;
    esac
    NEW=$(echo "$DER" | sed -E \
        -e 's/4c696e656167654f53/416e64726f69644f53/g' \
        -e 's/637244726f6964/416e64726f6964/g' \
        -e 's/57617368696e67746f6e/43616c69666f726e6961/g; s/53656174746c65/4f616b6c616e64/g')
    NEW=$({
        echo "-----BEGIN CERTIFICATE-----"
        echo "$NEW" | xxd -r -p | base64 -w 64
        echo "-----END CERTIFICATE-----"
    } | xxd -p | tr -d '\n')
    [ "${#NEW}" = "${#ENTRY}" ] || return 1
    OLD_SUM=$(hex_bytes "$ZIP" 14 4)
    NEW_SUM=$(crc32_le "$NEW")
    [ "$OLD_SUM" = "$(crc32_le "$ENTRY")" ] || return 1
    # 6c69...: "lineage" in the name of the entry.
    echo "$ZIP" | sed -e "s/$ENTRY/$NEW/" -e "s/$OLD_SUM/$NEW_SUM/g" \
        -e 's/6c696e65616765/616e64726f6964/g' | xxd -r -p
}

# CRC-32 of hexadecimal data as ZIP stores it; gzip appends the same checksum.
crc32_le() {
    echo "$1" | xxd -r -p | gzip -c | tail -c 8 | head -c 4 | xxd -p
}

# busybox has no SELinux support.
label_of() {
    /system/bin/stat -c %C "$1"
}

# refresh_copies MAP < originals
# Keeps a neutral copy of each file and rewrites MAP ("original<TAB>copy").
# Owner, mode, label and time match the original.
refresh_copies() {
    local MAP="$1" ORIGINAL COPY
    : > "$MAP.new"
    while IFS= read -r ORIGINAL; do
        [ -f "$ORIGINAL" ] || continue
        COPY=$(copy_path "$MAP" "$ORIGINAL")
        case "$ORIGINAL" in
            */otacerts.zip) neutralize_otacerts "$ORIGINAL" ;;
            *) neutralize < "$ORIGINAL" ;;
        esac > "$COPY.tmp"
        if [ "$(stat -c %s "$COPY.tmp")" != "$(stat -c %s "$ORIGINAL")" ] || mentions_rom "$COPY.tmp"; then
            rm -f "$COPY.tmp"
            continue
        fi
        if cmp -s "$COPY.tmp" "$COPY"; then
            rm -f "$COPY.tmp"
        elif ! { chown "$(stat -c %u:%g "$ORIGINAL")" "$COPY.tmp" &&
            chmod "$(stat -c %a "$ORIGINAL")" "$COPY.tmp" &&
            chcon "$(label_of "$ORIGINAL")" "$COPY.tmp" &&
            touch -r "$ORIGINAL" "$COPY.tmp" &&
            mv -f "$COPY.tmp" "$COPY"; }; then
            rm -f "$COPY.tmp"
            continue
        fi
        printf '%s\t%s\n' "$ORIGINAL" "$COPY" >> "$MAP.new"
    done
    mv -f "$MAP.new" "$MAP"
}

# --- Hiding from ordinary apps ----------------------------------------------

PACKAGES_LIST="${PACKAGES_LIST:-/data/system/packages.list}"
USERS_DIR="${USERS_DIR:-/data/user}"

# NoMount can limit a rule to a range of UIDs.
vfs_has_uid_rules() {
    [ "$(vfs_backend)" = nomount ] && grep -q -e --uid-range "$NOMOUNT"
}

# uid_gaps < UIDs: prints the ranges of application UIDs that contain none of
# them.  Isolated processes (90000 and up) are not covered.
uid_gaps() {
    sort -n | awk 'BEGIN { next_uid = 10000 }
        $1 < next_uid || $1 > 19999 { next }
        { if ($1 > next_uid) print next_uid "-" $1 - 1; next_uid = $1 + 1 }
        END { if (next_uid <= 19999) print next_uid "-19999" }'
}

# overlay_targets LIST < output of "cmd overlay list": the packages that load an
# overlay in LIST.
overlay_targets() {
    awk -v list="$1" '
        BEGIN { while ((getline name < list) > 0) hidden[name] = 1 }
        NF == 1 { target = $1; next }
        $NF in hidden { print target }' | sort -u
}

# The app ids of the packages that system_server gives unfiltered answers to.
visible_app_ids() {
    config_list "$1" system_packages exclude_packages | awk '
        FILENAME != "-" { id[$1] = $2 % 100000; next }
        ($1 in id) && id[$1] >= 10000 { print id[$1] }' "$PACKAGES_LIST" - | sort -nu
}

# viewer_candidates DIR: the packages that need the hidden files.  Everybody else
# must not see them, because SUSFS has one list for all hidden paths, those of
# other modules included.
viewer_candidates() {
    cat "$1/hidden_packages.txt"
    /system/bin/cmd overlay list 2>/dev/null | overlay_targets "$1/hidden_packages.txt"
    /system/bin/cmd role get-role-holders android.app.role.HOME 2>/dev/null | tr ';' '\n'
    # These show the names and icons of other apps.
    local PACKAGE
    for PACKAGE in systemui permissioncontroller intentresolver packageinstaller documentsui; do
        printf '%s\n' "com.android.$PACKAGE" "com.google.android.$PACKAGE"
    done
    config_list "$1" susfs_visible_packages
}

# path_viewers < package names: drops packages that are not installed, and those
# that check the integrity of
# the device.  They are system packages, but do not need the ROM's files, and
# whoever is exempt from SUSFS sees what other modules hide as well.  Compares
# UIDs, because a shared UID would let them in again.
path_viewers() {
    awk '
        FILENAME != "-" { uid[$1] = $2; next }
        !checked++ {
            split("com.google.android.gms com.google.android.gsf com.android.vending", name, " ")
            for (i in name) if (name[i] in uid) blocked[uid[name[i]]] = 1
        }
        ($1 in uid) && !(uid[$1] in blocked)' "$PACKAGES_LIST" -
}

# ordinary_uids LIST: the UID ranges of all apps, in every user and work
# profile, except the packages in LIST.  Also covers apps that
# get installed later.
ordinary_uids() {
    local GAPS RANGE ID
    GAPS=$(awk '
        NR == FNR { visible[$1] = 1; next }
        $1 in visible { print $2 }' "$1" "$PACKAGES_LIST" | uid_gaps)
    for ID in "$USERS_DIR"/*; do
        ID=${ID##*/}
        case "$ID" in *[!0-9]*) continue ;; esac
        for RANGE in $GAPS; do
            echo "$((ID * 100000 + ${RANGE%-*}))-$((ID * 100000 + ${RANGE#*-}))"
        done
    done
}

# True when the APK declares a service that runs in an isolated process.  Such
# a process opens the APK under a UID that no list of packages can contain.
has_isolated_service() {
    unzip -p "$1" AndroidManifest.xml 2>/dev/null | tr -d '\000' | grep -qa isolatedProcess
}

# --- Property index --------------------------------------------------------

# rename_in_index FILE OLD NEW...
# Renames nodes of /dev/__properties__/property_info, which every app can read,
# once the properties themselves are gone.  bionic searches siblings by name,
# so a NEW name qualifies only if no other name sorts between it and OLD.
rename_in_index() {
    local FILE="$1" OLD="$2" NEW NAMES
    shift 2
    mentions "$OLD" "$FILE" || return 0
    NAMES=$(LC_ALL=C tr -c 'a-zA-Z0-9_.:@-' '\n' < "$FILE")
    for NEW in "$@"; do
        [ "${#NEW}" = "${#OLD}" ] || continue
        echo "$NAMES" | LC_ALL=C awk -v old="$OLD" -v new="$NEW" '
            BEGIN { low = old < new ? old : new; high = (old < new ? new : old) "~" }
            index($0, old) == 1 || $0 == "" { next }
            $0 "" >= low && $0 "" <= high { taken = 1 }
            END { exit taken }' || continue
        replace_in_index "$FILE" "$OLD" "$NEW"
        return
    done
    return 1
}

# replace_in_index FILE OLD NEW: writes only the bytes that differ, because every
# process has the file mapped.
replace_in_index() {
    local OFFSET BYTE
    LC_ALL=C sed "s/$2/$3/g" < "$1" | cmp -l "$1" - 2>/dev/null |
        while read -r OFFSET _ BYTE; do
            # shellcheck disable=SC2059 # the format is an octal escape
            printf "\\$BYTE" | dd of="$1" bs=1 seek=$((OFFSET - 1)) conv=notrunc 2>/dev/null
        done
    ! mentions "$2" "$1"
}

# drop_property_type DIR TYPE: makes the index name another type of the same
# length instead of TYPE, and removes the area of TYPE, which must be empty.  A
# made-up type would not match the SELinux label of its file.
drop_property_type() {
    local TYPE
    [ -f "$1/u:object_r:$2:s0" ] || return 0
    TYPE=$(tr '\000' '\n' < "$1/property_info" | sed -n 's/^u:object_r:\([a-z_]*\):s0$/\1/p' |
        awk -v type="$2" 'length($0) == length(type) && $0 != type { print; exit }')
    [ -n "$TYPE" ] && [ -f "$1/u:object_r:$TYPE:s0" ] || return 1
    replace_in_index "$1/property_info" "$2" "$TYPE" && rm "$1/u:object_r:$2:s0"
}

mentions() {
    "$SYSTEM_GREP" -qaF -e "$1" -- "$2"
}
