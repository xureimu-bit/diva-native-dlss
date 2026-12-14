using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Text;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shell;
using Forms = System.Windows.Forms;
using Path = System.Windows.Shapes.Path;

[assembly: AssemblyTitle("Diva Mod Installer")]
[assembly: AssemblyDescription("简体中文模组安装器，适用于 Steam 版 Project DIVA Mega Mix+")]
[assembly: AssemblyVersion("1.4.0.0")]
[assembly: AssemblyFileVersion("1.4.0.5")]
[assembly: AssemblyInformationalVersion("1.4.0-rc.5.2")]

internal sealed class SetupEvent
{
    public string Code { get; set; }
    public Dictionary<string, object> Data { get; set; }

    public string Text(string key)
    {
        object value;
        return Data != null && Data.TryGetValue(key, out value) ? Convert.ToString(value) : "";
    }

    public bool Flag(string key)
    {
        return string.Equals(Text(key), "True", StringComparison.OrdinalIgnoreCase);
    }

    public int Count(string key)
    {
        int count;
        return int.TryParse(Text(key), out count) ? count : 0;
    }

    public string FirstPath()
    {
        object value;
        if (Data == null || !Data.TryGetValue("Installations", out value))
            return "";
        var paths = value as System.Collections.IList;
        return paths != null && paths.Count > 0 ? Convert.ToString(paths[0]) : "";
    }
}

internal sealed class SetupResult
{
    public int ExitCode;
    public string Log;
    public readonly List<SetupEvent> Events = new List<SetupEvent>();

    public SetupEvent Last(string code)
    {
        return Events.FindLast(item => item.Code == code);
    }
}

internal static class InstallerBackend
{
    private const string Prefix = "DIVA_GUI ";
    private static readonly string PackageFolder = System.IO.Path.GetDirectoryName(typeof(InstallerBackend).Assembly.Location);
    private static readonly string Script = System.IO.Path.Combine(PackageFolder, "Install.ps1");

    public static Task<SetupResult> Run(string folder, string components, Action<SetupEvent> onEvent,
                                        string neuralRuntime = null, bool uninstall = false, bool repair = false)
    {
        string mode = components == null ? " -Inspect" : " -GuiOutput -Components " + components;
        if (uninstall)
            mode += " -Uninstall";
        else if (repair)
            mode += " -RepairPanels";
        else if (components != null && !string.IsNullOrEmpty(neuralRuntime))
            mode += " -SkipInvalidNeuralRuntime";
        return Task.Run(() => RunProcess(folder, mode, onEvent, neuralRuntime));
    }

    public static Task<SetupResult> CheckStatus(string folder)
    {
        return Task.Run(() => RunProcess(folder, " -CheckStatus", null, null));
    }

    public static Task<SetupResult> CheckNeuralRuntime(string path)
    {
        return Task.Run(() => RunProcess(null, " -CheckNeuralRuntime", null, path));
    }

    private static SetupResult RunProcess(string folder, string mode, Action<SetupEvent> onEvent, string neuralRuntime)
    {
        if (!File.Exists(Script))
            throw new FileNotFoundException("请先解压整个安装包，再打开安装器。", Script);

        var arguments = new StringBuilder("-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File ");
        arguments.Append(Quote(Script));
        arguments.Append(mode);
        if (!string.IsNullOrEmpty(folder))
            arguments.Append(" -GamePath ").Append(Quote(folder));
        if (!string.IsNullOrEmpty(neuralRuntime))
            arguments.Append(" -NeuralRuntimePath ").Append(Quote(neuralRuntime));

        var encoding = new UTF8Encoding(false);
        var info = new ProcessStartInfo {
            FileName = System.IO.Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System),
                                             @"WindowsPowerShell\v1.0\powershell.exe"),
            Arguments = arguments.ToString(),
            WorkingDirectory = PackageFolder,
            CreateNoWindow = true,
            UseShellExecute = false,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            StandardOutputEncoding = encoding,
            StandardErrorEncoding = encoding
        };

        var result = new SetupResult();
        var log = new StringBuilder();
        var serializer = new JavaScriptSerializer();
        using (var process = new Process { StartInfo = info })
        {
            process.OutputDataReceived += (sender, args) =>
            {
                if (args.Data == null)
                    return;
                if (args.Data.StartsWith(Prefix, StringComparison.Ordinal))
                {
                    try
                    {
                        var message = serializer.Deserialize<SetupEvent>(args.Data.Substring(Prefix.Length));
                        result.Events.Add(message);
                        if (onEvent != null)
                            onEvent(message);
                        return;
                    }
                    catch (ArgumentException) { }
                    catch (InvalidOperationException) { }
                }
                lock (log) { log.AppendLine(args.Data); }
            };
            process.ErrorDataReceived += (sender, args) =>
            {
                if (!string.IsNullOrWhiteSpace(args.Data))
                    lock (log) { log.AppendLine(args.Data); }
            };

            process.Start();
            process.BeginOutputReadLine();
            process.BeginErrorReadLine();
            process.WaitForExit();
            result.ExitCode = process.ExitCode;
        }

        result.Log = log.ToString();
        return result;
    }

    private static string Quote(string path)
    {
        // Windows paths cannot contain double quotes. Double any ending backslash before the closing quote.
        string withoutTrailingSlash = path.TrimEnd('\\');
        return "\"" + withoutTrailingSlash + new string('\\', (path.Length - withoutTrailingSlash.Length) * 2) + "\"";
    }
}

