# Changelog / 更新日志

## 3.2

### English

- Installation dependency checks are stricter and explicitly require **BakaSU / Hybrid Mount VFS (MetaModule) / SUSFS / Zygisk Next**. The installer aborts without SUSFS or a passing `hybrid-mount vfs-doctor`, requires Android 15 (API 35) or newer, offers volume-key shortcuts when kernel/patcher configuration is missing, and selects the matching ARM/ARM64 helper set from `$ARCH`.
- Video library symbol scrubbing moved from the C++ helper to the Python script `scripts/rename_symbol.py` (bundled Python 3.14 runtime, ELF32/ELF64, GNU/SysV hash and bloom filter updates, preserves mode/xattrs/timestamps). The target symbol/function address is easier to adjust temporarily without rebuilding native binaries; patched system/APEX copies stay visible and are wired with Hybrid Mount VFS rules, while failed patches keep the SUSFS path-loop fallback.
- `build.prop` property fixes (fingerprint repair / device model repair): the installer rewrites the four partitions' `build.prop` (`userdebug` -> `user`, normalizes `ro.product.*.model`, rebuilds `*.build.fingerprint`, sets `ro.product.product.device`); `boot-completed.sh` applies the matching runtime property fallbacks/fixes. Direct file rewriting requires writable system partitions during installation; runtime spoofing covers read-only installs.
- External optional feature: when `/data/adb/modules/tricky_store/classes.dex` exists, `scripts/patch_osversion.py` aligns TEESimulator-RS Tag 705 `osVersion` fallback with the system Android release (`<release>0000`) in place and keeps a `.orig` backup.
- Additional functionality, compatibility and dependencies:
  - Zygisk sources moved to `module/zygisk/main`; both `arm64-v8a` and `armeabi-v7a` are built.
  - The installer bundles per-ABI `curl`/`jq`/`yq` (`_arm`/`_arm64`) and portable Python 3.14 runtimes (`python_arm/`/`python_arm64/`) selected by `$ARCH`; no device-side curl/jq/yq/Python is required.
  - Boot integration moved to `boot-completed.sh`; `post-mount.sh` registers APEX `libstagefright.so` copies via Hybrid Mount VFS; kernel patchers moved to `scripts/kernel_patch/` with Kconfig options `CONFIG_KSU_SUSFS_LINEAGE_HIDE` and `CONFIG_KSU_SELINUX_HIDE_EXPAND` (BakaSU `main` branch recommended).
  - Every file in the module ZIP has a sibling `.sha256` verified by `customize.sh` before use; installer output and `module.prop` description are localized to the system language (English/Chinese), with an OTA reinstall reminder. Packaging excludes development scripts and normalizes all ZIP file/folder timestamps to UTC 1980-01-01 00:00:00.
  - Still requires BakaSU + SUSFS + MetaModule Hybrid Mount VFS + Zygisk Next, Android 15 (API 35) or newer, and ARM32/ARM64. Full native/procfs hiding requires the two kernel patches and a rebuilt kernel; updates require a reboot. Device property examples are in `docs/prop_fixed.md`.

### 中文

