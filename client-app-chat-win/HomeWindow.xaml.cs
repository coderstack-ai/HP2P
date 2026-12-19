using System.Collections.ObjectModel;
using System.Diagnostics;
using System.Runtime.InteropServices;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Windows.Graphics;
using WinRT.Interop;

namespace ClientAppChatWin;

public sealed partial class HomeWindow : Window
{
    private readonly string _account;
    private string _displayName;
    private readonly ObservableCollection<SessionItem> _sessions = new();
    private readonly ObservableCollection<MessageItem> _messages = new();
    private readonly List<SessionItem> _allSessions = new();
    private bool _restoring;
    private HomeNav _nav = HomeNav.Chats;
    private bool _dragging;
    private DispatcherTimer? _lanTimer;
    private CursorPoint _cursorStart;
    private PointInt32 _windowStart;
    private SizeInt32 _fixedSize;
    private string? _selectedPeerId;
    private TrayIcon? _trayIcon;

    public HomeWindow(string account)
    {
        _account = account;
        _displayName = account;
        InitializeComponent();
        ApplyDisplayName(account);
        SessionList.ItemsSource = _sessions;
        MessageList.ItemsSource = _messages;
        ExtendsContentIntoTitleBar = false;
        if (AppWindow.Presenter is OverlappedPresenter presenter)
        {
            presenter.IsResizable = false;
            presenter.IsMaximizable = false;
            presenter.SetBorderAndTitleBar(false, false);
        }
        RemoveWindowBorder();
        ApplyFixedSize();
        CenterOnScreen();
        AppWindow.Changed += OnAppWindowChanged;
        Closed += OnClosed;
        _trayIcon = new TrayIcon(WindowNative.GetWindowHandle(this));
        _trayIcon.OpenRequested += RestoreFromTray;
        _trayIcon.ExitRequested += App.Quit;
    }

    private void ApplyFixedSize()
    {
        var dpi = GetDpiForWindow(WindowNative.GetWindowHandle(this));
        var scale = dpi == 0 ? 1.0 : dpi / 96.0;
        _fixedSize = new SizeInt32((int)Math.Round(1100 * scale), (int)Math.Round(720 * scale));
        AppWindow.Resize(_fixedSize);
    }

    private void CenterOnScreen()
    {
        var display = DisplayArea.GetFromWindowId(AppWindow.Id, DisplayAreaFallback.Primary);
        var area = display.WorkArea;
        var x = area.X + (area.Width - _fixedSize.Width) / 2;
        var y = area.Y + (area.Height - _fixedSize.Height) / 2;
        AppWindow.Move(new PointInt32(x, y));
    }

    private void KeepFixedSize()
    {
        if (AppWindow.Presenter is OverlappedPresenter presenter &&
            presenter.State != OverlappedPresenterState.Restored)
        {
            presenter.Restore();
        }
        if (AppWindow.Size.Width != _fixedSize.Width || AppWindow.Size.Height != _fixedSize.Height)
        {
            AppWindow.Resize(_fixedSize);
        }
    }

    private void OnAppWindowChanged(AppWindow sender, AppWindowChangedEventArgs args)
    {
        if (_restoring || (!args.DidSizeChange && !args.DidPresenterChange))
        {
            return;
        }
        _restoring = true;
        try
        {
            KeepFixedSize();
        }
        finally
        {
            _restoring = false;
        }
    }

    private void RemoveWindowBorder()
    {
        var hwnd = WindowNative.GetWindowHandle(this);
        const int gwlStyle = -16;
        const int borderStyles = 0x00800000 | 0x00400000 | 0x00040000;
        var style = GetWindowLong(hwnd, gwlStyle);
        SetWindowLong(hwnd, gwlStyle, style & ~borderStyles);
        SetWindowPos(hwnd, IntPtr.Zero, 0, 0, 0, 0, 0x0001 | 0x0002 | 0x0004 | 0x0020);
    }

    private void OnExit(object sender, RoutedEventArgs e)
    {
        AppWindow.Hide();
        _trayIcon?.Show();
    }

    private void RestoreFromTray()
    {
        _trayIcon?.Hide();
        AppWindow.Show();
        Activate();
        CenterOnScreen();
    }

    private void OnClosed(object sender, WindowEventArgs args)
    {
        StopLanTimer();
        _trayIcon?.Dispose();
        _trayIcon = null;
    }

