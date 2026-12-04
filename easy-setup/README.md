# Diva Mods 简中安装器

适用于已通过 DMM 安装 DivaModLoader 的 Steam 版 Project DIVA Mega Mix+。下载并完整解压安装包后，双击 `Diva Mod Installer.exe`，选择所需模组。[下载 1.4.0-rc.1](https://github.com/xureimu-bit/diva-native-dlss/releases/tag/easy-setup-v1.4.0-rc.1) · [详细使用说明](README.txt)

1.4.0-rc.1 集成 0.2.10 渲染器、0.1.18 物理和 0.1.7 面板。进游戏后按 `Ctrl+F8`，可以看神经渲染的生效状态、预览调色或调整物理。适用版本和运行库要求见 [安装包说明](README.txt)。

退出游戏后，勾选要移出的模组并点击「卸载所选」。原文件和配置可在游戏目录下的 `Diva Mod Installer Backups` 找到。用「重新安装」可以返回选择页面。

## 构建图形启动器

在 Windows x64 上从本目录运行以下命令。构建使用系统自带的 .NET Framework 4.x C# 编译器。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\gui\Build.ps1
```

请在对应版本的安装包内搭配 `Install.ps1`、`RenderingStatus.ps1` 和 `payload` 测试启动器。各组件的许可见包内 `licenses`。

## 组装整合发布包

用仓库根目录的 CMake 构建渲染器，再用 `gui/Build.ps1` 与 `panels/Build.ps1` 构建安装器和面板。面板构建的 `-WebViewSdk` 指向已下载的 WebView2 SDK NuGet 包。用 Python 3.11 或更新版本组装发布包：

```powershell
python .\Package.py --render-build ..\build --panels .\build\panels --installer ".\build\Diva Mod Installer.exe" --physics-zip ".\DivaPhysicsTiming-0.1.18.zip" --output ".\dist\Diva-Mods-Easy-Setup-1.4.0-rc.1.zip"
```

脚本验证物理发行包和模组版本，收录各组件许可并生成 SHA-256 校验文件。
