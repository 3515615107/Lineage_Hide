#!/system/bin/sh
# Lineage Hide - installation script

ui_print "==============================="
ui_print " Lineage Hide Installer / 安装程序"
ui_print "==============================="

# Fix permissions for the boot integration and bundled helpers.
set_perm_recursive "$MODPATH" 0 0 0755 0644
set_perm "$MODPATH/customize.sh" 0 0 0755
set_perm "$MODPATH/service.sh" 0 0 0755
set_perm "$MODPATH/post-mount.sh" 0 0 0755
set_perm "$MODPATH/rename_symbol" 0 0 0755
set_perm "$MODPATH/rename_symbol32" 0 0 0755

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

# Prefer the real Hybrid Mount binary, but never require it.  Runtime unload
# is only accepted for pure VFS rules; Magic/Overlay ownership makes it fail
# without touching any mount.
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
if [ -n "$HM" ] && ! is_elf "$SERVICE"; then
    if "$HM" runtime unload "$MODDIR" >/dev/null 2>&1; then
        HM_READY=1
    fi
fi

# Never reuse an old service.orig: always extract the CURRENT original binary
# so OTA-updated system files are picked up on every reinstall/update.
rm -f "$ORIG"

# If the visible path is not an ELF, a module/overlay mount is covering it.
# NEVER unmount /system/bin/service or any other mount in the live namespace:
# Magic Mount places zero-byte placeholder files on a tmpfs over /system/bin,
# so detaching the bind mount exposes those placeholders as /system/bin/*
# until reboot, and unmounting in init's namespace affects the whole system.
#
# Instead run the unmount walk inside a private mount namespace with private
# propagation (BusyBox unshare).  Unmounting the top-most mount(s) covering
# /system/bin/service there reveals the real lower filesystem for reading,
# while the live mount namespace is left completely untouched.  The private
# namespace is discarded when the helper exits.
if is_elf "$SERVICE"; then
    cp -a "$SERVICE" "$ORIG" 2>/dev/null || true