    private void OnDragPressed(object sender, PointerRoutedEventArgs e)
    {
        if (sender is not UIElement target ||
            !e.GetCurrentPoint(target).Properties.IsLeftButtonPressed)
        {
            return;
        }
        if (IsInteractiveSource(e.OriginalSource as DependencyObject))
        {
            return;
        }
        _dragging = true;
        GetCursorPos(out _cursorStart);
        _windowStart = AppWindow.Position;
        target.CapturePointer(e.Pointer);
        e.Handled = true;
    }

    private void OnDragMoved(object sender, PointerRoutedEventArgs e)
    {
        if (!_dragging)
        {
            return;
        }
        GetCursorPos(out var cursor);
        AppWindow.Move(new PointInt32(
            _windowStart.X + cursor.X - _cursorStart.X,
            _windowStart.Y + cursor.Y - _cursorStart.Y));
        e.Handled = true;
    }

    private void OnDragReleased(object sender, PointerRoutedEventArgs e)
    {
        if (!_dragging || sender is not UIElement target)
        {
            return;
        }
        _dragging = false;
        target.ReleasePointerCapture(e.Pointer);
        e.Handled = true;
    }

    [DllImport("user32.dll")]
    private static extern uint GetDpiForWindow(IntPtr hwnd);

    [DllImport("user32.dll")]
    private static extern bool GetCursorPos(out CursorPoint point);

    [DllImport("user32.dll")]
    private static extern int GetWindowLong(IntPtr hwnd, int index);

    [DllImport("user32.dll")]
    private static extern int SetWindowLong(IntPtr hwnd, int index, int value);

    [DllImport("user32.dll")]
    private static extern bool SetWindowPos(IntPtr hwnd, IntPtr insertAfter, int x, int y, int cx, int cy, uint flags);

    [StructLayout(LayoutKind.Sequential)]
    private struct CursorPoint
    {
        public int X;
        public int Y;
    }

    private void OnLoaded(object sender, RoutedEventArgs e)
    {
        CenterOnScreen();
        try
        {
            ApplyDisplayName(ChatCore.GetDisplayName());
            RefreshLists();
        }
        catch (Exception)
        {
        }
    }

    private void OnShowChats(object sender, RoutedEventArgs e)
    {
        _nav = HomeNav.Chats;
        StopLanTimer();
        SetNavState();
        RefreshLists();
    }

    private void OnShowContacts(object sender, RoutedEventArgs e)
    {
        _nav = HomeNav.Contacts;
        StopLanTimer();
        SetNavState();
        RefreshLists();
    }

    private void OnShowLan(object sender, RoutedEventArgs e)
    {
        _nav = HomeNav.Lan;
        SetNavState();
        RefreshLists();
        StartLanTimer();
    }

    private void SetNavState()
    {
        if (ChatNavButton.Content is FontIcon chatIcon)
        {
            chatIcon.Foreground = Brush(_nav == HomeNav.Chats ? "#07C160" : "#7A7A7A");
        }
        if (ContactNavButton.Content is FontIcon contactIcon)
        {
            contactIcon.Foreground = Brush(_nav == HomeNav.Contacts ? "#07C160" : "#7A7A7A");
        }
        if (LanNavButton.Content is FontIcon lanIcon)
        {
            lanIcon.Foreground = Brush(_nav == HomeNav.Lan ? "#07C160" : "#7A7A7A");
        }
    }

    private void StartLanTimer()
    {
        if (_lanTimer is null)
        {
            _lanTimer = new DispatcherTimer { Interval = TimeSpan.FromSeconds(1) };
            _lanTimer.Tick += OnLanTimerTick;
        }
        _lanTimer.Start();
    }

    private void StopLanTimer()
    {
        _lanTimer?.Stop();
    }

    private void OnLanTimerTick(object? sender, object e)
    {
        if (_nav == HomeNav.Lan)
        {
            RefreshLists();
        }
    }

    private void OnSearchChanged(object sender, TextChangedEventArgs e) => ApplyFilter();

    private void OnOpenLog(object sender, RoutedEventArgs e)
    {
        try
        {
            var path = ChatCore.GetLogPath();
            if (!File.Exists(path))
            {
                var directory = Path.GetDirectoryName(path);
                if (!string.IsNullOrEmpty(directory))
                {
                    Directory.CreateDirectory(directory);
                }
                File.WriteAllText(path, "");
            }
            Process.Start(new ProcessStartInfo
            {
                FileName = path,
                UseShellExecute = true,
            });
        }
        catch (Exception)
        {
        }
    }

