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

# --- Localization ----------------------------------------------------------

# The translation catalog is installed with the module:
#   locales/languages.json
#   locales/strings/<language>.xml
LOCALE_DIR="${LOCALE_DIR:-${MODDIR:-${MODPATH:-/data/adb/modules/lineage_hide}}/locales}"
LOCALE_CODE=
LOCALE_FILE=
LOCALE_FALLBACK_FILE=

locale_fallback() {
    local CODE=
    if [ -f "$LOCALE_DIR/languages.json" ]; then
        CODE=$(sed -n 's/^[[:space:]]*"fallback"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' "$LOCALE_DIR/languages.json" | head -n 1)
    fi
    printf '%s' "${CODE:-en}"
}

locale_lower() {
    printf '%s' "$1" | tr '[:upper:]' '[:lower:]'
}

# locale_manifest_code LOWER_CODE: the canonical code from languages.json.
locale_manifest_code() {
    local CODE
    [ -f "$LOCALE_DIR/languages.json" ] || return 1
    while IFS= read -r CODE; do
        [ "$(locale_lower "$CODE")" != "$1" ] || {
            printf '%s' "$CODE"
            return 0
        }
    done <<EOF
$(sed -n 's/^[[:space:]]*"\([^"]*\)"[[:space:]]*:[[:space:]]*{[[:space:]]*"name".*/\1/p' "$LOCALE_DIR/languages.json")
EOF
    return 1
}

# locale_manifest_file CODE: the file listed for CODE, such as strings/de.xml.
locale_manifest_file() {
    [ -f "$LOCALE_DIR/languages.json" ] || return 0
    sed -n "s/^[[:space:]]*\"$1\"[[:space:]]*:[[:space:]]*{[[:space:]]*\"name\".*\"file\"[[:space:]]*:[[:space:]]*\"\([^\"]*\)\".*/\1/p" "$LOCALE_DIR/languages.json" | head -n 1
}

# locale_alias LOWER_LOCALE: an alias from languages.json, if one is given.
locale_alias() {
    [ -f "$LOCALE_DIR/languages.json" ] || return 0
    awk -v key="$1" '
        index($0, "\"" key "\"") {
            line = $0
            if (line !~ /"[a-zA-Z]+(-[a-zA-Z]+)*"[[:space:]]*:[[:space:]]*"/) next
            sub(/^.*:[[:space:]]*"/, "", line)
            sub(/".*$/, "", line)
            print line
            exit
        }' "$LOCALE_DIR/languages.json"
}

# locale_raw [LOCALE]: the system locale as set on the device.
locale_raw() {
    local RAW="${1:-${LINEAGE_LOCALE:-${MODULE_LOCALE:-}}}" LANGUAGE REGION
    [ -n "$RAW" ] || RAW=$(getprop persist.sys.locale 2>/dev/null)
    [ -n "$RAW" ] || RAW=$(getprop ro.product.locale 2>/dev/null)
    if [ -z "$RAW" ]; then
        LANGUAGE=$(getprop ro.product.locale.language 2>/dev/null)
        REGION=$(getprop ro.product.locale.region 2>/dev/null)
        [ -z "$LANGUAGE" ] || RAW="$LANGUAGE${REGION:+-$REGION}"
    fi
    [ -n "$RAW" ] || RAW="${LC_ALL:-${LANG:-${LC_MESSAGES:-}}}"
    printf '%s' "$RAW"
}

# locale_normalize LOCALE: canonical language code, or the configured fallback.
locale_normalize() {
    local RAW LOWER CANDIDATE CODE LANGUAGE
    RAW=$(printf '%s' "$1" | sed -e 's/[.@].*$//' | tr '_' '-')
    LOWER=$(locale_lower "$RAW")
    case "$LOWER" in
        in | in-*) LOWER="id${LOWER#in}" ;;
        iw | iw-*) LOWER="he${LOWER#iw}" ;;
        ji | ji-*) LOWER="yi${LOWER#ji}" ;;
    esac
    if [ -n "$LOWER" ] && CODE=$(locale_manifest_code "$LOWER" 2>/dev/null); then
        printf '%s' "$CODE"
        return
    fi
    case "$LOWER" in
        zh-hant-hk* | zh-hant-mo* | zh-hk* | zh-mo*) CANDIDATE=zh-HK ;;
        zh-hant* | zh-tw*) CANDIDATE=zh-TW ;;
        zh*) CANDIDATE=zh-CN ;;
        *) CANDIDATE= ;;
    esac
    if [ -n "$CANDIDATE" ] &&
        CODE=$(locale_manifest_code "$(locale_lower "$CANDIDATE")" 2>/dev/null); then
        printf '%s' "$CODE"
        return
    fi
    if [ -n "$LOWER" ]; then
        CODE=$(locale_alias "$LOWER")
        if [ -n "$CODE" ] && CODE=$(locale_manifest_code "$(locale_lower "$CODE")" 2>/dev/null); then
            printf '%s' "$CODE"
            return
        fi
    fi
    LANGUAGE=${LOWER%%-*}
    if [ -n "$LANGUAGE" ] && [ "$LANGUAGE" != "$LOWER" ]; then
        if CODE=$(locale_manifest_code "$LANGUAGE" 2>/dev/null); then
            printf '%s' "$CODE"
            return
        fi
        CODE=$(locale_alias "$LANGUAGE")
        if [ -n "$CODE" ] && CODE=$(locale_manifest_code "$(locale_lower "$CODE")" 2>/dev/null); then
            printf '%s' "$CODE"
            return
        fi
    fi
    locale_fallback
}

# locale_init [LOCALE]: selects the language pack for this system.
# shellcheck disable=SC2120 # tests pass a locale explicitly
locale_init() {
    local CODE FILE FALLBACK
    CODE=$(locale_normalize "$(locale_raw "${1:-}")")
    FALLBACK=$(locale_fallback)
    FILE=$(locale_manifest_file "$CODE")
    [ -n "$FILE" ] || FILE="strings/$CODE.xml"
    LOCALE_CODE="$CODE"
    LOCALE_FILE="$LOCALE_DIR/$FILE"
    LOCALE_FALLBACK_FILE="$LOCALE_DIR/strings/$FALLBACK.xml"
    [ -f "$LOCALE_FILE" ] || LOCALE_FILE="$LOCALE_FALLBACK_FILE"
}

