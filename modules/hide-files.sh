#!/system/bin/sh
# hide-files.sh [--search|--saved|--held|--now|--names]: hides the ROM's files from apps
# with SUSFS.
#
# An app can start seconds after the unlock, and the search for the files takes
# longer than that.  With --saved, for service.sh, this hides what the last search
# has found: that of the installer, with --search, or that of the previous boot.
# boot-completed.sh searches again and adds what is new, and so does the WebUI
# with --now after a change of the configuration, or with --names if the names of the ROM
# have changed.  --held adds the files that zygote
# holds open; see held_files_can_go.

# The view of the mounts is private to this script; see uncover_rom_files.
# The WebUI runs the system's shell; KernelSU runs scripts with its own BusyBox.
BUSYBOX=/data/adb/ksu/bin/busybox
[ -x "$BUSYBOX" ] || BUSYBOX=/data/adb/ap/bin/busybox
if [ -z "$PRIVATE_VIEW" ] && [ -x "$BUSYBOX" ]; then
    export ASH_STANDALONE=1 PATH="${BUSYBOX%/*}:$PATH" PRIVATE_VIEW=1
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
case "$mode" in # from inotifyd; see wait_for_app_zygote
    w) mode=--held ;;
    x) exit 0 ;; # the file is gone
    --names) mode=--now ;;
esac
JQ="${JQ:-$MODDIR/bin/jq}"
PLAN="$STATE_DIR/hidden_files" # of the last search; one "TYPE<TAB>PATH[<TAB>COPY]" per line
DONE="$MODDIR/.done"           # what this boot has hidden, after the ID of the boot
APP_ZYGOTES="$STATE_DIR/app_zygotes"
TAB=$(printf '\t')

# The run for boot-completed.sh waits for the one for service.sh.
mkdir -p "$STATE_DIR"
exec 9> "$STATE_DIR/lock"
flock 9
# system_server reads the lists at its start, so it needs them before the reboot.
[ "$1" != --names ] || write_rom_lists "$MODDIR"
planned= # for the modes that hide what the last search has found
case "$mode" in --saved | --held) planned=1 ;; esac
[ -z "$planned" ] || [ -s "$PLAN" ] || exit 0

covered=$(foreign_mounts < /proc/self/mountinfo | tr '\n' ' ')
uncover_rom_files || log "files that other modules have replaced may still mention the ROM"
build=$(build_id)

# --- SUSFS -----------------------------------------------------------------

if susfs_takes_paths; then
    path_command=add_sus_path_loop
    susfs_knows "$path_command" || path_command=add_sus_path
    maps=
    ! susfs_knows add_sus_map || maps=1
    # add_path PATH [COMMAND]
    add_path() { ksu_susfs "${2:-$path_command}" "$1" >/dev/null 2>&1; }
    add_map() { [ -n "$maps" ] && ksu_susfs add_sus_map "$1" >/dev/null 2>&1; }
    # Scheme 3: app processes from which the root manager unmounts modules.
    add_redirect() { ksu_susfs add_open_redirect "$1" "$2" 3 >/dev/null 2>&1; }
    # Earlier versions redirect every process, the system's included, or have errors
    # in this part that can crash the kernel.
    redirects=
    ! susfs_is_from 2 4 || ! susfs_reports_errors || redirects=1
else
    # A loadable version without a tool that hides something.
    add_path() { [ -w "${SUSFS_PROC}_path" ] && echo "add $1" > "${SUSFS_PROC}_path"; }
    add_map() { [ -w "${SUSFS_PROC}_map" ] && echo "add $1" > "${SUSFS_PROC}_map"; }
    add_redirect() { echo "add_open_redirect $1 $2 3" > "${SUSFS_PROC}_open_redirect"; }
    redirects=
    [ ! -w "${SUSFS_PROC}_open_redirect" ] || redirects=1
fi

# --- Who sees the files ----------------------------------------------------

# SUSFS hides a path from every app, the preinstalled ones included, except from the
# packages in this filter.  Without it only files that no app opens can be
# hidden.  A file that one of the other apps cannot start without, such as a
# shared library, always stays visible.  There is one
# filter for all modules, and setting it replaces the previous one.
if [ -n "$planned" ]; then
    sed -n "s/^viewer$TAB//p" "$PLAN"
