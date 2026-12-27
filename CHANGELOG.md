# 更新日志

## v1.6.13 — 2026-12-27

### 管理器

- 修复检测器通过 `SettingsProvider.query()` 读取开发者选项、USB 调试、无线调试真实值的问题（此前只伪造了 `call()`）
- 修复打开应用时同步执行配置同步导致卡在启动页很久的问题
- 更新检查改为读取仓库中的 `update.json`，修复 GitHub API 限流导致的检查失败
- 有可用更新时顶部显示“有可用更新”，右侧按钮变为“查看”；点击可分别查看并下载 `AdbHide.apk` 和 `AdbHide.zip`，底部提供更新日志入口
- 更新日志拆分为中英文文件，按系统语言打开对应版本
- 新增内核模块崩溃保护提示横幅
- 调整“隐藏说明”文案

### 内核模块

- 修复 5.10 内核 `inode_permission` 参数位置差异导致目标应用运行时内核崩溃的问题
- 修复 5.10 / 5.15 内核 `vfs_statx` 参数类型差异的兼容问题，统一整理各 KMI 兼容分支
- 安装/更新模块后自动热重载内核模块，无需重启；KernelSU 管理器不再显示“需要重启”
- 删除 `post-fs-data.sh`，改为在 `service.sh` 中先卸载再加载，支持软重启刷新
- 新增异常重启保护：上次启动未正常结束时，本次启动临时禁用内核模块、LSP 注入和 native 层，App 显示提示；再次重启会重试加载
- 修复 `port.sh` 换行符导致 BusyBox 解析失败、内核模块未加载的问题

### Zygisk 模块

- 异常重启保护生效时不处理目标应用
- 重新构建 `arm64-v8a.so`（v1.0.4）

## v1.4.0 — 2026-11-07

### 管理器

- 重写了 UI，优化了模块状态判断，添加了应用内作用域调整，添加了应用内更新检查
- 新增英文语言

### 内核模块

- 名单同步增加前置条件：管理器必须已安装，且本次开机的 LSPosed 层注入成功，否则清空内核名单

### Zygisk 模块

- 构建时 strip：`.so` 由 1.7 MB 降到 263 KB，模块 zip 由 409 KB 降到 88 KB

### 签名

- 由于不小心泄露了签名，因此更换签名密钥（SHA-256 `3920ed6f…`）。与 1.3.1 不兼容，
  升级前必须卸载旧版本，LSPosed 作用域和 KernelSU 授权需要重新设置
- APK 改由 GitHub Actions 构建（本地构建由于未知问题无法被 LSPosed 识别）

---

## v1.3.1 — 2026-10-25

首个带完整构建产物的版本。

### 内核模块

- 支持 7 个 KMI：`android12-5.10`、`android13-5.10`、`android13-5.15`、`android14-5.15`、`android14-6.1`、`android15-6.6`、`android16-6.12`
- 新增 5.10 / 5.15 兼容层：`kmap_local_page` / `kunmap_local` 回退到 `kmap` / `kunmap`
- `vm_flags_set` 按内核版本分流：6.1 GKI 起使用该接口，5.10 / 5.15 直接写 `vm_flags`
- 每个模块的 `module.prop` 描述开头标注对应 KMI，避免刷错版本
- 已知限制：仅在 Redmi K90（Android 16，内核 6.6.77）实机验证，其余 KMI 只经过编译

### 构建

- CI 只保留内核模块矩阵；APK 与 Zygisk native 改为本地构建
- 新增 `tools/build-native.sh`：使用 NDK r27c 编译 `arm64-v8a.so`，静态链接 libc++，并打包为 Zygisk 模块 zip
- `tools/build-apk.sh` 继续用正式密钥签名管理器 APK

### 文档

- 重写中英文 README：按 `uname -r` 选择 KMI 的对照表、安装顺序、开机循环的三种救援方式、已知限制和内核崩溃风险提示
- 中文 README 调整为默认显示语言

**完整变更**：https://github.com/SampleBlazkness/AdbHide-Kernel/commits/v1.3.1
