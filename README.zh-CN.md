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

1. 使用 **BakaSU**，启用 **SUSFS**，并安装可在内核中重定向路径的元模块：
   Hybrid Mount（`meta-hybrid_mount`）或 NoMount；两者都没有时，
   `libstagefright.so` 会保留一个 ROM 符号；安装器根据系统属性判断语言并只显示对应语言的提示，同时动态写入中文或英文的
   `module.prop` `description`；
2. 在 BakaSU 模块管理器中刷入 `Lineage_Hide.zip` 并重启。模块要求
   **Android 15（API 35）及以上**；安装器还会检查内核配置项
   `CONFIG_KSU_SUSFS_LINEAGE_HIDE=y`（仅提示）与
   `CONFIG_KSU_SELINUX_HIDE_EXPAND=y`，后者缺失时可按音量键跳转到补丁页面；
   30 秒无操作自动跳过；
3. 需要可用的 Zygisk 实现（BakaSU / KernelSU 上为 Zygisk Next），并按下文
   「Zygisk Next 重要配置」设置三项开关；
4. 完整隐藏还需要 `scripts/kernel_patch/` 下的两个内核补丁，见下文；集成内核时
   建议选择 BakaSU 的 **`main`** 分支，以获得最大兼容性支持；
5. 安装时会检查模块更新，更新后必须重启；版本变更见
   [changelog.md](changelog.md)。

## 兼容性

- **需搭配 BakaSU + SUSFS + Hybrid Mount（VFS）或 NoMount**：
  - 支持 KernelSU、APatch 及其分支，不支持 Magisk。完全没有 SUSFS 时安装器会中止；
    SUSFS 无响应时给出警告（部分 root 管理器提供开关）。没有 `ksu_susfs` 时使用
    `ksud susfs`；
  - Hybrid Mount 需为 6.2.1 或更新版本，且必须通过 `hybrid-mount vfs-doctor` 检查；安装器会用
    `default_mode = "vfs"` 写入 `/data/adb/hybrid-mount/config.toml`。
    NoMount 无需配置。两者均不可用时，安装器给出警告并跳过依赖它们的部分；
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
  - 安装时扫描 `/product`、`/system`、`/system_ext`、`/vendor`、`/odm` 下所有
    `build.prop`：`userdebug` 改为 `user`，`ro.product.*.model` 归一到当前机型
    （保留原厂值 `mainline`），`*.build.fingerprint` 统一为 ROM 自带的原厂指纹，
    `ro.build.description` 与之保持一致，`ro.product.product.device` 设为
    `ro.lineage.device`，`ro.vendor.build.security_patch` 设为当前安全补丁日期。
    仅当 ROM 没有自带原厂指纹时，才按
    `<brand>/<name>/<device>:<release>/<id>/<incremental>:user/release-keys`
    生成。原文件备份在 `/data/adb/lineage_hide/backup`。只读文件保持不变，属性
    始终会在开机时修正；
  - 使用内置 C++ `rename_symbol` 工具先把 `libstagefright.so` 改写输出到临时暂存
    目录；只有返回成功、输出非空且不再包含目标符号的副本才会移入模块安装目录，
    APEX 副本由 `post-mount.sh` 以 VFS 规则注册。无论改写是否成功，都不会隐藏该库。
    OTA 之后副本与系统不再匹配，`post-fs-data.sh` 会将其移除，`boot-completed.sh`
    随后改写新的库，下次启动生效；
  - 如果存在 `/data/adb/modules/tricky_store/classes.dex`，安装器会用内置
    C++ `patch_osversion` 工具把 TEESimulator-RS 的 Tag 705 `osVersion` 回退值
    改为 `<Android 大版本>0000`，原文件保存在 `/data/adb/lineage_hide/backup`；
  - 把系统应用清单写入模块目录下的 `config.json`；4.0 及更早版本会禁用浏览器
    `org.lineageos.jelly`，更新时会重新启用；
  - 搜索 ROM 文件，使其从首次开机起即被隐藏；
  - 卸载模块时会恢复被修改的文件（期间已被更新替换的除外）；
- **SUSFS 的 UID 过滤器只有一份，由所有模块共用**，本模块每次开机都会覆盖它。
  其他模块需要放行的软件包请在 WebUI 中添加（`config.json` 的
  `susfs_visible_packages`）。
  如果过滤器在开机后五分钟内被替换，本模块会重新设置，否则 ROM 自带应用将无法访问自己的文件；
