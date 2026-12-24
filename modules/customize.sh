#!/system/bin/sh
SKIPUNZIP=1
PATH="/system/bin:$PATH"
trap 'sleep 0.618' EXIT
unzip -o "$ZIPFILE" "bin/ksu_susfs" -d "$MODPATH"
unzip -o "$ZIPFILE" "webroot/index.html" -d "$MODPATH"
unzip -o "$ZIPFILE" "boot-completed.sh" -d "$MODPATH"
unzip -o "$ZIPFILE" "module.prop" -d "$MODPATH"
unzip -o "$ZIPFILE" "post-mount.sh" -d "$MODPATH"
unzip -o "$ZIPFILE" "zygisk/arm64-v8a.so" -d "$MODPATH"
unzip -o "$ZIPFILE" "zygisk/armeabi-v7a.so" -d "$MODPATH"
set_perm_recursive "$MODPATH" 0 0 0755 0644
rm -rf "/data/system/$MODID"
mkdir "/data/system/$MODID"
set_perm "/data/system/$MODID" $(/system/bin/stat -c '%u %g %a %C' "/")
mkdir "/data/system/$MODID/apex"
set_perm "/data/system/$MODID/apex" $(/system/bin/stat -c '%u %g %a %C' "/apex")
mkdir "/data/system/$MODID/apex/com.android.media"
set_perm "/data/system/$MODID/apex/com.android.media" $(/system/bin/stat -c '%u %g %a %C' "/apex/com.android.media")
mkdir "/data/system/$MODID/apex/com.android.media/lib"
set_perm "/data/system/$MODID/apex/com.android.media/lib" $(/system/bin/stat -c '%u %g %a %C' "/apex/com.android.media/lib")
mkdir "/data/system/$MODID/apex/com.android.media/lib64"
set_perm "/data/system/$MODID/apex/com.android.media/lib64" $(/system/bin/stat -c '%u %g %a %C' "/apex/com.android.media/lib64")
mkdir "/data/system/$MODID/system"
set_perm "/data/system/$MODID/system" $(/system/bin/stat -c '%u %g %a %C' "/system")
mkdir "/data/system/$MODID/system/lib"
set_perm "/data/system/$MODID/system/lib" $(/system/bin/stat -c '%u %g %a %C' "/system/lib")
mkdir "/data/system/$MODID/system/lib64"
set_perm "/data/system/$MODID/system/lib64" $(/system/bin/stat -c '%u %g %a %C' "/system/lib64")
unzip -o "$ZIPFILE" "bin/jq" -d "$MODPATH"
set_perm "$MODPATH/bin/jq" 0 0 0755
if [ -f "/data/adb/modules/$MODID/config.json" ]; then
    cp "/data/adb/modules/$MODID/config.json" "$MODPATH"
else
    unzip -o "$ZIPFILE" "config.json" -d "$MODPATH"
fi
"$MODPATH/bin/jq" '.system_packages //= [] | .exclude_packages //= [] | .sync_props //= {} | .contains_props //= {} | .susfs_find_roots //= [] | .susfs_find_patterns //= [] | .susfs_hide_paths //= [] | .susfs_redir_paths //= [] | .prop_fix_switch //= false' "$MODPATH/config.json" > "$MODPATH/config.json.tmp"
mv "$MODPATH/config.json.tmp" "$MODPATH/config.json"
unzip -o "$ZIPFILE" "bin/rename_symbol" -d "$TMPDIR"
set_perm "$TMPDIR/bin/rename_symbol" 0 0 0755
for so in "/apex/com.android.media/lib"*"/libstagefright.so" "/system/lib"*"/libstagefright.so"; do
    [ -f "$so" ] || continue
    if "$TMPDIR/bin/rename_symbol" "$so" -o "/data/system/$MODID$so" --skip-unchanged && [ -f "/data/system/$MODID$so" ]; then
        "$MODPATH/bin/jq" --arg target "$so" --arg source "/data/system/$MODID$so" 'if (.susfs_redir_paths | index([$target, $source])) then . else .susfs_redir_paths += [[$target, $source]] end' "$MODPATH/config.json" > "$MODPATH/config.json.tmp"
        mv "$MODPATH/config.json.tmp" "$MODPATH/config.json"
    else
        "$MODPATH/bin/jq" --arg so "$so" 'if (.susfs_hide_paths | index($so)) then . else .susfs_hide_paths += [$so] end' "$MODPATH/config.json" > "$MODPATH/config.json.tmp"
        mv "$MODPATH/config.json.tmp" "$MODPATH/config.json"
    fi
done
for libdir in "/data/system/$MODID/apex/com.android.media/lib"* "/data/system/$MODID/system/lib"*; do
    [ -d "$libdir" ] && rmdir "$libdir" 2>/dev/null
done
rmdir "/data/system/$MODID/apex/com.android.media" "/data/system/$MODID/apex" 2>/dev/null
device=$(getprop ro.product.device)
device_list_file="/data/system/$MODID/system/bin/$device.list"
unzip -o "$ZIPFILE" "bin/cmd.hijack" -d "/data/system/$MODID/system"
unzip -o "$ZIPFILE" "bin/service.hijack" -d "/data/system/$MODID/system"
if [ -n "$device" ]; then
    unzip -o "$ZIPFILE" "bin/$device.list" -d "/data/system/$MODID/system" 2>/dev/null || true