# locale_lookup_file FILE KEY: prints the value of KEY from one language pack.
locale_lookup_file() {
    local VALUE
    [ -f "$1" ] || return 1
    VALUE=$(awk -v key="$2" '
        {
            pat = "<string name=\"" key "\">"
            pos = index($0, pat)
            if (!pos) next
            text = substr($0, pos + length(pat))
            end = index(text, "</string>")
            if (!end) next
            print substr(text, 1, end - 1)
            exit
        }' "$1")
    [ -n "$VALUE" ] || return 1
    printf '%s' "$VALUE" |
        sed -e 's/&lt;/</g' -e 's/&gt;/>/g' -e 's/&quot;/"/g' -e "s/&apos;/'/g" -e 's/&amp;/\&/g'
}

# locale_string KEY [ARG...]: a localized message, formatted with ARG.
locale_string() {
    local KEY="$1" VALUE
    shift
    [ -n "${LOCALE_FILE:-}" ] || locale_init
    VALUE=$(locale_lookup_file "$LOCALE_FILE" "$KEY") ||
        VALUE=$(locale_lookup_file "$LOCALE_FALLBACK_FILE" "$KEY") ||
        VALUE="$KEY"
    if [ $# -eq 0 ]; then
        printf '%s' "$VALUE"
    else
        # shellcheck disable=SC2059 # translation templates use %s placeholders
        printf "$VALUE" "$@"
    fi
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

# crashed_apps COMMAND... < output of app_starts: the names of those that the log of
# crashes, which COMMAND prints, mentions.
crashed_apps() {
    local ID NAME CRASHED
    CRASHED=" $("$@" | sed -n 's/.*[Pp][Ii][Dd]: \([0-9]*\).*/\1/p' | tr '\n' ' ')"
    while read -r ID NAME; do
        case "$CRASHED" in *" $ID "*) echo "$NAME" ;; esac
    done | sort -u
}

# every_app_dies FILE COMMAND...: watches, for up to two minutes, the log in FILE.
# True if several apps that have started with the module have crashed and none has
# lived for ten seconds.  A single app that stays is proof enough of the contrary, so
# FILE has to be complete: Android's own log keeps only a few seconds of a boot.
every_app_dies() {
    local ROUND STARTS RUNNING BEFORE='' ID FILE="$1"
    shift
    for ROUND in 1 2 3 4 5 6 7 8 9 10 11 12; do
        sleep "${WATCH_INTERVAL:-10}"
        STARTS=$(app_starts < "$FILE")
        RUNNING=" $(echo "$STARTS" | running_apps | tr '\n' ' ')"
        for ID in $BEFORE; do
            case "$RUNNING" in *" $ID "*) return 1 ;; esac
        done
        BEFORE=$RUNNING
        [ "$ROUND" -lt 4 ] || [ "$(echo "$STARTS" | crashed_apps "$@" | wc -l)" -lt 2 ] || return 0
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
    "${JQ:-$DIR/bin/jq}" -r '.[$ARGS.positional[]] | .[]?' "$DIR/config.json" --args "$@"
}

# update_config DIR ARGUMENTS...: runs jq on DIR/config.json.
update_config() {
    local DIR="$1"
    shift
    if "${JQ:-$DIR/bin/jq}" "$@" "$DIR/config.json" > "$DIR/config.json.new" &&
        [ -s "$DIR/config.json.new" ] && chmod 0644 "$DIR/config.json.new"; then
        if cmp -s "$DIR/config.json.new" "$DIR/config.json"; then
            rm "$DIR/config.json.new"
        else
            # Otherwise the file can be empty after a loss of power.
            sync "$DIR/config.json.new"
            mv -f "$DIR/config.json.new" "$DIR/config.json"
        fi
    else
        rm -f "$DIR/config.json.new"
        return 1
    fi
}

# merge_config DIR OLD DEFAULTS: gives the new DIR/config.json the settings of OLD, that
# of the installed version.  Lists and tables keep what the user has added, changed and
# removed since DEFAULTS, which that version came with, and follow the new defaults
# otherwise.
merge_config() {
    # versionCode 1 emptied the tables of 4.0, and added entries of its own to the redirections.
    # Both versions could list libstagefright.so, which must stay visible.
    update_config "$1" --slurpfile old "$2" --slurpfile was "$3" '
        def list: if type == "array" then . else [] end;
        def table: if type == "object" then . else {} end;
        . as $new | $old[0] as $old | $was[0] as $was | ($old | has("rom_names")) as $chosen |
        reduce keys[] as $key (.;
            $new[$key] as $now | $was[$key] as $before | $old[$key] as $current |
            if ($old | has($key) | not) then .
            elif $key == "exclude_packages" then .[$key] = ($current | list)
            elif ($now | type) == "array" then
                .[$key] = (($current | list) - (($before | list) - $now) + ($now - ($before | list)) | unique)
            elif ($now | type) == "object" then
                if ($current | table) == {} and ($chosen | not) then .
                else .[$key] = ($now | with_entries(select(.key as $name |
                        ($before | table | has($name) | not) or ($current | table | has($name))))) +
                    ($current | table | with_entries(select(.value != ($before | table)[.key]))) end
            elif $chosen and ($current | type) == ($now | type) then .[$key] = $current
            else . end) |
        .susfs_hide_paths |= map(select(type == "string" and (endswith("/libstagefright.so") | not))) |
        .susfs_redir_paths |= map(select(type == "array" and length == 2 and all(.[]; type == "string") and
            (.[1] | startswith("/data/system/lineage_hide/") | not))) |
        # In these versions, SUSFS hid nothing from excluded apps.
        if $chosen then . else .susfs_visible_packages = (.susfs_visible_packages + .exclude_packages | unique) end'
}

# hide_services SECONDS: see zygisk/main/java/com/lineage_hide/module/HideServices.java.
hide_services() {
    # shellcheck disable=SC2046 # names without spaces
    set -- "$1" $(cat "$MODDIR/hidden_services")
    [ $# -eq 1 ] || CLASSPATH="$MODDIR/classes.dex" /system/bin/app_process /system/bin \
        com.lineage_hide.module.HideServices "$@" >/dev/null 2>&1
}

# check_config DIR: replaces a DIR/config.json that is damaged, by an edit for example.
check_config() {
    is_object() { "${JQ:-$DIR/bin/jq}" -e 'type == "object"' "$1" >/dev/null 2>&1; }
    local DIR="$1"
    ! is_object "$1/config.json" && is_object "$1/config_defaults.json" || return 0
    log "config.json is not valid; it is now called config.json.invalid, and the defaults apply"
    mv -f "$1/config.json" "$1/config.json.invalid"
    cp "$1/config_defaults.json" "$1/config.json"
}

# --- SUSFS -----------------------------------------------------------------

SUSFS_TOOL="${SUSFS_TOOL:-/data/adb/ksu/bin/ksu_susfs}"
[ -x "$SUSFS_TOOL" ] || [ ! -x /data/adb/ap/bin/ksu_susfs ] || SUSFS_TOOL=/data/adb/ap/bin/ksu_susfs
KSUD="${KSUD:-/data/adb/ksud}"

# ksu_susfs COMMAND ARGUMENTS...: the tool of SUSFS, which some root managers have
# in their own program instead, as "ksud susfs add-sus-path PATH".
ksu_susfs() {
    local COMMAND="$1"
    if [ -x "$SUSFS_TOOL" ]; then
        "$SUSFS_TOOL" "$@"
        return
    fi
    [ $# = 0 ] || shift
    if [ "$COMMAND" = show ]; then
        COMMAND="${1#enabled_}"
        shift
    fi
    "$KSUD" susfs "$(echo "$COMMAND" | tr _ -)" "$@"
}

# The version of the kernel's part, such as 2.4.0; nothing if it does not answer.
susfs_version() {
    ksu_susfs show version 2>/dev/null | sed -n 's/^v\{0,1\}\([0-9][0-9]*[.][0-9.]*\).*/\1/p' | head -n 1
}

# susfs_is_from MAJOR MINOR: true for this version and later ones.
susfs_is_from() {
    susfs_version | awk -F . -v major="$1" -v minor="$2" '
        { new = $1 + 0 > major || $1 + 0 == major && $2 + 0 >= minor }
        END { exit !new }'
}

# Tools of early versions print their help and report success for everything they
# do not know, or have other arguments for.
susfs_reports_errors() {
    ! ksu_susfs no_such_command >/dev/null 2>&1
}

# susfs_knows COMMAND: true if the help of the tool names it.
susfs_knows() {
    if [ -x "$SUSFS_TOOL" ]; then
        "$SUSFS_TOOL" 2>&1
    else
        "$KSUD" susfs --help 2>&1 | tr - _
    fi | grep -qF -- "$1"
}

# susfs_has NAME: true if the kernel was built with this part, such as SUS_MAP.
susfs_has() {
    ksu_susfs show enabled_features 2>/dev/null | grep -q "$1"
}

# susfs_takes_paths: the kernel answers, and the tool can hide something.  "ksud susfs" of
# KernelSU Next only tells the version, also of the loadable SUSFS that it comes with.
susfs_takes_paths() {
    [ -n "$(susfs_version)" ] && susfs_knows add_sus_path
}

SUSFS_PROC="${SUSFS_PROC:-/proc/susfs}"

# susfs_quiet: SUSFS writes each of its false answers to the kernel log, with the real path,
# and an app can read the lines about itself.
susfs_quiet() {
    if susfs_takes_paths; then
        ! susfs_knows enable_log || ksu_susfs enable_log 0 >/dev/null 2>&1
    elif [ -w "${SUSFS_PROC}_enable_log" ]; then
        echo 0 > "${SUSFS_PROC}_enable_log"
    fi
}

# susfs_is_available: there is a way to hide files, with the tool or with the files that
# a loadable SUSFS has in /proc.
susfs_is_available() {
    susfs_takes_paths || [ -w "${SUSFS_PROC}_path" ]
}

# switched_browser_off OLD_MODULE: true if a versionCode 1 or 21 module is installed there,
# which disabled the ROM's browser, or if the versionCode 1 module was removed.  It has no
# uninstall.sh, so its folder is still there.
switched_browser_off() {
    [ ! -d "$TEST_ROOT/data/system/lineage_hide" ] || return 0
    [ ! -e "$1/hide-files.sh" ] && grep -qsE '^versionCode=(1|21)[[:space:]]*$' "$1/module.prop"
}

# disabled_by_shell PACKAGE: true if "pm disable" has done it, not the user in the settings.
disabled_by_shell() {
    dumpsys package "$1" | awk '
        /^ *User [0-9]+:/ { found = / User 0:/ && / enabled=2( |$)/ }
        found && /lastDisabledCaller: shell:/ { result = 1 }
        END { exit !result }'
}

HYBRID_MOUNT=/data/adb/metamodule/hybrid-mount
NOMOUNT=/data/adb/metamodule/bin/nm

# --- VFS redirection -------------------------------------------------------

# Prints the available backend: "hybrid" (Hybrid Mount), "nomount" (NoMount)
# or nothing.  Both redirect paths inside the kernel without a visible mount.
vfs_backend() {
    if [ -x "$HYBRID_MOUNT" ]; then
        echo hybrid
    elif [ -x "$NOMOUNT" ] && "$NOMOUNT" rule list >/dev/null 2>&1; then # not in its first versions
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

# LineageOS adds a symbol to libstagefright.so, and ROMs based on it have it, too.  With
# one of the backends above, all processes get a copy without it, zygote included, so
# what an app finds in its memory agrees with the file.  Without a backend, or where the
# file is part of an APEX, only the apps get a copy; see hide-files.sh.
MEDIA_SYMBOL=_ZN7android15ANetworkSession10threadLoopEv

# media_libraries: the files that have it.
media_libraries() {
    local FILE
    for FILE in "$TEST_ROOT"/system/lib*/libstagefright.so \
        "$TEST_ROOT"/apex/com.android.media/lib*/libstagefright.so; do
        [ ! -f "$FILE" ] || ! mentions "$MEDIA_SYMBOL" "$FILE" || echo "${FILE#"$TEST_ROOT"}"
    done
}

# patch_libraries MODDIR: makes the copies that all processes get from the next start on.
patch_libraries() {
    local FILE
    [ -n "$(vfs_backend)" ] || return 0
    media_libraries | grep '^/system/' | while IFS= read -r FILE; do
        [ -f "$1/libraries$FILE" ] || patch_library "$1" "$FILE" || log "$FILE cannot be patched and keeps a symbol of the ROM"
    done
}

# patch_library MODDIR FILE: puts a copy of FILE without the symbol into the module.
patch_library() {
    local STAGED="$1/.staged"
    rm -f "$STAGED"
    "$1/bin/rename_symbol" "$TEST_ROOT$2" -o "$STAGED" --skip-unchanged >/dev/null 2>&1 && [ -s "$STAGED" ] || {
        rm -f "$STAGED"
        return 1
    }
    place_library "$1" "$STAGED" "$2" "$(checksum "$TEST_ROOT$2")"
}

# place_library MODDIR STAGED FILE CHECKSUM: the last one is that of the original.  Notes
# it in library_sums, together with that of the copy.
place_library() {
    local COPY="$1/libraries$3"
    # With the default label the codec and face unlock services cannot load it.
    # The media server then waits for them, and the shared storage for it.
    mkdir -p "${COPY%/*}" && chown 0:0 "$2" && chmod 0644 "$2" &&
        chcon u:object_r:system_lib_file:s0 "$2" || return 1
    {
        awk -F '\t' -v file="$3" '$1 != file' "$1/library_sums" 2>/dev/null
        printf '%s\t%s\t%s\n' "$3" "$4" "$(checksum "$2")"
    } > "$1/library_sums.new"
    mv -f "$1/library_sums.new" "$1/library_sums" && mv -f "$2" "$COPY"
}

# library_note MODDIR FILE COLUMN: 2 is the checksum of the original, 3 that of the copy.
library_note() {
    awk -F '\t' -v file="$2" -v column="$3" '$1 == file { print $column }' "$1/library_sums" 2>/dev/null
}

checksum() {
    sha256sum < "$1" | cut -d ' ' -f 1
}

# keep_library OLD_COPY OLD_MODDIR MODDIR FILE: takes the patched copy over from an
# installed version if FILE still shows it, because the backend cannot remove its rule.
keep_library() {
    local ORIGINAL
    [ -f "$1" ] && cmp -s "$1" "$TEST_ROOT$4" || return 1
    ORIGINAL=$(library_note "$2" "$4" 2)
    [ -n "$ORIGINAL" ] && cp "$1" "$3/.staged" && place_library "$3" "$3/.staged" "$4" "$ORIGINAL"
}

# mount_libraries MODDIR: gives the copies to all processes.  An OTA replaces an original
# together with everything it is linked against, and an outdated or damaged copy could
# keep Android from booting.  So a copy is only used if it was made from this original
# and is complete.  boot-completed.sh makes a new one.
mount_libraries() {
    local FILE
    find "$1/libraries" -type f 2>/dev/null | while IFS= read -r FILE; do
        FILE="${FILE#"$1/libraries"}"
        # Root managers can restart Android without the kernel, which keeps the rules.
        ! cmp -s "$1/libraries$FILE" "$TEST_ROOT$FILE" || continue
        if [ -f "$TEST_ROOT$FILE" ] && [ "$(checksum "$TEST_ROOT$FILE")" = "$(library_note "$1" "$FILE" 2)" ] &&
            [ "$(checksum "$1/libraries$FILE")" = "$(library_note "$1" "$FILE" 3)" ]; then
            vfs_rule_add "$FILE" "$1/libraries$FILE" >/dev/null 2>&1 || log "$FILE keeps a symbol of the ROM"
        else
            rm -f "$1/libraries$FILE"
        fi
    done
}

# --- Earlier versions ------------------------------------------------------

# Earlier versions kept files in /data/system, where any app can look for them.
remove_old_files() {
    local FILE
    rm -rf "$TEST_ROOT/data/system/lineage_hide"
    for FILE in "$TEST_ROOT/data/system/pm" "$TEST_ROOT/data/system/service"; do
        if grep -qsF 'id -u) -lt 10000' "$FILE"; then rm -f "$FILE" "${FILE}_"; fi
    done
}

# --- Build identity --------------------------------------------------------

# True for a stock release fingerprint:
# brand/product/device:release/id/incremental:user/release-keys
is_stock_fingerprint() {
    local PRODUCT DEVICE PREFIX
    case "$1" in
        *[[:space:]]*|*/*/*/*/*/*/*) return 1 ;;
        ?*/?*/?*:?*/?*/?*:user/release-keys)
            # The ROM's product is called custom_tegu, for example.
            PRODUCT=${1#*/}
            DEVICE=${PRODUCT#*/}
            PREFIX=$(product_prefix "${PRODUCT%%/*}-user" "${DEVICE%%:*}")
            { [ -z "$PREFIX" ] || [ "$PREFIX" != "$(rom_product_prefix)" ]; } &&
                ! echo "$1" | grep -qiE "$(rom_name_pattern)"
            return ;;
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
    local PREFIX
    PREFIX=$(product_prefix "$2-user" "$3")
    echo "$1/${2#"$PREFIX"}/$3:$4/$5/$6:user/release-keys" | without_rom_names
}

# describe_build FINGERPRINT: the ro.build.description that goes with it.
describe_build() {
    echo "$1" | sed -nE 's#^[^/]*/([^/]*)/[^:]*:([^/]*)/([^/]*)/([^:]*):([^/]*)/(.*)$#\1-\5 \2 \3 \4 \6#p'
}

# replace_file NEW FILE: puts the content of NEW into FILE, keeping owner, mode
# and SELinux label.  FILE is swapped in by rename() after the copy has been
# verified; a write that fails halfway must not leave a truncated file.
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

# backup FILE NEW: keeps the original for uninstall.sh together with the checksum of the
# version that replaces it.  A file that already is our own version keeps its older backup.
backup() {
    local BACKUP="$STATE_DIR/backup$1"
    mkdir -p "${BACKUP%/*}"
    if [ ! -f "$BACKUP" ] || [ "$(sha256sum < "$1")" != "$(cat "$BACKUP.patched" 2>/dev/null)" ]; then
        cp "$1" "$BACKUP" || return 1
    fi
    sha256sum < "$2" > "$BACKUP.patched"
}

# is_patched FILE: false after an update of its owner has replaced FILE.
is_patched() {
    [ -f "$STATE_DIR/backup$1" ] && [ -f "$1" ] &&
        [ "$(sha256sum < "$1")" = "$(cat "$STATE_DIR/backup$1.patched" 2>/dev/null)" ]
}

# restore FILE: puts the original back.
restore() {
    is_patched "$1" && replace_file "$STATE_DIR/backup$1" "$1"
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
    OVERLAY=$(for NAME in "$TEST_ROOT"/product/overlay/*.apk "$TEST_ROOT"/vendor/overlay/*.apk; do
        echo "${NAME#"$TEST_ROOT"/}"
    done | grep -viE "$(rom_name_pattern)|gms|__|[*]" | sed 's/[0-9]*[.]apk$//' |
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
    awk -v list="$1" -v pattern="$(rom_name_pattern)" '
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

# Prefix of the system partitions; tests point it to a scratch tree.  It must not have
# a name that the installers of root managers use, such as SYSTEM_ROOT.
TEST_ROOT="${TEST_ROOT:-}"
SYSTEM_GREP=/system/bin/grep
[ -x "$SYSTEM_GREP" ] || SYSTEM_GREP="grep"

# The module knows no ROM by itself.  write_rom_lists notes its names, such as
# "lineage", from the certificate and the packages of the device and from
# config.json, one per line and in lower case.
ROM_NAME_LIST="${ROM_NAME_LIST:-${MODPATH:-${MODDIR:-/data/adb/modules/lineage_hide}}/rom_names}"
ROM_TYPE_LIST="${ROM_NAME_LIST%/*}/rom_types"
# Names that are also ordinary words; these count only as whole words.
ROM_WORD_LIST="${ROM_NAME_LIST%/*}/rom_words"
# "omni" if the product is called omni_tegu.  The names of properties may contain it.
ROM_PRODUCT_LIST="${ROM_NAME_LIST%/*}/rom_products"
# What to search for in the contents of files.
ROM_TEXT_LIST="${ROM_NAME_LIST%/*}/rom_texts"

# The names as an extended regular expression.  An empty one would match everything.
rom_name_pattern() {
    if [ -s "$ROM_NAME_LIST" ]; then
        {
            sed 's/[.]/[.]/g' "$ROM_NAME_LIST"
            sed 's/.*/(^|[^a-z])&([^a-z]|$)/' "$ROM_WORD_LIST" 2>/dev/null
        } | tr '\n' '|' | sed 's/|$//'
    else
        echo "no name of a ROM is known"
    fi
}

# rom_property_pattern: the same for the names of properties.  A word or a product counts
# only outside of the vendor's own: vendor.battery.voltage is not that of a ROM.
rom_property_pattern() {
    local START='^((ro|persist|sys|debug|init|svc|build|product|system|system_ext|boottime|com|org)[.])*'
    if [ -s "$ROM_NAME_LIST" ]; then
        {
            sed 's/[.]/[.]/g' "$ROM_NAME_LIST"
            sed "s/.*/$START&/" "$ROM_WORD_LIST" 2>/dev/null
            sed "s/.*/$START&([._]|\$)/" "$ROM_PRODUCT_LIST" 2>/dev/null
        } | tr '\n' '|' | sed 's/|$//'
    else
        echo "no name of a ROM is known"
    fi
}

# rom_label_pattern: the same for one part of such a name, between two dots.
rom_label_pattern() {
    {
        tr '.' '\n' < "$ROM_NAME_LIST" | sed 's/.*/^&$/' # of ro.modversion, for example
        grep -vF . "$ROM_NAME_LIST"
        sed 's/^/^/' "$ROM_WORD_LIST" 2>/dev/null
        sed 's/.*/^&(_|$)/' "$ROM_PRODUCT_LIST" 2>/dev/null
    } | tr '\n' '|' | sed 's/|$//'
}

# rom_traces < output of getprop: "name<TAB>PROPERTY" if the name of the property is
# that of a ROM, and "value<TAB>PROPERTY" if only its value names one.
rom_traces() {
    awk -F '[][]' -v name="$(rom_property_pattern)" -v value="$(rom_name_pattern)" \
        -v vendor_value="$(ROM_WORD_LIST=/dev/null rom_name_pattern)" '
        !match($0, /: \[/) { next }
        tolower($2) ~ name { print "name\t" $2; next }
        tolower(substr($0, RSTART)) ~ ($2 ~ /(^|[.])vendor[.]/ ? vendor_value : value) { print "value\t" $2 }'
}

# rom_texts NAMES WORDS: in the contents of a file, an ordinary word counts only as a
# part of another name, such as org.evolution.settings or evolution_tegu.
rom_texts() {
    cat "$1"
    sed 's/.*/.&\n_&\n\/&\n&_\n&\//' "$2"
}

# without_rom_names < values
without_rom_names() {
    local NAME
    set -- -e ''
    [ ! -f "$ROM_NAME_LIST" ] ||
        while IFS= read -r NAME; do set -- "$@" -e "s/${NAME}[_-]?//gI"; done < "$ROM_NAME_LIST"
    [ ! -f "$ROM_WORD_LIST" ] ||
        while IFS= read -r NAME; do
            # With one of the separators, if there are two.
            set -- "$@" -e "s/(^|[^a-z])${NAME}[_-]/\\1/gI" -e "s/[.]${NAME}[.]/./gI" -e "s#/${NAME}/#/#gI" \
                -e "s/(^|[^a-z])${NAME}([^a-z]|\$)/\\1\\2/gI"
        done < "$ROM_WORD_LIST"
    sed -E "$@"
}

# product_prefix FLAVOR DEVICE: "lineage_" for lineage_tegu-userdebug, which is how
# ROMs name their products.  Manufacturers have used the others here.
product_prefix() {
    local PREFIX="${1%-*}"
    [ -n "$2" ] || return 0
    case "$PREFIX" in ?*_"$2") PREFIX=${PREFIX%"$2"} ;; *) return 0 ;; esac
    case "$PREFIX" in full_|generic_|sdk_|sys_|vnd_|*[!a-z0-9_]*) ;; *) echo "$PREFIX" ;; esac
}

# That of the installed ROM, by the file, because this module changes the property.
rom_product_prefix() {
    product_prefix "$(sed -n 's/^ro[.]build[.]flavor=//p' "$TEST_ROOT/system/build.prop" 2>/dev/null)" "$(rom_device)"
}

# rename_product PATTERN PREFIX DEVICE: lineage_tegu becomes tegu in the values of the
# properties whose name matches.
rename_product() {
    local NAME
    getprop | awk -F '[][]' -v pattern="$1" -v product="$2$3" '
        $2 ~ pattern && match($0, /: \[/) && index(substr($0, RSTART), product) { print $2 }
    ' | while IFS= read -r NAME; do
        resetprop -n "$NAME" "$(getprop "$NAME" | sed "s/$2$3/$3/g")"
    done
}

# The device by the name that the ROM uses: ro.lineage.device, for example.
rom_device() {
    local NAME DEVICE=
    [ ! -f "$ROM_NAME_LIST" ] || while IFS= read -r NAME; do
        DEVICE=$(sed -n "s/^ro[.]${NAME}[.]device=//p" "$TEST_ROOT/system/build.prop" 2>/dev/null)
        [ -n "$DEVICE" ] || DEVICE=$(getprop "ro.$NAME.device")
        [ -z "$DEVICE" ] || break
    done < "$ROM_NAME_LIST"
    [ -n "$DEVICE" ] || DEVICE=$(getprop ro.product.device)
    echo "$DEVICE"
}

# rom_property_types: the SELinux types that the ROM has added for its properties,
# each with another type of the same length.
rom_property_types() {
    cat "$TEST_ROOT"/*/etc/selinux/*_property_contexts 2>/dev/null |
        awk -v pattern="$(rom_property_pattern)" '
            $1 ~ /^#/ || $2 !~ /^u:object_r:/ { next }
            {
                split($2, label, ":")
                if (tolower($1) ~ pattern) rom[label[3]]++; else other[label[3]]++
            }
            END {
                for (type in rom) {
                    # ro.modversion, for instance, may have the type as well.
                    if (rom[type] <= other[type]) continue
                    best = ""
                    for (name in other)
                        if (length(name) == length(type) && !(name in rom) && (best == "" || name < best)) best = name
                    if (best != "") print type "\t" best
                }
            }'
}

# shared_labels: the parts of the names that other properties have.
shared_labels() {
    cat "$TEST_ROOT"/*/etc/selinux/*_property_contexts 2>/dev/null |
        awk -v pattern="$(rom_property_pattern)" '
            $1 ~ /^#/ || $2 !~ /^u:object_r:/ || tolower($1) ~ pattern { next }
            {
                count = split($1, label, ".")
                for (i = 1; i <= count; i++) if (label[i] != "" && !seen[label[i]]++) print label[i]
            }'
}

# rom_constants: the ro. properties with such a type or a name of the ROM.
rom_constants() {
    getprop -Z | awk -F '[]:[]' -v list="$ROM_TYPE_LIST" -v pattern="$(rom_property_pattern)" '
        BEGIN {
            while ((getline line < list) > 0) {
                sub(/\t.*/, "", line)
                rom[line] = 1
            }
        }
        $2 ~ /^ro[.]/ && ($7 in rom || tolower($2) ~ pattern) { print $2 }'
}

