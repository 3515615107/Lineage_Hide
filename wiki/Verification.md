# Verification / 验证

## Quick checks / 快速检查

1. **Logs / 日志**: after a third-party app starts, root should see `enabled uid=<uid> process=<name>` in logcat tag `lineage_hide`; system apps (Settings, SystemUI, `org.lineageos.*`) must not be injected. Logs come from the root companion; ordinary apps cannot read them. / 三方应用启动后，root 查看 logcat 中的 `lineage_hide` tag 应出现 `enabled uid=<uid> process=<进程名>`；系统应用（Settings、SystemUI、`org.lineageos.*`）不应被注入。日志由 root companion 输出，普通应用无权读取。
   ```sh
   su -c 'logcat -d -s lineage_hide | tail -n 20'
   ```
2. **Zygisk Next status / Zygisk Next 状态**: the screenshot/status output must not report `modules_with_issue:1,lineage_hide=1`. / 不应出现 `modules_with_issue:1,lineage_hide=1`。
   ```sh
   su -c '/data/adb/modules/zygisksu/bin/zygiskd status'
   ```
3. **System features / 系统 feature**: in a third-party app, all of the following must be `false` and `getSystemAvailableFeatures()` must not expose real `org.lineageos.*` names. / 三方应用内以下均为 `false`，且 `getSystemAvailableFeatures()` 不出现真实 `org.lineageos.*` 名称：
   - `hasSystemFeature("org.lineageos.livedisplay")`
   - `hasSystemFeature("org.lineageos.accessories")`
4. **Resource package / 资源包**: `getIdentifier("config_enableLiveDisplay", "bool", "lineageos.platform")` must return `0`. / 应返回 `0`。
5. **Reflection constant / 反射常量**: `AssetManager.class.getDeclaredField("LINEAGE_APK_PATH")` must throw `NoSuchFieldException`. / 应抛出 `NoSuchFieldException`。
6. **Properties / 属性**: `ro.boot.flash.locked` = `1`, `ro.boot.verifiedbootstate` = `green`, `ro.boot.vbmeta.device_state` = `locked`, `ro.boot.vbmeta.avb_version` = `1.4`, `ro.boot.vbmeta.hash_alg` = `sha256`, `ro.boot.vbmeta.size` = `4096`, `ro.build.type` = `user`, `ro.build.tags` = `release-keys`, `ro.debuggable` = `0`, `ro.force.debuggable` = `0`, `ro.secure` = `1`, `ro.adb.secure` = `1`, `ro.config.ringtone` = `unknown`, `init.svc.adb_root` empty, and `ro.bootmode` without `recovery`; `ro.build.fingerprint` must still contain `:user/`. / `ro.boot.flash.locked` 为 `1`、`ro.boot.verifiedbootstate` 为 `green`、`ro.boot.vbmeta.device_state` 为 `locked`、`ro.boot.vbmeta.avb_version` 为 `1.4`、`ro.boot.vbmeta.hash_alg` 为 `sha256`、`ro.boot.vbmeta.size` 为 `4096`、`ro.build.type` 为 `user`、`ro.build.tags` 为 `release-keys`、`ro.debuggable` 为 `0`、`ro.force.debuggable` 为 `0`、`ro.secure` 为 `1`、`ro.adb.secure` 为 `1`、`ro.config.ringtone` 为 `unknown`、`init.svc.adb_root` 为空、`ro.bootmode` 不包含 `recovery`；`ro.build.fingerprint` 仍含 `:user/`。
7. **`pm` / `service`**: in a third-party app, `pm list packages` and `service list` must contain no `lineage` (matching substrings become equal-length `_______`); root/shell still sees original output. / 三方应用内 `pm list packages` 与 `service list` 不含 `lineage`（匹配子串变为等长 `_______`）；root/shell 仍为原始输出。
8. **SUSFS immediate registration / SUSFS 立即注册**: after editing SUSFS paths in WebUI Config and tapping the circular save button, the config is saved, hiding is re-registered, and the Logs rule check updates to passing. / 在 WebUI 配置页修改 SUSFS 路径后点击右上角圆形保存按钮，应保存配置并重新注册隐藏，日志页规则复查更新为通过。
9. **`libstagefright`**: after successful patching, `/system/lib64/libstagefright.so`, `/system/lib/libstagefright.so` and matching APEX copies no longer export `_ZN7android15ANetworkSession10threadLoopEv`, while media playback works; failed patching keeps the SUSFS path-loop fallback. If Tricky Store is installed, its Tag 705 `osVersion` fallback in `/data/adb/modules/tricky_store/classes.dex` must be `<Android release>0000` with `classes.dex.orig` preserved. / 成功改写后这些库不再导出 `_ZN7android15ANetworkSession10threadLoopEv`，同时流媒体播放正常；如改写失败则保留 SUSFS path-loop 回退。若安装了 Tricky Store，`classes.dex` 中的 Tag 705 `osVersion` 回退值应为 `<Android 大版本>0000`（保留 `classes.dex.orig`）。
10. **SUSFS / maps**: app `/proc/self/maps` must not contain module `.so`, `libzygisk.so` or Lineage paths (with SUSFS active). / 应用 `/proc/self/maps` 不应出现模块 `.so`、`libzygisk.so` 与 Lineage 路径（需 SUSFS 正常生效）。
11. **KSU privileged probes / KSU 特权探针**: after enabling `selinux_hide`, app probes for blocked contexts such as `u:r:adbroot:s0`, `u:r:su:s0`, `u:r:magisk:s0`, `u:r:ksu:s0` must return `EINVAL`. / 开启 `selinux_hide` 后，应用探测上述被拦截上下文应返回 `EINVAL`。
12. **`Build.HARDWARE`**: when `build_hardware` in `config.json` is non-empty, a restarted third-party app sees the configured value in `android.os.Build.HARDWARE`; empty keeps the original value. / 当 `config.json` 的 `build_hardware` 非空时，重启后的三方应用读取 `android.os.Build.HARDWARE` 得到配置值；留空保持原值。