fi
set_perm "/data/system/$MODID/system/bin/cmd.hijack" $(/system/bin/stat -c '%u %g %a %C' "/system/bin/cmd")
set_perm "/data/system/$MODID/system/bin/service.hijack" $(/system/bin/stat -c '%u %g %a %C' "/system/bin/service")
if [ -f "$device_list_file" ]; then
    set_perm "$device_list_file" $(/system/bin/stat -c '%u %g %a %C' "/system/bin/service")
fi
set_perm "/data/system/$MODID/system/bin" $(/system/bin/stat -c '%u %g %a %C' "/system/bin")
cp -a "/system/bin/cmd" "/data/system/$MODID/system/bin"
cp -a "/system/bin/service" "/data/system/$MODID/system/bin"
"$MODPATH/bin/jq" --arg target "/system/bin/cmd" --arg source "/data/system/$MODID/system/bin/cmd.hijack" 'if (.susfs_redir_paths | index([$target, $source])) then . else .susfs_redir_paths += [[$target, $source]] end' "$MODPATH/config.json" > "$MODPATH/config.json.tmp"
mv "$MODPATH/config.json.tmp" "$MODPATH/config.json"
"$MODPATH/bin/jq" --arg target "/system/bin/service" --arg source "/data/system/$MODID/system/bin/service.hijack" 'if (.susfs_redir_paths | index([$target, $source])) then . else .susfs_redir_paths += [[$target, $source]] end' "$MODPATH/config.json" > "$MODPATH/config.json.tmp"
mv "$MODPATH/config.json.tmp" "$MODPATH/config.json"
release=$(getprop ro.build.version.release)
# model=$(getprop ro.product.model)
# brand=$(getprop ro.product.brand)
# name=$(getprop ro.product.name)
# device=$(getprop ro.product.device)
# build_id=$(getprop ro.build.id)
# incremental=$(getprop ro.build.version.incremental)
# security_patch=$(getprop ro.build.version.security_patch)
# fingerprint="$brand/$name/$device:$release/$build_id/$incremental:user/release-keys"
# description="$(sed -n 's/^ro.lineage.device=//p' "/system/build.prop")-user $release $build_id $incremental release-keys"
# for prop in "/system/build.prop" "/system/system_dlkm/etc/build.prop" "/vendor/vendor_dlkm/etc/build.prop" "/vendor/build.prop" "/vendor/odm_dlkm/etc/build.prop" "/product/etc/build.prop" "/system_ext/etc/build.prop" "/odm/etc/build.prop"; do
    # /system/bin/mount -o remount,rw $(df "$prop" | awk 'NR == 2 {print $1}')
# done
# for prop in "/system/build.prop" "/system/system_dlkm/etc/build.prop" "/vendor/vendor_dlkm/etc/build.prop" "/vendor/build.prop" "/vendor/odm_dlkm/etc/build.prop" "/product/etc/build.prop" "/system_ext/etc/build.prop" "/odm/etc/build.prop"; do
    # sed -i 's/userdebug/user/g' "$prop"
    # sed -E -i "s/^(ro\.product\..*\.model=).*/\1$model/" "$prop"
    # sed -E -i "s#^([^=]*\.build\.fingerprint=).*#\1$fingerprint#" "$prop"
    # sed -i "s/^\(ro\.build\.description=\).*/\1$description/" "$prop"
    # restorecon "$prop"
    # TZ="UTC" touch -t "200901010000.00" "$prop"
# done
# prop="/vendor/build.prop"
# sed -i "s/^\(ro\.vendor\.build\.security_patch=\).*/\1$security_patch/" "$prop"
# restorecon "$prop"
# TZ="UTC" touch -t "200901010000.00" "$prop"
# sync
# for prop in "/system/build.prop" "/system/system_dlkm/etc/build.prop" "/vendor/vendor_dlkm/etc/build.prop" "/vendor/build.prop" "/vendor/odm_dlkm/etc/build.prop" "/product/etc/build.prop" "/system_ext/etc/build.prop" "/odm/etc/build.prop"; do
    # /system/bin/mount -o remount,ro $(df "$prop" | awk 'NR == 2 {print $1}')
# done
# sync
unzip -o "$ZIPFILE" "bin/patch_osversion" -d "$TMPDIR"
set_perm "$TMPDIR/bin/patch_osversion" 0 0 0755
[ -f "/data/adb/modules/tricky_store/classes.dex" ] && "$TMPDIR/bin/patch_osversion" "/data/adb/modules/tricky_store/classes.dex" --value "${release}0000" --in-place
pm disable "org.lineageos.jelly"
pm list packages -s | sed 's/^package://' | sort -u | "$MODPATH/bin/jq" -Rs --slurpfile cfg "$MODPATH/config.json" '. as $raw | $cfg[0] | .system_packages = ($raw | split("\n") | map(select(length > 0)))' > "$MODPATH/config.json.tmp"
mv "$MODPATH/config.json.tmp" "$MODPATH/config.json"