    private void OnToggleSettings(object sender, RoutedEventArgs e)
    {
        NameBox.Text = _displayName;
        SettingsStatus.Text = "";
        SettingsPanel.Visibility = Visibility.Visible;
        NameBox.Focus(FocusState.Programmatic);
    }

    private void OnCancelSettings(object sender, RoutedEventArgs e)
    {
        SettingsPanel.Visibility = Visibility.Collapsed;
        SettingsStatus.Text = "";
    }

    private void OnSaveSettings(object sender, RoutedEventArgs e)
    {
        try
        {
            var name = (NameBox.Text ?? "").Trim();
            ChatCore.SetDisplayName(name);
            ApplyDisplayName(name);
            SettingsStatus.Text = "";
            SettingsPanel.Visibility = Visibility.Collapsed;
        }
        catch (Exception ex)
        {
            SettingsStatus.Text = ex.Message;
        }
    }

    private void ApplyDisplayName(string name)
    {
        _displayName = string.IsNullOrEmpty(name) ? _account : name;
        AvatarText.Text = FirstChar(_displayName);
    }

    private void OnToggleAddFriend(object sender, RoutedEventArgs e)
    {
        AddFriendStatus.Text = "";
        AddFriendPanel.Visibility = Visibility.Visible;
        FriendIdBox.Focus(FocusState.Programmatic);
    }

    private void OnCancelAddFriend(object sender, RoutedEventArgs e)
    {
        AddFriendPanel.Visibility = Visibility.Collapsed;
        FriendIdBox.Text = "";
        FriendRemarkBox.Text = "";
        AddFriendStatus.Text = "";
    }

    private void OnAddFriend(object sender, RoutedEventArgs e)
    {
        try
        {
            ChatCore.AddFriend(FriendIdBox.Text.Trim(), FriendRemarkBox.Text.Trim());
            FriendIdBox.Text = "";
            FriendRemarkBox.Text = "";
            AddFriendStatus.Text = "";
            AddFriendPanel.Visibility = Visibility.Collapsed;
            RefreshLists();
        }
        catch (Exception ex)
        {
            AddFriendStatus.Text = ex.Message;
        }
    }

    private void OnSessionSelected(object sender, SelectionChangedEventArgs e)
    {
        if (SessionList.SelectedItem is not SessionItem item)
        {
            return;
        }
        OpenChat(item.PeerId, item.Title);
    }

