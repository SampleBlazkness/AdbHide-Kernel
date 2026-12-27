# Changelog

## v1.6.13 — 2026-12-27

### Manager

- Fixed detectors reading the real Developer options / USB debugging / Wireless debugging values through `SettingsProvider.query()` (previously only `call()` was spoofed)
- Fixed the long splash-screen delay caused by synchronously running config sync on the main thread at startup
- Update checks now read `update.json` from the repository instead of the GitHub API, fixing failures caused by API rate limits
- When an update is available, the top shows "Update available" and the right button becomes "View"; tapping it lists and links to `AdbHide.apk` and `AdbHide.zip`, with a changelog button at the bottom
- Split the changelog into Chinese and English files; the app opens the one matching the system language
- Added the kernel-module crash-protection warning banner
- Wording tweak in the hiding explanation

### Kernel module

- Fixed the kernel panic on 5.10 caused by the `inode_permission` argument-position difference
- Fixed the 5.10 / 5.15 `vfs_statx` argument-type compatibility issue and reorganized the per-KMI compatibility branches
- The kernel module is hot-reloaded after install/update, with no reboot required; KernelSU no longer shows "reboot required"
- Removed `post-fs-data.sh`; `service.sh` now unloads and reloads the module, so soft reboots refresh it
- Added abnormal-reboot protection: if the previous boot did not end normally, the kernel module, LSP injection and native layer are temporarily disabled for this boot, with a warning in the app; rebooting again retries loading
- Fixed `port.sh` line endings breaking BusyBox parsing and preventing the kernel module from loading

### Zygisk module

- Skips target apps while abnormal-reboot protection is active
- Rebuilt `arm64-v8a.so` (v1.0.4)

## v1.4.0 — 2026-11-07

### Manager

- Rewrote the UI, improved module state detection, added in-app scope selection and an in-app update check
- Added English

### Kernel module

- List sync now requires the manager to be installed and the LSPosed layer to have been injected this boot; otherwise the kernel list is cleared

### Zygisk module

- The build strips the binary: `.so` 1.7 MB → 263 KB, module zip 409 KB → 88 KB

### Signing

- Signing key replaced after the previous one was leaked by mistake (SHA-256 `3920ed6f…`). Not compatible with 1.3.1: uninstall before installing; LSPosed scope and KernelSU grants must be set again
- The APK is now built by GitHub Actions (local builds were not recognised by LSPosed)

---

## v1.3.1 — 2026-10-25

First release with the full set of build artifacts.

### Kernel module

- Seven KMIs: `android12-5.10`, `android13-5.10`, `android13-5.15`, `android14-5.15`, `android14-6.1`, `android15-6.6`, `android16-6.12`
- Compatibility shims for 5.10 / 5.15: `kmap_local_page` / `kunmap_local` fall back to `kmap` / `kunmap`
- `vm_flags_set` is selected by kernel version: used from 6.1 GKI, direct `vm_flags` writes on 5.10 / 5.15
- Each module's `module.prop` description is prefixed with its KMI so the wrong zip is easier to spot
- Known limit: only verified on a Redmi K90 (Android 16, kernel 6.6.77); the other KMIs are compile-tested only

### Build

- CI now builds only the kernel module matrix; the APK and the Zygisk native library are built locally
- New `tools/build-native.sh`: builds `arm64-v8a.so` with NDK r27c, statically links libc++, and packages the Zygisk module zip
- `tools/build-apk.sh` still signs the manager APK with the release key

### Docs

- Rewritten English and Chinese READMEs: a `uname -r` based KMI table, install order, three boot-loop recovery paths, known limitations and kernel panic warnings
- Chinese is now the default README language

**Full Changelog**: https://github.com/SampleBlazkness/AdbHide-Kernel/commits/v1.3.1
