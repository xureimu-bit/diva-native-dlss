using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Web.Script.Serialization;

internal sealed class ReleaseUpdate
{
    internal const string Releases = "https://github.com/xureimu-bit/diva-native-dlss/releases";
    private const string Feed = "https://api.github.com/repos/xureimu-bit/diva-native-dlss/releases?per_page=100";
    private const string Prefix = "easy-setup-v";
    private const int MaxZip = 64 * 1024 * 1024;
    private static readonly Regex VersionPattern = new Regex(
        @"\A(\d{1,6})\.(\d{1,6})\.(\d{1,6})(?:-rc\.(\d{1,6})(?:\.(\d{1,6}))?)?\z",
        RegexOptions.CultureInvariant | RegexOptions.ECMAScript);
    internal static readonly string Current = ((AssemblyInformationalVersionAttribute)
        Attribute.GetCustomAttribute(typeof(ReleaseUpdate).Assembly, typeof(AssemblyInformationalVersionAttribute))).InformationalVersion;
    internal string Version { get; private set; }
    internal string Notes { get; private set; }
    internal int Size { get; private set; }
    internal string Hash { get; private set; }
    internal string Page { get { return Releases + "/tag/" + Prefix + Version; } }
    private string ArchiveUrl { get { return Releases + "/download/" + Prefix + Version + "/" + FileName(Version); } }

    private static string FileName(string version) { return "Diva-Mods-Easy-Setup-" + version + ".zip"; }

    // A final release sorts after its RCs. Compare each numeric part, including rc.5.1.
    internal static int Compare(string a, string b)
    {
        var left = VersionPattern.Match(a);
        var right = VersionPattern.Match(b);
        if (!left.Success || !right.Success) throw new InvalidDataException("无法识别安装器版本。");
        for (int i = 1; i <= 5; ++i)
        {
            int missing = i == 4 ? int.MaxValue : 0;
            int x = left.Groups[i].Success ? int.Parse(left.Groups[i].Value, CultureInfo.InvariantCulture) : missing;
            int y = right.Groups[i].Success ? int.Parse(right.Groups[i].Value, CultureInfo.InvariantCulture) : missing;
            if (x != y) return x.CompareTo(y);
        }
        return 0;
    }

    private sealed class Asset
    {
        public string name { get; set; }
        public string state { get; set; }
        public string digest { get; set; }
        public int size { get; set; }
    }

    private sealed class Entry
    {
        public string tag_name { get; set; }
        public string body { get; set; }
        public bool draft { get; set; }
        public bool prerelease { get; set; }
        public Asset[] assets { get; set; }
    }

    internal static ReleaseUpdate Parse(string json)
    {
        var serializer = new JavaScriptSerializer { MaxJsonLength = 4 * 1024 * 1024 };
        // Never follow a URL provided by release notes or attachments.
        var items = serializer.Deserialize<Entry[]>(json);
        ReleaseUpdate best = null;
        foreach (var entry in items ?? new Entry[0])
        {
            if (entry == null || entry.draft || entry.tag_name == null || !entry.tag_name.StartsWith(Prefix, StringComparison.Ordinal)) continue;
            string v = entry.tag_name.Substring(Prefix.Length);
            if (!VersionPattern.IsMatch(v) || (entry.prerelease && !v.Contains("-rc."))) continue;
            if (best != null && Compare(v, best.Version) <= 0) continue;
            var asset = (entry.assets ?? new Asset[0]).SingleOrDefault(x => x != null && x.name == FileName(v) && x.state == "uploaded");
            best = new ReleaseUpdate { Version = v, Notes = entry.body ?? "" };
            if (asset != null && asset.size > 0 && asset.size <= MaxZip &&
                Regex.IsMatch(asset.digest ?? "", @"\Asha256:[a-fA-F0-9]{64}\z"))
            {
                best.Size = asset.size;
                best.Hash = asset.digest.Substring(7).ToLowerInvariant();
            }
        }
        if (best == null) throw new InvalidDataException("暂未找到整合包，请查看发布页。");
        return best;
    }

    internal static ReleaseUpdate Check(CancellationToken token)
    {
        return Parse(Encoding.UTF8.GetString(ReadHttps(Feed, 4 * 1024 * 1024, token, null)));
    }

    internal static string RateLimitMessage(string reset)
    {
        long seconds;
        string retry = "请稍后重试";
        if (long.TryParse(reset, out seconds) && seconds > 0 && seconds < 253402300799L)
        {
            var when = new DateTime(1970, 1, 1, 0, 0, 0, DateTimeKind.Utc).AddSeconds(seconds);
            if (when > DateTime.UtcNow)
                retry = "请在本地时间 " + when.ToLocalTime().ToString("MM-dd HH:mm:ss") + " 后重试";
        }
        return "GitHub 暂时限制了当前网络的请求次数。" + retry + "，也可点击「发布页」直接下载。";
    }

    private static HttpWebResponse Open(HttpWebRequest request)
    {
        try { return (HttpWebResponse)request.GetResponse(); }
        catch (WebException failure)
        {
            using (var error = failure.Response as HttpWebResponse)
            {
                if (error != null && ((int)error.StatusCode == 429 ||
                    ((int)error.StatusCode == 403 && error.Headers["X-RateLimit-Remaining"] == "0")))
                    throw new InvalidDataException(RateLimitMessage(error.Headers["X-RateLimit-Reset"]));
            }
            throw;
        }
    }