internal sealed class Installer
{
    private readonly Window window;
    private readonly Button browse, primary, back, details, openFolder, close, uninstallButton, checkStatus, panelSetup;
    private readonly Button chooseNeural, clearNeural, updateButton;
    private readonly CheckBox dlaa, physics;
    private readonly TextBlock headline, pathTitle, pathText, status, locationHelp, primaryText;
    private readonly TextBlock dlaaDescription, finishTitle, finishInstructions, finishWarnings;
    private readonly FrameworkElement setupPage, modules, finishPage, workingBar;
    private readonly FrameworkElement neuralPanel;
    private readonly TextBlock neuralSelection;
    private readonly Path[] stepShapes;
    private readonly TextBlock[] stepText;

    private int page = 1;
    private string gameFolder = "", suggestedFolder = "", message = "", log = "";
    private string neuralRuntime = "", selectedNeuralVersion = "", installedNeuralVersion = "";
    private string finishHeadline = "安装完成";
    private string backupFolder = "";
    private string neuralFileState = "missing";
    private string skippedNeural = "";
    private bool validGame, detected, hasLoader, scanning = true, installing, checkingNeural;
    private bool installedDlaa, installedPhysics;
    private bool hasDlaa, hasPhysics, removing, uninstallFinished;
    private readonly Brush ink, pink, error, statusInk;