- 模块安装过程依赖检查更严格，强指定依赖：**BakaSU / Hybrid Mount VFS（MetaModule）/ SUSFS / Zygisk Next**。缺少 SUSFS 或 `hybrid-mount vfs-doctor` 未通过时安装器会中止；要求 Android 15（API 35）及以上，缺少内核/补丁配置时提供音量键跳转，并按 `$ARCH` 自动选择 ARM/ARM64 辅助工具。
- 视频库符号脱敏从 C++ 版本改为 Python 版本（`scripts/rename_symbol.py`，使用内置 Python 3.14 运行时，支持 ELF32/ELF64、GNU/SysV 哈希表与 bloom filter 更新，保留权限、xattr 与时间戳）；方便临时修改目标函数地址/符号而无需重新构建二进制；改写后的 system/APEX 副本保持可见并通过 Hybrid Mount VFS 规则挂载，改写失败时保留 SUSFS path-loop 回退。
- `build.prop` 属性修复（指纹修复 / 机型修复）：安装器改写四个分区的 `build.prop`（`userdebug` 改为 `user`、统一 `ro.product.*.model`、重建 `*.build.fingerprint`、设置 `ro.product.product.device`）；`boot-completed.sh` 在运行时应用对应的属性回退/修复。直接改写文件要求安装时 system 分区可写，无法读写时由运行时属性伪装兜底。
- 项目外附加功能：存在 `/data/adb/modules/tricky_store/classes.dex` 时，`scripts/patch_osversion.py` 会原地将 TEESimulator-RS 的 Tag 705 `osVersion` 回退值与系统 Android 版本对齐（`<release>0000`），并保留 `.orig` 备份。
- 功能 / 兼容性 / 依赖补充：
  - Zygisk 源码移至 `module/zygisk/main`，同时构建 `arm64-v8a` 与 `armeabi-v7a`；
  - 安装器内置按架构区分的 `curl`/`jq`/`yq`（`_arm` / `_arm64`）与便携 Python 3.14 运行时（`python_arm/` / `python_arm64/`），按 `$ARCH` 选择，不依赖设备端工具；
  - 启动脚本改为 `boot-completed.sh`，`post-mount.sh` 通过 Hybrid Mount VFS 注册 APEX `libstagefright.so` 副本；内核补丁移至 `scripts/kernel_patch/`，新增 `CONFIG_KSU_SUSFS_LINEAGE_HIDE` 与 `CONFIG_KSU_SELINUX_HIDE_EXPAND` 配置项（建议 BakaSU `main` 分支）；
  - ZIP 内每个文件附带 `.sha256`，`customize.sh` 在使用前逐项校验；安装提示与 `module.prop` 描述根据系统语言单语显示（中/英文），并附带 OTA 后需重新安装模块的提示；打包排除开发脚本，且 ZIP 内所有文件/文件夹时间统一为 UTC 1980-01-01 00:00:00；
  - 仍要求 BakaSU + SUSFS + MetaModule Hybrid Mount VFS + Zygisk Next、Android 15（API 35）及以上、ARM32/ARM64；完整的 native/procfs 隐藏需要内核补丁并重新编译内核；更新模块后必须重启；设备属性修复示例见 `docs/prop_fixed.md`。

## 3.1

### English

- Added filtering for the `org.lineageos.accessories` system feature introduced in LineageOS 24 (backed by `/product/etc/permissions/org.lineageos.accessories.xml`); fixes the Chunqiu Native check detection of `org.lineageos.accessories` through `PackageManager.hasSystemFeature` / the available-features list
- `add_sus_lineage_hide.sh` now gates procfs path scrubbing on SUSFS visibility: only processes flagged umounted by KernelSU are rewritten, excluding root-granted apps (such as Termux) and apps selected in `set_sus_path_uid_filter`

### 中文

- 新增过滤 LineageOS 24 引入的 `org.lineageos.accessories` 系统 feature（对应 `/product/etc/permissions/org.lineageos.accessories.xml`），修复春秋 Native check 通过 `PackageManager.hasSystemFeature` / 系统 feature 列表检出 `org.lineageos.accessories` 的问题
- 内核补丁 `add_sus_lineage_hide.sh` 的 procfs 路径改写改为跟随 SUSFS 可见性判定：仅对 KernelSU 标记为已卸载模块的应用进程生效，排除已授予 root 的应用（如 Termux）及 `set_sus_path_uid_filter` 选中的应用

## 3.0

### English

