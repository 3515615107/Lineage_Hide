# Verification / 验证

## Quick checks / 快速检查

1. **WebUI status / WebUI 状态**: open the module WebUI and confirm the top status reports every component as working. / 打开模块 WebUI，确认顶部状态显示各组件均正常。
2. **Module logs / 模块日志**: messages are written to logcat tag `lineage_hide`. / 模块日志写入 logcat 标签 `lineage_hide`：
   ```sh
   su -c 'logcat -d -s lineage_hide'
   ```
3. **Features and resources / Feature 与资源**: in a third-party app, `hasSystemFeature()` and `AssetManager` lookups for LineageOS features/resources should report absent; `AssetManager.class.getDeclaredField("LINEAGE_APK_PATH")` should fail. / 在第三方应用中，`hasSystemFeature()` 与 `AssetManager` 查询 LineageOS feature/资源应返回不存在；反射 `AssetManager.class.getDeclaredField("LINEAGE_APK_PATH")` 应失败。
4. **Properties and build fields / 属性与 Build 字段**: check that `Build.PRODUCT` does not expose the ROM name, and that ROM-specific properties are removed or replaced with stock values. / 确认 `Build.PRODUCT` 不暴露 ROM 名称，ROM 相关属性已删除或替换为原厂值。
5. **Commands / 命令**: in an ordinary app, `pm list packages` and `service list` must not contain the ROM's packages or services; root/shell still sees the original output. / 普通应用中的 `pm list packages` 与 `service list` 不应包含 ROM 的软件包或服务；root/shell 仍为原始输出。
6. **Files / 文件**: with SUSFS active, ordinary apps must not find ROM paths matching the scan patterns; preinstalled apps and the launcher still see everything. / 在 SUSFS 生效时，普通应用不应找到匹配扫描模式的 ROM 路径；预装应用和桌面仍可见全部内容。
7. **`libstagefright.so` / `libstagefright.so`**: after installation, the LineageOS symbol is gone for apps/processes as expected and media playback still works. / 安装后 LineageOS 额外符号对应用/进程不再可见，同时媒体播放正常。
8. **Kernel patches / 内核补丁**: if applied, procfs paths and blocked SELinux context probes are scrubbed for ordinary apps. / 如已应用补丁，普通应用看到的 procfs 路径与被拦截的 SELinux 上下文探测应被清理。

## Reporting issues / 报告问题

If an app does not start, exclude it in the WebUI, reboot, and include the output of `su -c 'logcat -d -s lineage_hide'` and `su -c 'logcat -d -b crash'` in the issue.

如果某个应用无法启动，请在 WebUI 中将其排除并重启，然后在 issue 中附上 `su -c 'logcat -d -s lineage_hide'` 与 `su -c 'logcat -d -b crash'` 的输出。
