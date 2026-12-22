# Lineage Hide Wiki / Lineage Hide 维基

**Lineage Hide** is a Zygisk module that hides LineageOS / custom-ROM fingerprints from third-party Android apps. It requires **BakaSU** (kernel integrated from BakaSU's `main` branch recommended), **SUSFS**, and **MetaModule Hybrid Mount (VFS)**, and supports `arm64-v8a` / `armeabi-v7a`.

**Lineage Hide** 是一个用于隐藏 LineageOS / 自定义 ROM 特征的 Zygisk 模块，需搭配 **BakaSU**（建议从 `main` 分支集成内核）、**SUSFS** 与 **MetaModule Hybrid Mount（VFS）或 NoMount** 使用，支持 `arm64-v8a` 与 `armeabi-v7a`。

## Navigation / 导航

- [Installation / 安装](Installation)
- [Compatibility and Requirements / 兼容性与要求](Compatibility-and-Requirements)
- [BakaSU, Zygisk Next and SUSFS / BakaSU、Zygisk Next 与 SUSFS](SUSFS-and-Kernel)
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

1. Use BakaSU, enable SUSFS, and integrate the kernel from BakaSU's `main` branch with both required kernel options enabled.
   使用 BakaSU，启用 SUSFS，并从 BakaSU `main` 分支集成内核，同时启用两个必需的内核配置项。

2. Install MetaModule (`meta-hybrid_mount`) and confirm Hybrid Mount VFS is available, or install NoMount.
   安装 MetaModule（`meta-hybrid_mount`）并确认 Hybrid Mount VFS 可用，或安装 NoMount。

3. Install Zygisk Next and flash the latest `Lineage_Hide.zip`, then reboot.
   安装 Zygisk Next，刷入最新 `Lineage_Hide.zip` 后重启。

4. In Zygisk Next settings, choose **Denylist Policy = Unmount Only**, turn **Use anonymous memory** off, and turn **Use Zygisk Next linker** on.
   在 Zygisk Next 设置中选择 **Denylist Policy = Unmount Only**，关闭 **Use anonymous memory**，开启 **Use Zygisk Next linker**。

5. See [Installation](Installation) and [Verification](Verification) for detailed steps.
   详细步骤见 [Installation](Installation) 与 [Verification](Verification)。