    public Installer(Window window)
    {
        this.window = window;
        ink = (Brush) window.Resources["Ink"];
        pink = (Brush) window.Resources["Pink"];
        error = new SolidColorBrush(Color.FromRgb(255, 187, 207));
        statusInk = (Brush) window.Resources["StatusInk"];
        Find<Image>("StageArt").Source = ReadArtwork("stage.png");
        Find<Image>("DlaaArt").Source = ReadArtwork("dlaa-card.png");
        Find<Image>("PhysicsArt").Source = ReadArtwork("physics-card.png");

        browse = Find<Button>("BrowseButton");
        primary = Find<Button>("PrimaryButton");
        back = Find<Button>("BackButton");
        details = Find<Button>("DetailsButton");
        close = Find<Button>("CloseButton");
        openFolder = Find<Button>("OpenFolderButton");
        uninstallButton = Find<Button>("UninstallButton");
        checkStatus = Find<Button>("CheckStatusButton");
        panelSetup = Find<Button>("PanelSetupButton");
        updateButton = Find<Button>("UpdateButton");
        updateButton.Click += (sender, args) => {
            if (!Busy && new UpdateDialog(window, validGame ? gameFolder : null).ShowDialog() == true)
                window.Close();
        };
        neuralPanel = Find<FrameworkElement>("NeuralPanel");
        neuralSelection = Find<TextBlock>("NeuralSelection");
        chooseNeural = Find<Button>("ChooseNeuralButton");
        clearNeural = Find<Button>("ClearNeuralButton");
        dlaa = Find<CheckBox>("DlaaBox");
        physics = Find<CheckBox>("PhysicsBox");
        pathTitle = Find<TextBlock>("PathTitle");
        pathText = Find<TextBlock>("GamePathText");
        status = Find<TextBlock>("Status");
        locationHelp = Find<TextBlock>("LocationHelp");
        headline = Find<TextBlock>("Headline");
        primaryText = Find<TextBlock>("PrimaryText");
        dlaaDescription = Find<TextBlock>("DlaaDescription");
        finishTitle = Find<TextBlock>("FinishTitle");
        finishInstructions = Find<TextBlock>("FinishInstructions");
        finishWarnings = Find<TextBlock>("FinishWarnings");
        setupPage = Find<FrameworkElement>("SetupPage");
        modules = Find<FrameworkElement>("SelectModules");
        finishPage = Find<FrameworkElement>("FinishPage");
        workingBar = Find<FrameworkElement>("WorkingBar");
        stepShapes = new[] { Find<Path>("StepPath1"), Find<Path>("StepPath2"), Find<Path>("StepPath3") };
        stepText = new[] { Find<TextBlock>("StepText1"), Find<TextBlock>("StepText2"), Find<TextBlock>("StepText3") };

        browse.Click += (sender, args) => Browse();
        chooseNeural.Click += (sender, args) => PickNeuralRuntime();
        clearNeural.Click += (sender, args) =>
        {
            neuralRuntime = selectedNeuralVersion = skippedNeural = message = log = "";
            Refresh();
        };
        primary.Click += (sender, args) => Advance();
        back.Click += (sender, args) => GoBack();
        details.Click += (sender, args) => ShowDetails();
        uninstallButton.Click += (sender, args) => ApplyChanges(true);
        checkStatus.Click += (sender, args) => {
            var dialog = new RenderingStatusDialog(window, gameFolder);
            if (dialog.ShowDialog() == true) {
                page = 2;
                ApplyChanges(false, true);
            }
        };
        panelSetup.Click += (sender, args) => ApplyChanges(false, true);
        openFolder.Click += (sender, args) =>
        {
            try { Process.Start(new ProcessStartInfo(backupFolder.Length > 0 ? backupFolder : gameFolder) { UseShellExecute = true }); }
            catch (Exception failure) { MessageBox.Show(window, failure.Message, "无法打开目录"); }
        };
        dlaa.Checked += (sender, args) => Refresh();
        dlaa.Unchecked += (sender, args) => Refresh();
        physics.Checked += (sender, args) => Refresh();
        physics.Unchecked += (sender, args) => Refresh();

        Find<Button>("MinimizeButton").Click += (sender, args) => window.WindowState = WindowState.Minimized;
        Find<Button>("MaximizeButton").Click += (sender, args) => ToggleMaximize();
        close.Click += (sender, args) => window.Close();
        Find<FrameworkElement>("TitleBar").MouseLeftButtonDown += (sender, args) =>
        {
            if (args.ClickCount == 2)
                ToggleMaximize();
            else if (window.WindowState == WindowState.Normal)
                window.DragMove();
        };
        window.Closing += (sender, args) => args.Cancel = installing;
        window.PreviewKeyDown += OnKeyDown;
        window.Loaded += (sender, args) => {
            var command = Environment.GetCommandLineArgs();
            Inspect(command.Length == 3 && command[1] == "--game" ? command[2] : null, true);
        };
        Refresh();
    }

    private T Find<T>(string name) where T : class
    {
        return (T) window.FindName(name);
    }

    private static BitmapImage ReadArtwork(string name)
    {
        using (var stream = typeof(Installer).Assembly.GetManifestResourceStream(name))
        {
            var bitmap = new BitmapImage();
            bitmap.BeginInit();
            bitmap.CacheOption = BitmapCacheOption.OnLoad;
            bitmap.StreamSource = stream;
            bitmap.EndInit();
            bitmap.Freeze();
            return bitmap;
        }
    }

    private static void Show(UIElement element, bool visible)
    {
        element.Visibility = visible ? Visibility.Visible : Visibility.Collapsed;
    }

    private bool Busy { get { return scanning || installing || checkingNeural; } }

