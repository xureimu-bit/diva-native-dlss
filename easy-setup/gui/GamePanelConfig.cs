using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

internal sealed class GamePanelConfig
{
    private sealed class Setting
    {
        public readonly string Key;
        public readonly int Minimum, Maximum, Default, Step;
        private readonly bool inheritInvalid;

        public Setting(string key, int minimum, int maximum, int fallback, int step = 1, bool inheritInvalid = false)
        {
            Key = key; Minimum = minimum; Maximum = maximum; Default = fallback; Step = step;
            this.inheritInvalid = inheritInvalid;
        }

        public int Read(ModSettingsFile file)
        {
            int value = file.Read(Key, Default);
            if (Step > 1 || inheritInvalid) return IsValid(value) ? value : Default;
            return Math.Max(Minimum, Math.Min(Maximum, value));
        }

        public bool IsValid(int value)
        {
            return value >= Minimum && value <= Maximum && (value - Minimum) % Step == 0;
        }

        public bool IsInherited(ModSettingsFile file)
        {
            return inheritInvalid && !IsValid(file.Read(Key, int.MinValue));
        }
    }

    private readonly ModSettingsFile file;
    private readonly bool neural, color;
    private readonly string module;
    private readonly Func<bool> externalNr;
    private Setting[] schema;
    private Dictionary<string, int> original;
    private bool editable;
    private string note = "";

    public string Name { get; private set; }
    public string RuntimeHint { get; private set; }
    public bool IsInstalled {
        get {
            if (!File.Exists(module)) return false;
            if (!color) return true;
            try { return Encoding.ASCII.GetString(File.ReadAllBytes(module)).Contains("\0DivaNativeDLSSSuccessfulColorFrames\0"); }
            catch (IOException) { return false; }
            catch (UnauthorizedAccessException) { return false; }
        }
    }

    public GamePanelConfig(string folder, string name, Func<bool> externalNr)
    {
        Name = name;
        neural = name == "neural";
        color = name == "color";
        this.externalNr = externalNr;
        module = ModSettingsFile.GameDll(folder, neural || color);
        file = new ModSettingsFile(folder, neural || color, color);
    }

    private static Setting Toggle(string name, int fallback)
    {
        return new Setting(name, 0, 1, fallback);
    }

    public Dictionary<string, object> Load()
    {
        editable = false;
        original = null;
        RuntimeHint = null;
        try
        {
            file.Load();
            if (color)
            {
                schema = new[] {
                    Toggle("Enabled", 0),
                    new Setting("Mix", 0, 100, 100),
                    new Setting("Exposure", -500, 500, 0),
                    new Setting("Temperature", 2000, 12000, 6500, 50),
                    new Setting("Hue", -180, 180, 0),
                }.Concat(new[] {
                    "Tint", "Contrast", "Gamma", "Highlights", "Shadows", "Whites", "Blacks", "Vibrance", "Saturation",
                    "LiftRed", "LiftGreen", "LiftBlue", "GammaRed", "GammaGreen", "GammaBlue", "GainRed", "GainGreen", "GainBlue",
                }.Select(key => new Setting(key, -100, 100, 0))).ToArray();
                editable = IsInstalled;
                note = editable ? "保存后，切回游戏查看效果。" : "请更新 Diva Native DLSS 后使用调色。";
            }
            else if (neural)
            {
                bool runtime = File.Exists(Path.Combine(Path.GetDirectoryName(module), @"nr-runtime\nvngx_dlssnr.dll"));
                schema = new[] {
                    Toggle("NeuralRendering", runtime ? 1 : 0),
                    new Setting("NeuralIntensity", 0, 100, 100),
                    new Setting("NeuralLocalTone", 0, 100, 100),
                    new Setting("NeuralLocalStructure", 0, 100, 100),
                    new Setting("NeuralSkinStructure", -100, 100, -100)
                };
                string exports = Encoding.ASCII.GetString(File.ReadAllBytes(module));
                editable = exports.Contains("\0DivaNativeDLSSSuccessfulNrFrames\0");
                if (editable) schema = schema.Concat(new[] { Toggle("Enable", 1) }).ToArray();
                if (exports.Contains("\0DivaNativeDLSSPanelVersion\0"))
                    schema = schema.Concat(new[] { new Setting("ShortcutMode", 0, 2, 1),
                        new Setting("KeyDLAA", 1, 12, 4), new Setting("KeyMotion", 1, 12, 5),
                        new Setting("KeyReset", 1, 12, 6), new Setting("KeyNR", 1, 12, 7) }).ToArray();
                if (exports.Contains("\0DivaNativeDLSSNrScaleVersion\0"))
                    schema = schema.Concat(new[] { new Setting("NeuralResolutionScale", 85, 100, 100, 15) }).ToArray();
                if (exports.Contains("\0DivaNativeDLSSNrStyleVersion\0"))
                    schema = schema.Concat(new[] { new Setting("NeuralStyle", 0, 2, 2) }).ToArray();
                bool hasExternal = runtime && externalNr();
                note = !editable ? "安装内置神经渲染版后可调参数。" : "保存后，切回游戏查看效果。";
                RuntimeHint = !editable ? "此版本仅支持 DLAA" : !runtime ? "缺少神经渲染运行库" :
                    hasExternal ? "外部神经渲染桥正在运行" :
                    file.Read("NeuralRendering", 1) == 0 ? "配置中已关闭神经渲染" :
                    file.Read("Enable", 1) == 0 ? "请开启 DLAA 后使用神经渲染" :
                    "已请求神经渲染，等待确认游戏状态";
            }
            else
            {
                int rate = file.Read("PhysicsHz", 30) == 40 ? 40 : 30;
                int interpolation = file.Read("InterpolateOsage", 1) == 1 ? 1 : 0;
                int smoothing = file.Read("Smoothing", 0) == 1 ? 1 : 0;
                schema = new[] {
                    Toggle("Mode", 0), Toggle("HairEnabled", 1), Toggle("ClothingEnabled", 1),
                    new Setting("HairHz", 20, 60, rate, 1, true), new Setting("ClothingHz", 20, 60, rate, 1, true),
                    new Setting("HairInterpolation", 0, 1, interpolation, 1, true),
                    new Setting("HairSmoothing", 0, 1, smoothing, 1, true),
                    new Setting("ClothingInterpolation", 0, 1, interpolation, 1, true)
                };
                editable = true;
                note = "保存后，切回游戏查看效果。";
            }
            original = schema.ToDictionary(item => item.Key, item => item.Read(file));
        }
        catch (Exception failure)
        {
            editable = false;
            note = failure.Message;
        }
        return Reply(original, note, original != null);
    }

