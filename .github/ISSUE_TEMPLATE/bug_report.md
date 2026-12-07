---
name: 问题反馈 / Bug Report
about: 反馈 Diva Native DLSS 渲染异常、安装器问题或面板联动故障 / Report rendering, installer, or panel issues
title: "[Bug] "
labels: bug
---

> 提交前请先对照 [README 排障指引](../../README.md#故障排查与边界说明) 与 [安装包说明](../../easy-setup/README.txt) 检查 `DivaNativeDLSS.log`、运行库 SHA-256 与 DMM 启用状态。
> **上传日志或截图前，请务必删除或脱敏其中的个人用户名与本地目录路径。**

## 1. 环境信息 / Environment

- **游戏版本 / Game Version**: Hatsune Miku: Project DIVA Mega Mix+（Steam 构建号或版本）
- **模组 / 整合包版本 / Mod & Easy Setup Version**: 例如 `Easy Setup 1.4.0-rc.4` / `Diva Native DLSS 0.2.12` / `0.2.4`
- **加载器版本 / Loader**: DivaModLoader / DMM 版本（例如 `DMM PR56`）
- **显卡与驱动 / GPU & Driver**: 例如 `NVIDIA GeForce RTX 4070 Ti / Driver 610.47`
- **显示模式与分辨率 / Display & Resolution**: 窗口 / 无边框 / 全屏，例如 `1920x1080`
- **其他渲染/物理相关模组 / Other Mods**: 是否同时启用 ReShade（及外部 Bridge/Feeder 插件）、高刷解锁、物理模组等

## 2. 运行库与配置 / Runtime & Config

- **`nvngx_dlss.dll` 来源与版本**: （例如安装器下载的 `310.2.1` 或手动获取版本）
- **是否启用内置神经渲染 (`nvngx_dlssnr.dll`)**: 是 / 否（若启用，请填写文件版本与 SHA-256 前 8 位或完整校验值，并确认已停用外部 Bridge 插件）
- **`settings.ini` 关键开关**:
  - `Enable`: `1` / `0`
  - `TraceOnly` / `CaptureOnly` / `DebugMotion`: （正常使用应保持 `0`）
  - `NeuralRendering` / `NeuralResolutionScale` / `NeuralStyle`:

## 3. 问题描述与复现步骤 / Description & Steps

- **涉及 PV 名称 / 场景**:
- **复现步骤**:
  1. 
  2. 
  3. 
- **开关对比结果**（开启 DLAA / 神经渲染 vs 关闭，或关闭 DLAA 仅开调色）:
- **预期表现 vs 实际表现**:

## 4. 日志与诊断输出 / Logs & Diagnostics

请粘贴 `mods/Diva Native DLSS/DivaNativeDLSS.log` 中的关键片段（重点关注 `NGX init`、`DLSS create`、`evaluate`、`NR` 初始化与回退记录；如为面板或物理问题，可一并附带 `DivaModPanels.log` / `DivaPhysicsTiming.log` 或安装器「检查是否生效」输出，**请先删除个人路径**）：

```text
（在此粘贴脱敏后的日志片段）
```
