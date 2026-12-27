using System.Runtime.InteropServices;
using Windows.Graphics.Capture;
using Windows.Graphics.DirectX;
using Windows.Graphics.DirectX.Direct3D11;
using Windows.Graphics.Imaging;

namespace ClientAppChatWin;

internal sealed class DesktopCapture : IDisposable
{
    private readonly int _monitorIndex;
    private IDirect3DDevice? _device;
    private Direct3D11CaptureFramePool? _pool;
    private GraphicsCaptureSession? _session;
    private GraphicsCaptureItem? _item;
    private IntPtr _nativeDevice;
    private IntPtr _nativeContext;
    private bool _busy;
    private bool _disposed;
    private long _lastMs;

    public DesktopCapture(int monitorIndex)
    {
        _monitorIndex = Math.Max(0, monitorIndex);
    }

    public event Action<SoftwareBitmap>? FrameArrived;

    public static IReadOnlyList<DesktopMonitor> ListMonitors() => DesktopMonitors.List();

    public void Start()
    {
        if (!GraphicsCaptureSession.IsSupported())
        {
            throw new InvalidOperationException("当前系统不支持桌面采集");
        }
        var monitors = DesktopMonitors.List();
        if (monitors.Count == 0)
        {
            throw new InvalidOperationException("未找到显示器");
        }
        var monitor = monitors[Math.Min(_monitorIndex, monitors.Count - 1)];
        _item = CaptureItemFactory.CreateForMonitor(monitor.Handle);
        _device = Direct3D11Helper.CreateDevice(out _nativeDevice, out _nativeContext);
        _pool = Direct3D11CaptureFramePool.CreateFreeThreaded(
            _device, DirectXPixelFormat.B8G8R8A8UIntNormalized, 2, _item.Size);
        _pool.FrameArrived += OnFrameArrived;
        _session = _pool.CreateCaptureSession(_item);
        _session.IsCursorCaptureEnabled = true;
        _session.StartCapture();
    }

    public void Dispose()
    {
        if (_disposed)
        {
            return;
        }
        _disposed = true;
        if (_pool is not null)
        {
            _pool.FrameArrived -= OnFrameArrived;
        }
        _session?.Dispose();
        _pool?.Dispose();
        _device?.Dispose();
        _session = null;
        _pool = null;
        _device = null;
        _item = null;
        Direct3D11Helper.Release(ref _nativeContext);
        Direct3D11Helper.Release(ref _nativeDevice);
    }

    private async void OnFrameArrived(Direct3D11CaptureFramePool sender, object args)
    {
        if (_disposed || _busy)
        {
            return;
        }
        var now = Environment.TickCount64;
        if (now - _lastMs < 80)
        {
            using var dropped = sender.TryGetNextFrame();
            return;
        }
        using var frame = sender.TryGetNextFrame();
        if (frame is null)
        {
            return;
        }
        _busy = true;
        _lastMs = now;
        try
        {
            using var bitmap = await SoftwareBitmap.CreateCopyFromSurfaceAsync(frame.Surface, BitmapAlphaMode.Ignore);
            if (!_disposed)
            {
                FrameArrived?.Invoke(bitmap);
            }
        }
        catch (Exception)
        {
        }
        finally
        {
            _busy = false;
        }
    }
}

internal static class CaptureItemFactory
{
    private static readonly Guid ItemGuid = new("79C3F95B-31F7-4EC2-A464-632EF5D30760");

    public static GraphicsCaptureItem CreateForMonitor(IntPtr monitor)
    {
        const string className = "Windows.Graphics.Capture.GraphicsCaptureItem";
        Marshal.ThrowExceptionForHR(WindowsCreateString(className, className.Length, out var hstring));
        try
        {
            var iid = typeof(IGraphicsCaptureItemInterop).GUID;
            Marshal.ThrowExceptionForHR(RoGetActivationFactory(hstring, ref iid, out var factoryPtr));
            try
            {
                var factory = (IGraphicsCaptureItemInterop)Marshal.GetObjectForIUnknown(factoryPtr);
                var itemIid = ItemGuid;
                var itemPtr = factory.CreateForMonitor(monitor, ref itemIid);
                try
                {
                    return WinRT.MarshalInspectable<GraphicsCaptureItem>.FromAbi(itemPtr);
                }
                finally
                {
                    Marshal.Release(itemPtr);
                }
            }
            finally
            {
                Marshal.Release(factoryPtr);
            }
        }
        finally
        {
            WindowsDeleteString(hstring);
        }
    }

    [ComImport]
    [Guid("3628E81B-3CAC-4C60-B7F4-23CE0E0C3356")]
    [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IGraphicsCaptureItemInterop
    {
        IntPtr CreateForWindow(IntPtr window, ref Guid iid);
        IntPtr CreateForMonitor(IntPtr monitor, ref Guid iid);
    }

    [DllImport("combase.dll", CharSet = CharSet.Unicode)]
    private static extern int WindowsCreateString(string source, int length, out IntPtr hstring);

    [DllImport("combase.dll")]
    private static extern int WindowsDeleteString(IntPtr hstring);

    [DllImport("combase.dll")]
    private static extern int RoGetActivationFactory(IntPtr activatableClassId, ref Guid iid, out IntPtr factory);
}

internal static class Direct3D11Helper
{
    private static readonly Guid DxgiDeviceGuid = new("54ec77fa-1377-44e6-8c32-88fd5f44c84c");

    public static IDirect3DDevice CreateDevice(out IntPtr nativeDevice, out IntPtr nativeContext)
    {
        var hr = D3D11CreateDevice(IntPtr.Zero, 1, IntPtr.Zero, 0x20, IntPtr.Zero, 0, 7,
            out nativeDevice, out _, out nativeContext);
        if (hr < 0 || nativeDevice == IntPtr.Zero)
        {
            hr = D3D11CreateDevice(IntPtr.Zero, 5, IntPtr.Zero, 0x20, IntPtr.Zero, 0, 7,
                out nativeDevice, out _, out nativeContext);
        }
        Marshal.ThrowExceptionForHR(hr);
        var dxgiGuid = DxgiDeviceGuid;
        Marshal.ThrowExceptionForHR(Marshal.QueryInterface(nativeDevice, in dxgiGuid, out var dxgi));
        try
        {
            hr = CreateDirect3D11DeviceFromDXGIDevice(dxgi, out var inspectable);
            Marshal.ThrowExceptionForHR(hr);
            try
            {
                return WinRT.MarshalInterface<IDirect3DDevice>.FromAbi(inspectable);
            }
            finally
            {
                Marshal.Release(inspectable);
            }
        }
        finally
        {
            Marshal.Release(dxgi);
        }
    }

    public static void Release(ref IntPtr value)
    {
        if (value != IntPtr.Zero)
        {
            Marshal.Release(value);
            value = IntPtr.Zero;
        }
    }

    [DllImport("d3d11.dll")]
    private static extern int D3D11CreateDevice(
        IntPtr adapter, int driverType, IntPtr software, uint flags, IntPtr featureLevels,
        uint featureLevelCount, uint sdkVersion, out IntPtr device, out int featureLevel, out IntPtr context);

    [DllImport("d3d11.dll")]
    private static extern int CreateDirect3D11DeviceFromDXGIDevice(IntPtr dxgiDevice, out IntPtr graphicsDevice);
}
