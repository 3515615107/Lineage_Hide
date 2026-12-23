#!/system/bin/sh
SKIPUNZIP=1
PATH=/system/bin:$PATH
trap 'sleep 0.618' EXIT

# Volume Up confirms.  Volume Down, 30 seconds without an answer and a missing
# getevent all mean "skip", so an unattended installation never hangs.
confirm() {
    timeout 30 getevent -ql 2>/dev/null | {
        while IFS= read -r line; do
            case "$line" in
                *KEY_VOLUMEUP*DOWN*) exit 0 ;;
                *KEY_VOLUMEDOWN*DOWN*) exit 1 ;;
            esac
        done
        exit 1
    }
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
        DESCRIPTION="隐藏三方应用中的自定义 ROM 特征，需配合 SUSFS"
    else
        DESCRIPTION="Hide custom ROM signals in target apps; pairs with SUSFS"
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

extract_verified common.sh "$MODPATH"
. "$MODPATH/common.sh"

if [ "$KSU" != true ] && [ "$APATCH" != true ]; then
    abort_msg "! This module needs KernelSU or APatch, or one of their forks." "! 此模块需要 KernelSU、APatch 或其分支。"
fi
if ! susfs_is_available; then
    [ -x "$SUSFS_TOOL" ] || [ -e /sys/module/susfs_guard_lkm ] ||
        abort_msg "! SUSFS is not integrated." "! 未集成 SUSFS。"
    print_msg "W SUSFS does not answer, so the ROM's files stay visible. Does the kernel include it, and is it switched on in the root manager?" \
        "W SUSFS 无响应，ROM 文件将保持可见。请确认内核已集成 SUSFS，且已在 root 管理器中启用。"
fi

mkdir -p "$MODPATH/local/bin"
extract_verified "local/bin/jq_${ARCH_SUFFIX}" "$MODPATH"
mv "$MODPATH/local/bin/jq_${ARCH_SUFFIX}" "$MODPATH/local/bin/jq"
JQ=$MODPATH/local/bin/jq
set_perm "$JQ" 0 0 0700

VFS_BACKEND=$(vfs_backend)
if [ "$VFS_BACKEND" = nomount ]; then
    print_msg "* Using NoMount for path redirection." "* 使用 NoMount 进行路径重定向。"
elif [ -z "$VFS_BACKEND" ] || ! "$HYBRID_MOUNT" vfs-doctor 2>&1 | "$JQ" -e '
    .responds == true and
    .probe_error == null and
    .list_error == null
' >/dev/null; then
    VFS_BACKEND=
    print_msg "W Neither Hybrid Mount (6.2.1 or newer) nor NoMount works; libstagefright keeps a symbol of the ROM." \
        "W Hybrid Mount（6.2.1 或更新版本）与 NoMount 均不可用；libstagefright 将保留 ROM 符号。"
    print_msg "W If you have just installed one of them, reboot and install this module again." \
        "W 如刚刚安装其中之一，请先重启，再重新安装此模块。"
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

KERNEL_CONFIG=$(zcat /proc/config.gz 2>/dev/null)
has_kernel_option() {
    echo "$KERNEL_CONFIG" | grep -qx "$1=y"
}

if ! has_kernel_option CONFIG_KSU_SUSFS_LINEAGE_HIDE; then
    print_msg "* Kernel patch add_sus_lineage_hide.sh not detected; the module aliases inherited descriptors itself." "* 未检测到内核补丁 add_sus_lineage_hide.sh；继承的描述符由模块自行处理。"
fi

# Many builds strip KernelSU options from /proc/config.gz, so their absence
# only proves something when the file lists any of them.
if ! echo "$KERNEL_CONFIG" | grep -q '^CONFIG_KSU'; then
    print_msg "W Kernel options are not readable; cannot check for selinux_hide_expand.sh." "W 无法读取内核选项，不能确认 selinux_hide_expand.sh 是否已应用。"
elif ! has_kernel_option CONFIG_KSU_SELINUX_HIDE_EXPAND; then
    print_msg "? Kernel is unpatched; native aosp_selinux feature detection is unavailable." "? 未修补内核，无法通过原生 aosp_selinux 特征检测。"
    print_msg "? Press Volume Up to open the patch, Volume Down to skip." "? 按音量上前往补丁，音量下跳过。"
    if confirm; then
        open_url https://github.com/3515615107/Lineage_Hide/blob/main/scripts/kernel_patch/selinux_hide_expand.sh
        abort_msg "! Installation aborted." "! 安装终止。"
    fi
    print_msg "W Skipped." "W 跳过。"
fi

print_msg "* Unmounting old module mount points." "* 卸载旧模块挂载点。"
old_module=/data/adb/modules/$MODID
vfs_unload "$MODID"
# Not every version of the backends can do that, and none knows of the APEX.
find "$old_module/system" "$old_module/apex" -type f 2>/dev/null | while IFS= read -r path; do
    vfs_rule_del "${path#"$old_module"}" >/dev/null 2>&1