- **Sensitive Props Mod（`sensitive_props`）与本模块冲突**。测试版本为 v6.6.0-hexpatch，
  其 `service.sh` 在解锁后以及此后每小时，通过改写内存中属性名的一部分来“删除”已知 ROM 的属性，
  该部分之下的所有属性会一并失效：测试中以此方式删除 `ro.boottime.adb_root` 与
  `init.svc_debug_pid.adb_root` 后，另有约 300 个属性无法再按名称查询，却仍出现在列表中，
  这本身就是痕迹。
  - 本模块会先行删除 ROM 属性，使其无可删除，并能处理其留下的残余；但无法修复已损坏的属性，
    重启后即可恢复；
  - 建议避免功能重叠：较新的源码为该清理功能提供了开关，即
    `/data/adb/modules/sensitive_props/config.prop` 中的 `propscleaner_cron=false`。
    两者版本号相同；如果文件中没有这一行，请在 root 管理器中停用该模块；
  - 其他以 “hexpatch” 或 “stealth delete” 方式删除属性的工具可能有同样的影响；
- 安装模块后如果模块挂载或 `/system/bin/service` / `/system/bin/pm` 路径仍暴露，
  需要安装元模块（MetaModule）：
  <https://kernelsu.org/guide/metamodule.html>；
- 一加欧版机型请安装官方“软件商店”，否则部分应用的特征检查会命中：
  <https://www.oppomobile.com/m/store.html>；
- **部分软件无法打开**：请改用这个 Zygisk Next 版本
  <https://t.me/c/2022002916/124739>（仅频道成员可见）
  （新版 Zygisk 注入实现在 360 加壳应用上存在自旋问题），并按
  「Zygisk Next 重要配置」设置管理器；

## 恢复

如果没有任何应用能在模块启用时存活（此时也没有键盘可用于解锁），模块会从下次启动起自动停用，
并在模块管理器中说明。无论重启设备多少次，都不会因此停用模块。如果 Zygisk 没有加载模块，
模块管理器中同样会给出提示。

安装后如果设备无法启动或应用异常：

- 出现第一屏后连续按音量下键三次以上，KernelSU 会进入安全模式并停用所有模块；
- 有 root shell 时（例如通过 adb）执行 `ksud module disable lineage_hide` 后重启；
- WebUI 的「日志」页，或以 root 执行 `logcat -d -s lineage_hide`，可查看启动脚本跳过的
  内容与原因。

停用模块后，系统分区上的修改不会影响启动；卸载模块会恢复被修改的文件。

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

- `boot-completed.sh` 每次开机刷新 `system_packages`，并调用系统提供的 `ksu_susfs`：
  - 把带 ROM 关键词的文件注册为 `add_sus_path_loop`，使目录列表与路径查询对应用不可见；
  - 把文件映射与 idmap 注册为 `add_sus_map`，使其从应用 `/proc/self/maps` 中消失；
  - 用 `resetprop` 删除或清洗含 `lineage` 的系统属性；
  - 隐藏模块自身的 `zygisk/arm64-v8a.so`、`zygisk/armeabi-v7a.so` 与 Zygisk 库；
    部分 Zygisk 实现会把库复制到匿名内存，此时库会改为从已隐藏的文件映射自身代码，
    不留下没有对应文件的可执行内存；
  - 如果没有工具响应，但内核模块（LKM）提供 `/proc/susfs_path` 与 `/proc/susfs_map`，
    则写入这两个文件；
- SUSFS 版本支持的功能通过实际测试确定，而非假定：早期工具对不认识的命令同样返回成功，因此只有当
  文件确实对普通应用隐藏、而对 ROM 自带应用可见时，UID 过滤器才算有效。从 2.4.0 起使用 SUSFS
  重定向文件（更早的版本会重定向所有进程，或存在可能使内核崩溃的错误），否则使用 NoMount；
