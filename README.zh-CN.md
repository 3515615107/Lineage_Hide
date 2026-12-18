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
- [注入范围（无配置）](#注入范围无配置)
- [启动集成（service.sh）](#启动集成servicesh)
- [内核侧路径隐藏](#内核侧路径隐藏)
- [KernelSU SELinux 状态加固](#kernelsu-selinux-状态加固)
- [构建与发布](#构建与发布)
- [分阶段验证](#分阶段验证)
- [设计约束与经验](#设计约束与经验)
- [目录结构](#目录结构)
- [许可证](#许可证)

## 安装

1. 使用 **BakaSU**，在其模块管理器中刷入 `Lineage_Hide.zip` 并重启设备；
2. 需要可用的 Zygisk 实现（BakaSU / KernelSU 上为 Zygisk Next），并按下文
   「Zygisk Next 重要配置」设置三项开关；
3. 完整隐藏还需要内核侧 SUSFS 与可选的内核补丁；集成内核时建议选择
   BakaSU 的 **`main`** 分支，以获得最大兼容性支持，见下文；
4. 更新模块后必须重启；版本变更见 [changelog.md](changelog.md)。

## 兼容性

- **需搭配 BakaSU 使用**：集成内核时建议选择 BakaSU 的 **`main`** 分支，
  以获得最大兼容性支持；
- 同时支持 **`arm64-v8a`**（64 位 ARM）与 **`armeabi-v7a`**（32 位 ARM）；
- 理论上支持 LineageOS 23.2 及以上版本；
- 测试通过：OnePlus 8T，LineageOS 24（Android 17）；
- **本模块会修改 `/system`**：会在 `/system/bin` 下安装 `pm`/`service`
  wrapper，在安装时改写 `/system/build.prop`（以及 `/product/etc`、
  `/system_ext/etc`、`/system/system_dlkm/etc`）中的 `userdebug`，并覆盖
  `/system/lib64/libstagefright.so`、`/system/lib/libstagefright.so` 与（若存在）
  `/apex/com.android.media/lib64/libstagefright.so`、
  `/apex/com.android.media/lib/libstagefright.so` 的符号改写副本；
  `post-mount.sh` 会在挂载后通过 Hybrid Mount 的 VFS 规则或 init 挂载命名空间
  bind mount 接管 APEX 副本。使用 Hybrid Mount（`meta-hybrid_mount`）时，
  挂载模式建议选择 **VFS**。安装器在检测到 Hybrid Mount 时会调用其
  `runtime unload/load`，否则在私有挂载命名空间中读取当前系统真实的
  `/system/bin/service`，不会卸载真实命名空间中 `/system/bin` 下的挂载点，因此 Magisk 与
  meta-overlayfs 环境仍可安装；
- 设备相关的属性 / `build.prop` 示例见
  [docs/attribute_fixed.md](docs/attribute_fixed.md)；
- 安装模块后如果暴露 `/system/bin/service` 或 `/system/bin/pm` 挂载点，需要
  安装元模块（MetaModule）：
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

- `service.sh` 每次开机调用系统提供的 `ksu_susfs`：
  - 开启 `hide_sus_mnts_for_non_su_procs` 与 `enable_avc_log_spoofing`；
  - 把带 ROM 关键词的文件注册为 `add_sus_path_loop`，使目录列表与路径查询对应用不可见；
  - 把文件映射与 idmap 注册为 `add_sus_map`，使其从应用 `/proc/self/maps` 中消失；
  - 用 `resetprop` 删除或清洗含 `lineage` 的系统属性；
  - 隐藏模块自身的 `zygisk/arm64-v8a.so`、`zygisk/armeabi-v7a.so` 与 Zygisk 库；
- 从 zygote 继承的 fd 的 readlink 目标（`/proc/<pid>/fd/*`）需要
  `scripts/patch/add_sus_lineage_hide.sh` 打的内核补丁；SUSFS 单独不会改写它。

没有 SUSFS 时，模块仍能隐藏下面五类进程内信号，但 native 文件/属性扫描仍可能
识别出 ROM。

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
| ServiceManager 服务 | `BinderProxy.transactNative` JNI hook；枚举/调试回复在 Parcel 层过滤；应用发起的直接 lookup 在私有请求副本中等长改写。关键词：`lineage`、`crdroid`、`aospa`、`pixelexperience`、`omnirom`、`protonaosp`，精确匹配 `profile` |
| 资源包 | AssetManager 名称/ID 查询把 `lineageos.platform`（资源包 id `0x3f`）按不存在处理 |
| 系统 feature | 改写 `hasSystemFeature` 请求；`Parcel` 读取侧把 9 个 `org.lineageos.*` 名称（含 `org.lineageos.accessories`）替换为等长占位串 |
| 受保护广播 | 复制外发 `IActivityManager` 广播请求并等长替换 10 个 lineage Action |
| 反射常量 | `AssetManager.LINEAGE_APK_PATH` 从 `getDeclaredField`/`getField`/`getDeclaredFields` 系列中移除（仅对 `AssetManager` 生效） |

所有进程内通道都**常开**、只作用于被注入的应用进程、保持长度不变，且不写 Binder
回复缓冲区。

## 注入范围（无配置）

模块在满足以下条件时注入一个进程：

1. uid 属于应用范围（`>= 10000`）；
2. 其包名不在系统包清单中。

`service.sh` 每次开机会用 `pm list packages -s` 生成系统包清单
（`/data/adb/modules/lineage_hide/system_packages.txt`），因此**只有三方应用**
会被注入；清单生成前（刚安装后的首次开机）有一段硬编码回退保护，覆盖
SystemUI、Settings、权限控制器、核心 providers、核心服务与 `org.lineageos.*`
应用。`FORCE_DENYLIST_UNMOUNT` 始终开启。

如需放过某个三方应用，把它的包名临时加进 `system_packages.txt` 即可（下次开机会
被重新生成覆盖）。

## 启动集成（service.sh）

持久化的系统文件修改在安装阶段（`customize.sh`）完成：改写四个 `build.prop`
中的 `userdebug`，并生成符号改写后的 `libstagefright.so` 副本。下面列出的
late_start 开机脚本负责运行时状态。在 late_start service 阶段（开机动画结束后；
若动画未运行则等待立即返回），模块会：

1. 覆盖 `pm`：模块内置 `system/bin/pm`，把调用转给 `cmd package`；对应用
   进程（uid ≥ 10000）的输出做等长 `lineage` → `unknown`、
   `Lineage` → `Unknown`、`LINEAGE` → `UNKNOWN` 改写；
2. 覆盖 `service`：模块内置 `system/bin/service`。OnePlus 8T
   （`ro.product.model=KB2000`）上，应用调用 `service list` 会得到固定的
   392 项列表；其他调用转给原始 service 二进制并做同样的等长改写。其余机型
   上所有应用调用都会经过代理和改写。wrapper 作为普通模块文件安装，因此不再
   为它们重挂系统分区；安装器会把 wrapper 设置为标准的
   `0755 root:shell system_file` 元数据，并把当前原始 `service` 备份为同目录下的
   `service.orig`。当 `/system/bin/service` 被模块/叠加挂载覆盖时，安装器会在
   私有挂载命名空间中读取下层原始文件，不会在真实命名空间中卸载挂载点，因此
   OTA 后会使用新的原始文件，也不会沿用旧备份；
3. 清理安装阶段 `build.prop` 改写未覆盖到的运行时属性中残留的 `userdebug`；
4. 伪装 bootloader / verified boot 状态：`ro.boot.flash.locked=1`、
   `ro.boot.verifiedbootstate=green`、`ro.boot.vbmeta.device_state=locked`、
   `ro.boot.vbmeta.*`，以及 `ro.debuggable=0`、`ro.force.debuggable=0`、
   `ro.secure=1`、`ro.adb.secure=1`、`ro.build.type=user`、
   `ro.build.tags=release-keys`、recovery 状态的 `ro.bootmode` 与
   `init.svc.adb_root`，并把 `ro.config.ringtone` 改写为 `unknown`；
5. 删除名称含 `lineage`/`Lineage` 的系统属性，改写值中含这两种拼写的属性；
6. 禁用 `org.lineageos.jelly`，生成系统包清单（供注入范围判断使用）；
7. 开启 SUSFS 的 `hide_sus_mnts_for_non_su_procs` 与
   `enable_avc_log_spoofing`，然后遍历 `/data/resource-cache`、`/system`、
   `/vendor`、`/system_ext`、`/product` 中带 `*lineage*` 和 `*gapps*`
   的条目，交给 `ksu_susfs add_sus_path_loop`（普通文件同时 `add_sus_map`；
   旧版 SUSFS 自动回退到 `add_sus_path`）；
8. 追加注册：`addon.d`、LineageOS 更新目录、SELinux 策略文件、
   `sqlite3`、`/data/storage_area`、`/data/ssh`、模块自身 native 库与
   Zygisk 库。`/system/lib64/libstagefright.so` 与 `/system/lib/libstagefright.so`
   有意保持可见：隐藏这个核心流媒体库会破坏流媒体播放，并可能导致 Termux:X11
   等应用不可用；模块改为在安装阶段改写两份库内的检测特征符号。虽然新版 SUSFS
   提供 `sus_path_uid_filter`，模块仍选择对所有 UID 保持这些库可见，不依赖按
   UID 排除。

SUSFS 以内核模块（LKM）方式提供时，path/map 注册改用 `/proc/susfs_path`
与 `/proc/susfs_map`；模块 helper 会对 LKM 路径做递归展开。

> **注意：** 直接改写 `build.prop` 在安装阶段进行，要求当时 system 分区已解锁
> （可读写）。如果分区无法重挂为可写，第 3、4 步的运行时属性伪装仍能覆盖应用
> 读到的值。

`pm` 与 service 的 wrapper 只对应用进程（uid ≥ 10000）去特征，root/shell 仍得到
原始输出。wrapper 以模块 `system/bin` 文件安装，本身不再需要重挂系统分区。
安装器在安装过程中重挂对应分区并在完成后挂回只读；无法重挂时，运行时属性伪装
仍能覆盖应用读到的值。开机步骤可重复执行，安装器也可安全地重复运行。与进程内
钩子不同，属性改写和 SUSFS 注册是全局生效的。

## 内核侧路径隐藏

`scripts/patch/add_sus_lineage_hide.sh` 会把 procfs 侧的补丁打到任意内核源码树：开启
`CONFIG_KSU_SUSFS` 时跟随 SUSFS 的可见性判定，只对 KernelSU 标记为已卸载模块的应用
进程（未授予 root 且开启“卸载模块”的应用及隔离进程）生效，并排除
`set_sus_path_uid_filter` 选中的应用；关闭 SUSFS 时回退为 uid ≥ 10000。这些进程读取
`/proc/<pid>/fd/*`、`map_files/*`、`maps`、`smaps`、`numa_maps` 时，输出的路径
字符串不再包含 LineageOS 关键词。脚本按函数语义定位（不依赖行号）、幂等，兼容带
vendor/SUSFS 改动的树：

```bash
scripts/patch/add_sus_lineage_hide.sh /path/to/kernel          # 应用
scripts/patch/add_sus_lineage_hide.sh --check /path/to/kernel  # 仅报告状态
scripts/patch/add_sus_lineage_hide.sh --revert /path/to/kernel # 撤销
```

脚本写入 `include/linux/lineage_hide.h`，修改 `fs/proc/base.c` 的
`do_proc_readlink()` 与 `fs/seq_file.c` 的 `seq_file_path()`，修改过的文件备份
为 `*.lineage_hide.bak`。`lineage`/`Lineage` 会变为 `unknown`/`Unknown`。它还会把
`scripts/setlocalversion` 里的 `-dirty` 后缀置空，避免本地修改状态通过
`uname -r` 暴露。应用后需重新编译并刷入内核；补丁只改显示字符串，不影响
文件访问与资源加载。

## KernelSU SELinux 状态加固

`scripts/patch/selinux_hide_expand.sh` 加固 KernelSU 的 `selinux_hide` 特性：该特性
代替当前（被 KernelSU 修改过的）策略，用开机时留存的策略副本来回答应用的
selinuxfs 查询。在特性开启的前提下，脚本在
`kernel/feature/selinux_hide/selinux_hide_auto.c` 中增加守卫，使这些回退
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
scripts/patch/selinux_hide_expand.sh /path/to/kernel          # 应用
scripts/patch/selinux_hide_expand.sh --check /path/to/kernel  # 仅报告状态
scripts/patch/selinux_hide_expand.sh --revert /path/to/kernel # 撤销
```

`<tree>` 为内核源码根目录（KernelSU 克隆在 `KernelSU/` 并软链为
`drivers/kernelsu`）或 KernelSU 仓库根目录。修改过的文件备份为
`*.selinux_hide.bak`；应用后需重新编译并刷入内核。

## 构建与发布

安装 Gradle 8.11.1、JDK 17 与 Android SDK/NDK；仓库内的 `gradlew` 使用 `PATH`
上的 Gradle。

```bash
./gradlew :module:assembleRelease
bash scripts/package.sh
```

`assembleRelease` 会同时为 `arm64-v8a` 与 `armeabi-v7a` 构建 Zygisk 库及
`rename_symbol` 可执行文件；`package.sh` 将 `zygisk/arm64-v8a.so`、
`zygisk/armeabi-v7a.so`、64 位 `rename_symbol`、32 位 `rename_symbol32`、
`post-mount.sh` 与模块文件一起打包进 ZIP。

`v*` 标签由 GitHub Actions 构建，发布 `Lineage_Hide.zip` 并把根目录
`update.json` 同步到 `main`，因此 Magisk/KernelSU 管理器可以从 Release 检查更新。

## 分阶段验证

1. **模块加载**：三方应用启动后模块根目录的
   `/data/adb/modules/lineage_hide/lineage_hide.log` 应出现
   `enabled uid=<uid> process=<进程名>`（hook 日志只写入该文件，不进入
   logcat）；系统应用（Settings、SystemUI、`org.lineageos.*`）不应出现该行；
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
   等长改写（如 `unknown`）；root 进程不受影响；
9. **服务列表**：OnePlus 8T 上 `service list` 返回 392 项静态列表；其他机型
   不应出现含 `lineage` 的服务名；root/shell 仍为原始输出；
10. **pm 命令**：应用内 `pm list packages` 输出不含 `lineage`（显示为
    `unknown`）；root/shell 中仍为原始输出；
11. **Bootloader 属性**：`getprop ro.boot.flash.locked` 为 `1`，
    `ro.boot.verifiedbootstate` 为 `green`，`ro.boot.vbmeta.device_state`
    为 `locked`，`ro.build.type` 为 `user`，`ro.debuggable` 为 `0`，
    `ro.config.ringtone` 为 `unknown`；`getprop ro.build.fingerprint` 仍应
    包含 `:user/`，不能变成裸 `user`；`ro.build.flavor` 不应被截断为
    `user`；
12. **libstagefright 符号**：`/system/lib64/libstagefright.so` 与
    `/system/lib/libstagefright.so`（以及存在时的 `/apex/com.android.media/lib64`
    或 `/apex/com.android.media/lib` 副本）中不再导出
    `_ZN7android15ANetworkSession10threadLoopEv`，同时流媒体播放与库的其余功能
    正常；
13. **KSU 特权探针**：开启 `selinux_hide` 后，应用内经
    `/sys/fs/selinux/context`、`/sys/fs/selinux/access`、setprocattr 或
    App Zygote `NETLINK_SELINUX` socket 的 `security.selinux` setxattr 探测
    `u:r:adbroot:s0`、`u:r:su:s0`、`u:r:magisk:s0`、`u:r:ksu:s0` 等被拦截
    上下文均返回 `EINVAL`；root/shell 进程不受影响；
14. **抖音**：抖音可正常启动并通过环境检测（见上方演示截图）。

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
  期间发生的 hook 安装信息；`postAppSpecialize` 之后的运行时日志不会写入文件；
- **改写 `libstagefright.so` 而不是隐藏它。** 安装器用 `rename_symbol` /
  `rename_symbol32` 原地等长重命名检测特征符号（保持 ELF 布局不变，同步更新
  GNU/SysV 哈希表与 bloom filter，替换名每次安装由 `/dev/urandom` 随机生成，
  未匹配到目标符号时不覆盖原库），并覆盖 64 位与 32 位的 system 和 APEX 副本；
  `post-mount.sh` 通过 Hybrid Mount VFS 规则或 bind mount 接管 APEX 副本。库对
  应用和 SUSFS 保持可见，避免隐藏导致的流媒体与 Termux:X11 故障；
- **OnePlus 8T 服务列表是静态快照。** ROM 更新改变服务集合后，需要重新生成
  wrapper 才能同步。
- **`service.orig` 是兼容性取舍。** wrapper 以应用 uid 运行，因此必须以同一个
  uid 执行原始二进制，无法对该 uid 隐藏这个备份；知道路径的检测器可以直接
  调用它。静态 `service list` 路径与输出清洗覆盖常规探针，原始路径只应视为
  残余暴露，而不是秘密。

## 目录结构

```
module/                      Magisk/KernelSU 模块
  module.prop                模块标识（id=lineage_hide）
  service.sh                 开机：bootloader 属性伪装 + 系统包清单 + ksu_susfs 注册
  customize.sh               安装脚本（wrapper、build.prop 清理与 libstagefright 符号改写）
  post-mount.sh              挂载后脚本：VFS 规则/bind mount 接管 APEX libstagefright 副本
  system/bin/pm              pm wrapper（应用输出去特征）
  system/bin/service         service wrapper（OnePlus 8T 静态列表 + 输出去特征）
  src/rename_symbol.cpp      安装时 ELF 符号改写工具（兼容 GNU/SysV 哈希表）
  src/main/cpp/              Zygisk native 代码
    entry.cpp                注入判定（uid + 系统包清单）与 specialization 入口
    binder_hook.{h,cpp}      ServiceManager BinderProxy JNI 钩子与过滤
    service_filter.{h,cpp}   服务名匹配
    service_cache.{h,cpp}    sCache 清理
    resource_hook.{h,cpp}    资源包隐藏
    feature_filter.{h,cpp}   系统 feature
    broadcast_filter.{h,cpp} 受保护广播
    reflection_filter.{h,cpp} LINEAGE_APK_PATH 反射
    log.{h,cpp}              日志（经 root companion 写入模块根目录，不进入 logcat）
scripts/
  package.sh                 打包 Lineage_Hide.zip
  patch/
    add_sus_lineage_hide.sh  内核 procfs 路径与 -dirty 后缀清理补丁
    selinux_hide_expand.sh   KernelSU selinux_hide 特权上下文与 setxattr 探针防护
  verify_stealth.sh          ELF 符号与 /proc maps 辅助验证（开发用）
docs/                        属性修复示例（docs/attribute_fixed.md）
images/                      README 截图（演示、测试结果）
```

## 许可证

Copyright (C) 2026 GitHub@3515615107。

本项目以 GNU General Public License v3.0 发布，详见 [LICENSE](LICENSE)。
