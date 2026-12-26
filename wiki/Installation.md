# Installation / 安装

## Requirements / 前置条件

- **Root manager / Root 管理器**: KernelSU or APatch, or one of their forks. Magisk does not run the boot scripts this module needs. / KernelSU 或 APatch 及其分支。Magisk 不会运行本模块所需的启动脚本。
- **Zygisk**: a Zygisk implementation such as NeoZygisk, ReZygisk or Zygisk Next. It must load modules into third-party apps: turn off "Enforce DenyList" or choose "Unmount only". / 需要 NeoZygisk、ReZygisk 或 Zygisk Next 等 Zygisk 实现，并允许向第三方应用加载模块：关闭 "Enforce DenyList" 或选择 "Unmount only"。
- **SUSFS**: required for hiding files; SUSFS 2.4 or newer hides all files, older versions and the loadable module hide only part. / 隐藏文件需要 SUSFS；2.4 或更新版本可全部隐藏，旧版本及可加载内核模块只能隐藏部分文件。
- **NoMount / Hybrid Mount**: optional, needed for updating `libstagefright.so` for all processes. / 可选，用于让所有进程使用修改后的 `libstagefright.so`。
- **Architecture / 架构**: `arm64-v8a` and `armeabi-v7a`. / `arm64-v8a` 与 `armeabi-v7a`。
- **Android / ROM**: used on Android 16 and compared with framework classes of Android 10 to 17. On Android 10 only apps are filtered. / 已在 Android 16 使用，并与 Android 10 至 17 的 framework 类对比；Android 10 仅过滤应用内。

## Steps / 安装步骤

1. Download the latest `Lineage_Hide.zip` from [Releases](https://github.com/3515615107/Lineage_Hide/releases) or a workflow artifact. / 从 [Releases](https://github.com/3515615107/Lineage_Hide/releases) 或 Actions artifact 下载最新 `Lineage_Hide.zip`。
2. Flash it in the KernelSU or APatch module manager. The ROM file scan can take up to a minute. / 在 KernelSU 或 APatch 模块管理器中刷入。ROM 文件扫描最长可能需要一分钟。
3. Reboot the device. / 重启设备。
4. Open the module WebUI and check the status. / 打开模块 WebUI 检查状态。

## Other modules / 其他模块

**Sensitive Props Mod** (tested: 6.6.0-hexpatch) also removes the ROM's properties, by changing part of their names in memory. Other properties sharing that part (about 300 in a test) become unreadable until the next reboot. Set `propscleaner_cron=false` in its `config.prop`, or disable that module. / **Sensitive Props Mod**（测试版本：6.6.0-hexpatch）也会通过修改内存中的属性名片段来删除 ROM 属性，共享该片段的其他属性（测试中约 300 个）会一直不可查询到下次重启。请在其 `config.prop` 中设置 `propscleaner_cron=false`，或停用该模块。

## Updating / 更新

- Module updates keep your settings and adapt after an OTA. / 模块更新会保留设置，并在 OTA 后自动适配。
- If the device does not start properly, use the safe mode of the root manager: in KernelSU, press Volume Down more than three times after the first boot screen. / 如果设备无法正常启动，请使用 root 管理器安全模式：在 KernelSU 中可在首次开机画面后连续按三次以上音量下键。
