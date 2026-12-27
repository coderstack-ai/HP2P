using System.Runtime.InteropServices;

namespace ClientAppChatWin;

internal sealed class WasapiLoopback : IDisposable
{
    private readonly object _gate = new();
    private readonly ManualResetEventSlim _ready = new(false);
    private Thread? _thread;
    private volatile bool _running;
    private string _renderId = "";
    private string? _error;
    private readonly List<short> _pending = new();
    private double _phase;

    public event Action<byte[]>? PcmReady;

    public void Start(string renderDeviceId)
    {
        Stop();
        _renderId = renderDeviceId ?? "";
        _error = null;
        _ready.Reset();
        _running = true;
        _thread = new Thread(CaptureLoop)
        {
            IsBackground = true,
            Name = "WasapiLoopback",
        };
        _thread.SetApartmentState(ApartmentState.MTA);
        _thread.Start();
        if (!_ready.Wait(3000))
        {
            Stop();
            throw new InvalidOperationException("无法打开电脑内录");
        }
        if (!string.IsNullOrEmpty(_error))
        {
            var error = _error;
            Stop();
            throw new InvalidOperationException(error);
        }
    }

    public void Dispose() => Stop();

    public void Stop()
    {
        _running = false;
        _thread?.Join(1000);
        _thread = null;
        lock (_gate)
        {
            _pending.Clear();
            _phase = 0;
        }
    }

    private void CaptureLoop()
    {
        IMMDeviceEnumerator? enumerator = null;
        IMMDevice? device = null;
        IAudioClient? client = null;
        IAudioCaptureClient? capture = null;
        var formatPtr = IntPtr.Zero;
        try
        {
            enumerator = (IMMDeviceEnumerator)new MMDeviceEnumerator();
            device = OpenRenderDevice(enumerator, _renderId);
            var iid = typeof(IAudioClient).GUID;
            Marshal.ThrowExceptionForHR(device.Activate(ref iid, 23, IntPtr.Zero, out var clientObj));
            client = (IAudioClient)clientObj;
            Marshal.ThrowExceptionForHR(client.GetMixFormat(out formatPtr));
            var format = ReadFormat(formatPtr);
            Marshal.ThrowExceptionForHR(client.Initialize(0, 0x00020000, 200000, 0, formatPtr, IntPtr.Zero));
            var captureId = typeof(IAudioCaptureClient).GUID;
            Marshal.ThrowExceptionForHR(client.GetService(ref captureId, out var captureObj));
            capture = (IAudioCaptureClient)captureObj;
            Marshal.ThrowExceptionForHR(client.Start());
            _ready.Set();
            while (_running)
            {
                Marshal.ThrowExceptionForHR(capture.GetNextPacketSize(out var packet));
                if (packet == 0)
                {
                    Thread.Sleep(8);
                    continue;
                }
                while (packet > 0 && _running)
                {
                    Marshal.ThrowExceptionForHR(capture.GetBuffer(out var data, out var frames, out var flags, out _, out _));
                    try
                    {
                        if (frames > 0)
                        {
                            AppendFrames(data, (int)frames, flags, format);
                        }
                    }
                    finally
                    {
                        capture.ReleaseBuffer(frames);
                    }
                    Marshal.ThrowExceptionForHR(capture.GetNextPacketSize(out packet));
                }
            }
            client.Stop();
        }
        catch (Exception)
        {
            _error = "无法打开电脑内录";
            _ready.Set();
        }
        finally
        {
            _ready.Set();
            if (formatPtr != IntPtr.Zero)
            {
                Marshal.FreeCoTaskMem(formatPtr);
            }
            Release(capture);
            Release(client);
            Release(device);
            Release(enumerator);
        }
    }

