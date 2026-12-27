using System.Runtime.InteropServices;
using Windows.Devices.Enumeration;
using Windows.Graphics.Imaging;
using Windows.Media;
using Windows.Media.Audio;
using Windows.Media.Capture;
using Windows.Media.Capture.Frames;
using Windows.Media.MediaProperties;
using Windows.Media.Render;
using Windows.Storage.Streams;

namespace ClientAppChatWin;

internal sealed class CallEngine : IDisposable
{
    public const int SampleRate = 16000;
    public const int AudioKind = 1;
    public const int VideoKind = 2;

    private readonly string _peerId;
    private readonly bool _video;
    private readonly string _audioIn;
    private readonly string _audioOut;
    private readonly string _videoIn;
    private readonly object _gate = new();
    private readonly Queue<byte> _play = new();
    private AudioGraph? _graph;
    private AudioFrameOutputNode? _micOut;
    private AudioFrameInputNode? _playIn;
    private MediaCapture? _capture;
    private MediaFrameReader? _reader;
    private WasapiLoopback? _loopback;
    private DesktopCapture? _desktop;
    private bool _started;
    private bool _disposed;
    private bool _encoding;
    private long _lastVideoMs;
    private long _lastQuantumMs;
    private const int MaxPlayBytes = SampleRate * 2 / 5;

    public CallEngine(string peerId, bool video, string audioIn, string audioOut, string videoIn)
    {
        _peerId = peerId;
        _video = video;
        _audioIn = audioIn ?? "";
        _audioOut = audioOut ?? "";
        _videoIn = videoIn ?? "";
    }

    public event Action<byte[]>? LocalJpeg;

    public async Task StartAsync()
    {
        if (_started || _disposed)
        {
            return;
        }
        _started = true;
        await StartAudioAsync();
        if (_video)
        {
            await StartVideoAsync();
        }
    }

    public void PushRemoteAudio(byte[] pcm)
    {
        if (pcm.Length == 0)
        {
            return;
        }
        lock (_gate)
        {
            foreach (var value in pcm)
            {
                _play.Enqueue(value);
            }
            while (_play.Count > MaxPlayBytes)
            {
                _play.Dequeue();
            }
        }
    }

    public async Task StopAsync()
    {
        Dispose();
        await Task.CompletedTask;
    }

    public void Dispose()
    {
        if (_disposed)
        {
            return;
        }
        _disposed = true;
        if (_reader is not null)
        {
            _reader.FrameArrived -= OnFrameArrived;
            try
            {
                _ = _reader.StopAsync();
            }
            catch (Exception)
            {
            }
            _reader.Dispose();
            _reader = null;
        }
        _capture?.Dispose();
        _capture = null;
        if (_loopback is not null)
        {
            _loopback.PcmReady -= OnLoopbackPcm;
            _loopback.Dispose();
            _loopback = null;
        }
        if (_desktop is not null)
        {
            _desktop.FrameArrived -= OnDesktopFrame;
            _desktop.Dispose();
            _desktop = null;
        }
        if (_graph is not null)
        {
            _graph.QuantumStarted -= OnQuantumStarted;
            _graph.Stop();
            _graph.Dispose();
            _graph = null;
        }
        _micOut = null;
        _playIn = null;
        lock (_gate)
        {
            _play.Clear();
        }
    }