    private void OnSend(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrEmpty(_selectedPeerId))
        {
            return;
        }
        var body = (InputBox.Text ?? "").Trim();
        if (body.Length == 0)
        {
            return;
        }
        try
        {
            ChatCore.SendMessage(_selectedPeerId, body);
            InputBox.Text = "";
            LoadMessages(_selectedPeerId);
            RefreshLists();
        }
        catch (Exception)
        {
        }
    }

    private void RefreshLists()
    {
        _allSessions.Clear();
        if (_nav == HomeNav.Contacts)
        {
            foreach (var friend in ChatCore.GetFriends())
            {
                var title = string.IsNullOrEmpty(friend.DisplayName) ? friend.FriendId : friend.DisplayName;
                _allSessions.Add(new SessionItem(friend.FriendId, title, friend.FriendId, ""));
            }
        }
        else if (_nav == HomeNav.Lan)
        {
            foreach (var user in ChatCore.GetLanUsers())
            {
                var title = string.IsNullOrEmpty(user.DisplayName) ? user.ClientId : user.DisplayName;
                _allSessions.Add(new SessionItem(user.ClientId, title, user.ClientId, ""));
            }
        }
        else
        {
            foreach (var conversation in ChatCore.GetConversations())
            {
                var preview = string.IsNullOrEmpty(conversation.LastMessage) ? "暂无消息" : conversation.LastMessage;
                _allSessions.Add(new SessionItem(
                    conversation.PeerId,
                    conversation.Title,
                    preview,
                    FormatListTime(conversation.UpdatedAtMs)));
            }
        }
        ApplyFilter();
        if (!string.IsNullOrEmpty(_selectedPeerId))
        {
            LoadMessages(_selectedPeerId);
        }
    }

    private void ApplyFilter()
    {
        var query = (SearchBox.Text ?? "").Trim();
        _sessions.Clear();
        foreach (var item in _allSessions)
        {
            if (query.Length == 0 ||
                item.Title.Contains(query, StringComparison.OrdinalIgnoreCase) ||
                item.PeerId.Contains(query, StringComparison.OrdinalIgnoreCase) ||
                item.Preview.Contains(query, StringComparison.OrdinalIgnoreCase))
            {
                _sessions.Add(item);
            }
        }
        if (!string.IsNullOrEmpty(_selectedPeerId))
        {
            foreach (var item in _sessions)
            {
                if (item.PeerId == _selectedPeerId)
                {
                    SessionList.SelectedItem = item;
                    break;
                }
            }
        }
    }

    private void OpenChat(string peerId, string title)
    {
        _selectedPeerId = peerId;
        ChatTitle.Text = title;
        InputBox.IsEnabled = true;
        SendButton.IsEnabled = true;
        LoadMessages(peerId);
    }

    private void LoadMessages(string peerId)
    {
        _messages.Clear();
        long lastShownMs = 0;
        foreach (var message in ChatCore.GetMessages(peerId))
        {
            var showTime = lastShownMs == 0 || message.SentAtMs - lastShownMs >= 5 * 60 * 1000;
            if (showTime)
            {
                lastShownMs = message.SentAtMs;
            }
            var mine = message.SenderId == _account;
            _messages.Add(new MessageItem(
                message.Body,
                FirstChar(mine ? _displayName : ChatTitle.Text),
                FirstChar(_displayName),
                FormatChatTime(message.SentAtMs),
                mine,
                showTime));
        }
        if (_messages.Count > 0)
        {
            MessageList.ScrollIntoView(_messages[^1]);
        }
    }

    private static string FormatListTime(long timeMs)
    {
        if (timeMs <= 0)
        {
            return "";
        }
        var time = DateTimeOffset.FromUnixTimeMilliseconds(timeMs).LocalDateTime;
        return time.Date == DateTime.Today ? time.ToString("HH:mm") : time.ToString("MM/dd");
    }

    private static string FormatChatTime(long timeMs)
    {
        var time = DateTimeOffset.FromUnixTimeMilliseconds(timeMs).LocalDateTime;
        return time.Date == DateTime.Today ? time.ToString("HH:mm") : time.ToString("MM/dd HH:mm");
    }

    private static bool IsInteractiveSource(DependencyObject? source)
    {
        while (source is not null)
        {
            if (source is Button or TextBox)
            {
                return true;
            }
            source = VisualTreeHelper.GetParent(source);
        }
        return false;
    }

    private static string FirstChar(string text)
    {
        return string.IsNullOrEmpty(text) ? "?" : text[..1];
    }

    private static SolidColorBrush Brush(string hex)
    {
        var value = Convert.ToUInt32(hex.TrimStart('#'), 16);
        return new SolidColorBrush(Windows.UI.Color.FromArgb(
            255,
            (byte)((value >> 16) & 0xFF),
            (byte)((value >> 8) & 0xFF),
            (byte)(value & 0xFF)));
    }

    private enum HomeNav
    {
        Chats,
        Contacts,
        Lan,
    }

    public sealed class SessionItem
    {
        public SessionItem(string peerId, string title, string preview, string timeText)
        {
            PeerId = peerId;
            Title = title;
            Preview = preview;
            TimeText = timeText;
            Avatar = FirstChar(title);
        }

        public string PeerId { get; }
        public string Title { get; }
        public string Preview { get; }
        public string TimeText { get; }
        public string Avatar { get; }
    }

    public sealed class MessageItem
    {
        public MessageItem(string body, string avatar, string mineAvatar, string timeText, bool mine, bool showTime)
        {
            Body = body;
            Avatar = avatar;
            MineAvatar = mineAvatar;
            TimeText = timeText;
            TimeVisibility = showTime ? Visibility.Visible : Visibility.Collapsed;
            PeerVisibility = mine ? Visibility.Collapsed : Visibility.Visible;
            MineVisibility = mine ? Visibility.Visible : Visibility.Collapsed;
            PeerAlignment = HorizontalAlignment.Left;
            MineAlignment = HorizontalAlignment.Right;
        }

        public string Body { get; }
        public string Avatar { get; }
        public string MineAvatar { get; }
        public string TimeText { get; }
        public Visibility TimeVisibility { get; }
        public Visibility PeerVisibility { get; }
        public Visibility MineVisibility { get; }
        public HorizontalAlignment PeerAlignment { get; }
        public HorizontalAlignment MineAlignment { get; }
    }
}
