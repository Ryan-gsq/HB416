# HB416 for Android

让 Hi-BOW HB416 蓝牙键盘的触控板在 Android 上像鼠标一样工作，同时保留双指缩放。适合用手机上的 RustDesk 远程操作 Mac。

在远端浏览网页时，**双指滑动滚动网页，双指捏合缩放手机上的整幅远程桌面**。也可以让 RustDesk 接收原本会被三星系统占用的键盘组合键，切回其他应用后继续使用手机快捷键。

**需要已 Root 的 ARM64 Android 设备。** 只安装一个 APK，无需刷入 Magisk 模块、开启无障碍服务或一直连接电脑。

[快速开始](#快速开始) · [手势](#手势) · [快捷键与-command](#快捷键与-command) · [构建和测试](#构建和测试)

## 实机截图

| 服务 | 触控板 | 快捷键 | 三指手势 |
| :---: | :---: | :---: | :---: |
| [![服务运行状态](docs/screenshots/service.png)](docs/screenshots/service.png) | [![触控板参数](docs/screenshots/touchpad.png)](docs/screenshots/touchpad.png) | [![应用与快捷键清单](docs/screenshots/shortcuts.png)](docs/screenshots/shortcuts.png) | [![三指手势配置](docs/screenshots/gestures.png)](docs/screenshots/gestures.png) |

## 快速开始

1. 按下方说明[构建 APK](#构建和测试)并安装。若曾安装过旧版 HB416 Magisk 模块，先停用模块并重启，避免重复接管输入设备。
2. 将 HB416 通过蓝牙连接到手机。打开应用，在 **服务** 页点 **启动**，允许 HB416（`local.hb416.settings`）使用 `su`。
3. 确认服务页显示「运行中」「HB416 已连接」「鼠标 已启用」。关闭设置界面后，前台服务继续工作。
4. 在 **快捷键 → 生效应用** 选择 RustDesk，在 **跳过清单** 勾选需要转发的组合键。打开远程会话，尝试按住 Command 再按 Tab。

手动停止后服务不会自动重启。开启自动接管时，键盘断开后会释放设备并待机，重新连接后恢复。关闭自动接管时，可在服务页手动接管。

## 手势

| 操作 | 默认行为 |
| --- | --- |
| 单指移动、轻点 | 移动光标、鼠标左键 |
| 单指双击、第二次按住移动 | 双击、拖拽或选中文字 |
| 双指轻点 | 鼠标右键 |
| 双指同向滑动 | 横向或纵向滚轮，支持惯性，重新触摸可停止 |
| 双指张开、捏合 | 在手机主屏中心模拟两个触点，缩放本地画面 |
| 三指上滑、下滑 | 手机主屏幕、最近任务 |
| 三指左滑、右滑 | 切换应用 |
| 三指停留约 270 毫秒后移动 | 按住鼠标左键拖移 |

**触控板** 页可调节光标灵敏度、加速度、自然滚动、滚动速度、惯性、缩放、轻触点击、双击拖拽和打字防误触。滑块松手后保存。惯性设为 0 可关闭续滚。

**三指** 页的四个方向可分别设为手机动作、Mac 快捷键或停用。例如，上滑打开调度中心，左右滑切换 Mac 桌面。Mac 动作只在 RustDesk 前台生效，实际效果取决于远端快捷键配置。

## 快捷键与 Command

- **按应用生效**。在 RustDesk 中，命中清单的组合键会保留物理扫描码并尝试定向转发给远端。在其他选中的应用中，这些组合键会被屏蔽。未选中的应用保留系统原有快捷键。
- **修饰键按下即发送**。RustDesk 过滤生效时，左右 Ctrl、Shift、Alt、Command 都在按下时转发，直到实际松开。按住 Ctrl 可以连续按空格，或先按 C 再按空格，不会在两个组合键之间重新触发 Ctrl。要让远端 Mac 处理 Ctrl + 空格，请在「跳过清单」勾选这一项。
- **16 项可选规则**。包括 Alt + Tab、Cmd + Enter、Cmd + 空格、Ctrl + 空格、Shift + 空格等。单独列出的组合键优先于「其他 Cmd 组合键」。完整列表见 [catalog.txt](ui/catalog.txt)。
- **B1 映射**。可将 HID 扫描码 `0x000700B1` 映射为左 Command。该选项独立于应用清单，全局生效。优先修改当前蓝牙连接的内核键位表，保留系统对长按的处理。原生映射不可用时回退到虚拟按键。正常停止或关闭映射会恢复原键位，不改键盘固件。

## 兼容性与排查

已在三星 SM-G9810、Android 13 / One UI 5.1、RustDesk 1.5.5 连接 macOS 的环境下测试。其他系统版本、DeX、多显示器和工作资料尚未验证。应用要求内核支持 `/dev/uinput`，且 HB416 有独立的多点触控板节点（Linux MT Protocol B）。

| 现象 | 检查方法 |
| --- | --- |
| 启动报错 13 | 检查 Root 管理器的超级用户清单，确认已授权 HB416。 |
| RustDesk 无法缩放 | 关闭画布锁定，先确认直接用手机屏幕捏合可以缩放。缩放锚点在屏幕中心。 |
| 组合键在本机生效 | 检查目标应用、跳过清单和当前窗口焦点。弹窗或通知栏可能取得焦点。 |
| B1 长按行为不同 | 查看服务页是「原生 Command」还是「虚拟 Command」，并检查系统默认数字助理。强制退出后如需恢复原键位，可断开并重连蓝牙。 |
| 重启后未自动运行 | 检查开机启动开关、上次是否手动停止，以及系统后台限制。开机恢复尚未完成整机重启验证。 |

## 权限和数据

Root 进程需要读取 HB416 的输入事件、创建虚拟设备并判断前台窗口。快捷键过滤开启且命中应用时，它会独占 HB416 的普通键盘节点。触控板转译对所有应用生效。

应用不记录键入内容，配置保存在应用私有目录。应用未申请网络权限，前台服务与本地子进程通过管道通信。Root 进程拥有较高权限，请在授权前检查源码和安装包来源。

## 构建和测试

已验证的构建环境为 macOS、JDK 25、Android SDK Platform 36.1、Build Tools 36.0.0、Zig 0.17.1、Clang、Python 3、librsvg（提供 `rsvg-convert`）和 zip。Android SDK 默认路径为 `~/Library/Android/sdk`，可用 `ANDROID_HOME` 覆盖。

```sh
git clone https://github.com/Ryan-gsq/HB416.git
cd HB416
./build.sh
adb install -r HB416.apk
```

构建脚本会运行手势与按键时序测试、编译 ARM64 程序、打包并验证 APK 签名。首次构建会创建本地测试签名文件 `~/.android/hb416-local.jks`。请保留自己的密钥用于后续升级，不要提交到 Git。不同签名的 APK 无法直接覆盖安装。

连接一台已授权 USB 调试的 ARM64 Android 设备后，可额外运行以下测试。事件回放输出到管道，不向当前应用发送测试按键。

```sh
./build.sh --device-test
```

## 源码导航

| 文件 | 职责 |
| --- | --- |
| [bridge.c](bridge.c) · [gesture.h](gesture.h) | 设备发现、输入转译、热插拔与手势识别 |
| [keys.h](keys.h) · [router.h](router.h) · [Router.java](ui/Router.java) | 键位映射、窗口焦点、快捷键分流和远端转发 |
| [Engine.java](ui/Engine.java) · [Boot.java](ui/Boot.java) | 前台服务、SU 进程管理、异常恢复、开机与升级 |
| [Main.java](ui/Main.java) · [Config.java](ui/Config.java) | 设置界面与本地配置 |
| [catalog.txt](ui/catalog.txt) · [options.txt](ui/options.txt) | 快捷键、手势动作与参数定义，构建时生成 C 和 Java 常量 |
