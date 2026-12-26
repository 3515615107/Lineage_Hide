# Unit test for modules/common.sh and properties.sh.
# Usage: busybox sh common_test.sh ROOT_DIR SCRATCH_DIR
# shellcheck shell=dash disable=SC2329
export LC_ALL=C
ROOT_DIR=$1
WORK_DIR=$2
RESOURCE_CACHE="$WORK_DIR/cache"
STATE_DIR="$WORK_DIR/state"
ROM_NAME_LIST="$WORK_DIR/rom_names"
# customize.sh runs inside the installer of the root manager, which has variables of
# its own.  They mean something else there.
INSTALLER_NAMES='SYSTEM_ROOT|SYSTEM_AS_ROOT|SLOT|NVBASE|POSTFSDATAD|SERVICED|OUTFD|LEGACYSAR|RECOVERYMODE|ABI|ABI32'
if grep -nE "(^|[^A-Za-z_])($INSTALLER_NAMES)([^A-Za-z0-9_]|\$)" "$ROOT_DIR"/modules/*.sh |
    grep -vE '^[^:]*:[0-9]+: *#' >&2; then
    echo "failed: a script uses a variable of the installer" >&2
    exit 1
fi
. "$ROOT_DIR/modules/common.sh"
printf '%s\n' adb_root adbroot crdroid lineage omnirom pixelexperience protonaosp > "$ROM_NAME_LIST"
printf 'custom_version_prop\tcharger_config_prop\n' > "$WORK_DIR/rom_types"
cp "$ROM_NAME_LIST" "$ROM_TEXT_LIST"
# BusyBox's own grep stops at the first NUL byte, unlike Android's.
[ -x "$SYSTEM_GREP" ] || SYSTEM_GREP=/usr/bin/grep

command -v xxd >/dev/null || xxd() { "${BUSYBOX:-busybox}" xxd "$@"; }

expect() {
    if [ "$2" != "$3" ]; then
        printf 'failed: %s\n  expected: %s\n  actual:   %s\n' "$1" "$2" "$3" >&2
        exit 1
    fi
}

# --- fingerprints
STOCK=google/tegu/tegu:16/BP4A.260205.001/14624666:user/release-keys
MADE_UP=$(generate_fingerprint google lineage_tegu tegu 16 BP4A.251205.006 e909399a1e)
expect "generated name is scrubbed" \
    google/tegu/tegu:16/BP4A.251205.006/e909399a1e:user/release-keys "$MADE_UP"
expect "shipped fingerprint wins" "$STOCK" \
    "$(printf '%s\n' "" "$STOCK" | choose_fingerprint "$MADE_UP")"
expect "fingerprint left by an older version is replaced" "$STOCK" \
    "$(printf '%s\n' "$MADE_UP" "$STOCK" | choose_fingerprint "$MADE_UP")"
expect "ROM fingerprints are rejected" "$MADE_UP" \
    "$(printf '%s\n' "x/lineage_x/x:16/A/1:user/release-keys" \
        "x/x/x:16/A/1:userdebug/release-keys" "x/x/x:16/A/1:user/test-keys" \
        "x/x/x:16/A/1/2:user/release-keys" "x" | choose_fingerprint "$MADE_UP")"
TEST_ROOT="$WORK_DIR/unheard"
mkdir -p "$TEST_ROOT/system"
echo ro.build.flavor=unheard_x-userdebug > "$TEST_ROOT/system/build.prop"
getprop() { [ "$1" != ro.product.device ] || echo x; }
expect "a product of an unknown ROM is rejected" "$MADE_UP" \
    "$(echo x/unheard_x/x:16/A/1:user/release-keys | choose_fingerprint "$MADE_UP")"
STOCK=redmi/vnd_x/x:12/A/1:user/release-keys
expect "a manufacturer's prefix is none of a ROM" "$STOCK" "$(echo "$STOCK" | choose_fingerprint "$MADE_UP")"
STOCK=y/other_x/x:12/A/1:user/release-keys
expect "nor is one that the ROM does not have" "$STOCK" "$(echo "$STOCK" | choose_fingerprint "$MADE_UP")"
STOCK=google/tegu/tegu:16/BP4A.260205.001/14624666:user/release-keys
unset -f getprop
TEST_ROOT=
expect "an unknown ROM's prefix is dropped" x/tegu/tegu:16/A/1:user/release-keys \
    "$(generate_fingerprint x unheard_tegu tegu 16 A 1)"
expect "product prefix" "lineage_" "$(product_prefix lineage_tegu-userdebug tegu)"
expect "no prefix in a stock flavor" "" "$(product_prefix tegu-user tegu)"
expect "no prefix for another device" "" "$(product_prefix lineage_tegu-userdebug akita)"
expect "no prefix of a manufacturer" "" "$(product_prefix full_tank-user tank)"

# --- names that are also ordinary words
echo evolution > "$ROM_WORD_LIST"
expect "words match as a whole" "org.evolution.a
evolution_tegu" "$(printf '%s\n' org.evolution.a revolution evolutionary evolution_tegu | grep -E "$(rom_name_pattern)")"
expect "words are removed as a whole" "tegu-user revolution user/tegu org.settings /system/a server" \
    "$(echo evolution_tegu-user revolution user/evolution_tegu org.evolution.settings /system/evolution/a \
        evolution-server | without_rom_names)"
echo omni > "$ROM_PRODUCT_LIST"
expect "names of properties" "ro.evolution.version ro.evolutionlegal.url persist.sys.evolution_x ro.omni.device ro.lineage.x" \
    "$(printf '%s\n' ro.evolution.version ro.evolutionlegal.url persist.sys.evolution_x vendor.battery.evolution \
        ro.vendor.evolution ro.omni.device ro.omnivision.x ro.revolution ro.lineage.x |
        grep -E "$(rom_property_pattern)" | tr '\n' ' ' | sed 's/ $//')"
expect "properties that name the ROM" "name ro.omni.version
value ro.build.a
value vendor.b" "$(rom_traces <<'EOF' | tr '\t' ' '
[ro.omni.version]: [16]
[ro.build.a]: [evolution_tegu]
[vendor.battery.mode]: [evolution]
[vendor.b]: [org.lineageos.x]
[ro.build.b]: [revolution]
EOF
)"
rm -f "$ROM_WORD_LIST" "$ROM_PRODUCT_LIST"

# --- config.json
JQ=${JQ:-jq}
CONFIG_DIR="$WORK_DIR/config"
mkdir "$CONFIG_DIR"
echo '{"rom_names": ["com.a"], "exclude_packages": ["com.b", "com.c"], "build_hardware": "x"}' > "$CONFIG_DIR/config.json"
expect "entries of several lists" "com.a com.b com.c" "$(config_list "$CONFIG_DIR" rom_names exclude_packages no_such_key | tr '\n' ' ' | sed 's/ $//')"
PACKAGES_LIST="$WORK_DIR/packages.list"
printf 'com.a 10007 0 /x\ncom.b 10005 0 /x\ncom.c 1000 0 /x\ncom.z 10009 0 /x\n' > "$PACKAGES_LIST"
SEES_ALL="$WORK_DIR/sees_all"
mkdir "$SEES_ALL"
cp "$CONFIG_DIR/config.json" "$SEES_ALL"
printf 'android\ncom.a\ncom.b\n' > "$SEES_ALL/system_packages"
write_visible_packages "$SEES_ALL"
expect "packages that see everything" "android com.a com.b com.c" "$(tr '\n' ' ' < "$SEES_ALL/visible_packages" | sed 's/ $//')"
expect "their app IDs" "10005 10007" "$(visible_app_ids "$SEES_ALL" | tr '\n' ' ' | sed 's/ $//')"
echo damaged > "$SEES_ALL/config.json"
write_visible_packages "$SEES_ALL"
expect "with a damaged configuration" "android com.a com.b" "$(tr '\n' ' ' < "$SEES_ALL/visible_packages" | sed 's/ $//')"
# After a loss of power the list can be empty, cut off or full of zeros.  An excluded app must
# not become the only one that sees everything then.
cp "$CONFIG_DIR/config.json" "$SEES_ALL"
for DAMAGED in '' 'com.a' '\000\000\000\000'; do
    # shellcheck disable=SC2059 # octal escapes
    printf "$DAMAGED" > "$SEES_ALL/system_packages"
    write_visible_packages "$SEES_ALL"
    expect "with a damaged list ($DAMAGED)" "0 0" "$(wc -c < "$SEES_ALL/visible_packages" | tr -d ' ') $(visible_app_ids "$SEES_ALL" | wc -l | tr -d ' ')"
done
rm "$SEES_ALL/system_packages"
write_visible_packages "$SEES_ALL"
expect "without the list" "0" "$(wc -c < "$SEES_ALL/visible_packages" | tr -d ' ')"
echo one > "$SEES_ALL/list"
echo one > "$SEES_ALL/list.new"
BEFORE=$(ls -i "$SEES_ALL/list")
replace_list "$SEES_ALL/list"
expect "an unchanged list is not written" "$BEFORE" "$(ls -i "$SEES_ALL/list")"
echo two > "$SEES_ALL/list.new"
replace_list "$SEES_ALL/list"
expect "a changed one is" "two list" "$(cat "$SEES_ALL/list") $(cd "$SEES_ALL" && ls list*)"
# com.z shares its ID with a package that is not hidden; the overlay is not in packages.list.
printf 'com.b\ncom.z\norg.overlay\n' > "$SEES_ALL/hidden_packages.txt"
printf '10005\n10022\n' > "$SEES_ALL/hidden_app_ids"
expect "hidden packages with an ID of their own" com.b "$(hidden_app_names "$SEES_ALL")"
expect "nobody without a configuration" "" "$(visible_app_ids "$WORK_DIR/missing" 2>/dev/null)"
update_config "$CONFIG_DIR" --arg name com.d '.rom_names = [$name]'
expect "one list changes" "com.d com.b com.c" "$(config_list "$CONFIG_DIR" rom_names exclude_packages | tr '\n' ' ' | sed 's/ $//')"
update_config "$CONFIG_DIR" 'error("x")' 2>/dev/null
expect "a failure is reported" 1 $?
expect "a failure changes nothing" "com.d config.json" "$(config_list "$CONFIG_DIR" rom_names) $(ls "$CONFIG_DIR")"

# merged OLD DEFAULTS NEW: the configuration after an update.
merged() {
    rm -rf "$WORK_DIR/new_config"
    mkdir "$WORK_DIR/new_config"
    echo "$1" > "$WORK_DIR/old.json"
    echo "$2" > "$WORK_DIR/defaults.json"
    echo "$3" > "$WORK_DIR/new_config/config.json"
    merge_config "$WORK_DIR/new_config" "$WORK_DIR/old.json" "$WORK_DIR/defaults.json" || expect "merge" 0 1
    "$JQ" -cS . "$WORK_DIR/new_config/config.json"
}
# The user has added "mine" and removed "b"; "gone" is no default any more, and "new" is.
expect "lists after an update" \
    '{"exclude_packages":["com.b"],"rom_names":["a","mine","new"],"susfs_hide_paths":["/y","/z"],"susfs_redir_paths":[["/a","/b"]],"susfs_visible_packages":[]}' \
    "$(merged '{"system_packages": ["old"], "exclude_packages": ["com.b"], "build_hardware": "x", "rom_names": ["a", "gone", "mine"],
        "susfs_hide_paths": ["/data/storage_area", "/x/libstagefright.so", "/y"],
        "susfs_redir_paths": [["/a", "/b"], [null, 1], "x", ["/system/bin/cmd", "/data/system/lineage_hide/system/bin/cmd.hijack"]]}' \
        '{"rom_names": ["a", "b", "gone"], "susfs_hide_paths": ["/data/storage_area", "/y"]}' \
        '{"exclude_packages": [], "rom_names": ["a", "b", "new"], "susfs_hide_paths": ["/y", "/z"], "susfs_redir_paths": [], "susfs_visible_packages": []}')"
# The same for tables: "a" has another value, "b" is gone, "own" is new.
DEFAULT_TABLE='{"prop_fix_switch": false, "sync_props": {"a": "1", "b": "1", "old": "1"}, "susfs_hide_paths": [], "susfs_redir_paths": [], "susfs_visible_packages": []}'
NEW_TABLE='{"prop_fix_switch": true, "sync_props": {"a": "1", "b": "1", "new": "1"}, "susfs_hide_paths": [], "susfs_redir_paths": [], "susfs_visible_packages": []}'
NO_FILES='"susfs_hide_paths":[],"susfs_redir_paths":[],"susfs_visible_packages":[]'
expect "tables after an update" "{\"prop_fix_switch\":true,$NO_FILES,\"sync_props\":{\"a\":\"2\",\"new\":\"1\",\"own\":\"x\"}}" \
    "$(merged '{"prop_fix_switch": false, "sync_props": {"a": "2", "old": "1", "own": "x"}}' "$DEFAULT_TABLE" "$NEW_TABLE")"
# versionCode 1 left them empty when it replaced 4.0.
expect "tables that the old version has emptied" "{\"prop_fix_switch\":true,$NO_FILES,\"sync_props\":{\"a\":\"1\",\"b\":\"1\",\"new\":\"1\"}}" \
    "$(merged '{"prop_fix_switch": false, "sync_props": {}}' "$DEFAULT_TABLE" "$NEW_TABLE")"
expect "tables that the user has emptied" "{\"prop_fix_switch\":false,\"rom_names\":[],$NO_FILES,\"sync_props\":{}}" \
    "$(merged '{"rom_names": [], "prop_fix_switch": false, "sync_props": {}}' "$DEFAULT_TABLE" \
        "$(echo "$NEW_TABLE" | "$JQ" 'del(.sync_props.new) | .rom_names = []')")"
expect "an entry of the wrong type is dropped" '["com.x"] ["/a"]' \
    "$(merged '{"exclude_packages": ["com.x"], "rom_names": [], "susfs_hide_paths": [5, "/a", null]}' "$DEFAULT_TABLE" "$(echo "$NEW_TABLE" | "$JQ" '.exclude_packages = []')" |
        "$JQ" -rc '"\(.exclude_packages) \(.susfs_hide_paths)"')"
expect "SUSFS showed everything to excluded apps before" '["com.x"] ["com.x"]' \
    "$(merged '{"exclude_packages": ["com.x"]}' "$DEFAULT_TABLE" "$(echo "$NEW_TABLE" | "$JQ" '.exclude_packages = []')" |
        "$JQ" -rc '"\(.exclude_packages) \(.susfs_visible_packages)"')"
# An update from versionCode 1 and 4.0, which had no rom_names, by a user who wants sqlite3 to stay.
"$JQ" '.susfs_hide_paths = (.susfs_hide_paths - ["/system/bin/sqlite3"] + ["/data/mine"])' \
    "$ROOT_DIR/modules/defaults_legacy.json" > "$WORK_DIR/old.json"
cp "$ROOT_DIR/modules/config.json" "$WORK_DIR/new_config/config.json"
merge_config "$WORK_DIR/new_config" "$WORK_DIR/old.json" "$ROOT_DIR/modules/defaults_legacy.json" || expect "merge" 0 1
expect "an update from versionCode 1" "/data/adbroot /data/lineageos_updates /data/mine /data/ssh /system/addon.d" \
    "$(config_list "$WORK_DIR/new_config" susfs_hide_paths | tr '\n' ' ' | sed 's/ $//')"
expect "everything else is that of the new version" "$("$JQ" -S 'del(.susfs_hide_paths) | map_values(if type == "array" then sort else . end)' "$ROOT_DIR/modules/config.json")" \
    "$("$JQ" -S 'del(.susfs_hide_paths)' "$WORK_DIR/new_config/config.json")"
echo 'not JSON' > "$WORK_DIR/old.json"
merge_config "$WORK_DIR/new_config" "$WORK_DIR/old.json" "$WORK_DIR/defaults.json" 2>/dev/null &&
    expect "a damaged configuration" 1 0

log() { :; }
echo '{"a":1}' > "$CONFIG_DIR/config.json"
update_config "$CONFIG_DIR" -c .
echo '{"a":1}' | cmp -s - "$CONFIG_DIR/config.json" || expect "the same content" '{"a":1}' "$(cat "$CONFIG_DIR/config.json")"
INODE=$(ls -i "$CONFIG_DIR/config.json")
update_config "$CONFIG_DIR" -c .
expect "an unchanged file is not written" "$INODE" "$(ls -i "$CONFIG_DIR/config.json")"
update_config "$CONFIG_DIR" -c '.b = 2'
expect "a change is" '{"a":1,"b":2}' "$(cat "$CONFIG_DIR/config.json")"
echo '{"exclude_packages": ["com.b"],}' > "$CONFIG_DIR/config.json"
check_config "$CONFIG_DIR"
expect "without defaults, a damaged file stays" config.json "$(ls "$CONFIG_DIR")"
echo '{"exclude_packages": []}' > "$CONFIG_DIR/config_defaults.json"
check_config "$CONFIG_DIR"
expect "defaults for a damaged file" '{"exclude_packages": []}' "$(cat "$CONFIG_DIR/config.json")"
expect "the damaged file is kept" '{"exclude_packages": ["com.b"],}' "$(cat "$CONFIG_DIR/config.json.invalid")"
rm "$CONFIG_DIR/config.json.invalid"
check_config "$CONFIG_DIR"
expect "a valid file stays" "config.json config_defaults.json" "$(ls "$CONFIG_DIR" | tr '\n' ' ' | sed 's/ $//')"

# --- file replacement
echo old > "$WORK_DIR/target"
chmod 0600 "$WORK_DIR/target"
echo new > "$WORK_DIR/source"
replace_file "$WORK_DIR/source" "$WORK_DIR/target"
expect "replaced" "new 600" "$(cat "$WORK_DIR/target") $(stat -c %a "$WORK_DIR/target")"
cmp() { return 1; } # a write that came out wrong
replace_file "$WORK_DIR/target" "$WORK_DIR/source" && expect "reports the failure" 1 0
unset -f cmp
expect "a failed write leaves no trace" "new source target" \
    "$(cat "$WORK_DIR/source") $(cd "$WORK_DIR" && echo so* ta*)"

# --- backups of files of other modules
echo original > "$WORK_DIR/theirs"
echo ours > "$WORK_DIR/ours"
backup "$WORK_DIR/theirs" "$WORK_DIR/ours" && replace_file "$WORK_DIR/ours" "$WORK_DIR/theirs"
backup "$WORK_DIR/theirs" "$WORK_DIR/ours" # by an update of this module
expect "changed" ours "$(cat "$WORK_DIR/theirs")"
restore "$WORK_DIR/theirs"
expect "restored" original "$(cat "$WORK_DIR/theirs")"
echo "their update" > "$WORK_DIR/theirs"
restore "$WORK_DIR/theirs" && expect "a file that its module has updated" 1 0
expect "it stays" "their update" "$(cat "$WORK_DIR/theirs")"

# --- names of copies
TEST_ROOT="$WORK_DIR/names"
mkdir -p "$TEST_ROOT/product/overlay" "$TEST_ROOT/vendor/overlay"
for FILE in product/overlay/PixelConfigOverlay2019 vendor/overlay/LineageSdkOverlay product/overlay/GmsOverlay \
    product/overlay/Dialer__lineage_x__auto_generated_rro_product; do
    touch "$TEST_ROOT/$FILE.apk"
done
for COUNT in 1 2 3 4 5; do
    NAME=$(new_copy_path)
    case "$NAME" in
        "$RESOURCE_CACHE/product@overlay@PixelConfigOverlay"*[!0-9]*.apk@idmap) expect "random digits" "" "$NAME" ;;
        "$RESOURCE_CACHE/product@overlay@PixelConfigOverlay"[0-9]*.apk@idmap) ;;
        *) expect "a name like the idmap of a neutral overlay" "" "$NAME" ;;
    esac
done
expect "names are unique and recorded" 5 "$(sort -u "$COPIES" | wc -l | tr -d ' ')"
rm -r "$TEST_ROOT"
case "$(new_copy_path)" in
    "$RESOURCE_CACHE/product@overlay@FrameworkOverlay"[0-9]*.apk@idmap) ;;
    *) expect "no overlay to imitate" "" "$(new_copy_path)" ;;
esac
TEST_ROOT=
rm "$COPIES"

# --- aliases

chown() { :; } # needs root
chcon() { :; }
mkdir -p "$RESOURCE_CACHE" "$WORK_DIR/overlay"
ORIGINAL="$WORK_DIR/overlay/LineageOverlay.apk"
MAP="$WORK_DIR/map"
echo one > "$ORIGINAL"
printf '%s\n' "$ORIGINAL" "$WORK_DIR/overlay/LineageGone.apk" | refresh_aliases "$MAP"
COPY=$(cut -f2 "$MAP")
expect "map lists existing files only" "$(printf '%s\t%s' "$ORIGINAL" "$COPY")" "$(cat "$MAP")"
expect "copy content" one "$(cat "$COPY")"
case "$COPY" in *[Ll]ineage*) expect "neutral name" "" "$COPY" ;; esac
echo two > "$ORIGINAL"
echo "$ORIGINAL" | refresh_aliases "$MAP"
expect "stale copy is replaced and keeps its name" two "$(cat "$COPY")"
echo real > "$RESOURCE_CACHE/product@overlay@Stock.apk@idmap"
echo "$ORIGINAL" | refresh_aliases "$MAP.reinstalled"
expect "every installation has its own names" 3 "$(ls "$RESOURCE_CACHE" | wc -l | tr -d ' ')"
echo keep > "$WORK_DIR/precious.apk@idmap"
echo "$RESOURCE_CACHE/../precious.apk@idmap" >> "$COPIES"
remove_copies "$MAP.reinstalled" "$WORK_DIR/no-such-map"
expect "copies of the previous installation are removed" \
    "$({ cut -f2 "$MAP.reinstalled"; echo "$RESOURCE_CACHE/product@overlay@Stock.apk@idmap"; } | sort)" \
    "$(ls -d "$RESOURCE_CACHE"/* | sort)"
expect "the record is up to date" "$(cut -f2 "$MAP.reinstalled")" "$(cat "$COPIES")"
remove_copies
expect "only own copies are removed" "product@overlay@Stock.apk@idmap" "$(ls "$RESOURCE_CACHE")"
expect "nothing outside the directory is removed" keep "$(cat "$WORK_DIR/precious.apk@idmap")"

# --- names of the ROM
expect "without names nothing belongs to a ROM" 1 "$(echo lineage | ROM_NAME_LIST=/dev/null grep -cvE "$(ROM_NAME_LIST=/dev/null rom_name_pattern)")"
expect "pattern" "adb_root|adbroot|crdroid|lineage|omnirom|pixelexperience|protonaosp" "$(rom_name_pattern)"
expect "names that a build may have" "guess:evolution guess:lineage" "$(rom_name_guesses <<'EOF' | tr '\n' ' ' | sed 's/ $//'
ro.build.flavor=lineage_tegu-userdebug
ro.build.flavor=Evolution_tegu-user
ro.build.flavor=aosp_tegu-user
ro.build.flavor=tegu-user
ro.product.name=lineage_tegu
EOF
)"
FACTS=$(printf 'hidden\torg.lineageos.etar\npath\t/product/app/Etar\nhidden\tlineageos.platform\n')
expect "one kind of fact" "org.lineageos.etar lineageos.platform" "$(echo "$FACTS" | values hidden | tr '\n' ' ' | sed 's/ $//')"

expect "files behind descriptors" "/data/resource-cache/a.apk@idmap
/product/overlay/B.apk
/system/framework/framework-res.apk" "$(file_targets <<'EOF'
total 0
lrwx------ 1 root root 64 2026-01-01 00:00 0 -> /dev/null
lr-x------ 1 root root 64 2026-01-01 00:00 3 -> /system/framework/framework-res.apk
lr-x------ 1 root root 64 2026-01-01 00:00 4 -> /product/overlay/B.apk (deleted)
lr-x------ 1 root root 64 2026-01-01 00:00 5 -> /data/resource-cache/a.apk@idmap
lrwx------ 1 root root 64 2026-01-01 00:00 6 -> /sys/kernel/tracing/trace_marker
lrwx------ 1 root root 64 2026-01-01 00:00 7 -> /memfd:jit (deleted)
lrwx------ 1 root root 64 2026-01-01 00:00 8 -> socket:[1234]
EOF
)"
echo /product/overlay/ApertureOverlay.apk >> "$WORK_DIR/paths"
echo /product/app/Etar >> "$WORK_DIR/paths"
expect "held files of the ROM" "/product/overlay/ApertureOverlay.apk
/product/app/Etar/Etar.apk
/vendor/overlay/LineageSdkOverlay.apk" "$(printf '%s\n' /product/overlay/ApertureOverlay.apk \
    /product/app/Etar/Etar.apk /product/app/Etar/lib.so /vendor/overlay/LineageSdkOverlay.apk \
    /system/framework/framework-res.apk /product/app/Etar2/x.apk | rom_files "$WORK_DIR/paths")"

# --- ROM files
TEST_ROOT="$WORK_DIR/root"
mkdir -p "$TEST_ROOT/system/etc/permissions" "$TEST_ROOT/product/app/LineageParts" "$TEST_ROOT/vendor/etc"
echo '<a name="org.lineageos.x"/>' > "$TEST_ROOT/system/etc/permissions/org.lineageos.x.xml"
echo '<a name="org.lineageos.x"/>' > "$TEST_ROOT/system/etc/permissions/other.xml"
echo '<!-- Copyright The LineageOS Project --><a/>' > "$TEST_ROOT/system/etc/permissions/stock.xml"
echo '<a/>' > "$TEST_ROOT/system/etc/permissions/clean.xml"
echo 'ro.x=lineage' > "$TEST_ROOT/system/etc/build.prop"
echo apk > "$TEST_ROOT/product/app/LineageParts/LineageParts.apk"
printf 'a\000lineage\000b' > "$TEST_ROOT/vendor/etc/policy"
expect "files named after the ROM, topmost only" "/product/app/LineageParts
/system/etc/permissions/org.lineageos.x.xml" "$(rom_named_paths | sed "s#^$TEST_ROOT##" | sort)"
mkdir -p "$TEST_ROOT/system/bin" "$TEST_ROOT/system/framework/oat/arm64"
echo ro.lineage.version > "$TEST_ROOT/system/bin/linker64"
echo org.lineageos.platform.jar > "$TEST_ROOT/system/framework/oat/arm64/apex@com.android.wifi@javalib@service-wifi.jar@classes.odex"
echo org.lineageos.platform.jar > "$TEST_ROOT/system/framework/oat/arm64/org.apache.http.legacy.odex"
mkdir -p "$TEST_ROOT/system_ext/framework/oat/arm64"
echo org.lineageos.platform.jar > "$TEST_ROOT/system_ext/framework/oat/arm64/apex@com.android.compos@javalib@service-compos.jar@classes.odex"
echo 'LineageOS licence' | gzip > "$TEST_ROOT/vendor/etc/NOTICE.xml.gz"
echo 'other licence' | gzip > "$TEST_ROOT/system/etc/NOTICE.xml.gz"
echo /apex/com.android.runtime/bin/linker64 > "$WORK_DIR/in_use"
ln -s linker64 "$TEST_ROOT/system/bin/linker_asan64"
expect "files that mention it, without those that every app has in memory" "/system/etc/permissions/org.lineageos.x.xml
/system/etc/permissions/other.xml
/system/etc/permissions/stock.xml
/system/framework/oat/arm64/apex@com.android.wifi@javalib@service-wifi.jar@classes.odex
/system/framework/oat/arm64/org.apache.http.legacy.odex
/system_ext/framework/oat/arm64/apex@com.android.compos@javalib@service-compos.jar@classes.odex
/vendor/etc/NOTICE.xml.gz
/vendor/etc/policy" "$(rom_shared_files "$WORK_DIR/in_use" | sed "s#^$TEST_ROOT##")"
# Indented like the texts of licenses.
seq 1 3000 | awk '{ printf "%s LineageOS %d /system/app/%d%d/x.apk\n", substr("                       ", 1, $1 * $1 % 23), $1, $1, $1 }' > "$WORK_DIR/NOTICE"
gzip -1 < "$WORK_DIR/NOTICE" > "$WORK_DIR/plain.gz"
{ # with a name, and with a hexadecimal 00 that spans two bytes in front of its end
    printf '\037\213\010\010\000\000\000\000\002\377N\020\001E\000'
    tail -c +11 "$WORK_DIR/plain.gz"
} > "$WORK_DIR/named.gz"
for WORD in plain named; do
    neutralize_gzip "$WORK_DIR/$WORD.gz" "$WORK_DIR/$WORD.copy" || expect "$WORD: compressed copy" 0 1
    expect "$WORD: size" "$(stat -c %s "$WORK_DIR/$WORD.gz")" "$(stat -c %s "$WORK_DIR/$WORD.copy")"
    expect "$WORD: contents" "$(sed 's/LineageOS/AndroidOS/' "$WORK_DIR/NOTICE" | tr -s ' \n' | cksum)" \
        "$(gzip -dc "$WORK_DIR/$WORD.copy" | tr -s ' \n' | cksum)"
done
expect "the name in the archive stays" "4e100145" "$(strings_of() { xxd -p "$1" | tr -d '\n'; }
    strings_of "$WORK_DIR/named.copy" | grep -o 4e10014500 | head -c 8)"
neutralize_gzip "$WORK_DIR/NOTICE" "$WORK_DIR/none.copy" && expect "not compressed" 1 0
BUILD=$(build_id)
echo one > "$TEST_ROOT/system/framework/framework.jar"
expect "a module replaces the framework" "$BUILD" "$(build_id)"
mkdir -p "$WORK_DIR/other/system"
echo ro.build.date.utc=1 > "$WORK_DIR/other/system/build.prop"
[ "$(TEST_ROOT="$WORK_DIR/other" build_id)" != "$BUILD" ] || expect "another build" different same
is_rom_only_file "$TEST_ROOT/system/etc/permissions/other.xml" || expect "ROM configuration" yes no
is_rom_only_file "$TEST_ROOT/system/etc/permissions/stock.xml" && expect "copyright notice only" no yes
is_rom_only_file "$TEST_ROOT/vendor/etc/policy" && expect "binary file" no yes
ETC="$WORK_DIR/etc"
mkdir -p "$ETC/vintf"
is_rom_only() { if is_rom_only_file "$ETC/$1"; then echo hidden; else echo copied; fi; }
printf '<!-- The LineageOS Project -->\n<permissions>\n<privapp-permissions\n package="org.lineageos.a">\n<permission name="android.permission.X"/>\n' > "$ETC/a.xml"
expect "permissions of the ROM's app" hidden "$(is_rom_only a.xml)"
echo '<privapp-permissions package="com.android.b">' >> "$ETC/a.xml"
expect "permissions of other apps, too" copied "$(is_rom_only a.xml)"
printf '# The LineageOS Project\nservice vendor.x /vendor/bin/x\n' > "$ETC/a.rc"
expect "a stock service" copied "$(is_rom_only a.rc)"
printf 'service vendor.lineage.x /vendor/bin/x\n' > "$ETC/b.rc"
expect "a service of the ROM" hidden "$(is_rom_only b.rc)"
printf 'on boot\n    mkdir /data/lineage\n' > "$ETC/c.rc"
expect "no service at all" copied "$(is_rom_only c.rc)"
cp "$ETC/a.xml" "$ETC/vintf/lineage.xml"
expect "interfaces" copied "$(is_rom_only vintf/lineage.xml)"

label_of() { echo label; }
printf '%s\n' "$TEST_ROOT/vendor/etc/policy" "$TEST_ROOT/system/etc/permissions/stock.xml" \
    "$TEST_ROOT/gone" | refresh_copies "$WORK_DIR/copies"
expect "copies" "2" "$(wc -l < "$WORK_DIR/copies" | tr -d ' ')"
copy_of() { copy_path "$WORK_DIR/copies" "$TEST_ROOT/$1"; }
expect "a path stays if an app needs it or something in it" "/system/app/B" \
    "$(echo /product/overlay/A/A.apk > "$WORK_DIR/needed"; echo /product/B.apk >> "$WORK_DIR/needed"
        printf '%s\n' /product/overlay/A /product/B.apk /system/app/B | without_needed "$WORK_DIR/needed")"
echo 'liblineage_camera.so 64' > "$WORK_DIR/libraries.txt"
names_rom_library "$WORK_DIR/libraries.txt" || expect "a list of libraries" yes no
names_rom_library "$TEST_ROOT/vendor/etc/policy" && expect "no list of libraries" no yes
echo evolution > "$ROM_WORD_LIST"
echo 'dlopen libevolution_camera.so' > "$WORK_DIR/word_libraries.txt"
names_rom_library "$WORK_DIR/word_libraries.txt" || expect "a library with a word" yes no
echo 'librevolution.so libx.so' > "$WORK_DIR/word_libraries.txt"
names_rom_library "$WORK_DIR/word_libraries.txt" && expect "a library with a part of a word" no yes
rm -f "$ROM_WORD_LIST"
echo "$WORK_DIR/libraries.txt" | refresh_copies "$WORK_DIR/library_map"
expect "names of libraries stay" "" "$(cat "$WORK_DIR/library_map")"
COPY=$(copy_of vendor/etc/policy)
expect "binary copy keeps its layout" "$(printf 'a\000android\000b' | od -c)" "$(od -c < "$COPY")"
expect "copyright copy keeps its size" "$(wc -c < "$TEST_ROOT/system/etc/permissions/stock.xml")" \
    "$(wc -c < "$(copy_of system/etc/permissions/stock.xml)")"
remove_copies
expect "copies are removed" "product@overlay@Stock.apk@idmap" "$(ls "$RESOURCE_CACHE")"
for WORD in lineage LineageOS LINEAGE crDroid OmniROM protonaosp PixelExperience adbroot ADBRootService \
    adb_root custom_version_prop LINEAGEos "The LineageOS Project"; do
    printf %s "$WORD" > "$WORK_DIR/word"
    expect "neutral word for $WORD has the same length" "${#WORD}" "$(neutralize "$WORK_DIR/word" | wc -c | tr -d ' ')"
    neutralize "$WORK_DIR/word" | mentions_rom && expect "neutral word for $WORD" "" "$WORD"
done

printf 'lineage Lineage LINEAGE crDroid' > "$WORK_DIR/word"
expect "each spelling keeps its style" "android Android ANDROID Android" "$(neutralize "$WORK_DIR/word")"
printf 'a\000Lineage\000b' > "$WORK_DIR/word"
expect "a name behind a zero" "a Android b" "$(neutralize "$WORK_DIR/word" | tr '\000' ' ')"

# An ordinary word is replaced only where it is a part of another name.
echo evolution > "$ROM_WORD_LIST"
rom_texts "$ROM_NAME_LIST" "$ROM_WORD_LIST" > "$ROM_TEXT_LIST"
printf 'org.evolution.x evolution_tegu /evolution/ the evolution. revolution' > "$WORK_DIR/word"
expect "words in the contents" "org.androidan.x androidan_tegu /androidan/ the evolution. revolution" \
    "$(neutralize "$WORK_DIR/word")"
mentions_rom "$WORK_DIR/word" || expect "the word is found" 0 1
neutralize "$WORK_DIR/word" | mentions_rom && expect "the word is gone" 1 0
rm "$ROM_WORD_LIST"
cp "$ROM_NAME_LIST" "$ROM_TEXT_LIST"

# --- OTA certificate; the archive holds a certificate with a made-up key
base64 -d > "$WORK_DIR/otacerts.zip" <<'EOF'
UEsDBBQAAAAAAAAAITrr48O0PgUAAD4FAAAbAAAAbGluZWFnZS9yZWxlYXNla2V5Lng1MDkucGVtLS0tLS1CRUdJTiBDRVJUSUZJ
Q0FURS0tLS0tCk1JSURzekNDQXB1Z0F3SUJBZ0lKQU5sS2dXMWlTZ0JRTUEwR0NTcUdTSWIzRFFFQkJRVUFNSEF4Q3pBSkJnTlYK
QkFZVEFsVlRNUk13RVFZRFZRUUlEQXBYWVhOb2FXNW5kRzl1TVJBd0RnWURWUVFIREFkVFpXRjBkR3hsTVJJdwpFQVlEVlFRS0RB
bE1hVzVsWVdkbFQxTXhFakFRQmdOVkJBc01DVXhwYm1WaFoyVlBVekVTTUJBR0ExVUVBd3dKClRHbHVaV0ZuWlU5VE1CNFhEVEUz
TURFd056QTBNakV5TmxvWERUUTBNRFV5TlRBME1qRXlObG93Y0RFTE1Ba0cKQTFVRUJoTUNWVk14RXpBUkJnTlZCQWdNQ2xkaGMy
aHBibWQwYjI0eEVEQU9CZ05WQkFjTUIxTmxZWFIwYkdVeApFakFRQmdOVkJBb01DVXhwYm1WaFoyVlBVekVTTUJBR0ExVUVDd3dK
VEdsdVpXRm5aVTlUTVJJd0VBWURWUVFECkRBbE1hVzVsWVdkbFQxTXdnZ0VpTUEwR0NTcUdTSWIzRFFFQkFRVUFBNElCRHdBd2dn
RUtBb0lCQVFDYVFkZHgKbThEbENpOVVlWjdENkEweVYzeWh4dXNRTlZwL3BNbnVFemhkZ3FmTThSWTdZSVdxei9RWlBtT0lyZEwz
SEVGbQppN0RWK2g5RWFZNnoyUDBpUjJ5UnR0c0FKVXB2bExuZUF5aE5jcGU4NFFZclVIV2F2K1FKTGxONG5jTG5EREZXCmU2REY2
ZzgwV1g2anlPMFNOMXlCcHN2d0ZUcGZoS25POHhnOVlvZXMwZlliUUdXS3I5VDVIa05vamJMWC9DRkcKYTVDMTJ2OGtTVzZUdU4w
Q0oweHhscnZnQlNwUGRKbSs0d2d0VW5lY3dlWUxNRlY2bjhUcERqTllmYUxIN0JFMgpXNENseXU4VU9WNkRxTTN5Rnp4aGhxdlE5
Um8vWkltdTAvZ2RRbWVNc2RiN0lFVnFqN1RaL2lOSWJaSzMzQUVtClMzQ1Z1dDhFS1U1em1MMmxBZ01CQUFHalVEQk9NQjBHQTFV
ZERnUVdCQlJnbVZmUTdwaUIxTmhHa09nRGhzY2oKdHpqU0l6QWZCZ05WSFNNRUdEQVdnQlJnbVZmUTdwaUIxTmhHa09nRGhzY2p0
empTSXpBTUJnTlZIUk1FQlRBRApBUUgvTUEwR0NTcUdTSWIzRFFFQkJRVUFBNElCQVFCajZRTzl5MjRvWFpMSC9ERm1tOUFGT20r
azJRNURlSzNpCkYweUJ0dXNnVllxLzlDbGVrOGo5TW1lYzBRWTdjS1hhRDBSNXJ1TVlUWUszN0NGV2k4RDFLbCtVeWY0emFKM1MK
Qnp4eHB0c1FSWHF2NUJsT2c3anRJbGVNd2ZZcllKWEsvelJwbnRNSVBYS24zQkZHZTdEbEdrK0V1ZTRqV0kzQwo5eXhobHNzQU5X
cWYxQWsrYzZqZEVrZDhzZVliVUlXNjd5Ulpqc1A0TFdLWHpBRTJhNkRWQ2o5MHFkNFRTSDJ5CjV4eFJocnZ3SlZxUHhQa3VZNWpO
QWpkc29kWUxRSFdxM3hSSmZyUG9IVktIdlBFbVc1REYraTlrbWM0RE9HMmkKMXd4QmRxdmdGVXAvdE9rZVU0aTk4aWRja2NiN01H
V2F6d1E1YnFQWURVSjNyT0VXUzRDeQotLS0tLUVORCBDRVJUSUZJQ0FURS0tLS0tClBLAQIUAxQAAAAAAAAAITrr48O0PgUAAD4F
AAAbAAAAAAAAAAAAAACAAQAAAABsaW5lYWdlL3JlbGVhc2VrZXkueDUwOS5wZW1QSwUGAAAAAAEAAQBJAAAAdwUAAAAA
EOF
neutralize_otacerts "$WORK_DIR/otacerts.zip" "$WORK_DIR/neutral.zip" || expect "otacerts" 0 1
expect "archive size" "$(wc -c < "$WORK_DIR/otacerts.zip")" "$(wc -c < "$WORK_DIR/neutral.zip")"
mentions_rom "$WORK_DIR/neutral.zip" && expect "archive names" clean ROM
CERTIFICATE=$(tr -d '\000' < "$WORK_DIR/neutral.zip" | sed -n '/^[A-Za-z0-9+\/=]\{4,64\}$/p' | base64 -d | tr -d '\000')
case "$CERTIFICATE" in *LineageOS*) expect "certificate subject" AndroidOS LineageOS ;; *AndroidOS*) ;; *) expect "certificate" valid damaged ;; esac
# public_key ZIP: the modulus in the certificate.
public_key() {
    tr -d '\000' < "$1" | sed -n '/^[A-Za-z0-9+\/=]\{4,64\}$/p' | base64 -d | xxd -p | tr -d '\n' |
        sed -n 's/.*0282010100//p' | cut -c 1-512
}
expect "size of the key" 512 "$(public_key "$WORK_DIR/otacerts.zip" | tr -d '\n' | wc -c)"
expect "key that updates are checked with" "$(public_key "$WORK_DIR/otacerts.zip")" "$(public_key "$WORK_DIR/neutral.zip")"
ZIP=$(xxd -p "$WORK_DIR/neutral.zip" | tr -d '\n')
ENTRY=$(hex_bytes "$ZIP" $((30 + $(hex_le "$ZIP" 26 2))) "$(hex_le "$ZIP" 18 4)")
expect "checksum of the entry" "$(crc32_le "$ENTRY")" "$(hex_bytes "$ZIP" 14 4)"
neutralize_otacerts "$WORK_DIR/source" "$WORK_DIR/none.zip" && expect "not an archive" 1 0
neutralize_otacerts "$WORK_DIR/neutral.zip" "$WORK_DIR/none.zip" && expect "nothing to do" 1 0

# --- patched libraries
LIBRARY=/system/lib64/libstagefright.so
MODULE="$WORK_DIR/mod"
mkdir -p "$TEST_ROOT/system/lib64" "$TEST_ROOT/system/lib" "$TEST_ROOT/apex/com.android.media/lib64" "$MODULE/bin"
# Like rename_symbol: "FILE -o COPY --skip-unchanged".
printf '#!/bin/sh\n[ -z "$FAIL" ] || exit 1\nsed s/ANetwork/BNetwork/ "$1" > "$3"\ncmp -s "$1" "$3" && rm "$3"\nexit 0\n' > "$MODULE/bin/rename_symbol"
chmod 755 "$MODULE/bin/rename_symbol"
echo "1 $MEDIA_SYMBOL" > "$TEST_ROOT$LIBRARY"
echo "stock" > "$TEST_ROOT/system/lib/libstagefright.so"
cp "$TEST_ROOT$LIBRARY" "$TEST_ROOT/apex/com.android.media/lib64/libstagefright.so"
expect "libraries with the symbol" "$LIBRARY /apex/com.android.media/lib64/libstagefright.so" \
    "$(media_libraries | tr '\n' ' ' | sed 's/ $//')"

# chown and chcon need root.
chown() { :; }
chcon() { [ "$1" = u:object_r:system_lib_file:s0 ]; }
vfs_rule_add() { echo "$1 ${2#"$WORK_DIR"}" >> "$WORK_DIR/rules"; }
patch_library "$MODULE" "$LIBRARY" || expect "patching" 0 1
PATCHED="$(sed s/ANetwork/BNetwork/ "$TEST_ROOT$LIBRARY")"
expect "patched copy" "$PATCHED" "$(cat "$MODULE/libraries$LIBRARY")"
patch_library "$MODULE" /system/lib/libstagefright.so && expect "nothing to patch" 1 0
FAIL=1
export FAIL
patch_library "$MODULE" "$LIBRARY" && expect "failure" 1 0
unset FAIL
expect "no other file is left" "bin libraries library_sums" "$(ls -A "$MODULE" | tr '\n' ' ' | sed 's/ $//')"
# mounted: the rules that mount_libraries adds.
mounted() {
    rm -f "$WORK_DIR/rules"
    mount_libraries "$MODULE"
    cat "$WORK_DIR/rules" 2>/dev/null
}
RULE="$LIBRARY /mod/libraries$LIBRARY"
expect "same ROM version" "$RULE" "$(mounted)"

# A restart of Android without the kernel: the copy already shows.
cp "$TEST_ROOT$LIBRARY" "$WORK_DIR/original.so"
echo "$PATCHED" > "$TEST_ROOT$LIBRARY"
expect "already in use" "" "$(mounted)"
[ -f "$MODULE/libraries$LIBRARY" ] || expect "the copy in use stays" "$LIBRARY" ""
# An update of the module when the backend cannot remove the rule.
mkdir "$WORK_DIR/newer"
keep_library "$MODULE/libraries$LIBRARY" "$MODULE" "$WORK_DIR/newer" "$LIBRARY" || expect "the library is still patched" 0 1
expect "it is kept with its checksums" "$PATCHED $(cat "$MODULE/library_sums")" \
    "$(cat "$WORK_DIR/newer/libraries$LIBRARY") $(cat "$WORK_DIR/newer/library_sums")"
cp "$WORK_DIR/original.so" "$TEST_ROOT$LIBRARY"
keep_library "$MODULE/libraries$LIBRARY" "$MODULE" "$WORK_DIR/newer" "$LIBRARY" && expect "the original is visible" 1 0

# An OTA, the new library, and the way back to the other slot.
vfs_backend() { echo "$BACKEND"; }
echo "2 $MEDIA_SYMBOL" > "$TEST_ROOT$LIBRARY"
expect "after an OTA" "" "$(mounted)"
[ ! -f "$MODULE/libraries$LIBRARY" ] || expect "the outdated copy is removed" "" "$LIBRARY"
patch_libraries "$MODULE"
[ ! -f "$MODULE/libraries$LIBRARY" ] || expect "nothing is patched without a backend" "" "$LIBRARY"
BACKEND=nomount
patch_libraries "$MODULE"
expect "the new library is patched" "2 ${PATCHED#1 }" "$(cat "$MODULE/libraries$LIBRARY")"
[ ! -d "$MODULE/libraries/apex" ] || expect "that of an APEX is not" "" apex
expect "and used" "$RULE" "$(mounted)"
cp "$WORK_DIR/original.so" "$TEST_ROOT$LIBRARY"
expect "back to the old system" "" "$(mounted)"
patch_libraries "$MODULE"
expect "one line for each library" "$RULE 1" "$(mounted) $(grep -c . "$MODULE/library_sums")"
: > "$MODULE/libraries$LIBRARY"
expect "a copy that was not written completely" "" "$(mounted)"
patch_libraries "$MODULE"
rm "$TEST_ROOT$LIBRARY"
expect "after an OTA without the library" "" "$(mounted)"
unset -f vfs_backend
unset -f chown chcon vfs_rule_add

# --- UIDs
expect "gaps between visible apps" "10000-10004 10006-10006 10009-19999" \
    "$(printf '%s\n' 10008 10005 1000 10007 10007 99001 | uid_gaps | tr '\n' ' ' | sed 's/ $//')"
expect "no visible app" "10000-19999" "$(printf '' | uid_gaps)"
PACKAGES_LIST="$WORK_DIR/packages.list"
USERS_DIR="$WORK_DIR/users"
mkdir -p "$USERS_DIR/0" "$USERS_DIR/10" "$USERS_DIR/x"
printf 'com.a 10000 0 /x\ncom.b 10005 0 /x\ncom.system 1000 0 /x\n' > "$PACKAGES_LIST"
printf 'com.a\ncom.system\n' > "$WORK_DIR/system_packages.txt"
expect "every user" "10001-19999 1010001-1019999" "$(ordinary_uids "$WORK_DIR/system_packages.txt" | tr '\n' ' ' | sed 's/ $//')"

# --- lists of the ROM
LISTS="$WORK_DIR/lists"
mkdir -p "$LISTS"
echo '{"rom_names": ["early"]}' > "$LISTS/config.json"
# The WebUI adds a name while PackageManager is asked, and PackageManager does not answer.
rom_facts() { echo '{"rom_names": ["early", "late"]}' > "$LISTS/config.json"; }
write_rom_lists "$LISTS" && expect "no answer" 1 0
expect "a name that came too late is not in use" early "$(cat "$LISTS/names_used.new")"
expect "the previous lists stay" "config.json names_used.new" "$(ls "$LISTS" | tr '\n' ' ' | sed 's/ $//')"
# The launchers of the first and another user, a dialog, and an error.
expect "launchers" "com.android.launcher3 com.teslacoilsw.launcher" "$(home_packages <<'EOF' | tr '\n' ' ' | sed 's/ $//'
priority=0 preferredOrder=0 match=0x108000 specificIndex=-1 isDefault=true
com.teslacoilsw.launcher/.NovaLauncher
priority=0 preferredOrder=0 match=0x0 specificIndex=-1 isDefault=false
android/com.android.internal.app.ResolverActivity
com.android.launcher3/.uioverrides.QuickstepLauncher
No activity found
EOF
)"
home_apps() { echo com.launcher; }
ANSWER="system	android
system	com.android.settings
name	lineage
framework	lineagesettings"
rom_facts() { echo "$ANSWER"; }
framework() { sed 1d "$LISTS/framework_names" 2>/dev/null; }
write_rom_lists "$LISTS" || expect "the search was cut off" 0 1
expect "an incomplete list is not used" "" "$(framework)"
expect "the others are" "android com.android.settings com.launcher" \
    "$(tr '\n' ' ' < "$LISTS/visible_packages" | sed 's/ $//')"
expect "nor one of apps" "" "$(cat "$LISTS/property_readers" 2>/dev/null)"
ANSWER="$ANSWER
done	framework
reader	com.android.settings
done	readers"
write_rom_lists "$LISTS" || expect "complete lists" 0 1
expect "what the framework needs" lineagesettings "$(framework)"
expect "who shows the properties" com.android.settings "$(cat "$LISTS/property_readers")"
ANSWER="system	android
system	com.android.settings"
write_rom_lists "$LISTS" || expect "cut off later" 0 1
expect "the last complete list stays" lineagesettings "$(framework)"
expect "that of the apps, too" com.android.settings "$(cat "$LISTS/property_readers")"
expect "no temporary file is left" "" "$(find "$LISTS" -name '*.new')"
unset -f rom_facts home_apps framework
(
    find_rom_lists() {
        echo start >> "$LISTS/order"
        sleep 1
        echo end >> "$LISTS/order"
    }
    write_rom_lists "$LISTS" &
    write_rom_lists "$LISTS" &
    wait
)
expect "one after the other" "start end start end" "$(tr '\n' ' ' < "$LISTS/order" | sed 's/ $//')"

# --- property index
MODDIR="$WORK_DIR"
echo ro.modversion >> "$ROM_NAME_LIST"
echo evolution > "$ROM_WORD_LIST"
index() { tr '\000\n\377' ' +#' < "$WORK_DIR/index" | sed 's/ $//'; }
# The four bytes before a name may be those of the number -1.
printf 'u:object_r:lineage_prop:s0\000lib_gui\000\377\377\377\377lineage\000lineagelegal\000llk\000evolution\000evolutionlegal\000modversion\000revolution\000' > "$WORK_DIR/index"
expect "parts that name the ROM" "evolution evolutionlegal lineage lineagelegal modversion" \
    "$(rom_labels "$WORK_DIR/index" | tr '\n' ' ' | sed 's/ $//')"
for LABEL in $(rom_labels "$WORK_DIR/index"); do
    rename_label "$WORK_DIR/index" "$LABEL" || expect "rename $LABEL" 0 1
done
expect "names are changed in place" \
    "u:object_r:lineage_prop:s0 lib_gui ####libeage libeagelegal llk evalution evalutionlegal moaversion revolution" "$(index)"
expect "nothing is left" "" "$(rom_labels "$WORK_DIR/index")"
printf 'lib_gui\000limit\000lineage\000llk\000' > "$WORK_DIR/index"
rename_label "$WORK_DIR/index" lineage || expect "second choice" 0 1
expect "a name that breaks the order is skipped" "lib_gui limit lioeage llk" "$(index)"
printf 'ab\000' > "$WORK_DIR/index"
rename_label "$WORK_DIR/index" ab && expect "no name fits" 1 0
# In an area, only names of the same length are neighbours.
printf 'adb\000adb_rooz\000adb_root\000init.svc.adb_root\000ada\n\000' > "$WORK_DIR/index"
rename_label "$WORK_DIR/index" adb_root area || expect "rename in an area" 0 1
expect "area" "adb adb_rooz ada_root init.svc.ada_root ada+" "$(index)"
# --- what the SELinux policy allows
SELINUX="$WORK_DIR/selinux"
expect "without SELinux" 0 "$(policy_allows any type file read; echo $?)"
mkdir -p "$SELINUX/class/file/perms"
: > "$SELINUX/enforce"
echo 6 > "$SELINUX/class/file/index"
echo 2 > "$SELINUX/class/file/perms/read"
echo 21 > "$SELINUX/class/file/perms/open"
# The kernel answers at the position after the question.
answer() { printf '%058d%s' 0 "$1" > "$SELINUX/access"; }
query() { policy_allows untrusted_app system_file file open read; echo $?; }
answer '100002 ffffffff 0 ffffffff 1 0'
expect "allowed" 0 "$(query)"
expect "the question" "u:r:untrusted_app:s0 u:object_r:system_file:s0 6 ffffffff" "$(head -n 1 "$SELINUX/access")"
answer '100000 ffffffff 0 ffffffff 1 0'
expect "one of two is not enough" 1 "$(query)"
answer '0 ffffffff 0 ffffffff 1 0'
expect "forbidden" 1 "$(query)"
answer ''
expect "no such domain" 2 "$(query)"
rm "$SELINUX/access"
expect "no answer" 2 "$(query)"
(
    label_of() { echo "u:object_r:${1##*.}:s0"; }
    policy_allows() { echo "$1 $2" >> "$WORK_DIR/asked"; [ "$2" = open ]; }
    expect "readable files" "a.open c.open" "$(printf '%s\n' a.open b.secret c.open d.secret | readable_by_apps | tr '\n' ' ' | sed 's/ $//')"
    expect "one question for each type" 2 "$(wc -l < "$WORK_DIR/asked" | tr -d ' ')"
    for ANSWER in 0 1 2; do
        policy_allows() { return "$ANSWER"; }
        expect "answer $ANSWER for zygote_next" "$((ANSWER != 1))" "$(can_have_copy /vendor/etc/selinux/vendor_seapp_contexts && echo 1 || echo 0)"
        can_have_copy /vendor/etc/selinux/vendor_file_contexts || expect "other files can have a copy" 1 0
    done
)
SELINUX=/sys/fs/selinux
# --- one entry in place of another
# An area as bionic writes it: each entry of the tree and each property gets its place at the end.
# area_with PROPERTY... > FILE
area_with() {
    # shellcheck disable=SC2059 # octal escapes
    printf "$(printf '%s\n' "$@" | LC_ALL=C awk '
        function put(at, value,    i) { for (i = 0; i < 4; i++) { byte[at + i] = value % 256; value = int(value / 256) } }
        function get(at) { return byte[at] + 256 * byte[at + 1] + 65536 * byte[at + 2] }
        function add(header, name,    at, i) {
            at = end
            for (i = 1; i <= length(name); i++) byte[at + header + i - 1] = code[substr(name, i, 1)]
            end += int((header + length(name) + 4) / 4) * 4
            return at
        }
        BEGIN { for (i = 1; i < 128; i++) code[sprintf("%c", i)] = i; end = 116 }
        {
            count = split($0, part, ".")
            parent = 0
            for (i = 1; i <= count; i++) {
                for (at = parent + 16; get(at); at = node + (length(part[i]) < length(name[node]) ||
                    (length(part[i]) == length(name[node]) && part[i] "" < name[node] "") ? 8 : 12)) {
                    node = get(at)
                    if (name[node] == part[i]) break
                }
                if (!get(at)) {
                    node = add(20, part[i])
                    name[node] = part[i]
                    put(node, length(part[i]))
                    put(at, node)
                }
                parent = node
            }
            property = add(96, $0)
            byte[property + 4] = code["1"]
            put(node + 4, property)
        }
        END {
            value = end
            for (i = 0; i < 4; i++) {
                printf "\\%03o", value % 256
                value = int(value / 256)
            }
            for (i = 4; i < 128; i++) printf "\\%03o", 0
            for (i = 0; i < end + 8; i++) printf "\\%03o", byte[i]
        }')"
}
# in_area FILE: the properties in the order of the tree, and how many bytes belong to nothing.
in_area() {
    od -An -v -tu1 "$1" | tr -s ' ' '\n' | LC_ALL=C awk '
        /./ { byte[count++ - 128] = $1 }
        function get(at) { return byte[at] + 256 * byte[at + 1] + 65536 * byte[at + 2] }
        function text(at,    out) { for (; byte[at]; at++) out = out sprintf("%c", byte[at]); return out }
        function visit(node,    name, property) {
            if (get(node + 8)) visit(get(node + 8))
            name = text(node + 20)
            used += int((20 + length(name) + 4) / 4) * 4
            if (get(node) != length(name)) print "length of " name
            property = get(node + 4)
            if (property) {
                print text(property + 96)
                used += int((96 + length(text(property + 96)) + 4) / 4) * 4
            }
            if (get(node + 16)) visit(get(node + 16))
            if (get(node + 12)) visit(get(node + 12))
        }
        END { visit(0); print "gaps:", get(-128) - used - 92 }' | tr '\n' ' ' | sed 's/ $//'
}
AREA="$WORK_DIR/area"
area_with init.svc.mmmmmmmm init.svc.adb_root init.svc.adbd init.svc.aaaaaaaa init.svc.bbbbbbbb init.svc.zygote \
    init.svc.bbbbbbba init.svc.cc.x > "$AREA"
expect "area" "init.svc.adbd init.svc.zygote init.svc.aaaaaaaa init.svc.adb_root init.svc.bbbbbbba init.svc.bbbbbbbb \
init.svc.mmmmmmmm init.svc.cc.x gaps: 0" "$(in_area "$AREA" | sed 's/init.svc.cc.x \(.*\) gaps/\1 init.svc.cc.x gaps/')"
cp "$AREA" "$AREA.old"
for NEW in init.svc.bbbbbbbb init.svc.adb init.svc.cc.adb_root init.xvc.adb_boot; do
    ! rename_property "$AREA" init.svc.adb_root "$NEW" || expect "$NEW does not fit" 1 0
done
! rename_property "$AREA" init.svc.cc init.svc.dd || expect "an entry without a property" 1 0
! rename_property "$AREA" init.svc.none init.svc.some || expect "an unknown property" 1 0
cmp "$AREA" "$AREA.old" || expect "nothing changes after a failure" 0 1
rename_property "$AREA" init.svc.adb_root init.svc.dumpstate || expect "longer, with neighbours on both sides" 0 1
expect "an entry moves" "$(in_area "$AREA.old" | sed 's/init.svc.adb_root \(.*\) gaps/\1 init.svc.dumpstate gaps/')" "$(in_area "$AREA")"
rename_property "$AREA" init.svc.dumpstate init.svc.adb_root || expect "and back" 0 1
expect "as before" "$(in_area "$AREA.old")" "$(in_area "$AREA")"
rename_property "$AREA" init.svc.mmmmmmmm init.svc.aaaaaaab || expect "the first entry" 0 1
expect "the first entry moves" "$(in_area "$AREA.old" | sed -e 's/init.svc.mmmmmmmm //' -e 's/init.svc.aaaaaaaa /&init.svc.aaaaaaab /')" \
    "$(in_area "$AREA")"
mkdir -p "$TEST_ROOT/system/etc/init" "$TEST_ROOT/vendor/etc/init/hw"
cat > "$TEST_ROOT/system/etc/init/a.rc" <<'EOF'
service adb_root /system_ext/bin/adb_root
service dumpstate /system/bin/dumpstate -s
service bugreportd /system/bin/dumpstate -w
service watched_x /system/bin/x
service ab /system/bin/x
    class main
on property:init.svc.watched_x=stopped && property:init.svc.other=running
EOF
echo 'service vendor.charge /vendor/bin/x' > "$TEST_ROOT/vendor/etc/init/hw/b.rc"
expect "other services" "init.svc.dumpstate init.svc.bugreportd" "$(substitutes init.svc.adb_root | tr '\n' ' ' | sed 's/ $//')"
expect "of the vendor" init.svc.vendor.charge "$(substitutes init.svc.vendor.lhealt)"
expect "not for other properties" "" "$(substitutes ro.lineage.version)"
sed -i '$d' "$ROM_NAME_LIST"
rm -f "$ROM_WORD_LIST"
mkdir -p "$TEST_ROOT/system/etc/selinux" "$TEST_ROOT/vendor/etc/selinux"
cat > "$TEST_ROOT/system/etc/selinux/plat_property_contexts" <<'EOF'
#line 1 "device/lineage/x"
ro.lineage.version u:object_r:custom_version_prop:s0
ro.lineage.device u:object_r:custom_version_prop:s0
ro.modversion u:object_r:custom_version_prop:s0
ro.lineagelegal.url u:object_r:legal_url_prop:s0
ro.url.legal u:object_r:legal_url_prop:s0 exact string
ro.other u:object_r:other_versio_prop:s0
EOF
echo 'ro.vendor.x u:object_r:vendor_carrier_prop:s0' > "$TEST_ROOT/vendor/etc/selinux/vendor_property_contexts"
expect "types that only the ROM uses" "$(printf 'custom_version_prop\tvendor_carrier_prop')" "$(rom_property_types)"
expect "parts of other names" "legal modversion other ro url vendor x" "$(shared_labels | sort | tr '\n' ' ' | sed 's/ $//')"
getprop() { [ "$1" != ro.product.device ] || echo tegu; }
expect "the usual name of the device" tegu "$(rom_device)"
echo 'ro.lineage.device=tegu_rom' > "$TEST_ROOT/system/build.prop"
expect "the ROM's name of the device" tegu_rom "$(rom_device)"
unset -f getprop
AREAS="$WORK_DIR/areas"
mkdir "$AREAS"
printf 'u:object_r:abc_prop:s0\000u:object_r:custom_version_prop:s0\000u:object_r:dalvik_runtime_prop:s0\000' > "$AREAS/property_info"
touch "$AREAS/u:object_r:abc_prop:s0" "$AREAS/u:object_r:custom_version_prop:s0"
policy_allows() { [ "$2" = general_secret_prop ]; }
drop_property_type "$AREAS" custom_version_prop && expect "the replacement must exist" 1 0
touch "$AREAS/u:object_r:dalvik_runtime_prop:s0"
drop_property_type "$AREAS" custom_version_prop || expect "drop a type" 0 1
expect "an existing type takes its place" \
    "u:object_r:abc_prop:s0 u:object_r:dalvik_runtime_prop:s0 u:object_r:dalvik_runtime_prop:s0" \
    "$(tr '\000' ' ' < "$AREAS/property_info" | sed 's/ $//')"
expect "its area is gone" "property_info u:object_r:abc_prop:s0 u:object_r:dalvik_runtime_prop:s0" \
    "$(ls "$AREAS" | tr '\n' ' ' | sed 's/ $//')"
touch "$AREAS/u:object_r:lineage_prop:s0" "$AREAS/u:object_r:private_prop:s0"
printf 'u:object_r:abcdefg_prop:s0\000u:object_r:lineage_prop:s0\000u:object_r:private_prop:s0\000' > "$AREAS/property_info"
touch "$AREAS/u:object_r:abcdefg_prop:s0"
policy_allows() { [ "$2" = abcdefg_prop ]; }
drop_property_type "$AREAS" lineage_prop || expect "drop another type" 0 1
expect "rather one that apps cannot read" \
    "u:object_r:abcdefg_prop:s0 u:object_r:private_prop:s0 u:object_r:private_prop:s0" \
    "$(tr '\000' ' ' < "$AREAS/property_info" | sed 's/ $//')"
unset -f policy_allows
# --- services that a ROM lets apps find
cat > "$TEST_ROOT/system/etc/selinux/plat_service_contexts" <<'EOF'
# lineagehardware u:object_r:comment_service:s0
activity          u:object_r:activity_service:s0
lineagehardware   u:object_r:lineage_hardware_service:s0
profile           u:object_r:lineage_profile_service:s0
lineagedisplay    u:object_r:activity_service:s0
*                 u:object_r:default_android_service:s0
EOF
printf 'vendor.rom.IX/default u:object_r:hal_rom_service:s0\nlineage.unknown u:object_r:default_android_service:s0' > "$TEST_ROOT/vendor/etc/selinux/vendor_service_contexts"
printf 'lineagedisplay\nlineagehardware\nlineage.unknown\nprofile\nvendor.rom.IX/default\n' > "$WORK_DIR/services"
expect "rules for the types that only the ROM uses" \
    "$(printf 'deny untrusted_app_all %s service_manager find\n' hal_rom_service lineage_hardware_service lineage_profile_service)" \
    "$(rom_service_rules "$WORK_DIR/services")"
expect "no rules without services" "" "$(rom_service_rules /dev/null)"
# --- apps that do not survive
PROC_DIR="$WORK_DIR/proc"
LOG="$WORK_DIR/starts.log"
rm -rf "$PROC_DIR"
# start_app PID NAME [stays]
start_app() {
    echo "12-22 12:51:18.7  900  901 I lineage_hide: [$1] enabled uid=10247 process=$2 aliased_fds=8" >> "$LOG"
    [ -z "$3" ] || mkdir -p "$PROC_DIR/$1"
}
# Java and native code report a crash in different ways.
crash_app() { echo "12-22 12:51:19.1  $1  $1 E AndroidRuntime: Process: $2, PID: $1" >> "$LOG.crashes"; }
abort_app() { echo "12-22 12:51:19.1  999  999 F DEBUG   : pid: $1, tid: $1, name: main  >>> $2 <<<" >> "$LOG.crashes"; }
verdict() { if every_app_dies "$LOG" cat "$LOG.crashes"; then echo off; else echo on; fi; }
sleep() { :; }
: > "$LOG.crashes"
echo "12-22 12:51:18.7  900  901 I lineage_hide: [1] binder transactions resolved: 87/87" > "$LOG"
expect "no app has started" on "$(verdict)"
for ID in 101 102 103; do
    start_app $ID com.keyboard
    crash_app $ID com.keyboard
done
expect "one app crashes on its own" on "$(verdict)"
for ID in 111 112 113 114; do start_app $ID "com.detector:isolated$ID"; done
expect "others were only short" on "$(verdict)"
crash_app 555 com.foreign
expect "an app without the module crashes" on "$(verdict)"
start_app 104 com.mail
abort_app 104 com.mail
expect "every app crashes" off "$(verdict)"
start_app 105 com.mail stays
expect "one app stays" on "$(verdict)"
rmdir "$PROC_DIR/105"
# Each new process exists for a moment.
NEXT=200
sleep() {
    NEXT=$((NEXT + 1))
    rm -rf "$PROC_DIR"
    start_app $NEXT com.app$NEXT stays
    abort_app $NEXT com.app$NEXT
}
expect "a crash loop" off "$(verdict)"
unset -f sleep

mkdir -p "$WORK_DIR/note"
printf 'id=x\ndescription=Hide it\n' > "$WORK_DIR/note/module.prop"
set_note "$WORK_DIR/note" "Off: a / b"
set_note "$WORK_DIR/note" "Off: c - d"
expect "note for the user" "description=[Off: c - d] Hide it" "$(tail -n 1 "$WORK_DIR/note/module.prop")"
set_note "$WORK_DIR/note"
expect "note removed" "description=Hide it" "$(tail -n 1 "$WORK_DIR/note/module.prop")"

# --- mounts of other modules
expect "mounts over the ROM's files, the latest first" "/vendor/etc/selinux/a.cil
/product/overlay
/system/etc/hosts" "$(foreign_mounts <<'EOF'
44 1 253:0 / / ro,relatime shared:1 - erofs /dev/block/dm-0 ro
55 44 253:2 / /system_ext ro,relatime shared:4 - erofs /dev/block/dm-2 ro
57 44 253:4 / /vendor ro,relatime shared:7 master:2 - erofs /dev/block/dm-4 ro
58 57 8:5 / /vendor/firmware_mnt ro,relatime - vfat /dev/block/sda5 ro
70 44 254:56 /adb/modules/x/system/etc/hosts /system/etc/hosts rw shared:36 - f2fs /dev/block/dm-56 rw
71 44 0:30 / /product/overlay ro,relatime - overlay KSU ro
72 57 0:24 /vendor/x/a.cil /vendor/etc/selinux/a.cil rw,nosuid shared:7 - tmpfs tmpfs rw
73 44 0:24 /x /systemd rw - tmpfs tmpfs rw
74 44 0:25 /media /storage/emulated rw - fuse /dev/fuse rw
EOF
)"
# "adb remount" and some manufacturers use overlays that apps see, too.
MODDIR="$WORK_DIR/note"
OWN_OVERLAY='80 44 0:31 / /product/app ro - overlay overlay ro,lowerdir=/product/app,upperdir=/mnt/scratch/overlay/product/upper'
MODULE_OVERLAY='81 80 0:32 / /product/app ro - overlay KSU ro,lowerdir=/data/adb/modules/x/product/app:/product/app'
{
    echo "$OWN_OVERLAY"
    echo "82 44 0:33 / /vendor/lib ro - overlay KSU ro,lowerdir=/data/adb/modules/y/vendor/lib:/vendor/lib"
} | system_overlays > "$MODDIR/system_overlays"
expect "overlays of the system" /product/app "$(cat "$MODDIR/system_overlays")"
expect "they stay" "" "$(echo "$OWN_OVERLAY" | foreign_mounts)"
expect "that of a module above does not" /product/app "$(printf '%s\n' "$OWN_OVERLAY" "$MODULE_OVERLAY" | foreign_mounts)"
unset MODDIR

# --- builds
TEST_ROOT="$WORK_DIR/build"
mkdir -p "$TEST_ROOT/system" "$TEST_ROOT/product/etc"
echo ro.build.date.utc=1 > "$TEST_ROOT/system/build.prop"
FIRST=$(build_id)
expect "same build" "$FIRST" "$(build_id)"
echo ro.product.build.date.utc=2 > "$TEST_ROOT/product/etc/build.prop"
[ "$FIRST" != "$(build_id)" ] || expect "another build" different same

# --- what earlier versions left in /data/system
TEST_ROOT="$WORK_DIR/android"
mkdir -p "$TEST_ROOT/data/system/lineage_hide/system/bin"
printf '#!/system/bin/sh\n[ $(exec /system/bin/id -u) -lt 10000 ] && exec cmd\n' > "$TEST_ROOT/data/system/pm"
echo other > "$TEST_ROOT/data/system/service"
touch "$TEST_ROOT/data/system/pm_" "$TEST_ROOT/data/system/service_"
remove_old_files
expect "only files of the old version and 2.1 are removed" "service service_" "$(ls "$TEST_ROOT/data/system" | tr '\n' ' ' | sed 's/ $//')"
TEST_ROOT=

# --- properties.sh
# The properties of a made-up device, one file each.
MODDIR="$WORK_DIR/module"
PROPERTIES="$WORK_DIR/properties"
getprop() {
    local NAME
    case "$1" in
        -Z) [ -z "$2" ] || echo "u:object_r:other_prop:s0" ;;
        '') for NAME in "$PROPERTIES"/*; do echo "[${NAME##*/}]: [$(cat "$NAME")]"; done ;;
        *) cat "$PROPERTIES/$1" 2>/dev/null ;;
    esac
}
resetprop() {
    case "$1" in
        -n) echo "$3" > "$PROPERTIES/$2" ;;
        -d) rm -f "$PROPERTIES/$2" ;;
    esac
}
# properties_after CONFIGURATION: what properties.sh makes of them.
properties_after() {
    rm -rf "$MODDIR" "$PROPERTIES"
    mkdir "$MODDIR" "$PROPERTIES"
    while IFS='=' read -r NAME VALUE; do echo "$VALUE" > "$PROPERTIES/$NAME"; done <<EOF
ro.boot.vbmeta.avb_version=1.3
ro.bootmode=recovery2
ro.build.fingerprint=x/lineage_y/y:16/ID/1:userdebug/test-keys
ro.build.flavor=${FLAVOR:-lineage_y-userdebug}
ro.build.id=ID
ro.build.tags=test-keys
ro.build.type=userdebug
ro.build.version.incremental=1
ro.build.version.release=16
ro.debuggable=1
ro.lineage.version=23
ro.product.brand=x
ro.product.device=y
ro.product.model=Y
ro.product.name=y
ro.product.vendor.model=Other
ro.product.vendor.name=$PREFIX
EOF
    cp "$ROOT_DIR/modules/config.json" "$MODDIR/config_defaults.json"
    "$JQ" "$1" "$ROOT_DIR/modules/config.json" > "$MODDIR/config.json"
    ( . "$ROOT_DIR/modules/properties.sh" )
    getprop | sed 's/^.\(.*\)\]: \[\(.*\).$/\1=\2/'
}
ALWAYS='ro.boot.flash.locked=1
ro.boot.vbmeta.avb_version=1.3
ro.boot.vbmeta.device_state=locked
ro.boot.vbmeta.hash_alg=sha256
ro.boot.vbmeta.size=4096
ro.boot.verifiedbootstate=green
ro.bootmode=unknown'
STOCK_VALUES="$ALWAYS
ro.build.fingerprint=x/y/y:16/ID/1:user/release-keys
ro.build.flavor=y-user
ro.build.id=ID
ro.build.tags=release-keys
ro.build.type=user
ro.build.version.incremental=1
ro.build.version.release=16
ro.debuggable=0
ro.product.brand=x
ro.product.device=y
ro.product.model=Y
ro.product.name=y
ro.product.vendor.model=Y
ro.product.vendor.name=y"
PREFIX=lineage_y
expect "properties of a stock build" "$STOCK_VALUES" "$(properties_after .)"
expect "entries of the user" "$(echo "$STOCK_VALUES" | sed -e 's/^\(ro.product.vendor.model\)=.*/\1=Mine/' -e '1i\
my.new=a b' -e 's/^\(ro.debuggable\)=.*/\1=1/')" \
    "$(properties_after '.sync_props += {"my.new": "a b", "ro.product.vendor.model": "Mine"} | del(.sync_props["ro.debuggable"])')"
