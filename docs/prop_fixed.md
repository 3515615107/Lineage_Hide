***This is just an example of attribute fixing. Please modify the actual values as needed.***

- Script to set startup auto-restart and modify properties.
```sh /data/adb/service.d/resetprop.sh
#!/system/bin/sh
resetprop -w init.svc.bootanim running

# Missing attributes filled in.
resetprop -n ro.rom.version 1
resetprop -n ro.build.version.ota 1
resetprop -n ro.build.ota.versionname 1
# resetprop -n ro.build.version.opporom 1

# International model repair.
resetprop | awk -F '\\[|\\]: \\[' '/KB2005/ { system("exec resetprop -n \"" $2 "\" KB2000") }'

# Patch dates aligned.
resetprop -n ro.vendor.build.security_patch 2026-12-01

# Fingerprint rule fix.
resetprop | awk -F '\\[|\\]: \\[' '/build\.fingerprint/ { system("exec resetprop -n \"" $2 "\" OnePlus/OnePlus8T/kebab:17/CP2A.260605.016/434e629f79:user/release-keys") }'
```

- First, mount the corresponding partition as read-write and then apply the patch.
```patch -p1
--- a//system/build.prop
+++ b//system/build.prop
@@ -5,7 +5,7 @@
 ro.product.system.brand=OnePlus
 ro.product.system.device=OnePlus8T
 ro.product.system.manufacturer=OnePlus
-ro.product.system.model=KB2005
+ro.product.system.model=KB2000
 ro.product.system.name=OnePlus8T
 ro.system.product.cpu.abilist=arm64-v8a,armeabi-v7a,armeabi
 ro.system.product.cpu.abilist32=armeabi-v7a,armeabi
@@ -12,7 +12,7 @@
 ro.system.product.cpu.abilist64=arm64-v8a
 ro.system.build.date=Fri Dec 11 02:56:53 UTC 2026
 ro.system.build.date.utc=1796957813
-ro.system.build.fingerprint=OnePlus/lineage_kebab/kebab:17/CP2A.260605.016/434e629f79:userdebug/release-keys
+ro.system.build.fingerprint=OnePlus/OnePlus8T/kebab:17/CP2A.260605.016/434e629f79:user/release-keys
 ro.system.build.id=CP2A.260605.016
 ro.system.build.uuid=5hCk0jE2tB7bAY7TWtWCEMR9Ram1Xcw4u1ookLUY05M
 ro.system.build.tags=release-keys
@@ -19,4 +19,4 @@
-ro.system.build.type=userdebug
+ro.system.build.type=user
 ro.system.build.version.incremental=434e629f79
 ro.system.build.version.release=17
 ro.system.build.version.release_or_codename=17
@@ -26,7 +26,7 @@
 # from gen_build_prop.py:generate_build_info
 ####################################
 # begin build properties
-ro.build.fingerprint=OnePlus/OnePlus8T/OnePlus8T:14/UKQ1.230924.001/R.1a46c89-1_1:user/release-keys
+ro.build.fingerprint=OnePlus/OnePlus8T/kebab:17/CP2A.260605.016/434e629f79:user/release-keys
 ro.build.id=CP2A.260605.016
 ro.build.uuid=5hCk0jE2tB7bAY7TWtWCEMR9Ram1Xcw4u1ookLUY05M
 ro.build.display.id=CP2A.260605.016
@@ -46,7 +46,7 @@
 ro.build.version.min_supported_target_sdk=28
 ro.build.date=Fri Dec 11 02:56:53 UTC 2026
 ro.build.date.utc=1796957813
-ro.build.type=userdebug
+ro.build.type=user
 ro.build.user=root
 ro.build.host=3f541ff40c7c
 ro.build.tags=release-keys
@@ -53,4 +53,4 @@
-ro.build.flavor=lineage_kebab-userdebug
+ro.build.flavor=lineage_kebab-user
 ro.lineage.device=kebab
 # ro.product.cpu.abi and ro.product.cpu.abi2 are obsolete,
 # use ro.product.cpu.abilist instead.
@@ -58,7 +58,7 @@
 ro.product.locale=en-US
 ro.wifi.channels=
 # Do not try to parse description or thumbprint
-ro.build.description=lineage_kebab-userdebug 17 CP2A.260605.016 434e629f79 release-keys
+ro.build.description=lineage_kebab-user 17 CP2A.260605.016 434e629f79 release-keys
 # end build properties
 ####################################
 # from variable ADDITIONAL_SYSTEM_PROPERTIES



--- a//system_ext/etc/build.prop
+++ b//system_ext/etc/build.prop
@@ -5,7 +5,7 @@
 ro.product.system_ext.brand=OnePlus
 ro.product.system_ext.device=OnePlus8T
 ro.product.system_ext.manufacturer=OnePlus
-ro.product.system_ext.model=KB2005
+ro.product.system_ext.model=KB2000
 ro.product.system_ext.name=OnePlus8T
 ro.system_ext.build.date=Fri Dec 11 02:56:53 UTC 2026
 ro.system_ext.build.date.utc=1796957813
@@ -12,4 +12,4 @@
-ro.system_ext.build.fingerprint=OnePlus/OnePlus8T/OnePlus8T:14/UKQ1.230924.001/R.1a46c89-1_1:user/release-keys
+ro.system_ext.build.fingerprint=OnePlus/OnePlus8T/kebab:17/CP2A.260605.016/434e629f79:user/release-keys
 ro.system_ext.build.id=CP2A.260605.016
 ro.system_ext.build.uuid=5hCk0jE2tB7bAY7TWtWCEMR9Ram1Xcw4u1ookLUY05M
 ro.system_ext.build.tags=release-keys
@@ -16,4 +16,4 @@
-ro.system_ext.build.type=userdebug
+ro.system_ext.build.type=user
 ro.system_ext.build.version.incremental=434e629f79
 ro.system_ext.build.version.release=17
 ro.system_ext.build.version.release_or_codename=17



--- a//system/system_dlkm/etc/build.prop
+++ b//system/system_dlkm/etc/build.prop
@@ -5,7 +5,7 @@
 ro.product.system_dlkm.brand=OnePlus
 ro.product.system_dlkm.device=OnePlus8T
 ro.product.system_dlkm.manufacturer=OnePlus
-ro.product.system_dlkm.model=KB2005
+ro.product.system_dlkm.model=KB2000
 ro.product.system_dlkm.name=OnePlus8T
 ro.system_dlkm.build.date=Fri Dec 11 02:56:53 UTC 2026
 ro.system_dlkm.build.date.utc=1796957813
@@ -12,4 +12,4 @@
-ro.system_dlkm.build.fingerprint=OnePlus/OnePlus8T/OnePlus8T:14/UKQ1.230924.001/R.1a46c89-1_1:user/release-keys
+ro.system_dlkm.build.fingerprint=OnePlus/OnePlus8T/kebab:17/CP2A.260605.016/434e629f79:user/release-keys
 ro.system_dlkm.build.id=CP2A.260605.016
 ro.system_dlkm.build.uuid=5hCk0jE2tB7bAY7TWtWCEMR9Ram1Xcw4u1ookLUY05M
 ro.system_dlkm.build.tags=release-keys
@@ -16,4 +16,4 @@
-ro.system_dlkm.build.type=userdebug
+ro.system_dlkm.build.type=user
 ro.system_dlkm.build.version.incremental=434e629f79
 ro.system_dlkm.build.version.release=17
 ro.system_dlkm.build.version.release_or_codename=17



--- a//product/etc/build.prop
+++ b//product/etc/build.prop
@@ -3,9 +3,10 @@
 # These properties identify this partition image.
 ####################################
 ro.product.product.brand=OnePlus
-ro.product.product.device=OnePlus8T
+# OnePlus8T
+ro.product.product.device=kebab
 ro.product.product.manufacturer=OnePlus
-ro.product.product.model=KB2005
+ro.product.product.model=KB2000
 ro.product.product.name=OnePlus8T
 ro.product.build.date=Fri Dec 11 02:56:53 UTC 2026
 ro.product.build.date.utc=1796957813
@@ -12,4 +13,4 @@
-ro.product.build.fingerprint=OnePlus/OnePlus8T/OnePlus8T:14/UKQ1.230924.001/R.1a46c89-1_1:user/release-keys
+ro.product.build.fingerprint=OnePlus/OnePlus8T/kebab:17/CP2A.260605.016/434e629f79:user/release-keys
 ro.product.build.id=CP2A.260605.016
 ro.product.build.uuid=5hCk0jE2tB7bAY7TWtWCEMR9Ram1Xcw4u1ookLUY05M
 ro.product.build.tags=release-keys
@@ -16,4 +17,4 @@
-ro.product.build.type=userdebug
+ro.product.build.type=user
 ro.product.build.version.incremental=434e629f79
 ro.product.build.version.release=17
 ro.product.build.version.release_or_codename=17
@@ -23,7 +24,7 @@
 # from gen_build_prop.py:generate_build_info
 ####################################
 # begin build properties
-ro.build.fingerprint=OnePlus/OnePlus8T/OnePlus8T:14/UKQ1.230924.001/R.1a46c89-1_1:user/release-keys
+ro.build.fingerprint=OnePlus/OnePlus8T/kebab:17/CP2A.260605.016/434e629f79:user/release-keys
 ro.build.id=CP2A.260605.016
 ro.build.uuid=5hCk0jE2tB7bAY7TWtWCEMR9Ram1Xcw4u1ookLUY05M
 ro.build.display.id=CP2A.260605.016
@@ -43,7 +44,7 @@
 ro.build.version.min_supported_target_sdk=28
 ro.build.date=Fri Dec 11 02:56:53 UTC 2026
 ro.build.date.utc=1796957813
-ro.build.type=userdebug
+ro.build.type=user
 ro.build.user=root
 ro.build.host=3f541ff40c7c
 ro.build.tags=release-keys
@@ -50,4 +51,4 @@
-ro.build.flavor=lineage_kebab-userdebug
+ro.build.flavor=lineage_kebab-user
 ro.lineage.device=kebab
 # ro.product.cpu.abi and ro.product.cpu.abi2 are obsolete,
 # use ro.product.cpu.abilist instead.
```
