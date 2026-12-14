## Diva Mods 1.4.0-rc.5.1

修复切换运动矢量预览后可能残留的拖影、暂停时神经渲染状态误报，以及 ReShade 物理面板保存时覆盖外部修改的问题。

### 下载与升级

**大多数玩家下载 Diva-Mods-Easy-Setup-1.4.0-rc.5.1.zip 即可。** 适用于 Steam 版《初音未来 Project DIVA Mega Mix+》和 Windows x64。已使用 DMM PR56 与 DivaModLoader 测试。

1. 在 DMM 安装 DivaModLoader，完全退出游戏，解压整个 ZIP。
2. 打开 `Diva Mod Installer.exe`，确认目录，勾选 **Diva Native DLSS** 和 **Diva Physics Timing**，点击「开始安装」。只点「安装／修复面板」不会更新这两个模组。
3. 从 DMM 启动游戏。窗口或无边框模式下按 **Ctrl+F8** 打开统一面板，需要 Microsoft Edge WebView2 Runtime。若使用 ReShade 自定义插件目录，请将 `payload/DivaPhysicsControls.addon64` 同步更新到该目录。

从 rc.5 更新会保留原有渲染、调色和物理设置。全新安装默认开启 30 Hz 服装修正，头发使用游戏原生物理。DLAA 需要 NVIDIA RTX 显卡。可选神经渲染需要自行提供兼容的 `nvngx_dlssnr.dll`，已有的兼容文件可以留用。

**手动安装**可选 `DivaNativeDLSS-0.2.13.1.zip` 或[物理独立包](https://github.com/xureimu-bit/diva-physics-timing/releases/tag/v0.1.18.1)。使用整合包后无需再装独立包。模组内部版本号仍为 0.2.13 和 0.1.18，统一面板为 0.1.8。本次修订可按压缩包名和 SHA-256 区分。

### 改动

- [DLSS PR #3](https://github.com/xureimu-bit/diva-native-dlss/pull/3) 在退出运动矢量预览时重置 DLAA 与神经渲染的历史画面。处理失败时暂停视口抖动，恢复出图后再启用。初始化失败后可以关掉再打开 DLAA 重试。
- 已在正常工作的神经渲染，暂停保留画面时会继续显示生效。若在暂停中切换预览，可能暂时显示等待，恢复播放后会重新处理。
- [Physics Timing PR #3](https://github.com/xureimu-bit/diva-physics-timing/pull/3) 让 ReShade 只保存面板中编辑过的项目，同时修正旧配置显示、深层物理链频率和诊断采样。部分发型横移时仍可能颤动。

Windows x64 的 10 项渲染恢复测试、14 项物理测试、18 项 GPU 离屏测试均通过。在 RTX 4070 Ti 上实测了运动预览切换、暂停状态和 ReShade 按项保存。

[安装说明与运行库校验值](https://github.com/xureimu-bit/diva-native-dlss/blob/easy-setup-v1.4.0-rc.5.1/easy-setup/README.txt) · 项目代码采用 MIT，第三方许可随包提供。Codex 参与了开发和验证。