else
    # The apps that are told about the ROM's packages have to be able to read their
    # files, and so do those that the user has chosen.  Those with the user ID of the
    # system see everything anyway.
    preinstalled_and "$MODDIR" susfs_visible_packages | awk '
        FILENAME != "-" { if ($2 % 100000 >= 10000) app[$1] = 1; next }
        $1 in app' "$PACKAGES_LIST" -
fi > "$MODDIR/.viewers"
viewers=$(tr '\n' ',' < "$MODDIR/.viewers" | sed 's/,$//')
# The first and the last one, in case SUSFS does not take a list of this length.
some_viewers=$(awk 'FNR == NR { if ($2 % 100000 >= 10000) uid[$1] = $2; next }
    $1 in uid { if (!first) first = uid[$1]; last = uid[$1] }
    END { if (first) print first, last }' "$PACKAGES_LIST" "$MODDIR/.viewers")

# sees UID PATH
sees() {
    ${AS_UID:-setuidgid} "$1" /system/bin/ls -d "$2" >/dev/null 2>&1
}

viewers_see() {
    local ID
    for ID in $some_viewers; do
        sees "$ID" "$1" || return 1
    done
}

# True if SUSFS hides a path from ordinary apps, but not from the viewers.  What the
# tool reports does not tell: early versions of it do not know the filter and
# report success, and without the filter the ROM's own apps could not start.
filter_works() {
    local PROBE RESULT=1
    PROBE=$(new_copy_path) && : > "$PROBE" && chmod 0644 "$PROBE" || return 1
    if [ -z "$some_viewers" ] || ! viewers_see "$PROBE"; then
        susfs_reports_errors && RESULT=0 # no way to test it
    elif add_path "$PROBE" add_sus_path && viewers_see "$PROBE" && ! sees 19999 "$PROBE"; then
        RESULT=0
        ! sees 99999 "$PROBE" ||
            log "this version of SUSFS shows hidden files to isolated processes; a newer kernel does not"
    fi
    rm -f "$PROBE"
    return $RESULT
}

set_filter() {
    [ -n "$viewers" ] && ksu_susfs set_sus_path_uid_filter "$viewers" >/dev/null 2>&1 && filter_works
}

filter=
if [ "$mode" = --search ]; then
    # The running version of the module keeps its filter.
    ! susfs_knows set_sus_path_uid_filter || filter=1
elif set_filter; then
    filter=1
elif [ -n "$planned" ]; then
    # Without the filter, only a plan for this case is safe.
    grep -qx unfiltered "$PLAN" || {
        log "the UID filter of SUSFS does not work yet; the files stay visible for now"
        exit 0
    }
else
    log "SUSFS has no UID filter; the ROM's packages stay visible as files"
fi

# getpriority() tells an app which IDs have a running process.  There is one list for all
# modules, too, and those of the user are set later, in boot-completed.sh.
[ "$mode" != --saved ] || ! susfs_knows set_priority_uid_filter ||
    ksu_susfs set_priority_uid_filter "$(hidden_app_names "$MODDIR" | tr '\n' ',' | sed 's/,$//')" >/dev/null 2>&1

# --- Search ----------------------------------------------------------------

# existing < patterns of paths
existing() {
    local LINE FILE
    while IFS= read -r LINE; do
        for FILE in $LINE; do [ ! -e "$FILE" ] || echo "$FILE"; done
    done
}

# The directories that Android keeps for the ROM's packages.
package_data() {
    # Android 10, and later versions for apps made for it, let everybody ask for these.
    sed 's#.*#/data/user/*/&\n/data/user_de/*/&\n/data/misc/profiles/cur/*/&\n/data/misc/profiles/ref/&#' \
        "$MODDIR/hidden_packages.txt"
}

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
        # With the idmap of each overlay, and the compiled code of each app.
        sed 'p; s#^/##; s#/#@#g; s#.*#/data/resource-cache/&@idmap\n/data/dalvik-cache/*/&@*classes.dex\n/data/dalvik-cache/*/&@*classes.vdex\n/data/dalvik-cache/*/&@*classes.art#' \
            "$MODDIR/hidden_paths.txt"
    fi | existing | without_needed "$MODDIR/needed_files" > "$MODDIR/.packages"
    {
        {
            config_paths
            rom_named_paths
        }
        # libstagefright.so must stay visible.  System libraries link against it,
        # so hiding it stops app_process, and with it Termux:X11, from starting in
        # every app.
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
    # Zygote has these in memory, with the symbol, so a copy is second best; see
    # mount_libraries.
    media_libraries >> "$MODDIR/.shared"

    # What lies in /data comes last.
    sort -ru "$MODDIR/.named" "$MODDIR/.packages" | while IFS= read -r LINE; do
        APK="$LINE/${LINE##*/}.apk"
        if [ -f "$APK" ] && has_isolated_service "$APK"; then
            printf 'package\t%s\n' "$LINE"
        else
            printf 'path\t%s\n' "$LINE"
        fi
    done

    copies < "$MODDIR/.shared"
    # Those that the user has chosen.
    "$JQ" -r '.susfs_redir_paths[]? | select(type == "array" and length == 2 and all(.[]; type == "string" and startswith("/"))) | "redirect\t" + join("\t")' \
        "$MODDIR/config.json"

    # The names of these files must not show in the memory maps, which every app
    # inherits from zygote.  An app cannot map a hidden file on its own.
    {
        for LINE in $(pidof zygote64 zygote); do
            awk '$6 ~ /^\// && !seen[$6]++ { print $6 }' "/proc/$LINE/maps" 2>/dev/null
        done | awk '
            FILENAME != "-" { hidden[++count] = $0 "/"; next }
            /^\/data\/(adb|system)\// { print; next } # that of Zygisk itself, for example
            { for (i = 1; i <= count; i++) if (index($0 "/", hidden[i]) == 1) { print; next } }
        ' "$MODDIR/.named" "$MODDIR/.packages" -
        cat "$MODDIR/.rom_held"
    } | sort -u | sed "s/^/map$TAB/"
    [ -z "$filter" ] || package_data | existing | sort -u | sed "s/^/data$TAB/"
    rm -f "$MODDIR/.named" "$MODDIR/.packages" "$MODDIR/.config" "$MODDIR/.shared" "$MODDIR/.in_use"
}

# copies < files: brings the copies up to date.
copies() {
    local FILES LINE COPY
    FILES=$(readable_by_apps)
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

# kstat_of FILE: what add_sus_kstat_statically wants to know, except the size.
kstat_of() {
    stat -c '%i %d %h %X %Y %Z %b %o|%x|%y|%z' "$1" | awk -F '|' '
        function nanoseconds(time) { sub(/^[^.]*[.]/, "", time); return time + 0 }
        {
            split($1, stat, " ")
            print stat[1], stat[2], stat[3], "default", stat[4], nanoseconds($2), stat[5], nanoseconds($3),
                stat[6], nanoseconds($4), stat[7], stat[8]
        }'
}

# Ordinary apps read a neutral copy of the files that stock builds have, too.
redirect_file() {
    [ -f "$2" ] || return 1
    if [ -n "$redirects" ] && add_redirect "$1" "$2"; then
        # fstat() on the copy has to agree with stat() on the path.
        # shellcheck disable=SC2046 # numbers
        ksu_susfs add_sus_kstat_statically "$2" $(kstat_of "$1") >/dev/null 2>&1
        return 0
    fi
    for_ordinary_apps "$1" "$2"
}

# keep_in_memory < lines of a plan
# SUSFS marks a file in memory only, so the ROM would show again as soon as the
# kernel drops the file from its cache.  It keeps files that somebody watches;
# this process sleeps until one of them is deleted.
keep_in_memory() {
    cat > "$MODDIR/.keep"
    # It ends at once if one of them is missing, and these can go at any time.
    watch_files data < "$MODDIR/.keep"
    watch_files path map copy redirect < "$MODDIR/.keep"
    rm -f "$MODDIR/.keep"
}

# watch_files TYPES < lines of a plan
watch_files() {
    local TYPE FILE COPY ITEM TYPES=" $* "
    set --
    while IFS="$TAB" read -r TYPE FILE COPY; do
        case "$TYPES" in *" $TYPE "*) ;; *) continue ;; esac
        for ITEM in "$FILE" "$COPY"; do
            case "$ITEM" in
                *:*) continue ;; # precedes the event
                # Android replaces the compiled code, and SUSFS looks it up again.
                /data/dalvik-cache/*) continue ;;
                # Android could not lock the storage of another user while a file is in use.
                /data/user/[1-9]*) continue ;;
            esac
            [ ! -e "$ITEM" ] || set -- "$@" "$ITEM:D"
        done
    done
    # The lock must not stay open.
    [ $# = 0 ] || setsid inotifyd /system/bin/true "$@" </dev/null >/dev/null 2>&1 9>&- &
}

# True if another module has mounted something over the file.
is_covered() {
    local MOUNT
    for MOUNT in $covered; do
        case "$1/" in "$MOUNT/"*) return 0 ;; esac
    done
    return 1
}

# hide < lines of a plan: notes in DONE what has worked.
hide() {
    local TYPE FILE COPY REFUSED=0
    while IFS="$TAB" read -r TYPE FILE COPY; do
        [ -e "$FILE" ] || continue
        case "$TYPE" in
            path)
                add_path "$FILE" || {
                    REFUSED=$((REFUSED + 1))
                    continue
                }
                # SUSFS looks it up in the kernel's own view, where it is that of the other
                # module, which apps do not see.
                ! is_covered "$FILE" || [ -L "$FILE" ] || add_path "$FILE" add_sus_path ;;
            # These are many, and SUSFS would look up each path at the start of every app.
            data) add_path "$FILE" add_sus_path || continue ;;
            map) add_map "$FILE" || continue ;;
            package)
                # Its isolated processes open the APK; SUSFS would hide it from them.
                for_ordinary_apps "$FILE" || {
                    log "$FILE stays visible: its isolated processes need it"
                    continue
                } ;;
            redirect)
                redirect_file "$FILE" "$COPY" || {
                    log "$FILE is not redirected: SUSFS 2.4 or newer does not run, or there is no file $COPY"
                    continue
                } ;;
            copy)
                # Since the search, all processes may have got a copy.
                case "$FILE" in */libstagefright.so) mentions "$MEDIA_SYMBOL" "$FILE" || continue ;; esac
                redirect_file "$FILE" "$COPY" || {
                    [ -n "$planned" ] || no_copy "$FILE" | hide
                    continue
                } ;;
            *) continue ;;
        esac
        printf '%s\t%s%s\n' "$TYPE" "$FILE" "${COPY:+$TAB$COPY}" >> "$DONE"
    done
    [ "$REFUSED" = 0 ] || log "SUSFS did not hide $REFUSED files"
}

