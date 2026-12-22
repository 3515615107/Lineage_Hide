#!/system/bin/sh
# hide-files.sh [--search|--saved|--now]: hides the ROM's files from apps with
# SUSFS.
#
# An app can start seconds after the unlock, and the search for the files takes
# longer than that.  With --saved, for service.sh, this hides what the last search
# has found: that of the installer, with --search, or that of the previous boot.
# boot-completed.sh searches again and adds what is new, and so does the WebUI
# with --now after a change of the configuration.

# The view of the mounts is private to this script; see uncover_rom_files.
# The WebUI runs the system's shell; KernelSU runs scripts with its own BusyBox.
BUSYBOX=/data/adb/ksu/bin/busybox
if [ -z "$PRIVATE_VIEW" ] && [ -x "$BUSYBOX" ]; then
    export ASH_STANDALONE=1 PATH="/data/adb/ksu/bin:$PATH" PRIVATE_VIEW=1
    # keep_in_memory stays in this view: "slave" lets it follow the removal of an
    # SD card, for example.
    ! "$BUSYBOX" unshare -m --propagation slave true ||
        exec "$BUSYBOX" unshare -m --propagation slave "$BUSYBOX" sh "$0" "$@"
    exec "$BUSYBOX" sh "$0" "$@"
fi

MODDIR=${0%/*}
case "$MODDIR" in
    /*) ;;
    *) MODDIR=/data/adb/modules/lineage_hide ;;
esac
. "$MODDIR/common.sh"

mode="${1:-}"
PLAN="$STATE_DIR/hidden_files" # of the last search; one "TYPE<TAB>PATH[<TAB>COPY]" per line
DONE="$MODDIR/.done"           # what this boot has hidden, after the ID of the boot
TAB=$(printf '\t')

# The run for boot-completed.sh waits for the one for service.sh.
mkdir -p "$STATE_DIR"
exec 9> "$STATE_DIR/lock"
flock 9
[ "$mode" != --saved ] || [ -s "$PLAN" ] || exit 0

uncover_rom_files || log "files that other modules have replaced may still mention the ROM"
build=$(build_id)

if [ -e /sys/module/susfs_guard_lkm ]; then
    ksu_susfs() {
        case "$1" in
            add_sus_path*) printf 'add %s\n' "$2" > /proc/susfs_path ;;
            add_sus_map) printf 'add %s\n' "$2" > /proc/susfs_map ;;
            *) command ksu_susfs "$@" ;;
        esac
    }
fi

# --- Who sees the files ----------------------------------------------------

# SUSFS hides a path from every app, the ROM's own included, except from the
# packages in this filter.  Without it only files that no app opens can be
# hidden.  A file that one of the other apps cannot start without, such as a
# shared library, always stays visible.  There is one
# filter for all modules, and setting it replaces the previous one.
if [ "$mode" = --saved ]; then
    sed -n "s/^viewer$TAB//p" "$PLAN"
else
    # Installed packages that were built with the ROM, or that the user has chosen.
    {
        cat "$MODDIR/viewers"
        config_list "$MODDIR" susfs_visible_packages
    } | sort -u | awk 'FILENAME != "-" { known[$1] = 1; next } $1 in known' "$PACKAGES_LIST" -
fi > "$MODDIR/.viewers"
filter=
if [ "$mode" = --search ]; then
    # The running version of the module keeps its filter.
    ! ksu_susfs 2>&1 | grep -q set_sus_path_uid_filter || filter=1
elif ksu_susfs set_sus_path_uid_filter "$(tr '\n' ',' < "$MODDIR/.viewers" | sed 's/,$//')" \
    >/dev/null 2>&1; then
    filter=1
elif [ "$mode" = --saved ]; then
    exit 0
else
    log "SUSFS has no UID filter; the ROM's packages stay visible as files"
fi

# --- Search ----------------------------------------------------------------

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

# Writes the plan for this boot to standard output.
search() {
    local LINE APK
    if [ -n "$filter" ]; then
        # With the idmap of each overlay.
        sed 'p; s#^/##; s#/#@#g; s#.*#/data/resource-cache/&@idmap#' "$MODDIR/hidden_paths.txt"
    fi | while IFS= read -r LINE; do [ ! -e "$LINE" ] || echo "$LINE"; done |
        without_needed "$MODDIR/needed_files" > "$MODDIR/.packages"
    {
        {
            config_paths
            rom_named_paths
        }
        # libstagefright.so must stay visible.  System libraries link against it,
        # so hiding it stops app_process, and with it Termux:X11, from starting in
        # every app.  The installer renames the ROM-specific symbol instead.
        config_list "$MODDIR" susfs_hide_paths | grep -v '/libstagefright[.]so$'
    } | sort -u | without_needed "$MODDIR/needed_files" |
        if [ -n "$filter" ]; then cat; else without_needed "$MODDIR/own_files"; fi > "$MODDIR/.named"

    # What zygote has loaded or opened is a part of every app.
    {
        for LINE in $(pidof zygote64 zygote); do
            awk '$6 ~ /^\// && !seen[$6]++ { print $6 }' "/proc/$LINE/maps" 2>/dev/null
        done
        cat "$MODDIR/.held"
    } > "$MODDIR/.in_use"
    # Files that mention the ROM, except below a path that gets hidden as a whole.
    : > "$MODDIR/.shared"
    rom_shared_files "$MODDIR/.in_use" | awk '
        FILENAME != "-" { hidden[++count] = $0 "/"; next }
        {
            for (i = 1; i <= count; i++) if (index($0 "/", hidden[i]) == 1) next
            print
        }' "$MODDIR/.named" "$MODDIR/.packages" - > "$MODDIR/.config"
    while IFS= read -r LINE; do
        if is_rom_only_file "$LINE"; then
            echo "$LINE" >> "$MODDIR/.named"
        else
            echo "$LINE" >> "$MODDIR/.shared"
        fi
    done < "$MODDIR/.config"

    sort -u "$MODDIR/.named" "$MODDIR/.packages" | while IFS= read -r LINE; do
        APK="$LINE/${LINE##*/}.apk"
        if [ -f "$APK" ] && has_isolated_service "$APK"; then
            printf 'package\t%s\n' "$LINE"
        else
            printf 'path\t%s\n' "$LINE"
        fi
    done

    copies < "$MODDIR/.shared"

    # The names of these files must not show in the memory maps, which every app
    # inherits from zygote.  An app cannot map a hidden file on its own.
    {
        for LINE in $(pidof zygote64 zygote); do
            awk '$6 ~ /^\// && !seen[$6]++ { print $6 }' "/proc/$LINE/maps" 2>/dev/null
        done | awk '
            FILENAME != "-" { hidden[++count] = $0 "/"; next }
            /\/libzygisk\.so$/ { print; next }
            { for (i = 1; i <= count; i++) if (index($0 "/", hidden[i]) == 1) { print; next } }
        ' "$MODDIR/.named" "$MODDIR/.packages" -
        cat "$MODDIR/.rom_held"
    } | sort -u | sed "s/^/map$TAB/"
    rm -f "$MODDIR/.named" "$MODDIR/.packages" "$MODDIR/.config" "$MODDIR/.shared" "$MODDIR/.in_use"
}