else
    BUSYBOX=
    for candidate in \
        "$(command -v busybox 2>/dev/null)" \
        "${MAGISKBIN:-/nonexistent}/busybox" \
        /data/adb/magisk/busybox \
        /data/adb/ksu/bin/busybox \
        /data/adb/ap/bin/busybox \
        /system/bin/busybox
    do
        [ -n "$candidate" ] || continue
        case "$candidate" in /*) ;; *) continue ;; esac
        [ -x "$candidate" ] || continue
        if "$candidate" unshare --propagation private -m /system/bin/true >/dev/null 2>&1; then
            BUSYBOX=$candidate
            break
        fi
    done

    if [ -n "$BUSYBOX" ]; then
        TMP_ORIG="$ORIG.tmp.$$"
        HELPER="$MODPATH/.extract_orig.$$"
        cat > "$HELPER" <<'HELPER_EOF'
#!/system/bin/sh
OUT="$1"
BB="$2"
TARGET=/system/bin/service

is_elf() {
    [ -f "$1" ] || return 1
    [ "$("$BB" dd if="$1" bs=4 count=1 2>/dev/null | "$BB" od -An -tx1 | "$BB" tr -d ' \n')" = "7f454c46" ]
}

TARGET_REAL=$("$BB" readlink -f "$TARGET" 2>/dev/null)
[ -n "$TARGET_REAL" ] || TARGET_REAL=$TARGET

n=0
while [ "$n" -lt 16 ]; do
    if is_elf "$TARGET"; then
        "$BB" rm -f "$OUT"
        "$BB" cp -f "$TARGET" "$OUT" || exit 1
        exit 0
    fi
    MP=$("$BB" awk -v t1="$TARGET" -v t2="$TARGET_REAL" '
        function matches(mp, t) {
            if (mp == "/") return 0
            if (mp == t) return 1
            return substr(t, 1, length(mp) + 1) == mp "/"
        }
        {
            mp = $5
            gsub(/\\040/, " ", mp)
            if (matches(mp, t1) || matches(mp, t2)) {
                if (length(mp) > best) {
                    best = length(mp)
                    path = mp
                }
            }
        }
        END { if (path != "") print path }
    ' /proc/self/mountinfo)
    [ -n "$MP" ] || break
    "$BB" umount "$MP" 2>/dev/null || "$BB" umount -l "$MP" 2>/dev/null || break
    n=$((n + 1))
done

if is_elf "$TARGET"; then
    "$BB" rm -f "$OUT"
    "$BB" cp -f "$TARGET" "$OUT" || exit 1
    exit 0
fi
exit 1
HELPER_EOF
        chmod 0700 "$HELPER"
        if "$BUSYBOX" unshare --propagation private -m /system/bin/sh "$HELPER" "$TMP_ORIG" "$BUSYBOX" >/dev/null 2>&1; then
            if is_elf "$TMP_ORIG"; then
                mv -f "$TMP_ORIG" "$ORIG" 2>/dev/null || true
            fi
        fi
        rm -f "$HELPER" "$TMP_ORIG"
    fi
fi

if ! is_elf "$ORIG"; then
    if [ "$HM_READY" = 1 ]; then
        "$HM" runtime load "$MODDIR" >/dev/null 2>&1 || true
    fi
    abort "! Cannot read the current original /system/bin/service; refresh the system mount or reboot, then reinstall"
fi

chmod 0755 "$ORIG"
chown 0 2000 "$ORIG" 2>/dev/null || chown 0 0 "$ORIG" 2>/dev/null || true
chcon u:object_r:system_file:s0 "$ORIG" 2>/dev/null || true

# Remove stale files from older layouts.
rm -f "$MODPATH/system/bin/pm_" "$MODPATH/system/bin/pm.orig"
rm -f "$MODPATH/system.prop" "$MODPATH/system.prop.tmp"
rm -f "$MODPATH/system/lib64/libstagefright.so" \
      "$MODPATH/system/lib/libstagefright.so" \
      "$MODPATH/apex/com.android.media/lib64/libstagefright.so" \
      "$MODPATH/apex/com.android.media/lib/libstagefright.so"
rmdir "$MODPATH/system/lib64" "$MODPATH/system/lib" \
      "$MODPATH/apex/com.android.media/lib64" "$MODPATH/apex/com.android.media/lib" \
      "$MODPATH/apex/com.android.media" "$MODPATH/apex" 2>/dev/null || true

# Remove debug build information while the partitions are writable during
# installation, instead of rewriting them again on every boot.
for prop in \
    "/system/build.prop" \
    "/product/etc/build.prop" \
    "/system_ext/etc/build.prop" \
    "/system/system_dlkm/etc/build.prop"
do
    [ -f "$prop" ] || continue
    grep -q "userdebug" "$prop" 2>/dev/null || continue
    mp=$(df "$prop" 2>/dev/null | awk 'NR==2 {print $6}')
    [ -n "$mp" ] || continue
    mount -o remount,rw "$mp" 2>/dev/null || continue
    sed -i 's/userdebug/user/g' "$prop" 2>/dev/null || true
    TZ=UTC touch -t 200901010000.00 "$prop" 2>/dev/null || true
    restorecon "$prop" 2>/dev/null || true
    mount -o remount,ro "$mp" 2>/dev/null || true
done

# Rename the class-native feature symbol inside libstagefright.so without
# hiding the library from apps. Both 64-bit (arm64-v8a) and 32-bit
# (armeabi-v7a) system and APEX copies are overlaid; post-mount.sh registers
# the APEX copies with Hybrid Mount or bind mounts them during KernelSU's
# post-mount stage.
patch_libstagefright() {
    lib="$1"
    tool="$2"
    [ -f "$lib" ] || return 0
    [ -x "$tool" ] || return 0
    out="$MODPATH$lib"
    mkdir -p "${out%/*}"
    if ! "$tool" "$lib" -o "$out" --skip-unchanged || [ ! -f "$out" ]; then
        rm -f "$out"
        rmdir "${out%/*}" 2>/dev/null || true
    fi
}

patch_libstagefright "/system/lib64/libstagefright.so" "$MODPATH/rename_symbol"
patch_libstagefright "/apex/com.android.media/lib64/libstagefright.so" "$MODPATH/rename_symbol"
patch_libstagefright "/system/lib/libstagefright.so" "$MODPATH/rename_symbol32"
patch_libstagefright "/apex/com.android.media/lib/libstagefright.so" "$MODPATH/rename_symbol32"
rmdir "$MODPATH/system/lib64" "$MODPATH/system/lib" \
      "$MODPATH/apex/com.android.media/lib64" "$MODPATH/apex/com.android.media/lib" \
      "$MODPATH/apex/com.android.media" "$MODPATH/apex" 2>/dev/null || true

if [ "$HM_READY" = 1 ]; then
    "$HM" runtime load "$MODDIR" >/dev/null 2>&1 || true
fi

ui_print "- Installation complete / 安装完成"
ui_print "- All third-party applications are covered automatically / 已自动覆盖全部三方应用"
ui_print "- Reboot the device to load the module / 请重启设备以加载模块"
