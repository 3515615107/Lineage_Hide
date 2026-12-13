#!/system/bin/sh
# Lineage Hide - installation script

ui_print "==============================="
ui_print " Lineage Hide Installer / 安装程序"
ui_print "==============================="

# Fix permissions for the boot integration and the bundled SUSFS helper.
set_perm_recursive "$MODPATH" 0 0 0755 0644
set_perm "$MODPATH/customize.sh" 0 0 0755
set_perm "$MODPATH/service.sh" 0 0 0755

# Extract the wrappers, then inherit the metadata of the system originals.
unzip -o "$ZIPFILE" 'system/*' -d "$MODPATH"
for i in "/system/bin/pm" "/system/bin/service"
do
    chmod "$(stat -c "%a" "$i")" "$MODPATH$i"
    chown "$(stat -c "%u:%g" "$i")" "$MODPATH$i"
    chcon "$(stat -c "%C" "$i")" "$MODPATH$i" 2>/dev/null || true
done

SERVICE=/system/bin/service
ORIG="$MODPATH/system/bin/service.orig"
MODDIR="${MODPATH##*/}"

is_elf() {
    [ -f "$1" ] || return 1
    [ "$(dd if="$1" bs=4 count=1 2>/dev/null | od -An -tx1 | tr -d ' \n')" = "7f454c46" ]
}

# Prefer the real Hybrid Mount binary, but never require it: Magisk,
# meta-overlayfs and older Hybrid Mount installations use the umount path.
HM=
for candidate in \
    /data/adb/modules/hybrid_mount/hybrid-mount \
    /data/adb/modules/meta-hybrid_mount/hybrid-mount \
    /data/adb/metamodule/hybrid-mount
do
    if [ -x "$candidate" ]; then
        HM=$candidate
        break
    fi
done

HM_READY=0
if [ -n "$HM" ]; then
    if "$HM" runtime unload "$MODDIR" >/dev/null 2>&1; then
        HM_READY=1
    fi
fi

# Remove the old wrapper from this installer's mount namespace.  The plain
# umount covers Magisk/meta-overlayfs; nsenter covers init's namespace when a
# VFS/metamodule did not expose the original file to the installer.
umount "$SERVICE" 2>/dev/null || true
if command -v nsenter >/dev/null 2>&1; then
    nsenter -t 1 -m umount "$SERVICE" 2>/dev/null || true
fi

# Take the first real ELF: live binary first, then backups left by older versions.
for src in "$SERVICE" /data/system/service_ /data/adb/modules/lineage_hide/system/bin/service_ /data/adb/modules/lineage_hide/system/bin/service.orig
do
    if head -c 4 "$src" 2>/dev/null | grep -q ELF; then
        ui_print "- Original service: $src"
        cp -f "$src" "$ORIG" || abort "! Failed to copy $src"
        break
    fi
done

if ! head -c 4 "$ORIG" 2>/dev/null | grep -q ELF; then
    ls -lZ "$SERVICE" /data/system/service_ 2>&1
    abort "! Cannot obtain the original /system/bin/service"
fi

chmod 0755 "$ORIG"
chown 0:2000 "$ORIG"
chcon u:object_r:system_file:s0 "$ORIG" 2>/dev/null || true

# Remove stale pm backups from older layouts.
rm -f "$MODPATH/system/bin/pm_" "$MODPATH/system/bin/pm.orig"

if [ "$HM_READY" = 1 ]; then
    "$HM" runtime load "$MODDIR" >/dev/null 2>&1 || true
fi

ui_print "- Installation complete / 安装完成"
ui_print "- All third-party applications are covered automatically / 已自动覆盖全部三方应用"
ui_print "- Reboot the device to load the module / 请重启设备以加载模块"