expect "without the corrections" "$ALWAYS
ro.build.fingerprint=x/y/y:16/ID/1:userdebug/test-keys
ro.build.flavor=y-userdebug" "$(properties_after '.prop_fix_switch = false' | head -n 9)"
# The name of the product shows a ROM whose name nobody knows, and the user has changed it.
expect "an unknown product" y "$(PREFIX=unheard_y FLAVOR=unheard_y-userdebug properties_after '.sync_props += {"ro.build.flavor": "y-user"}' | sed -n 's/^ro.product.vendor.name=//p')"

# Before zygote starts, only the names of the product change.
TEST_ROOT="$WORK_DIR/early_root"
mkdir -p "$TEST_ROOT/system"
echo ro.build.flavor=lineage_y-userdebug > "$TEST_ROOT/system/build.prop"
rm -rf "$PROPERTIES"
mkdir "$PROPERTIES"
while IFS='=' read -r NAME VALUE; do echo "$VALUE" > "$PROPERTIES/$NAME"; done <<EOF
ro.build.fingerprint=x/lineage_y/y:16/ID/1:userdebug/test-keys
ro.build.flavor=lineage_y-userdebug
ro.product.device=y
ro.product.name=lineage_y
ro.product.name_for_attestation=lineage_y
ro.product.system.name=mainline
ro.product.vendor.name=lineage_y_global
EOF
cp -r "$PROPERTIES" "$WORK_DIR/early_before"
eval "$(sed -n '/^prefix=[$](rom_product_prefix)$/,/rename_product/p' "$ROOT_DIR/modules/post-fs-data.sh")"
expect "what zygote reads" "ro.product.name=y
ro.product.name_for_attestation=y
ro.product.vendor.name=y_global" "$(cd "$PROPERTIES" && for NAME in *; do
    cmp -s "$NAME" "$WORK_DIR/early_before/$NAME" || echo "$NAME=$(cat "$NAME")"
done)"

