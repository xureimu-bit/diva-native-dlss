# Diva Mods 简中安装器

适用于已通过 DMM 安装 DivaModLoader 的 Steam 版 Project DIVA Mega Mix+。下载并完整解压安装包后，双击 `Diva Mod Installer.exe`，选择所需模组。[查看公开版本](https://github.com/xureimu-bit/diva-native-dlss/releases) · [详细使用说明](README.txt)

1.4.0-rc.5.2 集成 0.2.13 渲染器修订版、0.1.18 物理修订版和 0.1.8 面板。进游戏后按 `Ctrl+F8`，可以看神经渲染的生效状态、预览调色或调整物理。 [安装包说明](README.txt)

退出游戏后，勾选要移出的模组并点击「卸载所选」。原文件和配置可在游戏目录下的 `Diva Mod Installer Backups` 找到。用「重新安装」可以返回选择页面。

## 更新与修复

右上角「检查更新」会按版本排序本仓库的整合包，包含预发布版。只在点击时联网，无需登录。确认下载后校验 GitHub 提供的 SHA-256、包内文件清单和程序版本，解压到独立目录，打开新版并沿用所选游戏目录。点击「更新所选」才会写入游戏目录。首次使用该功能需要手动下载带更新入口的版本。

安装器按文件哈希识别主模块。普通更新会保留停用状态和个人设置。面板缺失、停用或损坏时，先查看「检查是否生效」，退出游戏后点「修复并启用面板」。命令行对应参数为 `-Components Panels -RepairPanels`，只恢复安装包管理的面板文件、启用面板并补齐加载顺序。面板进程在运行不代表界面已经显示。

[GitHub Releases API](https://docs.github.com/en/rest/releases/releases#list-releases) · [WebView2 运行库检测说明](https://learn.microsoft.com/en-us/microsoft-edge/webview2/concepts/distribution)

## 构建图形启动器

在 Windows x64 上从本目录运行以下命令。构建使用系统自带的 .NET Framework 4.x C# 编译器。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\gui\Build.ps1
```

请在对应版本的安装包内搭配 `Install.ps1`、`RenderingStatus.ps1` 和 `payload` 测试启动器。各组件的许可见包内 `licenses`。

## 组装整合发布包

用仓库根目录的 CMake 构建渲染器，再用 `gui/Build.ps1` 与 `panels/Build.ps1` 构建安装器和面板。面板构建的 `-WebViewSdk` 指向已下载的 WebView2 SDK NuGet 包。用 Python 3.11 或更新版本组装发布包：

```powershell
python .\Package.py --render-build ..\build --panels .\build\panels --installer ".\Diva Mod Installer.exe" --physics-zip ".\DivaPhysicsTiming-0.1.18.1.zip" --output ".\dist\Diva-Mods-Easy-Setup-1.4.0-rc.5.2.zip"
```

脚本验证物理发行包和模组版本，收录各组件许可并生成 SHA-256 校验文件。
