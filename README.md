# Diva Native DLSS

为 **Hatsune Miku: Project DIVA Mega Mix+** 添加原生分辨率 DLAA、调色和可选的内置神经渲染。整合包 **1.4.0-rc.4** 包含 Diva Native DLSS **0.2.12**、物理模组和统一面板。加载器使用 **DMM PR56**。

输入与输出分辨率相同，采用 DLAA 模式。运动信息通过游戏实际绘制的几何重建，包含摄像机、模型和骨骼变化；不依赖游戏原有 TAA，也不使用屏幕图像估算的光流。

[下载简中整合包 1.4.0-rc.4](https://github.com/xureimu-bit/diva-native-dlss/releases/tag/easy-setup-v1.4.0-rc.4) · [单独下载 DLAA 0.2.4](https://github.com/xureimu-bit/diva-native-dlss/releases/tag/v0.2.4) · [可调物理模组](https://github.com/xureimu-bit/diva-physics-timing)

## 安装

需要 Windows x64、支持 DLSS 的 NVIDIA RTX 显卡与驱动，以及可加载 DLL 模组的 DivaModLoader / DMM。测试环境为 Direct3D 11。

### 简中图形安装器

先通过 DMM 安装 DivaModLoader 并完全退出游戏。完整解压整合包，双击 `Diva Mod Installer.exe`。安装器会查找 Steam 游戏目录，渲染和物理模组可独立选择，缺少 NVIDIA 运行库时会下载并校验。用 DMM 启动游戏后按 `Ctrl+F8` 打开统一面板。 [整合安装说明](easy-setup/README.txt)

### 手动安装 DLAA

1. 完全退出游戏，下载 Release 中的 `DivaNativeDLSS-0.2.4.zip`，解压到游戏根目录。最终应有 `mods/Diva Native DLSS/DivaNativeDLSS.dll`。
2. 从 [NVIDIA 官方 DLSS 仓库](https://github.com/NVIDIA/DLSS) 单独获取 `nvngx_dlss.dll`，放在游戏根目录，也就是游戏 EXE 所在目录。安装包不包含 NVIDIA 运行库。
3. 在 DMM 中勾选 **Diva Native DLSS**，通过 DMM 启动。先进入一个 3D PV 确认效果。
4. 更新时先备份自己的 `settings.ini`。卸载可在 DMM 中取消勾选，或退出游戏后删除该模组文件夹。

普通 DLAA 不需要 ReShade。0.2.4 的游戏内神经渲染可通过外部 Bridge 接入。

### 开发预览版的神经渲染与调色

开发版可以在 DLAA 之后、游戏绘制歌词与界面前调用神经渲染。勾选安装器的 Diva Native DLSS，并通过「选择 DLL 文件」导入兼容的 `nvngx_dlssnr.dll`。玩家手动安装时也可以把运行库放入 `mods/Diva Native DLSS/nr-runtime/`。这一步使用玩家自行取得的文件，模组和安装包均不附带该运行库。

0.2.12 支持五份经过验证的运行库，涵盖 310.8.0.0、310.8.SF.0 和 310.9.16.0。310.8.0.0 有多个同版本文件，请按 SHA-256 核对兼容性。 [运行库校验值](easy-setup/README.txt)

请停用外部 Bridge、Feeder 和神经渲染插件，再从 DMM 启动。播放 3D PV 时，按 `Ctrl+F8`，在「神经渲染」页开启 DLAA 和神经渲染，再应用设置。运行状态会提示是否成功。校验、加载或求值失败时回到 DLAA。

「调色」可独立使用。拖动滑条能即时预览，也可在暂停镜头中按住「按住看调色前」比较同一幅画面。保存时写入独立的 `color.ini`。更多内容见 [开发预览版说明](easy-setup/README.txt)。

## 游戏内按键

开发预览版首次安装通过 `Ctrl+F8` 面板切换效果。在「快捷键」中可设定功能键或 Ctrl 组合键。较早版本与没有快捷键字段的旧配置使用下表的默认键位。

| 按键 | 作用 |
| --- | --- |
| F4 | 切换 DLAA，并显示短暂的开关提示；长按只切换一次 |
| F5 | 运动矢量可视化；正常游玩时保持关闭 |
| F6 | 重置时间历史 |
| F7 | 切换内置神经渲染（0.2.5 及以后） |

快捷键可能与其他模组重叠。`mods/Diva Native DLSS/settings.ini` 每隔一段时间重新读取，可在运行中修改：

```ini
[DLSS]
Enable=1
DebugMotion=0
TraceOnly=0
CaptureOnly=0
ShowStatus=1
HistoryMB=128
```

`Enable` 为开关，`ShowStatus` 控制提示；`TraceOnly`、`CaptureOnly` 为诊断选项，正常使用保持 0。日志输出到模组目录的 `DivaNativeDLSS.log`，运行库缓存位于 `ngx-cache`。

## 实现与范围

- 重放受支持的顶点着色器，通过 Stream Output 取得游戏变换后的几何，再将前后帧顶点对应生成深度和运动矢量。
- 使用子像素抖动及同分辨率 NGX SuperSampling / DLAA 输出；不提供降低内部渲染分辨率或帧生成。
- 在 GPU 的 `pass_sprite` 事件边界提交场景处理，使后续歌词和 UI 绘制继续使用原始像素。0.2.4 包含该提交边界修正。
- 暂停时尝试保留最近的处理画面，并保留变化的菜单/UI；明显场景变化会放弃旧结果。

当前源码 0.2.13 还支持在 16:10 或超宽屏中居中的 16:9 场景。渲染器接受与屏幕同宽高比或 16:9 的独立场景纹理，线性尺寸约为可见区域的 2/3 至 2 倍，最低为 640×360。深度与运动矢量按同一采样点对齐，DLAA 在可见输出分辨率运行。4× MSAA 已通过离屏测试。自定义偏移、间接绘制、特殊几何着色器和改变 UI 绘制顺序的模组仍可能不兼容。

如果没有效果，检查日志中的 NGX 初始化、DLSS 创建和求值结果。缺少运行库、硬件不支持或求值失败时，不应把可视化轮廓误认为 DLAA 已成功运行。报告问题时请提供游戏版本、GPU/驱动、PV 名称、开关对比与相关日志片段，上传前删掉个人路径。

## 从源码构建

需要 Visual Studio 2022 的 C++ 桌面开发工具、Windows SDK、CMake 3.20+。在仓库目录执行：

```powershell
powershell -ExecutionPolicy Bypass -File .\FetchSDK.ps1
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

`FetchSDK.ps1` 从固定 NVIDIA 提交下载 SDK 头文件、静态库和许可证，并校验 SHA-256。请阅读 NVIDIA 的许可条款。下载的 SDK 不纳入 Git。

输出为 `build/Release/DivaNativeDLSS.dll`。重新构建不保证二进制逐字节一致。

同时生成 D3D11 GPU 验证程序 `gpu_test.exe`。在独立测试目录放置 DLL、`settings.ini` 和 `nvngx_dlss.dll`，将 `ShowStatus=0`，然后执行：

```powershell
# 按键测试需要在测试配置中设 ShortcutMode=1
.\gpu_test.exe sr-uidepth-pause-keys .\DivaNativeDLSS.dll
# 内置神经渲染测试还需要兼容的运行库、nr-shim 和 NeuralRendering=1
.\gpu_test.exe offscreen-nr-inset .\DivaNativeDLSS.dll
.\gpu_test.exe offscreen-nr-wide .\DivaNativeDLSS.dll
.\gpu_test.exe offscreen-nr-ssaa .\DivaNativeDLSS.dll
.\gpu_test.exe offscreen-nr-inset-msaa .\DivaNativeDLSS.dll
```

该验证覆盖场景处理、UI 保留、暂停和短按/长按逻辑，需要真实 GPU。它会更改测试目录中的配置，请不要在游戏目录运行。

## 许可

项目自己的代码采用 [MIT](LICENSE)。MinHook、NVIDIA SDK 及运行库保留各自条款，见 [第三方声明](THIRD-PARTY-NOTICES.md)。游戏及 NVIDIA 商标属于其各自权利人，本项目为非官方模组。

## English

The 1.4.0-rc.4 release candidate bundles DLAA, color grading, physics controls, and a shared in-game panel for an existing DivaModLoader / DMM setup. Extract the entire ZIP and launch `Diva Mod Installer.exe`. [Download the Simplified Chinese installer](https://github.com/xureimu-bit/diva-native-dlss/releases/tag/easy-setup-v1.4.0-rc.4)

The development preview adds a shared settings panel on Ctrl+F8, live scene color grading, and optional neural rendering using a verified user-supplied runtime. The panel reports actual processing and supports a press-and-hold color comparison in paused 3D PVs. Fresh installs use the panel to control effects. Older INI files retain their function keys. The linked 0.2.4 release provides full-resolution DLAA using motion vectors reconstructed from the game's transformed geometry. Obtain `nvngx_dlss.dll` from NVIDIA for manual installation. See the third-party notices for the SDK and runtime terms.
