#!/system/bin/sh
# Runs after KernelSU mounts the regular modules. Only the APEX copies of the
# patched libstagefright.so need extra VFS rules / bind mounts; the system
# copies are covered by the normal module system/ mount.

MODDIR=${0%/*}
case "$MODDIR" in
    /*) ;;
    *) MODDIR=/data/adb/modules/lineage_hide ;;
esac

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

for libdir in lib64 lib; do
    SRC="$MODDIR/apex/com.android.media/$libdir/libstagefright.so"
    TARGET="/apex/com.android.media/$libdir/libstagefright.so"
    [ -f "$SRC" ] || continue
    [ -e "$TARGET" ] || continue

    if [ -n "$HM" ] && "$HM" vfs rule add "$TARGET" "$SRC" >/dev/null 2>&1; then
        continue
    fi

    # Fallback for metamodules without Hybrid Mount's VFS CLI: bind the
    # patched file over the APEX path in init's mount namespace.
    if command -v nsenter >/dev/null 2>&1; then
        nsenter -t 1 -m -- mount --bind "$SRC" "$TARGET" >/dev/null 2>&1 && continue
    fi
    mount --bind "$SRC" "$TARGET" >/dev/null 2>&1 || true
done
exit 0
