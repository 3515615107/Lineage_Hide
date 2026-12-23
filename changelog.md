# Changelog / 更新日志

> Historical entries keep the names used at the time (`service.sh` later became
> `boot-completed.sh`, and `module/` became `modules/`).
>
> 历史条目保留当时的命名（`service.sh` 后续更名为 `boot-completed.sh`，`module/` 迁移为 `modules/`）。

## Unreleased / 未发布

### English

- Fixed a crash of apps that read the service list through Binder, and `hasSystemFeature` still reporting some LineageOS features. Hidden entries are now removed instead of being replaced by placeholders.
- Fixed apps with an App Zygote crashing while overlay or platform resource APKs are hidden (#3). The files that apps inherit from zygote are now replaced by randomly named copies, without a kernel patch.
- Also hidden: ROM permissions, the `lineagesettings` provider and outdated `Build` fields.
- The ROM's preinstalled apps, its signing certificate, its classes and its files are hidden from ordinary apps. The ROM's own apps and the launcher still see them; more apps can be allowed in the WebUI (`susfs_visible_packages`).
- The packages, features and permissions of the ROM are now filtered in `system_server`, before the answer reaches the app. This covers native code, commands such as `cmd package` and apps with usage access, too. If `system_server` fails with the filter, its next start runs without it and the hook in the apps takes over.
- The ROM's services are no longer on the lists of `service`, `cmd` and `dumpsys`. The replaced `pm` and `service` commands and the fixed list for the OnePlus 8T are gone.
- An app can no longer switch the module off by naming an isolated process after a system app.
- Apps that ask for a camera still find one: the system's app chooser stands in for a hidden app.
- The LineageOS Updater finds updates again. The ROM's own apps now get the properties that are deleted for others.
- After an OTA the patched `libstagefright.so` is no longer used; it could keep the new system from starting. The module patches the new library itself, for the next start.
- Fixed a property value with quotes being run as a command by root during boot.
- SUSFS only exempts the ROM's own packages and the few that need their files, no longer every system app.
- Deleting properties leaves no gap in areas of their own, and the property index does not name the ROM any more.
- Files that 2.0 and 2.1 left in `/data/system` are removed at the next boot.
- The kernel patch `selinux_hide_expand.sh` also denies the SELinux types of LineageOS.
- `/data/storage_area` is part of Android 16 and is not hidden any more; an update removes it from `config.json`, together with other entries of 4.0 that stock builds have, too.
- System apps are recognized by package instead of process name, so custom-named processes of Google Play services are no longer hooked.
- NoMount is supported as an alternative to Hybrid Mount, and the WebUI shows its state.
- The module package no longer contains the C++ sources of the Zygisk library.
- The vendor fingerprint shipped with the ROM is kept; build id and incremental now match it.
- `service call` no longer runs twice for root, and root sees the unmodified output.
- `libstagefright.so` is never hidden, not even when patching fails or `config.json` lists it.
- The installer no longer waits forever for a volume key. Removing the module restores the files it changed.
- Files are hidden before the unlock instead of some seconds after it. Apps that were opened right after a start could still see them.
- Files that another module covers with a bind mount, for example `hide_vendor_sepolicy` of SUSFS for KernelSU, no longer show the ROM. Zygisk removes such mounts from apps.
- The library no longer leaves executable memory without a file in apps, which detectors report as an injection.
- The transition from `shell` to the `su` domain of debug builds is removed from the SELinux policy.
- Files stay hidden: SUSFS lost track of replaced files when memory got short, and apps saw the originals again.
- The LineageOS Updater accepts updates while the module is active.
- The installer searches for the ROM's files, so they are hidden from the first boot on. After an OTA the last list is used until the new search is done.
- The browser `org.lineageos.jelly` is no longer disabled; an update from 4.0 or earlier enables it again.
- If no app survives its start with the module, the module switches itself off for the next start.
  It takes several apps that have really crashed; short-lived processes during a busy start do not count.
- The filter in `system_server` also runs in the first boot after the installation. The installer took a variable of KernelSU's own installer, `SYSTEM_ROOT`, for a folder and read no file of the ROM. ROMs without a known name were not recognized until that boot, either.
- Properties of the ROM are removed before other tools can damage them. What such a tool has left behind no longer keeps the ROM's name in the property index.
- What belongs to the ROM is found out on the device, by its certificate, its packages and its services, instead of by fixed lists for LineageOS on one phone. `rom_names` in `config.json` can add names.
- Android's own code in an app still finds the ROM's classes, services, providers and resources; only the app does not. On a ROM whose framework uses them, apps could not start.
- The module does as little as possible in an app before the app has its own identity, and it no longer writes to `final` fields through JNI, which Android 17 can forbid.
- Files that another app cannot start without are never hidden, and files that name libraries of the ROM are not changed.
- Compiled system code, licence notices, `services.jar` and `pbtombstone` exist on stock builds, too. Apps now read a neutral copy instead of finding them missing.
- The apps only rely on the filter in `system_server` after a check that an installed app really gets filtered answers.
- Fixed the ROM's own apps losing access to their files with a SUSFS tool that does not know the UID filter but reports success, and after a root manager had replaced the filter.
- Files that zygote holds open are hidden only if the module runs in App Zygotes. Not every Zygisk loads modules there, and apps with isolated services, such as browsers, could crash.
- System apps with the ROM's signature are recognized without a list of names, also on ROMs that call themselves "evolution" or "rising", for example. On a manufacturer's own system nothing is hidden by its signature.
- Android 17 returns the list of installed packages in another format; it is filtered, too.
- Also hidden: the second index of the properties (`appcompat_override`), which still named the ROM; the names that deleted properties left behind; the ROM's features, packages and shared libraries in more calls; and whether `lineagesettings` exists, which observing it, or asking for its type or a permission, gave away.
- `Class.getFields()`, `Build.IS_DEBUGGABLE` and `Build.PRODUCT_FOR_ATTESTATION` are covered.
- The name of the ROM's product, such as `custom_tegu`, is removed from the fingerprint and other properties, whatever the ROM is called.
- Configuration files are hidden only if they are about nothing but the ROM, and JAR copies have the right checksums.
- The module works with `ksud susfs`, on APatch, and without a VFS backend, then with less to hide. The module manager says so if Zygisk is not active.
- An update brings new defaults to the lists in `config.json` and keeps your own changes.
- The WebUI shows what was recognized as the ROM, and whether Zygisk has really loaded the module.

### 中文

- 修复通过 Binder 读取服务列表的应用崩溃，以及 `hasSystemFeature` 仍报告部分 LineageOS feature 的问题；隐藏的条目现在直接移除，不再使用占位串。
- 修复隐藏 overlay 或平台资源 APK 时，使用 App Zygote 的应用崩溃的问题（#3）；应用从 zygote 继承的文件会换成随机名称的副本，无需内核补丁。
- 新增隐藏 ROM 权限、`lineagesettings` 提供者，并更新过期的 `Build` 字段。
- 对普通应用隐藏 ROM 自带应用、签名证书、类与文件；ROM 自带应用与桌面仍可正常访问，其他应用可在 WebUI 中放行（`susfs_visible_packages`）。
- ROM 的软件包、feature 与权限现在由 `system_server` 在回复应用之前过滤，因此对 native 代码、`cmd package` 等命令以及拥有使用情况访问权限的应用同样有效。如果 `system_server` 在启用过滤时未能稳定运行，下一次启动会停用它，由应用内的钩子接管。
- `service`、`cmd` 与 `dumpsys` 的服务列表中不再出现 ROM 服务；不再替换 `pm` 与 `service` 命令，也移除了 OnePlus 8T 的固定列表。
- 应用不能再通过把隔离进程命名为系统应用来绕过模块。
- 请求相机的应用仍能找到相机：由系统的应用选择器代替被隐藏的应用。
- LineageOS 更新器可以重新检查更新；ROM 自带应用现在能读到对其他应用删除的属性。
- OTA 之后不再使用旧的 `libstagefright.so` 改写副本，避免新系统无法启动；模块会自行改写新的库，下次启动生效。
- 修复开机时含引号的属性值会被 root 当作命令执行的问题。
- SUSFS 只放行 ROM 自带软件包与少数需要其文件的软件包，不再放行所有系统应用。
- 删除独立区域中的属性不再留下空洞，属性索引中也不再出现 ROM 名称。
- 2.0 与 2.1 遗留在 `/data/system` 中的文件会在下次开机时删除。
- 内核补丁 `selinux_hide_expand.sh` 新增拒绝 LineageOS 自有的 SELinux 类型。
- `/data/storage_area` 属于 Android 16 自身，不再隐藏；更新时会将其与 4.0 默认列出、但原厂系统同样具有的其他条目从 `config.json` 中移除。
- 按包名而非进程名识别系统应用，不再注入 Google Play 服务的自定义名称进程。
- 支持以 NoMount 代替 Hybrid Mount，WebUI 会显示其状态。
- 模块包中不再包含 Zygisk 库的 C++ 源码。
- 保留 ROM 自带的原厂指纹，build id 与 incremental 与其保持一致。
- root 执行 `service call` 不再重复运行，并可看到未修改的输出。
- 无论改写是否成功，也无论 `config.json` 是否列出，都不会隐藏 `libstagefright.so`。
- 安装器不再无限等待音量键；卸载模块时恢复被修改的文件。
- 文件现在于解锁之前隐藏，而不是解锁数秒之后；此前开机后立即打开的应用仍能看到它们。
- 被其他模块以 bind mount 覆盖的文件（例如 SUSFS for KernelSU 的 `hide_vendor_sepolicy`）不再暴露 ROM；Zygisk 会对应用移除这类挂载。
- 模块库不再在应用中留下没有对应文件的可执行内存，检测器会将其报告为注入。
- 从 SELinux 策略中移除只有调试版本才有的 `shell` 到 `su` 域的转换。
- 文件保持隐藏：此前内存紧张时 SUSFS 会丢失被替换文件的标记，应用又能看到原文件。
- 模块启用时，LineageOS 更新器可以正常通过更新包校验。
- 安装器会搜索 ROM 文件，使其从首次开机起即被隐藏；OTA 之后在新的搜索完成前沿用上次的列表。
- 不再禁用浏览器 `org.lineageos.jelly`；从 4.0 及更早版本更新时会重新启用。
- 如果没有任何应用能在模块启用时存活，模块会从下次启动起自动停用。只有多个应用确实崩溃时才会触发；繁忙启动期间短暂存在的进程不计入。
- `system_server` 中的过滤在安装后的首次启动时即可生效。此前安装器把 KernelSU 安装脚本自身的变量 `SYSTEM_ROOT` 误当作目录，未能读取任何 ROM 文件；名称未知的 ROM 也要到该次启动时才会被识别。
- ROM 属性会在其他工具破坏它们之前被删除；此类工具留下的残余不再使属性索引保留 ROM 名称。
- 哪些内容属于 ROM 现在由设备自身的证书、软件包与服务得出，不再使用针对某一部手机上 LineageOS 的固定清单；可通过 `config.json` 的 `rom_names` 补充名称。
- 应用进程中 Android 自身的代码仍能找到 ROM 的类、服务、提供者与资源，只有应用自身找不到；此前在框架依赖这些内容的 ROM 上，应用可能无法启动。
- 在应用获得自身身份之前，模块只做最少的工作；也不再通过 JNI 写入 `final` 字段（Android 17 可能禁止）。
- 其他应用启动所必需的文件不会被隐藏；列出 ROM 库文件名的文件不会被改写。
- 系统编译代码、许可声明、`services.jar` 与 `pbtombstone` 在原厂系统中同样存在；应用现在读到中性副本，而不是发现文件缺失。
- 只有确认某个已安装应用确实得到过滤后的回复之后，应用才会依赖 `system_server` 中的过滤。
- 修复 SUSFS 工具不支持 UID 过滤器却返回成功，以及 root 管理器替换过滤器之后，ROM 自带应用无法访问自身文件的问题。
- 只有当模块能在 App Zygote 中运行时，才隐藏 zygote 持有的文件。并非每个 Zygisk 都会在其中加载模块，否则浏览器等使用隔离服务的应用可能崩溃。
- 无需名称列表即可识别带有 ROM 签名的系统应用，也适用于名称为 “evolution”、“rising” 等的 ROM。在厂商原版系统上，不会因签名而隐藏任何内容。
- Android 17 以另一种格式返回已安装软件包列表，现在同样会被过滤。
- 新增隐藏：仍含 ROM 名称的第二个属性索引（`appcompat_override`）；已删除属性留下的名称；更多调用中的 ROM feature、软件包与共享库；以及 `lineagesettings` 是否存在（此前可通过监听、查询类型或权限得知）。
- 覆盖 `Class.getFields()`、`Build.IS_DEBUGGABLE` 与 `Build.PRODUCT_FOR_ATTESTATION`。
- 无论 ROM 名称如何，都会从指纹及其他属性中移除 ROM 的产品名前缀，例如 `custom_tegu`。
- 配置文件只有在内容全部属于 ROM 时才会被隐藏；JAR 副本的校验和正确。
- 支持 `ksud susfs` 与 APatch；没有 VFS 后端时也可运行，但隐藏的内容较少。Zygisk 未启用时，模块管理器中会给出提示。
- 更新时会为 `config.json` 中的列表加入新的默认值，并保留您的修改。
- WebUI 显示识别到的 ROM，以及 Zygisk 是否真正加载了模块。

## 4.0

### English

- Moved sources under `modules/`; packaging bundles docs, changelog and kernel patches while excluding development scripts/sources.
- Runtime logging now goes through the root Zygisk companion to Android logcat (tag `lineage_hide`); the companion socket is still closed before `preAppSpecialize` returns, and the WebUI polls logcat cumulatively.
- Added `config.json` (`system_packages`, `exclude_packages`, SUSFS arrays) with a lightweight C++ parser; `boot-completed.sh` refreshes `system_packages` on every boot, and upgrades preserve/merge existing config.
- Expanded the WebUI with bottom navigation (Overview, Config, Logs, Theme), overview/install status including Zygisk Hidden channels, a scrollable three-row exclusion list with immediate save, SUSFS circular save buttons calling `boot-completed.sh --susfs-only`, boot-rule checks, live logs and complete Material theme controls; the WebUI follows the system language (Chinese locales use Chinese, all non-Chinese locales use English).
- Replaced Python helpers with dual-ABI C++ `rename_symbol` / `patch_osversion`; stagefright patches are staged in a temporary directory and deployed only on success, failed entries keep the SUSFS path-loop fallback, successful copies remove stale SUSFS path entries, and `post-mount.sh` registers APEX copies only when the detector symbol is absent.
- ServiceManager filtering is limited to `lineage` (case-insensitive substring) plus exact `profile`; Zygisk hooks, `pm`/`service` wrappers and the kernel procfs patch now use case-insensitive equal-length `_______` underscore masking instead of `unknown`/`Unknown`/`UNKNOWN`.
- Added an optional `build_hardware` override in `config.json` that replaces `android.os.Build.HARDWARE` in injected app processes; it can be set from the WebUI Config tab and takes effect after restarting the target app.
- Normalized all shell scripts to POSIX `sh` with shared helpers and data-driven checks, updated stale doc/wiki/comment references, and CI packaging now invokes `sh scripts/package.sh`.

### 中文

- 源码统一迁移到 `modules/`；打包时带入文档、更新日志与内核补丁，排除开发脚本与源码。
- 运行日志改由 root Zygisk companion 输出到 Android logcat（tag `lineage_hide`）；companion socket 仍在 `preAppSpecialize` 返回前关闭，WebUI 以累积方式轮询 logcat。
- 新增 `config.json`（`system_packages`、`exclude_packages`、SUSFS 数组）及轻量 C++ 解析器；`boot-completed.sh` 每次开机刷新 `system_packages`，升级安装会保留并合并旧配置。
- WebUI 扩展为底部导航（概览、配置、日志、主题）：概览显示系统信息、安装/实现状态与 Zygisk Hidden 通道；配置页提供约三行可滚动的三方应用排除列表（勾选即存）、SUSFS 卡片圆形保存按钮（调用 `boot-completed.sh --susfs-only` 立即重新注册）；日志页自动复查开机规则并实时显示 logcat；主题页提供完整的 Material 主题调整；WebUI 跟随系统语言，中文环境显示中文、非中文环境统一显示英文。
- 用双 ABI 的 C++ `rename_symbol` / `patch_osversion` 取代 Python 辅助脚本；stagefright 改写先落入临时目录，仅成功且非空的结果移入模块目录并移除旧 SUSFS 路径条目，失败保留 path-loop 回退；`post-mount.sh` 仅在目标符号已不存在时注册 APEX VFS 规则。
- ServiceManager 过滤仅保留 `lineage`（大小写不敏感子串）及精确 `profile`；Zygisk 钩子、`pm`/`service` wrapper 与内核 procfs 补丁统一改为大小写不敏感的等长 `_______` 下划线占位，不再使用 `unknown`/`Unknown`/`UNKNOWN`。
- 新增 `config.json` 可选的 `build_hardware` 覆盖项：对被注入的应用进程替换 `android.os.Build.HARDWARE`；可在 WebUI 配置页设置，重启目标应用后生效。
- 所有 shell 脚本按 POSIX `sh` 风格整理，使用公共函数与数据驱动检查；同步清理文档/wiki/注释中的过时描述，CI 改为 `sh scripts/package.sh`。

## 3.2

### English

- Stricter installer dependency checks: BakaSU, VFS, SUSFS and Zygisk Next are required.
- Video library symbol scrubbing moved from C++ to Python, so the target function address can be changed temporarily without rebuilding binaries.
- Fixed `build.prop` fingerprint and device model properties; Tricky Store `classes.dex` osVersion is aligned with the system Android version when present.
- Updated the `pm`/`service` wrappers and other compatibility details.

### 中文

- 安装依赖检查更严格，需要 BakaSU、VFS、SUSFS、Zygisk Next。
- 视频库符号脱敏从 C++ 改为 Python，方便临时修改函数地址，不用重新编译二进制。
- 修复 `build.prop` 的指纹和机型属性；存在 Tricky Store 时同步 `classes.dex` 的 osVersion 和系统安卓版本。
- 更新了 `pm`/`service` 包装命令及其他兼容性细节。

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
