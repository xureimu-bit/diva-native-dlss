# Diva Native DLSS

[![Release](https://img.shields.io/badge/Release-1.4.0--rc.5.2-00BADE?style=flat-square)](https://github.com/xureimu-bit/diva-native-dlss/releases)
![C++ / Direct3D 11](https://img.shields.io/badge/C%2B%2B17%20%2F%20Direct3D%2011-00599C?style=flat-square)
![NVIDIA NGX DLAA](https://img.shields.io/badge/NVIDIA%20NGX-DLAA-76B900?style=flat-square)
![C# / WPF / WebView2](https://img.shields.io/badge/C%23%20%2F%20WPF%20%2F%20WebView2-512BD4?style=flat-square)
[![MIT License](https://img.shields.io/badge/License-MIT-yellow?style=flat-square)](LICENSE)

为 **Hatsune Miku: Project DIVA Mega Mix+**（Steam Windows x64 / Direct3D 11）构建的原生分辨率 **DLAA 抗锯齿、SDR 场景调色与可选内置神经渲染** 模组，并配套 **C# / WPF / WebView2 简体中文图形安装器与游戏内统一设置面板**。

- **真几何运动矢量重建**：通过挂钩 D3D11 绘制调用并重放受支持的顶点着色器，利用 **Stream Output** 提取游戏变换后的裁剪空间顶点，重建包含摄像机、模型与骨骼动画的精确像素运动矢量与深度——不依赖游戏原有 TAA，也不使用屏幕图像估算的光流。
- **同分辨率 DLAA 与 UI 边界隔离**：采用 `PerfQualityValue = 5`（输入与输出分辨率一致），并在 GPU 事件 `pass_sprite` 边界前完成 DLAA / 神经渲染 / 调色合成，保证游戏后续歌词与 HUD 保持原始像素清晰度。
- **整合包 1.4.0-rc.5.2**：集成 **Diva Native DLSS 0.2.13**、**Diva Physics Timing 0.1.18**（物理模组）与 **Diva Mod Panels 0.1.8**（`Ctrl+F8` Project DIVA 原生风格游戏内面板），适配 **DMM PR56 / DivaModLoader**。

[下载简中整合包 1.4.0-rc.5.2](https://github.com/xureimu-bit/diva-native-dlss/releases) · [单独下载渲染模组 0.2.13.1](https://github.com/xureimu-bit/diva-native-dlss/releases/tag/easy-setup-v1.4.0-rc.5.1) · [可调物理模组](https://github.com/xureimu-bit/diva-physics-timing) · [English Documentation](#english)

---

**新版安装器**右上角可以检查 GitHub 整合包更新。退出游戏后，默认勾选已安装的模组，点击「更新所选」可保留个人设置。若 Ctrl+F8 没反应，先点「检查是否生效」，需要时再点「修复并启用面板」。[更新详情](easy-setup/RELEASE_NOTES.md)

## 目录导航

- [功能亮点总览](#功能亮点总览)
- [核心架构与渲染管线](#核心架构与渲染管线)
- [仓库目录结构](#仓库目录结构)
- [安装与使用指南](#安装与使用指南)
- [游戏内快捷键与配置说明](#游戏内快捷键与配置说明)
- [故障排查与边界说明](#故障排查与边界说明)
- [从源码构建与 GPU 实机验证](#从源码构建与-gpu-实机验证)
- [许可与第三方声明](#许可与第三方声明)
- [English](#english)

---

## 功能亮点总览

| 模块 / 组件 | 核心能力 | 关键技术实现 | 对应源码 / 文档 |
| :--- | :--- | :--- | :--- |
| **原生渲染模组**<br>`DivaNativeDLSS.dll` (`0.2.13`) | 原生分辨率 DLAA、16:10 / 超宽屏居中 16:9 场景对齐、可选内置神经渲染、独立 SDR 3D 场景调色、暂停画面保持与即时 A/B 对比 | MinHook 挂钩 D3D11 绘制与 `ID3DUserDefinedAnnotation`；`SceneRect` 场景/窗口布局对齐；Halton 子像素视口抖动；Stream Output 几何重放与跨帧顶点配对；D3D11/D3D12 共享 NT 句柄 + Fence 同步；`PipelineState` 全管线保护与 SEH 容错回退 | [src/main.cpp](src/main.cpp)<br>[src/render.hpp](src/render.hpp)<br>[src/scene_layout.hpp](src/scene_layout.hpp)<br>[src/neural.cpp](src/neural.cpp)<br>[src/color_grade.hpp](src/color_grade.hpp) |
| **物理与游戏内面板联动**<br>`DivaModPanels.dll` (`0.1.8`) + `Diva Mod Settings.exe` | 游戏内按 `Ctrl+F8` 从左侧滑入 Project DIVA 原生风格透明浮窗（支持 `Ctrl+[` / `Ctrl+]` 切页与启动后台预热），统一调整神经渲染、SDR 调色与 `Diva Physics Timing` (`0.1.18`) 头发/服装物理 | 无激活式 WinForms + WebView2 + `DirectComposition` 合成覆盖；启动 2.5 秒 `--hidden` 后台预热；`Local\Diva.NativePanel.v1.<pid>` 116 字节序列校验共享内存实现滑条即时预览与「按住看调色前」；互斥锁原子写回 INI 并触发 500 ms 热重载 | [easy-setup/panels/DivaModPanels.cpp](easy-setup/panels/DivaModPanels.cpp)<br>[easy-setup/gui/GameSettingsPanels.cs](easy-setup/gui/GameSettingsPanels.cs)<br>[easy-setup/gui/PanelComposition.cs](easy-setup/gui/PanelComposition.cs)<br>[src/panel_link.hpp](src/panel_link.hpp) |
| **简中图形安装器**<br>`Diva Mod Installer.exe` (`1.4.0-rc.5.2`) | Steam 游戏自动定位、显卡检测与默认勾选、组件独立安装/升级/备份卸载、运行库 SHA-256 校验与游戏内生效/场景捕获诊断 | C# / WPF 前端驱动 PowerShell 后端；支持 `nvngx_dlss.dll` (`310.2.1`) 自动拉取与校验、5 份 `nvngx_dlssnr.dll` 指纹白名单校验、DML `priority` 自动登记、基于日志与进程句柄的「检查是否生效」 | [easy-setup/Install.ps1](easy-setup/Install.ps1)<br>[easy-setup/RenderingStatus.ps1](easy-setup/RenderingStatus.ps1)<br>[easy-setup/gui/Installer.cs](easy-setup/gui/Installer.cs)<br>[easy-setup/README.md](easy-setup/README.md) |
| **GPU 自动化验证工具**<br>`gpu_test.exe` | 脱离游戏本体，在真实 D3D11 GPU 上自动化回归渲染管线与交互契约 | 构造离屏/交换链 3D 绘制、Resize、UI 深度保护、运动矢量精度、暂停与菜单变更透传、按键边缘防连发、`Ctrl+Fn` 热重绑、NR 缩放/风格切换/失败回退及调色 A/B 对比测试 | [gpu_test.cpp](gpu_test.cpp)<br>[CMakeLists.txt](CMakeLists.txt) |

---

## 核心架构与渲染管线

模组在 Direct3D 11 渲染帧生命周期内，利用 **MinHook** 拦截绘制调用、`ID3DUserDefinedAnnotation` 事件边界与窗口消息，将 3D 场景的几何重建与后处理严格隔离在 UI/歌词绘制之前：

```mermaid
flowchart TD
    subgraph HOOK["1. D3D11 绘制拦截与子像素抖动 (src/main.cpp, src/render.hpp)"]
        A["游戏提交 3D 场景 DrawIndexed / Draw / Instanced"] --> B["BeforeDraw: 校验全屏单采样与深度 + 注入 8 相位 Halton 子像素视口抖动"]
        B --> C["执行游戏原生 Draw 并立即恢复原始 Viewport"]
    end

    subgraph GEOM["2. 顶点着色器重放与 Stream Output 几何提取 (src/render.hpp)"]
        C --> D["AfterDraw: 以 DrawKey 索引双缓冲 GeometryHistory (32-512 MiB)"]
        D --> E["重放顶点着色器 + CaptureGS (D3D11_SO_NO_RASTERIZED_STREAM 提取 SV_Position)"]
        E --> F{"上一帧命中相邻历史?"}
        F -- "是" --> G["MotionGS 按 SV_PrimitiveID 对齐 + MotionPS 扣除抖动偏移重建 MV 与 CopyDepth"]
        F -- "否 (首帧/新物体)" --> H["记录当前帧几何历史并更新场景 Mask"]
    end

    subgraph NGX["3. 同分辨率 NGX DLAA 与可选跨 API 神经渲染 (src/common.hpp, src/neural.cpp)"]
        G --> I["PipelineState RAII 保存并恢复全 D3D11 管线状态"]
        H --> I
        I --> J["NVIDIA NGX D3D11 SuperSampling (PerfQualityValue=5 同分辨率 DLAA + SEH 保护)"]
        J --> K{"启用且 SHA-256 校验通过 nvngx_dlssnr.dll?"}
        K -- "否 / 失败自动回退" --> L["输出 DLAA 抗锯齿场景"]
        K -- "是 (白名单匹配)" --> M["D3D11/D3D12 共享 NT 句柄 + Shared Fence 同步 · ngx_shim 跨 API 神经渲染 (100% / 85%)"]
        M --> L
    end

    subgraph UI["4. pass_sprite 边界提交、调色与游戏内面板 (src/engine_ui.hpp, src/color_grade.hpp)"]
        L --> N["HookBeginEvent 命中 pass_sprite 边界 (UI 绘制前)"]
        N --> O["ResolveBeforeUI: 合成 DLAA/NR 与 SDR 3D 调色 (暂停时 HeldPS 保留冻结画面)"]
        O --> P["游戏继续在 pass_sprite 内绘制原始像素 UI 与歌词"]
        Q["Ctrl+F8 统一面板 (WebView2 + DirectComposition) · 共享内存 Diva.NativePanel.v1 实时预览"] -. "500 ms 热重载 & 预览帧" .-> O
    end

    subgraph VERIFY["5. 实机自动化回归 (gpu_test.cpp)"]
        R["gpu_test.exe (sr-uidepth-pause-keys 等套件) 验证 MV、UI 保留、暂停与按键"] -. "独立测试目录实机验证" .-> HOOK
    end
```

### 关键工程设计取舍

1. **为什么重放顶点着色器 + Stream Output，而非逆向相机矩阵或使用光流？**
   - 《初音未来 Project DIVA Mega Mix+》包含大量带骨骼蒙皮与动态材质变换的角色和舞台对象，仅靠相机矩阵无法表达非刚体运动，而屏幕空间光流容易在细线、发丝和透明特效边缘产生伪影。
   - 通过重放游戏自身的顶点着色器并将 `SV_Position` 经 `CaptureGS` 旁路至 Stream Output 缓冲区，可直接获得包含相机、模型矩阵与骨骼动画的精确裁剪空间坐标，且无需提取或修改任何游戏着色器。
2. **为什么以 `pass_sprite` GPU 标注事件作为提交边界？**
   - 仅仅依赖混合状态或渲染目标格式启发式猜测 UI 边界，容易将舞台透明特效误判为 UI。模组通过 [src/engine_ui.hpp](src/engine_ui.hpp) 校验游戏主程序中的 `pass_sprite` 入口并挂钩 `ID3DUserDefinedAnnotation`，确保在 `pass_sprite` 内首次真实 UI 绘制前提交 DLAA/NR 与 3D 场景调色，让歌词和 HUD 维持原始未抖动像素。
3. **跨 API（D3D11 → D3D12）神经渲染桥接与安全降级**
   - 可选的 `nvngx_dlssnr.dll` 运行在 D3D12 接口上。模组在内部创建隔离的私有 `ID3D12Device`、3 槽位命令分配器与 `ID3D11Fence`/`ID3D12Fence` 共享围栏，通过 `D3D11_RESOURCE_MISC_SHARED_NTHANDLE` 实现零拷贝共享资源交接，并在进入前通过 Windows CryptoAPI 校验运行库 SHA-256 及检测外部冲突插件；一旦初始化、创建或求值异常，即无缝回退至 DLAA，不中断游戏会话。
4. **共享内存无锁状态通道与无激活面板设计**
   - 游戏内面板进程（`Diva Mod Settings.exe`）通过 `DirectComposition` + WebView2 渲染（无需 ReShade），窗口设置为不抢占游戏键盘焦点，并通过 `Local\Diva.NativePanel.v1.<pid>`（116 字节序列号校验结构体 + 2000 ms 心跳超时保护）向渲染线程推送实时调色草稿与「按住看调色前」状态，避免面板异常退出导致预览残留。

---

## 仓库目录结构

```text
diva-native-dlss/
├── .github/
│   └── ISSUE_TEMPLATE/
│       └── bug_report.md           # Issue 问题反馈模板（引导附带日志、GPU/驱动与校验值）
├── dist/
│   └── mods/Diva Native DLSS/      # 模组默认分发配置（config.toml、settings.ini）
├── easy-setup/                     # 简中图形安装器、游戏内统一面板与整合包打包工具
│   ├── Install.cmd                 # 命令行安装入口
│   ├── Install.ps1                 # 核心安装/升级/备份卸载/SHA-256 校验脚本
│   ├── RenderingStatus.ps1         # 游戏运行态与日志诊断脚本（供「检查是否生效」调用）
│   ├── Package.py                  # 整合发行包组装与 SHA256SUMS.txt 生成脚本
│   ├── README.md / README.txt      # 整合安装器构建与详细用户手册
│   ├── RELEASE_NOTES.md            # 整合包 1.4.0-rc.5.2 更新说明
│   ├── gui/                        # C# / WPF 安装器与 WebView2 统一面板宿主源码
│   └── panels/                     # C++ DML 面板启动器 (DivaModPanels.cpp) 与前端 UI 资源
├── licenses/                       # 第三方许可原文（NVIDIA RTX SDK、MinHook、AeonSR）
├── src/                            # 核心 C++ / Direct3D 11 渲染模组源码
│   ├── main.cpp                    # DML 导出生命周期、MinHook 安装与窗口消息挂钩
│   ├── render.hpp                  # 抖动、Stream Output 捕获、运动矢量重建、合成与暂停保持
│   ├── scene_layout.hpp            # 16:10 / 超宽屏 / 独立场景纹理与可见区域布局对齐
│   ├── common.hpp                  # NGX D3D11 DLAA 封装与 SEH 安全调用包装
│   ├── state.hpp                   # D3D11 即时上下文完整管线状态保存与恢复 (PipelineState)
│   ├── neural.hpp / neural.cpp     # D3D11/D3D12 共享资源神经渲染桥接、SHA-256 校验与 GPU 耗时采样
│   ├── color_grade.hpp             # SDR 3D 场景调色参数映射与 HLSL 着色器
│   ├── engine_ui.hpp               # pass_sprite 前景边界校验辅助
│   └── panel_link.hpp              # 快捷键解析与共享内存控制通道 (PanelChannel)
├── third_party/
│   ├── aeon_sr/ngx_shim.cpp        # MIT 许可的 NGX 调用适配垫片（编译为 nr-shim/nvngx.dll）
│   └── minhook/                    # MinHook 源码与构建配置
├── CMakeLists.txt                  # MSVC x64 CMake 构建配置（DLL、Shim 与 gpu_test）
├── FetchSDK.ps1                    # 从固定 NVIDIA 提交拉取并校验 SHA-256 的 SDK 脚本
├── gpu_test.cpp                    # D3D11 独立 GPU 实机自动化测试宿主源码
├── LICENSE                         # 本项目自研代码与文档 MIT 许可证
├── RELEASE_NOTES.md                # 0.2.13.1 手动安装说明
└── THIRD-PARTY-NOTICES.md          # 第三方组件、SDK 与运行库权属声明
```

---

## 安装与使用指南

### 前置环境要求

- **操作系统**：Windows x64
- **游戏本体**：Steam 版 *Hatsune Miku: Project DIVA Mega Mix+*
- **模组加载器**：已通过 **DMM**（推荐 DMM PR56）安装 **DivaModLoader**
- **显卡与驱动**：支持 DLSS 的 **NVIDIA RTX** 显卡与对应驱动（仅使用物理模组或独立调色可不依赖 RTX，但 DLAA 与神经渲染需要 RTX）
- **面板依赖**：Microsoft Edge WebView2 Runtime（Windows 10/11 通常已内置，建议使用窗口或无边框窗口模式打开 `Ctrl+F8` 面板）

---

### 方式一：简中图形安装器（推荐，1.4.0-rc.5.2）

整合包 **1.4.0-rc.5.2** 包含 `Diva Native DLSS 0.2.13`、`Diva Physics Timing 0.1.18` 与 `Diva Mod Panels 0.1.8`。

1. 先通过 DMM 安装 DivaModLoader，并**完全退出游戏**。
2. 从 Releases 下载整合包并**完整解压整个 ZIP**，双击 `Diva Mod Installer.exe`。
3. 安装器会自动查找 Steam 游戏目录（也可手动选择包含 `DivaMegaMix.exe` 的目录）：
   - 检测到 NVIDIA RTX 显卡时默认勾选渲染与物理模组，其他显卡默认仅勾选物理模组，可按需独立选择；
   - 若游戏根目录缺少 `nvngx_dlss.dll`，安装器会从 NVIDIA 官方 GitHub 仓库下载 `310.2.1`（约 47 MiB）并自动核对 SHA-256；
   - 支持从已验证的 `0.2.4` – `0.2.13` 升级并保留原有 `settings.ini` 与 `color.ini`；
   - 安装器同时安装统一面板并自动登记 DMM 加载顺序，已装本体的玩家可点击「修复并启用面板」（注意：只修复面板不会更新渲染器）。
4. 从 DMM 启动游戏，进入 3D PV 后按 **`Ctrl+F8`** 打开或收起统一设置面板（无需 ReShade）。
5. 播放 3D PV 约 10 秒后保持游戏运行，可在安装器点击「**检查是否生效**」，查看 DMM 启用状态、DLAA、内置神经渲染、调色及物理修正的实际运行结果。
6. **卸载与命令行**：退出游戏后在安装器勾选模组并点击「卸载所选」，原文件与配置会完整备份至游戏目录下的 `Diva Mod Installer Backups`。高级用户也可继续使用 [Install.cmd](easy-setup/Install.cmd) / [Install.ps1](easy-setup/Install.ps1)（支持 `-GamePath`、`-Components DLAA|Physics|Panels|Both`、`-NeuralRuntimePath`、`-Uninstall`）。更多细节见 [整合包详细说明](easy-setup/README.txt)。

---

### 方式二：手动安装渲染模组（0.2.13.1）

适用于 Steam 版 Project DIVA Mega Mix+，Windows x64。此包只含渲染模组及配套文件。想用 Ctrl+F8 图形面板，请直接下载同一发布页的简中整合包。

1. 通过 DMM 安装 DivaModLoader 并退出游戏。首次安装把压缩包内的 `mods` 文件夹复制到游戏根目录。
2. 如果已安装整合包 rc.5，只需备份并替换 `mods/Diva Native DLSS/DivaNativeDLSS.dll`。保留现有配置和运行库。更早版本建议用整合包升级。
3. DLAA 需要 NVIDIA RTX 显卡和游戏根目录下的 `nvngx_dlss.dll`，可从 [NVIDIA](https://github.com/NVIDIA/DLSS/releases/tag/v310.2.1) 获取。可选神经渲染需另行提供兼容的 `nvngx_dlssnr.dll`，放进模组的 `nr-runtime` 文件夹。两份 NVIDIA 运行库均不随包分发。
4. 在 DMM 中启用 Diva Native DLSS。手动安装后如需快捷键，将模组 `settings.ini` 的 `ShortcutMode` 改为 `2`。默认键位下，Ctrl+F4 切换 DLAA，Ctrl+F5 切换运动矢量预览，Ctrl+F6 重置历史，Ctrl+F7 切换神经渲染。

此次修订的 DLL 内部版本仍为 0.2.13。切换运动预览后会重置历史画面。已正常工作的神经渲染在暂停保留画面时继续显示生效，暂停中切换预览则可能需要恢复播放才能重新出图。

[本次更新详情](https://github.com/xureimu-bit/diva-native-dlss/releases/tag/easy-setup-v1.4.0-rc.5.1) · [完整说明](https://github.com/xureimu-bit/diva-native-dlss/blob/easy-setup-v1.4.0-rc.5.2/README.md)

---

### 方式三：开发预览版内置神经渲染与调色（0.2.13）

> [!IMPORTANT]
> 本项目**不附带也不分发** `nvngx_dlssnr.dll`。用户需自行取得兼容的运行库文件，模组与安装器均会在加载前执行 **SHA-256 精确白名单校验**（同版本号可能对应多个不同构建，请务必以 SHA-256 为准）。

1. **导入运行库**：
   - 使用图形安装器时，勾选 `Diva Native DLSS` 后点击右侧「选择 DLL 文件」导入自备的 `nvngx_dlssnr.dll`（安装器会即时校验并导入至 `mods/Diva Native DLSS/nr-runtime/nvngx_dlssnr.dll`）；
   - 手动安装也可自行将校验通过的文件放入 `mods/Diva Native DLSS/nr-runtime/`。
2. **避免双路径冲突**：启动前请停用游戏内的外部 Bridge、Feeder 及其他神经渲染插件（模组在检测到 `dlss5-bridge.addon64`、`AeonSR.addon64` 等已知外部插件时会自动停用内置 NR 并回退至 DLAA）。
3. **当前已验证的五份运行库 SHA-256 校验表**（与 [src/neural.cpp](src/neural.cpp) 及 [Install.ps1](easy-setup/Install.ps1) 保持严格同步）：

| 版本号 | 构建来源标识 | SHA-256 校验值 | 兼容性 |
| :--- | :--- | :--- | :--- |
| `310.8.0.0` | 早期支持版 | `4B8D19BC3EFF58A084F5ECA7489C921501C203450169FB82FF4F649A4482BA05` | 已验证兼容 |
| `310.8.0.0` | Magpie / Community | `984BEE0F775C277D5829B8FD6775D53A7B0F75396C852B3AAF06A18375F81014` | 已验证兼容 |
| `310.8.0.0` | RenoDX 适配版 | `8270B350CD82DE5CE89806872CDD6B6A9249B80836B91BBEB3573470744CC206` | 已验证兼容 |
| `310.8.SF.0` | 033 Vulkan 适配版 | `6EB209E764F39872625DEBD6ABAF45E2BB6322F6F270F781F70C059AE30B3927` | 已验证兼容 |
| `310.9.16.0` | 033 7.0.6 适配版 | `CDFA6C1EC784867182164C7836F324F087B5C9F374D0C9FE46F54999FEABF3ED` | 已验证兼容 |

> [!WARNING]
> 同为 `310.8.0.0` 的 `NVIDIA-Original`（SHA-256 以 `E16BCF15E16E` 开头）在验证环境中创建 NR 功能时会返回 `BAD00001`，无法使用，请选用上表中的兼容文件。运行库缺失、校验失败或加载/求值异常时，模组会自动回退至纯 DLAA 模式。

4. **面板调节与调色**：
   - 播放 3D PV 时按 `Ctrl+F8`，在「神经渲染」页可切换 DLAA、内置 NR、画面风格（默认 / 自然 / 电影）、NR 处理分辨率（`100%` 或 `85%`，后者可降低推理开销而保持游戏、DLAA 与歌词原分辨率）及四项微调滑条，下方状态栏实时反映当前是否生效。
   - 「调色」页支持**关闭 DLAA 后独立使用**（作用于游戏 SDR 3D 场景，歌词与 UI 保持原色），涵盖曝光、色温/色调白平衡、对比度、明暗区、饱和度、色相与 RGB 三路（Lift / Gamma / Gain）调节；拖动滑条即时预览，暂停 3D PV 时可按住「**按住看调色前**」在同一帧画面做 A/B 对比，点击「应用并保存」写入 `color.ini`。

---

## 游戏内快捷键与配置说明

开发预览版（`0.2.13`）首次安装默认使用「仅面板」模式（`ShortcutMode=0`），可在 `Ctrl+F8` 面板（`Ctrl+[` / `Ctrl+]` 切页）的「快捷键」区域切换为「`Ctrl + 功能键`」或「直接使用功能键」并自定义按键（`F8` 保留给统一面板）。较早版本及不含快捷键字段的旧配置沿用以下默认热键：

| 默认按键 | 作用 | 说明 |
| :---: | :--- | :--- |
| `F4` | 切换 DLAA 开关 | 显示短暂状态提示；长按仅触发一次（`WM_KEYDOWN` 首次按压边缘触发） |
| `F5` | 运动矢量可视化 | 诊断开关；正常游玩时请保持关闭 |
| `F6` | 重置时间历史 | 清空几何历史缓存并重置 DLAA / NR 帧间累积 |
| `F7` | 切换内置神经渲染 | 0.2.5 及以后版本可用；依赖已开启的 DLAA 与有效运行库 |

模组会定期检测文件修改时间（约每 500 ms）热重载 `mods/Diva Native DLSS/settings.ini` 与 `color.ini`（也可通过面板保存触发即时重载）。默认配置见 [dist/mods/Diva Native DLSS/settings.ini](dist/mods/Diva%20Native%20DLSS/settings.ini)：

```ini
[DLSS]
Enable=1
DebugMotion=0
TraceOnly=0
CaptureOnly=0
ShowStatus=1
HistoryMB=128
ShortcutMode=0
KeyDLAA=4
KeyMotion=5
KeyReset=6
KeyNR=7
NeuralIntensity=100
NeuralLocalTone=100
NeuralLocalStructure=100
NeuralSkinStructure=-100
NeuralStyle=2
NeuralResolutionScale=100
NeuralProfile=0
```

- `Enable` / `ShowStatus`：分别控制 DLAA 主开关与左上角状态提示条；`TraceOnly`、`CaptureOnly` 与 `DebugMotion` 为诊断选项，正常游玩请保持 `0`。
- `HistoryMB`：跨帧几何历史缓冲上限（范围 `32` – `512` MiB，默认 `128` MiB）。
- `NeuralProfile`：设为 `1` 时每 8 帧采样一次 D3D11/D3D12 GPU 时间戳并在日志输出输入准备、跨 API 交接、模型推理与合成耗时（毫秒）。
- 运行日志输出至 `mods/Diva Native DLSS/DivaNativeDLSS.log`，NGX 与 NR 缓存分别位于同目录下的 `ngx-cache` 和 `nr-cache`。

---

## 故障排查与边界说明

本模组仍为**实验性渲染实现**，受限于 D3D11 运行时旁路机制与游戏管线特性，存在以下支持范围与已知技术边界：

- **支持范围与已知限制**：当前源码 `0.2.13` 除匹配显示器分辨率的单采样场景外，还支持在 **16:10 或超宽屏中居中的 16:9 场景**；渲染器接受与屏幕同宽高比或 16:9 的独立场景纹理（线性尺寸约为可见区域的 2/3 至 2 倍，最低 `640×360`），深度与运动矢量按同一采样点对齐，DLAA 在可见输出分辨率运行，4× MSAA 已通过离屏测试。绘制类型覆盖常见 `TRIANGLELIST` / `TRIANGLESTRIP` 及有限实例绘制（单次实例上限 64）；自定义偏移、间接绘制（Indirect Draw）、特殊 Geometry / Hull / Domain Shader、部分半透明效果/粒子、切镜头瞬间及改变 UI 绘制顺序的模组仍可能不兼容或出现短暂拖影。
- **渲染特性边界**：模组仅提供**同分辨率 DLAA**，不提供降低内部渲染分辨率的超分档位（如 Quality/Performance）或帧生成（Frame Generation）。DLAA 与内置神经渲染均会带来额外的 GPU 算力与显存开销，不同 PV、分辨率与其他渲染模组的组合需自行验证。
- **暂停画面保持机制**：当游戏暂停、不再提交 3D 场景绘制时，模组会缓存最近一帧已处理画面并通过 5 点像素比对（`MatchesFrozenScene`）仅保留未变化区域、透传变化的菜单与 UI；当检测到明显场景切换时会自动放弃旧缓存。
- **排障思路**：
  1. 若感觉无效果，先使用图形安装器的「检查是否生效」功能或查看 `DivaNativeDLSS.log` 中的 `NGX init`、`DLSS create`、`evaluate` 及 `NR` 状态行；
  2. 在缺少运行库、硬件不支持或求值失败时，请勿将调试轮廓或锐化误认为 DLAA 已成功运行；
  3. 提交 Issue 前请先使用 [问题反馈模板](.github/ISSUE_TEMPLATE/bug_report.md)，附上游戏版本、GPU 与驱动版本、PV 名称、开关对比及脱敏后的日志片段（**上传前务必删除个人目录路径**）。

---

## 从源码构建与 GPU 实机验证

### 1. 构建 C++ 渲染模组与调用垫片

构建环境要求：**Visual Studio 2022（C++ 桌面开发工作负载）**、**Windows SDK**、**CMake 3.20+**（仅支持 Windows x64 MSVC 静态运行时 `/MT`）。在仓库根目录执行：

```powershell
powershell -ExecutionPolicy Bypass -File .\FetchSDK.ps1
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

- [FetchSDK.ps1](FetchSDK.ps1) 从固定的 NVIDIA 官方提交（`374959484e79a640feaba44c93ac8cfb0a03f5b5`）拉取 `nvsdk_ngx*.h`、`nvsdk_ngx_s.lib` 与 `LICENSE.txt` 至 `third_party/ngx/`（不纳入 Git 版本控制），并逐文件校验 **SHA-256**。构建前请仔细阅读 NVIDIA 许可条款。
- 编译产物位于 `build/Release/DivaNativeDLSS.dll` 与 `build/nr-shim/Release/nvngx.dll`（对应 [CMakeLists.txt](CMakeLists.txt) 中的 `DivaNativeDLSS` 与 `DivaNeuralShim` 目标）。本地重新构建不保证二进制逐字节一致。

### 2. 运行 D3D11 GPU 自动化验证 (`gpu_test.exe`)

CMake 默认同时构建独立验证程序 `build/Release/gpu_test.exe`（源码见 [gpu_test.cpp](gpu_test.cpp)）。在**独立测试目录**（切勿在游戏目录运行，因为测试会直接改写测试目录下的 `settings.ini` 与 `color.ini`）放入 `DivaNativeDLSS.dll`、`settings.ini`（建议将 `ShowStatus=0`）和 `nvngx_dlss.dll`，然后执行：

```powershell
# 按键测试需要在测试配置中设 ShortcutMode=1
.\gpu_test.exe sr-uidepth-pause-keys .\DivaNativeDLSS.dll
# 内置神经渲染测试还需要兼容的运行库、nr-shim 和 NeuralRendering=1
.\gpu_test.exe offscreen-nr-inset .\DivaNativeDLSS.dll
.\gpu_test.exe offscreen-nr-wide .\DivaNativeDLSS.dll
.\gpu_test.exe offscreen-nr-ssaa .\DivaNativeDLSS.dll
.\gpu_test.exe offscreen-nr-inset-msaa .\DivaNativeDLSS.dll
```

- 该验证需要真实 NVIDIA GPU，覆盖离屏/交换链场景处理、分辨率 `ResizeBuffers` 切换、UI 深度与原始像素保留、暂停状态保持与变化 UI 透传、场景切换清缓存、`WM_KEYDOWN` 短按/长按边缘防抖、以及 `Ctrl+Fn` 热重绑逻辑。
- [gpu_test.cpp](gpu_test.cpp) 亦支持传入 `motion`、`strip`、`instanced`、`-nr` / `-fallback`、`scale`、`-style`、`tuning`、`-color` / `color-only` / `compare` 等参数组合用于专项回归。

### 3. 构建图形安装器、面板与整合发布包

如需构建 `Diva Mod Installer.exe`、`DivaModPanels.dll` / `Diva Mod Settings.exe` 或组装完整发行包（需额外准备 WebView2 SDK NuGet 包及已发布的 `DivaPhysicsTiming-0.1.18.1.zip`）：

```powershell
# 1) 使用系统自带 .NET Framework 4.x csc.exe 构建安装器 EXE
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\easy-setup\gui\Build.ps1

# 2) 构建游戏内统一面板（需指定 WebView2 SDK NuGet 包路径）
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\easy-setup\panels\Build.ps1 -OutputDirectory .\easy-setup\build\panels -WebViewSdk <path-to-Microsoft.Web.WebView2.nupkg>

# 3) 校验各组件版本与物理包 SHA-256 并组装整合包（Python 3.11+）
python .\easy-setup\Package.py --render-build .\build --panels .\easy-setup\build\panels --installer ".\easy-setup\Diva Mod Installer.exe" --physics-zip "<path-to-DivaPhysicsTiming-0.1.18.1.zip>" --output ".\easy-setup\dist\Diva-Mods-Easy-Setup-1.4.0-rc.5.2.zip"
```

详情请参阅 [easy-setup/README.md](easy-setup/README.md) 与 [easy-setup/Package.py](easy-setup/Package.py)。

---

## 致谢

- 程序开发：[OpenAI Codex](https://openai.com/codex/)
- 界面设计与实现：<img src="https://avatars.githubusercontent.com/u/200291788?v=4&amp;s=40" width="20" height="20" alt="Gemini"> [Google Antigravity（反重力）](https://antigravity.google/)

## 许可与第三方声明

- **本项目自有代码与文档**：采用 [MIT 许可证](LICENSE)。
- **第三方组件与许可**：MinHook、NVIDIA DLSS/NGX SDK、Aeon SR 垫片以及面板使用的 WebView2 / 开源字体分别适用各自原始许可条款，完整清单与声明见 [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) 及 [licenses/](licenses/)（[NVIDIA-RTX-SDK-LICENSE.txt](licenses/NVIDIA-RTX-SDK-LICENSE.txt)、[MinHook-LICENSE.txt](licenses/MinHook-LICENSE.txt)、[AeonSR-LICENSE.txt](licenses/AeonSR-LICENSE.txt)）。
- **合规边界**：本项目为非官方模组，游戏及 NVIDIA 相关商标均归其各自权利人所有。本仓库与任何发布包均**不分发**游戏可执行文件、从游戏提取的着色器、NVIDIA 专有运行库（`nvngx_dlss.dll` / `nvngx_dlssnr.dll`）或商业 ReShade 插件。

---

## English

### Overview

**Diva Native DLSS** is an experimental Direct3D 11 rendering mod for **Hatsune Miku: Project DIVA Mega Mix+** (Windows x64 / Steam), paired with a Simplified Chinese WPF + WebView2 installer and shared in-game settings overlay (**Easy Setup 1.4.0-rc.5.2**).

- **Native-Resolution DLAA (`0.2.13`)**: Runs NVIDIA NGX SuperSampling in full-resolution DLAA mode (`PerfQualityValue = 5`, matching visible output extent; supports centered 16:9 scenes on 16:10/ultrawide displays and independent 2/3x–2x scene targets with offscreen-tested 4x MSAA; no internal resolution downscaling or frame generation).
- **Geometry-Based Motion Reconstruction**: Hooks D3D11 draw calls via MinHook, applies 8-phase Halton sub-pixel viewport jitter, replays supported vertex shaders into D3D11 Stream Output (`CaptureGS`, `D3D11_SO_NO_RASTERIZED_STREAM`), and pairs transformed vertices across frames (`MotionGS` / `MotionPS`) to reconstruct exact camera, model, and skeletal motion vectors without relying on original game TAA or screen-space optical flow.
- **Pre-UI Commit Boundary (`pass_sprite`)**: Hooks `ID3DUserDefinedAnnotation` and resolves DLAA, optional built-in neural rendering, and SDR 3D scene color grading right before the game's UI/lyrics pass, preserving native pixel crispness for lyrics and HUD elements. During pause, `HeldPS` / `GradeHeldPS` preserves the frozen processed 3D frame while letting changing menus remain native, and discards stale output on scene cuts.
- **Optional Cross-API Neural Rendering & Unified Control Panel**: Supports user-supplied `nvngx_dlssnr.dll` verified against 5 pinned SHA-256 digests (`310.8.0.0` x3, `310.8.SF.0`, `310.9.16.0`; falls back to DLAA on missing/invalid runtime or evaluation failure) over a private D3D12 device with shared NT-handle textures and fences (`src/neural.cpp`, `third_party/aeon_sr/ngx_shim.cpp`). Press `Ctrl+F8` in-game for the non-activating Project DIVA-styled WebView2 + DirectComposition panel (`Diva Mod Panels 0.1.8`, with background pre-warming and `Ctrl+[` / `Ctrl+]` tab switching), offering live color grading preview, press-and-hold A/B comparison in paused 3D PVs, NR resolution scale (`100%` / `85%`) & styles, hotkey modes, scene-capture diagnostics, and integrated `Diva Physics Timing 0.1.18` controls.

### Quick Installation & Verification

- **Easy Setup `1.4.0-rc.5.2` (Simplified Chinese GUI)**: Install DivaModLoader via DMM (tested with DMM PR56), exit the game, extract the entire [Easy Setup ZIP](https://github.com/xureimu-bit/diva-native-dlss/releases), and run `Diva Mod Installer.exe` (CLI `easy-setup/Install.cmd` remains available in English). The installer auto-detects Steam libraries, installs selected components, downloads & SHA-256 verifies `nvngx_dlss.dll` (`310.2.1`) from NVIDIA's GitHub repository if missing, validates optional user-supplied `nvngx_dlssnr.dll` by SHA-256, configures DML load priority, and provides a live status check (`检查是否生效`) backed by [RenderingStatus.ps1](easy-setup/RenderingStatus.ps1).
- **Standalone renderer 0.2.13.1** — Download DivaNativeDLSS-0.2.13.1.zip from [the release](https://github.com/xureimu-bit/diva-native-dlss/releases/tag/easy-setup-v1.4.0-rc.5.1). Preserve existing settings on upgrade. For manual installs without the unified panel, set `ShortcutMode=2` for Ctrl + function keys.
- **Shortcuts & Config**: Fresh `0.2.13` installs default to panel-only hotkeys (`ShortcutMode=0`), customizable via `Ctrl+F8`. Legacy configs retain `F4` (DLAA toggle), `F5` (motion vector debug), `F6` (temporal history reset), and `F7` (NR toggle). `settings.ini` and `color.ini` hot-reload every ~500 ms; logs are written to `DivaNativeDLSS.log`.

### Build & GPU Test Harness

Requires **Visual Studio 2022** (Desktop development with C++), **Windows SDK**, and **CMake 3.20+** on Windows x64:

```powershell
powershell -ExecutionPolicy Bypass -File .\FetchSDK.ps1
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

`FetchSDK.ps1` downloads pinned NVIDIA NGX headers/static library from commit `374959484e79a640feaba44c93ac8cfb0a03f5b5` into `third_party/ngx/` (excluded from Git) and verifies every file's SHA-256 digest. Built binaries are not guaranteed to be byte-for-byte identical to prebuilt validated release DLLs.

To run the real-GPU D3D11 regression harness (`gpu_test.exe`) in an **isolated test folder** (never inside the game directory, as it mutates `settings.ini` / `color.ini`) containing `DivaNativeDLSS.dll`, `settings.ini` (`ShowStatus=0`), and `nvngx_dlss.dll`:

```powershell
.\gpu_test.exe sr-uidepth-pause-keys .\DivaNativeDLSS.dll
.\gpu_test.exe offscreen-nr-inset .\DivaNativeDLSS.dll
.\gpu_test.exe offscreen-nr-wide .\DivaNativeDLSS.dll
.\gpu_test.exe offscreen-nr-ssaa .\DivaNativeDLSS.dll
.\gpu_test.exe offscreen-nr-inset-msaa .\DivaNativeDLSS.dll
```

### Scope, Boundaries & Licensing

- **Experimental Scope**: Targets display-sized single-sampled scenes, centered 16:9 scenes on 16:10/ultrawide displays, independent 2/3x–2x scene targets (min `640x360`, offscreen-tested with 4x MSAA), common `TRIANGLELIST`/`TRIANGLESTRIP` draws, and bounded instanced draws (up to 64 instances). Custom offsets, indirect draws, custom GS/HS/DS/SO shaders, some transparencies/particles, camera cuts, and mods altering UI draw order may still be incompatible or exhibit ghosting.
- **Acknowledgments**: [OpenAI Codex](https://openai.com/codex/) assisted with programming, and <img src="https://avatars.githubusercontent.com/u/200291788?v=4&amp;s=40" width="20" height="20" alt="Gemini"> [Google Antigravity](https://antigravity.google/) assisted with UI design and implementation.
- **Licenses**: Project code and documentation are MIT-licensed ([LICENSE](LICENSE)). Third-party components (MinHook, NVIDIA DLSS/NGX SDK, Aeon SR shim, WebView2, and fonts) retain their own licenses; see [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) and [licenses/](licenses/). No game binaries, extracted game shaders, NVIDIA runtimes, or commercial ReShade addons are distributed in this repository.
