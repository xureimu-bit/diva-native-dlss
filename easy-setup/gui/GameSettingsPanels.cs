using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading;
using System.Web.Script.Serialization;
using Microsoft.Web.WebView2.Core;
using Forms = System.Windows.Forms;

internal sealed class GameSettingsPanels : Forms.Form
{
    private const string Page = "https://diva-panel.local/index.html";
    private const int PanelWidth = 540;
    private static readonly string ApplicationFolder = Path.GetDirectoryName(typeof(GameSettingsPanels).Assembly.Location);
    private readonly GamePanelConfig[] panels;
    private readonly Process game;
    private readonly EventWaitHandle toggle;
    private readonly PanelRuntimeLink runtime;
    private readonly Forms.Timer timer;
    private readonly JavaScriptSerializer json = new JavaScriptSerializer { MaxJsonLength = 8192, RecursionLimit = 8 };
    private CoreWebView2CompositionController browser;
    private PanelComposition composition;
    private bool requestedPin = true;
    private bool viewStarted;
    private bool ready;
    private bool closing;
    private bool dragging;
    private bool previewing;
    private bool wasForeground;
    private string lastRuntime;
    private static readonly string[] RuntimeLabels = {
        "等待渲染器初始化", "神经渲染已关闭", "需要开启 DLAA", "缺少神经渲染运行库",
        "神经渲染运行库版本不兼容", "外部神经渲染桥正在运行", "神经渲染失败，已回退至 DLAA",
        "等待 3D PV 画面", "神经渲染已生效", "调试预览中", "DLAA 处理失败，请检查渲染状态",
        "无法对齐画面，请检查渲染比例", "深度格式不受支持", "请关闭主画面 MSAA 后重试",
        "未匹配到界面绘制前的画面", "画面处理失败，请检查日志", "未捕获到 3D 场景，请播放 3D PV"
    };
    private Point dragOffset;
    private int pageHeight = 680;
    private bool initialPlaced;
    private bool userMoved;
    private bool prevBracketLeft;
    private bool prevBracketRight;
    private CoreWebView2MouseEventVirtualKeys pressed;

    [StructLayout(LayoutKind.Sequential)]
    private struct NativeRect
    {
        public int Left, Top, Right, Bottom;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct MouseTracking
    {
        public uint Size, Flags;
        public IntPtr Window;
        public uint HoverTime;
    }

    [DllImport("user32.dll")]
    private static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")]
    private static extern uint GetWindowThreadProcessId(IntPtr window, out uint processId);
    [DllImport("user32.dll")]
    private static extern bool SetWindowPos(IntPtr window, IntPtr after, int x, int y, int width, int height, uint flags);
    [DllImport("user32.dll")]
    private static extern short GetAsyncKeyState(int key);
    [DllImport("user32.dll")]
    private static extern bool TrackMouseEvent(ref MouseTracking tracking);
    [DllImport("user32.dll")]
    private static extern IntPtr SetCursor(IntPtr cursor);
    [DllImport("user32.dll")]
    private static extern uint GetDpiForWindow(IntPtr window);
    [DllImport("user32.dll")]
    private static extern bool SetProcessDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")]
    private static extern bool GetWindowRect(IntPtr window, out NativeRect rect);

    private static readonly uint CurrentProcess;
    static GameSettingsPanels()
    {
        using (var process = Process.GetCurrentProcess()) CurrentProcess = (uint)process.Id;
    }

    public GameSettingsPanels(string folder, Process game, EventWaitHandle toggle)
    {
        this.game = game;
        if (game != null) runtime = new PanelRuntimeLink(game.Id);
        this.toggle = toggle;
        panels = new[] { "neural", "physics", "color" }.Select(name => new GamePanelConfig(folder, name, ExternalNeuralIsLoaded)).ToArray();
        if (panels.All(panel => !panel.IsInstalled))
            throw new InvalidOperationException("请先安装 Diva Native DLSS 或 Diva Physics Timing。");
        Text = "DIVA 模组面板";
        var area = game != null && game.MainWindowHandle != IntPtr.Zero
            ? Forms.Screen.FromHandle(game.MainWindowHandle).WorkingArea : Forms.Screen.PrimaryScreen.WorkingArea;
        var anchor = GetAnchorArea(area);
        FormBorderStyle = Forms.FormBorderStyle.None;
        StartPosition = Forms.FormStartPosition.Manual;
        Bounds = ComputeLeftDockedBounds(area, anchor, PanelWidth, pageHeight, 1.0);
        ShowInTaskbar = false;
        UpdateTopmost();
        Shown += InitializeView;
        if (game != null)
        {
            timer = new Forms.Timer { Interval = 35 };
            timer.Tick += Poll;
            timer.Start();
        }
    }

