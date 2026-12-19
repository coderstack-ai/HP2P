using System.Runtime.InteropServices;
using System.Text;

namespace ClientAppChatWin;

public sealed class ChatFriend
{
    public required string FriendId { get; init; }
    public required string Name { get; init; }
    public required string DisplayName { get; init; }
    public long AddedAtMs { get; init; }
    public long UpdatedAtMs { get; init; }
}

public sealed class ChatLanUser
{
    public required string ClientId { get; init; }
    public required string DisplayName { get; init; }
}

public sealed class ChatConversation
{
    public required string PeerId { get; init; }
    public required string Title { get; init; }
    public required string LastMessage { get; init; }
    public long UpdatedAtMs { get; init; }
}

public sealed class ChatMessage
{
    public required string PeerId { get; init; }
    public required string SenderId { get; init; }
    public required string Body { get; init; }
    public long SentAtMs { get; init; }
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
    private const int FriendStride = 16 + 128 + 128 + 8 + 8;
    private const int LanUserStride = 16 + 128;
    private const int ConversationStride = 16 + 128 + 256 + 8;
    private const int ServerStride = 256 + 256;
    private const int UsernameStride = 16;
    private const int MessageStride = 16 + 16 + 2048 + 8;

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

    public static string GetDisplayName()
    {
        var buffer = new byte[128];
        if (Native.ChatCoreGetDisplayName(buffer, buffer.Length) != 0)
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

    public static void SetDisplayName(string displayName)
    {
        if (Native.ChatCoreSetDisplayName(displayName) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static string GetSetting(string key)
    {
        var buffer = new byte[256];
        if (Native.ChatCoreGetSetting(key, buffer, buffer.Length) != 0)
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

    public static void SetSetting(string key, string value)
    {
        if (Native.ChatCoreSetSetting(key, value) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static string GetLogPath()
    {
        var buffer = new byte[1024];
        if (Native.ChatCoreGetLogPath(buffer, buffer.Length) != 0)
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
                    AddedAtMs = BitConverter.ToInt64(buffer, offset + 272),
                    UpdatedAtMs = BitConverter.ToInt64(buffer, offset + 280),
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
                });
            }
            return result;
        }
        finally
        {
            handle.Free();
        }
    }

    public static IReadOnlyList<ChatConversation> GetConversations()
    {
        if (Native.ChatCoreGetConversations(IntPtr.Zero, 0, out var total) != 0)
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
            if (Native.ChatCoreGetConversations(handle.AddrOfPinnedObject(), allocated, out total) != 0)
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
                    PeerId = Decode(buffer, offset, 16),
                    Title = Decode(buffer, offset + 16, 128),
                    LastMessage = Decode(buffer, offset + 16 + 128, 256),
                    UpdatedAtMs = BitConverter.ToInt64(buffer, offset + 16 + 128 + 256),
                });
            }
            return result;
        }
        finally
        {
            handle.Free();
        }
    }

    public static void SendMessage(string peerId, string body)
    {
        if (Native.ChatCoreSendMessage(peerId, body) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static void SendFile(string peerId, string filePath)
    {
        if (Native.ChatCoreSendFile(peerId, filePath) != 0)
        {
            throw new InvalidOperationException(LastError());
        }
    }

    public static IReadOnlyList<ChatMessage> GetMessages(string peerId)
    {
        if (Native.ChatCoreGetMessages(peerId, IntPtr.Zero, 0, out var total) != 0)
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
            if (Native.ChatCoreGetMessages(peerId, handle.AddrOfPinnedObject(), allocated, out total) != 0)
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
                    PeerId = Decode(buffer, offset, 16),
                    SenderId = Decode(buffer, offset + 16, 16),
                    Body = Decode(buffer, offset + 32, 2048),
                    SentAtMs = BitConverter.ToInt64(buffer, offset + 32 + 2048),
                });
            }
            return result;
        }
        finally
        {
            handle.Free();
        }
    }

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
        public static extern int ChatCoreGetDisplayName(byte[] buffer, int capacity);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreSetDisplayName(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string displayName);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreGetSetting(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string key, byte[] buffer, int capacity);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreSetSetting(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string key,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string value);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreGetLogPath(byte[] buffer, int capacity);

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
        public static extern int ChatCoreGetFriends(IntPtr items, int capacity, out int total);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreGetLanUsers(IntPtr items, int capacity, out int total);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreGetConversations(IntPtr items, int capacity, out int total);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreSendMessage(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string peerId,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string body);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreSendFile(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string peerId,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string filePath);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreGetMessages(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string peerId,
            IntPtr items, int capacity, out int total);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        public static extern int ChatCoreLastError(byte[] buffer, int capacity);
    }
}
