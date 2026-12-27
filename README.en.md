It is recommended to install [AltDusB](https://github.com/LSPosed/AltDusB) to carry out various debugging operations without enabling Developer Mode.

# AdbHide-Kernel

[简体中文](README.md) | [English](README.en.md)

> If the module does not work, please attach your root manager log when reporting.

There are two parts: a manager (an LSPosed module) and a combined module (kernel layer + Zygisk layer).

1. **Manager (LSPosed) layer**: rewrites the developer options, USB debugging and wireless debugging values that apps read into "disabled", system-wide (the spoofing can be switched on and off). If the manager is not installed, or injection fails during boot, the kernel layer and the Zygisk layer stop working with it.
2. **Kernel layer**: hides adbd's socket, listening port, `/proc/net` entries and properties from the apps on the list.
3. **Zygisk layer**: replaces the property memory mapping inside target processes, covering apps that bypass the Java layer and read the property file directly.

## Full installation

1. Flash `AdbHide-v*-all-kmi.zip` in your root manager. The module selects the `.ko` for the current kernel from `uname -r`, then hot-loads the kernel module immediately after installation; no reboot is required.
2. Install `AdbHide-*.apk`, grant root in your root manager, enable AdbHide in LSPosed and tick "System framework" in its scope (the recommended scope already includes it, ticked by default).
3. After enabling the LSPosed scope for the first time, soft reboot once (a normal reboot also works).
4. Open AdbHide, tap "Manage apps", tick the apps you want to hide, then save; it takes effect immediately.

> Installing only the manager, to spoof system settings and nothing else, out of fear of bricking the device, is not recommended: other modules already do more at the pure LSPosed level, for example DuckUSB and 「我不是开发者」. But in my testing, installing only my LSPosed module, or only any one of those modules, fails Duck Detector. As noted at the top of this README, you should try enabling ADB without turning on Developer options.

The module zip already contains all 7 KMIs; no manual selection is needed. The table below is only for checking whether your kernel is supported:

| Kernel version (`uname -r`) | KMI |
| --------------------------- | --- |
| `5.10.x-android12-*`        | `android12-5.10` |
| `5.10.x-android13-*`        | `android13-5.10` |
| `5.15.x-android13-*`        | `android13-5.15` |
| `5.15.x-android14-*`        | `android14-5.15` |
| `6.1.x-android14-*`         | `android14-6.1` |
| `6.6.x-android15-*`         | `android15-6.6` |
| `6.12.x-android16-*`        | `android16-6.12` |

The first launch writes the default blacklist (Duck Detector, AdbHide Detector).

## Risk

A kernel crash, or a kernel that does not match, can brick the device. Make sure you are able to unbrick it and have backed up the stock `boot.img` before installing.

Abnormal-reboot protection: if the previous boot did not end normally (the kernel module is suspected of crashing), the kernel module, LSP injection and Zygisk layer are temporarily disabled for this boot, and a red warning is shown at the top of the manager. Rebooting again retries loading. This protection does not replace backups or unbricking capability.

Suggested recovery order (if the protection mechanism does not work):

1. Hold Volume Down while booting (if your root solution supports it, this) enters safe mode, which disables every module automatically.

2. If the system boots, disable the module and reboot:

   ```bash
   su -c 'touch /data/adb/modules/adbhide/disable'
   ```

3. Recovery or Fastboot: delete the module directory, or flash back the stock `boot` image.

4. If none of that works: 9008, or after-sales service.

## Usage

- System setting spoofing: the master switch plus the developer options, USB debugging and wireless debugging entries apply immediately.
- Adding and removing apps: tick or untick them in the "Manage apps" panel; saving applies immediately. The panel does not list system apps by default; the toggle at the top switches that.

> Apps may need a restart to pick up hiding changes.

- Confirming it works: the banners at the top report the status of root, the kernel module, the Zygisk module and abnormal-reboot protection; the "System settings" card shows whether the LSPosed layer is active. There are a few more hints at the bottom.
- Checking for updates: "Check for updates" at the top right reads `update.json` from the repository. When an update is available the button becomes "View"; tapping it opens download links for `AdbHide.apk` and `AdbHide.zip`, with a changelog button at the bottom (opens the Chinese or English changelog according to the system language).
- Uninstalling: remove the manager (LSPosed module), uninstall the AdbHide module, reboot.

## Detector

`AdbHide Detector` (`com.blazkness.adbhidedetector`) verifies whether wireless debugging hiding works. In testing, 1.4.0 and earlier fail the check; 1.4.15 passes.

## Changelog

[简体中文](CHANGELOG.md) | [English](CHANGELOG.en.md)

## Known limitations

- Some wireless debugging features are affected: Shizuku cannot start over wireless debugging (though with root, why would Shizuku need wireless debugging), QR-code pairing does not work, and IDEs such as Android Studio cannot auto-discover the device over wireless debugging. Running `adb pair` and `adb connect` manually still works.
- The system keeps a record that ADB was once enabled (it is not a sign that ADB is currently running).
- So far only I have tested and confirmed it on a Redmi K90 (Android 16, kernel `6.6.77-android15-8-g4a507830d890-ab13636293-4k`, KernelSU 3.3.x); other users have not reported whether it works on their devices.

## Command-line check

```bash
su -c 'cat /proc/adbhide_kmod'                    # module state, counters, target UIDs
su -c 'cat /proc/adbhide_uids'                     # the current kernel list
su <target UID> -c 'getprop persist.sys.usb.config'   # -> mtp
su -c 'iptables -S ADBHIDE_PORTS'                  # adbd port rules per UID
su -c 'cat /sys/module/adbhide_kmod/parameters/adb_port'  # the port currently followed
```

## Build

The manager, kernel module and Zygisk native library are all maintained in this repository; the release artifacts are the all-KMI module zip and the APK.

**Kernel module**: needs the kernel sources for the target KMI, or a DDK image:

```bash
make -C kmod strip KERNEL_SRC=/opt/ddk/kdir/android15-6.6
```

The output is `kmod/adbhide_kmod.ko`. CI uses `ghcr.io/ylarod/ddk-min:android<version>-<KMI>` to cover 7 KMIs; see `.github/workflows/build.yml`.

See [BUILDING.md](BUILDING.md) for the full 7-KMI + native packaging steps.

**Zygisk layer**: NDK r27c or newer; packaging needs python3:

```bash
export ANDROID_NDK_HOME=/path/to/android-ndk
tools/build-native.sh
```

The output is `build/native/zygisk/arm64-v8a.so`; copy it to `module/zygisk/arm64-v8a.so` before packaging the module.

**Manager APK**: JDK 17 or newer:

```bash
./gradlew :app:assembleRelease
```

The output lands in `app/build/outputs/apk/release/`. The signing config is read from `~/.android/adbhide-release.properties`; without it the build produces an unsigned APK. Use your own signing key when building it yourself.

## License

MIT