done

print_msg "* Extracting module files." "* 释放模块目录。"
old_config=$TMPDIR/old_config.json
rm -f "$old_config"
old_defaults=$TMPDIR/old_defaults.json
rm -f "$old_defaults"
if [ -f "$old_module/config.json" ]; then
    cp -a "$old_module/config.json" "$old_config" 2>/dev/null || rm -f "$old_config"
    # 4.0, the first version with a configuration, did not keep this file.
    cat "$old_module/config_defaults.json" > "$old_defaults" 2>/dev/null || {
        extract_verified defaults_4.0.json "$TMPDIR"
        mv "$TMPDIR/defaults_4.0.json" "$old_defaults"
    }
fi
for entry in \
    zygisk/arm64-v8a.so \
    zygisk/armeabi-v7a.so \
    boot-completed.sh \
    hide-files.sh \
    service.sh \
    sepolicy.rule \
    properties.sh \
    post-mount.sh \
    post-fs-data.sh \
    uninstall.sh \
    config.json \
    classes.dex \
    webroot/index.html
do
    extract_verified "$entry" "$MODPATH"
done
cp "$MODPATH/config.json" "$MODPATH/config_defaults.json"
if [ -f "$old_config" ]; then
    merge_config "$MODPATH" "$old_config" "$old_defaults" ||
        print_msg "W The configuration of the installed version is not valid; using the defaults." "W 已安装版本的配置无效，使用默认配置。"
fi
set_perm_recursive "$MODPATH" 0 0 0755 0644
set_perm "$JQ" 0 0 0755
set_perm "$MODPATH/hide-files.sh" 0 0 0755 # inotifyd runs it

print_msg "* Listing system packages and the ROM's own." "* 正在生成系统应用与 ROM 应用列表。"
write_rom_lists "$MODPATH" || abort_msg "! PackageManager does not answer." "! PackageManager 无响应。"
print_msg "* ROM packages hidden from apps: $(grep -c . "$MODPATH/hidden_packages.txt")" "* 对应用隐藏的 ROM 软件包：$(grep -c . "$MODPATH/hidden_packages.txt")"
print_msg "* To let an app see them, exclude it in the WebUI and reboot." "* 如需让某个应用可见，请在 WebUI 中将其排除并重启手机。"

print_msg "* Preparing copies of the resource files zygote keeps open." "* 为 zygote 持有的资源文件准备副本。"
zygote_held_files | rom_files "$MODPATH/hidden_paths.txt" | refresh_aliases "$MODPATH/fd_aliases"

[ -z "$VFS_BACKEND" ] || print_msg "* Patching libstagefright." "* stagefright 脱敏。"
# Stays in the module for boot-completed.sh, which patches the library of an OTA.
extract_verified "local/bin/rename_symbol_${ARCH_SUFFIX}" "$MODPATH"
rename_symbol=$MODPATH/local/bin/rename_symbol
mv "${rename_symbol}_${ARCH_SUFFIX}" "$rename_symbol"
set_perm "$rename_symbol" 0 0 0755
for so in "/apex/com.android.media/lib"*"/libstagefright.so" "/system/lib"*"/libstagefright.so"; do
    [ -f "$so" ] && [ -n "$VFS_BACKEND" ] || continue
    ! keep_library "$old_module" "$MODPATH" "$so" || continue
    if patch_library "$MODPATH" "$rename_symbol" "$so" 2>&1; then
        [ -f "$MODPATH$so" ] || print_msg "* Nothing to scrub: $so" "* 无需处理：$so"
        continue
    fi
    print_msg "! Failed to patch the target library." "! 定位 patch 失败。"
    print_msg "? Press Volume Up to view supported code, Volume Down to skip." "? 按音量上前往查看代码支持，音量下跳过。"
    if confirm; then
        open_url https://github.com/3515615107/Lineage_Hide/blob/main/modules/local/src/rename_symbol.cpp
        abort_msg "! Installation aborted." "! 安装终止。"
    fi
    print_msg "W Skipped; the library stays unmodified and visible." "W 跳过，该库保持原样且可见。"
done

if [ "$VFS_BACKEND" = hybrid ]; then
    print_msg "* Setting VFS mount mode." "* 设置 VFS 挂载方式。"
    extract_verified "local/bin/yq_${ARCH_SUFFIX}" "$TMPDIR"
    mv "$TMPDIR/local/bin/yq_${ARCH_SUFFIX}" "$TMPDIR/bin/yq"
    set_perm "$TMPDIR/bin/yq" 0 0 0700
    if ! "$TMPDIR/bin/yq" -p toml -o toml -i \
        ".rules[\"$MODID\"].default_mode = \"vfs\"" \
        /data/adb/hybrid-mount/config.toml 2>&1; then
        abort_msg "! Failed to update VFS configuration." "! VFS 配置修改失败。"
    fi
fi

