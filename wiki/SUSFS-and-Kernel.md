# SUSFS and Kernel / SUSFS 与内核

## SUSFS / SUSFS

- Without SUSFS, the ROM's files stay visible; the WebUI reports this status. SUSFS 2.4 or newer hides all scanned files, older versions and the loadable SUSFS module hide part of them. / 没有 SUSFS 时 ROM 文件会保持可见，WebUI 会提示；SUSFS 2.4 或更新版本可隐藏全部扫描文件，旧版本及可加载 SUSFS 模块只能隐藏部分。
- Hidden and redirected paths come from `config.json`: `susfs_find_roots`, `susfs_find_patterns`, `susfs_hide_paths`, `susfs_redir_paths`, `susfs_visible_packages`. / 隐藏与重定向路径来自 `config.json`：`susfs_find_roots`、`susfs_find_patterns`、`susfs_hide_paths`、`susfs_redir_paths`、`susfs_visible_packages`。
- The module switches off the SUSFS kernel log at every boot because ordinary apps can read which paths SUSFS redirects for them. To debug, temporarily enable it until the next boot: / 模块每次启动都会关闭 SUSFS 内核日志，因为普通应用可以读取 SUSFS 为其重定向的路径。排查问题时可临时开启到下次重启：
  ```sh
  su -c '/data/adb/ksu/bin/ksu_susfs enable_log 1'
  ```
- New hidden and redirected paths from the WebUI apply immediately; other configuration takes effect after reboot. / 在 WebUI 中新增的隐藏与重定向路径立即生效，其余配置重启后生效。

## Kernel patches / 内核补丁

Both scripts under `patchs/` are optional, idempotent, support `--check` and `--revert`, and write `*.bak` backups. Rebuild and flash the kernel afterwards.

`patchs/` 下的两个脚本都是可选的，幂等，支持 `--check` 与 `--revert`，并写入 `*.bak` 备份；应用后需重新编译并刷入内核。

### `patchs/add_sus_lineage_hide.sh`

Adds `CONFIG_KSU_SUSFS_LINEAGE_HIDE` for KernelSU/SUSFS. When enabled, procfs path output for hidden apps is scrubbed (`lineage` becomes equal-length underscores) and `-dirty` is removed from `uname -r`. Linux 6.12+ `/proc/PID/maps` path output is not covered. / 为 KernelSU/SUSFS 增加 `CONFIG_KSU_SUSFS_LINEAGE_HIDE`，启用后清理隐藏应用的 procfs 路径输出（`lineage` 变为等长下划线），并去除 `uname -r` 的 `-dirty`；不覆盖 Linux 6.12+ `/proc/PID/maps` 的路径输出。

```sh
sh patchs/add_sus_lineage_hide.sh /path/to/kernel
sh patchs/add_sus_lineage_hide.sh --check /path/to/kernel
sh patchs/add_sus_lineage_hide.sh --revert /path/to/kernel
```

### `patchs/selinux_hide_expand.sh`

Adds `CONFIG_KSU_SELINUX_HIDE_EXPAND` to KernelSU's `selinux_hide`, blocking privileged SELinux context probes from app UIDs, including socket `setxattr` paths and hidden contexts such as `ksu_file`, `magisk_file`, `lsposed_file`, `zygisk_file` and LineageOS types. / 为 KernelSU 的 `selinux_hide` 增加 `CONFIG_KSU_SELINUX_HIDE_EXPAND`，阻止应用 UID 进行特权 SELinux 上下文探测，包括 socket `setxattr` 路径以及 `ksu_file`、`magisk_file`、`lsposed_file`、`zygisk_file` 和 LineageOS 类型等隐藏上下文。

```sh
sh patchs/selinux_hide_expand.sh /path/to/kernel
sh patchs/selinux_hide_expand.sh --check /path/to/kernel
sh patchs/selinux_hide_expand.sh --revert /path/to/kernel
```