    private async Task StartAudioAsync()
    {
        var pcm = AudioEncodingProperties.CreatePcm(SampleRate, 1, 16);
        var settings = new AudioGraphSettings(AudioRenderCategory.Communications)
        {
            QuantumSizeSelectionMode = QuantumSizeSelectionMode.LowestLatency,
            EncodingProperties = pcm,
        };
        var render = await CallDevices.FindDeviceAsync(DeviceClass.AudioRender, _audioOut);
        if (render is not null)
        {
            settings.PrimaryRenderDevice = render;
        }
        var created = await AudioGraph.CreateAsync(settings);
        if (created.Status != AudioGraphCreationStatus.Success || created.Graph is null)
        {
            throw new InvalidOperationException("无法打开音频设备");
        }
        _graph = created.Graph;
        var output = await _graph.CreateDeviceOutputNodeAsync();
        if (output.Status != AudioDeviceNodeCreationStatus.Success || output.DeviceOutputNode is null)
        {
            throw new InvalidOperationException("无法打开扬声器");
        }
        _playIn = _graph.CreateFrameInputNode(pcm);
        _playIn.AddOutgoingConnection(output.DeviceOutputNode);
        if (_audioIn.StartsWith(CallDevices.LoopbackPrefix, StringComparison.Ordinal))
        {
            _loopback = new WasapiLoopback();
            _loopback.PcmReady += OnLoopbackPcm;
            _loopback.Start(_audioIn.Substring(CallDevices.LoopbackPrefix.Length));
        }
        else
        {
            var capture = await CallDevices.FindDeviceAsync(DeviceClass.AudioCapture, _audioIn);
            CreateAudioDeviceInputNodeResult input;
            if (capture is not null)
            {
                input = await _graph.CreateDeviceInputNodeAsync(MediaCategory.Communications, pcm, capture);
            }
            else
            {
                input = await _graph.CreateDeviceInputNodeAsync(MediaCategory.Communications, pcm);
            }
            if (input.Status != AudioDeviceNodeCreationStatus.Success || input.DeviceInputNode is null)
            {
                input = await _graph.CreateDeviceInputNodeAsync(MediaCategory.Communications);
            }
            if (input.Status != AudioDeviceNodeCreationStatus.Success || input.DeviceInputNode is null)
            {
                throw new InvalidOperationException("无法打开麦克风");
            }
            _micOut = _graph.CreateFrameOutputNode(pcm);
            input.DeviceInputNode.AddOutgoingConnection(_micOut);
        }
        _graph.QuantumStarted += OnQuantumStarted;
        _graph.Start();
    }

    private async Task StartVideoAsync()
    {
        if (_videoIn.StartsWith(CallDevices.DesktopPrefix, StringComparison.Ordinal))
        {
            var indexText = _videoIn.Substring(CallDevices.DesktopPrefix.Length);
            _ = int.TryParse(indexText, out var index);
            _desktop = new DesktopCapture(index);
            _desktop.FrameArrived += OnDesktopFrame;
            _desktop.Start();
            return;
        }
        _capture = new MediaCapture();
        var settings = new MediaCaptureInitializationSettings
        {
            StreamingCaptureMode = StreamingCaptureMode.Video,
            MemoryPreference = MediaCaptureMemoryPreference.Cpu,
            SharingMode = MediaCaptureSharingMode.SharedReadOnly,
        };
        if (!string.IsNullOrEmpty(_videoIn))
        {
            settings.VideoDeviceId = _videoIn;
        }
        await _capture.InitializeAsync(settings);
        var source = _capture.FrameSources.Values.FirstOrDefault(item =>
            item.Info.SourceKind == MediaFrameSourceKind.Color);
        if (source is null)
        {
            throw new InvalidOperationException("未找到摄像头");
        }
        _reader = await _capture.CreateFrameReaderAsync(source, MediaEncodingSubtypes.Bgra8);
        _reader.FrameArrived += OnFrameArrived;
        var status = await _reader.StartAsync();
        if (status != MediaFrameReaderStartStatus.Success)
        {
            throw new InvalidOperationException("无法读取摄像头画面");
        }
    }

    private void OnQuantumStarted(AudioGraph sender, object args)
    {
        if (_disposed || _micOut is null || _playIn is null)
        {
            return;
        }
        try
        {
            var samples = SampleRate / 50;
            if (_micOut is not null)
            {
                using var frame = _micOut.GetFrame();
                var pcm = ReadPcm(frame);
                if (pcm.Length > 0)
                {
                    ChatCore.SendStream(_peerId, AudioKind, pcm);
                }
                if (pcm.Length >= 2)
                {
                    samples = pcm.Length / 2;
                }
            }
            else
            {
                var now = Environment.TickCount64;
                var elapsed = _lastQuantumMs == 0 ? 20 : (int)Math.Clamp(now - _lastQuantumMs, 5, 40);
                _lastQuantumMs = now;
                samples = Math.Max(80, SampleRate * elapsed / 1000);
            }
            _playIn.AddFrame(CreatePlayFrame(samples));
        }
        catch (Exception)
        {
        }
    }

    private AudioFrame CreatePlayFrame(int samples)
    {
        var bytes = samples * 2;
        var frame = new AudioFrame((uint)bytes);
        using var buffer = frame.LockBuffer(AudioBufferAccessMode.Write);
        using var reference = buffer.CreateReference();
        unsafe
        {
            ((IMemoryBufferByteAccess)reference).GetBuffer(out var data, out var capacity);
            var count = (int)Math.Min(capacity, (uint)bytes);
            lock (_gate)
            {
                for (var i = 0; i < count; i++)
                {
                    data[i] = _play.Count > 0 ? _play.Dequeue() : (byte)0;
                }
            }
        }
        return frame;
    }

