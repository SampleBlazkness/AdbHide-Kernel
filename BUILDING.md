# 构建与打包（all-KMI 模块）

面向需要在本地组装可用模块包的人/代理。模块包必须同时包含：

- `module/zygisk/arm64-v8a.so`（native / Zygisk 层）
- `module/kmi/<KMI>/adbhide_kmod.ko`（7 个 KMI 的内核模块）
- `module/*.sh`、`module/module.prop`（脚本与版本）

`customize.sh` 在安装时用 `uname -r` 选出当前设备 KMI 的 `.ko` 放到模块根目录并删掉其余 `kmi/`，所以 all-KMI 包必须保留 `kmi/<KMI>/` 目录结构。`service.sh` 在开机和软重启时都会重载内核模块；`post-fs-data.sh` 已删除。

## 1. 构建 native（Zygisk）

需要 Android NDK r27c 或更新，以及 python3（用于打包小 zip）：

```bash
export ANDROID_NDK_HOME=/path/to/android-ndk
sh tools/build-native.sh
```

产物：`build/native/zygisk/arm64-v8a.so`。把它复制到 `module/zygisk/arm64-v8a.so`。

## 2. 构建 7 个 KMI 的 kmod

KMI 列表（一个都不能少）：

| KMI | DDK 镜像 |
| --- | --- |
| android12-5.10 | `ghcr.io/ylarod/ddk-min:android12-5.10-20260828` |
| android13-5.10 | `ghcr.io/ylarod/ddk-min:android13-5.10-20260828` |
| android13-5.15 | `ghcr.io/ylarod/ddk-min:android13-5.15-20260828` |
| android14-5.15 | `ghcr.io/ylarod/ddk-min:android14-5.15-20260828` |
| android14-6.1 | `ghcr.io/ylarod/ddk-min:android14-6.1-20260828` |
| android15-6.6 | `ghcr.io/ylarod/ddk-min:android15-6.6-20260828` |
| android16-6.12 | `ghcr.io/ylarod/ddk-min:android16-6.12-20260828` |

### 方式 A：GitHub Actions（推荐，免本地内核源码）

`.github/workflows/build.yml` 的 `kmod` job 会按 matrix 编译，产物为 7 个 artifact：`adbhide-kmod-<KMI>.zip`，每个 zip 里是 `adbhide_kmod.ko`。

### 方式 B：本地 DDK 容器

```bash
docker run --rm -v "$PWD":/work -w /work \
  ghcr.io/ylarod/ddk-min:android15-6.6-20260828 \
  make -C kmod strip KERNEL_SRC=/opt/ddk/kdir/android15-6.6
```

产物 `kmod/adbhide_kmod.ko`。换镜像和 `KERNEL_SRC` 重复 7 次，每次把产物放进对应目录：

```bash
mkdir -p module/kmi/android<API>-<KVER>
cp kmod/adbhide_kmod.ko module/kmi/android<API>-<KVER>/
```

## 3. 组装 module 目录

```text
module/
  module.prop
  customize.sh
  log.sh
  service.sh
  sync.sh
  rules.sh
  port.sh
  uninstall.sh
  zygisk/arm64-v8a.so
  kmi/
    android12-5.10/adbhide_kmod.ko
    android13-5.10/adbhide_kmod.ko
    android13-5.15/adbhide_kmod.ko
    android14-5.15/adbhide_kmod.ko
    android14-6.1/adbhide_kmod.ko
    android15-6.6/adbhide_kmod.ko
    android16-6.12/adbhide_kmod.ko
```

## 4. 打 all-KMI zip

**不要**用 Windows 资源管理器“发送到压缩文件夹”，它会丢 Unix 权限位/路径细节。用 Python：

```python
import os, stat, zipfile
root, src, ver = os.getcwd(), "module", "v2.0.17"
dst = os.path.join("dist", f"AdbHide-{ver}-all-kmi.zip")
os.makedirs("dist", exist_ok=True)
exec_names = {"customize.sh","log.sh","service.sh","sync.sh","rules.sh","port.sh","uninstall.sh"}
with zipfile.ZipFile(dst, "w", zipfile.ZIP_DEFLATED) as z:
    for dirpath, _, files in os.walk(src):
        for f in files:
            full = os.path.join(dirpath, f)
            rel = os.path.relpath(full, src).replace(os.sep, "/")
            zi = zipfile.ZipInfo(rel)
            zi.create_system = 3  # Unix
            mode = 0o755 if f in exec_names or rel == "customize.sh" else 0o644
            zi.external_attr = (stat.S_IFREG | mode) << 16
            zi.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(zi, open(full, "rb").read())
print("packed", dst)
```

要点：
- zip 内路径是相对 `module/` 的（`module.prop` 在 zip 根，不能套一层 `module/`）。
- `.sh` 必须是 Unix 权限 `0755`，`module.prop`、`.so`、`.ko` 是 `0644`。
- 文本文件用 LF 行尾（`.gitattributes` 已约束 `*.sh text eol=lf`）。
- 版本号从 `module/module.prop` 的 `version` 取，当前 `v2.0.17` / `versionCode=117`。

## 5. 管理器 APK（可选）

```bash
./gradlew :app:assembleRelease
```

产物在 `app/build/outputs/apk/release/`；签名读取 `~/.android/adbhide-release.properties`，不存在则产出未签名包。自行编译请使用自己的签名密钥。

## 6. 常见坑

- Windows 上 `git` 可能改行尾；打包前确认 `.sh` 为 LF（`file module/*.sh` 不含 CRLF）。
- 只打包 `module/kmi/` 下 7 个 `.ko`，缺一个对应机型就无法加载，`customize.sh` 会直接报错。
- `tools/pack_all_kmi.py` 是从 CI artifact 合并旧包的脚本（写死了 run id），正常请按上面的通用方法打包。
