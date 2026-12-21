#!/system/bin/sh
PATH="/system/bin:$PATH"

MODDIR=${0%/*}
case "$MODDIR" in
    /*) ;;
    *) MODDIR=$(cd "$MODDIR" && pwd) ;;
esac

APEX_DIR="$MODDIR/apex"
[ -d "$APEX_DIR" ] || exit 0

find "$APEX_DIR" -type f 2>/dev/null | while IFS= read -r real; do
    [ -s "$real" ] || continue
    if grep -aq '_ZN7android15ANetworkSession10threadLoopEv' "$real" 2>/dev/null; then
        continue
    fi
    virtual=${real#"$MODDIR"}
    [ -n "$virtual" ] || continue
    /data/adb/metamodule/hybrid-mount vfs rule add "$virtual" "$real"
done
