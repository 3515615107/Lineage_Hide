# BakaSU, Zygisk Next and SUSFS / BakaSU、Zygisk Next 与 SUSFS

## Recommended stack / 推荐组合

- **BakaSU**: integrate the kernel from BakaSU's `main` branch for maximum compatibility. / 建议使用 BakaSU `main` 分支集成内核以获得最大兼容性支持。
- **Zygisk Next**: `Denylist Policy = Unmount Only`, `Use anonymous memory` off, `Use Zygisk Next linker` on. / `Denylist Policy = Unmount Only`、关闭 `Use anonymous memory`、开启 `Use Zygisk Next linker`。
- **SUSFS**: `boot-completed.sh` refreshes `system_packages` and calls `ksu_susfs` at boot completed: / `boot-completed.sh` 在启动完成阶段刷新 `system_packages` 并调用 `ksu_susfs`：
  - first exempts the ROM's own packages, those that load one of its overlays, the launcher, a few system apps that show icons, and `susfs_visible_packages` with `set_sus_path_uid_filter`; all modules share this filter, and the last one to set it wins; / 先用 `set_sus_path_uid_filter` 放行 ROM 自带软件包、加载其 overlay 的软件包、桌面与少数显示应用图标的系统组件，以及 `susfs_visible_packages` 中的应用；过滤器由所有模块共用，后设置者覆盖先设置者；
  - hides the directories of the ROM's packages, paths named after the ROM, and the entries of `config.json` (by default `addon.d`, the LineageOS update directory, `/data/adbroot`, `sqlite3`, `/data/ssh`) with `add_sus_path_loop`; / 用 `add_sus_path_loop` 隐藏 ROM 软件包目录、以 ROM 命名的路径，以及 `config.json` 中的条目（默认为 `addon.d`、LineageOS 更新目录、`/data/adbroot`、`sqlite3`、`/data/ssh`）；
  - redirects public files that mention the ROM to neutral copies with `add_open_redirect`; / 用 `add_open_redirect` 把提到 ROM 的公共文件重定向到中性副本；
  - hides file mappings and idmap with `add_sus_map`; / 用 `add_sus_map` 隐藏文件映射与 idmap；
  - hides the module's `zygisk/arm64-v8a.so`, `zygisk/armeabi-v7a.so` and Zygisk Next libraries; / 隐藏模块自身的 `zygisk/arm64-v8a.so`、`zygisk/armeabi-v7a.so` 与 Zygisk Next 库；
  - scrubs system property names/values containing `lineage`/`Lineage`; / 清理名称或值中含 `lineage`/`Lineage` 的系统属性；
  - when SUSFS is an LKM (`/sys/module/susfs_guard_lkm`), path/map registration writes to `/proc/susfs_path` and `/proc/susfs_map`; / 若 SUSFS 为 LKM（`/sys/module/susfs_guard_lkm`），路径/映射注册写入 `/proc/susfs_path` 与 `/proc/susfs_map`；
  - files that zygote keeps open are hidden only once their copies are in use; otherwise App Zygotes would crash; / zygote 持有的文件只有在副本生效后才会隐藏，避免 App Zygote 崩溃；
  - `libstagefright.so` always stays visible; `rename_symbol` renames its detector symbol at install time, and `post-mount.sh` verifies the symbol is absent before registering APEX copies as VFS rules; / `libstagefright.so` 始终保持可见，安装阶段用内置 C++ `rename_symbol` 工具改写其检测符号，`post-mount.sh` 验证不存在目标符号后以 VFS 规则注册 APEX 副本；
  - the WebUI's circular save button on each SUSFS card saves the config and runs `boot-completed.sh --susfs-only` to re-register hiding immediately; normal boot behavior is unchanged. / WebUI 的 SUSFS 卡片右上角圆形保存按钮会保存配置并调用 `boot-completed.sh --susfs-only` 立即重新注册隐藏，普通开机流程行为不变。