    private void Refresh()
    {
        bool busy = Busy;
        updateButton.IsEnabled = !busy;
        for (int i = 0; i < stepShapes.Length; i++)
        {
            bool active = i + 1 == page;
            stepShapes[i].Fill = active ? pink : Brushes.White;
            stepText[i].Foreground = active ? Brushes.White : ink;
        }

        headline.Text = page == 1 ? "选择游戏位置" :
                        page == 2 ? (hasDlaa || hasPhysics ? "选择模组" : "选择要安装的模组") : finishHeadline;
        Show(setupPage, page != 3);
        Show(finishPage, page == 3);
        Show(modules, page == 2);
        Show(neuralPanel, page == 2 && dlaa.IsChecked == true);
        Show(clearNeural, neuralRuntime.Length > 0);
        bool repairNeural = neuralFileState == "invalid" || neuralFileState == "unreadable";
        neuralSelection.Text = checkingNeural ? "正在校验所选 DLL…" :
            neuralRuntime.Length > 0 ? selectedNeuralVersion + (repairNeural ? " · 校验通过，可修复" : " · 校验通过") :
            skippedNeural.Length > 0 ? "已跳过所选 DLL · 可以继续安装" :
            neuralFileState == "verified" ? "已校验运行库 " + installedNeuralVersion :
            repairNeural ? "现有运行库校验失败，可选文件修复" : "需要此功能时再选择 DLL";
        neuralSelection.ToolTip = neuralRuntime;
        Show(locationHelp, page == 1);
        Show(workingBar, installing || checkingNeural);
        Show(back, page != 3);
        Show(uninstallButton, page == 2 && (hasDlaa || hasPhysics));
        uninstallButton.IsEnabled = !busy && ((hasDlaa && dlaa.IsChecked == true) || (hasPhysics && physics.IsChecked == true));
        Show(checkStatus, page >= 2 && validGame);
        checkStatus.IsEnabled = !busy;
        Show(panelSetup, page == 2 && validGame && (hasDlaa || hasPhysics));
        panelSetup.IsEnabled = !busy && hasLoader;
        Show(details, page != 3 && !busy && !string.IsNullOrEmpty(log));
        details.Content = removing ? "查看卸载详情" : "查看安装详情";

        pathTitle.Text = scanning ? "正在检测 Steam 游戏" :
                         validGame ? (detected ? "已检测到 Steam 版" : "已选择游戏目录") :
                         suggestedFolder.Length > 0 ? "请选择 Steam 游戏目录" : "未检测到游戏目录";
        pathText.Text = gameFolder.Length == 0 ? "请选择包含 DivaMegaMix.exe 的文件夹" :
                        gameFolder.Length <= 54 ? gameFolder :
                        "…\\" + System.IO.Path.GetFileName(gameFolder.TrimEnd('\\', '/'));
        pathText.ToolTip = gameFolder;
        status.Text = page == 3 ? "" : message.Length > 0 ? message :
                      validGame && !hasLoader ? "请先用 DMM 安装 DivaModLoader，才能在游戏中加载模组。" : "";
        status.Foreground = log.Length > 0 ? error : statusInk;
        bool upgrade = (installedDlaa || installedPhysics) &&
            (dlaa.IsChecked != true || installedDlaa) && (physics.IsChecked != true || installedPhysics);
        primaryText.Text = installing ? (removing ? "正在卸载" : "正在安装") :
                           page == 1 ? (validGame ? "下一步" : "选择目录") :
                           page == 2 ? (upgrade ? "更新所选" : "开始安装") : uninstallFinished ? "重新安装" : "关闭";
        openFolder.Content = backupFolder.Length > 0 ? "打开备份目录" : "打开游戏目录";
        AutomationProperties.SetName(primary, primaryText.Text);

        browse.IsEnabled = !busy;
        chooseNeural.IsEnabled = clearNeural.IsEnabled = !busy;
        dlaa.IsEnabled = !busy;
        physics.IsEnabled = !busy;
        back.IsEnabled = !busy;
        close.IsEnabled = !installing;
        primary.IsEnabled = !busy && (page != 2 || (validGame &&
                            (dlaa.IsChecked == true || physics.IsChecked == true)));
    }

    private static string BinaryDescription(string state, string fallback)
    {
        switch (state)
        {
            case "upgrade": return "有可用更新 · 保留原设置";
            case "same": return "已安装 · 主文件与本包一致";
            case "unknown": return "版本未识别 · 不自动覆盖";
            default: return fallback;
        }
    }