# --- Files that zygote holds open ------------------------------------------

# "PID UID NAME" of the running apps.
apps() {
    /system/bin/ps -A -o PID=,UID=,NAME= | awk '$2 % 100000 >= 10000'
}

# descriptors < output of apps: what these processes have open.
descriptors() {
    local PID
    while read -r PID _; do ls -l "/proc/$PID/fd" 2>/dev/null; done
}

# By then, zygote holds all the files that it will ever hold.
an_app_runs() {
    [ -n "$(apps)" ]
}

# True once a running app inherited the first alias.
aliases_in_use() {
    apps | descriptors | grep -qF -- "-> $(head -n 1 "$MODDIR/fd_aliases" | cut -f2)"
}

# True if the Zygisk of this boot is known to run the module in child zygotes, which
# not every one does; see zygisk/main/cpp/zygisk_record.h.
app_zygotes_are_covered() {
    [ -s "$APP_ZYGOTES" ] &&
        sed -n "s/^$boot //p" "$MODDIR/zygisk_in_use" 2>/dev/null | grep -qxF -f "$APP_ZYGOTES"
}

# True if a process still holds one of the originals although the module should
# have replaced it: an App Zygote, or an app that the configuration does not exempt.
original_in_use() {
    visible_app_ids "$MODDIR" | cat "$MODDIR/visible_uids" - > "$MODDIR/.exempt"
    apps | awk '
        FILENAME != "-" { exempt[$1] = 1; next }
        { id = $2 % 100000 }
        id < 20000 && ($3 ~ /_zygote$/ || !(id in exempt))' "$MODDIR/.exempt" - |
        descriptors | file_targets | grep -qxF -f "$MODDIR/.rom_held"
}

