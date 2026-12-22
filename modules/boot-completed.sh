#!/system/bin/sh
# boot-completed.sh [--susfs-only]: the WebUI passes the option after the
# configuration of the hidden paths or packages has changed.
#
# The WebUI runs the system's shell; KernelSU runs scripts with its own BusyBox.
if [ -z "$ASH_STANDALONE" ] && [ -x /data/adb/ksu/bin/busybox ]; then
    export ASH_STANDALONE=1 PATH="/data/adb/ksu/bin:$PATH"
    exec /data/adb/ksu/bin/busybox sh "$0" "$@"
fi

MODDIR=${0%/*}
case "$MODDIR" in
    /*) ;;
    *) MODDIR=/data/adb/modules/lineage_hide ;;
esac
. "$MODDIR/common.sh"

susfs_only=
[ "${1:-}" != --susfs-only ] || susfs_only=1

index_time= # set by properties.sh
if [ -z "$susfs_only" ]; then
    resetprop -w sys.user.0.ce_available "false"
    rm -f "$MODDIR/locked_starts" # see post-fs-data.sh

    # --- Package lists ----------------------------------------------------------

    # Refreshed on every boot, because an OTA can add system apps.
    write_package_lists "$MODDIR" || log "PackageManager did not answer; the package lists may be outdated"

    . "$MODDIR/properties.sh"

    # --- Services ---------------------------------------------------------------

    boot=$(cat "$MODDIR/boot_id" 2>/dev/null)
    case "$(cat "$MODDIR/system_filter" 2>/dev/null) " in
        "off "[0-9]*" $boot "*) log "system_server did not finish a start with the filter; apps filter for themselves in this boot" ;;
        "unsupported "[0-9]*" $boot "*) log "system_server cannot filter on this version of Android; apps filter for themselves" ;;
    esac

    # shellcheck disable=SC2046 # names without spaces
    set -- $(/system/bin/service list 2>/dev/null | rom_services)
    [ $# -eq 0 ] || CLASSPATH="$MODDIR/classes.dex" /system/bin/app_process /system/bin \
        com.lineage_hide.module.HideServices "$@" >/dev/null 2>&1 ||
        log "the ROM's services stay on the list of services"
fi

# --- SUSFS paths and maps --------------------------------------------------

# Files and directories that match the patterns in config.json.
config_paths() {
    local ROOT PATTERN
    set --
    while IFS= read -r PATTERN; do set -- "$@" -o -iname "$PATTERN"; done <<EOF
$(config_list "$MODDIR" susfs_find_patterns)
EOF
    [ $# -gt 3 ] || [ -n "$3" ] || return 0
    shift
    config_list "$MODDIR" susfs_find_roots | while IFS= read -r ROOT; do
        [ ! -e "$ROOT" ] || find "$ROOT" \( "$@" \) 2>/dev/null
    done | awk 'done != "" && index($0, done "/") == 1 { next } { print; done = $0 }'
}

if [ -e /sys/module/susfs_guard_lkm ]; then
    ksu_susfs() {
        case "$1" in
            add_sus_path*) printf 'add %s\n' "$2" > /proc/susfs_path ;;
            add_sus_map) printf 'add %s\n' "$2" > /proc/susfs_map ;;
            *) command ksu_susfs "$@" ;;
        esac
    }
fi

# The change of the index also shows in its ctime, which touch cannot set.
if [ -n "$index_time" ]; then
    # shellcheck disable=SC2086 # seconds and nanoseconds
    ksu_susfs add_sus_kstat_statically "$INDEX" default default default default \
        $index_time $index_time $index_time default default >/dev/null
fi

# SUSFS hides a path from every app, the ROM's own included, except from the
# packages in this filter.  Without it only files that no app opens can be
# hidden; launcher icons, for example, are read from the APKs.  There is one
# filter for all modules, and setting it replaces the previous one.
filter=
viewer_candidates "$MODDIR" | sort -u | path_viewers > "$MODDIR/.viewers"
if ksu_susfs set_sus_path_uid_filter "$(tr '\n' ',' < "$MODDIR/.viewers" | sed 's/,$//')" \
    >/dev/null 2>&1; then
    filter=1
else
    log "SUSFS has no UID filter; the ROM's package directories stay visible"
fi

# "_loop" repeats the mark: it is lost when the kernel drops the inode.
hide_path() {
    ksu_susfs add_sus_path_loop "$1"
    [ ! -f "$1" ] || ksu_susfs add_sus_map "$1"
}

ordinary_ranges=
# Hides a package directory from ordinary apps but not from isolated processes.
hide_from_ordinary_apps() {
    vfs_has_uid_rules || return 1
    [ -n "$ordinary_ranges" ] || ordinary_ranges=$(ordinary_uids "$MODDIR/.viewers")
    local RANGE
    for RANGE in $ordinary_ranges; do
        "$NOMOUNT" rule add --whiteout --uid-range "$RANGE" "$1" >/dev/null || return 1
    done
}

if [ -n "$filter" ]; then
    # With the idmap of each overlay.
    sed 'p; s#^/##; s#/#@#g; s#.*#/data/resource-cache/&@idmap#' "$MODDIR/hidden_paths.txt"
fi | while IFS= read -r line; do [ ! -e "$line" ] || echo "$line"; done > "$MODDIR/.packages"
{
    {
        config_paths
        rom_named_paths
    } | if [ -n "$filter" ]; then cat; else grep -iE '/[^/]*(lineage|gapps)[^/]*$'; fi
    rom_unused_files
    # libstagefright.so must stay visible.  System libraries link against it, so
    # hiding it stops app_process, and with it Termux:X11, from starting in every
    # app.  The installer renames the ROM-specific symbol instead.
    config_list "$MODDIR" susfs_hide_paths | grep -v '/libstagefright[.]so$'
} | sort -u > "$MODDIR/.named"
# Files that mention the ROM, except below a path that gets hidden as a whole.
rom_config_files | awk '
    FILENAME != "-" { hidden[++count] = $0 "/"; next }
    {
        for (i = 1; i <= count; i++) if (index($0 "/", hidden[i]) == 1) next
        print
    }' "$MODDIR/.named" "$MODDIR/.packages" - > "$MODDIR/.config"

: > "$MODDIR/.shared"
while IFS= read -r line; do
    if is_rom_only_file "$line"; then
        echo "$line" >> "$MODDIR/.named"
    else
        echo "$line" >> "$MODDIR/.shared"
    fi
done < "$MODDIR/.config"

# An App Zygote reopens every file zygote holds open.  If one of these files
# were hidden without a working alias, its children would abort.
zygote_held_files > "$MODDIR/.held"
sort -u "$MODDIR/.named" "$MODDIR/.packages" | awk -v held="$MODDIR/.held" -v later="$MODDIR/.later" '
    BEGIN { printf "" > later; while ((getline file < held) > 0) files[++count] = file }
    {
        for (i = 1; i <= count; i++)
            if (files[i] == $0 || index(files[i], $0 "/") == 1) { print > later; next }
        print
    }' > "$MODDIR/.now"
while IFS= read -r line; do
    apk="$line/${line##*/}.apk"
    if [ -f "$apk" ] && has_isolated_service "$apk"; then
        hide_from_ordinary_apps "$line" || log "$line stays visible: its isolated processes need it"
    else
        hide_path "$line"
    fi