- 从 zygote 继承的 fd 的 readlink 目标（`/proc/<pid>/fd/*`）由 Zygisk 部分替换，
  见下文「继承的描述符」。`scripts/kernel_patch/add_sus_lineage_hide.sh` 内核补丁
  额外覆盖 `maps` 以及模块未运行的进程；SUSFS 单独不会改写它们。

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
| ServiceManager 服务 | `BinderProxy.transactNative` JNI hook；枚举/调试回复替换为过滤后的副本；应用发起的直接 lookup 在私有请求副本中等长改写。涵盖名称或接口带有 ROM 名称的服务，例如 `profile` |
| 资源包 | 应用通过 AssetManager 按名称/ID 查询 ROM 的资源包（例如 `lineageos.platform`）时，按不存在处理 |
| 系统 feature 与共享库 | 改写 `hasSystemFeature` 请求（包括 native 代码的请求）；从列表中移除 ROM 的 feature 与共享库 |
| 已安装软件包 | PackageManager、LauncherApps、AppWidget、输入法、拼写检查、无障碍、device idle、备份、使用情况统计与 WebView 服务的回复中不再包含 ROM 自带的软件包；请求中若指定了这些包名（包括启动或绑定组件）则被改写，由服务端按“未知软件包”回答。仍可见的软件包中，overlay 路径、ROM 权限与 ROM 添加的组件也会被移除。如果只有被隐藏的应用能处理某个 intent（例如相机），则以系统的应用选择器代替，intent 仍可正常使用 |
| 签名证书 | 主体为 ROM 的证书替换为结构完整的设备厂商证书，密钥与摘要均不同 |
| 框架资源与类 | 指向 ROM 应用的字符串与资源路径、ROM 添加的类，以及 `SYSTEMSERVERCLASSPATH` 中的 ROM jar |
| 文件 | 由 SUSFS 对普通应用隐藏；原厂系统同样具有的文件重定向到大小相同的中性副本 |
| native 代码与命令 | `system_server` 对其回复应用相同规则（软件包、feature、权限、`cmd package`、`cmd settings`），因此 native 代码得到的回答与 Java 代码相同 |
| 服务列表 | `service`、`cmd`、`dumpsys` 的列表中不再有 ROM 服务；服务仍可正常使用 |
| 属性索引 | `/dev/__properties__/property_info` 及 `appcompat_override` 中的对应文件不再包含 ROM 的属性，以及 ROM 添加的 SELinux 类型；各属性区域中也不再留有已删除属性的名称 |
| 权限与设置提供者 | ROM 权限的 `getPermissionInfo`，以及所有能判断 `lineagesettings` 等提供者是否存在的途径（查找、监听、查询类型或权限、在 intent 中授予访问权限），表现与不存在时一致 |
| 继承的描述符 | 把 zygote 持有的带 ROM 名称的 APK 换成随机名称的副本 |
| `android.os.Build` | 更新 zygote 在属性修正之前缓存的字段 |
| 受保护广播 | 复制外发 `IActivityManager` 广播请求并等长替换 ROM 的 Action |
| 反射常量 | `AssetManager` 中带有 ROM 名称的常量（例如 `LINEAGE_APK_PATH`）从 `getDeclaredField`/`getField`/`getDeclaredFields` 系列中移除（仅对 `AssetManager` 生效） |
| `Build.HARDWARE` | 当 `config.json` 的 `build_hardware` 非空时，被注入的应用进程会把 `android.os.Build.HARDWARE` 覆盖为该值 |

所有进程内通道只作用于被注入的应用进程，且不写 Binder 回复缓冲区；请求中被替换的
名称保持长度不变。`system_server` 启用过滤时，应用不再处理其回复，因此不会重复过滤。

软件包清单在开机时生成，保存在模块目录的 `hidden_packages.txt` 中。清单只可能包含
系统软件包，因此用户安装的应用不会因为名称相似而被隐藏。`cmd package` 的输出是文本：
其中会列出这类应用，但会去除其他提到与 ROM 软件包开头相同（例如 `org.lineageos.`）的行。

### 哪些内容属于 ROM

模块不包含针对某个 ROM 的软件包、服务或文件清单。安装器以及每次开机时的
`boot-completed.sh` 直接询问设备（`RomPackages.java`）：

- **名称**取自 `android` 软件包的证书、`ro.build.flavor`，以及与构建属性同名的软件包；
  设备上的软件包也使用该名称、而 Android 自身不使用时才算数。同时也是普通单词的名称（例如
  “evolution”）只有作为其他名称中的完整单词时才算数，且不适用于厂商自己的属性，例如 `org.evolution.settings` 算数，`vendor.battery.voltage` 不算。
  `config.json` 的 `rom_names` 用于补充无法这样得到的名称：LineageOS 从其他项目
  引入的部分（例如 Seedvault），以及相关 ROM 的名称；
- **ROM 软件包**指带有这些名称的系统软件包，以及使用 ROM 密钥签名、但名称既不属于 Android、
  也未被厂商提供的 vendor 分区使用的系统软件包。运行厂商原版系统的设备没有这些特征；
- **隐藏**这些软件包、带有这些名称的服务与 feature，以及与之相关的资源包、广播、权限与
  属性类型；
- **ROM 自带应用**指带有 ROM 签名的软件包，以及 APEX 模块中的 Android 组件，它们仍能看到
  全部内容；
- **其他应用启动所必需的文件**（例如共享库）无论名称如何都保持可见；
- **原厂系统同样具有的文件**不会缺失：应用读到的是中性副本，JAR 副本的校验和同样正确。
  配置文件只有在内容全部属于 ROM 时才会被隐藏。

只有应用自身的代码找不到 ROM 的类、服务、提供者与资源；同一进程中 Android 自身的代码仍可
找到，因为 ROM 可能在任何应用的进程中依赖它们。

