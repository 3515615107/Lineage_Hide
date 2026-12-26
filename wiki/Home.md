# Lineage Hide Wiki / Lineage Hide 维基

**Lineage Hide** is a Zygisk + SUSFS module that hides LineageOS and other custom ROM signals from third-party Android apps. It supports KernelSU / APatch, `arm64-v8a` and `armeabi-v7a`.

**Lineage Hide** 是一个用于对第三方 Android 应用隐藏 LineageOS 及其他自定义 ROM 特征的 Zygisk + SUSFS 模块，支持 KernelSU / APatch 以及 `arm64-v8a`、`armeabi-v7a`。

## Navigation / 导航

- [Installation / 安装](Installation)
- [Compatibility and Requirements / 兼容性与要求](Compatibility-and-Requirements)
- [SUSFS and Kernel / SUSFS 与内核](SUSFS-and-Kernel)
- [Hidden Channels / 隐藏通道](Hidden-Channels)
- [Verification / 验证](Verification)
- [FAQ and Troubleshooting / 常见问题](FAQ)

## Project links / 项目链接

- [Repository / 仓库](https://github.com/3515615107/Lineage_Hide)
- [中文 README](https://github.com/3515615107/Lineage_Hide/blob/main/README.zh-CN.md)
- [English README](https://github.com/3515615107/Lineage_Hide/blob/main/README.md)
- [Releases / 发布](https://github.com/3515615107/Lineage_Hide/releases)
- [Changelog / 更新日志](https://github.com/3515615107/Lineage_Hide/blob/main/changelog.md)

## Quick start / 快速开始

1. Use KernelSU or APatch with a compatible Zygisk implementation. Ensure the Zygisk loads modules into apps (turn off "Enforce DenyList", or choose "Unmount only").
   使用 KernelSU 或 APatch 以及兼容的 Zygisk 实现。确保 Zygisk 会把模块加载到应用中（关闭 "Enforce DenyList" 或选择 "Unmount only"）。

2. For file hiding, enable SUSFS in the kernel and install the SUSFS module (or use a compatible loadable SUSFS). SUSFS 2.4 or newer is recommended.
   如需隐藏文件，请在内核中启用 SUSFS，并安装 SUSFS 模块（或使用兼容的可加载 SUSFS），建议使用 SUSFS 2.4 或更新版本。

3. Flash the latest `Lineage_Hide.zip` in the module manager and reboot.
   在模块管理器中刷入最新 `Lineage_Hide.zip` 并重启。

4. Open the WebUI and check the status; see [Installation](Installation) and [Verification](Verification) for details.
   打开 WebUI 检查状态，详细步骤见 [Installation](Installation) 与 [Verification](Verification)。
