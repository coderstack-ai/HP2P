using System.Collections.ObjectModel;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text.Json;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.Graphics;
using Windows.Media.Core;
using Windows.Storage.Pickers;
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
    private bool _lanPullTracking;
    private bool _lanPullReady;
    private double _lanPullStartY;
    private CursorPoint _cursorStart;
    private PointInt32 _windowStart;
    private SizeInt32 _fixedSize;
    private string? _selectedPeerId;
    private string? _lanPeerId;
    private string _lanPeerTitle = "";
    private string? _contactPeerId;
    private string _contactPeerTitle = "";
    private TrayIcon? _trayIcon;
    private DispatcherTimer? _chatTimer;
    private int _loadedMessageCount;
    private long _loadedLastSentMs;

    public HomeWindow(string account)
    {
        _account = account;
        _displayName = account;
        InitializeComponent();
        ApplyDisplayName(account);
        SessionList.ItemsSource = _sessions;
        MessageList.ItemsSource = _messages;
        SessionList.AddHandler(UIElement.PointerPressedEvent, new PointerEventHandler(OnSessionListPointerPressed), true);
        SessionList.AddHandler(UIElement.PointerMovedEvent, new PointerEventHandler(OnSessionListPointerMoved), true);
        SessionList.AddHandler(UIElement.PointerReleasedEvent, new PointerEventHandler(OnSessionListPointerReleased), true);
        SessionList.AddHandler(UIElement.PointerCanceledEvent, new PointerEventHandler(OnSessionListPointerCanceled), true);
        SessionList.AddHandler(UIElement.PointerCaptureLostEvent, new PointerEventHandler(OnSessionListPointerCaptureLost), true);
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
        StopChatTimer();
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
            ShowPlaceholderPane();
            RefreshLists();
        }
        catch (Exception)
        {
        }
    }

    private void OnShowChats(object sender, RoutedEventArgs e)
    {
        _nav = HomeNav.Chats;
        ResetLanPull();
        SetNavState();
        if (string.IsNullOrEmpty(_selectedPeerId))
        {
            ShowPlaceholderPane();
        }
        else
        {
            ShowChatPane();
        }
        RefreshLists();
    }

    private void OnShowContacts(object sender, RoutedEventArgs e)
    {
        _nav = HomeNav.Contacts;
        ResetLanPull();
        SetNavState();
        ShowPlaceholderPane();
        RefreshLists();
    }

    private void OnShowLan(object sender, RoutedEventArgs e)
    {
        _nav = HomeNav.Lan;
        SetNavState();
        ShowPlaceholderPane();
        RefreshLists();
    }

    private void ShowPlaceholderPane()
    {
        _selectedPeerId = null;
        SessionList.SelectedItem = null;
        ChatTitle.Text = "";
        _messages.Clear();
        InputBox.Text = "";
        InputBox.IsEnabled = false;
        SendButton.IsEnabled = false;
        ImageButton.IsEnabled = false;
        VideoButton.IsEnabled = false;
        FileButton.IsEnabled = false;
        StopChatTimer();
        ChatPane.Visibility = Visibility.Collapsed;
        LanProfilePane.Visibility = Visibility.Collapsed;
        ContactProfilePane.Visibility = Visibility.Collapsed;
        PlaceholderPane.Visibility = Visibility.Visible;
        _lanPeerId = null;
        _lanPeerTitle = "";
        _contactPeerId = null;
        _contactPeerTitle = "";
        LanProfileStatus.Text = "";
    }

    private void ShowChatPane()
    {
        PlaceholderPane.Visibility = Visibility.Collapsed;
        LanProfilePane.Visibility = Visibility.Collapsed;
        ContactProfilePane.Visibility = Visibility.Collapsed;
        ChatPane.Visibility = Visibility.Visible;
    }

    private void ShowLanProfile(SessionItem item)
    {
        _lanPeerId = item.PeerId;
        _lanPeerTitle = item.Title;
        _selectedPeerId = item.PeerId;
        LanProfileAvatar.Text = FirstChar(item.Title);
        LanProfileName.Text = item.Title;
        LanProfileId.Text = item.PeerId;
        LanProfileStatus.Text = "";
        LanProfileButton.Content = IsFriend(item.PeerId) ? "发送消息" : "添加到通讯录";
        PlaceholderPane.Visibility = Visibility.Collapsed;
        ChatPane.Visibility = Visibility.Collapsed;
        ContactProfilePane.Visibility = Visibility.Collapsed;
        LanProfilePane.Visibility = Visibility.Visible;
    }

    private void ShowContactProfile(SessionItem item)
    {
        _contactPeerId = item.PeerId;
        _contactPeerTitle = item.Title;
        _selectedPeerId = item.PeerId;
        ContactProfileAvatar.Text = FirstChar(item.Title);
        ContactProfileName.Text = item.Title;
        ContactProfileId.Text = item.PeerId;
        PlaceholderPane.Visibility = Visibility.Collapsed;
        ChatPane.Visibility = Visibility.Collapsed;
        LanProfilePane.Visibility = Visibility.Collapsed;
        ContactProfilePane.Visibility = Visibility.Visible;
    }

    private void OnSetContactRemark(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrEmpty(_contactPeerId))
        {
            return;
        }
        RemarkBox.Text = _contactPeerTitle;
        RemarkStatus.Text = "";
        RemarkPanel.Visibility = Visibility.Visible;
        RemarkBox.Focus(FocusState.Programmatic);
    }

    private void OnCancelRemark(object sender, RoutedEventArgs e)
    {
        RemarkPanel.Visibility = Visibility.Collapsed;
        RemarkStatus.Text = "";
    }

    private void OnSaveRemark(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrEmpty(_contactPeerId))
        {
            return;
        }
        try
        {
            var remark = (RemarkBox.Text ?? "").Trim();
            ChatCore.AddFriend(_contactPeerId, remark);
            _contactPeerTitle = remark;
            ContactProfileAvatar.Text = FirstChar(remark);
            ContactProfileName.Text = remark;
            RemarkPanel.Visibility = Visibility.Collapsed;
            RemarkStatus.Text = "";
            RefreshLists();
        }
        catch (Exception ex)
        {
            RemarkStatus.Text = ex.Message;
        }
    }

    private void OnContactSendMessage(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrEmpty(_contactPeerId))
        {
            return;
        }
        _nav = HomeNav.Chats;
        SetNavState();
        OpenChat(_contactPeerId, _contactPeerTitle);
        RefreshLists();
    }

    private bool IsFriend(string peerId)
    {
        foreach (var friend in ChatCore.GetFriends())
        {
            if (friend.FriendId == peerId)
            {
                return true;
            }
        }
        return false;
    }

    private void OnLanProfileAction(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrEmpty(_lanPeerId))
        {
            return;
        }
        try
        {
            if (IsFriend(_lanPeerId))
            {
                _nav = HomeNav.Chats;
                SetNavState();
                OpenChat(_lanPeerId, _lanPeerTitle);
                RefreshLists();
                return;
            }
            var remark = string.IsNullOrEmpty(_lanPeerTitle) ? _lanPeerId : _lanPeerTitle;
            ChatCore.AddFriend(_lanPeerId, remark);
            LanProfileButton.Content = "发送消息";
            LanProfileStatus.Text = "";
        }
        catch (Exception ex)
        {
            LanProfileStatus.Text = ex.Message;
        }
    }

    private void OnSessionListPointerPressed(object sender, PointerRoutedEventArgs e)
    {
        if (_nav != HomeNav.Lan)
        {
            return;
        }
        var point = e.GetCurrentPoint(SessionList);
        if (!point.Properties.IsLeftButtonPressed || !IsSessionListAtTop())
        {
            return;
        }
        _lanPullTracking = true;
        _lanPullReady = false;
        _lanPullStartY = point.Position.Y;
    }

    private void OnSessionListPointerMoved(object sender, PointerRoutedEventArgs e)
    {
        if (!_lanPullTracking)
        {
            return;
        }
        var point = e.GetCurrentPoint(SessionList);
        if (!point.Properties.IsLeftButtonPressed)
        {
            ResetLanPull();
            return;
        }
        _lanPullReady = point.Position.Y - _lanPullStartY >= 48;
        if (_lanPullReady)
        {
            e.Handled = true;
        }
    }

    private void OnSessionListPointerReleased(object sender, PointerRoutedEventArgs e)
    {
        if (FinishLanPull(true))
        {
            e.Handled = true;
        }
    }

    private void OnSessionListPointerCanceled(object sender, PointerRoutedEventArgs e) => FinishLanPull(false);

    private void OnSessionListPointerCaptureLost(object sender, PointerRoutedEventArgs e) => FinishLanPull(true);

    private bool FinishLanPull(bool refresh)
    {
        var shouldRefresh = refresh && _lanPullTracking && _lanPullReady && _nav == HomeNav.Lan;
        ResetLanPull();
        if (!shouldRefresh)
        {
            return false;
        }
        try
        {
            RefreshLists();
        }
        catch (Exception)
        {
        }
        return true;
    }

    private void ResetLanPull()
    {
        _lanPullTracking = false;
        _lanPullReady = false;
        _lanPullStartY = 0;
    }

    private bool IsSessionListAtTop()
    {
        var viewer = FindScrollViewer(SessionList);
        return viewer is null || viewer.VerticalOffset <= 0.5;
    }

    private static ScrollViewer? FindScrollViewer(DependencyObject root)
    {
        if (root is ScrollViewer viewer)
        {
            return viewer;
        }
        var count = VisualTreeHelper.GetChildrenCount(root);
        for (var i = 0; i < count; ++i)
        {
            var found = FindScrollViewer(VisualTreeHelper.GetChild(root, i));
            if (found is not null)
            {
                return found;
            }
        }
        return null;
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
        if (_nav == HomeNav.Lan)
        {
            ShowLanProfile(item);
            return;
        }
        if (_nav == HomeNav.Contacts)
        {
            ShowContactProfile(item);
            return;
        }
        if (_nav != HomeNav.Chats)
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
        ShowChatPane();
        _selectedPeerId = peerId;
        ChatTitle.Text = title;
        InputBox.IsEnabled = true;
        SendButton.IsEnabled = true;
        ImageButton.IsEnabled = true;
        VideoButton.IsEnabled = true;
        FileButton.IsEnabled = true;
        _loadedMessageCount = -1;
        LoadMessages(peerId);
        StartChatTimer();
    }

    private void LoadMessages(string peerId)
    {
        var messages = ChatCore.GetMessages(peerId);
        var lastSentMs = messages.Count == 0 ? 0 : messages[^1].SentAtMs;
        if (messages.Count == _loadedMessageCount && lastSentMs == _loadedLastSentMs &&
            _messages.Count == messages.Count)
        {
            return;
        }
        _loadedMessageCount = messages.Count;
        _loadedLastSentMs = lastSentMs;
        _messages.Clear();
        long lastShownMs = 0;
        foreach (var message in messages)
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

    private void StartChatTimer()
    {
        if (_chatTimer is null)
        {
            _chatTimer = new DispatcherTimer { Interval = TimeSpan.FromSeconds(1) };
            _chatTimer.Tick += OnChatTimerTick;
        }
        _chatTimer.Start();
    }

    private void StopChatTimer()
    {
        _chatTimer?.Stop();
        _loadedMessageCount = 0;
        _loadedLastSentMs = 0;
    }

    private void OnChatTimerTick(object? sender, object e)
    {
        if (string.IsNullOrEmpty(_selectedPeerId) || ChatPane.Visibility != Visibility.Visible)
        {
            return;
        }
        try
        {
            var before = _loadedMessageCount;
            LoadMessages(_selectedPeerId);
            if (_loadedMessageCount != before)
            {
                RefreshLists();
            }
        }
        catch (Exception)
        {
        }
    }

    private async void OnSendImage(object sender, RoutedEventArgs e) =>
        await SendPickedFileAsync(".jpg", ".jpeg", ".png", ".gif", ".bmp", ".webp");

    private async void OnSendVideo(object sender, RoutedEventArgs e) =>
        await SendPickedFileAsync(".mp4", ".wmv", ".mov", ".avi", ".mkv", ".webm");

    private async void OnSendFile(object sender, RoutedEventArgs e) =>
        await SendPickedFileAsync("*");

    private async Task SendPickedFileAsync(params string[] filters)
    {
        if (string.IsNullOrEmpty(_selectedPeerId))
        {
            return;
        }
        try
        {
            var picker = new FileOpenPicker();
            InitializeWithWindow.Initialize(picker, WindowNative.GetWindowHandle(this));
            foreach (var filter in filters)
            {
                picker.FileTypeFilter.Add(filter);
            }
            var file = await picker.PickSingleFileAsync();
            if (file is null)
            {
                return;
            }
            var peerId = _selectedPeerId;
            await Task.Run(() => ChatCore.SendFile(peerId, file.Path));
            LoadMessages(peerId);
            RefreshLists();
        }
        catch (Exception)
        {
        }
    }

    private void OnOpenChatFile(object sender, RoutedEventArgs e)
    {
        if (sender is not Button button || button.Tag is not string path || !File.Exists(path))
        {
            return;
        }
        Process.Start(new ProcessStartInfo
        {
            FileName = path,
            UseShellExecute = true,
        });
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
            TextVisibility = Visibility.Visible;
            ImageVisibility = Visibility.Collapsed;
            VideoVisibility = Visibility.Collapsed;
            FileVisibility = Visibility.Collapsed;
            FileLabel = "";
            FilePath = "";
            ApplyMedia(body);
        }

        private void ApplyMedia(string body)
        {
            if (string.IsNullOrEmpty(body) || body[0] != '{')
            {
                return;
            }
            try
            {
                using var document = JsonDocument.Parse(body);
                var root = document.RootElement;
                if (!root.TryGetProperty("kind", out var kindValue) ||
                    !root.TryGetProperty("path", out var pathValue) ||
                    !root.TryGetProperty("name", out var nameValue))
                {
                    return;
                }
                var kind = kindValue.GetString() ?? "";
                var path = pathValue.GetString() ?? "";
                var name = nameValue.GetString() ?? "";
                if (string.IsNullOrEmpty(path) || !File.Exists(path))
                {
                    Body = string.IsNullOrEmpty(name) ? body : name;
                    return;
                }
                FilePath = path;
                FileLabel = name;
                TextVisibility = Visibility.Collapsed;
                if (kind == "image")
                {
                    var image = new BitmapImage { AutoPlay = true };
                    image.UriSource = new Uri(path);
                    ImageSource = image;
                    ImageVisibility = Visibility.Visible;
                    return;
                }
                if (kind == "video")
                {
                    MediaSource = MediaSource.CreateFromUri(new Uri(path));
                    VideoVisibility = Visibility.Visible;
                    return;
                }
                FileVisibility = Visibility.Visible;
            }
            catch (Exception)
            {
            }
        }

        public string Body { get; private set; }
        public string Avatar { get; }
        public string MineAvatar { get; }
        public string TimeText { get; }
        public Visibility TimeVisibility { get; }
        public Visibility PeerVisibility { get; }
        public Visibility MineVisibility { get; }
        public HorizontalAlignment PeerAlignment { get; }
        public HorizontalAlignment MineAlignment { get; }
        public Visibility TextVisibility { get; private set; }
        public Visibility ImageVisibility { get; private set; }
        public Visibility VideoVisibility { get; private set; }
        public Visibility FileVisibility { get; private set; }
        public string FileLabel { get; private set; }
        public string FilePath { get; private set; }
        public ImageSource? ImageSource { get; private set; }
        public MediaSource? MediaSource { get; private set; }
    }
}
