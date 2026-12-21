cd "${0%/*}"
find apex -type f -exec echo /{} \; | while IFS= read -r line; do
    /data/adb/metamodule/hybrid-mount vfs rule add "$line" "${0%/*}$line"
done