    private static byte[] ReadHttps(string url, int limit, CancellationToken token, IProgress<int> progress)
    {
        ServicePointManager.SecurityProtocol |= SecurityProtocolType.Tls12;
        Uri uri = new Uri(url);
        for (int hop = 0; hop < 4; hop++)
        {
            token.ThrowIfCancellationRequested();
            if (uri.Scheme != "https" || !uri.IsDefaultPort || uri.UserInfo.Length != 0 ||
                (uri.Host != "api.github.com" && uri.Host != "github.com" &&
                 uri.Host != "release-assets.githubusercontent.com" && uri.Host != "objects.githubusercontent.com"))
                throw new InvalidDataException("下载地址不符合预期，已停止。");
            var request = (HttpWebRequest)WebRequest.Create(uri);
            request.UserAgent = "Diva-Mod-Installer/" + Current;
            request.AllowAutoRedirect = false;
            request.Timeout = 20000;
            request.ReadWriteTimeout = 20000;
            request.Accept = url == Feed ? "application/vnd.github+json" : "application/octet-stream";
            using (token.Register(request.Abort))
            using (var response = Open(request))
            {
                if ((int)response.StatusCode >= 300 && (int)response.StatusCode < 400 && response.Headers["Location"] != null)
                {
                    uri = new Uri(uri, response.Headers["Location"]);
                    continue;
                }
                if (response.StatusCode != HttpStatusCode.OK || response.ContentLength > limit)
                    throw new InvalidDataException("服务器返回的文件不符合预期。");
                using (var input = response.GetResponseStream())
                using (var data = new MemoryStream())
                {
                    CopyLimited(input, data, limit, token, progress);
                    return data.ToArray();
                }
            }
        }
        throw new InvalidDataException("下载重定向次数过多。");
    }

    private static void CopyLimited(Stream input, Stream output, long limit, CancellationToken token, IProgress<int> progress)
    {
        var buffer = new byte[65536];
        int count, last = -1;
        long total = 0;
        while ((count = input.Read(buffer, 0, buffer.Length)) > 0)
        {
            token.ThrowIfCancellationRequested();
            total += count;
            if (total > limit) throw new InvalidDataException("文件大小超出限制。");
            output.Write(buffer, 0, count);
            int percent = (int)(total * 100 / limit);
            if (progress != null && percent != last) { last = percent; progress.Report(percent); }
        }
    }

    private static string Digest(Stream stream)
    {
        using (var sha = SHA256.Create()) return BitConverter.ToString(sha.ComputeHash(stream)).Replace("-", "").ToLowerInvariant();
    }

    internal string Download(CancellationToken token, IProgress<int> progress)
    {
        if (Hash == null || Compare(Version, Current) <= 0) throw new InvalidDataException("没有可验证的新版。");
        var bytes = ReadHttps(ArchiveUrl, Size, token, progress);
        string parent = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "DivaMods", "Updates");
        return Unpack(bytes, parent, token);
    }

    internal string Unpack(byte[] bytes, string parent, CancellationToken token)
    {
        using (var input = new MemoryStream(bytes, false))
        {
            if (bytes.Length != Size || Digest(input) != Hash) throw new InvalidDataException("整合包 SHA-256 校验失败，未打开安装器。");
            token.ThrowIfCancellationRequested();
            input.Position = 0;
            using (var zip = new ZipArchive(input, ZipArchiveMode.Read))
            {
                if (zip.Entries.Count > 512 || zip.Entries.Sum(e => e.Length) > 192L * 1024 * 1024)
                    throw new InvalidDataException("整合包解压大小超出限制。");
                var files = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                foreach (var entry in zip.Entries)
                {
                    string name = entry.FullName;
                    if (name.Split('/').Any(part => !Regex.IsMatch(part, @"\A[A-Za-z0-9][A-Za-z0-9._ +()-]*\z") ||
                        part.EndsWith(".") || part.EndsWith(" ") || Regex.IsMatch(part, @"^(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])(\.|$)", RegexOptions.IgnoreCase))
                        || !files.Add(name)) throw new InvalidDataException("更新包包含异常路径。");
                }
                foreach (var required in new[] { "Diva Mod Installer.exe", "Install.ps1", "RenderingStatus.ps1", "SHA256SUMS.txt",
                    "payload/mods/Diva Mod Panels/DivaModPanels.dll", "payload/mods/Diva Native DLSS/DivaNativeDLSS.dll",
                    "payload/mods/Diva Physics Timing/DivaPhysicsTiming.dll" })
                    if (!files.Contains(required)) throw new InvalidDataException("更新包缺少 " + required);
                string dir = Path.Combine(parent, Version + "-" + Guid.NewGuid().ToString("N"));
                Directory.CreateDirectory(dir);
                foreach (var entry in zip.Entries)
                {
                    token.ThrowIfCancellationRequested();
                    string path = Path.Combine(dir, entry.FullName.Replace('/', '\\'));
                    Directory.CreateDirectory(Path.GetDirectoryName(path));
                    using (var file = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                    using (var source = entry.Open()) CopyLimited(source, file, entry.Length, token, null);
                }
                files.Remove("SHA256SUMS.txt");
                foreach (var line in File.ReadLines(Path.Combine(dir, "SHA256SUMS.txt")))
                {
                    token.ThrowIfCancellationRequested();
                    if (line.Length < 67 || line.Substring(64, 2) != "  " || !files.Remove(line.Substring(66)))
                        throw new InvalidDataException("整合包文件清单无效。");
                    using (var file = File.OpenRead(Path.Combine(dir, line.Substring(66))))
                        if (Digest(file) != line.Substring(0, 64)) throw new InvalidDataException("更新包文件校验失败。");
                }
                if (files.Count != 0) throw new InvalidDataException("更新包文件清单不完整。");
                string installer = Path.Combine(dir, "Diva Mod Installer.exe");
                if (FileVersionInfo.GetVersionInfo(installer).ProductVersion != Version)
                    throw new InvalidDataException("安装器版本与发布标签不符。");
                return installer;
            }
        }
    }
}
