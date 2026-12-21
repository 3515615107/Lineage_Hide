# Verification / 验证

## Quick checks / 快速检查

1. **日志**：三方应用启动后，root 查看 logcat 中的 `lineage_hide` tag：
   ```sh
   su -c 'logcat -d -s lineage_hide | tail -n 20'
   ```
   应出现 `enabled uid=<uid> process=<进程名>`；系统应用（Settings、SystemUI、`org.lineageos.*`）不应被注入。日志由 root companion 输出，普通应用无权读取。
2. **Zygisk Next 状态**：
   ```sh
   su -c '/data/adb/modules/zygisksu/bin/zygiskd status'
   ```
   不应出现 `modules_with_issue:1,lineage_hide=1`。
3. **System features**：三方应用内以下均为 `false`：
   - `hasSystemFeature("org.lineageos.livedisplay")`
   - `hasSystemFeature("org.lineageos.accessories")`
   - `getSystemAvailableFeatures()` 不出现真实 `org.lineageos.*` 名称。
4. **资源包**：
   ```java
   getIdentifier("config_enableLiveDisplay", "bool", "lineageos.platform")
   ```
   应返回 `0`。
5. **反射常量**：`AssetManager.class.getDeclaredField("LINEAGE_APK_PATH")` 抛出 `NoSuchFieldException`。
6. **properties**：`getprop ro.build.type` 为 `user`，`ro.debuggable` 为 `0`，`ro.boot.verifiedbootstate` 为 `green`，`ro.config.ringtone` 为 `unknown`；`ro.build.fingerprint` 仍含 `:user/`。
7. **libstagefright**：成功改写后，`/system/lib64/libstagefright.so` 与 `/system/lib/libstagefright.so`（以及对应 APEX 副本）不再导出 `_ZN7android15ANetworkSession10threadLoopEv`，同时流媒体播放正常；如改写失败则保留 SUSFS path-loop 回退。若安装了 Tricky Store，`/data/adb/modules/tricky_store/classes.dex` 中的 Tag 705 `osVersion` 回退值应为 `<Android 大版本>0000`（保留 `classes.dex.orig`）。
8. **SUSFS / maps**：应用 `/proc/self/maps` 不应出现模块 `.so`、`libzygisk.so` 与 Lineage 路径（需 SUSFS 正常生效）。
9. **KSU 特权探针**：开启 `selinux_hide` 后，应用探测 `u:r:adbroot:s0`、`u:r:su:s0`、`u:r:magisk:s0`、`u:r:ksu:s0` 等被拦截上下文应返回 `EINVAL`。