    protected override bool ShowWithoutActivation { get { return game != null; } }

    protected override Forms.CreateParams CreateParams
    {
        get
        {
            var parameters = base.CreateParams;
            const int NoRedirectionBitmap = 0x00200000, NoActivate = 0x08000000;
            parameters.ExStyle |= NoRedirectionBitmap;
            if (game != null) parameters.ExStyle |= NoActivate;
            return parameters;
        }
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing && !closing)
        {
            closing = true;
            StopPreview();
            if (runtime != null) runtime.Dispose();
            if (timer != null) timer.Dispose();
            if (browser != null) { browser.Close(); browser = null; }
            if (composition != null) composition.Dispose();
        }
        base.Dispose(disposing);
    }

    protected override void OnVisibleChanged(EventArgs args)
    {
        base.OnVisibleChanged(args);
        if (browser != null) browser.IsVisible = Visible;
        if (!Visible && Capture) Capture = false;
        if (!Visible) {
            StopPreview();
            if (ready && browser != null && !closing) {
                Post(new { action = "hidden" });
                Post(new { action = "suspended" });
            }
        }
    }

    protected override void OnClientSizeChanged(EventArgs args)
    {
        base.OnClientSizeChanged(args);
        if (browser != null) browser.Bounds = ClientRectangle;
    }

    protected override void OnLocationChanged(EventArgs args)
    {
        base.OnLocationChanged(args);
        if (browser != null) browser.NotifyParentWindowPositionChanged();
    }

    private sealed class HiddenPanelContext : Forms.ApplicationContext
    {
        public HiddenPanelContext(GameSettingsPanels form)
        {
            form.FormClosed += (s, e) => ExitThread();
            form.StartHiddenWarmup();
        }
    }

    private void StartHiddenWarmup()
    {
        CreateHandle();
        BeginInvoke(new Action(() => InitializeView(this, EventArgs.Empty)));
    }

    private Rectangle GetAnchorArea(Rectangle fallback)
    {
        if (game != null)
        {
            try
            {
                if (game.MainWindowHandle == IntPtr.Zero) game.Refresh();
                if (game.MainWindowHandle != IntPtr.Zero)
                {
                    NativeRect rect;
                    if (GetWindowRect(game.MainWindowHandle, out rect))
                    {
                        int w = rect.Right - rect.Left;
                        int h = rect.Bottom - rect.Top;
                        if (w >= PanelWidth && h >= 240)
                        {
                            var gameRect = new Rectangle(rect.Left, rect.Top, w, h);
                            gameRect.Intersect(fallback);
                            if (gameRect.Width >= PanelWidth && gameRect.Height >= 240)
                                return gameRect;
                        }
                    }
                }
            }
            catch (InvalidOperationException) { }
        }
        return fallback;
    }

    private static Rectangle ComputeLeftDockedBounds(Rectangle screenArea, Rectangle anchor, int width, int height, double scale)
    {
        int marginX = (int)Math.Round(36 * scale);
        int marginY = (int)Math.Round(24 * scale);
        int x = Math.Max(screenArea.Left + (int)Math.Round(12 * scale),
            Math.Min(anchor.Left + marginX, screenArea.Right - width));
        int y = anchor.Top + Math.Max(marginY, (anchor.Height - height) / 2);
        y = Math.Max(screenArea.Top + (int)Math.Round(12 * scale),
            Math.Min(y, screenArea.Bottom - height));
        return new Rectangle(x, y, width, height);
    }

