# Changelog

## Unreleased

- Removed `org.lineageos.platform.jar` from `SYSTEMSERVERCLASSPATH` in the environment of apps. `/proc/self/environ`, `getenv()` and child processes agree.
- The library can be loaded on kernels with pages of 16 KiB.

## 1.0

Initial public release of Lineage Hide.

### Highlights

- Zygisk native library with Binder service filtering, AssetManager resource hiding, system feature filtering, protected broadcast scrubbing, and reflection hiding.
- Boot scripts for system property spoofing, package detection, command wrapping, and install-time library patching.
- SUSFS integration for path scanning, hidden paths, UID filters, and open redirects.
- Built-in WebUI with configuration editor, automatic save/apply on page leave, and Monet dynamic theme support.
- Optional kernel patchers for procfs path scrubbing (`add_sus_lineage_hide.sh`) and expanded SELinux context hiding (`selinux_hide_expand.sh`).
- GitHub Actions workflow that builds both Zygisk ABIs, fetches `jq-linux-arm64` from the upstream release, and packages `Lineage_Hide.zip`.
