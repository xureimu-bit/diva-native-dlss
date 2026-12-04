using System;
using System.Collections.Generic;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Threading;

internal sealed class PanelRuntimeLink : IDisposable
{
    private const int Magic = 0x44565031;
    private const int Heartbeat = 112;
    private readonly string name;
    private MemoryMappedFile mapping;
    private MemoryMappedViewAccessor view;
    private int lastAttempt;
    private bool attempted;

    internal static readonly string[] ColorKeys = {
        "Enabled", "Mix", "Exposure", "Temperature", "Tint", "Contrast", "Gamma", "Highlights", "Shadows",
        "Whites", "Blacks", "Vibrance", "Saturation", "Hue", "LiftRed", "LiftGreen", "LiftBlue",
        "GammaRed", "GammaGreen", "GammaBlue", "GainRed", "GainGreen", "GainBlue"
    };

    internal PanelRuntimeLink(int pid) { name = @"Local\Diva.NativePanel.v1." + pid; }

    internal bool Connect()
    {
        if (view != null) {
            if (view.ReadInt32(0) == Magic) return true;
            Dispose();
        }
        int now = Environment.TickCount;
        if (attempted && unchecked((uint)(now - lastAttempt)) < 1000) return false;
        attempted = true;
        lastAttempt = now;
        try
        {
            mapping = MemoryMappedFile.OpenExisting(name, MemoryMappedFileRights.ReadWrite);
            view = mapping.CreateViewAccessor(0, 116, MemoryMappedFileAccess.ReadWrite);
            if (view.ReadInt32(0) == Magic) return true;
        }
        catch (IOException) { }
        catch (UnauthorizedAccessException) { }
        Dispose();
        return false;
    }

    internal int Status { get { return view == null ? -1 : view.ReadInt32(4); } }
    internal void NotifySave()
    {
        if (view != null) view.Write(8, unchecked(view.ReadInt32(8) + 1));
    }
    internal void WritePreview(int mode, Dictionary<string, object> values)
    {
        if (view == null) return;
        if (mode == 1)
            foreach (string key in ColorKeys)
                if (values == null || !values.ContainsKey(key) || !(values[key] is int)) return;
        int sequence = view.ReadInt32(12) | 1;
        view.Write(12, sequence);
        Thread.MemoryBarrier();
        view.Write(16, mode);
        if (mode == 1)
            for (int i = 0; i < ColorKeys.Length; ++i) view.Write(20 + 4 * i, (int)values[ColorKeys[i]]);
        Pulse();
        Thread.MemoryBarrier();
        view.Write(12, unchecked(sequence + 1));
    }
    internal void Pulse() { if (view != null) view.Write(Heartbeat, Environment.TickCount); }
    public void Dispose()
    {
        if (view != null) { view.Dispose(); view = null; }
        if (mapping != null) { mapping.Dispose(); mapping = null; }
    }
}