    private void ResizePanel(bool placeDefault = false)
    {
        var area = Forms.Screen.FromHandle(Handle).WorkingArea;
        double scale = GetDpiForWindow(Handle) / 96.0;
        int width = Math.Min(area.Width, (int)Math.Round(PanelWidth * scale));
        int height = Math.Min(area.Height, (int)Math.Ceiling(pageHeight * scale));
        if (placeDefault)
        {
            var anchor = GetAnchorArea(area);
            Bounds = ComputeLeftDockedBounds(area, anchor, width, height, scale);
        }
        else
        {
            ClientSize = new Size(width, height);
            if (Bottom > area.Bottom)
                Top = Math.Max(area.Top, area.Bottom - height);
        }
    }

    protected override void WndProc(ref Forms.Message message)
    {
        const int MouseActivate = 0x0021, SetCursorMessage = 0x0020, CaptureChanged = 0x0215, DpiChanged = 0x02E0;
        if (message.Msg == MouseActivate && game != null)
        {
            message.Result = new IntPtr(3); // MA_NOACTIVATE
            return;
        }
        if (browser != null)
        {
            if (message.Msg == SetCursorMessage && (message.LParam.ToInt64() & 0xffff) == 1 && browser.Cursor != IntPtr.Zero)
            {
                SetCursor(browser.Cursor);
                message.Result = new IntPtr(1);
                return;
            }
            if (message.Msg == CaptureChanged)
            {
                dragging = false;
                var position = PointToClient(Forms.Cursor.Position);
                if ((pressed & CoreWebView2MouseEventVirtualKeys.LeftButton) != 0)
                    browser.SendMouseInput(CoreWebView2MouseEventKind.LeftButtonUp, 0, 0, position);
                if ((pressed & CoreWebView2MouseEventVirtualKeys.RightButton) != 0)
                    browser.SendMouseInput(CoreWebView2MouseEventKind.RightButtonUp, 0, 0, position);
                if ((pressed & CoreWebView2MouseEventVirtualKeys.MiddleButton) != 0)
                    browser.SendMouseInput(CoreWebView2MouseEventKind.MiddleButtonUp, 0, 0, position);
                pressed = 0;
            }
            if (SendMouseInput(message)) return;
        }
        base.WndProc(ref message);
        if (message.Msg == DpiChanged && browser != null) ResizePanel();
    }

    private bool SendMouseInput(Forms.Message message)
    {
        const int MouseMove = 0x0200, MouseLeave = 0x02A3;
        const int LeftDown = 0x0201, LeftUp = 0x0202, LeftDoubleClick = 0x0203;
        const int RightDown = 0x0204, RightUp = 0x0205, RightDoubleClick = 0x0206;
        const int MiddleDown = 0x0207, MiddleUp = 0x0208, MiddleDoubleClick = 0x0209;
        const int Wheel = 0x020A, HorizontalWheel = 0x020E;
        int kind = message.Msg;
        if ((kind < MouseMove || kind > Wheel) && kind != HorizontalWheel && kind != MouseLeave) return false;

        long coordinates = message.LParam.ToInt64();
        long flags = message.WParam.ToInt64();
        var position = new Point((short)(coordinates & 0xffff), (short)(coordinates >> 16));
        var keys = (CoreWebView2MouseEventVirtualKeys)(flags & 0xffff);
        bool wheel = kind == Wheel || kind == HorizontalWheel;
        if (wheel) position = PointToClient(position);
        if (kind == MouseMove && dragging) { MoveWhileDragging(); return true; }
        if (kind == MouseMove && !Capture)
        {
            var tracking = new MouseTracking { Size = (uint)Marshal.SizeOf(typeof(MouseTracking)), Flags = 2, Window = Handle };
            TrackMouseEvent(ref tracking);
        }
        bool down = kind == LeftDown || kind == LeftDoubleClick || kind == RightDown || kind == RightDoubleClick ||
                    kind == MiddleDown || kind == MiddleDoubleClick;
        bool up = kind == LeftUp || kind == RightUp || kind == MiddleUp;
        if (down)
        {
            if (game == null && pressed == 0) browser.MoveFocus(CoreWebView2MoveFocusReason.Programmatic);
            Capture = true;
        }
        if (down || up) pressed = keys & (CoreWebView2MouseEventVirtualKeys.LeftButton |
            CoreWebView2MouseEventVirtualKeys.RightButton | CoreWebView2MouseEventVirtualKeys.MiddleButton);
        browser.SendMouseInput((CoreWebView2MouseEventKind)kind, keys, wheel ? unchecked((uint)(short)(flags >> 16)) : 0, position);
        if (kind == LeftUp) dragging = false;
        if (up && pressed == 0) Capture = false;
        return true;
    }

