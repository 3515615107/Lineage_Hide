#!/system/bin/sh
MODDIR=${0%/*}
# Waits for the first app, so it must not hold up the scripts of other modules.
sh "$MODDIR/hide-files.sh" --saved &