- `customize.sh` now rewrites `userdebug` in the four `build.prop` files during installation (only touching files that still contain it); `service.sh` keeps only the runtime catch-all property scrub and no longer rewrites files or generates `system.prop` on every boot
- Added the install-time `rename_symbol` tool: it renames the detector symbol `_ZN7android15ANetworkSession10threadLoopEv` in `libstagefright.so` in place with equal length, updates the GNU/SysV hash tables and bloom filter, and preserves mode, xattrs and timestamps; the module overlays both the system and APEX copies
- Added `post-mount.sh`: during KernelSU's post-mount stage it routes the APEX `libstagefright.so` copy through Hybrid Mount's VFS rule or a bind mount in init's mount namespace, so the library no longer has to be hidden from SUSFS as a whole
- Build and packaging now include `rename_symbol` and `post-mount.sh`; CI verifies the AArch64 executable and static libc++; English and Chinese READMEs updated
- Renamed the kernel patcher from `aosp_selinux_hide.sh` to `selinux_hide_expand.sh`; it now blocks expanded privileged contexts (`ksu`, `magisk`, `lsposed`, `xposed`, `zygisk`, `adbroot`, etc.) and adds a `ksu_handle_selinux_inode_setxattr()` guard covering the App Zygote `NETLINK_SELINUX` socket `security.selinux` setxattr probe
- Documented that Lineage Hide must be used with BakaSU and recommended integrating the kernel from BakaSU's `main` branch for maximum compatibility support
- Added `armeabi-v7a` (32-bit ARM) support: builds and packages both `zygisk/arm64-v8a.so` and `zygisk/armeabi-v7a.so` plus 64-bit/32-bit `rename_symbol` helpers; the installer, `post-mount.sh` and SUSFS registration now cover both `lib64` and `lib` system/APEX `libstagefright.so` copies
- Fixed Zygisk Next reporting `1 module(s) with issue: lineage_hide`: the companion socket is no longer kept open across `preAppSpecialize` and is closed with `log_detach()` before the callback returns, avoiding the FD-leak flag; logging still goes to `lineage_hide.log` in the module root and never to logcat
- Optional reflection hooks such as `Class.getDeclaredFields0` now log at info level when unavailable; an error is logged only when none of the field hooks can be installed
- Final robustness/stealth pass: the system package list is read through the Zygisk `getModuleDir()` fd and kept at mode `0644`; `service.sh` scrubs properties without shell-command interpolation and bounds the `/sdcard/Android` wait; logging calls short-circuit after detach and the log is capped at 1 MiB; `rename_symbol` seeds its replacement name from `/dev/urandom` and skips writing an unchanged library; duplicate filter helpers cleaned up

### 中文

- `customize.sh` 在安装阶段改写四个分区 `build.prop` 中的 `userdebug`（仅处理仍含该串的文件）；`service.sh` 只保留对运行时残留属性的清理，不再每次开机改写或生成 `system.prop`
- 新增安装时 `rename_symbol` 工具：等长重命名 `libstagefright.so` 中的检测符号 `_ZN7android15ANetworkSession10threadLoopEv`，同步更新 GNU/SysV 哈希表与 bloom filter，保留权限、xattr 与时间戳；模块覆盖 system 与 APEX 两份副本
- 新增 `post-mount.sh`：在 KernelSU post-mount 阶段通过 Hybrid Mount VFS 规则或 init 挂载命名空间 bind mount 接管 APEX 副本的 `libstagefright.so`，无需对 SUSFS 隐藏整个库
- 构建与打包流程纳入 `rename_symbol` 与 `post-mount.sh`，CI 校验 AArch64 可执行文件与静态 libc++；同步中英文 README
- 内核补丁 `aosp_selinux_hide.sh` 更名为 `selinux_hide_expand.sh`，扩展拦截 `ksu`、`magisk`、`lsposed`、`xposed`、`zygisk`、`adbroot` 等特权上下文，并新增 `ksu_handle_selinux_inode_setxattr()` 守卫覆盖 App Zygote `NETLINK_SELINUX` socket 的 `security.selinux` setxattr 探针
- 文档明确说明本项目需搭配 BakaSU 使用，并建议集成内核时选择 BakaSU 的 `main` 分支以获得最大兼容性支持
- 新增 `armeabi-v7a`（32 位 ARM）支持：同时构建并打包 `zygisk/arm64-v8a.so`、`zygisk/armeabi-v7a.so` 与 64/32 位 `rename_symbol` 工具；安装脚本、`post-mount.sh` 与 SUSFS 注册同步处理 `lib64` 和 `lib` 下的 system/APEX `libstagefright.so`
- 修复 Zygisk Next 将模块标记为 `1 module(s) with issue: lineage_hide` 的问题：不再跨 `preAppSpecialize` 保留 companion socket，并在回调返回前通过 `log_detach()` 关闭，避免被判定为 FD 泄漏；日志继续写入模块根目录 `lineage_hide.log` 且不进入 logcat
- 将 `Class.getDeclaredFields0` 等可选反射 hook 缺失时的日志由 error 调整为 info，仅在所有字段 hook 都不可用时记录 error
- 最终健壮性与隐蔽性优化：系统包清单改经 Zygisk `getModuleDir()` fd 读取并限制其为 `0644`；`service.sh` 的属性清洗改为安全解析避免 shell 注入、为 `/sdcard/Android` 等待增加上限；日志连接关闭后的调用快速返回且日志超过 1 MiB 自动截断；`rename_symbol` 使用 `/dev/urandom` 随机种子生成替换符号名、无匹配时不覆盖原库；同步清理重复过滤代码