# rom_name_guesses < build.prop: "lineage_tegu-userdebug" comes from a ROM that
# calls itself "lineage", perhaps.
rom_name_guesses() {
    sed -n 's/^ro[.]build[.]flavor=\(.*\)_[^_-]*-[a-z]*$/guess:\1/p' | tr '[:upper:]' '[:lower:]' |
        grep -vE 'aosp|generic|sdk|full' | sort -u
}

# rom_facts DIR NAME...: runs RomPackages.java.
rom_facts() {
    local DIR="$1"
    shift
    # A service that it asks may never answer.
    CLASSPATH="$DIR/classes.dex" timeout 120 /system/bin/app_process /system/bin \
        com.lineage_hide.module.RomPackages "$@" 2>"$DIR/.errors"
}

# values KIND < output of rom_facts
values() {
    awk -F '\t' -v kind="$1" '$1 == kind { print $2 }'
}

# The launcher of every user.  It has to list all apps, and its icons come from their files.
home_apps() {
    local USER_ID
    for USER_ID in "$USERS_DIR"/*; do
        USER_ID=${USER_ID##*/}
        case "$USER_ID" in *[!0-9]*) continue ;; esac
        # The flags find launchers of users who have not unlocked the device yet, too.
        /system/bin/cmd package resolve-activity --brief --query-flags 0xC0000 --user "$USER_ID" \
            -a android.intent.action.MAIN -c android.intent.category.HOME 2>/dev/null
    done | home_packages
}