# With an enforced denylist, for example, or because the user has excluded an app.
note_left_out() {
    set_note "$MODDIR" "Zygisk leaves out some apps, so they see the ROM: check its denylist and exclusions / Zygisk 未在部分应用中加载模块，请检查其排除列表"
}

# An App Zygote starts its children with the user ID of an app, and each child opens
# every inherited file once more, by its path.  If that path is hidden, the child
# aborts, and with it an isolated service of the app: the tabs of a browser, for
# example.  So these files can be hidden only if the module replaces them there, too.
held_files_can_go() {
    # post-fs-data.sh has checked the aliases if it ran in this boot.
    if ! { [ -s "$MODDIR/fd_aliases" ] && [ "$(cat "$MODDIR/boot_id" 2>/dev/null)" = "$boot" ] &&
        wait_until aliases_in_use; }; then
        log "files held by zygote stay visible: no process uses the aliases; is Zygisk active?"
        [ ! -s "$MODDIR/fd_aliases" ] || ! original_in_use || note_left_out
    elif [ ! -e "$MODDIR/app_zygote_aliases" ]; then
        log "files held by zygote stay visible: this Android does not let App Zygotes open the aliases"
    elif ! app_zygotes_are_covered; then
        log "files held by zygote stay visible until the module has run in webview_zygote or an App Zygote"
        ! original_in_use || note_left_out
        [ -n "$mode" ] || wait_for_app_zygote
    elif original_in_use; then
        log "files held by zygote stay visible: an app runs without the module"
        note_left_out
    else
        return 0
    fi
    return 1
}

