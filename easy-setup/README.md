# Diva Mods 简中安装器

适用于已通过 DMM 安装 DivaModLoader 的 Steam 版 Project DIVA Mega Mix+。在 [Release](https://github.com/xureimu-bit/diva-native-dlss/releases/tag/easy-setup-v1.1.0) 下载并完整解压安装包。双击 `Diva Mod Installer.exe` 后按提示选择模组，安装完成后刷新 DMM 并启用模组。[详细使用说明](README.txt)

## 构建图形启动器

在 Windows x64 上从本目录运行以下命令。构建使用系统自带的 .NET Framework 4.x C# 编译器。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\gui\Build.ps1
```

在解压的安装包中用构建结果替换 `Diva Mod Installer.exe`，即可用包内的 `Install.ps1` 和 `payload` 测试启动器。安装包中的模组版本为 Diva Native DLSS 0.2.4 和 Diva Physics Timing 0.1.18，所附许可证跟随组件各自生效。