### system_server 中的过滤

应用进程内的钩子只覆盖框架的 Java 类，native 代码可以绕过它们直接询问
`system_server`。因此 Zygisk 部分也在 `system_server` 中运行：当 `package` 等服务向
Android 的 service manager 注册时，由一个包装对象代替。系统、root 与 ROM 自带应用的
调用原样转交，其他应用的调用则适用与钩子相同的规则。

`system_server` 内部的代码（包括 Android 自身与 HMA-OSS 等模块）依赖服务的类型，因此绝不能
得到包装对象。服务与包装对象只在 Binder 对象离开或进入该进程时互换，为此挂钩框架的四个 JNI
方法：写入与读取 Binder 对象的两个方法、发出 Binder 调用（用于注册服务）的方法，以及
`ServiceManager.waitForService()` 的方法。模块不修改任何服务的方法。

这里出错可能导致设备无法启动。因此在 `system_server` 启用过滤之前，模块的 root
companion 会把 `starting` 写入模块目录的 `system_filter`，待设备解锁并使用三分钟后改为
`on`。如果下次启动时仍是 `starting`，则该次启动停用过滤（`off 1`），由应用内的钩子尽可能
过滤，与旧版本相同，再下一次启动会重试。已确认的 `system_server` 如果在同一次开机中一天之内
崩溃，同样算一次失败。Android 启动完成（`booted`）之后，只有日志中记录的崩溃才算失败；
重启设备或仅重启 Android（即使在锁屏界面）都不算。两次失败之间没有稳定运行时（`off 2`），
过滤会暂停四次开机后再重试；之后每次失败都会使暂停次数加倍，最多 64 次。WebUI 会显示当前状态。

只有当 `boot-completed.sh` 以某个已安装应用的身份查询软件包并得到过滤后的回复
（`system_filter_checked`）之后，应用才会依赖该过滤；在此之前，或检查因任何原因失败时，
由应用自行过滤。OTA 之后该过滤会停用一次开机，直到模块检查过新的框架。

### 仍然可见的内容

- native 代码可以向 service manager 请求调试信息，其中列出所有服务；也可以查找 LineageOS
  允许所有应用使用的 `profile` 服务。`system_server` 停用过滤期间，native 代码与 `cmd`
  还能看到软件包；
- 获得通知读取或屏幕读取（无障碍）权限的应用，能看到 ROM 自带应用在其中显示的内容。在部分
  较旧的 Android 版本上，拥有使用情况访问权限的应用能在使用事件中找到 ROM 自带应用；
- AOSP 组件的 APK 由 ROM 签名，且必须保持可读；自行解析 `framework-res.apk` 或
  `framework.jar` 的应用仍能找到证书或 ROM 专有字符串。`libandroidfw.so`、
  `libandroid_runtime.so` 与 `linker64` 同理：每个进程的内存中都有它们，文件与内存
  不一致反而比字符串更容易被发现；
- 开机后如果修改过 LineageOS 设置，`sys.lineage_settings_*_version` 会重新出现。
  再次删除会使 ROM 自带应用读到过期设置。在与其他属性共用的区域中，删除属性留下的空洞
  会保留，因为消除它需要移动正在使用的属性；
- native 代码可以用 `FindClass` 查找 ROM 类；让 Android 自身的代码代为查找的应用同样可以；
- 仅有被隐藏的应用能拍照或录音时，`queryIntentActivities` 返回系统的应用选择器，否则应用
  会找不到相机；原厂设备返回的则是相机应用。安装其他相机应用即可避免；
- 应用可以发现继承的描述符名称像 overlay 的 idmap，内容却是 APK；
- 替换名称后的证书与其自身签名不再匹配。验证系统应用证书的应用能发现证书被修改过，但无法得知
  原来的内容；
- 如果应用知道名称，就可以打开、监听和查询 ROM 应用对所有应用开放的提供者；否则它将无法打开
  这类应用分享的文件；
- 如果 ROM 以普通单词命名，而厂商的属性也使用该单词（例如 “voltage”），属性索引中会保留该单词；
- 内核版本字符串，以及构建主机与日期（`ro.build.host`、`ro.build.date`），如果它们指向的是
  ROM 作者而非 ROM 名称；