    private async void Inspect(string folder, bool initial)
    {
        scanning = true;
        removing = false;
        log = message = "";
        Refresh();
        try
        {
            var result = await InstallerBackend.Run(folder, null, null);
            var data = result.Last("inspection");
            if (result.ExitCode != 0 || data == null)
                throw new InvalidOperationException(result.Log.Trim());

            if (!string.Equals(gameFolder, data.Text("GamePath"), StringComparison.OrdinalIgnoreCase))
                neuralRuntime = selectedNeuralVersion = skippedNeural = "";
            gameFolder = data.Text("GamePath");
            suggestedFolder = data.FirstPath();
            validGame = data.Flag("Valid");
            detected = data.Flag("Detected");
            hasLoader = data.Flag("Loader");
            neuralFileState = data.Text("NeuralFileState");
            installedNeuralVersion = data.Text("NeuralVersion");
            hasDlaa = data.Flag("HasDlaa");
            hasPhysics = data.Flag("HasPhysics");
            if (!validGame && !string.IsNullOrEmpty(folder))
                message = "此文件夹中找不到 DivaMegaMix.exe，请重新选择。";
            else if (!validGame && suggestedFolder.Length > 0)
                message = "检测到多个 Steam 安装目录，请选择要安装的游戏。";
            installedDlaa = data.Text("DlaaBinary") != "absent" && hasDlaa;
            installedPhysics = data.Text("PhysicsBinary") != "absent" && hasPhysics;
            if (validGame)
            {
                bool rtx = data.Flag("Rtx");
                bool existing = installedDlaa || installedPhysics;
                dlaa.IsChecked = existing ? installedDlaa : rtx;
                physics.IsChecked = existing ? installedPhysics : true;
                dlaaDescription.Text = BinaryDescription(data.Text("DlaaBinary"),
                    rtx ? "原生分辨率抗锯齿 · 需要 RTX 显卡" : "未检测到 RTX · DLAA 需要 RTX 显卡");
                Find<TextBlock>("PhysicsDescription").Text = BinaryDescription(data.Text("PhysicsBinary"), "服装物理 30 Hz · 头发沿用游戏设置");
                if (existing && hasLoader)
                    message = data.Text("PanelBinary") == "upgrade" ? "统一面板可随模组一起更新。请先退出游戏，再点「更新所选」。" :
                        "已勾选当前安装的模组。更新保留现有设置，请先退出游戏。";
            }
            page = validGame ? 2 : 1;
        }
        catch (Exception failure)
        {
            log = failure.ToString();
            if (initial)
                validGame = false;
            message = "无法检测游戏目录。请确认已完整解压安装包，或手动选择目录。";
        }
        finally
        {
            scanning = false;
            Refresh();
        }
    }

    private void Browse()
    {
        if (Busy)
            return;
        using (var dialog = new Forms.FolderBrowserDialog())
        {
            dialog.Description = "请选择包含 DivaMegaMix.exe 的游戏目录";
            dialog.ShowNewFolderButton = false;
            string start = validGame ? gameFolder : suggestedFolder;
            if (Directory.Exists(start))
                dialog.SelectedPath = start;
            var owner = new FolderOwner(new System.Windows.Interop.WindowInteropHelper(window).Handle);
            if (dialog.ShowDialog(owner) == Forms.DialogResult.OK)
                Inspect(dialog.SelectedPath, false);
        }
    }

    private async void PickNeuralRuntime()
    {
        var picker = new Microsoft.Win32.OpenFileDialog {
            Title = "选择个人准备的神经渲染运行库",
            Filter = "神经渲染运行库|nvngx_dlssnr.dll",
            CheckFileExists = true,
            Multiselect = false
        };
        if (picker.ShowDialog(window) == true)
            await CheckNeuralSelection(picker.FileName);
    }

