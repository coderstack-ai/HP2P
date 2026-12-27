using System.Runtime.InteropServices;
using System.Text;

namespace ClientAppChatWin;

public sealed class ChatFriend
{
    public required string FriendId { get; init; }
    public required string Name { get; init; }
    public required string DisplayName { get; init; }
}

public sealed class ChatLanUser
{
    public required string ClientId { get; init; }
    public required string DisplayName { get; init; }
    public required string LanIpv4 { get; init; }
    public int LanPort { get; init; }
}

public sealed class ChatLanAdapter
{
    public required string Name { get; init; }
    public required string Ipv4 { get; init; }

    public string Title => string.IsNullOrEmpty(Name) ? Ipv4 : Name + "  " + Ipv4;
}

public sealed class ChatConversation
{
    public long SessionId { get; init; }
    public required string Obj { get; init; }
    public required string Title { get; init; }
    public required string LastMessage { get; init; }
    public long UpdatedAtMs { get; init; }
}

public sealed class ChatMessage
{
    public required string Obj { get; init; }
    public required string SenderId { get; init; }
    public required string Body { get; init; }
    public long SentAtMs { get; init; }
    public int Status { get; init; }
    public required string Via { get; init; }
}

public sealed class ChatGroup
{
    public required string GroupId { get; init; }
    public required string Title { get; init; }
    public required string Members { get; init; }
}

public sealed class ChatServer
{
    public required string ConnectHost { get; init; }
    public required string ServerName { get; init; }

    public string Display =>
        string.Equals(ConnectHost, ServerName, StringComparison.Ordinal)
            ? ServerName
            : ConnectHost + "@" + ServerName;
}

public static class ChatCore
{
    private const int FriendStride = 16 + 128 + 128;
    private const int LanUserStride = 16 + 128 + 64 + 2;
    private const int LanAdapterStride = 128 + 64;
    private const int ConversationStride = 8 + 32 + 128 + 256 + 8;
    private const int ServerStride = 256 + 256;
    private const int UsernameStride = 16;
    private const int MessageStride = 32 + 16 + 2048 + 8 + 4 + 8;
    private const int GroupStride = 32 + 128 + 512;

