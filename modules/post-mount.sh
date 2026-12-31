#!/system/bin/sh
MODDIR=${0%/*}
. "$MODDIR/bin/ksu_susfs"
"$MODDIR/bin/jq" -r '.susfs_redir_paths[] | @tsv' "$MODDIR/config.json" | while IFS=$'\t' read -r target source scheme; do
    ksu_susfs add_open_redirect "$target" "$source" "$scheme"
done
