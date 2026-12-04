using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;

internal sealed class ModSettingsFile
{
    private readonly string gameFolder, modDirectory, dllPath, path, section;
    private byte[] snapshot;

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    private static extern int GetPrivateProfileInt(string section, string key, int fallback, string path);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool WritePrivateProfileString(string section, string key, string value, string path);

    public ModSettingsFile(string folder, bool neural, bool color = false)
    {
        gameFolder = folder;
        dllPath = GameDll(folder, neural);
        modDirectory = Path.GetDirectoryName(dllPath);
        path = Path.Combine(modDirectory, color ? "color.ini" : neural ? "settings.ini" : "physics.ini");
        section = color ? "Color" : neural ? "DLSS" : "Physics";
    }

    public static string GameDll(string folder, bool neural)
    {
        return Path.Combine(folder, "mods", neural ? "Diva Native DLSS" : "Diva Physics Timing",
                            neural ? "DivaNativeDLSS.dll" : "DivaPhysicsTiming.dll");
    }

    public void Load()
    {
        ValidateTarget();
        snapshot = ReadFile();
    }

    public int Read(string key, int fallback)
    {
        return GetPrivateProfileInt(section, key, fallback, path);
    }

    private byte[] ReadFile()
    {
        try { return File.ReadAllBytes(path); }
        catch (FileNotFoundException) { return null; }
    }

    private void ValidateTarget()
    {
        if (!File.Exists(dllPath))
            throw new InvalidOperationException("请先安装对应的模组。");
        string config = Path.Combine(gameFolder, "config.toml");
        if (File.Exists(config))
        {
            var folder = Regex.Match(File.ReadAllText(config), @"(?m)^\s*mods\s*=\s*[""']([^""']+)[""']");
            if (folder.Success && !new[] { "mods", "./mods", @".\mods" }.Contains(folder.Groups[1].Value, StringComparer.OrdinalIgnoreCase))
                throw new InvalidOperationException("游戏使用自定义模组目录，请在该目录中调整配置。");
        }
        for (var dir = new DirectoryInfo(modDirectory); dir != null; dir = dir.Parent)
            VerifyPlainPath(dir.FullName);
        VerifyPlainPath(path);
    }

    private static void VerifyPlainPath(string target)
    {
        FileAttributes attributes;
        try { attributes = File.GetAttributes(target); }
        catch (FileNotFoundException) { return; }
        if ((attributes & FileAttributes.ReparsePoint) != 0)
            throw new InvalidOperationException("配置路径使用了链接，请选择实际游戏目录。");
    }

    public void Save(IList<KeyValuePair<string, int>> changes)
    {
        string mutexKey;
        using (var hash = SHA256.Create())
            mutexKey = BitConverter.ToString(hash.ComputeHash(Encoding.UTF8.GetBytes(gameFolder.ToUpperInvariant())));
        using (var mutex = new Mutex(false, @"Local\Diva-Mod-Setup-" + mutexKey))
        {
            bool acquired;
            try { acquired = mutex.WaitOne(0); }
            catch (AbandonedMutexException) { acquired = true; }
            if (!acquired)
                throw new InvalidOperationException("安装器正在修改这个游戏目录，请稍后再保存。");
            try
            {
                ValidateTarget();
                VerifySnapshot();
                if (changes.Count == 0) return;
                string temp = Path.Combine(modDirectory, ".diva-settings-" + Guid.NewGuid().ToString("N") + ".ini");
                try
                {
                    using (var staged = new FileStream(temp, FileMode.CreateNew, FileAccess.Write))
                    {
                        byte[] original = snapshot ?? Encoding.ASCII.GetBytes("[" + section + "]\r\n");
                        staged.Write(original, 0, original.Length);
                    }
                    foreach (var setting in changes)
                    {
                        string value = setting.Value.ToString(CultureInfo.InvariantCulture);
                        if (!WritePrivateProfileString(section, setting.Key, value, temp))
                            throw new Win32Exception(Marshal.GetLastWin32Error());
                    }
                    VerifySnapshot();
                    if (snapshot != null)
                        File.Replace(temp, path, null);
                    else
                        File.Move(temp, path);
                    snapshot = ReadFile();
                }
                finally { if (File.Exists(temp)) File.Delete(temp); }
            }
            finally { mutex.ReleaseMutex(); }
        }
    }

    private void VerifySnapshot()
    {
        byte[] current = ReadFile();
        if (snapshot == null ? current != null : current == null || !snapshot.SequenceEqual(current))
            throw new InvalidOperationException("配置已在别处修改，请点「重新读取」后再应用。");
    }
}