## 2.7

### English

- Stopped registering `/system/lib64/libstagefright.so` as a SUSFS `sus_path`: hiding this core media library breaks streaming media and can make apps such as Termux:X11 unusable. Although newer SUSFS provides `sus_path_uid_filter`, the module keeps this library visible to all UIDs instead of relying on per-UID exclusions

### 中文

- 取消注册 `/system/lib64/libstagefright.so` 的 SUSFS `sus_path`，避免隐藏核心流媒体库导致流媒体播放异常或 Termux:X11 等应用不可用；虽然新版 SUSFS 提供 `sus_path_uid_filter`，模块仍选择对所有 UID 保持该库可见

## 2.6

### English

- Hook logs are now appended by the root Zygisk companion process to `lineage_hide.log` (0600) in the module root; `__android_log_print` was removed so nothing appears in logcat
- The installer no longer runs `umount /system/bin/service` in the live namespace or unmounts inside init's mount namespace, avoiding Magic Mount tmpfs placeholders surfacing as 0-byte `/system/bin/service` and `/system/bin/pm`; it now unwinds covering mounts inside a private mount namespace created by BusyBox `unshare` to read the current real `/system/bin/service` (no stale-backup fallback, so OTA updates are respected), and wrappers get standard `0755 root:shell system_file` metadata

### 中文

- hook 日志改为由 root Zygisk companion 进程追加写入模块根目录的 `lineage_hide.log`（0600），不再调用 `__android_log_print`，logcat 中不可见
- 安装脚本不再在真实命名空间 `umount /system/bin/service` 或进入 init 挂载命名空间卸载，避免 Magic Mount 的 tmpfs 占位文件暴露为 0 字节的 `/system/bin/service`、`/system/bin/pm`；改为在 BusyBox `unshare` 创建的私有挂载命名空间中逐层卸载上层挂载，直接读取当前系统真实的 `/system/bin/service`（不再回退旧备份，OTA 后仍是新原文件），并为 wrapper 设置标准的 `0755 root:shell system_file` 元数据

## 2.5

### English

- The installer now prefers Hybrid Mount `runtime unload/load` and falls back to a plain `umount`, so Hybrid Mount is no longer a hard dependency; the original `service` backup is validated as an ELF before use, preventing the wrapper from being copied into `service.orig`
- Fixed the `pm`/`service` wrappers treating uid 10000 as privileged; `lineage`/`Lineage`/`LINEAGE` are rewritten to equal-length `unknown`/`Unknown`/`UNKNOWN`
- The `service` wrapper uses an absolute path and `/system/bin/getprop`, and falls back to `/data/system/service_` when `service.orig` is missing
- Fixed `service.sh` replacing entire `userdebug` property values with `user`; only the substring is rewritten now. Added an atomic, immediately-applied `system.prop` fallback; restored the 2009 timestamp and SELinux context after editing `build.prop`
- The system package list is written atomically and waits for `pm`; property checks are quoted and the lineage scrub handles `Lineage` case-insensitively
- SUSFS registration uses `add_sus_path_loop` with an `add_sus_path` fallback for older versions; LKM mode expands paths recursively; added `sqlite3`, `/data/storage_area`, `/data/ssh`, and removed the over-broad `/system_ext/etc/permissions` directory hide
- Kernel patchers moved under `scripts/patch/`; `aosp_selinux_hide.sh` uses `strnstr` to avoid out-of-bounds reads
- README, version, screenshots and `docs/attribute_fixed.md` updated

