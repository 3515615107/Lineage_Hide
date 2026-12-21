SKIPUNZIP=1
PATH="/system/bin:$PATH"

trap "sleep 0.618" EXIT

confirm() {
    getevent -ql | while IFS= read -r line; do
        case $line in
            *"KEY_VOLUMEUP"*"DOWN"*)
                return 0
            ;;
            *"KEY_VOLUMEDOWN"*"DOWN"*)
                return 1
            ;;
        esac
    done
}

reset_time() {
    TZ=UTC touch -t "200901010000.00" "$1"
}

detect_system_language() {
    local LOCALE
    LOCALE=$(getprop persist.sys.locale)
    if [ -z "$LOCALE" ]; then
        local LANGUAGE COUNTRY
        LANGUAGE=$(getprop persist.sys.language)
        COUNTRY=$(getprop persist.sys.country)
        if [ -n "$LANGUAGE" ]; then
            LOCALE="$LANGUAGE${COUNTRY:+[-_]$COUNTRY}"
        fi
    fi
    if [ -z "$LOCALE" ] && command -v settings >/dev/null 2>&1; then
        LOCALE=$(settings get system system_locales 2>/dev/null | tr -d '[:space:]')
        [ "$LOCALE" = "null" ] && LOCALE=
    fi
    [ -n "$LOCALE" ] || LOCALE=$(getprop ro.product.locale)
    [ -n "$LOCALE" ] || LOCALE=$(getprop ro.product.locale.language)
    case "$LOCALE" in
        zh*|ZH*|*[-_]zh*|*[-_]ZH*|*[-_]Zh*)
            SYSTEM_LANG=zh
        ;;
        *)
            SYSTEM_LANG=en
        ;;
    esac
}

print_msg() {
    if [ "$SYSTEM_LANG" = "zh" ]; then
        ui_print "$2"
    else
        ui_print "$1"
    fi
}

abort_msg() {
    if [ "$SYSTEM_LANG" = "zh" ]; then
        abort "$2"
    else
        abort "$1"
    fi
}

detect_system_language

localize_module_prop() {
    local DESCRIPTION
    if [ "$SYSTEM_LANG" = "zh" ]; then
        DESCRIPTION="隐藏三方应用中的自定义 ROM 特征，需配合 SUSFS；OTA后需重新安装模块"
    else
        DESCRIPTION="Hide custom ROM signals in target apps; pairs with SUSFS; reinstall the module after OTA"
    fi
    if grep -q '^description=' "$MODPATH/module.prop"; then
        sed -i "s|^description=.*|description=$DESCRIPTION|" "$MODPATH/module.prop"
    else
        printf 'description=%s\n' "$DESCRIPTION" >> "$MODPATH/module.prop"
    fi
}

HASH_TMP="$TMPDIR/.sha256"
mkdir -p "$TMPDIR/bin" "$HASH_TMP"

verify_entry() {
    local ENTRY="$1"
    local FILE="$2"
    local HASH_FILE="$HASH_TMP/${ENTRY}.sha256"
    unzip -q -o "$ZIPFILE" "${ENTRY}.sha256" -d "$HASH_TMP" >/dev/null 2>&1
    if [ ! -f "$HASH_FILE" ]; then
        abort_msg "! Missing checksum file: ${ENTRY}.sha256" "! 缺少校验文件：${ENTRY}.sha256"
    fi
    local EXPECTED
    local ACTUAL
    EXPECTED=$(cat "$HASH_FILE" 2>/dev/null)
    ACTUAL=$(sha256sum "$FILE" 2>/dev/null | awk '{print $1}')
    if [ -z "$EXPECTED" ] || [ "$EXPECTED" != "$ACTUAL" ]; then
        abort_msg "! Checksum mismatch: $ENTRY" "! 校验失败：$ENTRY"
    fi
}

extract_verified() {
    local ENTRY="$1"
    local DEST="$2"
    unzip -q -o "$ZIPFILE" "$ENTRY" -d "$DEST"
    if [ ! -f "$DEST/$ENTRY" ]; then
        abort_msg "! Missing file in ZIP: $ENTRY" "! ZIP 中缺少文件：$ENTRY"
    fi
    verify_entry "$ENTRY" "$DEST/$ENTRY"
}

