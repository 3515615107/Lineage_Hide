#!/system/bin/sh
SKIPUNZIP=1
PATH=/system/bin:$PATH
trap 'sleep 0.618' EXIT

confirm() {
    getevent -ql | while IFS= read -r line; do
        case "$line" in
            *KEY_VOLUMEUP*DOWN*) return 0 ;;
            *KEY_VOLUMEDOWN*DOWN*) return 1 ;;
        esac
    done
}

reset_time() {
    TZ=UTC touch -t 200901010000.00 "$1"
}

detect_system_language() {
    LOCALE=$(getprop persist.sys.locale)
    if [ -z "$LOCALE" ]; then
        _lang=$(getprop persist.sys.language)
        _country=$(getprop persist.sys.country)
        if [ -n "$_lang" ]; then
            if [ -n "$_country" ]; then LOCALE="$_lang-$_country"; else LOCALE=$_lang; fi
        fi
    fi
    if [ -z "$LOCALE" ] && command -v settings >/dev/null 2>&1; then
        LOCALE=$(settings get system system_locales 2>/dev/null | tr -d '[:space:]')
        [ "$LOCALE" = null ] && LOCALE=
    fi
    [ -n "$LOCALE" ] || LOCALE=$(getprop ro.product.locale)
    [ -n "$LOCALE" ] || LOCALE=$(getprop ro.product.locale.language)
    case "$LOCALE" in
        zh*|ZH*|*[-_]zh*|*[-_]ZH*|*[-_]Zh*) SYSTEM_LANG=zh ;;
        *) SYSTEM_LANG=en ;;
    esac
}

print_msg() {
    if [ "$SYSTEM_LANG" = zh ]; then ui_print "$2"; else ui_print "$1"; fi
}

abort_msg() {
    if [ "$SYSTEM_LANG" = zh ]; then abort "$2"; else abort "$1"; fi
}

open_url() {
    am start -a android.intent.action.VIEW -d "$1" >/dev/null ||
        print_msg "! Failed to open link: $1" "! 跳转失败，链接地址：$1"
}

localize_module_prop() {
    if [ "$SYSTEM_LANG" = zh ]; then
        DESCRIPTION="隐藏三方应用中的自定义 ROM 特征，需配合 SUSFS；OTA 后需重新安装模块"
    else
        DESCRIPTION="Hide custom ROM signals in target apps; pairs with SUSFS; reinstall the module after OTA"
    fi
    if grep -q '^description=' "$MODPATH/module.prop"; then
        sed -i "s|^description=.*|description=$DESCRIPTION|" "$MODPATH/module.prop"
    else
        printf 'description=%s\n' "$DESCRIPTION" >> "$MODPATH/module.prop"
    fi
}

HASH_TMP=$TMPDIR/.sha256
mkdir -p "$TMPDIR/bin" "$HASH_TMP"

verify_entry() {
    _hash_file=$HASH_TMP/$1.sha256
    unzip -q -o "$ZIPFILE" "$1.sha256" -d "$HASH_TMP" >/dev/null 2>&1
    [ -f "$_hash_file" ] ||
        abort_msg "! Missing checksum file: $1.sha256" "! 缺少校验文件：$1.sha256"
    _expected=$(cat "$_hash_file" 2>/dev/null)
    _actual=$(sha256sum "$2" 2>/dev/null | awk '{print $1}')
    [ -n "$_expected" ] && [ "$_expected" = "$_actual" ] ||
        abort_msg "! Checksum mismatch: $1" "! 校验失败：$1"
}

extract_verified() {
    unzip -q -o "$ZIPFILE" "$1" -d "$2"
    [ -f "$2/$1" ] || abort_msg "! Missing file in ZIP: $1" "! ZIP 中缺少文件：$1"
    verify_entry "$1" "$2/$1"
}

detect_system_language

case "$ARCH" in
    arm|arm64) ARCH_SUFFIX=$ARCH ;;
    *) abort_msg "! Unsupported architecture." "! 不支持的架构类型。" ;;
esac