# An entry that shares its area with others must not leave a gap there.
eval "$(sed -n '/^remove_property() {$/,/^}$/p' "$ROOT_DIR/modules/properties.sh")"
set_prop() { [ "$1" = ro.lineage.stubborn ] || resetprop -n "$1" "$2"; }
TEST_ROOT="$WORK_DIR/areas_root"
mkdir -p "$TEST_ROOT/dev/__properties__"
: > "$TEST_ROOT/dev/__properties__/u:object_r:other_prop:s0"
# removal NAME SHARED_TYPE: what remains of the property, and whether its name has to change
removal() {
    echo "$2" > "$MODDIR/.shared_types"
    : > "$MODDIR/.renamed"
    echo NIGHTLY > "$PROPERTIES/$1"
    remove_property "$1" ""
    [ -e "$PROPERTIES/$1" ] && echo "entry '$(cat "$PROPERTIES/$1")' $(cat "$MODDIR/.renamed")" || echo gone
}
expect "a property among others" "entry '' ro.lineage.x" "$(removal ro.lineage.x u:object_r:other_prop:s0)"
expect "a property on its own" gone "$(removal ro.lineage.x u:object_r:third_prop:s0)"
expect "a value that cannot change" gone "$(removal ro.lineage.stubborn u:object_r:other_prop:s0)"
rm "$TEST_ROOT/dev/__properties__/u:object_r:other_prop:s0"
expect "a property without a known area" gone "$(removal ro.lineage.x u:object_r:other_prop:s0)"
TEST_ROOT=
unset -f getprop resetprop set_prop remove_property
unset MODDIR