    private void StartDrag()
    {
        if (!Capture || (GetAsyncKeyState(1) & 0x8000) == 0) return;
        dragOffset = PointToClient(Forms.Cursor.Position);
        dragging = true;
    }

    private void MoveWhileDragging()
    {
        var cursor = Forms.Cursor.Position;
        int x = cursor.X - dragOffset.X;
        int y = cursor.Y - dragOffset.Y;
        if (x == Left && y == Top) return;
        userMoved = true;
        const uint NoResize = 0x0001, NoZOrder = 0x0004, NoActivate = 0x0010;
        SetWindowPos(Handle, IntPtr.Zero, x, y, 0, 0, NoResize | NoZOrder | NoActivate);
    }

    [STAThread]
    public static int Main(string[] args)
    {
        bool startHidden = args.Length == 3 && args[0] == "--game-pid" && args[2] == "--hidden";
        bool launchedByGame = (args.Length == 2 || startHidden) && args[0] == "--game-pid";
        try
        {
            SetProcessDpiAwarenessContext(new IntPtr(-4)); // Per-monitor DPI aware v2.
            Forms.Application.EnableVisualStyles();
            if (launchedByGame)
            {
                int id;
                if (!int.TryParse(args[1], NumberStyles.None, CultureInfo.InvariantCulture, out id)) return 2;
                using (var game = Process.GetProcessById(id))
                using (var toggle = EventWaitHandle.OpenExisting(@"Local\Diva.ModPanels." + id))
                {
                    string executable = game.MainModule.FileName;
                    if (!Path.GetFileName(executable).Equals("DivaMegaMix.exe", StringComparison.OrdinalIgnoreCase)) return 2;
                    return Run(Path.GetDirectoryName(executable), game, toggle, startHidden);
                }
            }

            if (args.Length != 0 && (args.Length != 2 || args[0] != "--game")) return 2;
            string path = args.Length == 2 ? Path.GetFullPath(args[1]) :
                Path.GetFullPath(Path.Combine(ApplicationFolder, @"..\.."));
            if (!File.Exists(Path.Combine(path, "DivaMegaMix.exe")))
                throw new DirectoryNotFoundException("请将面板放入游戏的 mods 目录。");
            return Run(path, null, null, false);
        }
        catch (Exception failure)
        {
            Trace.WriteLine(failure);
            if (!startHidden)
                Forms.MessageBox.Show(failure.GetBaseException().Message, "DIVA 模组面板", Forms.MessageBoxButtons.OK, Forms.MessageBoxIcon.Error);
            return 1;
        }
    }

    private static int Run(string folder, Process game, EventWaitHandle toggle, bool startHidden)
    {
        var form = new GameSettingsPanels(folder, game, toggle);
        if (startHidden)
            Forms.Application.Run(new HiddenPanelContext(form));
        else
            Forms.Application.Run(form);
        return 0;
    }

