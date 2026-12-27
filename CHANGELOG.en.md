# Changelog

## v1.6.13 — 2026-12-27

### Manager

- Fixed detectors reading the real Developer options / USB debugging / Wireless debugging values through `SettingsProvider.query()`
- Fixed occasional long stalls on the splash screen at startup
- Update checks now read `update.json` from the repository, avoiding GitHub API rate-limit failures (403); the update details UI was also improved
- Added the abnormal-reboot protection mechanism and warning banner
- Minor wording adjustments in the hiding explanation

### Kernel module

- Fixed kernel crashes on 5.10 / 5.15
- Added module hot-reload: no reboot required after install/update
- Added abnormal-reboot protection

### Zygisk module

- Supports abnormal-reboot protection: target apps are skipped while protection is active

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
