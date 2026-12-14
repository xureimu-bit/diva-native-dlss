## Diva Native DLSS 0.2.13.1 手动安装包

适用于 Steam 版 Project DIVA Mega Mix+，Windows x64。此包只含渲染模组及配套文件。想用 Ctrl+F8 图形面板，请直接下载同一发布页的简中整合包。

1. 通过 DMM 安装 DivaModLoader 并退出游戏。首次安装把压缩包内的 `mods` 文件夹复制到游戏根目录。
2. 如果已安装整合包 rc.5，只需备份并替换 `mods/Diva Native DLSS/DivaNativeDLSS.dll`。保留现有配置和运行库。更早版本建议用整合包升级。
3. DLAA 需要 NVIDIA RTX 显卡和游戏根目录下的 `nvngx_dlss.dll`，可从 [NVIDIA](https://github.com/NVIDIA/DLSS/releases/tag/v310.2.1) 获取。可选神经渲染需另行提供兼容的 `nvngx_dlssnr.dll`，放进模组的 `nr-runtime` 文件夹。两份 NVIDIA 运行库均不随包分发。
4. 在 DMM 中启用 Diva Native DLSS。手动安装后如需快捷键，将模组 `settings.ini` 的 `ShortcutMode` 改为 `2`。默认键位下，Ctrl+F4 切换 DLAA，Ctrl+F5 切换运动矢量预览，Ctrl+F6 重置历史，Ctrl+F7 切换神经渲染。

此次修订的 DLL 内部版本仍为 0.2.13。切换运动预览后会重置历史画面。已正常工作的神经渲染在暂停保留画面时继续显示生效，暂停中切换预览则可能需要恢复播放才能重新出图。

[本次更新详情](https://github.com/xureimu-bit/diva-native-dlss/releases/tag/easy-setup-v1.4.0-rc.5.1) · [完整说明](https://github.com/xureimu-bit/diva-native-dlss/blob/easy-setup-v1.4.0-rc.5.1/README.md)
