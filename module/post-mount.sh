MODDIR=${0%/*}
case "$MODDIR" in
    /*) ;;
    *) MODDIR=/data/adb/modules/lineage_hide ;;
esac
[ -d "$MODDIR/apex" ] || exit 0
cd "$MODDIR" || exit 0
find apex -type f -exec echo /{} \; | while IFS= read -r line; do
    /data/adb/metamodule/hybrid-mount vfs rule add "$line" "$MODDIR$line"
done