### 中文

- 安装器改为先尝试 Hybrid Mount 的 `runtime unload/load`，未安装时回退到普通 `umount`，不再硬依赖 Hybrid Mount；备份原始 `service` 前校验其为 ELF，避免把 wrapper 自己复制成 `service.orig`
- 修复 `pm`/`service` wrapper 将 uid 10000 误判为高权限进程的问题；应用输出中的 `lineage`/`Lineage`/`LINEAGE` 统一等长改写为 `unknown`/`Unknown`/`UNKNOWN`
- `service` wrapper 使用绝对路径和 `/system/bin/getprop`，并在 `service.orig` 缺失时回退到 `/data/system/service_`
- `service.sh` 修复 `userdebug` 属性被整值改成 `user` 的缺陷，改为只替换值中的子串；新增 `system.prop` 回退，原子写入并立即应用；`build.prop` 修改后恢复 2009 时间戳与 SELinux 上下文
- 系统包清单改为临时文件原子替换，并等待 `pm` 可用；属性检查函数补全引号，属性清洗支持 `Lineage` 大小写
- SUSFS 注册改用 `add_sus_path_loop`，旧版 SUSFS 自动回退到 `add_sus_path`；LKM 模式补齐递归展开；新增 `sqlite3`、`/data/storage_area`、`/data/ssh` 等路径，移除范围过大的 `/system_ext/etc/permissions` 整目录隐藏
- 内核补丁移动到 `scripts/patch/`；`aosp_selinux_hide.sh` 使用 `strnstr` 避免越界读
- 同步 README、版本号、截图与 `docs/attribute_fixed.md`

## 2.4

### English

- Documentation now states that `service.sh` removing `userdebug` debug build information requires an unlocked (writable) system partition; otherwise the `build.prop` change has no effect
- The installer now prefers an existing `service_` backup and only unmounts the mount point and copies the current `service` when no backup exists

### 中文

- 文档明确说明 `service.sh` 去除 `userdebug` 调试构建信息需要解锁（可读写）system 分区，否则 `build.prop` 修改无效
- 安装脚本优先复用已有的 `service_` 备份；仅在备份不存在时才卸载挂载点并复制当前 `service`

## 2.3

### English

- `patch-kernel.sh` now patches `scripts/setlocalversion` to suppress the `-dirty` kernel version suffix produced by Git/Mercurial working-tree state
- The installer unmounts an existing `/system/bin/service` mount before backing up the original binary, preventing a stale wrapper from being saved
- Documentation now states that the module modifies `/system` and recommends the **VFS** mount mode when using the MetaModule
- Quoted property and package arguments in `service.sh`

### 中文

- `patch-kernel.sh` 新增 `scripts/setlocalversion` 补丁，隐藏 Git/Mercurial 工作区状态产生的 `-dirty` 内核版本后缀
- 安装脚本在备份原始 `service` 前先卸载已有的 `/system/bin/service` 挂载点，避免备份到旧 wrapper
- 文档明确说明模块会修改 `/system`，使用元模块（MetaModule）时推荐 **VFS** 挂载模式
- `service.sh` 中的属性与包名参数统一加引号

## 2.2

### English

