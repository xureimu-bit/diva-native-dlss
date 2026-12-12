# Diva Mods 1.4.0-rc.5

修复部分 16:10 屏幕和超宽屏上，播放 3D PV 时 DLAA 和神经渲染始终没有画面的问题。可以先保留原分辨率。渲染器会将深度和运动信息对齐到可见区域，支持居中的 16:9 画面和部分不同内部渲染尺寸。安装器和面板增加了场景捕获诊断。

适用于 Windows x64 上的 Steam 版《初音未来 Project DIVA Mega Mix+》。使用 DMM PR56 和 DivaModLoader。

整合包包含 Diva Native DLSS 0.2.13、Diva Physics Timing 0.1.18 和 Diva Mod Panels 0.1.8。已有用户勾选 **Diva Native DLSS** 并点「开始安装」即可更新。兼容的神经渲染运行库可以留用。只修复面板不会更新渲染器。

## 安装和升级

1. 通过 DMM 安装 DivaModLoader，退出游戏，完整解压 ZIP。
2. 打开 **Diva Mod Installer.exe**。确认目录，勾选所需模组。如需内置神经渲染，在右侧导入自己准备的兼容 `nvngx_dlssnr.dll`，再点「开始安装」。升级保留原有调色、渲染和物理配置。
3. 从 DMM 启动游戏。在窗口或无边框模式按 **Ctrl+F8**，从顶部切换神经渲染、物理设置和调色。面板使用 Microsoft Edge WebView2 Runtime。

安装后可以播放一段 3D PV，然后在安装器点「检查是否生效」。这里会列出各组件的安装、加载和处理状态。

## 新装后的设置

- **渲染**会使用原生分辨率 DLAA，需要 NVIDIA RTX 显卡。调色可在关闭 DLAA 后独立使用，适用于 SDR 3D 场景。「按住看调色前」可在同一暂停镜头对比。
- **物理**采用 30 Hz 服装修正，头发沿用游戏物理。两组可以分别调整。快速横向移动时，头发修正仍可能颤动。
- **内置神经渲染**是实验选项。勾选 Diva Native DLSS 后，选入自己准备的兼容 `nvngx_dlssnr.dll`。文件校验值见 [README.txt](README.txt)。进入 3D PV 后，面板会显示实际是否生效。

## 测试范围

在 RTX 4070 Ti（610.47）上进行了离屏测试，包括 16:10 上下黑边、超宽屏左右黑边、超采样和 4× MSAA。不同插件可能改变最终画面的绘制顺序，实机组合仍需验证。出现问题时请提供屏幕和游戏分辨率、PV 名称以及 `DivaNativeDLSS.log`，分享前可删去个人路径。

详细参数、卸载和修复步骤见 [README.txt](README.txt)。项目代码采用 MIT，第三方许可证见 `licenses`。Codex 参与了开发和验证。
