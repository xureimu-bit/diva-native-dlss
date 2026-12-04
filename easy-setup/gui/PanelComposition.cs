using System;
using System.Runtime.InteropServices;

internal sealed class PanelComposition : IDisposable
{
    [ComImport, Guid("C37EA93A-E7AA-450D-B16F-9746CB0407F3"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface ICompositionDevice
    {
        void Commit();
        void WaitForCommitCompletion();
        void GetFrameStatistics(IntPtr statistics);
        void CreateTargetForHwnd(IntPtr window, [MarshalAs(UnmanagedType.Bool)] bool topmost, out ICompositionTarget target);
        void CreateVisual([MarshalAs(UnmanagedType.IUnknown)] out object visual);
    }

    [ComImport, Guid("EACDD04C-117E-4E17-88F4-D1B12B0E3D89"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface ICompositionTarget
    {
        void SetRoot([MarshalAs(UnmanagedType.IUnknown)] object visual);
    }

    [DllImport("dcomp.dll", PreserveSig = false)]
    private static extern void DCompositionCreateDevice(IntPtr dxgiDevice, ref Guid iid, out ICompositionDevice device);

    private ICompositionDevice device;
    private ICompositionTarget target;
    public object Visual { get; private set; }

    public PanelComposition(IntPtr window)
    {
        try
        {
            var iid = typeof(ICompositionDevice).GUID;
            DCompositionCreateDevice(IntPtr.Zero, ref iid, out device);
            device.CreateTargetForHwnd(window, true, out target);
            object visual;
            device.CreateVisual(out visual);
            Visual = visual;
            target.SetRoot(Visual);
        }
        catch
        {
            Dispose();
            throw;
        }
    }

    public void Commit() { device.Commit(); }

    public void Dispose()
    {
        if (target != null) { Marshal.ReleaseComObject(target); target = null; }
        if (Visual != null) { Marshal.ReleaseComObject(Visual); Visual = null; }
        if (device != null) { Marshal.ReleaseComObject(device); device = null; }
    }
}
