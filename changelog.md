# Changelog / 更新日志

> Historical entries keep the names used at the time (for example `boot-completed.sh`,
> `modules/` and `patchs/`).
>
> 历史条目保留当时的命名（例如 `boot-completed.sh`、`modules/` 与 `patchs/`）。

## 4.1

### English

#### New

- What belongs to the ROM is found out on the device, by its certificate, packages, services and properties. This also covers other ROMs, without lists for a device.
- Hidden from ordinary apps: the ROM's packages, permissions, features, providers, services, signing certificate, classes and files.
- `system_server` filters its answers itself, so native code and commands such as `cmd package`, `pm` and `service list` get them, too. The wrappers for `cmd` and `service` and the recorded list for the OnePlus 8T are gone.
- Files that stock builds have, too, but that mention the ROM are shown as a neutral copy instead of being missing.
- The WebUI shows whether everything works. `rom_names` and `susfs_visible_packages` are new settings, and `prop_fix_switch` is on by default.
- Helpers for 32-bit devices.

#### Fixed

- `boot-completed.sh` waited forever, with one CPU core busy, on devices without a 32-bit `zygote`, and never hid the library of the module.
- Any app could find `/data/system/lineage_hide`. The folder is no longer used and gets removed.
- `/proc/self/environ` and `getenv()` named `org.lineageos.platform.jar`, which every app inherits in `SYSTEMSERVERCLASSPATH`.
- `hasSigningCertificate()` told every app whether the system has the certificate of a certain ROM.
- An app that asked by app ID learned the permissions and flags of the ROM's apps. `Context.checkPermission()` and `PermissionManager.checkPermissionForPreflight()` told whether a permission of the ROM exists.
- LineageOS lets every app find its service `profile`, and native code got it. A generated rule for SELinux takes that right back.
- The compiled code and, before Android 11 or for apps made for it, the data directories of the ROM's apps were visible as files.
- With SUSFS 2.4, `getpriority()` no longer tells that the ROM's apps are running.
- With official KernelSU and an overlay of another module, files below that overlay could stay visible.
- Deleted properties left gaps in the memory of the properties, which apps can read. Entries that share an area with others now get another name and no value instead.
- An app could read in the kernel log which files SUSFS redirects for it, with their real paths. The module switches this log off at boot.
- On Android 17, the native services of all apps crashed on ROMs with an entry of their own in `seapp_contexts`. Files that ordinary apps cannot open are left alone now.
- Before Android 15, App Zygotes are not allowed to open the copies of the ROM's overlays, so isolated services such as the pages of Chrome could not start.
- The ROM's overlays stayed visible in the first boot after the installation, until an app with an App Zygote had run.
- `Build.PRODUCT` kept the name of the ROM's product, such as `lineage_tegu`, in apps that Zygisk leaves out. Zygote gets the clean name now.
- With NyaZygisk, the module did not recognize App Zygotes, so the files of the ROM's overlays stayed visible.
- If Zygisk leaves out apps, the description of the module tells so. Before, only the log did.
- An app that was opened right after the unlock found some of the ROM's services and properties for a few seconds.
- The library could not be loaded on kernels with pages of 16 KiB.
- `patchs/add_sus_lineage_hide.sh` stopped on Linux 5.15 and later.
- `patchs/selinux_hide_expand.sh` only fitted ReSukiSU. It now also patches KernelSU, KernelSU Next and SukiSU.
- An update from 4.0 emptied the lists of properties.
- `ro.vendor.build.security_patch` is left alone. No app can read it, but the keystore does, and could refuse keys after a restart.
- New users and work profiles got no default ringtone, because Android itself saw the changed `ro.config.ringtone`, too.
- The Settings app no longer showed the version of the ROM, and the ROM's updater lacked the properties for its search.
- `libstagefright.so` from before an OTA is no longer used. With NoMount or Hybrid Mount all processes get the changed library, so memory and file agree.
- `ro.boot.vbmeta.avb_version`, `hash_alg` and `size` replaced the real values of the device, and properties that a stock build lacks were created.
- Placeholders such as `_______` in lists of services and features gave the ROM away; the entries are now missing.
- Rebuilding all property areas could make running processes read wrong values. Only empty areas are rebuilt.
- Users of versions 2.0 to 4.0 are offered this update, since versionCode 22 follows their versionCode 21.
- `org.lineageos.jelly` is no longer disabled. If an earlier version or 4.0 has done so, the installation enables it again, also after that version was removed. If you have disabled it yourself, it stays disabled.

### 中文

#### 新增

- 在设备上通过签名证书、软件包、服务和属性识别属于 ROM 的内容；无需针对特定机型维护列表，也适用于其他自定义 ROM。
- 对普通应用隐藏 ROM 的软件包、权限、feature、provider、服务、签名证书、类和文件。
- `system_server` 自行过滤返回结果，因此 native 代码以及 `cmd package`、`pm`、`service list` 等命令也能得到过滤后的结果；`cmd`/`service` 包装脚本和 OnePlus 8T 的记录列表已移除。
- 对于原厂系统也拥有、但内容提到 ROM 的文件，不再显示为缺失，而是显示为中性副本。
- WebUI 显示各组件是否正常工作。新增 `rom_names` 与 `susfs_visible_packages` 设置，`prop_fix_switch` 默认开启。
- 支持 32 位设备的辅助工具。