- `pm`/`service` hiding now uses module-provided `system/bin` wrappers; the installer inherits the system files' permissions, ownership and SELinux context, and prepares a backup of the original `service`
- `service.sh` no longer writes to `/data/system` or bind-mounts wrappers; it waits for CE storage with `resetprop -w sys.user.0.ce_available false`
- `selinux_hide_patch.sh` restores `--check`/`--revert` and the source-tree argument, keeps the pinned patch, and clears the Kbuild `-dirty` suffix
- Packaging now includes the `system/` wrappers; README, version and update manifest are in sync

### 中文

- `pm`/`service` 伪装改为模块内置的 `system/bin` wrapper；安装时继承系统文件的权限、属主与 SELinux 上下文，并准备原始 `service` 备份
- `service.sh` 移除写 `/data/system` 与 bind mount 的逻辑，改用 `resetprop -w sys.user.0.ce_available false` 等待 CE 存储
- `selinux_hide_patch.sh` 恢复 `--check`/`--revert` 与源码树参数，保留固定补丁并增加 Kbuild `-dirty` 清理
- 打包流程纳入 `system/` wrapper；同步 README、版本号与更新清单

## 2.1

### English

- Removed redundant `pm_` backup file creation
- Restored default fingerprint library hiding
- Added SUSFS LKM-based path/maps fingerprint hiding

### 中文

- 去除多余的 `pm_` 备份文件产生
- 恢复默认隐藏指纹库
- 新增 SUSFS LKM 方式隐藏 path/maps 指纹特征

## 2.0

### English

- Added Douyin environment-check hiding: `service.sh` wraps the `pm` command and rewrites `lineage` to the equal-length `lineagx` in app-process output, and sets `ro.config.ringtone` to `unknown`
- `pm`/service scrubbing now applies only to application processes (uid ≥ 10000); root/shell keeps the original output
- Stopped registering `/system/lib64/libstagefright.so` as a `sus_path` to avoid unknown side effects from hiding a core system library
- OnePlus EU models should install the official App Market to pass feature checks: <https://www.oppomobile.com/m/store.html>
- Fixed the service wrapper not refreshing after an OnePlus 8T upgrade, and the wrong root path in the generic branch

### 中文

- 新增抖音过检：`service.sh` 包装 `pm` 命令，应用进程内输出中的 `lineage` 等长改写为 `lineagx`，并把 `ro.config.ringtone` 改写为 `unknown`
- `pm`/`service` 的去特征只对 uid ≥ 10000 的应用进程生效，root/shell 保持原始输出
- 取消注册 `/system/lib64/libstagefright.so` 的 `sus_path`，避免隐藏核心系统库带来未知副作用
- 一加欧版机型请安装官方“软件商店”以通过特征检查：<https://www.oppomobile.com/m/store.html>
- 修复 OnePlus 8T 升级后 service wrapper 不刷新，以及通用分支 root 调用路径错误

## 1.5.1

### English

- `service.sh` now always runs under `/system/bin/sh` to avoid interpreter differences in some environments
- Adjusted `service.sh` execution order and style; waits for `sys.boot_completed` before running `pm` commands
- Fixed the OnePlus 8T falling back to the generic mount branch when `service_` already existed
- Updated `ro.boot.vbmeta.avb_version` to `1.4` for Android 17

### 中文

- `service.sh` 统一改用 `/system/bin/sh` 执行，避免部分环境下解释器不一致
- 调整 `service.sh` 执行顺序与语法风格；`pm` 命令前等待 `sys.boot_completed`
- 修复 OnePlus 8T 已有 `service_` 时误走通用挂载分支的问题
- `ro.boot.vbmeta.avb_version` 更新为 `1.4`，适配 Android 17

## 1.5

### English

- `service.sh` now hides the service list in two ways: on OnePlus 8T (`ro.product.model=KB2000`) it writes a fixed static `service list` output; on other devices it bind-mounts a wrapper from `/data/system` over `/system/bin/service`, no longer requiring a writable system partition
- Added bootloader / verified-boot property spoofing: `ro.boot.flash.locked`, `ro.boot.verifiedbootstate`, `ro.boot.vbmeta.*`, `ro.debuggable`, `ro.secure`, `ro.build.type`, `ro.build.tags`, and more
- `service.sh` enables SUSFS `hide_sus_mnts_for_non_su_procs` and `enable_avc_log_spoofing`, and includes `/data/resource-cache` in the lineage/gapps path scan
- Disabled `org.lineageos.jelly`
- Fixed the removal of debug build information