# home_packages < output of "cmd package resolve-activity --brief".  Without a choice of the
# user, the answer is a dialog of the package "android".
home_packages() {
    sed -nE 's#^([A-Za-z][A-Za-z0-9_]*([.][A-Za-z0-9_]+)+)/[A-Za-z0-9_.$]+$#\1#p' | sort -u
}

# Writes what belongs to the ROM to directory $1, for the Zygisk part and for
# hide-files.sh.  Fails, and keeps the previous lists, if PackageManager does not
# answer.
write_rom_lists() {
    # The WebUI can ask for new lists while boot-completed.sh still writes them.
    mkdir -p "$STATE_DIR"
    (
        flock 8
        find_rom_lists "$1"
    ) 8> "$STATE_DIR/lists.lock"
}

find_rom_lists() {
    local FACTS LIST PRODUCT
    # Now, because a name that is added from here on is not in these lists.
    config_list "$1" rom_names > "$1/names_used.new"
    # shellcheck disable=SC2046 # names without spaces
    set -- "$1" $(config_list "$1" rom_names | grep -xE '[A-Za-z0-9_.-]{4,}' | tr '[:upper:]' '[:lower:]') \
        $(cat "$TEST_ROOT"/system/build.prop "$TEST_ROOT"/product/etc/build.prop \
            "$TEST_ROOT"/vendor/build.prop 2>/dev/null | rom_name_guesses)
    PRODUCT=$(rom_product_prefix)
    [ -z "$PRODUCT" ] || set -- "$@" --custom
    PRODUCT=${PRODUCT%_}
    # The manufacturer's own part of the system may use the word, too.
    [ "$PRODUCT" != aosp ] && ! grep -qs "^ro[.]${PRODUCT:-.}[._]" "$TEST_ROOT/vendor/build.prop" \
        "$TEST_ROOT/odm/etc/build.prop" || PRODUCT=
    FACTS=$(rom_facts "$@")
    [ ! -s "$1/.errors" ] || log "RomPackages: $(grep -m 1 -E 'Exception|Error' "$1/.errors")"
    rm -f "$1/.errors"
    [ -n "$(echo "$FACTS" | values system)" ] || return 1
    HOME_APPS=$(home_apps)
    echo "$FACTS" | values name > "$1/rom_names.new"
    echo "$FACTS" | values word > "$1/rom_words.new"
    echo "$PRODUCT" | grep . > "$1/rom_products.new"
    rom_texts "$1/rom_names.new" "$1/rom_words.new" > "$1/rom_texts.new"
    echo "$FACTS" | values signer > "$1/rom_signers.new"
    echo "$FACTS" | values certificate > "$1/rom_certificates.new"
    (
        ROM_NAME_LIST="$1/rom_names.new" ROM_WORD_LIST="$1/rom_words.new" ROM_PRODUCT_LIST="$1/rom_products.new"
        rom_property_types
    ) > "$1/rom_types.new"
    echo "$FACTS" | values hidden > "$1/hidden_packages.txt.new"
    echo "$FACTS" | values uid > "$1/hidden_uids.new"
    echo "$FACTS" | values app_id > "$1/hidden_app_ids.new"
    echo "$FACTS" | values path > "$1/hidden_paths.txt.new"
    echo "$FACTS" | values needed > "$1/needed_files.new"
    echo "$FACTS" | values own > "$1/own_files.new"
    {
        echo "$FACTS" | values service
        echo "$FACTS" | values "done" | grep -qx services || cat "$1/hidden_services" 2>/dev/null
    } | sort -u > "$1/hidden_services.new"
    # Without a complete list, system_server could hide what the framework needs.
    ! echo "$FACTS" | values "done" | grep -qx framework || {
        # An OTA replaces the framework; see post-fs-data.sh, which has noted this
        # build before other modules could change it.
        echo "# $(cat "$1/framework_build" 2>/dev/null || build_id)"
        echo "$FACTS" | values framework
    } > "$1/framework_names.new"
    # The previous list serves as well as long as the ROM is the same.
    ! echo "$FACTS" | values "done" | grep -qx readers ||
        echo "$FACTS" | values reader > "$1/property_readers.new"
    # Packages that see everything, the files included: the ROM's own apps would break
    # otherwise, and others show the names and icons of all apps.
    {
        echo "$FACTS" | values system
        echo "$HOME_APPS"
    } | grep . | sort -u > "$1/system_packages.new" || return 1
    for LIST in system_packages rom_names rom_words rom_products rom_texts rom_signers rom_certificates rom_types hidden_packages.txt hidden_uids hidden_app_ids hidden_paths.txt hidden_services \
        framework_names needed_files own_files property_readers names_used; do
        [ ! -f "$1/$LIST.new" ] || replace_list "$1/$LIST"
    done
    write_visible_packages "$1"
    # The root manager loads these rules at the next start.
    {
        grep -v '^deny untrusted_app_all ' "$1/sepolicy.rule" 2>/dev/null
        rom_service_rules "$1/hidden_services"
    } > "$1/sepolicy.rule.new" && replace_list "$1/sepolicy.rule"
}

