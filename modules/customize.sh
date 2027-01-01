#!/system/bin/sh

SKIPUNZIP=1
PATH="/system/bin:$PATH"
trap 'sleep 0.618' EXIT

unzip -o "$ZIPFILE" "bin/ksu_susfs" -d "$MODPATH"
unzip -o "$ZIPFILE" "boot-completed.sh" -d "$MODPATH"
unzip -o "$ZIPFILE" "action.sh" -d "$MODPATH"
unzip -o "$ZIPFILE" "uninstall.sh" -d "$MODPATH"
unzip -o "$ZIPFILE" "module.prop" -d "$MODPATH"
unzip -o "$ZIPFILE" "post-mount.sh" -d "$MODPATH"
unzip -o "$ZIPFILE" "post-fs-data.sh" -d "$MODPATH"
unzip -o "$ZIPFILE" "service.sh" -d "$MODPATH"
unzip -o "$ZIPFILE" "config.json" -d "$MODPATH"
unzip -o "$ZIPFILE" "sepolicy.rule" -d "$MODPATH"
unzip -o "$ZIPFILE" "zygisk/arm64-v8a.so" -d "$MODPATH"
unzip -o "$ZIPFILE" "zygisk/armeabi-v7a.so" -d "$MODPATH"
set_perm_recursive "$MODPATH" 0 0 0755 0644

unzip -o "$ZIPFILE" "bin/jq" -d "$MODPATH"
set_perm "$MODPATH/bin/jq" 0 0 0755
unzip -o "$ZIPFILE" "bin/AndKittyInjector" -d "$MODPATH"
set_perm "$MODPATH/bin/AndKittyInjector" 0 0 0755

if ! zcat /proc/config.gz | grep -q "CONFIG_KSU_SUSFS_LINEAGE_HIDE=y"; then
    "$MODPATH/bin/jq" '.susfs_find_roots = ((.susfs_find_roots // []) + ["/data/resource-cache","/system","/system_ext","/vendor","/product"] | unique) | .susfs_find_patterns = ((.susfs_find_patterns // []) + ["*lineage*","*gapps*"] | unique) | .susfs_hide_paths = ((.susfs_hide_paths // []) + ["/vendor/etc/selinux/vendor_file_contexts","/system_ext/etc/selinux/system_ext_sepolicy.cil","/vendor/etc/selinux/vendor_sepolicy.cil","/vendor/etc/selinux/vendor_hwservice_contexts","/system_ext/etc/init/init.lineage-system_ext.rc","/system_ext/etc/permissions/AudioFX.xml","/system_ext/etc/permissions/Updater.xml"] | unique)' "$MODPATH/config.json" > "$MODPATH/config.json.tmp"
    mv "$MODPATH/config.json.tmp" "$MODPATH/config.json"
fi

sh "$MODPATH/uninstall.sh"
mkdir "/data/$MODID"
set_perm "/data/$MODID" $(/system/bin/stat -c '%u %g %a %C' "/data/system")

mkdir "/data/$MODID/apex"
set_perm "/data/$MODID/apex" $(/system/bin/stat -c '%u %g %a %C' "/apex")
mkdir "/data/$MODID/apex/com.android.media"
set_perm "/data/$MODID/apex/com.android.media" $(/system/bin/stat -c '%u %g %a %C' "/apex/com.android.media")
mkdir "/data/$MODID/apex/com.android.media/lib"
set_perm "/data/$MODID/apex/com.android.media/lib" $(/system/bin/stat -c '%u %g %a %C' "/apex/com.android.media/lib")
mkdir "/data/$MODID/apex/com.android.media/lib64"
set_perm "/data/$MODID/apex/com.android.media/lib64" $(/system/bin/stat -c '%u %g %a %C' "/apex/com.android.media/lib64")

mkdir "/data/$MODID/system"
set_perm "/data/$MODID/system" $(/system/bin/stat -c '%u %g %a %C' "/data/system")

mkdir "/data/$MODID/system/lib"
set_perm "/data/$MODID/system/lib" $(/system/bin/stat -c '%u %g %a %C' "/system/lib")

unzip -o "$ZIPFILE" "lib64/libservicemanager.so" -d "/data/$MODID/system"
set_perm "/data/$MODID/system/lib64/libservicemanager.so" $(/system/bin/stat -c '%u %g %a %C' "/system/lib64/libc.so")
unzip -o "$ZIPFILE" "lib64/libsystem_server.so" -d "/data/$MODID/system"
set_perm "/data/$MODID/system/lib64/libsystem_server.so" $(/system/bin/stat -c '%u %g %a %C' "/system/lib64/libc.so")
set_perm "/data/$MODID/system/lib64" $(/system/bin/stat -c '%u %g %a %C' "/system/lib64")