case $ARCH in
    arm|arm64)
        ARCH_SUFFIX=$ARCH
    ;;
    *)
        abort_msg "! Unsupported architecture." "! 不支持的架构类型。"
    ;;
esac

if [ ! -f "/data/adb/ksu/bin/ksu_susfs" ] && [ ! -e "/sys/module/susfs_guard_lkm" ]; then
    abort_msg "! SUSFS is not integrated." "! 未集成SUSFS。"
fi

mkdir -p "$MODPATH/local/bin"
extract_verified "local/bin/jq_${ARCH_SUFFIX}" "$MODPATH"
mv "$MODPATH/local/bin/jq_${ARCH_SUFFIX}" "$MODPATH/local/bin/jq"
JQ="$MODPATH/local/bin/jq"
set_perm "$JQ" 0 0 0700
update_config() {
    local tmp="$MODPATH/config.json.tmp"
    "$JQ" "$@" "$MODPATH/config.json" > "$tmp" || {
        rm -f "$tmp"
        return 1
    }
    mv "$tmp" "$MODPATH/config.json"
}

if ! /data/adb/metamodule/hybrid-mount vfs-doctor 2>&1 | "$JQ" -e '
    .responds == true and
    .probe_error == null and
    .list_error == null
' >/dev/null; then
    link="https://github.com/Hybrid-Mount/meta-hybrid_mount"
    am start -a android.intent.action.VIEW -d "$link" >/dev/null || print_msg "! Failed to open link: $link" "! 跳转失败，链接地址：$link"
    abort_msg "! VFS is unavailable; installation aborted." "! VFS 不可用，安装终止。"
fi

extract_verified 'module.prop' "$MODPATH"
localize_module_prop
eval "$(sed -n "s/'//g; s/^\([a-zA-Z_][0-9a-zA-Z_]*\)=\(.*\)$/\1='\2'/p" "$MODPATH/module.prop")"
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
    --connect-timeout 5 \
    --max-time 15 \
    "https://raw.githubusercontent.com/$author/Lineage_Hide/main/update.json" \
    2>/dev/null)
if [ -z "$response" ]; then
    print_msg "W Failed to fetch repository update info." "W 获取仓库版本更新失败。"