if [ ! -f /data/adb/ksu/bin/ksu_susfs ] && [ ! -e /sys/module/susfs_guard_lkm ]; then
    abort_msg "! SUSFS is not integrated." "! 未集成 SUSFS。"
fi

mkdir -p "$MODPATH/local/bin"
extract_verified "local/bin/jq_${ARCH_SUFFIX}" "$MODPATH"
mv "$MODPATH/local/bin/jq_${ARCH_SUFFIX}" "$MODPATH/local/bin/jq"
JQ=$MODPATH/local/bin/jq
set_perm "$JQ" 0 0 0700

update_config() {
    _config_tmp=$MODPATH/config.json.tmp
    "$JQ" "$@" "$MODPATH/config.json" > "$_config_tmp" || {
        rm -f "$_config_tmp"
        return 1
    }
    mv "$_config_tmp" "$MODPATH/config.json"
}

if ! /data/adb/metamodule/hybrid-mount vfs-doctor 2>&1 | "$JQ" -e '
    .responds == true and
    .probe_error == null and
    .list_error == null
' >/dev/null; then
    open_url https://github.com/Hybrid-Mount/meta-hybrid_mount
    abort_msg "! VFS is unavailable; installation aborted." "! VFS 不可用，安装终止。"
fi

extract_verified module.prop "$MODPATH"
localize_module_prop
author=$(sed -n 's/^author=//p' "$MODPATH/module.prop" | head -n 1)
versionCode=$(sed -n 's/^versionCode=//p' "$MODPATH/module.prop" | head -n 1)
extract_verified "local/bin/curl_${ARCH_SUFFIX}" "$TMPDIR"
mv "$TMPDIR/local/bin/curl_${ARCH_SUFFIX}" "$TMPDIR/bin/curl"
set_perm "$TMPDIR/bin/curl" 0 0 0700

if [ -z "$author" ] || [ -z "$versionCode" ]; then
    print_msg "! module.prop is missing author or versionCode." "! module.prop 缺少 author 或 versionCode。"
    abort_msg "! Invalid module metadata." "! 模块信息无效。"
fi
author=${author##*@}
case "$author" in
    ""|*[!a-zA-Z0-9-]*)
        print_msg "! Invalid GitHub username." "! GitHub 用户名无效。"
        abort_msg "! Invalid module metadata." "! 模块信息无效。"
        ;;
esac
case "$versionCode" in
    ""|*[!0-9]*)
        print_msg "! Invalid local versionCode." "! 本地 versionCode 无效。"
        abort_msg "! Invalid module metadata." "! 模块信息无效。"
        ;;
esac

print_msg "* Checking for module updates." "* 正在检查模块更新。"
response=$("$TMPDIR/bin/curl" -fsSL \
    --connect-timeout 5 --max-time 15 \
    "https://raw.githubusercontent.com/$author/Lineage_Hide/main/update.json" 2>/dev/null)
if [ -z "$response" ]; then
    print_msg "W Failed to fetch repository update info." "W 获取仓库版本更新失败。"
