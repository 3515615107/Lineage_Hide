#!/system/bin/sh
# Lineage Hide - installation script

ui_print "==============================="
ui_print " Lineage Hide Installer / 安装程序"
ui_print "==============================="

# Fix permissions for the boot integration and the bundled SUSFS helper.
set_perm_recursive "$MODPATH" 0 0 0755 0644
set_perm "$MODPATH/customize.sh" 0 0 0755
set_perm "$MODPATH/service.sh" 0 0 0755

# Extract the wrappers, then give them the standard system binary metadata.
unzip -o "$ZIPFILE" 'system/*' -d "$MODPATH"
set_perm "$MODPATH/system/bin/pm" 0 2000 0755
set_perm "$MODPATH/system/bin/service" 0 2000 0755
chcon u:object_r:system_file:s0 "$MODPATH/system/bin/pm" "$MODPATH/system/bin/service" 2>/dev/null || true

SERVICE=/system/bin/service
ORIG="$MODPATH/system/bin/service.orig"
MODDIR="${MODPATH##*/}"

is_elf() {
    [ -f "$1" ] || return 1
    [ "$(dd if="$1" bs=4 count=1 2>/dev/null | od -An -tx1 | tr -d ' \n')" = "7f454c46" ]
}

# Prefer the real Hybrid Mount binary, but never require it: Magisk,
# meta-overlayfs and older Hybrid Mount installations rely on the previous
# module's validated backup.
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

# NEVER unmount /system/bin/service (or /system/bin/pm), and never run umount
# in init's mount namespace.  Magic Mount implementations cover /system/bin
# with a tmpfs and create zero-byte placeholder files for every bind mount;
# detaching the module bind mount exposes those 0-byte placeholders as
# /system/bin/service and /system/bin/pm until reboot.  A meta-module live
# unload can do the same for all of its module files.
#
# Instead, take the original binary either from the currently visible path
# (fresh install or Hybrid Mount VFS runtime unload) or from the previous
# module's validated backup.
SOURCE=
if is_elf "$SERVICE"; then
    SOURCE=$SERVICE
elif ! is_elf "$ORIG"; then
    for candidate in \
        "/data/adb/modules/$MODDIR/system/bin/service.orig" \
        "/data/adb/modules/lineage_hide/system/bin/service.orig" \
        "/data/system/service_"
    do
        [ "$candidate" = "$ORIG" ] && continue
        if is_elf "$candidate"; then
            SOURCE=$candidate
            break
        fi
    done
fi
if [ -n "$SOURCE" ] && [ "$SOURCE" != "$ORIG" ]; then
    cp -a "$SOURCE" "$ORIG" || abort "! Failed to back up /system/bin/service"
    chmod 0755 "$ORIG"
    chcon u:object_r:system_file:s0 "$ORIG" 2>/dev/null || true
fi

if ! is_elf "$ORIG"; then
    abort "! Cannot obtain the original /system/bin/service; reboot (or restore the original binary) and reinstall the module"
fi

# Remove stale pm backups from older layouts.
rm -f "$MODPATH/system/bin/pm_" "$MODPATH/system/bin/pm.orig"

if [ "$HM_READY" = 1 ]; then
    "$HM" runtime load "$MODDIR" >/dev/null 2>&1 || true
fi

ui_print "- Installation complete / 安装完成"
ui_print "- All third-party applications are covered automatically / 已自动覆盖全部三方应用"
ui_print "- Reboot the device to load the module / 请重启设备以加载模块"