unzip -o "$ZIPFILE" "bin/rename_symbol" -d "$TMPDIR"
set_perm "$TMPDIR/bin/rename_symbol" 0 0 0755
for so in "/apex/com.android.media/lib"*"/libstagefright.so" "/system/lib"*"/libstagefright.so"; do
    [ -f "$so" ] || continue
    if "$TMPDIR/bin/rename_symbol" "$so" -o "/data/$MODID$so" && [ -f "/data/$MODID$so" ]; then
        "$MODPATH/bin/jq" --arg target "$so" --arg source "/data/$MODID$so" '.susfs_redir_paths += [[$target, $source, 3]]' "$MODPATH/config.json" > "$MODPATH/config.json.tmp"
        mv "$MODPATH/config.json.tmp" "$MODPATH/config.json"
    else
        "$MODPATH/bin/jq" --arg so "$so" 'if (.susfs_hide_paths | index($so)) then . else .susfs_hide_paths += [$so] end' "$MODPATH/config.json" > "$MODPATH/config.json.tmp"
        mv "$MODPATH/config.json.tmp" "$MODPATH/config.json"
    fi
done
for libdir in "/data/$MODID/apex/com.android.media/lib"* "/data/$MODID/system/lib"*; do
    rmdir "$libdir"
done
rmdir "/data/$MODID/apex/com.android.media" "/data/$MODID/apex"

add_redirect_scheme() {
    target=$1
    source=$2
    scheme=$3
    "$MODPATH/bin/jq" --arg target "$target" --arg source "$source" --argjson scheme "$scheme" \
        '.susfs_redir_paths += [[$target, $source, $scheme]]' \
        "$MODPATH/config.json" > "$MODPATH/config.json.tmp"
    mv "$MODPATH/config.json.tmp" "$MODPATH/config.json"
}

unzip -o "$ZIPFILE" "bin/patch_system_files" -d "$TMPDIR"
set_perm "$TMPDIR/bin/patch_system_files" 0 0 0755
patch_file() {
    mode=$1
    src=$2
    dst=$3
    scheme=$4
    "$TMPDIR/bin/patch_system_files" "$mode" "$src" "$dst" || return 1
    set_perm "$dst" $(/system/bin/stat -c '%u %g %a %C' "$src")
    add_redirect_scheme "$src" "$dst" "$scheme"
}
platform_src="/system/framework/org.lineageos.platform-res.apk"
platform_dst="/data/resource-cache/system@framework@org.lineageos.platform-res.apk@idmap"
if patch_file platform-res "$platform_src" "$platform_dst" 1; then
    for overlay_dir in /system/overlay /system_ext/overlay /vendor/overlay /product/overlay /odm/overlay; do
        [ -d "$overlay_dir" ] || continue
        find "$overlay_dir" -type f -name '*.apk' | while IFS= read -r overlay_src; do
            safe_name=${overlay_src#/}
            overlay_dst="/data/resource-cache/overlay@${safe_name//\//@}@idmap"
            if "$TMPDIR/bin/patch_system_files" platform-overlay "$overlay_src" "$overlay_dst" && [ -f "$overlay_dst" ]; then
                set_perm "$overlay_dst" $(/system/bin/stat -c '%u %g %a %C' "$overlay_src")
                add_redirect_scheme "$overlay_src" "$overlay_dst" 1
            fi
        done
    done
    framework_src="/system/framework/framework.jar"
    framework_dst="/data/resource-cache/system@framework@framework.jar.apk@idmap"
    if patch_file framework "$framework_src" "$framework_dst" 1; then
        vdex_src="/system/framework/boot-framework.vdex"
        vdex_dst="/data/resource-cache/system@framework@boot-framework.vdex.apk@idmap"
        if "$TMPDIR/bin/patch_system_files" vdex "$framework_dst" "$vdex_src" "$vdex_dst"; then
            set_perm "$vdex_dst" $(/system/bin/stat -c '%u %g %a %C' "$vdex_src")
            add_redirect_scheme "$vdex_src" "$vdex_dst" 1
        fi
        for spec in "/system/framework/services.jar|/data/resource-cache/system@framework@services.jar.apk@idmap" \
            "/system_ext/app/KeyHandler/KeyHandler.apk|/data/resource-cache/system_ext@app@KeyHandler@KeyHandler.apk@idmap" \
            "/system_ext/priv-app/LineageParts/LineageParts.apk|/data/resource-cache/system_ext@priv-app@LineageParts@LineageParts.apk@idmap"
        do
            src=${spec%%|*}
            dst=${spec##*|}
            if "$TMPDIR/bin/patch_system_files" device-key "$src" "$dst"; then
                set_perm "$dst" $(/system/bin/stat -c '%u %g %a %C' "$src")
                add_redirect_scheme "$src" "$dst" 2
            fi
        done
    fi
fi

unzip -o "$ZIPFILE" "bin/patch_osversion" -d "$TMPDIR"
set_perm "$TMPDIR/bin/patch_osversion" 0 0 0755
"$TMPDIR/bin/patch_osversion" "/data/adb/modules/tricky_store/classes.dex" --value "$(getprop ro.build.version.release)0000" --in-place
