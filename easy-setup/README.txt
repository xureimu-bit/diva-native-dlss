Diva Mods 简中整合安装包 1.4.0-rc.5.2
适用于 Steam 版 Hatsune Miku: Project DIVA Mega Mix+（Windows x64）
包含 Diva Native DLSS 0.2.13 修订版、Diva Physics Timing 0.1.18 修订版和 Diva Mod Panels 0.1.8。
升级时安装器会自动勾选已安装的模组。退出游戏后点「更新所选」即可。
若 ReShade 使用自定义插件目录，请将 payload\DivaPhysicsControls.addon64 同步更新到该目录。

安装

1. 先通过 DMM 安装 DivaModLoader，然后完全退出游戏。
2. 解压整个 ZIP，双击 Diva Mod Installer.exe。默认会查找 Steam 游戏。
   如果未找到，选择包含 DivaMegaMix.exe 的文件夹。
3. 勾选要安装的模组，点击「开始安装」。安装器会同时安装面板并登记加载顺序。
   从 DMM 启动游戏，在窗口或无边框模式中按 Ctrl+F8 打开或收起面板。
4. 如果 Ctrl+F8 没反应，点「检查是否生效」查看面板状态。

更新和修复

- 右上角「检查更新」会查询 GitHub 上的整合包，包含预发布版。平时不会自动检查。
  确认后下载并校验整合包，解压到 %LOCALAPPDATA%\DivaMods\Updates 下的独立目录。
  新安装器会沿用已选游戏目录，确认后再点「更新所选」。未发布的版本不会降级。
- 当前包可离线更新已安装模组。若提示版本未识别，先核对文件来源和版本。
  首次安装 DLAA 若缺少 nvngx_dlss.dll，仍需联网下载或自行准备运行库。
- 普通升级保留现有配置及停用状态。选择「修复并启用面板」才会主动启用面板，
  补齐加载顺序并替换不匹配的面板文件。请先关闭游戏和独立面板。
  被替换的文件会在原位置保留 .before-diva-setup-*.bak 备份。
- 检测到面板进程只表示进程在运行。请在窗口或无边框模式下让游戏保持前台，
  再按 Ctrl+F8。面板启动日志在 mods\Diva Mod Panels\DivaModPanels.log。

统一设置面板

游戏里按 Ctrl+F8，用窗口上方的切换条打开神经渲染、物理设置或调色。
物理页可分别调节头发和裙子／服装的频率（20–60 Hz）、修正及插值，也能开启头发的额外平滑。
点击「应用并保存」后，在 DMM 中已启用的物理模组运行时约每半秒读取一次设置。
可以保持游戏在前台查看效果。面板使用 Microsoft Edge WebView2 Runtime。

检查是否生效

在 DMM 启动游戏，播放一段 3D PV 约 10 秒，保持游戏运行，回到安装器点
「检查是否生效」。这里列出各模组的安装与 DMM 启用状态、DLAA、内置神经渲染、
调色和物理修正的运行结果。调整后继续播放几秒，再点「重新检查」。
关闭游戏后也可以查看安装和 DMM 设置。

16:10 和超宽屏可以先保留原分辨率。0.2.13 会识别居中的 16:9 场景，
处理时避开上下或左右的黑边。若要更新这项修复，请选中 Diva Native DLSS
并点「更新所选」或「开始安装」。只修复面板不会更新渲染插件。已经导入的兼容运行库可以留用。
若仍未生效，请保留这次播放后的 mods\Diva Native DLSS\DivaNativeDLSS.log。

卸载和重装

1. 完全退出游戏，打开安装器，勾选要卸载的模组，点击「卸载所选」。
   使用默认 mods 目录的旧版安装也可这样卸载。
2. 卸载会把选中的模组和配置移到游戏目录下的 Diva Mod Installer Backups。
   选择物理模组时，也会移走游戏根目录里的 Diva Physics Controls 面板。
   游戏、DMM、ReShade、游戏根目录的 NVIDIA 运行库和其他模组会保留。
3. 点击「重新安装」回到选择页面，再点「开始安装」即可生成一套默认配置。
   安装好后刷新 DMM，确认对应模组已启用。需要恢复旧配置时，退出游戏后
   从备份目录复制回对应的配置文件。需要恢复旧版本时，先卸载当前版本，
   再从备份目录将旧文件放回原位置。

显卡和运行库

- 检测到 NVIDIA RTX 时默认勾选两项，其他显卡默认只勾选物理模组。
- 选择 DLAA 且游戏目录缺少 nvngx_dlss.dll 时，安装器会从 NVIDIA 官方 GitHub
  下载 310.2.1（约 47 MiB），并核对 SHA-256。也可手动从下方 NVIDIA 链接下载
  Windows x64 的 nvngx_dlss.dll，放在 DivaMegaMix.exe 旁。
- 安装器支持从已验证的 0.2.4 至 0.2.13 构建升级，保留 settings.ini 和 color.ini。其他已安装版本
  需要先备份并移出。已有普通 DLSS 运行库会继续使用。

可选的内置神经渲染