# --- Ways to reach SUSFS -----------------------------------------------------

WAYS="$WORK_DIR/susfs"
mkdir -p "$WAYS"
printf '#!/bin/sh\n[ $# = 0 ] && echo "add_sus_path </path>"\n[ "$1 $2" != "show version" ] || echo v2.4.0\n' > "$WAYS/tool"
# "ksud susfs" of KernelSU Next, which hides nothing itself, and one that does.
printf '#!/bin/sh\ncase "$2" in version) echo v2.3.0 ;; --help) echo "  load  autoload  version  features" ;; *) exit 2 ;; esac\n' > "$WAYS/ksud"
printf '#!/bin/sh\ncase "$2" in version) echo v2.1.0 ;; --help) echo "  add-sus-path  version" ;; esac\n' > "$WAYS/ksud_full"
printf '#!/bin/sh\nexit 1\n' > "$WAYS/ksud_none"
chmod 0755 "$WAYS"/*
way() { # TOOL KSUD PROC
    (SUSFS_TOOL="$WAYS/$1" KSUD="$WAYS/$2" SUSFS_PROC="$WAYS/$3"
        susfs_takes_paths && echo tool && exit
        susfs_is_available && echo proc && exit
        echo "none $(susfs_version)")
}
: > "$WAYS/proc_path"
expect "the tool of SUSFS" tool "$(way tool ksud none)"
expect "a root manager that hides paths" tool "$(way - ksud_full none)"
expect "a loadable SUSFS that ksud only shows" proc "$(way - ksud proc)"
expect "a loadable SUSFS that nothing shows" proc "$(way - ksud_none proc)"
expect "a kernel without a tool" "none 2.3.0" "$(way - ksud none)"
expect "no SUSFS" "none " "$(way - ksud_none none)"

# quiet TOOL PROC: what susfs_quiet does
printf '#!/bin/sh\n[ $# = 0 ] && echo "add_sus_path </path> enable_log <0|1>"\n[ "$1 $2" != "show version" ] || echo v2.4.0\n[ "$1" != enable_log ] || echo "$*" > "%s"\n' \
    "$WAYS/told" > "$WAYS/tool_with_log"
chmod 0755 "$WAYS/tool_with_log"
quiet() {
    rm -f "$WAYS/told"
    (SUSFS_TOOL="$WAYS/$1" KSUD="$WAYS/ksud" SUSFS_PROC="$WAYS/$2" && susfs_quiet)
    echo "$? $(cat "$WAYS/told" "$WAYS/$2_enable_log" 2>/dev/null)"
}
echo 1 > "$WAYS/proc_enable_log"
expect "the log of SUSFS" "0 enable_log 0" "$(quiet tool_with_log none)"
expect "a tool without a switch for it" "0 " "$(quiet tool none)"
expect "the log of a loadable SUSFS" "0 0" "$(quiet - proc)"
expect "no SUSFS and no log" "0 " "$(quiet - none)"

# --- Who has disabled the browser --------------------------------------------

# disabled_app STATE CALLER [USER]
disabled_app() {
    (dumpsys() { printf 'Packages:\n    User %s: ceDataInode=1 installed=true enabled=%s instant=false\n      lastDisabledCaller: %s\n    User 10: ceDataInode=2 enabled=0 instant=false\n' "$ANSWER_USER" "$ANSWER_STATE" "$ANSWER_CALLER"; }
        ANSWER_STATE=$1 ANSWER_CALLER=$2 ANSWER_USER=${3:-0}
        disabled_by_shell com.x && echo yes || echo no)
}
expect "disabled by an earlier version" yes "$(disabled_app 2 shell:0)"
expect "disabled in the settings" no "$(disabled_app 3 com.android.settings)"
expect "disabled by the system" no "$(disabled_app 2 android)"
expect "enabled again" no "$(disabled_app 1 shell:1000)"
expect "disabled for another user" no "$(disabled_app 2 shell:0 11)"

# switched_off VERSION_CODE [FILE...]: with an old module of this version, and other traces
OLD="$WORK_DIR/browser"
switched_off() {
    rm -rf "$OLD"
    mkdir -p "$OLD/module" "$OLD/data/system"
    [ -z "$1" ] || printf 'id=lineage_hide\nversionCode=%s\n' "$1" > "$OLD/module/module.prop"
    [ -z "$2" ] || mkdir -p "$OLD/$2"
    (TEST_ROOT="$OLD" && switched_browser_off "$OLD/module" && echo yes || echo no)
}
expect "the browser and versionCode 1" yes "$(switched_off 1)"
expect "the browser and 4.0" yes "$(switched_off 21)"
expect "the browser after versionCode 1 was removed" yes "$(switched_off "" data/system/lineage_hide)"
expect "the browser and 3.x, which left it alone" no "$(switched_off 20)"
expect "the browser and a version with a filter" no "$(switched_off 21 module/hide-files.sh)"
expect "the browser on a new installation" no "$(switched_off "")"

# --- Localization packs -----------------------------------------------------

LOCALE_DIR="$ROOT_DIR/locales"
expect "language code from script" zh-CN "$(locale_normalize zh-Hans-CN)"
expect "language code from region" en "$(locale_normalize en-US)"
expect "legacy Indonesian code" id "$(locale_normalize in-ID)"
expect "language fallback" en "$(locale_normalize es-ES)"
expect "Chinese region" zh-HK "$(locale_normalize zh-Hant-MO)"
expect "locale manifest fallback" en "$(locale_fallback)"
locale_init zh-TW
expect "localized installer message" "* 正在識別屬於 ROM 的內容。" "$(locale_string finding_rom)"
expect "localized message with argument" "* 對應用程式隱藏的套件：7。若要讓某個應用程式可見，請在 WebUI 中將其排除並重新啟動手機。" \
    "$(locale_string hidden_packages 7)"
locale_init de-DE
expect "German installer message" "* Es wird ermittelt, was zur ROM gehört." "$(locale_string finding_rom)"
expect "localized module note" "Zygisk ist nicht aktiv, daher werden Apps nicht gefiltert" \
    "$(locale_string note_zygisk_inactive)"
for LOCALE_CODE in "$ROOT_DIR"/locales/strings/*.xml; do
    for LOCALE_KEY in missing_file hidden_packages note_zygisk_inactive note_disabled_no_app; do
        grep -qF "name=\"$LOCALE_KEY\"" "$LOCALE_CODE" ||
            expect "missing $LOCALE_KEY in ${LOCALE_CODE##*/}" 1 0
    done
done

echo "common.sh, properties.sh and leftovers: ok"