# replace_list FILE: puts FILE.new in the place of FILE if it is different.
replace_list() {
    if cmp -s "$1.new" "$1"; then
        rm -f "$1.new"
        return
    fi
    chmod 0644 "$1.new"
    # Otherwise the file can be empty after a loss of power.
    sync "$1.new"
    mv -f "$1.new" "$1"
}

# rom_service_rules LIST: a ROM can let all apps find one of its services, as LineageOS does
# with its profiles, and native code then gets it without passing any filter.  Covers the
# SELinux types that only services in LIST have.
rom_service_rules() {
    cat "$TEST_ROOT"/system/etc/selinux/*service_contexts "$TEST_ROOT"/system_ext/etc/selinux/*service_contexts \
        "$TEST_ROOT"/product/etc/selinux/*service_contexts "$TEST_ROOT"/vendor/etc/selinux/*service_contexts \
        "$TEST_ROOT"/odm/etc/selinux/*service_contexts 2>/dev/null | awk '
        FILENAME != "-" { hidden[$1] = 1; next }
        /^[^#]/ && split($2, label, ":") >= 4 { if ($1 in hidden) own[label[3]] = 1; else other[label[3]] = 1 }
        END { for (type in own) if (!(type in other)) print "deny untrusted_app_all " type " service_manager find" }
    ' "$1" - | sort
}

# write_visible_packages DIR: the packages that get unfiltered answers.
write_visible_packages() {
    preinstalled_and "$1" exclude_packages > "$1/visible_packages.new" && replace_list "$1/visible_packages"
}

# preinstalled_and DIR KEY: the preinstalled packages, and those that the user has listed under
# KEY.  Nothing if the first list is damaged: without it, the module would treat the ROM's own
# apps like all others, so it has to leave everybody alone.  Android itself is always in it.
preinstalled_and() {
    ! grep -qsx android "$1/system_packages" ||
        { cat "$1/system_packages"; config_list "$1" "$2"; } 2>/dev/null | sort -u
}

# Changes with every build of the ROM.  The files of the framework would not do: other
# modules replace some of them, which shows after the start of Android, but not before.
build_id() {
    cat "$TEST_ROOT"/system/build.prop "$TEST_ROOT"/vendor/build.prop \
        "$TEST_ROOT"/system_ext/etc/build.prop "$TEST_ROOT"/product/etc/build.prop 2>/dev/null | cksum
}

# foreign_mounts < mountinfo: what other modules have mounted over files of the
# ROM, the latest first.
foreign_mounts() {
    awk -v own="$(cat "$MODDIR/system_overlays" 2>/dev/null | tr '\n' ' ')" '
        BEGIN { for (i = split(own, name, " "); i > 0; i--) left[name[i]]++ }
        $5 ~ /^\/(system|system_ext|product|vendor|odm)(\/|$)/ {
            for (i = 7; $i != "-"; i++) if (i > NF) next
            if ($(i + 1) == "overlay" && left[$5]-- > 0) next
            if ($4 != "/" || $(i + 1) == "overlay" || $(i + 1) == "tmpfs") mount[++count] = $5
        }
        END { for (; count > 0; count--) print mount[count] }'
}

# system_overlays < mountinfo, before modules are mounted: the overlays of the ROM itself,
# or of "adb remount".  Apps see them, too.
system_overlays() {
    awk '$5 ~ /^\/(system|system_ext|product|vendor|odm)(\/|$)/ && !/\/data\// {
            for (i = 7; $i != "-"; i++) if (i > NF) next
            if ($(i + 1) == "overlay") print $5
        }'
}

# Removes these mounts from the view of the calling script.  Zygisk removes them
# from ordinary apps, too, so what matters is what lies below.
uncover_rom_files() {
    local MOUNT
    [ "$(readlink /proc/self/ns/mnt)" != "$(readlink /proc/1/ns/mnt)" ] &&
        mount --make-rprivate / && ! grep -q ' shared:' /proc/self/mountinfo || return 1
    foreign_mounts < /proc/self/mountinfo | while IFS= read -r MOUNT; do umount -l "$MOUNT"; done
}

# True when the file, or standard input, names a ROM.  Searches for plain text, because
# the system's grep is slow with patterns in large files.
mentions_rom() {
    "$SYSTEM_GREP" -qaiF -f "$ROM_TEXT_LIST" -- "$@"
}

# True when the file tells somebody to load a library of the ROM.  Another name in
# it would keep an app from starting.
names_rom_library() {
    local NAME
    case "$1" in */framework/*|*/bin/*|*.gz) return 1 ;; esac # code and texts
    set -- "$1" -e "lib[a-z0-9_.-]*($(ROM_WORD_LIST=/dev/null rom_name_pattern))[a-z0-9_.-]*[.]so"
    [ ! -f "$ROM_WORD_LIST" ] ||
        while IFS= read -r NAME; do
            set -- "$@" -e "lib([a-z0-9_.-]*[0-9_.-])?$NAME([0-9_.-][a-z0-9_.-]*)?[.]so"
        done < "$ROM_WORD_LIST"
    NAME="$1"
    shift
    "$SYSTEM_GREP" -qaiE "$@" -- "$NAME"
}

# Files and directories named after the ROM, without what lies below a match.
rom_named_paths() {
    local DIR
    for DIR in "$TEST_ROOT/system" "$TEST_ROOT/system_ext" "$TEST_ROOT/vendor" \
        "$TEST_ROOT/product"* "$TEST_ROOT/odm"; do
        [ ! -d "$DIR" ] || find "$DIR" 2>/dev/null
    done | awk -v pattern="$(rom_name_pattern)" '
        done != "" && index($0, done "/") == 1 { next }
        {
            name = $0
            sub(/.*\//, "", name)
            if (tolower(name) ~ pattern) { print; done = $0 }
        }'
}

# rom_shared_files LIST: files in the usual directories that mention the ROM, by
# their contents.  Leaves out those that have the same name as a file in LIST: what
# every app has in its memory must not differ from the file.
rom_shared_files() {
    local DIR FILE
    {
        for DIR in system system_ext product vendor odm; do
            for FILE in etc framework bin; do
                FILE="$TEST_ROOT/$DIR/$FILE"
                [ ! -d "$FILE" ] || "$SYSTEM_GREP" -rlaiF -f "$ROM_TEXT_LIST" "$FILE" 2>/dev/null
            done
        done
        for FILE in "$TEST_ROOT"/*/etc/*.gz; do
            [ ! -f "$FILE" ] || ! gzip -dc "$FILE" 2>/dev/null | mentions_rom || echo "$FILE"
        done
    } | grep -vE '(/build\.prop|/etc/hosts)$' | awk -v list="$1" '
        BEGIN {
            while ((getline file < list) > 0) {
                sub(/.*\//, "", file)
                used[file] = 1
            }
        }
        { name = $0; sub(/.*\//, "", name) }
        !(name in used)' | sort -u | while IFS= read -r FILE; do
            # A link may lead to a file that every app has in memory: linker_asan64.
            [ -L "$FILE" ] || echo "$FILE"
        done
}

# Paths of the ROM that apps need, by a list of files; see RomPackages.java.
# without_needed LIST < paths: drops each file in the list and what contains it.
without_needed() {
    awk -v list="$1" '
        BEGIN { while ((getline file < list) > 0) needed[++count] = file }
        { for (i = 1; i <= count; i++) if ($0 == needed[i] || index(needed[i], $0 "/") == 1) next; print }'
}

# True for a configuration file that is about nothing but the ROM, so that no stock
# build can have it.  One that only mentions the ROM, for instance in its copyright
# notice, must not be missing.
is_rom_only_file() {
    local ABOUT
    case "$1" in
        */build-manifest.xml) return 0 ;; # lists the ROM's repositories
        */etc/vintf/*) return 1 ;;
        *.rc) ABOUT=$(awk '$1 == "service" { print $2, $3 }' "$1") ;;
        *.xml)
            ABOUT=$(tr '\n<' ' \n' < "$1" | sed -n 's/.*[[:space:]]package="\([^"]*\)".*/\1/p')
            [ -n "$ABOUT" ] || ABOUT=$(tr '\n<' ' \n' < "$1" | sed -n 's/.*[[:space:]]name="\([^"]*\)".*/\1/p') ;;
        *) return 1 ;;
    esac
    [ -n "$ABOUT" ] && ! echo "$ABOUT" | grep -qviE "$(rom_name_pattern)"
}

