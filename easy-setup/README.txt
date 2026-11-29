Diva Mods 简中安装包 1.1.0
适用于 Steam 版 Hatsune Miku: Project DIVA Mega Mix+（Windows x64）
包含 Diva Native DLSS 0.2.4 和 Diva Physics Timing 0.1.18。

安装

1. 先通过 DMM 安装 DivaModLoader，然后完全退出游戏。
2. 解压整个 ZIP，双击 Diva Mod Installer.exe。默认会查找 Steam 游戏。
   如果未找到，选择包含 DivaMegaMix.exe 的文件夹。
3. 勾选要安装的模组，点击「开始安装」。安装完成后打开或刷新 DMM，
   勾选模组，再从 DMM 启动游戏。

显卡和运行库

- 检测到 NVIDIA RTX 时默认勾选两项，其他显卡默认只勾选物理模组。
- 选择 DLAA 且游戏目录缺少 nvngx_dlss.dll 时，安装器会从 NVIDIA 官方 GitHub
  下载 310.2.1（约 47 MiB），并核对 SHA-256。也可手动从下方 NVIDIA 链接下载
  Windows x64 的 nvngx_dlss.dll，放在 DivaMegaMix.exe 旁。
- 安装器保留已有设置和 DLSS 运行库。发现不同版本的同名模组时会提示先备份并移出旧版。

游戏内

- 在 3D PV 中按 F4 切换原生分辨率 NVIDIA DLAA，按 F5 切换运动矢量显示。
- 新装物理模组采用 30 Hz 服装修正，头发沿用游戏物理。其他未分类物理沿用
  PhysicsHz=30。已有 physics.ini 时保留原设置。
- 已安装支持插件的 ReShade，且使用默认插件目录时，安装物理模组会附带
  Diva Physics Controls 面板。也可编辑 mods\Diva Physics Timing\physics.ini。
- 头发修正仍可能在横移时抖动，默认关闭。高刷解锁、ReShade 和神经渲染插件需另行安装。

命令行和手动安装

- 命令行入口仍是 Install.cmd。使用 -GamePath "游戏目录" 指定路径，
  -Components Physics 或 -Components DLAA 分别安装单项。
- 若游戏使用自定义模组目录，可从 payload\mods 手动复制所选模组到对应目录。
- 在 DMM 取消勾选可停用模组。完全退出游戏后，可移除对应模组文件夹。
  如不再需要物理面板，也可移除 DivaPhysicsControls.addon64。

English quick start

Install DivaModLoader first, exit the game, extract the entire ZIP, and open
Diva Mod Installer.exe. The GUI uses Simplified Chinese. Choose the game
folder, select the modules, and install. Refresh DMM, enable the selected
mods, then launch from DMM. Install.cmd remains available in English.
If needed, the installer downloads and verifies the NVIDIA DLSS runtime.
Existing settings and runtimes are preserved.

来源与许可

https://github.com/xureimu-bit/diva-native-dlss/tree/v0.2.4
https://github.com/xureimu-bit/diva-physics-timing/tree/v0.1.18
https://github.com/blueskythlikesclouds/DivaModLoader/releases
https://github.com/NVIDIA/DLSS/releases/tag/v310.2.1

安装器源码在 Install.ps1 和 gui/。项目代码采用 MIT，第三方许可见 licenses/。
Codex 参与了模组、安装器和文档开发。两个模组均为实验版。
