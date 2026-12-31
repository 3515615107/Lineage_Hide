#!/system/bin/sh
MODDIR=${0%/*}
MODID=${MODDIR##*/}
"$MODDIR/bin/AndKittyInjector" --pid "$(pidof servicemanager)" --timeout 3000 --libs "/data/$MODID/system/lib64/libservicemanager.so"