# neutral_name NAME: as many letters, from "android", in the same case.
neutral_name() {
    local NEW
    NEW=$(printf '%.*s' "${#1}" androidandroidandroidandroidandroid)
    case "$1" in
        *[[:upper:]]*[[:lower:]]*|*[[:lower:]]*[[:upper:]]*) NEW="A${NEW#?}" ;;
        *[[:upper:]]*) NEW=$(echo "$NEW" | tr '[:lower:]' '[:upper:]') ;;
    esac
    echo "$NEW"
}

# neutralize FILE: prints it with a neutral name of the same length for every ROM
# name.  That keeps binary formats intact, and the size that stat() reports for
# the original.
neutralize() {
    local NAME NEW
    set -- "$1" -e ''
    while IFS="$(printf '\t')" read -r NAME NEW; do
        set -- "$@" -e "s/$NAME/$NEW/g"
    done < "$ROM_TYPE_LIST"
    # Only the spellings that occur in the file; it may have many megabytes.
    while IFS= read -r NAME; do
        case "$NAME" in
            # A word stands beside one of these; see rom_texts.
            [._/]*) NEW="${NAME%"${NAME#?}"}$(neutral_name "${NAME#?}")" ;;
            *[_/]) NEW="$(neutral_name "${NAME%?}")${NAME#"${NAME%?}"}" ;;
            *) NEW=$(neutral_name "$NAME") ;;
        esac
        NAME=$(echo "$NAME" | sed 's/[.]/[.]/g')
        set -- "$@" -e "s#$NAME#$NEW#g"
    done <<EOF
$(tr '\000' '\n' < "$1" | "$SYSTEM_GREP" -aoiF -f "$ROM_TEXT_LIST" | sort -u)
EOF
    NAME="$1"
    shift
    sed "$@" "$NAME"
}