- App Zygote 可以查询 `adbroot` 等 SELinux 类型，只有
  [内核补丁](#kernelsu-selinux-状态加固)能够拒绝；
- 原厂 Pixel 没有的 AOSP 应用，以及缺少的 Google 应用。

## 注入范围与配置

模块在满足以下条件时注入一个进程：

1. uid 属于应用范围（`>= 10000`）；
2. 其包名既不在系统包清单中，也不是当前桌面，且未在 `config.json` 中被排除。

包名取自应用的数据目录；进程名由应用自行决定，不能作为依据。隔离进程使用独立的用户 ID，
始终按普通应用处理；没有数据目录的 App Zygote 也是如此。

系统应用列表与用户排除项保存在模块根目录的 `config.json`：

- `system_packages`：由 `customize.sh` 从 `pm list packages -s` 与当前桌面生成，
  并在每次开机时由 `boot-completed.sh` 自动刷新；列表中的包视为系统应用；
- `exclude_packages`：额外排除、不注入的三方应用包名。它们能看到 ROM，但看不到
  SUSFS 隐藏的文件。`system_server` 在启动时读取该列表，修改后需重启手机；
- `rom_names`：ROM 及其组成部分的名称（小写，至少四个字符），补充设备自身提供的信息，见“哪些内容属于 ROM”；
- `build_hardware`：可选的 `Build.HARDWARE` 覆盖值，作用于被注入的应用进程
  （留空保持原值）；
- `susfs_find_roots`、`susfs_find_patterns`、`susfs_hide_paths`：在
  `boot-completed.sh` 自动检测的路径之外额外隐藏的路径。此处的
  `libstagefright.so` 会被忽略，因为隐藏它会破坏应用；
- `susfs_visible_packages`：SUSFS 不对其隐藏任何文件的应用，例如备份工具。它们也会
  看到其他模块隐藏的 root 痕迹。

更新模块时（包括从 4.0 更新），您在这些列表中添加和删除的内容会保留，同时加入新的默认值。

如果 `config.json` 缺失、无效或 `system_packages` 为空，模块无法区分系统应用与其他应用，
因此不会在任何应用中生效。`FORCE_DENYLIST_UNMOUNT` 只对普通应用启用，不包括已授予 root 的应用与
App Zygote。

SUSFS 过滤器的范围更小，因为被放行的软件包能看到所有模块隐藏的内容：随 ROM 一起构建的
软件包、当前桌面，以及 `susfs_visible_packages` 中的软件包。Google 自家的应用（例如 Play
服务与 Play 商店）签名不同，不会被放行，因为它们会检查设备完整性。

ROM 自带应用只为一个目的而注入：`SystemProperties.get()` 返回 `boot-completed.sh`
对其他应用删除的值。否则 LineageOS 更新器请求服务器时会缺少设备名称。

模块内置 WebUI（`webroot/index.html`），底部提供四个标签页：

- **概览**：系统信息、安装结果与运行时实现状态、5 个 Zygisk Hidden 通道以及
  SUSFS 信息；
- **配置**：以约三行高度可滚动的列表勾选排除注册钩子的三方应用，勾选后立即
  保存 `exclude_packages`（重启手机生效）；提供 `Build.HARDWARE` 覆盖输入框；
  下方编辑 SUSFS 路径扫描根目录、通配符、隐藏路径与放行应用，各卡片右上角的圆形保存
  按钮会保存配置并立即调用 `hide-files.sh --now` 重新注册隐藏；
- **日志**：自动复查 `boot-completed.sh` 开机规则并显示逐项结果，同时实时累积
  显示 `lineage_hide` logcat 日志；
- **主题**：完整的 Material 主题调整（跟随系统/浅色/深色、系统 Monet/自定义
  种子颜色、对比度、圆角缩放与调色板预览）。

`system_packages` 由开机脚本自动刷新，WebUI 不管理该系统应用列表。WebUI 会识别
系统语言：中文环境显示中文，非中文环境统一显示英文。运行时 `jq` 会直接安装到
模块目录中，供 `boot-completed.sh` 与 WebUI 相关功能使用。

## 安装与启动集成

持久化的系统文件修改在安装阶段（`customize.sh`）完成：校验 SUSFS、VFS 后端与
内核配置项、检查更新、卸载旧挂载规则、释放脚本 / 工具 / Zygisk 库、
合并旧的 `config.json`、改写 `libstagefright.so`、把模块的
Hybrid Mount 挂载模式设置为 `vfs`、创建描述符副本、修正
`/product`、`/system`、`/system_ext`、`/vendor`、`/odm` 下的 `build.prop`、可选
修补 Tricky Store 的 `classes.dex`、安装 WebUI 与运行时 `jq`，并搜索 ROM 文件。`post-fs-data.sh` 在挂载之前（APatch 上为挂载之后）按当前 ROM 校验副本与改写后的库，
并列出从 `system_server` 获得未过滤回复的应用。`boot-completed.sh` 刷新 `system_packages` 并处理运行时状态，其中
属性部分位于 `properties.sh`：

1. 等待 CE 存储（`sys.user.0.ce_available`），并刷新软件包清单；
2. 伪装 bootloader / verified boot 状态：`ro.boot.flash.locked=1`、`ro.boot.verifiedbootstate=green`、
   `ro.boot.vbmeta.device_state=locked`；`ro.boot.vbmeta.{avb_version,hash_alg,size}`
   仅在缺失时补齐。`ro.debuggable`、`ro.force.debuggable`、`ro.secure`、
   `ro.adb.secure`、`ro.build.type`、`ro.build.tags`、recovery 状态的
   `ro.bootmode` 与 `ro.config.ringtone` 仅在存在时修正。`ro.rom.version`、`ro.build.version.ota`、
   `ro.build.ota.versionname` 只在 OnePlus、OPPO、realme 上补充；
3. 替换其余属性值中的 `userdebug`、`test-keys`、`dev-keys`，设置
   `ro.product.*.model`、所有 `*.build.fingerprint`、
   `ro.build.description`、`ro.product.product.device` 与 `ro.vendor.build.security_patch`，使 build id 与
   incremental 和指纹一致，并删除名称含 ROM 名称的系统属性或清洗其值。
   已经正确的属性不会被写入。删除属性会留下空洞，因此不含其他属性的区域会被重建；
   随后替换两个属性索引与各区域中的名称；
4. 如果 `system_server` 本次停用了过滤，则写入日志；并以不带 dump 优先级的方式重新注册
   其他进程提供的 ROM 服务，使其不再出现在 `service list`、`cmd -l` 与 `dumpsys -l` 中；
5. 把 SUSFS 的 UID 过滤器设置为上述软件包，并对其余应用隐藏：ROM 软件包所在
   目录、各系统分区与 `/data/resource-cache` 中以 ROM 命名的条目、`config.json`
   中的匹配项与路径（默认为 `addon.d`、LineageOS 更新目录、`/data/adbroot`、
   `sqlite3`、`/data/ssh` 与更新脚本），以及只有 ROM
   才有的配置文件。原厂系统同样具有的文件不能缺失：配置、许可声明、`services.jar` 与系统
   编译代码会重定向（`add_open_redirect`）到大小相同、内容已中性化的副本；列出 ROM 库
   文件名的文件，以及每个进程内存中都有的文件除外。在 Pixel 9a 上副本约占 55 MB；
   存储空间不足时，大文件保持原内容。
   模块自身 native 库与 Zygisk 库会从内存映射中隐藏。没有 UID 过滤器时软件包目录保持可见，
   否则 ROM 自带应用会无法工作。zygote 持有的文件只有在运行中的进程证明副本已生效、
   没有其他进程仍持有原文件，且模块曾在 App Zygote 中运行后才会隐藏：并非每个 Zygisk 都会在其中加载
   模块，否则浏览器的标签页等会崩溃。该证明在 Zygisk 更新之前一直有效。以上由 `hide-files.sh` 完成：它在独立的挂载命名空间中搜索，并去掉其他
   模块覆盖在 ROM 文件上的挂载，因为 Zygisk 同样会对普通应用移除这些挂载。搜索结果会
   保存下来，下次开机时由 `service.sh` 在解锁之前隐藏相同的文件。
   首个列表由安装器生成。OTA 之后沿用旧版本的列表并更新副本；新出现的文件在解锁后隐藏。
   `libstagefright.so` 永远不会被隐藏：系统库依赖它，隐藏会破坏流媒体
   播放，并使 `app_process`（以及 Termux:X11）无法启动；
6. `sepolicy.rule` 移除只有调试版本才有的 `shell` 到 `su` 域的转换；root 方案使用自己的域；
7. `post-mount.sh` 对模块 `apex/` 目录下的所有改写文件调用
   Hybrid Mount（`vfs rule add`）或 NoMount（`nm rule add`）注册 VFS 规则。

卸载模块时由 `uninstall.sh` 还原持久化修改。

### 继承的描述符

zygote 会一直打开 `/vendor/overlay/LineageSdkOverlay*.apk`、
`/system/framework/org.lineageos.platform-res.apk` 等 APK，所有应用都会继承它们。
只隐藏路径有两个问题：读取 `/proc/self/fd` 仍能看到名称；App Zygote 需要按路径重新
打开继承的文件，会因此崩溃。

因此安装器把这些文件以随机名称复制到 `/data/resource-cache`，模块目录中的
`fd_aliases` 记录原文件与副本的对应关系。进程 specialize 时，模块打开副本并用
`dup3()` 放到同一个描述符编号上，内容、偏移与编号的所有权保持不变。

任何应用都能探测 `/data/resource-cache` 中的路径是否存在，因此副本名称在每台设备上都
不同，并记录在 `/data/adb/lineage_hide/copies`；不再使用的副本由 `post-fs-data.sh` 与
`uninstall.sh` 删除。

> **注意：** 直接改写 `build.prop` 在安装阶段进行，要求当时 system 分区已解锁
> （可读写）。如果分区无法重挂为可写，安装阶段会跳过这些文件改写；
> `boot-completed.sh` 仍会执行上面列出的固定运行时属性伪装和 lineage 属性清理，
> 而 `build.prop` 中的机型、指纹和安全补丁日期需要安装阶段改写才能生效。

`system_server` 中的过滤只针对应用进程（uid ≥ 10000，含其他用户空间），root/shell 仍得到
原始回复；服务列表则对所有进程相同。开机步骤可重复执行，安装器也可安全地重复运行。与进程内钩子不同，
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
`zygisk_file`、`yukizygisk_file`、`kp`，名称含 `lineage`、`livedisplay` 或
`adbroot` 的所有类型，以及 `custom_version_prop`。环境检测应用常借这些探针确认净化后的策略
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
9. **服务列表**：三方应用内 `service list` 与 `dumpsys -l` 不应出现 ROM 服务
   （root/shell 中同样如此）；
10. **cmd 与 pm**：应用内 `pm list packages`、`cmd package list packages` 与
    `cmd -l` 的输出不含 ROM 名称；root/shell 中仍能看到所有软件包；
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
    正常；
13. **Tricky Store**：如安装了 Tricky Store，`classes.dex` 中不再包含
    `160000` 回退值（该值本身正确时除外），Tag 705 `osVersion` 返回
    `<Android 大版本>0000`；
14. **KSU 特权探针**：开启 `selinux_hide` 后，应用内经
    `/sys/fs/selinux/context`、`/sys/fs/selinux/access`、setprocattr 或
    App Zygote `NETLINK_SELINUX` socket 的 `security.selinux` setxattr 探测
    `u:r:adbroot:s0`、`u:r:su:s0`、`u:r:magisk:s0`、`u:r:ksu:s0` 等被拦截
    上下文均返回 `EINVAL`；root/shell 进程不受影响；
15. **抖音**：抖音可正常启动并通过环境检测（见上方演示截图）；
16. **Build.HARDWARE**：当 `config.json` 的 `build_hardware` 非空时，重启后的
    三方应用读取 `android.os.Build.HARDWARE` 返回配置值；留空保持原值；
17. **继承的描述符**：应用内 `/proc/self/fd` 不出现 ROM 名称，使用 App Zygote 的
    应用（例如 Firefox）可正常启动；
18. **相机与更新**：在 Chrome 中上传照片时可选择相机；LineageOS 更新器可以检查更新。

## 设计约束与经验

- **不要写 Binder 回复 Parcel。** 回复可能是指向 binder 缓冲区的 data-reference；
  早期实现在回复里原地改写导致多应用 `Parcel::writeInt32` SIGSEGV，3.2 的
  `listServices` 仍有此问题。现在把回复序列化、过滤后写入自有 Parcel，广播与查询
  改写私有请求副本；软件包相关回复用框架自身的类读取，调用 `setDataSize(0)` 释放
  binder 缓冲区之后才写回；
- **不要 close 资源系统持有的 fd。** 从 zygote 继承的 overlay/platform-res fd 归
  `ZipArchive` 所有，外部 `close()` 触发 fdsan 直接 SIGABRT；用 `dup3()` 放到同一
  编号上则不改变所有者；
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
  64 位与 32 位的 system 和 APEX 副本；`post-mount.sh` 通过 VFS 规则
  接管 APEX 副本。库对应用和 SUSFS 保持可见，避免隐藏导致的流媒体与
  Termux:X11 故障；改写失败时原库保持原样且可见；
- **不要在 `boot-completed` 之前修改构建属性。** LineageOS 用各分区指纹与
  `ro.build.version.incremental` 计算包缓存标识；在 `system_server` 启动前修改，
  会使每次开机都被当成 OTA；
- **不使用会暴露挂载的后端。** `common.sh` 封装了 Hybrid Mount 与 NoMount；
  释放前卸载旧规则，使用 Hybrid Mount 时用内置 `yq` 写入
  `default_mode = "vfs"`；
- **应用能读到的内容不应暴露模块本身。** 代替程序的脚本、注释与固定文件名比 ROM 更
  容易被发现。
- **在源头过滤。** `system_server` 没有说出的内容，就不需要在应用可能运行的每个程序中再
  过滤。被替换的命令比它们隐藏的内容更容易被发现，而且原始程序始终可以访问。
- **包装服务，而不是修改服务。** 挂钩的 JNI 方法多年未变；PackageManager 的方法则随每个
  Android 版本变化。包装对象只存在于 `system_server` 之外：Android 自身会把
  `getService("package")` 转换为服务的类型，如果失败，桌面将无法启动。
- **先设置 SUSFS 过滤器，再隐藏软件包目录。** SUSFS 对所有应用 UID 隐藏路径，
  包括 ROM 自带应用与桌面。
- **没有副本时不要隐藏 zygote 持有的文件。** 这包括框架的所有静态 overlay，而不只是
  名称含 `lineage` 的文件；缺少任何一个都会使所有 App Zygote（例如 Firefox）无法
  启动。
- **内置工具离线可用。** `curl`、`jq`、`yq` 以及 C++ 构建工具
  （`rename_symbol`、`patch_osversion`）随模块 ZIP 同时分发 `_arm` / `_arm64`
  两套资源，安装器按 `$ARCH` 选择对应组合，安装与打补丁不依赖设备端工具；
  外部二进制来源与校验值记录在 `modules/local/README.zh-CN.md`。
- **未打内核补丁时**，native 扫描器仍可能从应用进程观察到 ROM 文件、映射与属性。

## 目录结构

```
modules/                     Magisk/KernelSU 模块源码
  module.prop                模块标识（id=lineage_hide）
  config.json                设置：软件包列表、build_hardware、ROM 名称、SUSFS 数组；由 WebUI 编辑
  defaults_4.0.json          4.0 自带的默认设置，用于从该版本更新
  webroot/index.html         模块 WebUI（概览/配置/日志/主题标签页）
  build.gradle.kts           Gradle 构建；指向 zygisk/main/cpp 与 zygisk/main/java
  customize.sh               安装脚本（校验、VFS 配置、build.prop、暂存 stagefright、Tricky Store）
  common.sh                  各脚本共用函数（配置、VFS 后端、指纹、副本、ROM 文件）
  post-fs-data.sh            使副本与改写后的库与当前 ROM 保持一致
  post-mount.sh              挂载后脚本：注册 APEX libstagefright 副本
  service.sh                 隐藏上次开机找到的文件
  boot-completed.sh          启动完成阶段：刷新 system_packages、属性与服务
  hide-files.sh              查找 ROM 文件并用 ksu_susfs 隐藏
  sepolicy.rule              用户版本没有的 SELinux 规则
  properties.sh              属性伪装，boot-completed.sh 的一部分
  uninstall.sh               还原 build.prop 与 Tricky Store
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
      binder_hook.{h,cpp}    BinderProxy JNI 钩子与事务过滤规则表
      parcel_codec.{h,cpp}   过滤序列化后的回复
      package_filter.{h,cpp} 回复中的软件包、组件与证书
      rom_packages.{h,cpp}   根据 boot-completed.sh 写入的清单判断哪些内容属于 ROM
      caller.{h,cpp}         判断查询来自应用还是 Android 自身的代码
      cert_scrub.{h,cpp}     带有 ROM 名称的证书
      environment.{h,cpp}    环境变量
      property_restore.{h,cpp} 为 ROM 自带应用还原真实属性值
      server_filter.{h,cpp}  system_server 中的同一套过滤
      start_guard.{h,cpp}    启动失败后停用上述过滤
      shell_filter.{h,cpp}   cmd 的参数与输出
      fd_alias.{h,cpp}       继承描述符的副本替换
      build_fields.{h,cpp}   android.os.Build 字段
      service_cache.{h,cpp}  sCache 清理
      resource_hook.{h,cpp}  隐藏资源包、资源路径与框架字符串
      reflection_filter.{h,cpp} LINEAGE_APK_PATH 反射与 ROM 类
      log.{h,cpp}            日志（经 root companion 输出到 logcat，tag 为 lineage_hide）
    java/                    classes.dex：包装类 FilteredService，以及 boot-completed.sh 使用的 RomPackages 与 HideServices
scripts/
  package.sh                 打包 Lineage_Hide.zip（仅开发用，不打包进 ZIP）
  verify_stealth.sh          ELF 符号与 /proc maps 辅助验证（仅开发用，不打包进 ZIP）
  kernel_patch/
    add_sus_lineage_hide.sh  内核 procfs 路径与 -dirty 后缀清理补丁
    selinux_hide_expand.sh   KernelSU selinux_hide 特权上下文与 setxattr 探针防护
tests/run.sh                 主机测试（native 解析、启动保护与 shell 公共库）
images/                      README 截图（演示、测试结果）
```

## 许可证

Copyright (C) 2026 GitHub@3515615107。

本项目以 GNU General Public License v3.0 发布，详见 [LICENSE](LICENSE)。