    private async Task CheckNeuralSelection(string path)
    {
        neuralRuntime = selectedNeuralVersion = skippedNeural = log = "";
        message = "正在校验所选 DLL…";
        checkingNeural = true;
        Refresh();
        try
        {
            var result = await InstallerBackend.CheckNeuralRuntime(path);
            var check = result.Last("neural_runtime_check");
            if (result.ExitCode != 0 || check == null)
                throw new InvalidOperationException(result.Log.Trim());

            string state = check.Text("State");
            if (state == "verified")
            {
                neuralRuntime = path;
                selectedNeuralVersion = check.Text("Version");
                message = "";
            }
            else
            {
                skippedNeural = state;
                message = NeuralFileIssue(state) + "可以继续安装所选模组。";
                log = NeuralFileIssue(state);
                string sha256 = check.Text("Sha256");
                if (sha256.Length > 0) log += "\n\n所选 DLL 的 SHA-256\n" + sha256;
                log += "\n\n已验证的 nvngx_dlssnr.dll 适配版\n" + check.Text("SupportedRuntimes");
            }
        }
        catch (Exception failure)
        {
            skippedNeural = "unreadable";
            message = NeuralFileIssue(skippedNeural) + "可以继续安装所选模组。";
            log = failure.Message;
        }
        finally
        {
            checkingNeural = false;
            Refresh();
        }
    }

    private static string NeuralFileIssue(string state)
    {
        switch (state)
        {
            case "missing": return "找不到所选 DLL。";
            case "invalid": return "所选 DLL 未通过神经渲染校验。";
            default: return "无法校验所选 DLL。";
        }
    }

    private void Advance()
    {
        if (!primary.IsEnabled)
            return;
        if (page == 1)
        {
            if (validGame) { page = 2; Refresh(); }
            else Browse();
        }
        else if (page == 2)
            ApplyChanges(false);
        else if (uninstallFinished)
            Inspect(gameFolder, false);
        else
            window.Close();
    }

    private void GoBack()
    {
        if (Busy)
            return;
        if (page == 2)
        {
            page = 1;
            message = log = "";
            Refresh();
        }
        else
            window.Close();
    }

    private void OnKeyDown(object sender, KeyEventArgs args)
    {
        if (args.Key == Key.Escape)
        {
            args.Handled = true;
            if (!args.IsRepeat) GoBack();
        }
        else if (args.Key == Key.Enter)
        {
            // Enter on a focused secondary button activates that button; the main action is the default everywhere else.
            var focused = Keyboard.FocusedElement as Button;
            if (focused != null && focused != primary)
                return;
            args.Handled = true;
            if (!args.IsRepeat) Advance();
        }
    }