# neutralize_gzip FILE COPY: the same for a compressed file.  An extra field in its
# header, which programs skip, makes up for a smaller size.  If BusyBox compresses less
# well than the build system did, repeated spaces and empty lines have to go.
neutralize_gzip() {
    local HEAD NAME PAD
    HEAD=$(head -c 512 "$1" | xxd -p | tr -d '\n')
    case "$HEAD" in
        1f8b0800*) NAME= ;;
        1f8b0808*) # with the name of the file, up to a zero byte
            NAME=$(echo "$HEAD" | cut -c 21- | sed 's/../&\n/g' | awk '{ printf "%s", $0 } $0 == "00" { exit }') ;;
        *) return 1 ;;
    esac
    gzip -dc "$1" > "$2.text" && neutralize "$2.text" | gzip -9c > "$2.gz"
    PAD=$(($(stat -c %s "$1") - $(stat -c %s "$2.gz") - ${#NAME} / 2 - 2))
    if [ "$PAD" -lt 0 ]; then
        neutralize "$2.text" | tr -s ' \n' | gzip -9c > "$2.gz"
        PAD=$(($(stat -c %s "$1") - $(stat -c %s "$2.gz") - ${#NAME} / 2 - 2))
    fi
    if [ "$(head -c 4 "$2.gz" | xxd -p)" = 1f8b0800 ] && [ "$PAD" -ge 0 ] && [ "$PAD" -le 65535 ]; then
        {
            echo "1f8b08$([ -n "$NAME" ] && echo 0c || echo 04)$(echo "$HEAD" | cut -c 9-20)$(
                printf '%02x%02x' $((PAD % 256)) $((PAD / 256)))" | xxd -r -p
            head -c "$PAD" /dev/zero
            echo "$NAME" | xxd -r -p
            tail -c +11 "$2.gz"
        } > "$2"
    fi
    rm -f "$2.text" "$2.gz"
    [ -s "$2" ] && ! gzip -dc "$2" | mentions_rom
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
    echo "$DER" | xxd -r -p > "$2"
    NEW=$(neutralize "$2" | xxd -p | tr -d '\n')
    [ "$NEW" != "$DER" ] || return 1
    NEW=$({
        echo "-----BEGIN CERTIFICATE-----"
        echo "$NEW" | xxd -r -p | base64 -w 64
        echo "-----END CERTIFICATE-----"
    } | xxd -p | tr -d '\n')
    [ "${#NEW}" = "${#ENTRY}" ] || return 1
    OLD_SUM=$(hex_bytes "$ZIP" 14 4)
    NEW_SUM=$(crc32_le "$NEW")
    [ "$OLD_SUM" = "$(crc32_le "$ENTRY")" ] || return 1
    # The name of the entry mentions the ROM as well.
    echo "$ZIP" | sed -e "s/$ENTRY/$NEW/" -e "s/$OLD_SUM/$NEW_SUM/g" | xxd -r -p > "$2"
    ZIP=$(neutralize "$2" | xxd -p | tr -d '\n')
    case "$ZIP" in
        *"$NEW"*) echo "$ZIP" | xxd -r -p > "$2" ;;
        *) return 1 ;;
    esac
}

# CRC-32 of hexadecimal data as ZIP stores it; gzip appends the same checksum.
crc32_le() {
    echo "$1" | xxd -r -p | gzip -c | tail -c 8 | head -c 4 | xxd -p
}

# busybox has no SELinux support.
label_of() {
    /system/bin/stat -c %C "$1"
}

SELINUX=/sys/fs/selinux

# policy_allows DOMAIN TYPE CLASS PERMISSION...: asks the kernel.  Returns 1 if the SELinux
# policy forbids it, and 2 if there is no such domain or type.
policy_allows() {
    local QUERY="u:r:$1:s0 u:object_r:$2:s0" CLASS="$SELINUX/class/$3" BITS=0 ANSWER
    [ -e "$SELINUX/enforce" ] || return 0
    shift 3
    while [ $# -gt 0 ]; do
        BITS=$((BITS | 1 << ($(cat "$CLASS/perms/$1") - 1)))
        shift
    done
    # The answer is in the file that the question was written to, as long as it is open.
    ANSWER=$({ echo "$QUERY $(cat "$CLASS/index") ffffffff" >&3 && cat <&3; } 3<> "$SELINUX/access" 2>/dev/null)
    ANSWER=${ANSWER%% *}
    case "$ANSWER" in ''|*[!0-9a-f]*) return 2 ;; esac
    [ $((0x$ANSWER & BITS)) = "$BITS" ]
}

# readable_by_apps < files: those that ordinary apps may open.  The others need no copy, and
# it could do harm: a process that has the UID of an app already, but not its domain yet,
# may read the file, but not what is in RESOURCE_CACHE.
readable_by_apps() {
    local FILE TYPE YES=' ' NO=' '
    while IFS= read -r FILE; do
        TYPE=$(label_of "$FILE" 2>/dev/null | cut -d: -f3)
        case "$YES$NO" in
            *" $TYPE "*) ;;
            *) if policy_allows untrusted_app "$TYPE" file open read; then YES="$YES$TYPE "; else NO="$NO$TYPE "; fi ;;
        esac
        case "$YES" in *" $TYPE "*) echo "$FILE" ;; esac
    done
}

# True if a file can have a copy.  Since Android 17, native services of apps start in
# zygote_next, which reads the seapp_contexts with the UID of the app to find its domain.
# It crashes if one of these files is there but cannot be opened.
can_have_copy() {
    case "$1" in
        *seapp_contexts)
            policy_allows zygote_next resourcecache_data_file file open read
            [ $? != 1 ] ;;
    esac
}

# The copies must not fill up the storage.
has_space_for() {
    local FREE
    # shellcheck disable=SC2046 # numbers
    set -- $(stat -c %s "$1") $(stat -f -c '%a %S' "$RESOURCE_CACHE")
    FREE=$(($2 / 1024 * $3 / 1024))
    [ "$FREE" -gt $(($1 / 1048576 * 2 + 256)) ]
}

# correct_checksums ORIGINAL COPY: those of the entries of a JAR.  An app could not read
# them otherwise.
correct_checksums() {
    CLASSPATH="${MODPATH:-$MODDIR}/classes.dex" timeout 60 /system/bin/app_process /system/bin \
        com.lineage_hide.module.ZipChecksums "$1" "$2" >/dev/null 2>&1
}

# refresh_copies MAP < originals
# Keeps a neutral copy of each file and rewrites MAP ("original<TAB>copy").
# Owner, mode, label and time match the original.
refresh_copies() {
    local MAP="$1" ORIGINAL COPY
    : > "$MAP.new"
    while IFS= read -r ORIGINAL; do
        [ -f "$ORIGINAL" ] && ! names_rom_library "$ORIGINAL" && can_have_copy "$ORIGINAL" &&
            has_space_for "$ORIGINAL" || continue
        COPY=$(copy_path "$MAP" "$ORIGINAL")
        case "$ORIGINAL" in
            */libstagefright.so)
                "$MODDIR/bin/rename_symbol" "$ORIGINAL" -o "$COPY.tmp" --skip-unchanged >/dev/null 2>&1 ||
                    : > "$COPY.tmp" ;;
            */otacerts.zip) neutralize_otacerts "$ORIGINAL" "$COPY.tmp" || : > "$COPY.tmp" ;;
            *.gz) neutralize_gzip "$ORIGINAL" "$COPY.tmp" || : > "$COPY.tmp" ;;
            *) neutralize "$ORIGINAL" > "$COPY.tmp" ;;
        esac
        case "$ORIGINAL" in
            *.jar | *.apk) correct_checksums "$ORIGINAL" "$COPY.tmp" || : > "$COPY.tmp" ;;
        esac
        if [ "$(stat -c %s "$COPY.tmp")" != "$(stat -c %s "$ORIGINAL")" ] || mentions_rom "$COPY.tmp"; then
            rm -f "$COPY.tmp"
            continue
        fi
        # Android can give the copies other labels after an OTA.
        if cmp -s "$COPY.tmp" "$COPY" && [ "$(label_of "$COPY")" = "$(label_of "$ORIGINAL")" ]; then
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

# visible_app_ids DIR: the app IDs of these packages.
visible_app_ids() {
    awk '
        NR == FNR { id[$1] = $2 % 100000; next }
        ($1 in id) && id[$1] >= 10000 { print id[$1] }' "$PACKAGES_LIST" "$1/visible_packages" | sort -nu
}

