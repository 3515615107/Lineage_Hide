# BakaSU, Zygisk Next and SUSFS / BakaSU、Zygisk Next 与 SUSFS

## Recommended stack / 推荐组合

- **BakaSU**：建议使用 BakaSU `main` 分支集成内核以获得最大兼容性支持。
- **Zygisk Next**：`Denylist Policy = Unmount Only`、关闭 `Use anonymous memory`、开启 `Use Zygisk Next linker`。
- **SUSFS**：`boot-completed.sh` 在启动完成阶段调用 `ksu_susfs`：
  - 用 `add_sus_path_loop` 隐藏带 `*lineage*` / `*gapps*` 的路径，以及 `addon.d`、LineageOS 更新目录、SELinux 策略文件、`sqlite3`、`/data/storage_area`、`/data/ssh` 等路径；
  - 用 `add_sus_map` 隐藏文件映射与 idmap；
  - 隐藏模块自身的 `zygisk/arm64-v8a.so`、`zygisk/armeabi-v7a.so` 与 Zygisk Next 库；
  - 清理名称或值中含 `lineage`/`Lineage` 的系统属性；
  - 若 SUSFS 为 LKM（`/sys/module/susfs_guard_lkm`），路径/映射注册写入 `/proc/susfs_path` 与 `/proc/susfs_map`；
  - 成功改写符号的 `libstagefright.so` 由 `customize.sh` 从该列表中移除并保持可见，安装阶段用 `scripts/rename_symbol.py` 改写其检测符号。
- **属性伪装**：`ro.boot.flash.locked=1`、`ro.boot.verifiedbootstate=green`、`ro.boot.vbmeta.device_state=locked`、`ro.debuggable=0`、`ro.build.type=user` 等。

## Kernel patches / 内核补丁

1. **`scripts/kernel_patch/add_sus_lineage_hide.sh`**
   - 以下判定跟随 SUSFS 可见性：仅对 KernelSU 标记为已卸载模块的应用（未授予 root 且开启“卸载模块”，含隔离进程）改写 procfs 路径输出中的 `lineage`/`Lineage` 为 `unknown`/`Unknown`，并排除 `set_sus_path_uid_filter` 选中的应用；无 SUSFS 时回退为应用 UID ≥ 10000；
   - 添加 KernelSU Kconfig 开关 `CONFIG_KSU_SUSFS_LINEAGE_HIDE`（默认 y）；
   - 清理 `scripts/setlocalversion` 的 `-dirty` 后缀；
   - 支持 `--check` / `--revert`，幂等。
2. **`scripts/kernel_patch/selinux_hide_expand.sh`**
   - 加固 KernelSU/BakaSU `selinux_hide`：拦截 `adbroot`、`su`、`magisk`、`ksu`、`lsposed_file`、`xposed_*`、`zygisk_*` 等特权上下文探针；
   - 添加 KernelSU Kconfig 开关 `CONFIG_KSU_SELINUX_HIDE_EXPAND`（默认 y）；
   - 覆盖 `/sys/fs/selinux/context`、`/sys/fs/selinux/access`、`/proc/self/attr/current` 以及 App Zygote `NETLINK_SELINUX` socket `security.selinux` setxattr 探针；
   - 支持 `--check` / `--revert`，幂等。

```bash
scripts/kernel_patch/add_sus_lineage_hide.sh /path/to/kernel
scripts/kernel_patch/selinux_hide_expand.sh /path/to/kernel
```

> 补丁应用后需要重新编译并刷入内核。详见仓库 README。