    private static IMMDevice OpenRenderDevice(IMMDeviceEnumerator enumerator, string winrtId)
    {
        if (string.IsNullOrEmpty(winrtId))
        {
            Marshal.ThrowExceptionForHR(enumerator.GetDefaultAudioEndpoint(0, 0, out var fallback));
            return fallback;
        }
        var token = ExtractMmDeviceId(winrtId);
        Marshal.ThrowExceptionForHR(enumerator.EnumAudioEndpoints(0, 1, out var collection));
        try
        {
            Marshal.ThrowExceptionForHR(collection.GetCount(out var count));
            for (uint i = 0; i < count; i++)
            {
                Marshal.ThrowExceptionForHR(collection.Item(i, out var candidate));
                Marshal.ThrowExceptionForHR(candidate.GetId(out var id));
                if (!string.IsNullOrEmpty(token) &&
                    (id.Equals(token, StringComparison.OrdinalIgnoreCase) ||
                     winrtId.Contains(id, StringComparison.OrdinalIgnoreCase)))
                {
                    return candidate;
                }
                Marshal.ReleaseComObject(candidate);
            }
        }
        finally
        {
            Marshal.ReleaseComObject(collection);
        }
        Marshal.ThrowExceptionForHR(enumerator.GetDefaultAudioEndpoint(0, 0, out var device));
        return device;
    }

    private static string ExtractMmDeviceId(string winrtId)
    {
        var start = winrtId.IndexOf("{0.0.", StringComparison.OrdinalIgnoreCase);
        if (start < 0)
        {
            return winrtId;
        }
        var guid = winrtId.IndexOf("}.{", start, StringComparison.Ordinal);
        if (guid < 0)
        {
            return winrtId.Substring(start);
        }
        var end = winrtId.IndexOf('}', guid + 2);
        return end > start ? winrtId.Substring(start, end - start + 1) : winrtId.Substring(start);
    }

    private void AppendFrames(IntPtr data, int frames, int flags, MixFormat format)
    {
        var silent = (flags & 0x2) != 0 || data == IntPtr.Zero;
        var ratio = format.SampleRate / (double)CallEngine.SampleRate;
        lock (_gate)
        {
            for (var i = 0; i < frames; i++)
            {
                short mono = 0;
                if (!silent)
                {
                    mono = ReadMono(data, i, format);
                }
                _phase += 1;
                if (_phase >= ratio)
                {
                    _phase -= ratio;
                    _pending.Add(mono);
                }
            }
            while (_pending.Count >= 320)
            {
                var pcm = new byte[640];
                for (var i = 0; i < 320; i++)
                {
                    var sample = _pending[i];
                    pcm[i * 2] = (byte)(sample & 0xff);
                    pcm[i * 2 + 1] = (byte)((sample >> 8) & 0xff);
                }
                _pending.RemoveRange(0, 320);
                PcmReady?.Invoke(pcm);
            }
        }
    }

    private static short ReadMono(IntPtr data, int frame, MixFormat format)
    {
        double sum = 0;
        for (var channel = 0; channel < format.Channels; channel++)
        {
            var index = frame * format.Channels + channel;
            if (format.Float)
            {
                sum += Marshal.PtrToStructure<float>(data + index * 4);
            }
            else if (format.Bits == 16)
            {
                sum += Marshal.ReadInt16(data, index * 2) / 32768.0;
            }
            else if (format.Bits == 32)
            {
                sum += Marshal.ReadInt32(data, index * 4) / 2147483648.0;
            }
        }
        var mono = sum / Math.Max(1, format.Channels);
        var scaled = (int)Math.Round(Math.Clamp(mono, -1, 1) * 32767);
        return (short)scaled;
    }