# copies < files: brings the copies up to date.
copies() {
    local FILES LINE COPY
    FILES=$(cat)
    echo "$FILES" | refresh_copies "$CLEAN_COPIES"
    echo "$FILES" | while IFS= read -r LINE; do
        COPY=$(awk -F '\t' -v file="$LINE" '$1 == file { print $2 }' "$CLEAN_COPIES")
        if [ -n "$COPY" ]; then
            printf 'copy\t%s\t%s\n' "$LINE" "$COPY"
        elif [ -f "$LINE" ]; then
            no_copy "$LINE"
        fi
    done
}

# The result of the last search.  After an OTA, most of it still applies, but the
# copies are those of other files.
last_plan() {
    if [ "$(head -n 1 "$PLAN")" = "build$TAB$build" ]; then
        cat "$PLAN"
    else
        grep -v "^copy$TAB" "$PLAN"
        sed -n "s/^copy$TAB\([^$TAB]*\)$TAB.*/\1/p" "$PLAN" | copies
    fi
}

# What to do about a file whose contents cannot be replaced.
no_copy() {
    case "$1" in
        # Missing files are less telling than these contents.
        */etc/selinux/*|*/otacerts.zip|*.gz) printf 'path\t%s\n' "$1" ;;
        *) log "$1 still mentions the ROM" ;;
    esac
}