勾选 Diva Native DLSS 后，点右侧「选择 DLL 文件」，选你自己准备的
nvngx_dlssnr.dll。安装器会校验并导入到 mods\Diva Native DLSS\nr-runtime。
文件选择后即校验。通过时显示版本。未通过时可在「查看安装详情」复制所选文件的 SHA-256。
用 DLAA 抗锯齿、调色或物理时，可以直接点「开始安装」。
如果已经装过不兼容的文件，选入兼容版本即可修复，旧文件会在原目录留有 .bak 备份。
当前支持以下五份运行库。请以 SHA-256 为准，同一个版本号下可能有不同的文件。

  310.8.0.0   早期支持版       4B8D19BC3EFF58A084F5ECA7489C921501C203450169FB82FF4F649A4482BA05
  310.8.0.0   Magpie／Community 984BEE0F775C277D5829B8FD6775D53A7B0F75396C852B3AAF06A18375F81014
  310.8.0.0   RenoDX 适配版    8270B350CD82DE5CE89806872CDD6B6A9249B80836B91BBEB3573470744CC206
  310.8.SF.0  033 Vulkan 适配版 6EB209E764F39872625DEBD6ABAF45E2BB6322F6F270F781F70C059AE30B3927
  310.9.16.0  033 7.0.6 适配版  CDFA6C1EC784867182164C7836F324F087B5C9F374D0C9FE46F54999FEABF3ED

同为 310.8.0.0 的 NVIDIA-Original（SHA-256 以 E16BCF15E16E 开头）
在验证环境中无法创建神经渲染功能。请选用上表中的文件。

退出游戏并停用游戏内的 Bridge、Feeder 和其他神经渲染插件后，从 DMM 启动。
进入播放中的 3D PV，从 Ctrl+F8 面板开启 DLAA 和内置神经渲染。
看开关下方的运行状态，可区分等待画面、缺运行库、校验失败和正在处理。
在游戏面板可调节整体强度、局部明暗、局部结构和皮肤细节。
「画面风格」可选默认、自然或电影，旧设置沿用电影档。NR 处理分辨率默认 100%，
选择 85% 可降低 NR 推理开销，游戏、DLAA 和歌词仍使用原分辨率。点击「应用并保存」
后，游戏会在接下来的帧应用设置。要记录 GPU 耗时，可在 [DLSS] 下设 NeuralProfile=1，
日志会记录输入准备、跨 API 交接与推理、模型推理和合成耗时（毫秒）。
面板提供透明度和「置顶」，需要 Microsoft Edge WebView2 Runtime。建议用窗口或无边框模式。
未导入运行库或校验、加载、求值失败时，模组继续用 DLAA。
这个安装包不包含 nvngx_dlssnr.dll。

游戏内

- Ctrl+F8 的「调色」页可调曝光、白平衡、对比度、明暗区、饱和度、色相与 RGB 三路。
  开启调色后，拖动滑条即可预览。在 3D PV 中可暂停画面，按住「按住看调色前」对比，
  松开恢复预览。点击「应用并保存」才写入 color.ini。调色支持在关闭 DLAA 后独立使用。
  适用于游戏的 SDR 3D 场景，歌词和状态界面在场景处理之后绘制。

- 新安装的快捷键方式是「仅面板」。旧配置默认沿用 F4、F5、F6、F7。
  可在「神经渲染」的「快捷键」中更换功能键，或添加 Ctrl 组合键。
- 新装物理模组采用 30 Hz 服装修正，头发沿用游戏物理。其他未分类物理沿用
  PhysicsHz=30。已有 physics.ini 时保留原设置。
- 已安装支持插件的 ReShade，且使用默认插件目录时，安装物理模组会附带
  Diva Physics Controls 面板。也可使用桌面面板或直接编辑 mods\Diva Physics Timing\physics.ini。
- 头发修正仍可能在横移时抖动，默认关闭。高刷解锁和 ReShade 需另行安装。

命令行和手动安装

- 命令行入口仍是 Install.cmd。使用 -GamePath "游戏目录" 指定路径，
  -Components Physics 或 -Components DLAA 分别安装单项。
  安装 DLAA 时可加 -NeuralRuntimePath "兼容的运行库路径" 导入神经渲染运行库。
- -Components Panels 只安装或更新统一面板，保留停用状态。
  -Components Panels -RepairPanels 会修复并启用面板。加 -Uninstall 可卸载指定组件，
  省略 -Components 则卸载两项本体和面板。
- 若游戏使用自定义模组目录，可从 payload\mods 手动复制所选模组到对应目录。
- 在 DMM 取消勾选可临时停用模组。若使用自定义模组目录，请从该目录手动移出模组。

English quick start

Install DivaModLoader first, exit the game, extract the entire ZIP, and open
Diva Mod Installer.exe. The GUI uses Simplified Chinese. Choose the game
folder, select the modules, and install. Launch the game from DMM and press Ctrl+F8
for the shared settings panel. Use the panel repair button for an existing installation.
Install.cmd remains available in English.
If needed, the installer downloads and verifies the NVIDIA DLSS runtime.
Existing settings and runtimes are preserved.
To uninstall, exit the game, select the installed mods and choose 「卸载所选」.
The installer moves their files to Diva Mod Installer Backups in the game folder.
Choose 「重新安装」 and then 「开始安装」 to reinstall with default settings.

来源与许可

https://github.com/xureimu-bit/diva-native-dlss
https://github.com/xureimu-bit/diva-physics-timing/tree/v0.1.18.1
https://github.com/blueskythlikesclouds/DivaModLoader/releases
https://github.com/NVIDIA/DLSS/releases/tag/v310.2.1

安装器源码在 Install.ps1 和 gui/。项目代码采用 MIT，第三方许可见 licenses/。
Codex 参与了模组、安装器和文档开发。两个模组均为实验版。
