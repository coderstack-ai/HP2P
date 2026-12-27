using System.Runtime.InteropServices;
using Windows.Devices.Enumeration;

namespace ClientAppChatWin;

public sealed class CallDeviceItem
{
    public required string Id { get; init; }
    public required string Title { get; init; }
}

internal static class CallDevices
{
    public const string LoopbackPrefix = "loopback:";
    public const string DesktopPrefix = "desktop:";
    public const string AudioInKey = "call_audio_in";
    public const string AudioOutKey = "call_audio_out";
    public const string VideoInKey = "call_video_in";

    public static async Task<IReadOnlyList<CallDeviceItem>> ListAudioInputsAsync()
    {
        var items = new List<CallDeviceItem>
        {
            new() { Id = "", Title = "系统默认麦克风" },
        };
        foreach (var device in await FindAsync(DeviceClass.AudioCapture))
        {
            items.Add(new CallDeviceItem { Id = device.Id, Title = device.Name });
        }
        foreach (var device in await FindAsync(DeviceClass.AudioRender))
        {
            items.Add(new CallDeviceItem
            {
                Id = LoopbackPrefix + device.Id,
                Title = "内录：" + device.Name,
            });
        }
        return items;
    }

    public static async Task<IReadOnlyList<CallDeviceItem>> ListAudioOutputsAsync()
    {
        var items = new List<CallDeviceItem>
        {
            new() { Id = "", Title = "系统默认扬声器" },
        };
        foreach (var device in await FindAsync(DeviceClass.AudioRender))
        {
            items.Add(new CallDeviceItem { Id = device.Id, Title = device.Name });
        }
        return items;
    }

    public static async Task<IReadOnlyList<CallDeviceItem>> ListVideoInputsAsync()
    {
        var items = new List<CallDeviceItem>
        {
            new() { Id = "", Title = "系统默认摄像头" },
        };
        foreach (var device in await FindAsync(DeviceClass.VideoCapture))
        {
            items.Add(new CallDeviceItem { Id = device.Id, Title = device.Name });
        }
        var monitors = DesktopCapture.ListMonitors();
        for (var i = 0; i < monitors.Count; i++)
        {
            var title = monitors.Count == 1 ? "桌面" : (monitors[i].Primary ? "桌面（主屏）" : "桌面 " + (i + 1));
            items.Add(new CallDeviceItem { Id = DesktopPrefix + i, Title = title });
        }
        if (monitors.Count == 0)
        {
            items.Add(new CallDeviceItem { Id = DesktopPrefix + "0", Title = "桌面" });
        }
        return items;
    }

    public static async Task<DeviceInformation?> FindDeviceAsync(DeviceClass deviceClass, string id)
    {
        if (string.IsNullOrEmpty(id))
        {
            return null;
        }
        foreach (var device in await FindAsync(deviceClass))
        {
            if (device.Id == id)
            {
                return device;
            }
        }
        return null;
    }

    public static string ReadSetting(string key)
    {
        try
        {
            return ChatCore.GetAccountSetting(key);
        }
        catch (Exception)
        {
            return "";
        }
    }

    private static async Task<IReadOnlyList<DeviceInformation>> FindAsync(DeviceClass deviceClass)
    {
        try
        {
            var devices = await DeviceInformation.FindAllAsync(deviceClass);
            return devices.Where(item => !string.IsNullOrWhiteSpace(item.Name)).ToList();
        }
        catch (Exception)
        {
            return Array.Empty<DeviceInformation>();
        }
    }
}

internal sealed class DesktopMonitor
{
    public required IntPtr Handle { get; init; }
    public required bool Primary { get; init; }
}

internal static class DesktopMonitors
{
    public static List<DesktopMonitor> List()
    {
        var monitors = new List<DesktopMonitor>();
        EnumDisplayMonitors(IntPtr.Zero, IntPtr.Zero, (monitor, _, _, _) =>
        {
            var info = new MonitorInfo { Size = Marshal.SizeOf<MonitorInfo>() };
            if (GetMonitorInfo(monitor, ref info))
            {
                monitors.Add(new DesktopMonitor
                {
                    Handle = monitor,
                    Primary = (info.Flags & 1) != 0,
                });
            }
            return true;
        }, IntPtr.Zero);
        return monitors.OrderByDescending(item => item.Primary).ToList();
    }

    private delegate bool EnumMonitorsProc(IntPtr monitor, IntPtr hdc, IntPtr rect, IntPtr data);

    [DllImport("user32.dll")]
    private static extern bool EnumDisplayMonitors(IntPtr hdc, IntPtr clip, EnumMonitorsProc callback, IntPtr data);

    [DllImport("user32.dll")]
    private static extern bool GetMonitorInfo(IntPtr monitor, ref MonitorInfo info);

    [StructLayout(LayoutKind.Sequential)]
    private struct MonitorInfo
    {
        public int Size;
        public Rect Monitor;
        public Rect Work;
        public uint Flags;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Rect
    {
        public int Left;
        public int Top;
        public int Right;
        public int Bottom;
    }
}