    private static byte[] ReadPcm(AudioFrame frame)
    {
        using var buffer = frame.LockBuffer(AudioBufferAccessMode.Read);
        using var reference = buffer.CreateReference();
        unsafe
        {
            ((IMemoryBufferByteAccess)reference).GetBuffer(out var data, out var capacity);
            if (capacity == 0)
            {
                return Array.Empty<byte>();
            }
            var copy = new byte[capacity];
            Marshal.Copy((IntPtr)data, copy, 0, (int)capacity);
            return copy;
        }
    }

    private void OnLoopbackPcm(byte[] pcm)
    {
        if (_disposed || pcm.Length == 0)
        {
            return;
        }
        ChatCore.SendStream(_peerId, AudioKind, pcm);
    }

    private void OnDesktopFrame(SoftwareBitmap bitmap)
    {
        if (_disposed || _encoding)
        {
            return;
        }
        _encoding = true;
        var copy = SoftwareBitmap.Copy(bitmap);
        _ = EncodeOwnedAsync(copy);
    }

    private async Task EncodeOwnedAsync(SoftwareBitmap bitmap)
    {
        try
        {
            await EncodeAndSendAsync(bitmap);
        }
        finally
        {
            bitmap.Dispose();
            _encoding = false;
        }
    }

    private async void OnFrameArrived(MediaFrameReader sender, MediaFrameArrivedEventArgs args)
    {
        if (_disposed || _encoding)
        {
            return;
        }
        var now = Environment.TickCount64;
        if (now - _lastVideoMs < 80)
        {
            return;
        }
        using var frame = sender.TryAcquireLatestFrame();
        var bitmap = frame?.VideoMediaFrame?.SoftwareBitmap;
        if (bitmap is null)
        {
            return;
        }
        _encoding = true;
        _lastVideoMs = now;
        try
        {
            await EncodeAndSendAsync(bitmap);
        }
        finally
        {
            _encoding = false;
        }
    }

    private async Task EncodeAndSendAsync(SoftwareBitmap bitmap)
    {
        try
        {
            using var converted = SoftwareBitmap.Convert(bitmap, BitmapPixelFormat.Bgra8, BitmapAlphaMode.Ignore);
            var jpeg = await EncodeJpegAsync(converted);
            if (jpeg.Length == 0 || _disposed)
            {
                return;
            }
            ChatCore.SendStream(_peerId, VideoKind, jpeg);
            LocalJpeg?.Invoke(jpeg);
        }
        catch (Exception)
        {
        }
    }

    private static async Task<byte[]> EncodeJpegAsync(SoftwareBitmap bitmap)
    {
        using var stream = new InMemoryRandomAccessStream();
        var encoder = await BitmapEncoder.CreateAsync(BitmapEncoder.JpegEncoderId, stream);
        encoder.SetSoftwareBitmap(bitmap);
        if (bitmap.PixelWidth > 640)
        {
            encoder.BitmapTransform.ScaledWidth = 640;
            encoder.BitmapTransform.ScaledHeight = (uint)Math.Max(1, bitmap.PixelHeight * 640 / bitmap.PixelWidth);
            encoder.BitmapTransform.InterpolationMode = BitmapInterpolationMode.Linear;
        }
        encoder.IsThumbnailGenerated = false;
        var quality = new BitmapPropertySet
        {
            { "ImageQuality", new BitmapTypedValue(0.55, Windows.Foundation.PropertyType.Single) },
        };
        try
        {
            await encoder.BitmapProperties.SetPropertiesAsync(quality);
        }
        catch (Exception)
        {
        }
        await encoder.FlushAsync();
        stream.Seek(0);
        var bytes = new byte[stream.Size];
        using var reader = new DataReader(stream);
        await reader.LoadAsync((uint)stream.Size);
        reader.ReadBytes(bytes);
        return bytes;
    }

    [ComImport]
    [Guid("5B0D3235-4DBA-4D44-865E-8F1D0E4FD04D")]
    [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private unsafe interface IMemoryBufferByteAccess
    {
        void GetBuffer(out byte* buffer, out uint capacity);
    }
}
