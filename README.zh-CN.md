# Lineage Hide

[English](README.md) | [简体中文](README.zh-CN.md) | [Wiki](https://github.com/3515615107/Lineage_Hide/wiki)

Lineage Hide 是一个 Zygisk + SUSFS 模块，用于在已 root 的 Android 设备上对第三方应用隐藏 LineageOS 以及其他自定义 ROM 的特征。

**搜索关键词 / Search keywords**：Lineage Hide、LineageOS hide module、Zygisk module、
KernelSU、APatch、SUSFS、Zygisk Next、custom ROM hiding、Android 16 / 17.

> **English summary**: Lineage Hide is a Zygisk + SUSFS module that hides
> LineageOS and other custom ROM signals from third-party apps. See
> [README.md](README.md) for the complete English documentation.

## 目录

- [功能特性](#功能特性)
- [兼容性](#兼容性)
- [安装](#安装)
- [隐藏通道](#隐藏通道)
- [配置](#配置)
- [WebUI 行为](#webui-行为)
- [内核补丁](#内核补丁)
- [演示](#演示)
- [故障排查与验证](#故障排查与验证)
- [已知不足](#已知不足)
- [构建](#构建)
- [目录结构](#目录结构)
- [更新](#更新)
- [注意事项](#注意事项)
- [许可证](#许可证)

## 功能特性

- **在设备上识别 ROM** - 安装器和每次启动都会根据 ROM 的签名证书、软件包和系统属性，找出属于该 ROM 的软件包、权限、feature、服务、名称和文件。无需针对特定机型或 ROM 维护列表。在厂商自带系统上，不会因为签名而误隐藏系统内容。
- **在 `system_server` 中过滤** - 普通应用在获得结果之前，服务端就已经去掉了 ROM 的软件包、权限、feature、provider 和服务。这同样覆盖 native 代码以及 `cmd package list packages`、`service list` 等命令；例外情况见[已知不足](#已知不足)。即使 `system_server` 未能从过滤中存活，下次启动时也会不加载该过滤，改由应用内 hook 接管。
- **在应用内过滤** - 通过 hook Binder、`AssetManager`、反射、`Build` 和类加载，覆盖不会离开应用进程的检测。应用内 Android 自身所需的 ROM 内容仍然可见。
- **系统属性** - 删除 ROM 的属性及其在属性索引中的痕迹，并将其余属性改为接近原厂系统的值（`sync_props`、`contains_props`、`prop_fix_switch`）。需要原始值的系统应用（如 Settings、ROM 更新器和媒体提供者）会取回原值。
- **文件** - 使用 SUSFS 对普通应用隐藏 ROM 文件。对于原厂系统同样存在、但内容提到 ROM 的文件，应用会读取中性的副本。预装应用和桌面启动器仍然可以看到全部内容。
- **`libstagefright.so`** - 对启用 NoMount 或 Hybrid Mount 的所有进程移除 LineageOS 添加的符号；否则改写应用读取的文件副本。媒体服务在 OTA 后不会加载过旧的副本。
- **默认安全** - 只有多个应用确实崩溃且没有应用能在启动后存活时，模块才会自动停用。
- **WebUI** - 展示各组件是否正常工作，并编辑配置。支持 Monet 动态取色。
- **内核补丁** - 可选补丁，用于更激进地清理 procfs 路径以及扩展 SELinux 上下文隐藏。

## 兼容性

- KernelSU、APatch 或其分支。Magisk 不会运行本模块需要的启动脚本。
- 需要 Zygisk 实现，例如 NeoZygisk、ReZygisk 或 Zygisk Next。它还必须把模块加载到应用中，因此请关闭 "Enforce DenyList" 或选择 "Unmount only"，并且不要把应用排除在模块之外。被排除在模块之外的应用仍可能看到少量 overlay 文件，其中某些浏览器页面可能因此崩溃。
- 隐藏文件需要 SUSFS：可以集成在内核中并配合安装 `ksu_susfs` 工具的 SUSFS 模块，也可以使用可加载内核模块形式。SUSFS 2.4 及以上会全部隐藏，旧版本和可加载版本只能隐藏一部分。没有 SUSFS 时这些文件会保持可见，WebUI 会给出提示。
- NoMount 或 Hybrid Mount：可选，见上文的 `libstagefright.so`。
- 支持 `arm64-v8a` 或 `armeabi-v7a` 设备。模块已在 Android 16 上使用，并与 Android 10 至 17 的 framework 类进行对比。Android 10 上不会过滤 `system_server`，只在应用内过滤。
- 只有在应用可选内核补丁时才需要 Python 3。

## 安装

1. 从 [latest release](https://github.com/3515615107/Lineage_Hide/releases/latest) 或 Actions artifact 下载 `Lineage_Hide.zip`。
2. 在 KernelSU 或 APatch 的模块管理器中安装该 ZIP。搜索 ROM 文件的过程最长可能需要一分钟。
3. 重启设备。

无需其他操作：模块会在 OTA 后自动适配，更新时会保留已有设置。如果设备无法正常启动，请使用 root 管理器的安全模式；在 KernelSU 中，可在首次开机画面后连续按三次以上音量下键。

如有需要，可应用 [`patchs/`](patchs/) 中的内核补丁以获得更强的隐藏效果。

### 与其他模块共存

**Sensitive Props Mod**（测试版本：6.6.0-hexpatch）也会通过修改内存中的属性名片段来删除 ROM 属性。相同片段的其他属性（测试中约 300 个）在下一次重启前都将无法查询。请在其 `config.prop` 中设置 `propscleaner_cron=false`；如果文件中没有该项，请停用该模块。

## 隐藏通道

| 通道 | 处理方式 |
| --- | --- |
| ROM 识别 | 在设备上根据 ROM 自身签名证书、软件包列表、属性等信息识别属于 ROM 的软件包、权限、feature、provider、服务、签名证书、类名、属性和文件。 |
| 软件包与服务 | `system_server` 过滤 Java 层返回结果、native 命令输出和 `servicemanager` 结果；应用内 Binder hook 处理不会离开应用进程的查询。 |
| 资源与反射 | `AssetManager` 资源查询与反射结果不再暴露 ROM 的资源包和 `LINEAGE_APK_PATH`。 |
| 系统属性 | 删除 ROM 属性及属性索引中的痕迹，并将其余属性调整为原厂系统的值。 |
| 文件与 overlay | SUSFS 隐藏 ROM 文件与映射；原厂系统存在但提到 ROM 的文件显示为中性副本。 |
| `libstagefright.so` | 在 NoMount/Hybrid Mount 下移除 LineageOS 符号，否则在应用读取的副本中改写该符号。 |
| 内核检测 | 可选补丁 `patchs/add_sus_lineage_hide.sh` 和 `patchs/selinux_hide_expand.sh` 用于清理 procfs 路径和 SELinux 上下文探测。 |

## 配置

配置保存在设备的 `/data/adb/modules/lineage_hide/config.json`，可在 WebUI 中编辑。

| 配置项 | 类型 | 说明 |
| --- | --- | --- |
| `exclude_packages` | array | 模块不处理的三方应用包名：它们可以看到 ROM 的软件包和服务。若要同时看到 ROM 文件，还需加入 `susfs_visible_packages`。LineageOS 的 `profile` 服务对所有应用都保持不可见。 |
| `rom_names` | array | 除模块自动识别结果外，用于识别 ROM 的名称。仅在 WebUI 未显示你的 ROM 时需要设置。少于四个字符的名称会被忽略。 |
| `prop_fix_switch` | boolean | 为所有分区统一设置型号、原厂指纹、build ID 和描述，并移除 `userdebug`。默认开启。 |
| `sync_props` | object | 属性名到期望值的映射；启动时若当前值不同则写入。模块自带的条目不会创建设备原本不存在的属性（bootloader 相关属性除外）；用户自行添加的条目会创建。 |
| `contains_props` | object | 属性名到 `[match, replacement]` 的映射；当属性值包含 `match` 时改为 `replacement`。 |
| `susfs_find_roots` | array | 扫描 `susfs_find_patterns` 的根目录。 |
| `susfs_find_patterns` | array | 文件名通配符模式，作为模块自动识别文件的补充。 |
| `susfs_hide_paths` | array | 额外需要隐藏的路径。 |
| `susfs_redir_paths` | array | `[target_path, source_path]` 对：普通应用打开目标路径时读取实际路径。需要 SUSFS 2.4 或更新版本。 |
| `susfs_visible_packages` | array | SUSFS 不会对其隐藏任何内容的应用；它们也会看到其他模块隐藏的内容（例如 root 痕迹）。 |

预装应用和桌面启动器永远不会被过滤，SUSFS 也不会对它们隐藏文件（包括其他模块隐藏的文件）。模块会在启动时识别它们，并记录在模块目录的 `system_packages` 中。

### WebUI 行为

- 编辑配置后会标记为已修改。当页面隐藏、关闭或卸载时，当前 JSON 会原子写入 `config.json`。
- 新增的隐藏路径和重定向路径会立即生效，其余设置需要重启后生效。
- 主题设置保存在 WebView 本地（`localStorage`）。系统 Monet 颜色通过 `cmd overlay dump --user 0 com.android.systemui:dynamic` 读取。

## 内核补丁

[`patchs/`](patchs/) 目录包含可选的内核语义补丁脚本。它们不会随 Magisk 模块刷入，而是在重新编译并刷入内核前修改内核源码。两个脚本都是幂等的，支持 `--check` 和 `--revert`，并会在修改文件旁保留 `*.bak` 备份。

### `patchs/add_sus_lineage_hide.sh`

在 KernelSU/SUSFS 配置菜单中增加 `CONFIG_KSU_SUSFS_LINEAGE_HIDE`。启用后，对隐藏应用进程显示的 procfs 路径进行清理（`lineage` 替换为等长下划线），并去除 `uname -r` 中的 `-dirty` 后缀。Linux 6.12 起 `/proc/PID/maps` 的路径输出方式发生变化，该补丁未覆盖此部分。

```sh
sh patchs/add_sus_lineage_hide.sh /path/to/kernel
sh patchs/add_sus_lineage_hide.sh --check /path/to/kernel
sh patchs/add_sus_lineage_hide.sh --revert /path/to/kernel
```

### `patchs/selinux_hide_expand.sh`

为 KernelSU 的 `selinux_hide` 增加 `CONFIG_KSU_SELINUX_HIDE_EXPAND`。它会阻止应用 UID 进行特权 SELinux 上下文探测，覆盖 socket `setxattr` 路径以及 `ksu_file`、`magisk_file`、`lsposed_file`、`zygisk_file` 和 LineageOS 自有类型等隐藏上下文。

```sh
sh patchs/selinux_hide_expand.sh /path/to/kernel
sh patchs/selinux_hide_expand.sh --check /path/to/kernel
sh patchs/selinux_hide_expand.sh --revert /path/to/kernel
```

应用任一个补丁后都需要重新编译并刷入内核。

## 演示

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
</table>

以上为测试设备上收集的检测器与分屏截图。部分检测器仍会报告 TEE 或 root 相关
异常，这些截图作为测试记录保留，并不表示所有检测器都通过。

## 故障排查与验证

WebUI 顶部的状态会显示哪些组件工作异常。模块日志可通过以下命令查看：

```sh
su -c 'logcat -d -s lineage_hide'
```

如果某个应用无法启动，请在 WebUI 中将其排除，重启后附上上述日志以及 `su -c 'logcat -d -b crash'` 的输出提交 issue。

SUSFS 会在内核日志中记录为某个应用隐藏或重定向的文件路径，而应用可以读取这些日志。因此模块每次启动都会关闭该日志，即使 SUSFS 模块中打开了 "SUSFS Logs"。排查问题时，可执行 `su -c '/data/adb/ksu/bin/ksu_susfs enable_log 1'` 临时开启到下次重启。

### 快速检查

- 打开 WebUI，确认顶部状态显示各组件均正常。
- 在第三方应用中确认 `hasSystemFeature()` 和 `AssetManager` 查询 LineageOS feature/资源时返回不存在，且 `Build.PRODUCT` 不含 ROM 名称。
- 确认普通应用中的 `pm list packages` 和 `service list` 不包含 ROM 的软件包或服务。
- 在 SUSFS 生效时，确认普通应用看不到文件名中包含 `lineage` 的文件。

## 已知不足

- 未应用内核补丁时，native 代码仍可发现 ROM 的 SELinux 类型和内核版本文本。
- `/proc/self/environ` 中 ROM 条目位置会留下等长的零字节。若完全避免需要额外的 SELinux 规则，而该规则本身也可能被应用发现。
- 更换桌面启动器后，第二次重启前仍可能看到 ROM 自带应用。
- 修改 ROM 自身设置后，`sys.lineage_settings_system_version` 之类的属性会存在到下一次重启。
- 像 Termux 某些工具那样自行启动 `app_process` 的应用无法加载 Android 资源（提示 "Failed to create system AssetManager"）：LineageOS 会按名称打开一个对应用隐藏的文件。可将此类应用加入 `susfs_visible_packages`。
- Android 15 之前，以及 Zygisk 不在 `webview_zygote` 中运行模块时，部分 ROM overlay 文件会保持可见，直到某个带 App Zygote 的应用（如 Chrome）运行。否则浏览器页面会崩溃。
- Android 17 起应用可以拥有不经过 Zygisk 启动的 native 服务，这些进程的环境变量仍会暴露 ROM。
- 除非 SUSFS 启用 `set_priority_uid_filter`，否则应用可以查出哪些 app ID 拥有特定权限以及哪些进程正在运行（`getpriority()`）。如果 ROM 应用占用了某个 ID，该 ID 下没有对应包名；在原厂系统上这种情况只出现在 instant app 上，因此不能据此判断具体 ROM。
- Android 12 起 native 代码可以通过 `getServiceDebugInfo()` 向 `servicemanager` 查询全部服务名，以及 ROM 厂商服务接口是否已声明；Java 层得到的是过滤后的结果。
- 系统自带的 APK 和库仍包含 ROM 的证书和部分文本（例如 `framework-res.apk` 和 `Settings.apk`），直接打开这些文件的应用可以发现。修改副本又会破坏签名校验。
- LineageOS 为部分 Google 未提供翻译的语言（如阿斯图里亚斯语）翻译了 Android，并添加了 `/system_ext/bin/htop` 之类普通名称的文件；设备上无法直接判断它们属于 ROM。如检测器会查找这些文件，可将其加入 `susfs_hide_paths`。
- 新用户或工作资料对应的 ROM 应用数据目录在下次重启前对少数旧版应用可见。
- Android 10 至 12 上，通知服务的部分错误文本会透露某个软件包是否存在。
- 应用若扫描整段内存，仍可能找到 ROM 名称，例如应用启动前系统库复制到进程内存中的内容。
- 如果 SUSFS 没有 UID 过滤，ROM 应用的文件会保持可见，否则这些应用无法启动。
- `/system/etc/security/otacerts.zip` 仍包含 ROM 的密钥（虽然文件名不含 ROM 名称），ROM 更新器用它校验更新包。

## 构建

`.github/workflows/build.yml` 工作流在 Ubuntu 上使用 Android NDK `27.2.12479018`、Android SDK CMake `3.22.1`、platform 36 和 build tools 35 构建。

构建产物：

- `liblineage_hide.so`（`arm64-v8a` 与 `armeabi-v7a`）
- `rename_symbol_arm64` / `rename_symbol_arm`
- `patch_osversion_arm64` / `patch_osversion_arm`
- `classes.dex`（供 `system_server` 加载）

工作流会运行 `tests/run.sh`，并从最新 [jqlang/jq](https://github.com/jqlang/jq/releases) release 下载两个 ABI 的 `jq`，打包 `out/Lineage_Hide.zip` 并上传为 Actions artifact。推送以 `v` 开头的 tag 还会创建附带 ZIP 的 GitHub Release。

使用 Android SDK、NDK 和 CMake 在本地构建：

```sh
for abi in arm64-v8a armeabi-v7a; do
  cmake -S modules/zygisk/main/cpp -B "build/$abi" \
    -G "Unix Makefiles" \
    -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI="$abi" \
    -DANDROID_PLATFORM=android-26 \
    -DANDROID_STL=c++_static \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_LIBRARY_OUTPUT_DIRECTORY="$PWD/build/$abi/out"
  cmake --build "build/$abi" --parallel
done
```

将 `jq-linux-arm64` 和 `jq-linux-armhf` 下载为 `modules/bin/jq_arm64` 与 `modules/bin/jq_arm`（工作流中有完整下载命令），然后运行：

```sh
sh scripts/build_dex.sh
sh scripts/package.sh
```

测试需要 BusyBox、`jq`、`xxd` 和 C++ 编译器：

```sh
bash tests/run.sh
```

最终模块 ZIP 位于 `out/Lineage_Hide.zip`。

## 目录结构

```text
.
|-- .github/workflows/build.yml   # GitHub Actions 构建与发布工作流
|-- locales/                      # 语言清单与 15 套语言包
|   |-- languages.json
|   `-- strings/*.xml
|-- patchs/                       # 可选内核源码补丁脚本
|-- images/                       # 示例效果截图
|-- modules/                      # 可刷入模块源码树
|   |-- bin/                      # 安装时辅助工具的 C++ 源码
|   |-- common.sh                 # 安装器与启动脚本共用函数
|   |-- webroot/index.html        # WebUI
|   `-- zygisk/main/              # Zygisk 库源码（cpp）及 system_server 部分（java）
|-- scripts/                      # build_dex.sh 与 package.sh，生成 out/Lineage_Hide.zip
|-- tests/run.sh                  # 构建主机测试
|-- changelog.md
|-- update.json
`-- LICENSE
```

## 更新

`update.json` 告诉模块管理器最新 release ZIP 与更新日志的位置：

```json
{
  "version": "4.1",
  "versionCode": 22,
  "zipUrl": "https://github.com/3515615107/Lineage_Hide/releases/download/v4.1/Lineage_Hide.zip",
  "changelog": "https://raw.githubusercontent.com/3515615107/Lineage_Hide/main/changelog.md"
}
```

每次发布都必须增加 `versionCode`。4.0 使用 21，4.1 使用 22。

## 注意事项

- 隐藏效果取决于 Android 版本、厂商 framework 修改、root 管理器、Zygisk 实现以及内核的 SUSFS 支持。使用前请先在自己的设备上测试。
- 修改 boot image、内核或系统属性时，请始终保留恢复手段。
- 本模块面向自有设备，以及隐私和个性化定制用途。

## 许可证

本项目使用 GNU General Public License v3.0 许可证，完整内容见 [`LICENSE`](LICENSE)。[`patchs/`](patchs/) 中的内核补丁脚本保留各自的 SPDX `GPL-2.0` 声明。