else
    remote_versionCode=$(printf '%s' "$response" |
        "$JQ" -er '
            if type == "object" and
               (.versionCode | type == "number") and
               (.versionCode >= 0) and
               (.versionCode == (.versionCode | floor))
            then
                .versionCode
            else
                error("Invalid versionCode")
            end
        ' 2>/dev/null)
    if [ -z "$remote_versionCode" ]; then
        print_msg "W Invalid remote update info; skipping version check." "W 远程更新信息无效，跳过版本检查。"
    else
        if [ "$remote_versionCode" -gt "$versionCode" ]; then
            print_msg "* New version found: $remote_versionCode" "* 发现新版本：$remote_versionCode"
            print_msg "* Current version: $versionCode" "* 当前版本：$versionCode"
            print_msg "* Press Volume Up to open the new release, Volume Down to skip." "* 按音量上下载新版，音量下跳过。"
            if confirm; then
                link="https://github.com/$author/Lineage_Hide/releases"
                am start -a android.intent.action.VIEW -d "$link" >/dev/null ||
                    print_msg "! Failed to open link: $link" "! 跳转失败，链接地址：$link"
                abort_msg "* Please install the new module version." "* 请安装新版本模块。"
            else
                print_msg "W Skipping update." "W 跳过更新。"
            fi
        elif [ "$remote_versionCode" -eq "$versionCode" ]; then
            print_msg "* Already on the latest version." "* 当前为最新版本。"

        else
            print_msg "W Remote version is older; skipping update." "W 远程版本低于当前版本，跳过更新。"
        fi
    fi
fi

if [ "$API" -lt 35 ]; then
    abort_msg "! This module does not support Android versions below 15 (API $API)." "! 此模块不支持 Android 15 (API $API) 以下系统版本。"
fi

if ! zcat "/proc/config.gz" | grep -qx "CONFIG_KSU_SUSFS_LINEAGE_HIDE=y"; then
    print_msg "? Kernel is unpatched; readlink fd detection is unavailable." "? 未修补内核，无法通过readlink fd检测。"
    print_msg "? Press Volume Up to open the patch, Volume Down to skip." "? 按音量上前往补丁，音量下跳过。"
    if confirm; then
        link="https://github.com/3515615107/Lineage_Hide/blob/main/scripts/kernel_patch/add_sus_lineage_hide.sh"
        am start -a android.intent.action.VIEW -d "$link" >/dev/null || print_msg "! Failed to open link: $link" "! 跳转失败，链接地址：$link"
        abort_msg "! Installation aborted." "! 安装终止"
    fi
    print_msg "W Skipped." "W 跳过。"
fi

if ! zcat "/proc/config.gz" | grep -qx "CONFIG_KSU_SELINUX_HIDE_EXPAND=y"; then
    print_msg "? Kernel is unpatched; native aosp_selinux feature detection is unavailable." "? 未修补内核，无法通过原生aosp_selinux特征检测。"
    print_msg "? Press Volume Up to open the patch, Volume Down to skip." "? 按音量上前往补丁，音量下跳过。"
    if confirm; then
        link="https://github.com/3515615107/Lineage_Hide/blob/main/scripts/kernel_patch/selinux_hide_expand.sh"
        am start -a android.intent.action.VIEW -d "$link" >/dev/null || print_msg "! Failed to open link: $link" "! 跳转失败，链接地址：$link"
        abort_msg "! Installation aborted." "! 安装终止"
    fi
    print_msg "W Skipped." "W 跳过。"
fi

print_msg "* Unmounting old module mount points." "* 卸载旧模块挂载点。"
/data/adb/metamodule/hybrid-mount runtime unload "$MODID"
(cd "/data/adb/modules/$MODID"
find apex -type f -exec echo /{} \; | while IFS= read -r line; do
    /data/adb/metamodule/hybrid-mount vfs rule del "$line"
done)

print_msg "* Extracting module files." "* 释放模块目录。"
old_config="$TMPDIR/old_config.json"
rm -f "$old_config"
if [ -f "/data/adb/modules/$MODID/config.json" ]; then
    cp -a "/data/adb/modules/$MODID/config.json" "$old_config" 2>/dev/null || rm -f "$old_config"
fi
extract_verified 'system/bin/pm' "$MODPATH"
extract_verified 'system/bin/service' "$MODPATH"
extract_verified 'zygisk/arm64-v8a.so' "$MODPATH"
extract_verified 'zygisk/armeabi-v7a.so' "$MODPATH"
extract_verified 'boot-completed.sh' "$MODPATH"
extract_verified 'post-mount.sh' "$MODPATH"
extract_verified 'config.json' "$MODPATH"
extract_verified 'webroot/index.html' "$MODPATH"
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
cp -a "/system/bin/service" "$MODPATH/system/bin/service.orig"

print_msg "* Patching libstagefright." "* stagefright 脱敏。"
add_susfs_hide_path() {
    update_config --arg path "$1" '
        .susfs_hide_paths = ((.susfs_hide_paths // []) as $list |
            if ($list | index($path)) then $list else $list + [$path] end)
    '
}
extract_verified "local/bin/rename_symbol_${ARCH_SUFFIX}" "$TMPDIR"
mv "$TMPDIR/local/bin/rename_symbol_${ARCH_SUFFIX}" "$TMPDIR/bin/rename_symbol"
set_perm "$TMPDIR/bin/rename_symbol" 0 0 0700
stage_dir="$TMPDIR/stagefright"
rm -rf "$stage_dir"
mkdir -p "$stage_dir"
for so in "/apex/com.android.media/lib"*"/libstagefright.so" "/system/lib"*"/libstagefright.so"
do
    [ -f "$so" ] || continue
    rm -f "$MODPATH$so"
    staged="$stage_dir$so"
    rm -f "$staged"
    if ! "$TMPDIR/bin/rename_symbol" "$so" -o "$staged" --skip-unchanged 2>&1; then
        rm -f "$staged"
        rmdir -p "$MODPATH${so%/*}" 2>/dev/null || true
        print_msg "! Failed to patch the target library." "! 定位patch失败。"
        print_msg "? Press Volume Up to view supported code, Volume Down to skip." "? 按音量上前往查看代码支持，音量下跳过。"
        if confirm; then
            link="https://github.com/3515615107/Lineage_Hide/blob/main/modules/local/src/rename_symbol.cpp"
            am start -a android.intent.action.VIEW -d "$link" >/dev/null || print_msg "! Failed to open link: $link" "! 跳转失败，链接地址：$link"
            abort_msg "! Installation aborted." "! 安装终止。"
        fi
        add_susfs_hide_path "$so"
        print_msg "W Skipped." "W 跳过。"
        print_msg "W Fell back to the path_loop approach." "W 已回退path_loop方案。"
        continue
    fi
    if [ ! -s "$staged" ]; then
        rm -f "$staged"
        rmdir -p "$MODPATH${so%/*}" 2>/dev/null || true
        add_susfs_hide_path "$so"
        print_msg "W Target symbol not found; keeping path_loop fallback: $so" "W 未定位到目标符号，保留path_loop方案：$so"
        continue
    fi
    mkdir -p "$MODPATH${so%/*}"
    if ! mv -f "$staged" "$MODPATH$so" || [ ! -s "$MODPATH$so" ]; then
        rm -f "$staged" "$MODPATH$so"
        rmdir -p "$MODPATH${so%/*}" 2>/dev/null || true
        add_susfs_hide_path "$so"
        print_msg "W Failed to deploy patched library; keeping path_loop fallback: $so" "W 部署改写库失败，保留path_loop方案：$so"
        continue
    fi
    set_perm "$MODPATH$so" 0 0 0644
done
rm -rf "$stage_dir"

print_msg "* Setting VFS mount mode." "* 设置 VFS 挂载方式。"
extract_verified "local/bin/yq_${ARCH_SUFFIX}" "$TMPDIR"
mv "$TMPDIR/local/bin/yq_${ARCH_SUFFIX}" "$TMPDIR/bin/yq"
set_perm "$TMPDIR/bin/yq" 0 0 0700
if ! "$TMPDIR/bin/yq" -p toml -o toml -i \
    ".rules[\"$MODID\"].default_mode = \"vfs\"" \
    "/data/adb/hybrid-mount/config.toml" 2>&1; then
    abort_msg "! Failed to update VFS configuration." "! VFS 配置修改失败。"
fi

print_msg "* Fixing build.prop files." "* 修复 build.prop。"
release=$(getprop ro.build.version.release)
build_list=$(find "/product" "/system" "/system_ext" "/vendor" "/odm" -type f -name "build.prop")
for_fun() {
    for prop in $build_list; do
        eval "$*"
    done
}
if for_fun $'mp=$(df "$prop" | awk \'NR==2 {print $1}\')
[ -n "$mp" ] && /system/bin/mount -o remount,rw "$mp" 2>&1 && awk \'$1 =="\'$mp\'" { n = split($4, a, ","); rc = 0; for (i = 1; i <= n; i++) if (a[i] == "ro") rc = 1; found = 1; exit } END { if (!found) exit 2; exit rc }\' "/proc/mounts" || return 1'; then
    print_msg "* All partitions mounted successfully." "* 全部分区挂载成功。"
    model=$(getprop ro.product.model)
    brand=$(getprop ro.product.brand)
    name=$(getprop ro.product.name)
    device=$(sed -n 's/^ro.lineage.device=//p' "/system/build.prop")
    id=$(getprop ro.build.id)
    incr=$(getprop ro.build.version.incremental)
    fingerprint="${brand}/${name}/${device}:${release}/${id}/${incr}:user/release-keys"
    security_patch="$(getprop ro.build.version.security_patch)"
    for_fun $'sed -i \'s/userdebug/user/g\' "$prop"
print_msg "* Userdebug string removed successfully." "* 去除userdebug字符串成功。"
sed -E -i "s/^(ro\\.product\\..*\\.model=).*/\\1${model}/" "$prop"
print_msg "* The product model has been corrected." "* 机型已修正。"
sed -E -i "s#^([^=]*\\.build\\.fingerprint=).*#\\1${fingerprint}#" "$prop"
print_msg "* The fingerprint has been corrected." "* 指纹已修正。"
restorecon "$prop"
reset_time "$prop"'
    eval $'prop="/product/etc/build.prop"
sed -i "s/^\\(ro\\.product\\.product\\.device=\\).*/\\1${device}/" "$prop"
print_msg "* The device model has been corrected." "* 设备型号已修正。"
sed -i "s/^\\(ro\\.build\\.description=\\).*/\\1${device}-user ${release} ${id} ${incr} release-keys/" "$prop"
print_msg "* Description has been corrected." "* 描述已修正。"
restorecon "$prop"
reset_time "$prop"
prop="/vendor/build.prop"
sed -i "s/^\\(ro\\.vendor.build\\.security_patch=\\).*/\\1${security_patch}/" "$prop"
print_msg "* The vendor patch date has been corrected." "* vendor补丁日期已修正。"
restorecon "$prop"
reset_time "$prop"'
    sync
    for_fun $'mp=$(df "$prop" | awk \'NR==2 {print $1}\')
    [ -n "$mp" ] && /system/bin/mount -o remount,ro "$mp"'
    print_msg "* The partition was mounted read-only successfully." "* 分区挂载只读成功。"
    sync
else
    print_msg "W Partition mounting failed." "W 分区挂载失败。"
    print_msg "? Press Volume Up to view supported code, Volume Down to skip." "? 按音量上前往查看代码支持，音量下跳过。"
    if confirm; then
        link="https://github.com/3515615107/avb_erofs_to_ext4"
        am start -a android.intent.action.VIEW -d "$link" >/dev/null || print_msg "! Failed to open link: $link" "! 跳转失败，链接地址：$link"
        abort_msg "! Installation aborted." "! 安装终止。"
    fi
    print_msg "W Skipped." "W 跳过。"
fi

if [ -f "/data/adb/modules/tricky_store/classes.dex" ]; then
    print_msg "* TEE OSVersion fix." "* TEE OSVersion 修复。"
    extract_verified "local/bin/patch_osversion_${ARCH_SUFFIX}" "$TMPDIR"
    mv "$TMPDIR/local/bin/patch_osversion_${ARCH_SUFFIX}" "$TMPDIR/bin/patch_osversion"
    set_perm "$TMPDIR/bin/patch_osversion" 0 0 0700
    if ! "$TMPDIR/bin/patch_osversion" "/data/adb/modules/tricky_store/classes.dex" "--value" "$release"0000 "--in-place" 2>&1; then
        print_msg "W Patch failed." "W patch失败。"
    else
        print_msg "* PASS." "* 通过。"
    fi
fi

if pm disable "org.lineageos.jelly" >/dev/null; then
    print_msg "* Disabled the Lineage browser." "* 已禁用lineage浏览器。"
fi

print_msg "* Updating config.json system package list." "* 更新 config.json 系统应用列表。"
pkgs_json="$TMPDIR/system_packages.json"
if pm list packages -s | sed 's/^package://' | sort -u |
    "$JQ" -Rn '[inputs]' > "$pkgs_json" &&
    "$JQ" -e 'length > 0' "$pkgs_json" >/dev/null &&
    update_config --slurpfile sp "$pkgs_json" '.system_packages = $sp[0]'; then
    print_msg "* System package list saved." "* 系统应用列表已保存。"
else
    rm -f "$pkgs_json"
    print_msg "W Failed to update config.json system packages." "W 更新 config.json 系统应用列表失败。"
fi
