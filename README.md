更推荐安装 [AltDusB](https://github.com/LSPosed/AltDusB) 以在不打开开发者模式的情况下进行各类调试操作

# AdbHide-Kernel

[简体中文](README.md) | [English](README.en.md)

> 如果模块不工作，请附上你的 root 管理器日志反馈。

分为管理器（LSPosed 模块）和一个合并模块（内核层 + Zygisk 层）。

1. **管理器（LSPosed）层**：把应用读到的开发者模式、USB 调试、无线调试的设置值改写成未启用，全局生效（支持选择启用/关闭）。管理器未安装或开机注入失败时，内核层和 Zygisk 层随之失效。
2. **内核层**：对名单内的应用隐藏 adbd 的 socket、监听端口、`/proc/net` 记录与属性。
3. **Zygisk 层**：在目标进程内替换属性内存映射，覆盖绕过 Java 层直接读属性文件的应用。

## 完整安装

1. 在 Root 管理器里刷入 `AdbHide-v*-all-kmi.zip`。模块会按 `uname -r` 自动选择当前内核对应的 `.ko`，安装完成后立即热加载内核模块，无需重启。
2. 安装 `AdbHide-*.apk`，在 Root 管理器里授予 root，在 LSPosed 里启用 AdbHide，作用域勾选「系统框架」（推荐作用域已包含它，默认勾选）。
3. 首次启用 LSPosed 作用域后请软重启一次（直接重启也可以）。
4. 打开 AdbHide，点「管理应用」，勾选要隐藏的应用，保存即生效。

> 如果你害怕变砖而只安装管理器来实现仅伪造系统设置，这是不推荐的行为，因为有别的模块在纯 LSPosed 层面上做了更多的功能，例如 DuckUSB、「我不是开发者」。但是经我测试，只安装我的 LSPosed 模块，或者只安装它们中的任意一个，都无法通过 Duck 检测。正如 README 最上方说的那样，你应该尝试在不打开开发者选项的情况下启用 adb。

模块包已包含全部 7 个 KMI，不需要手动选择，下表用于确认内核是否受支持：

| 内核版本（`uname -r`） | KMI |
| ---------------------- | --- |
| `5.10.x-android12-*`   | `android12-5.10` |
| `5.10.x-android13-*`   | `android13-5.10` |
| `5.15.x-android13-*`   | `android13-5.15` |
| `5.15.x-android14-*`   | `android14-5.15` |
| `6.1.x-android14-*`    | `android14-6.1` |
| `6.6.x-android15-*`    | `android15-6.6` |
| `6.12.x-android16-*`   | `android16-6.12` |

首次打开应用写入默认黑名单（Duck Detector、AdbHide Detector）。

## 风险

存在内核崩溃或内核不匹配导致变砖的风险。安装前请确保你有救砖能力并备份原厂 `boot.img`。

异常重启保护：如果上次启动没有正常结束（疑似内核模块导致崩溃），本次启动会自动临时禁用内核模块、LSP 注入和 Zygisk 层，并在管理器顶部显示红色提示；再次重启会重试加载。保护机制不能替代备份和救砖能力。

可参考的救砖顺序（如果自保机制不生效）：

1. 开机时按住音量下键，（如果你的 Root 实现支持就会）进入安全模式，全部模块自动禁用。

2. 能进系统时禁用模块后重启：

   ```bash
   su -c 'touch /data/adb/modules/adbhide/disable'
   ```

3. Recovery 或 Fastboot：删除模块目录或刷回原厂 `boot` 镜像。

4. 如果都不行那就 9008 或者售后。

## 使用

- 系统设置伪造：总开关和开发者选项、USB 调试、无线调试四项即时生效。
- 增删应用：「管理应用」面板里勾选或取消，保存后立即生效。面板默认不列出系统应用，顶部可切换。

> 应用可能需要重启以适配隐藏更改。

- 确认生效：顶部横幅会提示 root、内核模块、Zygisk 模块以及异常重启保护的状态；「系统设置」卡片显示 LSPosed 层是否生效。底部也有一些提示。
- 检查更新：右上角「检查更新」会读取仓库中的 `update.json`；有更新时按钮变为「查看」，点开可分别下载 `AdbHide.apk` 和 `AdbHide.zip`，底部可查看更新日志（按系统语言打开中文或英文版本）。
- 卸载：删除管理器（LSPosed 模块），卸载 AdbHide 模块，重启。

## 检测工具

`AdbHide Detector`（`com.blazkness.adbhidedetector`）用于验证无线调试隐藏是否生效。实测 1.4.0 及更早的版本无法通过检测，1.4.15 可以通过。

## 更新日志

[简体中文](CHANGELOG.md) | [English](CHANGELOG.en.md)

## 已知限制

- 一些无线调试功能受到影响：Shizuku 无法使用无线调试启动（不过都 ROOT 了，Shizuku 还用什么无线调试），无法使用扫码配对，AS 等 IDE 无法通过无线调试自动发现设备。手动执行 `adb pair` 和 `adb connect` 不受影响。
- 系统中会留下 ADB 曾被启用的记录（不是 ADB 正在运行的标志）。
- 目前只有我在 Redmi K90（Android 16，内核 `6.6.77-android15-8-g4a507830d890-ab13636293-4k`，KernelSU 3.3.x）上实测并确认正常，其他用户尚未反馈是否正常。

## 命令行检查

```bash
su -c 'cat /proc/adbhide_kmod'                    # 模块状态、计数、目标 UID
su -c 'cat /proc/adbhide_uids'                     # 内核当前的名单
su <目标UID> -c 'getprop persist.sys.usb.config'   # -> mtp
su -c 'iptables -S ADBHIDE_PORTS'                  # 每个 UID 的 adbd 端口规则
su -c 'cat /sys/module/adbhide_kmod/parameters/adb_port'  # 当前跟随的端口
```

## 构建

管理器、内核模块和 Zygisk native 都在同一个仓库中维护，发布产物是 all-KMI 模块 zip 和 APK。

**内核模块**：需要目标 KMI 的内核源码，或使用 DDK 镜像：

```bash
make -C kmod strip KERNEL_SRC=/opt/ddk/kdir/android15-6.6
```

产物为 `kmod/adbhide_kmod.ko`。CI 使用 `ghcr.io/ylarod/ddk-min:android<版本>-<KMI>` 覆盖 7 个 KMI，见 `.github/workflows/build.yml`。

完整的 7 个 KMI + native 封装/打包步骤见 [BUILDING.md](BUILDING.md)。

**Zygisk 层**：NDK r27c 或更新，打包需要 python3：

```bash
export ANDROID_NDK_HOME=/path/to/android-ndk
tools/build-native.sh
```

产物为 `build/native/zygisk/arm64-v8a.so`，复制到 `module/zygisk/arm64-v8a.so` 后再打包模块。

**管理器 APK**：JDK 17 或更新：

```bash
./gradlew :app:assembleRelease
```

产物在 `app/build/outputs/apk/release/`。签名配置从 `~/.android/adbhide-release.properties` 读取；未配置时产出未签名包。自行编译请使用自己的签名密钥。

## License

MIT
