#!/system/bin/sh
[ -t 0 ] && exit 1
MODDIR=${0%/*}
MODID=${MODDIR##*/}
rm -rf "/data/$MODID" \
    "/data/resource-cache/system@framework@framework.jar.apk@idmap" \
    "/data/resource-cache/system@framework@services.jar.apk@idmap" \
    "/data/resource-cache/system@framework@boot-framework.vdex.apk@idmap" \
    "/data/resource-cache/system@framework@org.unknownos.platform-res.apk@idmap" \
    "/data/resource-cache/system_ext@app@KeyHandler@KeyHandler.apk@idmap" \
    "/data/resource-cache/system_ext@priv-app@UnknownParts@UnknownParts.apk@idmap"