# --- Hide ------------------------------------------------------------------

# for_ordinary_apps ARGUMENTS...: adds a NoMount rule that skips the viewers.
ordinary_ranges=
for_ordinary_apps() {
    vfs_has_uid_rules || return 1
    [ -n "$ordinary_ranges" ] || ordinary_ranges=$(ordinary_uids "$MODDIR/.viewers")
    local RANGE OPTION=
    [ $# -gt 1 ] || OPTION=--whiteout
    for RANGE in $ordinary_ranges; do
        "$NOMOUNT" rule add $OPTION --uid-range "$RANGE" "$@" >/dev/null || return 1
    done
}

# Ordinary apps read a neutral copy of the files that stock builds have, too.
redirect_file() {
    [ -f "$2" ] || return 1
    # Scheme 3: app processes from which KernelSU unmounts modules.
    if ksu_susfs add_open_redirect "$1" "$2" 3 >/dev/null 2>&1; then
        # fstat() on the copy has to agree with stat() on the path.
        # shellcheck disable=SC2046 # numbers
        ksu_susfs add_sus_kstat_statically "$2" $(stat -c '%i %d 1 default %X 0 %Y 0 %Z 0' "$1") \
            default default >/dev/null
        return 0
    fi
    for_ordinary_apps "$1" "$2"
}

# keep_in_memory < lines of a plan
# SUSFS marks a file in memory only, so the ROM would show again as soon as the
# kernel drops the file from its cache.  It keeps files that somebody watches;
# this process sleeps until one of them is deleted.
keep_in_memory() {
    local TYPE FILE COPY ITEM
    set --
    while IFS="$TAB" read -r TYPE FILE COPY; do
        case "$TYPE" in path | map | copy) ;; *) continue ;; esac
        for ITEM in "$FILE" "$COPY"; do
            case "$ITEM" in *:*) continue ;; esac # precedes the event
            [ ! -e "$ITEM" ] || set -- "$@" "$ITEM:D"
        done
    done
    # The lock must not stay open.
    [ $# = 0 ] || setsid inotifyd /system/bin/true "$@" </dev/null >/dev/null 2>&1 9>&- &
}

# hide < lines of a plan: notes in DONE what has worked.
hide() {
    local TYPE FILE COPY
    while IFS="$TAB" read -r TYPE FILE COPY; do
        [ -e "$FILE" ] || continue
        case "$TYPE" in
            path) ksu_susfs add_sus_path_loop "$FILE" ;;
            map) ksu_susfs add_sus_map "$FILE" ;;
            package)
                # Its isolated processes open the APK; SUSFS would hide it from them.
                for_ordinary_apps "$FILE" || {
                    log "$FILE stays visible: its isolated processes need it"
                    continue
                } ;;
            copy)
                redirect_file "$FILE" "$COPY" || {
                    [ "$mode" = --saved ] || no_copy "$FILE" | hide
                    continue
                } ;;
            *) continue ;;
        esac
        printf '%s\t%s%s\n' "$TYPE" "$FILE" "${COPY:+$TAB$COPY}" >> "$DONE"
    done
}

# The descriptors of all running apps.
app_descriptors() {
    /system/bin/ps -A -o PID=,UID= | awk '$2 % 100000 >= 10000 { print "/proc/" $1 "/fd" }'
}

# By then, zygote holds all the files that it will ever hold.
an_app_runs() {
    [ -n "$(app_descriptors)" ]
}

# True once a running app inherited the first alias, which proves that the
# Zygisk part of the module is active in this boot.
aliases_in_use() {
    # shellcheck disable=SC2010,SC2046 # link targets, not file names
    ls -l $(app_descriptors) 2>/dev/null |
        grep -qF -- "-> $(head -n 1 "$MODDIR/fd_aliases" | cut -f2)"
}

# wait_until CONDITION: for up to a minute, except in the WebUI.
wait_until() {
    local LEFT=60
    [ "$mode" != --now ] || LEFT=0
    until "$1"; do
        [ "$LEFT" -gt 0 ] || return 1
        LEFT=$((LEFT - 1))
        sleep 1
    done
}