    private async void InitializeView(object sender, EventArgs args)
    {
        if (viewStarted) return;
        viewStarted = true;
        try
        {
            ResizePanel(placeDefault: true);
            string profile = Path.Combine(Path.GetTempPath(), "Diva.ModPanels.WebView2");
            var environment = await CoreWebView2Environment.CreateAsync(null, profile);
            if (closing) return;
            var controller = await environment.CreateCoreWebView2CompositionControllerAsync(Handle);
            if (closing) { controller.Close(); return; }
            browser = controller;
            composition = new PanelComposition(Handle);
            browser.RootVisualTarget = composition.Visual;
            browser.DefaultBackgroundColor = Color.Transparent;
            browser.Bounds = ClientRectangle;
            browser.IsVisible = Visible;
            composition.Commit();
            browser.CursorChanged += (s, e) => {
                if (Visible && ClientRectangle.Contains(PointToClient(Forms.Cursor.Position)) && browser.Cursor != IntPtr.Zero)
                    SetCursor(browser.Cursor);
            };
            var core = browser.CoreWebView2;
            core.Settings.AreDefaultContextMenusEnabled = false;
            core.Settings.AreDevToolsEnabled = false;
            core.Settings.AreHostObjectsAllowed = false;
            core.Settings.IsStatusBarEnabled = false;
            core.Settings.IsZoomControlEnabled = false;
            core.SetVirtualHostNameToFolderMapping("diva-panel.local", Path.Combine(ApplicationFolder, "ui"), CoreWebView2HostResourceAccessKind.DenyCors);
            core.NavigationStarting += (s, e) => { if (!string.Equals(e.Uri, Page, StringComparison.Ordinal)) e.Cancel = true; };
            core.NewWindowRequested += (s, e) => e.Handled = true;
            core.WebMessageReceived += Receive;
            core.Navigate(Page);
        }
        catch (Exception failure)
        {
            if (closing) return;
            string error = "无法打开面板。请检查 Microsoft Edge WebView2 Runtime。\n" + failure.GetBaseException().Message;
            try { File.AppendAllText(Path.Combine(ApplicationFolder, "DivaModPanels.log"), error + Environment.NewLine); }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            Close();
            if (game == null) Forms.MessageBox.Show(error, "DIVA 模组面板", Forms.MessageBoxButtons.OK, Forms.MessageBoxIcon.Error);
        }
    }

    private void Receive(object sender, CoreWebView2WebMessageReceivedEventArgs args)
    {
        if (!args.Source.Equals(Page, StringComparison.Ordinal)) return;
        Dictionary<string, object> message;
        try { message = json.Deserialize<Dictionary<string, object>>(args.WebMessageAsJson); }
        catch (ArgumentException) { return; }
        catch (InvalidOperationException) { return; }
        object action;
        if (message == null || !message.TryGetValue("action", out action)) return;
        switch (action as string)
        {
            case "ready":
                if (ready) return;
                ready = true;
                var states = panels.Select(panel => panel.Load()).ToArray();
                var active = panels[0].IsInstalled && ((bool)states[0]["editable"] || !panels[1].IsInstalled) ? "neural" : "physics";
                Post(new { action = "start", panels = states, active = active, hidden = !Visible });
                ReportRuntime();
                break;
            case "load":
            case "save":
                object name;
                if (!message.TryGetValue("panel", out name)) return;
                var config = panels.FirstOrDefault(panel => panel.Name.Equals(name as string, StringComparison.Ordinal));
                if (config == null) return;
                object values;
                message.TryGetValue("values", out values);
                var reply = (string)action == "save" ? config.Save(values as Dictionary<string, object>) : config.Load();
                if ((string)action == "save" && (bool)reply["ok"] && config.Name != "physics" &&
                    runtime != null && runtime.Connect()) {
                    runtime.NotifySave();
                    if (config.Name == "color") StopPreview();
                }
                reply["operation"] = action;
                Post(reply);
                if (config.Name == "neural") ReportRuntime();
                break;
            case "preview":
                object rawMode, rawValues;
                if (!message.TryGetValue("mode", out rawMode) || !(rawMode is int)) return;
                int mode = (int)rawMode;
                if (mode == 0) { StopPreview(); break; }
                if (!Visible || !ForegroundAllowed() || runtime == null || !runtime.Connect()) return;
                message.TryGetValue("values", out rawValues);
                var colorValues = rawValues as Dictionary<string, object>;
                if (mode != 2 && (mode != 1 || !panels[2].ValidColorPreview(colorValues))) return;
                runtime.WritePreview(mode, colorValues);
                previewing = true;
                break;
            case "bounds":
                object proposed;
                if (!message.TryGetValue("height", out proposed) || !(proposed is int)) return;
                pageHeight = Math.Max(120, (int)proposed + 7);
                if (!initialPlaced && !userMoved)
                {
                    initialPlaced = true;
                    ResizePanel(placeDefault: true);
                }
                else
                {
                    ResizePanel();
                }
                break;
            case "pin":
                object pin;
                if (!message.TryGetValue("enabled", out pin) || !(pin is bool)) return;
                requestedPin = (bool)pin;
                UpdateTopmost();
                break;
            case "hide":
                if (game == null) Close(); else Hide();
                break;
            case "drag":
                if (Visible) StartDrag();
                break;
        }
    }

