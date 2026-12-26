# FAQ and Troubleshooting / 常见问题

## Which root managers are supported? / 支持哪些 root 管理器？

KernelSU or APatch, or one of their forks. Magisk is not supported because it does not run the boot scripts this module needs.

支持 KernelSU、APatch 及其分支。不支持 Magisk，因为它不会运行本模块需要的启动脚本。

## Why are files still visible? / 为什么文件仍然可见？

File hiding needs SUSFS in the kernel together with the SUSFS module (or a compatible loadable SUSFS). SUSFS 2.4 or newer hides all files; older versions hide only part. Check the status at the top of the WebUI and verify `ksu_susfs` is available.

隐藏文件需要内核集成 SUSFS 并安装 SUSFS 模块（或使用兼容的可加载 SUSFS）。SUSFS 2.4 或更新版本可隐藏全部文件，旧版本只能隐藏部分。请查看 WebUI 顶部状态，并确认 `ksu_susfs` 可用。

## Why is `system_server` not filtered? / 为什么 `system_server` 没有被过滤？

On Android 10 only in-app hooks run. If the filtered `system_server` fails to survive, its next start runs without the filter and the in-app hooks take over. Check the module log and WebUI status.

Android 10 上只运行应用内 hook。如果过滤后的 `system_server` 无法存活，下次启动时会不加载过滤并由应用内 hook 接管。请查看模块日志与 WebUI 状态。

## Why can an app still find some ROM traces? / 为什么应用仍能发现部分 ROM 痕迹？

Check [Known gaps in the README](https://github.com/3515615107/Lineage_Hide/blob/main/README.md#known-gaps) for the current documented limits (SELinux types without kernel patches, memory scans, system APK signatures, language files and more). Add extra paths to `susfs_hide_paths` or apps to `susfs_visible_packages` when needed.

已知限制见 [README 中的已知不足](https://github.com/3515615107/Lineage_Hide/blob/main/README.zh-CN.md#已知不足)（未打内核补丁时的 SELinux 类型、内存扫描、系统 APK 签名、语言文件等）。如有需要，可将路径加入 `susfs_hide_paths`，或将应用加入 `susfs_visible_packages`。

## How do I debug SUSFS? / 如何排查 SUSFS？

The module turns off the SUSFS kernel log at every boot because apps could read it. Enable it temporarily until the next reboot with:

模块每次启动都会关闭 SUSFS 内核日志，因为应用可以读取它。可临时开启到下次重启：

```sh
su -c '/data/adb/ksu/bin/ksu_susfs enable_log 1'
```

## An app crashes or does not start / 应用崩溃或无法启动

Exclude the app in the WebUI (`exclude_packages`), reboot, and open an issue with `su -c 'logcat -d -s lineage_hide'` and `su -c 'logcat -d -b crash'`. For apps that start `app_process` themselves, also add them to `susfs_visible_packages`.

在 WebUI 的 `exclude_packages` 中排除该应用，重启后附上 `su -c 'logcat -d -s lineage_hide'` 与 `su -c 'logcat -d -b crash'` 提交 issue。对于会自行启动 `app_process` 的应用，还需加入 `susfs_visible_packages`。

## Changes do not take effect / 修改不生效

New hidden and redirected paths apply immediately; other configuration changes require a reboot. Module updates also require a reboot so zygote reloads the library.

新增的隐藏与重定向路径立即生效，其余配置需要重启；更新模块后也需要重启，以便 zygote 重新加载模块库。

## Why can web search not find the project? / 网页搜索为什么找不到项目？

Search with exact terms such as `Lineage Hide`, `Lineage_Hide`, `3515615107/Lineage_Hide` or `Zygisk SUSFS`; indexing takes time and external links help. Share the link with relevant communities or submit it to search engines.

请使用精确关键词 `Lineage Hide`、`Lineage_Hide`、`3515615107/Lineage_Hide`、`Zygisk SUSFS`；搜索引擎收录需要时间和外部链接，可将链接分享到相关社区或提交给搜索引擎。