# True when every held file in or below $1 has an alias.
mapped() {
    awk -F '\t' -v path="$1" '
        FILENAME ~ /fd_aliases$/ { alias[$1] = 1; next }
        ($0 == path || index($0, path "/") == 1) && !($0 in alias) { missing = 1 }
        END { exit missing }' "$MODDIR/fd_aliases" "$MODDIR/.held"
}

# not_held [LATER] < lines of a plan: drops the paths that zygote holds open files in,
# and writes them to LATER.
not_held() {
    awk -F '\t' -v held="$MODDIR/.held" -v later="${1:-/dev/null}" '
        BEGIN { while ((getline file < held) > 0) files[++count] = file }
        $1 == "path" || $1 == "package" {
            for (i = 1; i <= count; i++)
                if (files[i] == $2 || index(files[i], $2 "/") == 1) { print > later; next }
        }
        { print }'
}

boot=$(cat /proc/sys/kernel/random/boot_id)
[ "$mode" = --search ] || [ "$(head -n 1 "$DONE" 2>/dev/null)" = "$boot" ] || echo "$boot" > "$DONE"

find "$MODDIR/zygisk" -type f | sed "s/^/map$TAB/" > "$MODDIR/.library"
if [ "$mode" = --saved ]; then
    last_plan > "$MODDIR/.plan"
    cat "$MODDIR/.library" "$MODDIR/.plan" | keep_in_memory
    # The same build makes zygote hold the same files, and all others can be hidden
    # before the first app runs.
    if [ "$(head -n 1 "$PLAN")" = "build$TAB$build" ]; then
        sed -n "s/^held$TAB//p" "$PLAN" > "$MODDIR/.held"
        cat "$MODDIR/.library" "$MODDIR/.plan" | not_held | hide
    fi
fi
wait_until an_app_runs
zygote_held_files > "$MODDIR/.held"
rom_files "$MODDIR/hidden_paths.txt" < "$MODDIR/.held" > "$MODDIR/.rom_held"
if [ "$mode" != --saved ]; then
    search > "$MODDIR/.plan"
    {
        printf 'build\t%s\n' "$build"
        sed "s/^/held$TAB/" "$MODDIR/.held"
        sed "s/^/viewer$TAB/" "$MODDIR/.viewers"
        cat "$MODDIR/.plan"
    } > "$PLAN.new" && sync "$PLAN.new" && mv -f "$PLAN.new" "$PLAN"
fi
if [ "$mode" = --search ]; then
    rm -f "$MODDIR/.held" "$MODDIR/.library" "$MODDIR/.plan" "$MODDIR/.rom_held" "$MODDIR/.viewers"
    exit 0
fi

# An App Zygote reopens every file zygote holds open.  If one of these files
# were hidden without a working alias, its children would abort.
: > "$MODDIR/.later"
awk '
    FILENAME ~ /\.done$/ { hidden[$0] = 1; next }
    !($0 in hidden)' "$DONE" "$MODDIR/.library" "$MODDIR/.plan" |
    not_held "$MODDIR/.later" > "$MODDIR/.now"
[ "$mode" = --saved ] || keep_in_memory < "$MODDIR/.now"
hide < "$MODDIR/.now"

if [ -s "$MODDIR/.later" ]; then
    # post-fs-data.sh has checked the aliases if it ran in this boot.
    if [ -s "$MODDIR/fd_aliases" ] && [ "$(cat "$MODDIR/boot_id" 2>/dev/null)" = "$boot" ] &&
        wait_until aliases_in_use; then
        while IFS= read -r line; do
            path=$(echo "$line" | cut -f2)
            if mapped "$path"; then
                echo "$line" | hide
            else
                log "$path stays visible until the next reboot: no alias yet"
            fi
        done < "$MODDIR/.later"
    else
        log "files held by zygote stay visible: no process uses the aliases; is Zygisk active?"
    fi
fi

if [ "$mode" != --saved ]; then
    # Pick up files that zygote started to hold since the map was written.
    while IFS= read -r line; do
        mapped "$line" || echo missing
    done < "$MODDIR/.rom_held" | grep -q missing &&
        refresh_aliases "$MODDIR/fd_aliases" < "$MODDIR/.rom_held"
fi
rm -f "$MODDIR/.held" "$MODDIR/.later" "$MODDIR/.library" "$MODDIR/.now" "$MODDIR/.plan" "$MODDIR/.rom_held" "$MODDIR/.viewers"
exit 0