- **Property spoofing / 属性伪装**: `ro.boot.flash.locked=1`, `ro.boot.verifiedbootstate=green`, `ro.boot.vbmeta.device_state=locked`; `ro.boot.vbmeta.{avb_version,hash_alg,size}` only when missing; `ro.debuggable=0`, `ro.force.debuggable=0`, `ro.secure=1`, `ro.adb.secure=1`, `ro.build.type=user`, `ro.build.tags=release-keys` and `ro.config.ringtone=unknown` only if they exist; `init.svc.adb_root` is deleted, `ro.bootmode` recovery → `unknown`; plus lineage property name/value cleanup. / `ro.boot.vbmeta.{avb_version,hash_alg,size}` 仅在缺失时补齐，其余属性仅在存在时修正；删除 `init.svc.adb_root`，含 `recovery` 的 `ro.bootmode` 改为 `unknown`，并清理 lineage 属性名/值。

## Kernel patches / 内核补丁

1. **`scripts/kernel_patch/add_sus_lineage_hide.sh`**
   - Visibility follows SUSFS: only processes flagged umounted by KernelSU (non-root apps with "Umount modules", including isolated processes) have `lineage` (case-insensitive) rewritten to equal-length `_______` underscores in procfs paths, excluding apps selected in `set_sus_path_uid_filter`; without SUSFS it falls back to app UID ≥ 10000; / 以下判定跟随 SUSFS 可见性：仅对 KernelSU 标记为已卸载模块的应用（未授予 root 且开启“卸载模块”，含隔离进程）改写 procfs 路径输出中的 `lineage`（大小写不敏感）为等长 `_______` 下划线，并排除 `set_sus_path_uid_filter` 选中的应用；无 SUSFS 时回退为应用 UID ≥ 10000；
   - adds KernelSU Kconfig `CONFIG_KSU_SUSFS_LINEAGE_HIDE` (default y); / 添加 KernelSU Kconfig 开关 `CONFIG_KSU_SUSFS_LINEAGE_HIDE`（默认 y）；
   - suppresses the `-dirty` suffix from `scripts/setlocalversion`; / 清理 `scripts/setlocalversion` 的 `-dirty` 后缀；
   - supports idempotent `--check` / `--revert`. / 支持幂等 `--check` / `--revert`。
2. **`scripts/kernel_patch/selinux_hide_expand.sh`**
   - hardens KernelSU/BakaSU `selinux_hide`: rejects `adbroot`, `su`, `magisk`, `ksu`, `lsposed_file`, `xposed_*`, `zygisk_*` and other privileged-context probes, plus the SELinux types of LineageOS; / 加固 KernelSU/BakaSU `selinux_hide`：拦截 `adbroot`、`su`、`magisk`、`ksu`、`lsposed_file`、`xposed_*`、`zygisk_*` 等特权上下文探针，以及 LineageOS 自有的 SELinux 类型；
   - adds KernelSU Kconfig `CONFIG_KSU_SELINUX_HIDE_EXPAND` (default y); / 添加 KernelSU Kconfig 开关 `CONFIG_KSU_SELINUX_HIDE_EXPAND`（默认 y）；
   - covers `/sys/fs/selinux/context`, `/sys/fs/selinux/access`, `/proc/self/attr/current` and the App Zygote `NETLINK_SELINUX` socket `security.selinux` setxattr probe; / 覆盖 `/sys/fs/selinux/context`、`/sys/fs/selinux/access`、`/proc/self/attr/current` 以及 App Zygote `NETLINK_SELINUX` socket `security.selinux` setxattr 探针；
   - supports idempotent `--check` / `--revert`. / 支持幂等 `--check` / `--revert`。

```sh
scripts/kernel_patch/add_sus_lineage_hide.sh /path/to/kernel
scripts/kernel_patch/selinux_hide_expand.sh /path/to/kernel
```

> Rebuild and flash the kernel after applying the patches. See the repository README for details. / 补丁应用后需要重新编译并刷入内核。详见仓库 README。