done < "$MODDIR/.now"

# Ordinary apps read a neutral copy of the files that stock builds have, too.
redirect_file() {
    # Scheme 3: app processes from which KernelSU unmounts modules.
    if ksu_susfs add_open_redirect "$1" "$2" 3 >/dev/null 2>&1; then
        # fstat() on the copy has to agree with stat() on the path.
        ksu_susfs add_sus_kstat_statically "$2" "$(stat -c %i "$1")" "$(stat -c %d "$1")" 1 default \
            "$(stat -c %X "$1")" 0 "$(stat -c %Y "$1")" 0 "$(stat -c %Z "$1")" 0 default default >/dev/null
        return 0
    fi
    vfs_has_uid_rules || return 1
    [ -n "$ordinary_ranges" ] || ordinary_ranges=$(ordinary_uids "$MODDIR/.viewers")
    local RANGE
    for RANGE in $ordinary_ranges; do
        "$NOMOUNT" rule add --uid-range "$RANGE" "$1" "$2" >/dev/null || return 1
    done
}

[ -z "$susfs_only" ] || : > "$MODDIR/.shared" # redirected during the boot
[ -n "$susfs_only" ] || refresh_copies "$MODDIR/clean_copies" < "$MODDIR/.shared"
while IFS= read -r line; do
    copy=$(awk -F '\t' -v file="$line" '$1 == file { print $2 }' "$MODDIR/clean_copies")
    if [ -n "$copy" ] && redirect_file "$line" "$copy"; then continue; fi
    case "$line" in
        # Missing files are less telling than these contents.
        */etc/selinux/*|*/otacerts.zip) ksu_susfs add_sus_path_loop "$line" ;;
        *) log "$line still mentions the ROM" ;;
    esac