    private async void ApplyChanges(bool uninstall, bool panelsOnly = false)
    {
        bool installDlaa = !panelsOnly && dlaa.IsChecked == true && (!uninstall || hasDlaa);
        bool installPhysics = !panelsOnly && physics.IsChecked == true && (!uninstall || hasPhysics);
        if (!validGame || !(panelsOnly || installDlaa || installPhysics) || Busy)
            return;

        string selection = panelsOnly ? "Diva Mod Panels" : installDlaa ? (installPhysics ? "Diva Native DLSS · Diva Physics Timing" : "Diva Native DLSS")
                                       : "Diva Physics Timing";
        if (panelsOnly && MessageBox.Show(window,
            "将用本包的文件修复 Ctrl+F8 面板，启用它并补齐加载顺序。损坏或停用的面板配置将恢复默认，替换前会备份原文件。\n\n" +
            "请先退出游戏和面板。渲染、调色和物理设置会保留。\n\n" + gameFolder,
            "修复并启用面板", MessageBoxButton.YesNo, MessageBoxImage.Question, MessageBoxResult.No) != MessageBoxResult.Yes)
            return;
        if (uninstall && MessageBox.Show(window,
            "将以下模组和配置移至游戏目录下的备份文件夹：\n\n" + selection +
            "\n\n" + gameFolder + "\n\n重新安装会生成默认配置。请先退出游戏。",
            "确认卸载所选模组", MessageBoxButton.YesNo, MessageBoxImage.Question, MessageBoxResult.No) != MessageBoxResult.Yes)
            return;

        string components = panelsOnly ? "Panels" : installDlaa ? (installPhysics ? "Both" : "DLAA") : "Physics";
        installing = true;
        removing = uninstall;
        uninstallFinished = false;
        backupFolder = "";
        log = "";
        message = uninstall ? "正在检查所选模组…" : "正在检查安装文件和游戏目录…";
        Refresh();

        try
        {
            var result = await InstallerBackend.Run(gameFolder, components, update =>
            {
                if (update.Code != "download" && update.Code != "copy" && update.Code != "uninstall")
                    return;
                window.Dispatcher.BeginInvoke(new Action(() =>
                {
                    if (!installing) return;
                    message = update.Code == "download"
                        ? "正在下载 NVIDIA DLSS 运行库（约 47 MiB），下载后会校验文件。"
                        : update.Code == "uninstall" ? "正在将所选模组移至备份目录…" : "正在写入选中的模组…";
                    Refresh();
                }));
            }, !uninstall && installDlaa ? neuralRuntime : null, uninstall, panelsOnly);

            var success = result.Last(uninstall ? "uninstalled" : "success");
            if (result.ExitCode == 0 && success != null && uninstall)
            {
                page = 3;
                uninstallFinished = true;
                dlaa.IsChecked = installDlaa;
                physics.IsChecked = installPhysics;
                backupFolder = success.Text("Backup");
                finishHeadline = success.Count("Removed") > 0 ? "卸载完成" : "所选模组已移除";
                finishTitle.Text = selection;
                finishInstructions.Text = "刷新或重新打开 DMM，以更新模组列表。\n可点击「重新安装」按默认设置装回所选模组。";
                finishWarnings.Text = backupFolder.Length > 0 ? "原有模组和配置可在备份目录中找到。" : "";
            }
            else if (result.ExitCode == 0 && success != null)
            {
                int added = success.Count("Added") + success.Count("Updated");
                page = 3;
                bool updated = installDlaa && installedDlaa || installPhysics && installedPhysics;
                installedDlaa |= installDlaa;
                installedPhysics |= installPhysics;
                finishHeadline = panelsOnly ? "面板已启用" : added == 0 ? "所选模组已安装" : updated ? "更新完成" : "安装完成";
                finishTitle.Text = selection;
                string instructions = "从 DMM 启动游戏，按 Ctrl+F8 打开模组面板。";
                if (installDlaa)
                {
                    installedNeuralVersion = success.Text("NeuralVersion");
                    instructions += installedNeuralVersion.Length > 0
                        ? "\n神经渲染运行库 " + installedNeuralVersion + " 已就绪。\n在「神经渲染」页开启 DLAA 和内置神经渲染。"
                        : "\n在「神经渲染」页控制 DLAA，在「调色」页预览画面。";
                }
                if (installPhysics)
                    instructions += "\n在「物理设置」页分别调节头发和服装。";
                finishInstructions.Text = instructions;
                var warnings = new List<string>();
                if (installDlaa) {
                    string skippedDuringInstall = success.Text("NeuralImportSkipped");
                    if (skippedDuringInstall.Length > 0)
                    {
                        skippedNeural = skippedDuringInstall;
                        neuralRuntime = selectedNeuralVersion = "";
                    }
                    if (skippedNeural.Length > 0)
                        warnings.Add(NeuralFileIssue(skippedNeural) + "已跳过此次导入。");
                    neuralFileState = success.Text("NeuralFileState");
                    if (neuralFileState == "invalid" || neuralFileState == "unreadable")
                        warnings.Add("现有神经渲染运行库校验失败。可选入兼容的 DLL 并重新安装来修复。");
                }
                if (result.Last("panel_disabled") != null) {
                    finishHeadline = "面板待启用";
                    finishInstructions.Text = "面板仍停用或加载项异常。点击「检查是否生效」，选择「修复并启用面板」。";
                }
                if (result.Last("loader_disabled") != null)
                    warnings.Add("游戏配置已停用 DivaModLoader，请在启动前重新启用。");
                if (result.Last("custom_addons") != null)
                    warnings.Add("ReShade 使用自定义插件目录，物理面板需手动复制到该目录。");
                finishWarnings.Text = string.Join("\n", warnings);
                log = result.Log.Trim();
            }
            else
            {
                var failure = result.Last("error");
                message = ErrorMessage(failure, uninstall);
                log = result.Log.Trim();
                if (failure != null && log.Length == 0)
                    log = failure.Text("Message");
                if (failure != null && failure.Flag("RollbackFailed"))
                    message = uninstall ? "卸载中断，部分文件仍在备份目录。请查看卸载详情。" :
                                          "安装中断，部分新增文件未能撤回。请先查看安装详情。";
            }
        }
        catch (Exception failure)
        {
            message = uninstall ? "无法启动卸载。请先解压整个安装包，再重试。" :
                                  "无法启动安装。请先解压整个安装包，再重试。";
            log = failure.ToString();
        }
        finally
        {
            installing = false;
            Refresh();
            if (page == 3)
                primary.Focus();
        }
    }