# hidden_app_names DIR: the hidden packages that have an app ID of their own.
hidden_app_names() {
    awk '
        FILENAME == ARGV[1] { hidden_id[$1] = 1; next }
        FILENAME == ARGV[2] { if (($2 % 100000) in hidden_id) has_id[$1] = 1; next }
        $1 in has_id' "$1/hidden_app_ids" "$PACKAGES_LIST" "$1/hidden_packages.txt"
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

# property_words < /dev/__properties__/property_info or the area of a type: every byte
# that cannot be part of a name or type becomes a line break.  Offsets stay the same.
property_words() {
    LC_ALL=C tr -c 'a-zA-Z0-9_.:@-' '\n'
}

# rom_labels FILE: the parts of the names of properties in it that name the ROM.
rom_labels() {
    property_words < "$1" | tr -s '\n' | grep -v '^u:object_r:' | tr . '\n' | grep -iE "$(rom_label_pattern)" | LC_ALL=C sort -u
}

# rename_label FILE OLD [area]
# Renames a part of the names of deleted properties, in place, because every process
# has the file mapped and every app can read it.  bionic searches the names below the
# same parent in order, so a new name qualifies only if no other sorts between it and
# OLD.  Tries OLD with another letter: the third, or one after it.  In an area, names
# of different lengths sort by length.
rename_label() {
    local NEW
    NEW=$(property_words < "$1" | tr -s . '\n' | LC_ALL=C awk -v old="$2" -v area="$3" -v rom="$(rom_label_pattern)" '
        $0 != "" && $0 != old && !(area && length($0) != length(old)) && !seen[$0]++ { names[++count] = $0 "" }
        END {
            for (at = 3; at <= length(old); at++)
                for (letter = 1; letter <= 26; letter++) {
                    new = substr(old, 1, at - 1) substr("abcdefghijklmnopqrstuvwxyz", letter, 1) substr(old, at + 1)
                    if (new == old || tolower(new) ~ rom) continue
                    low = old < new ? old : new
                    high = old < new ? new : old
                    taken = 0
                    for (i = 1; i <= count && !taken; i++) taken = names[i] >= low && names[i] <= high
                    if (!taken) { print new; exit }
                }
        }')
    [ -n "$NEW" ] && replace_in_index "$1" "(^|[.])$2([.]|\$)" "\\1$NEW\\2" &&
        ! property_words < "$1" | tr -s . '\n' | grep -qxF -- "$2"
}

# replace_in_index FILE PATTERN REPLACEMENT: replaces parts of its words by others of the
# same length, and writes only the bytes that differ.
replace_in_index() {
    local OFFSET BYTE WORDS="$MODDIR/.words"
    property_words < "$1" > "$WORDS"
    LC_ALL=C sed -E "s/$2/$3/g" < "$WORDS" | cmp -l "$WORDS" - 2>/dev/null |
        while read -r OFFSET _ BYTE; do
            # shellcheck disable=SC2059 # the format is an octal escape
            printf "\\$BYTE" | dd of="$1" bs=1 seek=$((OFFSET - 1)) conv=notrunc 2>/dev/null
        done
    rm -f "$WORDS"
}

# rename_property AREA OLD NEW: gives a property another name, in place, so that no gap
# stays behind and no pointer into the area goes wrong.  Only the last parts of the names
# may differ, and both need the same space.  Bionic searches the entries below the same
# parent as a binary tree, shorter names first, so the entry moves to another place in it.
# Everything that a process could be reading is a single write of four bytes, and init may
# add an entry at any time, so nothing is written if the area is no longer the same.
rename_property() {
    local WORDS AT BYTES COPY="$MODDIR/.area"
    for _ in 1 2 3 4 5; do
        cp "$1" "$COPY"
        WORDS=$(moved_property "$2" "$3" < "$COPY")
        [ -n "$WORDS" ] || break
        cmp -s "$1" "$COPY" || continue
        rm -f "$COPY"
        echo "$WORDS" | while read -r AT BYTES; do
            # shellcheck disable=SC2059 # octal escapes
            printf "$BYTES" | dd of="$1" bs=4 seek="$AT" conv=notrunc 2>/dev/null
        done
        return 0
    done
    rm -f "$COPY"
    return 1
}

# moved_property OLD NEW < area: what rename_property has to write, in this order, as the
# number of a word and its four bytes.
moved_property() {
    cmp -l - /dev/zero 2>/dev/null | LC_ALL=C awk -v old="$1" -v new="$2" '
        function octal(digits,    i, value) {
            for (i = 1; i <= length(digits); i++) value = value * 8 + substr(digits, i, 1)
            return value
        }
        function word(at) { return byte[at] + 256 * (byte[at + 1] + 256 * (byte[at + 2] + 256 * byte[at + 3])) }
        function text(at,    out) {
            for (; byte[at]; at++) out = out sprintf("%c", byte[at])
            return out
        }
        function space(header, name) { return int((header + length(name) + 4) / 4) }
        function comes_first(a, b) { return length(a) == length(b) ? (a "") < (b "") : length(a) < length(b) }
        # Where the offset of the entry with this name is, or would have to be.
        function place(parent, name,    at, node, other) {
            for (at = parent + 16; word(at); at = node + (comes_first(name, other) ? 8 : 12)) {
                node = start + word(at)
                other = text(node + 20)
                if (other == name) break
            }
            return at
        }
        function write_bytes(at,    i, out) {
            for (i = 0; i < 4; i++) out = out sprintf("\\%03o", byte[at + i])
            print at / 4, out
        }
        function write_word(at, value,    i) {
            for (i = 0; i < 4; i++) { byte[at + i] = value % 256; value = int(value / 256) }
            write_bytes(at)
        }
        function write_text(at, value,    i) {
            for (i = 0; i < 4 * space(0, value); i++) byte[at + i] = code[substr(value, i + 1, 1)] + 0
            for (i = 0; i < 4 * space(0, value); i += 4) write_bytes(at + i)
        }
        { byte[$1 - 1] = octal($2) }
        END {
            for (i = 1; i < 128; i++) code[sprintf("%c", i)] = i
            start = 128 # the header of the area
            count = split(old, from, ".")
            if (split(new, to, ".") != count || space(96, old) != space(96, new) ||
                space(20, from[count]) != space(20, to[count])) exit
            parent = start
            for (i = 1; i < count; i++) {
                at = place(parent, from[i])
                if (from[i] != to[i] || !word(at)) exit
                parent = start + word(at)
            }
            at = place(parent, from[count])
            entry = word(at)
            node = start + entry
            property = word(node + 4)
            if (!entry || !property || word(node + 16) || text(start + property + 96) != old ||
                word(place(parent, to[count]))) exit
            left = word(node + 8)
            right = word(node + 12)
            if (left && right) {
                for (last = start + right; word(last + 8); last = start + word(last + 8)) continue
                write_word(last + 8, left)
            }
            write_word(at, right ? right : left)
            write_word(node + 8, 0)
            write_word(node + 12, 0)
            write_text(node + 20, to[count])
            write_word(node, length(to[count]))
            write_text(start + property + 96, new)
            write_word(place(parent, to[count]), entry)
        }'
}

# substitutes PROPERTY: if it is one that init keeps about a service, prints those that it
# would keep about others and that need the same space.  Leaves out the services with a
# state that something in the configuration of init waits for.
substitutes() {
    local PREFIX
    case "$1" in
        init.svc.*) PREFIX=init.svc. ;;
        init.svc_debug_pid.*) PREFIX=init.svc_debug_pid. ;;
        ro.boottime.*) PREFIX=ro.boottime. ;;
        *) return 0 ;;
    esac
    cat "$TEST_ROOT"/system/etc/init/*.rc "$TEST_ROOT"/*/etc/init/*.rc "$TEST_ROOT"/*/etc/init/hw/*.rc \
        2>/dev/null | awk -v prefix="$PREFIX" -v old="$1" '
        function space(header, name) { return int((header + length(name) + 4) / 4) }
        function last(name) { sub(/.*[.]/, "", name); return name }
        function fits(name) {
            return space(96, name) == space(96, old) && space(20, last(name)) == space(20, last(old)) &&
                substr(name, 1, length(name) - length(last(name))) == substr(old, 1, length(old) - length(last(old)))
        }
        $1 == "service" && !seen[$2]++ { names[++count] = $2 }
        {
            while (match($0, /init[.]svc[.][A-Za-z0-9_.-]+/)) {
                used[substr($0, RSTART + 9, RLENGTH - 9)] = 1
                $0 = substr($0, RSTART + RLENGTH)
            }
        }
        END { for (i = 1; i <= count; i++) if (!(names[i] in used) && fits(prefix names[i])) print prefix names[i] }' |
        grep -viE "$(rom_property_pattern)"
}

# drop_property_type DIR TYPE: makes the index name another type of the same
# length instead of TYPE, and removes the area of TYPE, which must be empty.  A
# made-up type would not match the SELinux label of its file.
drop_property_type() {
    local TYPE
    [ -f "$1/u:object_r:$2:s0" ] || return 0
    TYPE=$(tr '\000' '\n' < "$1/property_info" | sed -n 's/^u:object_r:\([a-z_]*\):s0$/\1/p' |
        awk -v type="$2" 'length($0) == length(type) && $0 != type' | while IFS= read -r TYPE; do
            [ -f "$1/u:object_r:$TYPE:s0" ] || continue
            echo "$TYPE"
            # Apps would find the properties of this one twice.
            policy_allows untrusted_app "$TYPE" file open || break
        done | tail -n 1)
    [ -n "$TYPE" ] || return 1
    replace_in_index "$1/property_info" "^u:object_r:$2:s0\$" "u:object_r:$TYPE:s0"
    ! mentions "u:object_r:$2:s0" "$1/property_info" && rm "$1/u:object_r:$2:s0"
}

mentions() {
    "$SYSTEM_GREP" -qaF -e "$1" -- "$2"
}