    public static void Init()
    {
        if (Native.ChatCoreInit() != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static void Shutdown() => Native.ChatCoreShutdown();

    public static IReadOnlyList<ChatServer> GetServers()
    {
        if (Native.ChatCoreGetServers(IntPtr.Zero, 0, out var total) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
        if (total <= 0)
        {
            return Array.Empty<ChatServer>();
        }

        var buffer = new byte[ServerStride * total];
        var handle = GCHandle.Alloc(buffer, GCHandleType.Pinned);
        try
        {
            var allocated = total;
            if (Native.ChatCoreGetServers(handle.AddrOfPinnedObject(), allocated, out total) != 0)
            {
                throw new InvalidOperationException(LastError());
            }
            var count = Math.Min(total, allocated);
            var result = new List<ChatServer>(count);
            for (var i = 0; i < count; i++)
            {
                var offset = i * ServerStride;
                result.Add(new ChatServer
                {
                    ConnectHost = Decode(buffer, offset, 256),
                    ServerName = Decode(buffer, offset + 256, 256),
                });
            }
            return result;
        }
        finally
        {
            handle.Free();
        }
    }

    public static IReadOnlyList<string> GetUsernames()
    {
        if (Native.ChatCoreGetUsernames(IntPtr.Zero, 0, out var total) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
        if (total <= 0)
        {
            return Array.Empty<string>();
        }

        var buffer = new byte[UsernameStride * total];
        var handle = GCHandle.Alloc(buffer, GCHandleType.Pinned);
        try
        {
            var allocated = total;
            if (Native.ChatCoreGetUsernames(handle.AddrOfPinnedObject(), allocated, out total) != 0)
            {
                throw new InvalidOperationException(LastError());
            }
            var count = Math.Min(total, allocated);
            var result = new List<string>(count);
            for (var i = 0; i < count; i++)
            {
                result.Add(Decode(buffer, i * UsernameStride, 16));
            }
            return result;
        }
        finally
        {
            handle.Free();
        }
    }

    public static string GetAccountName()
    {
        var buffer = new byte[128];
        if (Native.ChatCoreGetAccountName(buffer, buffer.Length) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
        var length = Array.IndexOf(buffer, (byte)0);
        if (length < 0)
        {
            length = buffer.Length;
        }
        return Encoding.UTF8.GetString(buffer, 0, length);
    }

    public static void SetAccountName(string accountName)
    {
        if (Native.ChatCoreSetAccountName(accountName) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static string GetAccountSetting(string key)
    {
        var buffer = new byte[1024];
        if (Native.ChatCoreGetAccountSetting(key, buffer, buffer.Length) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
        var length = Array.IndexOf(buffer, (byte)0);
        if (length < 0)
        {
            length = buffer.Length;
        }
        return Encoding.UTF8.GetString(buffer, 0, length);
    }

    public static void SetAccountSetting(string key, string value)
    {
        if (Native.ChatCoreSetAccountSetting(key, value) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static void Login(string connectHost, string serverName, string clientId, string displayName)
    {
        if (Native.ChatCoreLogin(connectHost, serverName, clientId, displayName) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static void AddFriend(string friendId, string remark)
    {
        if (Native.ChatCoreAddFriend(friendId, remark) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static void DeleteFriend(string friendId)
    {
        if (Native.ChatCoreDeleteFriend(friendId) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static IReadOnlyList<ChatFriend> GetFriends()
    {
        if (Native.ChatCoreGetFriends(IntPtr.Zero, 0, out var total) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
        if (total <= 0)
        {
            return Array.Empty<ChatFriend>();
        }

        var buffer = new byte[FriendStride * total];
        var handle = GCHandle.Alloc(buffer, GCHandleType.Pinned);
        try
        {
            var allocated = total;
            if (Native.ChatCoreGetFriends(handle.AddrOfPinnedObject(), allocated, out total) != 0)
            {
                throw new InvalidOperationException(LastError());
            }
            var count = Math.Min(total, allocated);
            var result = new List<ChatFriend>(count);
            for (var i = 0; i < count; i++)
            {
                var offset = i * FriendStride;
                result.Add(new ChatFriend
                {
                    FriendId = Decode(buffer, offset, 16),
                    Name = Decode(buffer, offset + 16, 128),
                    DisplayName = Decode(buffer, offset + 144, 128),
                });
            }
            return result;
        }
        finally
        {
            handle.Free();
        }
    }

    public static IReadOnlyList<ChatLanUser> GetLanUsers()
    {
        if (Native.ChatCoreGetLanUsers(IntPtr.Zero, 0, out var total) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
        if (total <= 0)
        {
            return Array.Empty<ChatLanUser>();
        }

        var buffer = new byte[LanUserStride * total];
        var handle = GCHandle.Alloc(buffer, GCHandleType.Pinned);
        try
        {
            var allocated = total;
            if (Native.ChatCoreGetLanUsers(handle.AddrOfPinnedObject(), allocated, out total) != 0)
            {
                throw new InvalidOperationException(LastError());
            }
            var count = Math.Min(total, allocated);
            var result = new List<ChatLanUser>(count);
            for (var i = 0; i < count; i++)
            {
                var offset = i * LanUserStride;
                result.Add(new ChatLanUser
                {
                    ClientId = Decode(buffer, offset, 16),
                    DisplayName = Decode(buffer, offset + 16, 128),
                    LanIpv4 = Decode(buffer, offset + 144, 64),
                    LanPort = BitConverter.ToUInt16(buffer, offset + 208),
                });
            }
            return result;
        }
        finally
        {
            handle.Free();
        }
    }

    public static IReadOnlyList<ChatLanAdapter> GetLanAdapters()
    {
        if (Native.ChatCoreGetLanAdapters(IntPtr.Zero, 0, out var total) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
        if (total <= 0)
        {
            return Array.Empty<ChatLanAdapter>();
        }

        var buffer = new byte[LanAdapterStride * total];
        var handle = GCHandle.Alloc(buffer, GCHandleType.Pinned);
        try
        {
            var allocated = total;
            if (Native.ChatCoreGetLanAdapters(handle.AddrOfPinnedObject(), allocated, out total) != 0)
            {
                throw new InvalidOperationException(LastError());
            }
            var count = Math.Min(total, allocated);
            var result = new List<ChatLanAdapter>(count);
            for (var i = 0; i < count; i++)
            {
                var offset = i * LanAdapterStride;
                result.Add(new ChatLanAdapter
                {
                    Name = Decode(buffer, offset, 128),
                    Ipv4 = Decode(buffer, offset + 128, 64),
                });
            }
            return result;
        }
        finally
        {
            handle.Free();
        }
    }

    public static void SetLanAdapter(string ipv4)
    {
        if (Native.ChatCoreSetLanAdapter(ipv4) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static IReadOnlyList<ChatConversation> GetSessions()
    {
        if (Native.ChatCoreGetSessions(IntPtr.Zero, 0, out var total) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
        if (total <= 0)
        {
            return Array.Empty<ChatConversation>();
        }

        var buffer = new byte[ConversationStride * total];
        var handle = GCHandle.Alloc(buffer, GCHandleType.Pinned);
        try
        {
            var allocated = total;
            if (Native.ChatCoreGetSessions(handle.AddrOfPinnedObject(), allocated, out total) != 0)
            {
                throw new InvalidOperationException(LastError());
            }
            var count = Math.Min(total, allocated);
            var result = new List<ChatConversation>(count);
            for (var i = 0; i < count; i++)
            {
                var offset = i * ConversationStride;
                result.Add(new ChatConversation
                {
                    SessionId = BitConverter.ToInt64(buffer, offset),
                    Obj = Decode(buffer, offset + 8, 32),
                    Title = Decode(buffer, offset + 40, 128),
                    LastMessage = Decode(buffer, offset + 168, 256),
                    UpdatedAtMs = BitConverter.ToInt64(buffer, offset + 424),
                });
            }
            return result;
        }
        finally
        {
            handle.Free();
        }
    }

    public static string EnsureSession(string obj)
    {
        var buffer = new byte[32];
        if (Native.ChatCoreEnsureSession(obj, buffer, buffer.Length) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
        var length = Array.IndexOf(buffer, (byte)0);
        if (length < 0)
        {
            length = buffer.Length;
        }
        return Encoding.UTF8.GetString(buffer, 0, length);
    }

    public static void SendMessage(string sessionId, string body)
    {
        if (Native.ChatCoreSendMessage(sessionId, body) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static void SendFile(string sessionId, string filePath)
    {
        if (Native.ChatCoreSendFile(sessionId, filePath) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static void SendBytes(string sessionId, byte[] data)
    {
        if (Native.ChatCoreSendBytes(sessionId, data, data.Length) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static IReadOnlyList<ChatMessage> GetMessages(string sessionId)
    {
        if (Native.ChatCoreGetMessages(sessionId, IntPtr.Zero, 0, out var total) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
        if (total <= 0)
        {
            return Array.Empty<ChatMessage>();
        }

        var buffer = new byte[MessageStride * total];
        var handle = GCHandle.Alloc(buffer, GCHandleType.Pinned);
        try
        {
            var allocated = total;
            if (Native.ChatCoreGetMessages(sessionId, handle.AddrOfPinnedObject(), allocated, out total) != 0)
            {
                throw new InvalidOperationException(LastError());
            }
            var count = Math.Min(total, allocated);
            var result = new List<ChatMessage>(count);
            for (var i = 0; i < count; i++)
            {
                var offset = i * MessageStride;
                result.Add(new ChatMessage
                {
                    Obj = Decode(buffer, offset, 32),
                    SenderId = Decode(buffer, offset + 32, 16),
                    Body = Decode(buffer, offset + 48, 2048),
                    SentAtMs = BitConverter.ToInt64(buffer, offset + 2096),
                    Status = BitConverter.ToInt32(buffer, offset + 2104),
                    Via = Decode(buffer, offset + 2108, 8),
                });
            }
            return result;
        }
        finally
        {
            handle.Free();
        }
    }

    public static void CreateGroup(string memberIds)
    {
        if (Native.ChatCoreCreateGroup(memberIds) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static void SetGroupTitle(string groupId, string title)
    {
        if (Native.ChatCoreSetGroupTitle(groupId, title) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static void DeleteGroup(string groupId)
    {
        if (Native.ChatCoreDeleteGroup(groupId) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static IReadOnlyList<ChatGroup> GetGroups()
    {
        if (Native.ChatCoreGetGroups(IntPtr.Zero, 0, out var total) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
        if (total <= 0)
        {
            return Array.Empty<ChatGroup>();
        }

        var buffer = new byte[GroupStride * total];
        var handle = GCHandle.Alloc(buffer, GCHandleType.Pinned);
        try
        {
            var allocated = total;
            if (Native.ChatCoreGetGroups(handle.AddrOfPinnedObject(), allocated, out total) != 0)
            {
                throw new InvalidOperationException(LastError());
            }
            var count = Math.Min(total, allocated);
            var result = new List<ChatGroup>(count);
            for (var i = 0; i < count; i++)
            {
                var offset = i * GroupStride;
                result.Add(new ChatGroup
                {
                    GroupId = Decode(buffer, offset, 32),
                    Title = Decode(buffer, offset + 32, 128),
                    Members = Decode(buffer, offset + 160, 512),
                });
            }
            return result;
        }
        finally
        {
            handle.Free();
        }
    }

    public static string GetSessionObj(string sessionId)
    {
        var buffer = new byte[32];
        if (Native.ChatCoreGetSessionObj(sessionId, buffer, buffer.Length) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
        var length = Array.IndexOf(buffer, (byte)0);
        if (length < 0)
        {
            length = buffer.Length;
        }
        return Encoding.UTF8.GetString(buffer, 0, length);
    }

    public static void SendCallSignal(string sessionId, string action, string callId, string media)
    {
        if (Native.ChatCoreSendCallSignal(sessionId, action, callId, media) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static bool SendStream(string accountId, int kind, byte[] data)
    {
        return Native.ChatCoreSendStream(accountId, kind, data, (uint)data.Length) == 0;
    }

    public static void SetCallListening(bool enabled)
    {
        if (enabled)
        {
            _callNative ??= OnNativeCall;
            _streamNative ??= OnNativeStream;
            if (Native.ChatCoreSetCallHandler(_callNative, IntPtr.Zero) != 0 ||
                Native.ChatCoreSetStreamHandler(_streamNative, IntPtr.Zero) != 0)
            {
                throw new InvalidOperationException(LastError());
            }
            return;
        }

        Native.ChatCoreSetCallHandler(null, IntPtr.Zero);
        Native.ChatCoreSetStreamHandler(null, IntPtr.Zero);
    }

    public static event Action<string, string, string, string>? CallReceived;
    public static event Action<string, int, byte[]>? StreamReceived;

    private static Native.ChatCoreCallFn? _callNative;
    private static Native.ChatCoreStreamFn? _streamNative;

    private static void OnNativeCall(IntPtr accountId, IntPtr action, IntPtr callId, IntPtr media, IntPtr user)
    {
        CallReceived?.Invoke(Utf8(accountId), Utf8(action), Utf8(callId), Utf8(media));
    }

    private static void OnNativeStream(IntPtr accountId, int kind, IntPtr data, uint size, IntPtr user)
    {
        if (data == IntPtr.Zero || size == 0 || size > 1024 * 1024)
        {
            return;
        }
        var copy = new byte[size];
        Marshal.Copy(data, copy, 0, (int)size);
        StreamReceived?.Invoke(Utf8(accountId), kind, copy);
    }

    private static string Utf8(IntPtr value) =>
        value == IntPtr.Zero ? "" : Marshal.PtrToStringUTF8(value) ?? "";

    public static string LastError()
    {
        var buffer = new byte[512];
        if (Native.ChatCoreLastError(buffer, buffer.Length) != 0)
        {
            return "unknown error";
        }
        var length = Array.IndexOf(buffer, (byte)0);
        if (length < 0)
        {
            length = buffer.Length;
        }
        return Encoding.UTF8.GetString(buffer, 0, length);
    }

    private static string Decode(byte[] buffer, int offset, int capacity)
    {
        var length = 0;
        while (length < capacity && buffer[offset + length] != 0)
        {
            length++;
        }
        return Encoding.UTF8.GetString(buffer, offset, length);
    }

    private static class Native
    {
        private const string Dll = "client-app-chat-core.dll";

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreInit();

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern void ChatCoreShutdown();

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreGetServers(IntPtr items, int capacity, out int total);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreGetUsernames(IntPtr items, int capacity, out int total);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreGetAccountName(byte[] buffer, int capacity);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreSetAccountName(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string accountName);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreGetAccountSetting(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string key, byte[] buffer, int capacity);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreSetAccountSetting(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string key,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string value);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreLogin(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string connectHost,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string serverName,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string clientId,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string displayName);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreAddFriend(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string friendId,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string displayName);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreDeleteFriend(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string friendId);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreGetFriends(IntPtr items, int capacity, out int total);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreGetLanUsers(IntPtr items, int capacity, out int total);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreGetLanAdapters(IntPtr items, int capacity, out int total);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreSetLanAdapter(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string ipv4);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreGetSessions(IntPtr items, int capacity, out int total);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreEnsureSession(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string obj,
            byte[] sessionId, int capacity);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreSendMessage(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string sessionId,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string body);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreSendFile(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string sessionId,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string filePath);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreSendBytes(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string sessionId,
            byte[] data, int size);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreGetMessages(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string sessionId,
            IntPtr items, int capacity, out int total);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreCreateGroup(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string memberIds);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreGetGroups(IntPtr items, int capacity, out int total);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreSetGroupTitle(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string groupId,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string title);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreDeleteGroup(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string groupId);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreGetSessionObj(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string sessionId,
            byte[] obj, int capacity);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreSendCallSignal(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string sessionId,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string action,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string callId,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string media);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreSendStream(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string accountId,
            int kind, byte[] data, uint size);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void ChatCoreCallFn(IntPtr accountId, IntPtr action, IntPtr callId, IntPtr media, IntPtr user);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void ChatCoreStreamFn(IntPtr accountId, int kind, IntPtr data, uint size, IntPtr user);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreSetCallHandler(ChatCoreCallFn? fn, IntPtr user);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreSetStreamHandler(ChatCoreStreamFn? fn, IntPtr user);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreLastError(byte[] buffer, int capacity);
    }
}