    public Dictionary<string, object> Save(Dictionary<string, object> values)
    {
        if (!editable || original == null) return Reply(null, note, false);
        try
        {
            if (values == null || values.Count != schema.Length)
                throw new InvalidOperationException("设置不完整，请重新读取。");
            if (neural && values.ContainsKey("ShortcutMode"))
            {
                var keys = new HashSet<int>();
                foreach (var setting in schema.Where(item => item.Key.StartsWith("Key", StringComparison.Ordinal)))
                {
                    object value;
                    if (!values.TryGetValue(setting.Key, out value) || !(value is int) ||
                        !setting.IsValid((int)value) || (int)value == 8 || !keys.Add((int)value))
                        throw new InvalidOperationException("请为四个操作选择不同的功能键。F8 留给模组面板。");
                }
            }
            var changes = new List<KeyValuePair<string, int>>();
            foreach (var item in schema)
            {
                object raw;
                if (!values.TryGetValue(item.Key, out raw) || !(raw is int) ||
                    !item.IsValid((int)raw))
                    throw new InvalidOperationException("设置值超出有效范围，请重新读取。");
                int value = (int)raw;
                if (original[item.Key] != value)
                    changes.Add(new KeyValuePair<string, int>(item.Key, value));
            }
            file.Save(changes);
            foreach (var change in changes) original[change.Key] = change.Value;
            return Reply(null, changes.Count == 0 ? "设置没有改动。" : "已保存。切回游戏查看效果。", true);
        }
        catch (Exception failure) { return Reply(null, failure.Message, false); }
    }

    public bool ValidColorPreview(Dictionary<string, object> values)
    {
        if (!color || !editable || schema == null || values == null || values.Count != schema.Length) return false;
        foreach (var setting in schema)
        {
            object value;
            if (!values.TryGetValue(setting.Key, out value) || !(value is int) || !setting.IsValid((int)value)) return false;
        }
        return true;
    }

    private Dictionary<string, object> Reply(Dictionary<string, int> values, string message, bool ok)
    {
        return new Dictionary<string, object> {
            { "action", "state" }, { "panel", Name }, { "installed", IsInstalled }, { "editable", editable },
            { "inherited", values != null && Name == "physics"
                ? schema.Where(item => item.IsInherited(file)).Select(item => item.Key).ToArray() : null },
            { "values", values }, { "note", message }, { "ok", ok }
        };
    }
}