else
    remote_versionCode=$(printf '%s' "$response" | "$JQ" -er '
        if type == "object" and
           (.versionCode | type == "number") and
           (.versionCode >= 0) and
           (.versionCode == (.versionCode | floor))
        then .versionCode
        else error("Invalid versionCode")
        end
    ' 2>/dev/null)
    if [ -z "$remote_versionCode" ]; then
        print_msg "W Invalid remote update info; skipping version check." "W 远程更新信息无效，跳过版本检查。"
    elif [ "$remote_versionCode" -gt "$versionCode" ]; then
        print_msg "* New version found: $remote_versionCode" "* 发现新版本：$remote_versionCode"
        print_msg "* Current version: $versionCode" "* 当前版本：$versionCode"
        print_msg "* Press Volume Up to open the new release, Volume Down to skip." "* 按音量上前往下载新版，音量下跳过。"
        if confirm; then
            open_url "https://github.com/$author/Lineage_Hide/releases"
            abort_msg "* Please install the new module version." "* 请安装新版本模块。"
        fi
        print_msg "W Skipping update." "W 跳过更新。"
    elif [ "$remote_versionCode" -eq "$versionCode" ]; then
        print_msg "* Already on the latest version." "* 当前为最新版本。"
    else
        print_msg "W Remote version is older; skipping update." "W 远程版本低于当前版本，跳过更新。"
    fi
fi

if [ "$API" -lt 35 ]; then
    abort_msg "! This module does not support Android versions below 15 (API $API)." "! 此模块不支持 Android 15 (API $API) 以下系统版本。"
fi

check_kernel_config() {
    zcat /proc/config.gz 2>/dev/null | grep -qx "CONFIG_${1}=y" && return 0
    print_msg "? Kernel is unpatched; $2 is unavailable." "? 未修补内核，$3。"
    print_msg "? Press Volume Up to open the patch, Volume Down to skip." "? 按音量上前往补丁，音量下跳过。"
    if confirm; then
        open_url "https://github.com/3515615107/Lineage_Hide/blob/main/scripts/kernel_patch/$4"
        abort_msg "! Installation aborted." "! 安装终止。"
    fi
    print_msg "W Skipped." "W 跳过。"
}

check_kernel_config KSU_SUSFS_LINEAGE_HIDE \
    "readlink fd detection is unavailable" "无法通过 readlink fd 检测" add_sus_lineage_hide.sh
check_kernel_config KSU_SELINUX_HIDE_EXPAND \
    "native aosp_selinux feature detection is unavailable" "无法通过原生 aosp_selinux 特征检测" selinux_hide_expand.sh

print_msg "* Unmounting old module mount points." "* 卸载旧模块挂载点。"
/data/adb/metamodule/hybrid-mount runtime unload "$MODID"
old_apex="/data/adb/modules/$MODID/apex"
if [ -d "$old_apex" ]; then
    find "$old_apex" -type f | while IFS= read -r path; do
        /data/adb/metamodule/hybrid-mount vfs rule del "${path#"$old_apex"}"
    done
fi

print_msg "* Extracting module files." "* 释放模块目录。"
old_config=$TMPDIR/old_config.json
rm -f "$old_config"
if [ -f "/data/adb/modules/$MODID/config.json" ]; then
    cp -a "/data/adb/modules/$MODID/config.json" "$old_config" 2>/dev/null || rm -f "$old_config"
fi
for entry in \
    system/bin/pm \
    system/bin/service \
    zygisk/arm64-v8a.so \
    zygisk/armeabi-v7a.so \
    boot-completed.sh \
    post-mount.sh \
    config.json \
    webroot/index.html
do
    extract_verified "$entry" "$MODPATH"
done
if [ -f "$old_config" ]; then
    update_config --slurpfile old "$old_config" '
        . as $new | ($new + $old[0]) | .system_packages = $new.system_packages
    ' || true
fi
set_perm_recursive "$MODPATH" 0 0 0755 0644
set_perm "$JQ" 0 0 0755

print_msg "* Installing command wrappers." "* 命令劫持。"
set_perm "$MODPATH/system/bin/pm" 0 2000 0755
set_perm "$MODPATH/system/bin/service" 0 2000 0755
reset_time "$MODPATH/system/bin/pm"
reset_time "$MODPATH/system/bin/service"
cp -a /system/bin/service "$MODPATH/system/bin/service.orig"

print_msg "* Patching libstagefright." "* stagefright 脱敏。"
add_susfs_hide_path() {
    update_config --arg path "$1" '
        .susfs_hide_paths = ((.susfs_hide_paths // []) as $list |
            if ($list | index($path)) then $list else $list + [$path] end)
    '
}
remove_susfs_hide_path() {
    update_config --arg path "$1" '
        .susfs_hide_paths = ((.susfs_hide_paths // []) | map(select(. != $path)))
    '
}
extract_verified "local/bin/rename_symbol_${ARCH_SUFFIX}" "$TMPDIR"
mv "$TMPDIR/local/bin/rename_symbol_${ARCH_SUFFIX}" "$TMPDIR/bin/rename_symbol"
set_perm "$TMPDIR/bin/rename_symbol" 0 0 0700
stage_dir=$TMPDIR/stagefright
rm -rf "$stage_dir"
mkdir -p "$stage_dir"
stagefright_fallback() {
    rm -f "$staged" "$MODPATH$so"
    rmdir -p "$MODPATH${so%/*}" 2>/dev/null || true
    add_susfs_hide_path "$so"
}
for so in "/apex/com.android.media/lib"*"/libstagefright.so" "/system/lib"*"/libstagefright.so"; do
    [ -f "$so" ] || continue
    rm -f "$MODPATH$so"
    staged=$stage_dir$so
    if ! "$TMPDIR/bin/rename_symbol" "$so" -o "$staged" --skip-unchanged 2>&1; then
        stagefright_fallback
        print_msg "! Failed to patch the target library." "! 定位 patch 失败。"
        print_msg "? Press Volume Up to view supported code, Volume Down to skip." "? 按音量上前往查看代码支持，音量下跳过。"
        if confirm; then
            open_url https://github.com/3515615107/Lineage_Hide/blob/main/modules/local/src/rename_symbol.cpp
            abort_msg "! Installation aborted." "! 安装终止。"
        fi
        print_msg "W Skipped; using path_loop fallback." "W 跳过，已回退 path_loop 方案。"
        continue
    fi
    if [ ! -s "$staged" ]; then
        stagefright_fallback
        print_msg "W Target symbol not found; keeping path_loop fallback: $so" "W 未定位到目标符号，保留 path_loop 方案：$so"
        continue
    fi
    mkdir -p "$MODPATH${so%/*}"
    if ! mv -f "$staged" "$MODPATH$so" || [ ! -s "$MODPATH$so" ]; then
        stagefright_fallback
        print_msg "W Failed to deploy patched library; keeping path_loop fallback: $so" "W 部署改写库失败，保留 path_loop 方案：$so"
        continue
    fi
    set_perm "$MODPATH$so" 0 0 0644
    remove_susfs_hide_path "$so"
done
rm -rf "$stage_dir"

print_msg "* Setting VFS mount mode." "* 设置 VFS 挂载方式。"
extract_verified "local/bin/yq_${ARCH_SUFFIX}" "$TMPDIR"
mv "$TMPDIR/local/bin/yq_${ARCH_SUFFIX}" "$TMPDIR/bin/yq"
set_perm "$TMPDIR/bin/yq" 0 0 0700
if ! "$TMPDIR/bin/yq" -p toml -o toml -i \
    ".rules[\"$MODID\"].default_mode = \"vfs\"" \
    /data/adb/hybrid-mount/config.toml 2>&1; then
    abort_msg "! Failed to update VFS configuration." "! VFS 配置修改失败。"
fi

print_msg "* Fixing build.prop files." "* 修复 build.prop。"
release=$(getprop ro.build.version.release)
model=$(getprop ro.product.model)
brand=$(getprop ro.product.brand)
name=$(getprop ro.product.name)
device=$(sed -n 's/^ro.lineage.device=//p' /system/build.prop 2>/dev/null | head -n 1)
build_id=$(getprop ro.build.id)
incremental=$(getprop ro.build.version.incremental)
security_patch=$(getprop ro.build.version.security_patch)
fingerprint="$brand/$name/$device:$release/$build_id/$incremental:user/release-keys"
description="$device-user $release $build_id $incremental release-keys"
build_props=$(find /product /system /system_ext /vendor /odm -type f -name build.prop 2>/dev/null)

is_rw_mount() {
    awk -v mp="$1" '
        $1 == mp {
            found = 1
            n = split($4, flags, ",")
            for (i = 1; i <= n; i++) if (flags[i] == "ro") exit 1
            exit 0
        }
        END { if (!found) exit 2 }
    ' /proc/mounts
}

remount_props() {
    _mode=$1
    for prop in $build_props; do
        mp=$(df "$prop" 2>/dev/null | awk 'NR == 2 { print $1 }')
        if [ -z "$mp" ]; then
            [ "$_mode" = ro ] && continue
            return 1
        fi
        if [ "$_mode" = rw ]; then
            /system/bin/mount -o remount,rw "$mp" 2>&1 || return 1
            is_rw_mount "$mp" || return 1
        else
            /system/bin/mount -o remount,ro "$mp" 2>&1 || true
        fi
    done
}

if remount_props rw; then
    print_msg "* All partitions mounted successfully." "* 全部分区挂载成功。"
    for prop in $build_props; do
        sed -i 's/userdebug/user/g' "$prop"
        sed -E -i "s/^(ro\\.product\\..*\\.model=).*/\\1$model/" "$prop"
        sed -E -i "s#^([^=]*\\.build\\.fingerprint=).*#\\1$fingerprint#" "$prop"
        command -v restorecon >/dev/null 2>&1 && restorecon "$prop"
        reset_time "$prop"
    done
    if [ -f /product/etc/build.prop ]; then
        prop=/product/etc/build.prop
        sed -i "s/^\\(ro\\.product\\.product\\.device=\\).*/\\1$device/" "$prop"
        sed -i "s/^\\(ro\\.build\\.description=\\).*/\\1$description/" "$prop"
        command -v restorecon >/dev/null 2>&1 && restorecon "$prop"
        reset_time "$prop"
    fi
    if [ -f /vendor/build.prop ]; then
        prop=/vendor/build.prop
        sed -i "s/^\\(ro\\.vendor\\.build\\.security_patch=\\).*/\\1$security_patch/" "$prop"
        command -v restorecon >/dev/null 2>&1 && restorecon "$prop"
        reset_time "$prop"
    fi
    print_msg "* build.prop fields corrected." "* 已修正 build.prop 字段。"
    sync
    remount_props ro
    print_msg "* The partitions were remounted read-only." "* 分区已重新挂载为只读。"
    sync
else
    print_msg "W Partition mounting failed." "W 分区挂载失败。"
    print_msg "? Press Volume Up to view supported code, Volume Down to skip." "? 按音量上前往查看代码支持，音量下跳过。"
    if confirm; then
        open_url https://github.com/3515615107/avb_erofs_to_ext4
        abort_msg "! Installation aborted." "! 安装终止。"
    fi
    print_msg "W Skipped." "W 跳过。"
fi

if [ -f /data/adb/modules/tricky_store/classes.dex ]; then
    print_msg "* TEE OSVersion fix." "* TEE OSVersion 修复。"
    extract_verified "local/bin/patch_osversion_${ARCH_SUFFIX}" "$TMPDIR"
    mv "$TMPDIR/local/bin/patch_osversion_${ARCH_SUFFIX}" "$TMPDIR/bin/patch_osversion"
    set_perm "$TMPDIR/bin/patch_osversion" 0 0 0700
    if "$TMPDIR/bin/patch_osversion" /data/adb/modules/tricky_store/classes.dex --value "${release}0000" --in-place 2>&1; then
        print_msg "* PASS." "* 通过。"
    else
        print_msg "W Patch failed." "W patch 失败。"
    fi
fi

if pm disable org.lineageos.jelly >/dev/null; then
    print_msg "* Disabled the Lineage browser." "* 已禁用 Lineage 浏览器。"
fi

print_msg "* Updating config.json system package list." "* 更新 config.json 系统应用列表。"
pkgs_json=$TMPDIR/system_packages.json
if pm list packages -s | sed 's/^package://' | sort -u |
    "$JQ" -Rn '[inputs]' > "$pkgs_json" &&
    "$JQ" -e 'length > 0' "$pkgs_json" >/dev/null &&
    update_config --slurpfile sp "$pkgs_json" '.system_packages = $sp[0]'; then
    print_msg "* System package list saved." "* 系统应用列表已保存。"
else
    rm -f "$pkgs_json"
    print_msg "W Failed to update config.json system packages." "W 更新 config.json 系统应用列表失败。"
fi
