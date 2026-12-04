# Diva Mods 1.4.0-rc.1

适用于 Windows x64 上的 Steam 版《初音未来 Project DIVA Mega Mix+》。使用 DMM PR56 和 DivaModLoader。

整合包包含 Diva Native DLSS 0.2.10、Diva Physics Timing 0.1.18 和 Diva Mod Panels 0.1.7。安装器可以按需勾选渲染、物理，并自动安装统一面板。

## 安装和升级

1. 通过 DMM 安装 DivaModLoader，退出游戏，完整解压 ZIP。
2. 打开 **Diva Mod Installer.exe**。确认目录，勾选所需模组，再点「开始安装」。升级保留原有调色、渲染和物理配置。
3. 从 DMM 启动游戏。在窗口或无边框模式按 **Ctrl+F8**，从顶部切换神经渲染、物理设置和调色。面板使用 Microsoft Edge WebView2 Runtime。

安装后可以播放一段 3D PV，然后在安装器点「检查是否生效」。这里会列出各组件的安装、加载和处理状态。

## 新装后的设置

- **渲染**会使用原生分辨率 DLAA，需要 NVIDIA RTX 显卡。调色可在关闭 DLAA 后独立使用，适用于 SDR 3D 场景。「按住看调色前」可在同一暂停镜头对比。
- **物理**采用 30 Hz 服装修正，头发沿用游戏物理。两组可以分别调整。快速横向移动时，头发修正仍可能颤动。
- **内置神经渲染**是实验选项，需要自己提供经过校验的 310.8.0 适配运行库。安装器的运行库选择区可以导入或修复文件，面板会显示实际是否生效。

本版修正了安装器读取游戏进程状态的方式。运行的游戏属于另一处安装目录时，安装器可以处理所选目录。

详细参数、卸载和修复步骤见 [README.txt](README.txt)。项目代码采用 MIT，第三方许可证见 `licenses`。Codex 参与了开发和验证。