    private void Post(object message)
    {
        browser.CoreWebView2.PostWebMessageAsJson(json.Serialize(message));
    }

    private bool ExternalNeuralIsLoaded()
    {
        if (game == null) return false;
        try
        {
            return game.Modules.Cast<ProcessModule>().Any(module => {
                string name = module.ModuleName.ToLowerInvariant();
                return name == "dlss5-bridge.addon64" || name == "dlss5-dx11-bridge.addon64" ||
                       name == "dlss5-feed.addon64" || name == "aeonsr.addon64" ||
                       name == "dlss5-nr.addon64" || name.StartsWith("renodx-dlss", StringComparison.Ordinal);
            });
        }
        catch (System.ComponentModel.Win32Exception) { return false; }
        catch (InvalidOperationException) { return false; }
    }

    private void UpdateTopmost()
    {
        bool next = requestedPin && ForegroundAllowed();
        if (TopMost != next) TopMost = next;
    }

    private bool ForegroundAllowed()
    {
        uint foreground;
        GetWindowThreadProcessId(GetForegroundWindow(), out foreground);
        return game == null || foreground == CurrentProcess || foreground == (uint)game.Id;
    }

    private void StopPreview()
    {
        if (previewing && runtime != null) runtime.WritePreview(0, null);
        previewing = false;
    }

    private void ReportRuntime()
    {
        bool live = runtime != null && runtime.Connect();
        int code = live ? runtime.Status : -1;
        string note = code >= 0 && code < RuntimeLabels.Length ? RuntimeLabels[code] : panels[0].RuntimeHint ?? "等待确认游戏状态";
        string signature = code.ToString(CultureInfo.InvariantCulture) + " " + note;
        if (signature == lastRuntime) return;
        lastRuntime = signature;
        Post(new { action = "runtime", live = live, note = note, code = code });
    }

    private void Poll(object sender, EventArgs args)
    {
        if (game.HasExited) { Close(); return; }
        if (toggle.WaitOne(0))
        {
            if (Visible) Hide();
            else
            {
                var states = ready ? panels.Select(panel => panel.Load()).ToArray() : null;
                if (!userMoved) ResizePanel(placeDefault: true);
                UpdateTopmost();
                wasForeground = ForegroundAllowed();
                Show();
                if (ready) {
                    lastRuntime = null;
                    ReportRuntime();
                    Post(new { action = "shown", panels = states });
                }
            }
        }
        if (Visible) {
            UpdateTopmost();
            if (ready) {
                ReportRuntime();
                bool foreground = ForegroundAllowed();
                if (foreground != wasForeground) {
                    if (!foreground) StopPreview();
                    Post(new { action = foreground ? "resumed" : "suspended" });
                    wasForeground = foreground;
                }
                if (foreground && previewing) runtime.Pulse();
                PollTabShortcuts(foreground);
            }
        }
        else
        {
            prevBracketLeft = false;
            prevBracketRight = false;
        }
    }

    private void PollTabShortcuts(bool foreground)
    {
        if (!foreground)
        {
            prevBracketLeft = false;
            prevBracketRight = false;
            return;
        }
        const int VkControl = 0x11, VkAlt = 0x12, VkOem4 = 0xDB, VkOem6 = 0xDD;
        bool ctrl = (GetAsyncKeyState(VkControl) & 0x8000) != 0;
        bool alt = (GetAsyncKeyState(VkAlt) & 0x8000) != 0;
        bool left = ctrl && !alt && (GetAsyncKeyState(VkOem4) & 0x8000) != 0;
        bool right = ctrl && !alt && (GetAsyncKeyState(VkOem6) & 0x8000) != 0;
        if (left && !prevBracketLeft) Post(new { action = "cycleTab", delta = -1 });
        else if (right && !prevBracketRight) Post(new { action = "cycleTab", delta = 1 });
        prevBracketLeft = left;
        prevBracketRight = right;
    }
}
