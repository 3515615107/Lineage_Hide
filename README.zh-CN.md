# Lineage Hide

[English](README.md) | [简体中文](README.zh-CN.md) | [Wiki](https://github.com/3515615107/Lineage_Hide/wiki)

Lineage Hide 是一个 Zygisk 模块，用于隐藏 LineageOS / 自定义 ROM 指纹。
**全部三方应用生效**

**搜索关键词**：Lineage Hide、LineageOS 隐藏、自定义 ROM 隐藏、Zygisk 模块、
BakaSU、KernelSU、SUSFS、Zygisk Next、Android 16 / 17。

> **English**: Lineage Hide is a Zygisk module that hides LineageOS / custom ROM
> fingerprints from third-party apps. The complete English documentation is in
> [README.md](README.md).

> **BakaSU 搭配要求**：本项目需搭配 **BakaSU** 使用；集成内核时建议选择
> BakaSU 的 **`main`** 分支，以获得最大兼容性支持。

## 目录

- [安装](#安装)
- [兼容性](#兼容性)
- [演示](#演示)
- [与 SUSFS 搭配（重要）](#与-susfs-搭配重要)
- [Zygisk Next 重要配置（否则部分应用会闪退）](#zygisk-next-重要配置否则部分应用会闪退)
- [隐藏通道总览](#隐藏通道总览)
- [注入范围与配置](#注入范围与配置)
- [安装与启动集成](#安装与启动集成)
- [内核侧路径隐藏](#内核侧路径隐藏)
- [KernelSU SELinux 状态加固](#kernelsu-selinux-状态加固)
- [构建与发布](#构建与发布)
- [分阶段验证](#分阶段验证)
- [设计约束与经验](#设计约束与经验)
- [目录结构](#目录结构)
- [许可证](#许可证)

## 安装

1. 使用 **BakaSU**，启用 **SUSFS**，并安装 **MetaModule** 与 Hybrid Mount
   （`meta-hybrid_mount`）；安装器会先校验 SUSFS 与 Hybrid Mount 的 VFS 支持，
   根据系统属性判断语言并只显示对应语言的提示，同时动态写入中文或英文的
   `module.prop` `description`（末尾附带 OTA 后需重新安装模块的提示）；
2. 在 BakaSU 模块管理器中刷入 `Lineage_Hide.zip` 并重启。模块要求
   **Android 15（API 35）及以上**；安装器还会检查内核配置项
   `CONFIG_KSU_SUSFS_LINEAGE_HIDE=y` 与
   `CONFIG_KSU_SELINUX_HIDE_EXPAND=y`，缺失时可按音量键跳转到对应补丁页面；
3. 需要可用的 Zygisk 实现（BakaSU / KernelSU 上为 Zygisk Next），并按下文
   「Zygisk Next 重要配置」设置三项开关；
4. 完整隐藏还需要 `scripts/kernel_patch/` 下的两个内核补丁，见下文；集成内核时
   建议选择 BakaSU 的 **`main`** 分支，以获得最大兼容性支持；
5. 安装时会检查模块更新，更新后必须重启；版本变更见
   [changelog.md](changelog.md)。

## 兼容性

- **需搭配 BakaSU + SUSFS + MetaModule Hybrid Mount（VFS）**：
  - 既没有 `/data/adb/ksu/bin/ksu_susfs` 也没有 SUSFS LKM 标记时安装器会中止；
  - 必须安装 Hybrid Mount 且通过 `hybrid-mount vfs-doctor` 检查；安装器会用
    `default_mode = "vfs"` 写入 `/data/adb/hybrid-mount/config.toml`；
  - 集成内核时建议选择 BakaSU 的 **`main`** 分支，以获得最大兼容性支持；
- 同时支持 **`arm64-v8a`**（64 位 ARM）与 **`armeabi-v7a`**（32 位 ARM）。
  安装器按 `$ARCH` 选择对应资源：`arm` 使用 `local/bin/curl_arm`、`local/bin/jq_arm`、
  `local/bin/yq_arm`、`local/bin/rename_symbol_arm`、`local/bin/patch_osversion_arm`，`arm64`
  使用对应的 `*_arm64` 二进制；外部二进制来源与校验值见
  [modules/local/README.zh-CN.md](modules/local/README.zh-CN.md)，C++ 工具由
  `assembleRelease` 从 `modules/local/src/*.cpp` 构建；
- 要求 **Android 15（API 35）及以上**；理论上支持 LineageOS 23.2 及以上版本；
  测试通过：OnePlus 8T，LineageOS 24（Android 17）；
- **安装器会修改系统文件并配置 VFS**：
  - 把 `pm`/`service` wrapper 安装到模块的 `system/bin`，并把当前
    `/system/bin/service` 备份为 `service.orig`；
  - 安装时扫描 `/product`、`/system`、`/system_ext`、`/vendor`、`/odm`
    下所有 `build.prop`：`userdebug` 改为 `user`，`ro.product.*.model`
    归一到当前机型，`*.build.fingerprint` 重建为
    `<brand>/<name>/<device>:<release>/<id>/<incremental>:user/release-keys`
    （设备名取自 `getprop ro.product.device`），重写每个 `build.prop` 中的
    `ro.build.description`，并修正 `/vendor/build.prop` 的安全补丁日期；
  - 使用内置 C++ `rename_symbol` 工具先把 `libstagefright.so` 改写输出到临时
    暂存目录；只有返回成功、输出非空且不再包含目标符号的副本才会移入模块
    安装目录，APEX 副本随后由 `post-mount.sh` 通过 Hybrid Mount VFS 规则注册；
  - 成功改写的库会从 `boot-completed.sh` 的 SUSFS 路径列表中移除，保持可见；
    如果改写失败，则保留该库的 SUSFS path-loop 回退；
  - 如果存在 `/data/adb/modules/tricky_store/classes.dex`，安装器会用内置
    C++ `patch_osversion` 工具原地把 TEESimulator-RS 的 Tag 705
    `osVersion` 回退值改为 `<Android 大版本>0000`（保留 `classes.dex.orig`
    备份）；
  - 禁用 `org.lineageos.jelly`；
- 安装模块后如果模块挂载或 `/system/bin/service` / `/system/bin/pm` 路径仍暴露，
  需要安装元模块（MetaModule）：
  <https://kernelsu.org/guide/metamodule.html>；
- 一加欧版机型请安装官方“软件商店”，否则部分应用的特征检查会命中：
  <https://www.oppomobile.com/m/store.html>；
- **部分软件无法打开**：请改用这个 Zygisk Next 版本
  <https://t.me/c/2022002916/124739>
  （新版 Zygisk 注入实现在 360 加壳应用上存在自旋问题），并按
  「Zygisk Next 重要配置」设置管理器；

## 演示

本项目隐藏效果演示视频：<https://b23.tv/437BHCi>

<p align="center"><sub>点击任意截图可查看完整大图。</sub></p>

<table align="center">
  <tr>
    <td align="center">
      <a href="images/detector-native.png"><img src="images/detector-native.png" width="220" alt="Native Detector：环境正常"></a>
      <br><sub>Native Detector</sub>
    </td>
    <td align="center">
      <a href="images/detector-duck.png"><img src="images/detector-duck.png" width="220" alt="Duck Detector：无高危项"></a>
      <br><sub>Duck Detector</sub>
    </td>
    <td align="center">
      <a href="images/detector-chunqiu.png"><img src="images/detector-chunqiu.png" width="220" alt="春秋 Native Check：TEE 检测结果"></a>
      <br><sub>春秋 Native Check</sub>
    </td>
  </tr>
  <tr>
    <td align="center">
      <a href="images/detector-maple.png"><img src="images/detector-maple.png" width="220" alt="Maple 检测：278 项检查，2 项危险、2 项可疑"></a>
      <br><sub>Maple 检测</sub>
    </td>
    <td align="center">
      <a href="images/trebuchet-1.png"><img src="images/trebuchet-1.png" width="220" alt="Trebuchet 分屏测试 1"></a>
      <br><sub>Trebuchet 分屏 1</sub>
    </td>
    <td align="center">
      <a href="images/trebuchet-2.png"><img src="images/trebuchet-2.png" width="220" alt="Trebuchet 分屏测试 2"></a>
      <br><sub>Trebuchet 分屏 2</sub>
    </td>
  </tr>
  <tr>
    <td align="center">
      <a href="images/detector-nativetest-plusplus.png"><img src="images/detector-nativetest-plusplus.png" width="220" alt="Native Test ++：无检测结果"></a>
      <br><sub>Native Test ++</sub>
    </td>
  </tr>
</table>

以上为测试用 OnePlus 8T 上收集的检测器与分屏截图。部分检测器仍会报告 TEE 或
root 相关异常，这些截图作为测试记录保留，并不表示所有检测器都通过。

## 与 SUSFS 搭配（重要）

模块只能改变“目标进程内能看到什么”。内核对外报告的内容——路径可见性、已经打开
的 fd、系统属性——依赖 BakaSU / KernelSU 内核上的 SUSFS，本项目内置配套胶水：

- `boot-completed.sh` 每次开机刷新 `system_packages`，并调用系统提供的
  `ksu_susfs` 把带 ROM 关键词的文件注册为 `add_sus_path_loop`、映射注册为
  `add_sus_map`，同时用 `resetprop` 删除或清洗含 `lineage` 的系统属性；SUSFS
  以内核模块（LKM，`/sys/module/susfs_guard_lkm`）方式提供时，
  `add_sus_path*` 与 `add_sus_map` 改为写入 `/proc/susfs_path` 与
  `/proc/susfs_map`；
- 同时隐藏模块自身的 `zygisk/arm64-v8a.so`、`zygisk/armeabi-v7a.so` 与
  Zygisk 库，使其从应用 `/proc/self/maps` 中消失；
- 从 zygote 继承的 fd 的 readlink 目标（`/proc/<pid>/fd/*`）需要
  `scripts/kernel_patch/add_sus_lineage_hide.sh` 打的内核补丁；SUSFS 单独不会改写它。

## Zygisk Next 重要配置（否则部分应用会闪退）

<p align="center">
  <img src="images/zygisk-next-settings.png" width="320" alt="Zygisk Next 设置：Denylist Policy 为 Unmount Only、Use anonymous memory 关闭、Use Zygisk Next linker 开启">
</p>

Zygisk Next 管理器里请按上图设置，否则部分应用（尤其是 360 加壳应用）会在启动时闪退：

- **Denylist Policy** 选 `Unmount Only`，不要用 `Enforce DenyList`；
- **Use anonymous memory** 关闭；
- **Use Zygisk Next linker** 开启。

模块通过 `FORCE_DENYLIST_UNMOUNT` 在应用进程内卸载挂载点，这三项设置需要与之配合。
Zygisk Next 版本选择见上方“兼容性”一节。

## 隐藏通道总览

| 通道 | 机制 |
| --- | --- |
| ServiceManager 服务 | `BinderProxy.transactNative` JNI hook；枚举/调试回复在 Parcel 层过滤；应用发起的直接 lookup 在私有请求副本中等长改写。关键词：`lineage`，精确匹配 `profile` |
| 资源包 | AssetManager 名称/ID 查询把 `lineageos.platform`（资源包 id `0x3f`）按不存在处理 |
| 系统 feature | 改写 `hasSystemFeature` 请求；`Parcel` 读取侧把 9 个 `org.lineageos.*` 名称（含 `org.lineageos.accessories`）替换为等长 `_` 占位串 |
| 受保护广播 | 复制外发 `IActivityManager` 广播请求并等长替换 10 个 lineage Action 为 `_` |
| 反射常量 | `AssetManager.LINEAGE_APK_PATH` 从 `getDeclaredField`/`getField`/`getDeclaredFields` 系列中移除（仅对 `AssetManager` 生效） |
| `Build.HARDWARE` | 当 `config.json` 的 `build_hardware` 非空时，被注入的应用进程会把 `android.os.Build.HARDWARE` 覆盖为该值 |

所有进程内通道都**常开**、只作用于被注入的应用进程、保持长度不变，且不写 Binder
回复缓冲区。

## 注入范围与配置

模块在满足以下条件时注入一个进程：

1. uid 属于应用范围（`>= 10000`）；
2. 其包名不在系统包清单中，也不在 `config.json` 的排除列表中。

系统应用列表与用户排除项保存在模块根目录的 `config.json`：

- `system_packages`：由 `customize.sh` 从 `pm list packages -s` 生成，并在每次
  开机时由 `boot-completed.sh` 自动刷新；列表中的包视为系统应用；
- `exclude_packages`：额外排除、不注入的三方应用包名；
- `build_hardware`：可选的 `Build.HARDWARE` 覆盖值，作用于被注入的应用进程
  （留空保持原值）；
- `susfs_find_roots`、`susfs_find_patterns`、`susfs_hide_paths`：供
  `boot-completed.sh` 使用的 SUSFS 路径扫描与隐藏配置。

如果 `config.json` 缺失、无效或 `system_packages` 为空，则使用硬编码回退保护，
覆盖 SystemUI、Settings、权限控制器、核心 providers、核心服务与
`org.lineageos.*` 应用。`FORCE_DENYLIST_UNMOUNT` 始终开启。

模块内置 WebUI（`webroot/index.html`），底部提供四个标签页：

- **概览**：系统信息、安装结果与运行时实现状态、5 个 Zygisk Hidden 通道以及
  SUSFS 信息；
- **配置**：以约三行高度可滚动的列表勾选排除注册钩子的三方应用，勾选后立即
  保存 `exclude_packages`（重启目标应用生效）；提供 `Build.HARDWARE` 覆盖输入框；
  下方编辑 SUSFS 路径扫描根目录、通配符与隐藏路径，两张卡片右上角的圆形保存
  按钮会保存配置并立即调用 `boot-completed.sh --susfs-only` 重新注册隐藏；
- **日志**：自动复查 `boot-completed.sh` 开机规则并显示逐项结果，同时实时累积
  显示 `lineage_hide` logcat 日志；
- **主题**：完整的 Material 主题调整（跟随系统/浅色/深色、系统 Monet/自定义
  种子颜色、对比度、圆角缩放与调色板预览）。

`system_packages` 由开机脚本自动刷新，WebUI 不管理该系统应用列表。WebUI 会识别
系统语言：中文环境显示中文，非中文环境统一显示英文。运行时 `jq` 会直接安装到
模块目录中，供 `boot-completed.sh` 与 WebUI 相关功能使用。

## 安装与启动集成

持久化的系统文件修改在安装阶段（`customize.sh`）完成：校验 SUSFS / Hybrid Mount
VFS 与内核配置项、检查更新、卸载旧挂载规则、释放 wrapper / 工具 / Zygisk 库、
备份 `/system/bin/service` 为 `service.orig`、改写
`libstagefright.so`、把模块的 Hybrid Mount 挂载模式设置为 `vfs`、修正
`/product`、`/system`、`/system_ext`、`/vendor`、`/odm` 下的 `build.prop`、
可选修补 Tricky Store 的 `classes.dex`、安装 `config.json` / WebUI 资源与运行
时 `jq`、禁用 `org.lineageos.jelly`。开机后由 `boot-completed.sh` 刷新
`system_packages` 并处理运行时状态：

1. 覆盖 `pm`：模块内置 `system/bin/pm`，把调用转给 `cmd package`；对应用
   进程（uid ≥ 10000）的输出做大小写不敏感的等长 `lineage` → `_______`
   下划线改写；
2. 覆盖 `service`：模块内置 `system/bin/service`。OnePlus 8T
   （`ro.product.model=KB2000`）上，应用调用 `service list` 会得到固定的
   392 项列表；其他调用转给原始 service 二进制（`service.orig`）并做同样的
   等长 `_______` 下划线改写。其余机型上所有应用调用都会经过代理和改写；
3. 等待 CE 存储（`sys.user.0.ce_available`），并同步运行时属性伪装：
   `ro.boot.flash.locked=1`、`ro.boot.verifiedbootstate=green`、
   `ro.boot.vbmeta.device_state=locked`、`ro.boot.vbmeta.avb_version=1.4`、
   `ro.boot.vbmeta.hash_alg=sha256`、`ro.boot.vbmeta.size=4096`、
   `ro.debuggable=0`、`ro.force.debuggable=0`、`ro.secure=1`、
   `ro.adb.secure=1`、`ro.build.type=user`、`ro.build.tags=release-keys`、
   `ro.config.ringtone=unknown`，将 `init.svc.adb_root` 清空（设为空字符串），
   并把包含 `recovery` 的 `ro.bootmode` 改写为 `unknown`；
4. 删除名称含 `lineage`/`Lineage` 的运行时系统属性，并从属性值中移除
   `lineage`/`lineage_` 片段；
5. 开启 SUSFS 注册：遍历 `/data/resource-cache`、`/system`、`/system_ext`、
   `/vendor`、`/product*` 中带 `*lineage*` 和 `*gapps*` 的条目，交给
   `ksu_susfs add_sus_path_loop`（普通文件同时 `add_sus_map`）；随后追加注册
   `addon.d`、LineageOS 更新目录、SELinux 策略文件、`sqlite3`、
   `/data/storage_area`、`/data/ssh`、模块自身 native 库、Zygisk 库以及未被
   成功改写的 `libstagefright.so` 路径；LKM 模式写入 `/proc/susfs_path` 与
   `/proc/susfs_map`。成功改写符号的 `/system/lib64`、`/system/lib` 与对应 APEX
   `libstagefright.so` 会被安装器从该列表中移除，保持可见：隐藏核心流媒体库会
   破坏流媒体播放，并可能导致 Termux:X11 等应用不可用；
6. `post-mount.sh` 对模块 `apex/` 目录下的所有改写文件调用
   `/data/adb/metamodule/hybrid-mount vfs rule add` 注册 VFS 规则。

SUSFS 以内核模块（LKM）方式提供时，path/map 注册改用 `/proc/susfs_path`
与 `/proc/susfs_map`。

> **注意：** 直接改写 `build.prop` 在安装阶段进行，要求当时 system 分区已解锁
> （可读写）。如果分区无法重挂为可写，安装阶段会跳过这些文件改写；
> `boot-completed.sh` 仍会执行上面列出的固定运行时属性伪装和 lineage 属性清理，
> 而 `build.prop` 中的机型、指纹和安全补丁日期需要安装阶段改写才能生效。

`pm` 与 service 的 wrapper 只对应用进程（uid ≥ 10000）去特征，root/shell 仍得到
原始输出。开机步骤可重复执行，安装器也可安全地重复运行。与进程内钩子不同，
属性改写和 SUSFS 注册是全局生效的。

## 内核侧路径隐藏

`scripts/kernel_patch/add_sus_lineage_hide.sh` 会把 procfs 侧的补丁打到任意内核
源码树：开启 `CONFIG_KSU_SUSFS` 时跟随 SUSFS 的可见性判定，只对 KernelSU 标记为
已卸载模块的应用进程（未授予 root 且开启“卸载模块”的应用及隔离进程）生效，并排除
`set_sus_path_uid_filter` 选中的应用；关闭 SUSFS 时回退为 uid ≥ 10000。这些进程
读取 `/proc/<pid>/fd/*`、`map_files/*`、`maps`、`smaps`、`numa_maps` 时，输出的
路径字符串不再包含 LineageOS 关键词。脚本按函数语义定位（不依赖行号）、幂等，
兼容带 vendor/SUSFS 改动的树。它会在 KernelSU Kconfig 中添加
`CONFIG_KSU_SUSFS_LINEAGE_HIDE`（默认 y）：

```bash
scripts/kernel_patch/add_sus_lineage_hide.sh /path/to/kernel          # 应用
scripts/kernel_patch/add_sus_lineage_hide.sh --check /path/to/kernel  # 仅报告状态
scripts/kernel_patch/add_sus_lineage_hide.sh --revert /path/to/kernel # 撤销
```

脚本写入 `include/linux/lineage_hide.h`，修改 `fs/proc/base.c` 的
`do_proc_readlink()` 与 `fs/seq_file.c` 的 `seq_file_path()`，修改过的文件备份
为 `*.lineage_hide.bak`。`lineage`（大小写不敏感）会变为等长 `_______` 下划线。它还会把
`scripts/setlocalversion` 里的 `-dirty` 后缀置空，避免本地修改状态通过
`uname -r` 暴露。应用后需重新编译并刷入内核；补丁只改显示字符串，不影响
文件访问与资源加载。

## KernelSU SELinux 状态加固

`scripts/kernel_patch/selinux_hide_expand.sh` 加固 KernelSU 的 `selinux_hide`
特性：该特性代替当前（被 KernelSU 修改过的）策略，用开机时留存的策略副本来回答
应用的 selinuxfs 查询。在特性开启（`CONFIG_KSU_SELINUX_HIDE_EXPAND`）的前提下，
脚本在 `kernel/feature/selinux_hide/selinux_hide_auto.c` 中增加守卫，使这些回退
路径对应用进程（uid ≥ 10000）直接返回 `-EINVAL`，不再验证被拦截的特权上下文：

- `my_write_context()`（`/sys/fs/selinux/context`）拒绝被拦截的特权上下文；
- `my_write_access()`（`/sys/fs/selinux/access`）拒绝 `u:r:shell:s0` +
  `u:r:su:s0`、`u:r:fsck_untrusted:s0` 及被拦截上下文；
- `ksu_handle_selinux_setprocattr()`（`/proc/self/attr/current`）拒绝被拦截上下文；
- `ksu_handle_selinux_inode_setxattr()` 在上下文转换前拒绝被拦截上下文，覆盖
  App Zygote 经 `NETLINK_SELINUX` socket 发起的 `security.selinux` setxattr 探针。

被拦截上下文包括 `ksu`/`ksu_file`、`magisk`/`magisk_file`、`lsposed_file`、
`droidspacesd`、`msd_app`/`msd_daemon`、`xposed_data`/`xposed_file`、`adbroot`、
`zygisk_file`、`yukizygisk_file`、`kp`。环境检测应用常借这些探针确认净化后的策略
背后是否藏着 `su`、`adbroot`、root 隐藏框架等特权域；拒绝后无论内核实际运行哪份
策略，探针都无法得到肯定结果。root/shell 进程（uid < 10000）不受影响。

脚本应用一份固定的上下文补丁，同时去掉 KSU commit SHA 的 `-dirty` 后缀，并且
幂等：重复应用会提示 “already applied”，并保留 `--check`/`--revert` 供自动化
使用：

```bash
scripts/kernel_patch/selinux_hide_expand.sh /path/to/kernel          # 应用
scripts/kernel_patch/selinux_hide_expand.sh --check /path/to/kernel  # 仅报告状态
scripts/kernel_patch/selinux_hide_expand.sh --revert /path/to/kernel # 撤销
```

`<tree>` 为内核源码根目录（KernelSU 克隆在 `KernelSU/` 并软链为
`drivers/kernelsu`）或 KernelSU 仓库根目录。修改过的文件备份为
`*.selinux_hide.bak`；应用后需重新编译并刷入内核。

## 构建与发布

安装 Gradle 8.11.1、JDK 17 与 Android SDK/NDK；仓库内的 `gradlew` 使用 `PATH`
上的 Gradle。

```sh
./gradlew :modules:assembleRelease
sh scripts/package.sh
```

`assembleRelease` 从 `modules/zygisk/main/cpp`（manifest 位于
`modules/zygisk/main/AndroidManifest.xml`）为 `arm64-v8a` 与 `armeabi-v7a` 构建
Zygisk 库。`package.sh` 会把整个 `modules/` 目录，连同打包时从仓库根目录带入的
`LICENSE`、`README.md`、`README.zh-CN.md`、`changelog.md` 与 `scripts/`，以及
构建出的 `zygisk/arm64-v8a.so`、`zygisk/armeabi-v7a.so` 以及 C++ 工具
`local/bin/rename_symbol_{arm,arm64}`、`local/bin/patch_osversion_{arm,arm64}` 一起打包进 ZIP，
排除 `build.gradle.kts`、生成的构建目录（`build/`、`.cxx/`、`.gradle/`）以及仅用于
开发的源码/脚本 `modules/local/src/rename_symbol.cpp`、`modules/local/src/patch_osversion.cpp`、
`scripts/package.sh` 与 `scripts/verify_stealth.sh`。ZIP 中每个文件都会附带同名
`<file>.sha256`（64 位 SHA-256 十六进制摘要，无换行）；`customize.sh` 在安装时
从 ZIP 中取出对应校验文件并用 `sha256sum` 逐项校验，缺失或校验失败会中止安装。
随附二进制来源与校验值见 [modules/local/README.zh-CN.md](modules/local/README.zh-CN.md)。

`v*` 标签由 GitHub Actions 构建，发布 `Lineage_Hide.zip` 并把根目录
`update.json` 同步到 `main`，因此 Magisk/KernelSU 管理器可以从 Release 检查更新。

## 分阶段验证

1. **模块加载**：三方应用启动后通过 root 查看 logcat（tag `lineage_hide`）应出现
   `enabled uid=<uid> process=<进程名>`（hook 日志经 root companion 输出到
   logcat，不写入模块目录）；系统应用（Settings、SystemUI、`org.lineageos.*`）
   不应出现该行；
2. **ServiceManager**：三方应用内枚举服务列表不应出现关键词服务；
   Settings 等系统应用仍能看到；
3. **资源包**：三方应用内
   `getIdentifier("config_enableLiveDisplay", "bool", "lineageos.platform")`
   返回 `0`；系统应用仍返回真实 ID；
4. **feature**：三方应用内
   `hasSystemFeature("org.lineageos.livedisplay")` 与
   `hasSystemFeature("org.lineageos.accessories")` 均为 `false`，
   `getSystemAvailableFeatures()` 无真实 `org.lineageos.*` 名称；
5. **广播**：三方应用发送
   `lineageos.intent.action.REFRESH_PREFERENCE` 不抛异常，对端收到的广播 action
   已被等长替换（不会命中 `lineageos.*` 特征）；
6. **反射常量**：三方应用内
   `AssetManager.class.getDeclaredField("LINEAGE_APK_PATH")` 抛
   `NoSuchFieldException`；系统应用仍可见；
7. **SUSFS 注册**：`ksu_susfs` 的注册结果可在管理器/SUSFS 状态中查看；
   应用 `/proc/self/maps` 不应出现模块 `.so` 与 lineage 路径；
8. **内核补丁**：应用 `/proc/self/fd/*` 的 readlink 目标含关键词时显示为
   等长下划线（`_______`）；root 进程不受影响；
9. **服务列表**：三方应用内 `service list` 不应出现 `lineage` 服务名（子串
   会变为 `_______`；OnePlus 8T 上返回 392 项静态列表）；root/shell 仍为原始
   输出；
10. **pm 命令**：应用内 `pm list packages` 输出不含 `lineage`（显示为等长
    `_______` 下划线）；root/shell 中仍为原始输出；
11. **Bootloader 属性**：`getprop ro.boot.flash.locked` 为 `1`，
    `ro.boot.verifiedbootstate` 为 `green`，`ro.boot.vbmeta.device_state`
    为 `locked`，`ro.boot.vbmeta.avb_version` 为 `1.4`，
    `ro.boot.vbmeta.hash_alg` 为 `sha256`，`ro.boot.vbmeta.size` 为 `4096`，
    `ro.build.type` 为 `user`，`ro.build.tags` 为 `release-keys`，
    `ro.debuggable` 为 `0`，`ro.force.debuggable` 为 `0`，`ro.secure` 为 `1`，
    `ro.adb.secure` 为 `1`，`ro.config.ringtone` 为 `unknown`，
    `init.svc.adb_root` 为空，`ro.bootmode` 不应包含 `recovery`；
    `getprop ro.build.fingerprint` 仍应包含 `:user/`，不能变成裸 `user`；
    `ro.build.flavor` 不应被截断为 `user`；
12. **libstagefright 符号**：成功改写后，`/system/lib64/libstagefright.so` 与
    `/system/lib/libstagefright.so`（以及存在时的 `/apex/com.android.media/lib64`
    或 `/apex/com.android.media/lib` 副本）中不再导出
    `_ZN7android15ANetworkSession10threadLoopEv`，同时流媒体播放与库的其余功能
    正常；改写失败时保留原库的 SUSFS 路径隐藏回退；
13. **Tricky Store**：如安装了 Tricky Store，`classes.dex` 中不再包含
    `160000` 回退值，Tag 705 `osVersion` 返回 `<Android 大版本>0000`
    （补丁保留 `classes.dex.orig`）；
14. **KSU 特权探针**：开启 `selinux_hide` 后，应用内经
    `/sys/fs/selinux/context`、`/sys/fs/selinux/access`、setprocattr 或
    App Zygote `NETLINK_SELINUX` socket 的 `security.selinux` setxattr 探测
    `u:r:adbroot:s0`、`u:r:su:s0`、`u:r:magisk:s0`、`u:r:ksu:s0` 等被拦截
    上下文均返回 `EINVAL`；root/shell 进程不受影响；
15. **抖音**：抖音可正常启动并通过环境检测（见上方演示截图）；
16. **Build.HARDWARE**：当 `config.json` 的 `build_hardware` 非空时，重启后的
    三方应用读取 `android.os.Build.HARDWARE` 返回配置值；留空保持原值。

## 设计约束与经验

- **不要写 Binder 回复 Parcel。** 回复可能是指向 binder 缓冲区的 data-reference；
  早期实现在回复里原地改写导致多应用 `Parcel::writeInt32` SIGSEGV。现在 feature
  枚举在读取侧替换，广播/服务改写私有请求副本；
- **不要 close 资源系统持有的 fd。** 从 zygote 继承的 overlay/platform-res fd 归
  `ZipArchive` 所有，外部 `close()` 触发 fdsan 直接 SIGABRT；这类 fd 的路径暴露
  由内核补丁负责；
- **更新模块必须重启。** zygote 常驻映射模块 `.so`，热替换正在映射的文件会让
  新旧页混用并导致 zygote 崩溃；
- **native 边界。** 进程内钩子只覆盖 Java/框架路径；native 直读 libc 的扫描、纯
  native Binder 调用、`PendingIntent` 代发广播不在覆盖内，需要 SUSFS 与内核补丁
  补齐；
- **隐藏本身要尽量小。** 每多一个钩子就多一份可观测面；已移除对 native 无效的
  list0/readlink 钩子，只保留确有作用的通道；
- **不要跨 `preAppSpecialize` 保留 companion socket。** Zygisk Next 1.3.4+ 会把
  `connectCompanion()` 返回后未在回调结束前关闭的 fd 判为模块 FD 泄漏，在
  `zygisksu` 状态中标记 `module(s) with issue` 并自动关闭该 fd。模块因此在
  `preAppSpecialize` 结束前调用 `log_detach()` 关闭日志 socket，日志只记录该回调
  期间发生的 hook 安装信息；`postAppSpecialize` 之后的运行时日志不会记录；
- **改写 `libstagefright.so` 而不是隐藏它。** 安装器使用内置 C++ `rename_symbol`
  工具（源码 `modules/local/src/rename_symbol.cpp`）原地等长重命名检测特征符号（保持 ELF
  布局不变，同步更新 GNU/SysV 哈希表与 bloom filter，替换名每次安装由
  `/dev/urandom` 随机生成，保留权限、xattr 与时间戳，未匹配到目标符号时不覆盖
  原库），并覆盖
  64 位与 32 位的 system 和 APEX 副本；`post-mount.sh` 通过 Hybrid Mount VFS
  规则接管 APEX 副本。库对应用和 SUSFS 保持可见，避免隐藏导致的流媒体与
  Termux:X11 故障；改写失败时保留原始的 SUSFS path-loop 回退；
- **Hybrid Mount VFS 是硬性前置。** 安装器用 `hybrid-mount vfs-doctor` 检查可用性，
  释放前卸载旧模块挂载与规则，并用内置 `yq` 在模块规则中写入
  `default_mode = "vfs"`；
- **OnePlus 8T 服务列表是静态快照。** ROM 更新改变服务集合后，需要重新生成
  wrapper 才能同步。
- **`service.orig` 是兼容性取舍。** wrapper 以应用 uid 运行，因此必须以同一个
  uid 执行原始二进制，无法对该 uid 隐藏这个备份；知道路径的检测器可以直接
  调用它。静态 `service list` 路径与输出清洗覆盖常规探针，原始路径只应视为
  残余暴露，而不是秘密。
- **内置工具离线可用。** `curl`、`jq`、`yq` 以及 C++ 构建工具
  （`rename_symbol`、`patch_osversion`）随模块 ZIP 同时分发 `_arm` / `_arm64`
  两套资源，安装器按 `$ARCH` 选择对应组合，安装与打补丁不依赖设备端工具；
  外部二进制来源与校验值记录在 `modules/local/README.zh-CN.md`。
- **未打内核补丁时**，native 扫描器仍可能从应用进程观察到 ROM 文件、映射与属性。

## 目录结构

```
modules/                     Magisk/KernelSU 模块源码
  module.prop                模块标识（id=lineage_hide）
  config.json                安装器/开机脚本/WebUI 管理的配置（包列表、build_hardware、SUSFS 数组）
  webroot/index.html         模块 WebUI（概览/配置/日志/主题标签页）
  build.gradle.kts           Gradle 构建；指向 zygisk/main/cpp
  customize.sh               安装脚本（校验、VFS 配置、wrapper、build.prop、暂存 stagefright、Tricky Store）
  post-mount.sh              挂载后脚本：通过 Hybrid Mount VFS 注册改写成功的 APEX 副本
  boot-completed.sh          启动完成阶段：刷新 system_packages、属性伪装、ksu_susfs path/map 注册
  system/bin/pm              pm wrapper（应用输出去特征）
  system/bin/service         service wrapper（OnePlus 8T 静态列表 + 输出去特征）
  local/README.md            辅助二进制来源与校验值（英文）
  local/README.zh-CN.md      辅助二进制来源与校验值（中文）
  local/bin/{curl,jq,yq}_{arm,arm64}  安装器使用的 ARM / ARM64 外部辅助二进制
  local/src/
    rename_symbol.cpp        安装时 ELF 符号改写工具的 C++ 源码（构建为 local/bin/rename_symbol_{arm,arm64}）
    patch_osversion.cpp      Tricky Store classes.dex osVersion 补丁的 C++ 源码（构建为 local/bin/patch_osversion_{arm,arm64}）
  zygisk/main/
    AndroidManifest.xml      Gradle 模块使用的 manifest
    cpp/                     Zygisk native 代码
      entry.cpp              注入判定（uid + config.json 包列表）与 specialization 入口
      config.{h,cpp}         解析包列表与 build_hardware 的轻量 config.json 解析器
      build_hook.{h,cpp}     对被注入应用覆盖 Build.HARDWARE 的可选钩子
      binder_hook.{h,cpp}    ServiceManager BinderProxy JNI 钩子与过滤
      service_filter.{h,cpp} 服务名匹配
      service_cache.{h,cpp}  sCache 清理
      resource_hook.{h,cpp}  资源包隐藏
      feature_filter.{h,cpp} 系统 feature
      broadcast_filter.{h,cpp} 受保护广播
      reflection_filter.{h,cpp} LINEAGE_APK_PATH 反射
      log.{h,cpp}            日志（经 root companion 输出到 logcat，tag 为 lineage_hide）
scripts/
  package.sh                 打包 Lineage_Hide.zip（仅开发用，不打包进 ZIP）
  verify_stealth.sh          ELF 符号与 /proc maps 辅助验证（仅开发用，不打包进 ZIP）
  kernel_patch/
    add_sus_lineage_hide.sh  内核 procfs 路径与 -dirty 后缀清理补丁
    selinux_hide_expand.sh   KernelSU selinux_hide 特权上下文与 setxattr 探针防护
images/                      README 截图（演示、测试结果）
```

## 许可证

Copyright (C) 2026 GitHub@3515615107。

本项目以 GNU General Public License v3.0 发布，详见 [LICENSE](LICENSE)。
