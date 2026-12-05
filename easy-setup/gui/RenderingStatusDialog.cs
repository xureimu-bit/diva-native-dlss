using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;

internal sealed class RenderingStatusDialog : Window
{
    private readonly string gameFolder;
    private readonly StackPanel rows = new StackPanel();
    private readonly TextBlock guidance = new TextBlock { TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 14, 0, 0) };
    private readonly Button refresh = new Button { Name = "RefreshStatusButton", Content = "重新检查", MinWidth = 108, IsDefault = true };
    private readonly Brush ink;

    public RenderingStatusDialog(Window owner, string gameFolder)
    {
        this.gameFolder = gameFolder;
        Owner = owner;
        Title = "检查是否生效";
        Width = 560;
        SizeToContent = SizeToContent.Height;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        ResizeMode = ResizeMode.NoResize;
        ShowInTaskbar = false;
        FontFamily = owner.FontFamily;
        FontSize = 15;
        ink = (Brush)owner.Resources["Ink"];
        Background = new SolidColorBrush(Color.FromRgb(244, 253, 255));

        var content = new StackPanel { Margin = new Thickness(23) };
        content.Children.Add(new TextBlock { Text = "模组运行状态", FontSize = 23, FontWeight = FontWeights.Bold, Foreground = ink });
        content.Children.Add(new TextBlock { Text = gameFolder, TextTrimming = TextTrimming.CharacterEllipsis, ToolTip = gameFolder, Margin = new Thickness(0, 4, 0, 12) });
        content.Children.Add(rows);
        content.Children.Add(guidance);
        var actions = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 18, 0, 0) };
        refresh.Padding = new Thickness(8, 5, 8, 5);
        actions.Children.Add(refresh);
        actions.Children.Add(new Button { Content = "关闭", MinWidth = 75, IsCancel = true,
                                          Padding = new Thickness(8, 5, 8, 5), Margin = new Thickness(8, 0, 0, 0) });
        content.Children.Add(actions);
        Content = content;
        Loaded += (sender, args) => Check();
        refresh.Click += (sender, args) => Check();
    }

    private void AddRow(string label, string value)
    {
        var row = new Grid { Margin = new Thickness(0, 5, 0, 5) };
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(142) });
        row.ColumnDefinitions.Add(new ColumnDefinition());
        row.Children.Add(new TextBlock { Text = label, Foreground = ink, FontWeight = FontWeights.SemiBold });
        var text = new TextBlock { Text = value, TextWrapping = TextWrapping.Wrap };
        Grid.SetColumn(text, 1);
        row.Children.Add(text);
        rows.Children.Add(row);
    }

    private async void Check()
    {
        refresh.IsEnabled = false;
        rows.Children.Clear();
        guidance.Text = "正在读取游戏状态…";
        try
        {
            var result = await InstallerBackend.CheckStatus(gameFolder);
            var status = result.Last("status");
            if (result.ExitCode != 0 || status == null)
            {
                guidance.Text = "无法读取状态。请确认安装包已完整解压，游戏目录仍可访问，再重新检查。";
                return;
            }

            AddRow("DivaModLoader", StatusText(status.Text("Loader")));
            if (status.Text("Installation") != "missing")
            {
                AddRow("Diva Native DLSS", ComponentStatus(status, "Installation", "Mod"));
                if (status.Text("Installation") == "present")
                {
                    AddRow("DLAA 抗锯齿", FrameStatus(status, "Dlaa"));
                    AddRow("内置神经渲染", FrameStatus(status, "Neural"));
                    AddRow("调色", FrameStatus(status, "Color"));
                }
            }
            if (status.Text("PhysicsInstallation") != "missing")
            {
                AddRow("Diva Physics Timing", ComponentStatus(status, "PhysicsInstallation", "PhysicsMod"));
                if (status.Text("PhysicsInstallation") == "present")
                {
                    string physics = status.Text("Physics");
                    AddRow("物理修正", physics == "active" ? "本次已执行物理修正" :
                        physics == "off" ? "使用游戏原生物理" : FrameStatus(status, "Physics", "PhysicsSession"));
                }
            }
            guidance.Text = Guidance(status);
        }
        catch (System.Exception)
        {
            guidance.Text = "无法读取状态。请确认安装包已完整解压，再重新检查。";
        }
        finally { refresh.IsEnabled = true; }
    }

    private static string ComponentStatus(SetupEvent status, string fileKey, string enableKey)
    {
        string files = status.Text(fileKey);
        return StatusText(files) + (files == "present" ? " · " + StatusText(status.Text(enableKey)) : "");
    }

    private static string FrameStatus(SetupEvent status, string key, string sessionKey = "Session")
    {
        string value = status.Text(key);
        return value == "pending" && status.Text(sessionKey) != "current" ? "等待游戏内确认" : StatusText(value, key);
    }

    private static string Guidance(SetupEvent status)
    {
        if (status.Text("Loader") == "custom") return "当前使用自定义模组目录，请在 DMM 核对配置路径。";
        bool renderInstalled = status.Text("Installation") == "present";
        bool physicsInstalled = status.Text("PhysicsInstallation") == "present";
        if (!renderInstalled && !physicsInstalled) return "请在安装器中选择要安装或修复的模组。";
        if (status.Text("Loader") == "missing") return "请通过 DMM 安装 DivaModLoader，再启动游戏。";
        if (status.Text("Loader") == "false") return "请在 DMM 启用 DivaModLoader，再重新启动游戏。";
        if (renderInstalled && status.Text("Mod") == "false" && status.Text("Session") != "current")
            return "请在 DMM 勾选 Diva Native DLSS，再重新启动游戏。";
        if (physicsInstalled && status.Text("PhysicsMod") == "false" && status.Text("PhysicsSession") != "current")
            return "请在 DMM 勾选 Diva Physics Timing，再重新启动游戏。";
        if (status.Text("Neural") == "invalid_runtime")
            return "可以在安装器选入兼容的 nvngx_dlssnr.dll。安装时会备份并替换原文件。";
        if (status.Text("Neural") == "external") return "请在 DMM 启动前关闭外部神经渲染桥。";
        if (status.Text("Physics") == "failed") return "本次游戏未能启用物理修正。请查看物理模组日志中的 REFUSED 记录。";
        string session = renderInstalled ? status.Text("Session") : status.Text("PhysicsSession");
        switch (session)
        {
            case "inaccessible": return "无法核对游戏进程的目录或启动时间。请用相同权限打开游戏和安装器，再重新检查。";
            case "log_busy": return "游戏正在写入日志，请稍后点「重新检查」。";
            case "no_log": return "游戏已运行，尚未读到本次模组日志。先在 DMM 勾选模组，再重启游戏并播放 3D PV。";
            case "not_running": return "用 DMM 启动游戏，播放一段 3D PV 约 10 秒，保持游戏运行，再回来点「重新检查」。";
        }

        if (status.Text("Dlaa") == "extent_mismatch")
            return "游戏 3D 画面为 " + status.Text("SceneExtent") + "，窗口为 " + status.Text("ScreenExtent") +
                   "。DLAA 需要两者相同：请把游戏分辨率设为与窗口一致，关闭超采样或其他修改渲染分辨率的模组，再重启游戏。";
        if (status.Text("Dlaa") == "failed") return "本次 DLAA 未能输出画面。可把模组目录中的 DivaNativeDLSS.log 发给作者排查。";
        if (status.Text("Neural") == "failed") return "神经渲染失败后会回退到 DLAA。日志记录 " + status.Text("Failure");
        if (status.Text("Dlaa") == "motion_debug") return "在游戏中按 F5 退出运动矢量预览，再播放 3D PV 后重新检查。";
        if (status.Text("Neural") == "needs_dlaa") return "按 Ctrl+F8 打开游戏面板，在「神经渲染」页开启 DLAA 并保存。";
        if (status.Text("Dlaa") == "pending" || status.Text("Neural") == "pending" || status.Text("Color") == "pending" ||
            status.Text("Physics") == "pending")
            return "让 3D PV 继续播放约 10 秒，再回来点「重新检查」。";
        return "结果来自这次游戏运行的模组日志。";
    }

    private static string StatusText(string status, string key = "")
    {
        switch (status)
        {
            case "present": return "已安装";
            case "incomplete": return "安装文件不完整";
            case "missing": return "未安装";
            case "true": return "已启用";
            case "false": return "已停用";
            case "custom": return "自定义模组目录";
            case "active": return "本次已成功处理画面";
            case "off": return "已关闭";
            case "motion_debug": return "正在显示运动矢量";
            case "diagnostic": return "当前为诊断模式";
            case "failed": return "本次运行失败";
            case "extent_mismatch": return "游戏画面尺寸与窗口不一致";
            case "pending": return "尚未读到成功画面";
            case "unsupported": return key == "Color" ? "此版本暂未支持调色" : "该版本未内置神经渲染";
            case "missing_runtime": return "尚未导入运行库";
            case "invalid_runtime": return "运行库校验失败";
            case "external": return "检测到外部神经渲染桥";
            case "neutral": return "已开启，当前参数呈现原色";
            case "needs_dlaa": return "等待 DLAA 生效";
            default: return "无法确认";
        }
    }
}