# Runs this script again, as "hide-files.sh w FILE", when that has happened.
wait_for_app_zygote() {
    : >> "$APP_ZYGOTES"
    : >> "$MODDIR/zygisk_in_use"
    PRIVATE_VIEW='' setsid inotifyd "$MODDIR/hide-files.sh" "$APP_ZYGOTES:w" "$MODDIR/zygisk_in_use:w" \
        </dev/null >/dev/null 2>&1 9>&- &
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
[ -z "$planned" ] || last_plan > "$MODDIR/.plan"
if [ "$mode" = --saved ]; then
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
if [ -z "$planned" ]; then
    search > "$MODDIR/.plan"
    {
        printf 'build\t%s\n' "$build"
        [ -n "$filter" ] || echo unfiltered
        sed "s/^/held$TAB/" "$MODDIR/.held"
        sed "s/^/viewer$TAB/" "$MODDIR/.viewers"
        cat "$MODDIR/.plan"
    } > "$PLAN.new" && sync "$PLAN.new" && mv -f "$PLAN.new" "$PLAN"
fi
if [ "$mode" = --search ]; then
    rm -f "$MODDIR/.held" "$MODDIR/.library" "$MODDIR/.plan" "$MODDIR/.rom_held" "$MODDIR/.viewers"
    exit 0
fi

: > "$MODDIR/.later"
awk '
    FILENAME ~ /\.done$/ { hidden[$0] = 1; next }
    !($0 in hidden)' "$DONE" "$MODDIR/.library" "$MODDIR/.plan" |
    not_held "$MODDIR/.later" > "$MODDIR/.now"
[ -n "$planned" ] || keep_in_memory < "$MODDIR/.now"
hide < "$MODDIR/.now"

if [ -s "$MODDIR/.later" ] && held_files_can_go; then
    while IFS= read -r line; do
        path=$(echo "$line" | cut -f2)
        if mapped "$path"; then
            echo "$line" | hide
        else
            log "$path stays visible until the next reboot: no alias yet"
        fi
    done < "$MODDIR/.later"
fi

if [ -z "$planned" ]; then
    # Pick up files that zygote started to hold since the map was written.
    while IFS= read -r line; do
        mapped "$line" || echo missing
    done < "$MODDIR/.rom_held" | grep -q missing &&
        refresh_aliases "$MODDIR/fd_aliases" < "$MODDIR/.rom_held"
fi
rm -f "$MODDIR/.exempt" "$MODDIR/.held" "$MODDIR/.later" "$MODDIR/.library" "$MODDIR/.now" \
    "$MODDIR/.plan" "$MODDIR/.rom_held" "$MODDIR/.viewers"

# There is one filter for all modules.  A root manager may set its own after the
# unlock, and the ROM's apps would lose sight of their files.
if [ -z "$mode" ] && [ -n "$filter" ]; then
    (
        for ROUND in 1 2 3 4 5 6 7 8 9 10; do
            sleep 30
            filter_works || ! set_filter || log "the UID filter of SUSFS was replaced; it is set again"
        done
    ) </dev/null >/dev/null 2>&1 9>&- &
fi
exit 0