done < "$MODDIR/.shared"
rm -f "$MODDIR/.named" "$MODDIR/.packages" "$MODDIR/.config" "$MODDIR/.shared" "$MODDIR/.now"

{
    for pid in $(pidof zygote64 zygote); do
        awk '$6 ~ /\/libzygisk\.so$/ && !seen[$6]++ { print $6 }' "/proc/$pid/maps" 2>/dev/null
    done
    find "$MODDIR/zygisk" -type f
} | sort -u | while IFS= read -r line; do
    ksu_susfs add_sus_map "$line"
done

# --- Files held by zygote --------------------------------------------------

rom_files "$MODDIR/hidden_paths.txt" < "$MODDIR/.held" > "$MODDIR/.rom_held"
# The names of these files must not show in the memory maps either way.
while IFS= read -r line; do ksu_susfs add_sus_map "$line"; done < "$MODDIR/.rom_held"

# True once a running app inherited the first alias, which proves that the
# Zygisk part of the module is active in this boot.
aliases_in_use() {
    local PID COPY
    COPY=$(head -n 1 "$MODDIR/fd_aliases" | cut -f2)
    [ -n "$COPY" ] || return 1
    for PID in $(/system/bin/ps -A -o PID=,UID= | awk '$2 % 100000 >= 10000 { print $1 }'); do
        # shellcheck disable=SC2010 # link targets, not file names
        ls -l "/proc/$PID/fd" 2>/dev/null | grep -qF -- "-> $COPY" && return 0
    done
    return 1
}

# True when every held file in or below $1 has an alias.
mapped() {
    awk -F '\t' -v path="$1" '
        FILENAME ~ /fd_aliases$/ { alias[$1] = 1; next }
        ($0 == path || index($0, path "/") == 1) && !($0 in alias) { missing = 1 }
        END { exit missing }' "$MODDIR/fd_aliases" "$MODDIR/.held"
}

if [ -s "$MODDIR/.later" ] &&
    [ "$(cat "$MODDIR/boot_id" 2>/dev/null)" = "$(cat /proc/sys/kernel/random/boot_id)" ]; then
    tries=0
    until aliases_in_use; do
        [ -z "$susfs_only" ] || tries=30
        tries=$((tries + 1))
        [ "$tries" -lt 30 ] || break
        sleep 10
    done
    if [ "$tries" -lt 30 ]; then
        while IFS= read -r line; do
            if mapped "$line"; then
                hide_path "$line"
            else
                log "$line stays visible until the next reboot: no alias yet"
            fi
        done < "$MODDIR/.later"
    else
        log "files held by zygote stay visible: no process uses the aliases; is Zygisk active?"
    fi
fi

# Pick up files that zygote started to hold since the map was written.
while IFS= read -r line; do
    mapped "$line" || echo missing
done < "$MODDIR/.rom_held" | grep -q missing &&
    refresh_aliases "$MODDIR/fd_aliases" < "$MODDIR/.rom_held"
rm -f "$MODDIR/.held" "$MODDIR/.later" "$MODDIR/.rom_held" "$MODDIR/.viewers"
exit 0