#### 修复

- 在没有 32 位 `zygote` 的设备上，`boot-completed.sh` 会死等并占满一个 CPU 核心，且永远不会隐藏模块自身的库。
- 任意应用都可以找到 `/data/system/lineage_hide`；该目录不再使用，并会被清理。
- `/proc/self/environ` 与 `getenv()` 会暴露 `org.lineageos.platform.jar`，而每个应用都会从 `SYSTEMSERVERCLASSPATH` 继承它。
- `hasSigningCertificate()` 会告诉所有应用系统是否包含某个 ROM 的证书。
- 按 app ID 查询的应用可以得知 ROM 应用的权限与标记；`Context.checkPermission()` 和 `PermissionManager.checkPermissionForPreflight()` 会暴露 ROM 是否声明了某个权限。
- LineageOS 允许所有应用查找其 `profile` 服务，native 代码也能查到；现在会生成 SELinux 规则收回该权限。
- ROM 应用的编译代码，以及 Android 11 之前或目标版本较旧应用的数据目录，会以文件形式可见。
- 使用 SUSFS 2.4 时，`getpriority()` 不再暴露 ROM 应用正在运行。
- 在官方 KernelSU 与其他模块 overlay 共存时，overlay 下的文件可能保持可见。
- 删除属性后会在属性内存中留下空洞并被应用读取；现在共享区域的条目会改用另一名称且不赋值。
- 应用可以从内核日志读取 SUSFS 为它重定向了哪些真实路径；模块现在会在启动时关闭该日志。
- Android 17 上，如果 ROM 在 `seapp_contexts` 中有自有条目，所有应用的 native 服务都会崩溃；现在普通应用无法打开的文件不会被处理。
- Android 15 之前，App Zygote 无法打开 ROM overlay 副本，导致 Chrome 页面等隔离服务无法启动。
- 安装后的首次启动中，ROM 的 overlay 会保持可见，直到某个带 App Zygote 的应用运行。
- 在 Zygisk 未加载模块的应用中，`Build.PRODUCT` 仍保留 ROM 产品名（如 `lineage_tegu`）；现在 Zygote 会拿到清理后的名称。
- 使用 NyaZygisk 时模块无法识别 App Zygote，ROM overlay 文件会保持可见。
- 如果 Zygisk 未对某些应用加载模块，模块描述会给出提示；此前只有日志中可见。
- 解锁后立即打开的应用在最初几秒内仍能发现部分 ROM 服务和属性。
- 在页大小为 16 KiB 的内核上无法加载模块库。
- `patchs/add_sus_lineage_hide.sh` 在 Linux 5.15 及更高版本上会失败。
- `patchs/selinux_hide_expand.sh` 原先只适配 ReSukiSU；现在同时支持 KernelSU、KernelSU Next 和 SukiSU。
- 从 4.0 升级会清空属性列表。
- 不再修改 `ro.vendor.build.security_patch`。普通应用虽然读不到它，但 keystore 依赖它，修改后重启可能导致密钥被拒绝。
- 新用户和工作资料没有默认铃声，因为 Android 自身也读取了被修改的 `ro.config.ringtone`。
- Settings 应用不再显示 ROM 版本，ROM 更新器也缺少搜索所需属性。
- OTA 前的 `libstagefright.so` 不会再被使用。启用 NoMount 或 Hybrid Mount 时所有进程都使用修改后的库，内存与磁盘文件保持一致。
- `ro.boot.vbmeta.avb_version`、`hash_alg` 与 `size` 会覆盖设备真实值，原厂系统不存在的属性也会被创建。
- 服务与 feature 列表中的 `_______` 占位符会暴露 ROM；现在对应条目直接缺失。
- 重建全部属性区域可能导致运行中的进程读到错误值；现在只重建空区域。
- 由于 versionCode 22 大于 4.0 的 versionCode 21，2.0 至 4.0 用户现在可以收到本次更新。
- 不再禁用 `org.lineageos.jelly`；如果早期版本或 4.0 曾禁用它，安装时会恢复启用，即使旧版本已卸载。若你自行禁用，则保持禁用。

### Contributors / 贡献者

- [@ciroprogamer](https://github.com/ciroprogamer) for pull requests [#6](https://github.com/3515615107/Lineage_Hide/pull/6) and [#7](https://github.com/3515615107/Lineage_Hide/pull/7).
- 感谢 [@ciroprogamer](https://github.com/ciroprogamer) 提交的 Pull Request [#6](https://github.com/3515615107/Lineage_Hide/pull/6) 与 [#7](https://github.com/3515615107/Lineage_Hide/pull/7)。
