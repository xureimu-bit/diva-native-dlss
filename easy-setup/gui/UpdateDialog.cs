using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;

internal sealed class UpdateDialog : Window
{
    private readonly TextBlock status, version;
    private readonly TextBox notes;
    private readonly Button action;
    private readonly ProgressBar bar;
    private readonly CancellationTokenSource cancel = new CancellationTokenSource();
    private readonly string game;
    private ReleaseUpdate candidate;

    internal UpdateDialog(Window owner, string folder)
    {
        Owner = owner;
        game = folder;
        Title = "检查整合包更新";
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        ResizeMode = ResizeMode.NoResize;
        ShowInTaskbar = false;
        Width = 572;
        Height = Math.Min(504, SystemParameters.WorkArea.Height - 40);
        FontFamily = owner.FontFamily;
        Background = new SolidColorBrush(Color.FromRgb(244, 253, 255));
        Foreground = (Brush)owner.Resources["Ink"];
        var content = new DockPanel();
        Content = content;
        var strip = new Border { Height = 5, Background = (Brush)owner.Resources["PrismAccent"] };
        DockPanel.SetDock(strip, Dock.Top);
        content.Children.Add(strip);
        var top = new StackPanel { Margin = new Thickness(24, 18, 24, 12) };
        DockPanel.SetDock(top, Dock.Top);
        content.Children.Add(top);
        status = new TextBlock { Text = "正在检查 GitHub 发布页…", FontSize = 23, FontWeight = FontWeights.Bold, TextWrapping = TextWrapping.Wrap };
        version = new TextBlock { Text = "当前整合包 " + ReleaseUpdate.Current, FontSize = 15, Margin = new Thickness(0, 6, 0, 0) };
        top.Children.Add(status);
        top.Children.Add(version);
        var bottom = new StackPanel { Margin = new Thickness(24, 12, 24, 18) };
        DockPanel.SetDock(bottom, Dock.Bottom);
        content.Children.Add(bottom);
        bar = new ProgressBar { Height = 4, IsIndeterminate = true, Foreground = (Brush)owner.Resources["Edge"] };
        bottom.Children.Add(bar);
        bottom.Children.Add(new TextBlock {
            Text = "包含预发布版。新版会在独立目录打开，确认更新前不会改动游戏文件。",
            FontSize = 13, Margin = new Thickness(0, 10, 0, 14), TextWrapping = TextWrapping.Wrap
        });
        var actions = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right };
        bottom.Children.Add(actions);
        var style = (Style)owner.Resources["WideAngleButton"];
        var site = new Button { Content = "发布页", Style = style, FontSize = 15, Width = 98, Height = 38, Background = Brushes.White, Foreground = Foreground, BorderBrush = Foreground };
        site.Click += (s, e) => {
            try { Process.Start(new ProcessStartInfo(candidate == null ? ReleaseUpdate.Releases : candidate.Page) { UseShellExecute = true }); }
            catch (Exception) { notes.Text = ReleaseUpdate.Releases; }
        };
        actions.Children.Add(site);
        actions.Children.Add(new Button { Content = "关闭", IsCancel = true, Style = style, Width = 92, Height = 38,
            FontSize = 15, Margin = new Thickness(8, 0, 8, 0), Background = Brushes.White, Foreground = Foreground, BorderBrush = Foreground });
        action = new Button { Content = "下载并打开新版", Style = style, Width = 164, Height = 38, FontSize = 16, IsEnabled = false };
        action.Click += (s, e) => Run(candidate != null);
        actions.Children.Add(action);
        notes = new TextBox { IsReadOnly = true, TextWrapping = TextWrapping.Wrap, VerticalScrollBarVisibility = ScrollBarVisibility.Auto,
            Padding = new Thickness(12), Background = Brushes.White, Foreground = Foreground, FontSize = 14,
            BorderBrush = (Brush)owner.Resources["Edge"], Margin = new Thickness(24, 0, 24, 0) };
        content.Children.Add(notes);
        Closed += (s, e) => cancel.Cancel();
        Loaded += (s, e) => Run(false);
    }

    private async void Run(bool download)
    {
        action.IsEnabled = false;
        bar.IsIndeterminate = !download;
        bar.Value = 0;
        var token = cancel.Token;
        try
        {
            if (!download)
            {
                status.Text = "正在检查 GitHub 发布页…";
                var result = await Task.Run(() => ReleaseUpdate.Check(token));
                if (token.IsCancellationRequested) return;
                bar.IsIndeterminate = false;
                bar.Value = 100;
                int order = ReleaseUpdate.Compare(result.Version, ReleaseUpdate.Current);
                version.Text = "当前整合包 " + ReleaseUpdate.Current + "    /    GitHub " + result.Version;
                notes.Text = result.Notes;
                if (order <= 0)
                {
                    status.Text = order == 0 ? "当前安装器已是最新版" : "当前安装器比公开版更新";
                    notes.Text = "需要更新游戏里的模组？关闭本窗口，勾选模组并点「更新所选」。\r\n\r\n" + notes.Text;
                    action.Visibility = Visibility.Collapsed;
                    return;
                }
                if (result.Hash == null) throw new InvalidDataException("新版未提供可校验的整合包，请查看发布页。");
                candidate = result;
                version.Text += string.Format(CultureInfo.CurrentCulture, "    ·    {0:F1} MB", result.Size / 1048576.0);
                status.Text = "发现新版本";
                action.Content = "下载并打开新版";
                action.IsEnabled = true;
                return;
            }
            status.Text = "正在下载并校验整合包…";
            var progress = new Progress<int>(percent => bar.Value = percent);
            var installer = await Task.Run(() => candidate.Download(token, progress));
            if (token.IsCancellationRequested) return;
            var args = string.IsNullOrEmpty(game) ? "" : "--game \"" + game + (game.EndsWith("\\") ? "\\" : "") + "\"";
            Process.Start(new ProcessStartInfo(installer, args) { WorkingDirectory = Path.GetDirectoryName(installer), UseShellExecute = false });
            DialogResult = true;
        }
        catch (Exception ex)
        {
            if (token.IsCancellationRequested) return;
            bar.IsIndeterminate = false;
            status.Text = download ? "更新未完成" : "未能检查更新";
            notes.Text = (ex is InvalidDataException ? ex.Message : "请检查网络连接，稍后重试或前往 GitHub 发布页下载。") +
                "\r\n\r\n仍可使用当前整合包，游戏目录没有改动。";
            candidate = null;
            action.Content = "重新检查";
            action.IsEnabled = true;
        }
    }
}