# backup FILE NEW: keeps the original for uninstall.sh together with the
# checksum of the version that replaces it.  A file that already is our own
# version keeps its older backup.
backup() {
    local BACKUP="$STATE_DIR/backup$1"
    mkdir -p "${BACKUP%/*}"
    if [ ! -f "$BACKUP" ] || [ "$(sha256sum < "$1")" != "$(cat "$BACKUP.patched" 2>/dev/null)" ]; then
        cp "$1" "$BACKUP" || return 1
    fi
    sha256sum < "$2" > "$BACKUP.patched"
}

print_msg "* Fixing build.prop files." "* 修复 build.prop。"
model=$(getprop ro.product.model)
device=$(rom_device)
release=$(getprop ro.build.version.release)
security_patch=$(getprop ro.build.version.security_patch)
# Read the files rather than the properties, which an installed version of this
# module has already rewritten.
fingerprint=$(
    for file in "/system/build.prop" "/vendor/build.prop" "/odm/etc/build.prop"; do
        [ ! -f "$file" ] || sed -n 's/^ro\..*build\.fingerprint=//p' "$file"
    done | choose_fingerprint "$(generate_fingerprint "$(getprop ro.product.brand)" \
        "$(getprop ro.product.name)" "$device" "$release" "$(getprop ro.build.id)" \
        "$(getprop ro.build.version.incremental)")"
)
print_msg "* Fingerprint: $fingerprint" "* 指纹：$fingerprint"
build_props=$(find /product /system /system_ext /vendor /odm -type f -name build.prop 2>/dev/null)
read_only=
for prop in $build_props; do
    normalize_build_prop "$model" "$device" "$fingerprint" "$security_patch" < "$prop" > "$TMPDIR/build.prop"
    # Nothing to change, or the filter failed: leave the partition alone.
    if [ ! -s "$TMPDIR/build.prop" ] || cmp -s "$TMPDIR/build.prop" "$prop"; then
        continue
    fi
    mp=$(df "$prop" | awk 'NR==2 {print $6}')
    if ! /system/bin/mount -o remount,rw "$mp" 2>/dev/null; then
        read_only="$read_only $prop"
        continue
    fi
    if backup "$prop" "$TMPDIR/build.prop" && replace_file "$TMPDIR/build.prop" "$prop"; then
        restorecon "$prop" 2>/dev/null
        reset_time "$prop"
    else
        read_only="$read_only $prop"
    fi
    /system/bin/mount -o remount,ro "$mp"
done
if [ -n "$read_only" ]; then
    # Expected on images built with EROFS or deduplicated ext4.  The files are
    # readable by root only; what apps see is covered at boot and in process.
    print_msg "* Not writable, left unchanged:$read_only" "* 不可写，保持不变：$read_only"
    print_msg "* The properties are corrected at boot instead.  To make the images writable: https://github.com/3515615107/avb_erofs_to_ext4" "* 改为在开机时修正属性。如需使镜像可写，参见 https://github.com/3515615107/avb_erofs_to_ext4"
fi

TEE_DEX="/data/adb/modules/tricky_store/classes.dex"
if [ -f "$TEE_DEX" ]; then
    print_msg "* TEE OSVersion fix." "* TEE OSVersion 修复。"
    extract_verified "local/bin/patch_osversion_${ARCH_SUFFIX}" "$TMPDIR"
    mv "$TMPDIR/local/bin/patch_osversion_${ARCH_SUFFIX}" "$TMPDIR/bin/patch_osversion"
    set_perm "$TMPDIR/bin/patch_osversion" 0 0 0700
    rm -f "$TMPDIR/classes.dex"
    if ! "$TMPDIR/bin/patch_osversion" "$TEE_DEX" --value "${release}0000" --output "$TMPDIR/classes.dex" 2>&1; then
        print_msg "W Not a supported version; left unchanged." "W 不支持的版本，保持不变。"
    elif [ -f "$TMPDIR/classes.dex" ]; then
        backup "$TEE_DEX" "$TMPDIR/classes.dex" && replace_file "$TMPDIR/classes.dex" "$TEE_DEX" &&
            print_msg "* PASS." "* 通过。"
    fi
fi

# Versions up to 4.0 disabled the ROM's browser.  Apps cannot see it any more.
if [ -f "$old_module/module.prop" ] && [ ! -f "$old_module/hide-files.sh" ]; then
    pm enable org.lineageos.jelly >/dev/null 2>&1
fi

print_msg "* Searching for the ROM's files." "* 正在搜索 ROM 文件。"
sh "$MODPATH/hide-files.sh" --search

# What belongs to this build: the copies of libraries (see drop_stale_libraries) and
# what the framework needs.  This script may have changed the files with its name.
build_id > "$MODPATH/build_id"
sed -i "1s/.*/# $(cat "$MODPATH/build_id")/" "$MODPATH/framework_names"

# An update stays off if the old version was.  That is right if the user has done so,
# but not if the module has, in service.sh.
if grep -q '^description=\[Off: ' "$old_module/module.prop" 2>/dev/null; then
    rm -f "$old_module/disable"
fi