    private static MixFormat ReadFormat(IntPtr formatPtr)
    {
        var tag = (ushort)Marshal.ReadInt16(formatPtr, 0);
        var channels = (ushort)Marshal.ReadInt16(formatPtr, 2);
        var rate = (uint)Marshal.ReadInt32(formatPtr, 4);
        var bits = (ushort)Marshal.ReadInt16(formatPtr, 14);
        var extra = (ushort)Marshal.ReadInt16(formatPtr, 16);
        var ieee = tag == 3;
        if (tag == 0xFFFE && extra >= 22)
        {
            var sub = Marshal.PtrToStructure<Guid>(formatPtr + 24);
            ieee = sub == new Guid("00000003-0000-0010-8000-00aa00389b71");
        }
        return new MixFormat(channels, (int)rate, bits, ieee);
    }

    private static void Release(object? value)
    {
        if (value is not null && Marshal.IsComObject(value))
        {
            Marshal.ReleaseComObject(value);
        }
    }

    private readonly record struct MixFormat(int Channels, int SampleRate, int Bits, bool Float);

    [ComImport]
    [Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")]
    private class MMDeviceEnumerator
    {
    }

    [ComImport]
    [Guid("A95664D2-9614-4F35-A746-DE8DB63617E6")]
    [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IMMDeviceEnumerator
    {
        [PreserveSig] int EnumAudioEndpoints(int dataFlow, int stateMask, out IMMDeviceCollection devices);
        [PreserveSig] int GetDefaultAudioEndpoint(int dataFlow, int role, out IMMDevice device);
        [PreserveSig] int GetDevice([MarshalAs(UnmanagedType.LPWStr)] string id, out IMMDevice device);
        [PreserveSig] int RegisterEndpointNotificationCallback(IntPtr client);
        [PreserveSig] int UnregisterEndpointNotificationCallback(IntPtr client);
    }

    [ComImport]
    [Guid("0BD7A1BE-7A1A-44DB-8397-C0A113D5B710")]
    [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IMMDeviceCollection
    {
        [PreserveSig] int GetCount(out uint count);
        [PreserveSig] int Item(uint index, out IMMDevice device);
    }

    [ComImport]
    [Guid("D666063F-1587-4E43-81F1-B948E807363F")]
    [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IMMDevice
    {
        [PreserveSig] int Activate(ref Guid iid, int clsCtx, IntPtr activationParams, [MarshalAs(UnmanagedType.IUnknown)] out object iface);
        [PreserveSig] int OpenPropertyStore(int access, out IntPtr properties);
        [PreserveSig] int GetId([MarshalAs(UnmanagedType.LPWStr)] out string id);
        [PreserveSig] int GetState(out int state);
    }

    [ComImport]
    [Guid("1CB9AD4C-DBFA-4c32-B178-C2F568A703B2")]
    [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IAudioClient
    {
        [PreserveSig] int Initialize(int shareMode, int streamFlags, long bufferDuration, long periodicity, IntPtr format, IntPtr sessionGuid);
        [PreserveSig] int GetBufferSize(out uint frames);
        [PreserveSig] int GetStreamLatency(out long latency);
        [PreserveSig] int GetCurrentPadding(out uint padding);
        [PreserveSig] int IsFormatSupported(int shareMode, IntPtr format, out IntPtr closest);
        [PreserveSig] int GetMixFormat(out IntPtr format);
        [PreserveSig] int GetDevicePeriod(out long defaultPeriod, out long minimumPeriod);
        [PreserveSig] int Start();
        [PreserveSig] int Stop();
        [PreserveSig] int Reset();
        [PreserveSig] int SetEventHandle(IntPtr handle);
        [PreserveSig] int GetService(ref Guid iid, [MarshalAs(UnmanagedType.IUnknown)] out object service);
    }

    [ComImport]
    [Guid("C8ADBD64-E71E-48a0-A4DE-185C395CD317")]
    [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IAudioCaptureClient
    {
        [PreserveSig] int GetBuffer(out IntPtr data, out uint frames, out int flags, out ulong devicePosition, out ulong qpcPosition);
        [PreserveSig] int ReleaseBuffer(uint frames);
        [PreserveSig] int GetNextPacketSize(out uint frames);
    }
}