### 中文

- `service.sh` 服务列表隐藏改为双方案：OnePlus 8T（`ro.product.model=KB2000`）写入定制静态 `service list` 输出；其余机型把 wrapper 从 `/data/system` bind mount 到 `/system/bin/service`，不再要求系统分区可写
- 新增 bootloader / verified boot 属性伪装：`ro.boot.flash.locked`、`ro.boot.verifiedbootstate`、`ro.boot.vbmeta.*`、`ro.debuggable`、`ro.secure`、`ro.build.type`、`ro.build.tags` 等
- `service.sh` 开启 SUSFS 的 `hide_sus_mnts_for_non_su_procs` 与 `enable_avc_log_spoofing`，并把 `/data/resource-cache` 纳入 lineage/gapps 路径扫描
- 禁用 `org.lineageos.jelly`
- 修复去除 debug 构建信息失败

## 1.4

### English

- `service.sh` hides service-list traces: wraps `/system/bin/service` and rewrites lineage keywords in the output to equal-length placeholders
- `service.sh` removes `userdebug` build information from each partition's `build.prop`

### 中文

- `service.sh` 隐藏 service 列表痕迹：包装 `/system/bin/service`，输出中的 lineage 关键词被等长改写
- `service.sh` 清理各分区 `build.prop` 中的 `userdebug` 构建信息

## 1.3

### English

- Updated the author credit to GitHub@3515615107
- `service.sh` now uses the system-provided `ksu_susfs` instead of shipping its own binary
- Added a 3-second buffer to the registration flow; trimmed the README

### 中文

- 作者署名更新为 GitHub@3515615107
- `service.sh` 改用系统提供的 `ksu_susfs`，不再随模块分发二进制
- 注册流程加入 3 秒缓冲；README 精简

## 1.2

### English

- Removed all configuration logic: no `config.json`, no target list, no switches
- Automatically injects every third-party app (uid ≥ 10000 and not in the system package list)
- `service.sh` regenerates the system package list on every boot

### 中文

- 移除全部配置逻辑：无 `config.json`、无目标列表、无开关
- 自动注入所有三方应用（uid ≥ 10000 且不在系统包清单内）
- `service.sh` 每次开机生成系统包清单

## 1.1

### English

- Removed the legacy ioctl fallback; Binder filtering now only uses the `BinderProxy` JNI path
- Reflection filtering is limited to `AssetManager`; added a length pre-check when reading Parcel strings
- Narrowed the broadcast scan window to 4KB; added a timeout to the `service.sh` wait; pinned CI actions to commit SHAs

### 中文

- 移除 legacy ioctl 回退，Binder 过滤只走 `BinderProxy` JNI 路径
- 反射过滤限定在 `AssetManager`；Parcel 字符串读取加入长度预筛
- 广播扫描窗口收窄到 4KB；`service.sh` 等待加超时；CI actions 固定到 commit SHA

## 1.0

### English

- First standalone release: ServiceManager services, the `lineageos.platform` resource package, `org.lineageos.*` features, protected broadcasts and `LINEAGE_APK_PATH` reflection hiding
- SUSFS pairing: registers sus_path/sus_map at boot and scrubs lineage system properties
- Kernel-side procfs path scrubbing script (`scripts/patch-kernel.sh`)
### 中文

- 首个独立版本：ServiceManager 服务、`lineageos.platform` 资源包、`org.lineageos.*` feature、受保护广播、`LINEAGE_APK_PATH` 反射隐藏
- 与 SUSFS 搭配：开机注册 sus_path/sus_map 并清理 lineage 系统属性
- 内核侧 procfs 路径清洗脚本（`scripts/patch-kernel.sh`）