    private static string ErrorMessage(SetupEvent failure, bool uninstall)
    {
        switch (failure == null ? "" : failure.Text("Reason"))
        {
            case "game_running": return "请完全退出 Project DIVA Mega Mix+ 后重试。";
            case "already_running": return "已有安装器正在处理这个游戏目录。";
            case "invalid_game": return "此目录中找不到 DivaMegaMix.exe，请重新选择游戏目录。";
            case "loader_missing": return "找不到 DivaModLoader。请通过 DMM 安装加载器，再点击重试。";
            case "custom_mods": return uninstall ? "游戏使用自定义模组目录，请从该目录手动移出所选模组。" :
                                                   "游戏使用自定义模组目录，请将安装包 payload\\mods 中的所选模组手动复制过去。";
            case "target_blocked": return "目标路径被链接、文件或目录占用。请查看详情。";
            case "missing_payload": return "安装包文件不完整，请重新解压整个 ZIP 后再试。";
            case "different_version": return failure.Text("Target").StartsWith(@"mods\Diva Mod Panels\", StringComparison.OrdinalIgnoreCase)
                ? "检测到不同版本的面板文件。可先点「修复并启用面板」，再更新模组。"
                : "已安装不同版本的同名模组。请先备份并移出旧版，再重试。";
            case "invalid_priority": return "无法读取游戏的加载顺序。请打开 DMM 刷新模组，再试一次。";
            case "panels_need_mod": return "请先安装 Diva Native DLSS 或 Diva Physics Timing。";
            case "download_failed": return "下载 NVIDIA 运行库失败。请检查网络后重试，或按说明手动安装。";
            case "hash_failed": return "NVIDIA 运行库校验失败，请重新下载。";
            case "nr_invalid": return "所选 DLL 与已验证的神经渲染运行库不一致。请更换文件，或取消选择后安装 DLAA。";
            case "nr_needs_dlaa": return "导入神经渲染需要勾选 Diva Native DLSS。";
            case "source_changed": return "安装文件在校验后发生变化，请重新选择原文件。";
            case "target_changed": return "模组文件在安装过程中被修改，请关闭其他安装器后重试。";
            default: return uninstall ? "卸载中断，请查看卸载详情后重试。" : "安装中断，请查看安装详情后重试。";
        }
    }

    private void ShowDetails()
    {
        var dialog = new Window {
            Owner = window, Title = removing ? "卸载详情" : "安装详情", Width = 720, Height = 480,
            WindowStartupLocation = WindowStartupLocation.CenterOwner,
            FontFamily = window.FontFamily
        };
        dialog.Content = new TextBox {
            Text = log, IsReadOnly = true, TextWrapping = TextWrapping.Wrap,
            VerticalScrollBarVisibility = ScrollBarVisibility.Auto, Padding = new Thickness(12)
        };
        dialog.ShowDialog();
    }

    private void ToggleMaximize()
    {
        window.WindowState = window.WindowState == WindowState.Maximized ? WindowState.Normal : WindowState.Maximized;
    }

    private sealed class FolderOwner : Forms.IWin32Window
    {
        public FolderOwner(IntPtr handle) { Handle = handle; }
        public IntPtr Handle { get; private set; }
    }

    [STAThread]
    public static int Main()
    {
        try
        {
            var app = new Application();
            Window window;
            using (var layout = Assembly.GetExecutingAssembly().GetManifestResourceStream("Installer.xaml"))
                window = (Window) XamlReader.Load(layout);

            var area = SystemParameters.WorkArea;
            window.Width = Math.Min(1224, Math.Min(area.Width - 30, (area.Height - 36) * 1.5));
            window.Height = window.Width / 1.5;
            WindowChrome.SetWindowChrome(window, new WindowChrome {
                CaptionHeight = 0, GlassFrameThickness = new Thickness(0),
                ResizeBorderThickness = new Thickness(6), CornerRadius = new CornerRadius(0)
            });
            new Installer(window);
            return app.Run(window);
        }
        catch (Exception failure)
        {
            MessageBox.Show("无法启动 DIVA 模组安装器。\n\n" + failure.GetBaseException().Message,
                            "DIVA 模组安装器", MessageBoxButton.OK, MessageBoxImage.Error);
            return 1;
        }
    }
}
