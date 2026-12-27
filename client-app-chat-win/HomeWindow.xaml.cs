using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Diagnostics;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text.Json;
using Microsoft.UI.Input;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.ApplicationModel.DataTransfer;
using Windows.Foundation;
using Windows.Graphics;
using Windows.Graphics.Imaging;
using Windows.Storage;
using Windows.Storage.Pickers;
using Windows.Storage.Streams;
using Windows.System;
using Windows.UI.Core;
using WinRT.Interop;

namespace ClientAppChatWin;

    internal enum CallPhase
    {
        Idle,
        Outgoing,
        Incoming,
        Active,
    }

    public sealed partial class HomeWindow : Window
{
    private readonly string _account;
    private string _displayName;
    private readonly ObservableCollection<SessionItem> _sessions = new();
    private readonly ObservableCollection<MessageItem> _messages = new();
    private readonly List<SessionItem> _allSessions = new();
    private readonly ChatSessionBook _sessionBook = new();
    private bool _restoring;
    private HomeNav _nav = HomeNav.Chats;
    private bool _dragging;
    private bool _lanPullTracking;
    private bool _lanPullReady;
    private double _lanPullStartY;
    private CursorPoint _cursorStart;
    private PointInt32 _windowStart;
    private SizeInt32 _fixedSize;
    private string? _selectedSessionId;
    private string? _lanSessionId;
    private string _lanPeerTitle = "";
    private string? _contactSessionId;
    private string _contactPeerTitle = "";
    private string? _groupId;
    private string _groupTitle = "";
    private readonly HashSet<string> _groupSelection = new();
    private readonly ObservableCollection<SessionItem> _groupFriends = new();
    private bool _fillingGroupFriends;
    private TrayIcon? _trayIcon;
    private DispatcherTimer? _chatTimer;
    private DispatcherTimer? _callWatchTimer;
    private readonly HashSet<string> _seenCallSignals = new();
    private string? _shownSessionId;
    private long _shownLastShownMs;
    private DateTime _messageUserScrollAt = DateTime.MinValue;
    private bool _messageProgrammaticScroll;
    private bool _pinMessagesToEnd = true;
    private double _messageExtentHeight;
    private ScrollViewer? _messageViewer;
    private int _messageScrollRequest;
    private bool _sendOnEnter = true;
    private CallEngine? _callEngine;
    private DispatcherTimer? _callTimer;
    private string? _callSessionId;
    private string? _callPeerId;
    private string _callPeerTitle = "";
    private string _callId = "";
    private string _callMedia = "audio";
    private CallPhase _callPhase = CallPhase.Idle;
    private int _callJpegBusy;

    public HomeWindow(string account)
    {
        _account = account;
        _displayName = account;
        InitializeComponent();
        ApplyDisplayName(account);
        SessionList.ItemsSource = _sessions;
        MessageList.ItemsSource = _messages;
        GroupFriendList.ItemsSource = _groupFriends;
        SessionList.AddHandler(UIElement.PointerPressedEvent, new PointerEventHandler(OnSessionListPointerPressed), true);
        SessionList.AddHandler(UIElement.PointerMovedEvent, new PointerEventHandler(OnSessionListPointerMoved), true);
        SessionList.AddHandler(UIElement.PointerReleasedEvent, new PointerEventHandler(OnSessionListPointerReleased), true);
        SessionList.AddHandler(UIElement.PointerCanceledEvent, new PointerEventHandler(OnSessionListPointerCanceled), true);
        SessionList.AddHandler(UIElement.PointerCaptureLostEvent, new PointerEventHandler(OnSessionListPointerCaptureLost), true);
        MessageList.PointerWheelChanged += OnMessageListUserScroll;
        MessageList.AddHandler(UIElement.PointerPressedEvent, new PointerEventHandler(OnMessageListPointerPressed), true);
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
        StopCallWatch();
        EndCall(true, "");
        ChatCore.CallReceived -= OnCallReceived;
        ChatCore.StreamReceived -= OnStreamReceived;
        try
        {
            ChatCore.SetCallListening(false);
        }
        catch (Exception)
        {
        }
        _trayIcon?.Dispose();
        _trayIcon = null;
        App.Quit();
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
    private static extern IntPtr LoadCursor(IntPtr instance, int cursorName);

    [DllImport("user32.dll")]
    private static extern IntPtr SetCursor(IntPtr cursor);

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
            ApplyDisplayName(ChatCore.GetAccountName());
            LoadSendKeySetting();
            ShowCurrentPage();
            ShowPlaceholderPane();
            RefreshLists();
        }
        catch (Exception)
        {
        }
        try
        {
            ChatCore.CallReceived += OnCallReceived;
            ChatCore.StreamReceived += OnStreamReceived;
            ChatCore.SetCallListening(true);
            StartCallWatch();
        }
        catch (Exception)
        {
        }
    }

    private void ShowCurrentPage()
    {
        var settings = _nav == HomeNav.Settings;
        WorkspacePage.Visibility = settings ? Visibility.Collapsed : Visibility.Visible;
        SettingsPane.Visibility = settings ? Visibility.Visible : Visibility.Collapsed;
    }

    private void OnShowChats(object sender, RoutedEventArgs e)
    {
        _nav = HomeNav.Chats;
        ResetLanPull();
        SetNavState();
        ShowCurrentPage();
        if (string.IsNullOrEmpty(_selectedSessionId))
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
        ShowCurrentPage();
        ShowPlaceholderPane();
        RefreshLists();
    }

    private void OnShowGroups(object sender, RoutedEventArgs e)
    {
        _nav = HomeNav.Groups;
        ResetLanPull();
        SetNavState();
        ShowCurrentPage();
        ShowPlaceholderPane();
        RefreshLists();
    }

    private void OnShowLan(object sender, RoutedEventArgs e)
    {
        _nav = HomeNav.Lan;
        SetNavState();
        ShowCurrentPage();
        ShowPlaceholderPane();
        RefreshLists();
    }

    private void ShowPlaceholderPane()
    {
        _selectedSessionId = null;
        SessionList.SelectedItem = null;
        ChatTitle.Text = "";
        _messages.Clear();
        InputBox.Text = "";
        InputBox.IsEnabled = false;
        SendButton.IsEnabled = false;
        ImageButton.IsEnabled = false;
        VideoButton.IsEnabled = false;
        FileButton.IsEnabled = false;
        VoiceCallButton.IsEnabled = false;
        VideoCallButton.IsEnabled = false;
        StopChatTimer();
        _shownSessionId = null;
        _shownLastShownMs = 0;
        ChatPane.Visibility = Visibility.Collapsed;
        LanProfilePane.Visibility = Visibility.Collapsed;
        ContactProfilePane.Visibility = Visibility.Collapsed;
        GroupProfilePane.Visibility = Visibility.Collapsed;
        PlaceholderPane.Visibility = Visibility.Visible;
        _lanSessionId = null;
        _lanPeerTitle = "";
        _contactSessionId = null;
        _contactPeerTitle = "";
        _groupId = null;
        _groupTitle = "";
        LanProfileStatus.Text = "";
    }

    private void ShowChatPane()
    {
        PlaceholderPane.Visibility = Visibility.Collapsed;
        LanProfilePane.Visibility = Visibility.Collapsed;
        ContactProfilePane.Visibility = Visibility.Collapsed;
        GroupProfilePane.Visibility = Visibility.Collapsed;
        ChatPane.Visibility = Visibility.Visible;
    }

    private void ShowLanProfile(SessionItem item)
    {
        _lanSessionId = item.SessionId;
        _lanPeerTitle = item.Title;
        LanProfileAvatar.Text = FirstChar(item.Title);
        LanProfileName.Text = item.Title;
        LanProfileEndpoint.Text = item.EndpointText;
        LanProfileStatus.Text = "";
        LanProfileButton.Content = IsFriend(item.SessionId) ? "发送消息" : "添加到通讯录";
        PlaceholderPane.Visibility = Visibility.Collapsed;
        ChatPane.Visibility = Visibility.Collapsed;
        ContactProfilePane.Visibility = Visibility.Collapsed;
        GroupProfilePane.Visibility = Visibility.Collapsed;
        LanProfilePane.Visibility = Visibility.Visible;
    }

    private void ShowContactProfile(SessionItem item)
    {
        _contactSessionId = item.SessionId;
        _contactPeerTitle = item.Title;
        ContactProfileAvatar.Text = FirstChar(item.Title);
        ContactProfileName.Text = item.Title;
        ContactProfileId.Text = item.SessionId;
        PlaceholderPane.Visibility = Visibility.Collapsed;
        ChatPane.Visibility = Visibility.Collapsed;
        LanProfilePane.Visibility = Visibility.Collapsed;
        GroupProfilePane.Visibility = Visibility.Collapsed;
        ContactProfilePane.Visibility = Visibility.Visible;
    }

    private void ShowGroupProfile(SessionItem item)
    {
        _groupId = item.SessionId;
        _groupTitle = item.Title;
        GroupProfileAvatar.Text = FirstChar(item.Title);
        GroupProfileName.Text = item.Title;
        GroupProfileId.Text = item.SessionId;
        GroupProfileMembers.Text = item.Preview;
        var ownGroup = IsOwnGroup(item.SessionId);
        SetGroupNameButton.Visibility = ownGroup ? Visibility.Visible : Visibility.Collapsed;
        DeleteGroupButton.Visibility = ownGroup ? Visibility.Visible : Visibility.Collapsed;
        PlaceholderPane.Visibility = Visibility.Collapsed;
        ChatPane.Visibility = Visibility.Collapsed;
        LanProfilePane.Visibility = Visibility.Collapsed;
        ContactProfilePane.Visibility = Visibility.Collapsed;
        GroupProfilePane.Visibility = Visibility.Visible;
    }

    private bool IsOwnGroup(string groupId) =>
        groupId.StartsWith(_account + "_", StringComparison.Ordinal);

    private void OnSetGroupName(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrEmpty(_groupId) || !IsOwnGroup(_groupId))
        {
            return;
        }
        GroupNameBox.Text = _groupTitle;
        GroupNameStatus.Text = "";
        GroupNamePanel.Visibility = Visibility.Visible;
        GroupNameBox.Focus(FocusState.Programmatic);
    }

    private void OnCancelGroupName(object sender, RoutedEventArgs e)
    {
        GroupNamePanel.Visibility = Visibility.Collapsed;
        GroupNameStatus.Text = "";
    }

    private void OnSaveGroupName(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrEmpty(_groupId) || !IsOwnGroup(_groupId))
        {
            return;
        }
        try
        {
            var title = (GroupNameBox.Text ?? "").Trim();
            ChatCore.SetGroupTitle(_groupId, title);
            _groupTitle = title;
            GroupProfileAvatar.Text = FirstChar(title);
            GroupProfileName.Text = title;
            GroupNamePanel.Visibility = Visibility.Collapsed;
            GroupNameStatus.Text = "";
            RefreshLists();
        }
        catch (Exception ex)
        {
            GroupNameStatus.Text = ex.Message;
        }
    }

    private void OnDeleteGroup(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrEmpty(_groupId) || !IsOwnGroup(_groupId))
        {
            return;
        }
        DeleteGroupHint.Text = "确定删除群组 " + _groupTitle + "？";
        DeleteGroupStatus.Text = "";
        DeleteGroupPanel.Visibility = Visibility.Visible;
    }

    private void OnCancelDeleteGroup(object sender, RoutedEventArgs e)
    {
        DeleteGroupPanel.Visibility = Visibility.Collapsed;
        DeleteGroupStatus.Text = "";
    }

    private void OnConfirmDeleteGroup(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrEmpty(_groupId) || !IsOwnGroup(_groupId))
        {
            return;
        }
        try
        {
            ChatCore.DeleteGroup(_groupId);
            DeleteGroupPanel.Visibility = Visibility.Collapsed;
            DeleteGroupStatus.Text = "";
            ShowPlaceholderPane();
            RefreshLists();
        }
        catch (Exception ex)
        {
            DeleteGroupStatus.Text = ex.Message;
        }
    }

    private void OnGroupSendMessage(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrEmpty(_groupId))
        {
            return;
        }
        _nav = HomeNav.Chats;
        SetNavState();
        ShowCurrentPage();
        OpenChat(_groupId, _groupTitle);
        RefreshLists();
    }

    private void OnSetContactRemark(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrEmpty(_contactSessionId))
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
        if (string.IsNullOrEmpty(_contactSessionId))
        {
            return;
        }
        try
        {
            var remark = (RemarkBox.Text ?? "").Trim();
            ChatCore.AddFriend(_contactSessionId, remark);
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

    private void OnDeleteContact(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrEmpty(_contactSessionId))
        {
            return;
        }
        DeleteFriendHint.Text = "确定删除好友 " + _contactPeerTitle + "？";
        DeleteFriendStatus.Text = "";
        DeleteFriendPanel.Visibility = Visibility.Visible;
    }

    private void OnCancelDeleteFriend(object sender, RoutedEventArgs e)
    {
        DeleteFriendPanel.Visibility = Visibility.Collapsed;
        DeleteFriendStatus.Text = "";
    }

    private void OnConfirmDeleteFriend(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrEmpty(_contactSessionId))
        {
            return;
        }
        try
        {
            ChatCore.DeleteFriend(_contactSessionId);
            DeleteFriendPanel.Visibility = Visibility.Collapsed;
            DeleteFriendStatus.Text = "";
            ShowPlaceholderPane();
            RefreshLists();
        }
        catch (Exception ex)
        {
            DeleteFriendStatus.Text = ex.Message;
        }
    }

    private void OnContactSendMessage(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrEmpty(_contactSessionId))
        {
            return;
        }
        _nav = HomeNav.Chats;
        SetNavState();
        ShowCurrentPage();
        OpenChat(_contactSessionId, _contactPeerTitle);
        RefreshLists();
    }

    private bool IsFriend(string sessionId)
    {
        foreach (var friend in ChatCore.GetFriends())
        {
            if (friend.FriendId == sessionId)
            {
                return true;
            }
        }
        return false;
    }

    private void OnLanProfileAction(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrEmpty(_lanSessionId))
        {
            return;
        }
        try
        {
            if (IsFriend(_lanSessionId))
            {
                _nav = HomeNav.Chats;
                SetNavState();
                ShowCurrentPage();
                OpenChat(_lanSessionId, _lanPeerTitle);
                RefreshLists();
                return;
            }
            var remark = string.IsNullOrEmpty(_lanPeerTitle) ? _lanSessionId : _lanPeerTitle;
            ChatCore.AddFriend(_lanSessionId, remark);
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
        if (GroupNavButton.Content is FontIcon groupIcon)
        {
            groupIcon.Foreground = Brush(_nav == HomeNav.Groups ? "#07C160" : "#7A7A7A");
        }
        if (LanNavButton.Content is FontIcon lanIcon)
        {
            lanIcon.Foreground = Brush(_nav == HomeNav.Lan ? "#07C160" : "#7A7A7A");
        }
        SettingsNavIcon.Foreground = Brush(_nav == HomeNav.Settings ? "#07C160" : "#5A5A5A");
        ToolTipService.SetToolTip(AddButton, _nav == HomeNav.Groups ? "创建群组" : "添加好友");
    }

    private void OnSearchChanged(object sender, TextChangedEventArgs e) => ApplyFilter();

    private void OnToggleSettings(object sender, RoutedEventArgs e)
    {
        _nav = HomeNav.Settings;
        ResetLanPull();
        SetNavState();
        ShowCurrentPage();
        NameBox.Text = _displayName;
        SettingsStatus.Text = "";
        try
        {
            BlockStrangerBox.IsChecked = ChatCore.GetAccountSetting("block_stranger_message") == "1";
        }
        catch (Exception)
        {
            BlockStrangerBox.IsChecked = false;
        }
        LoadSendKeySetting();
        SendKeyBox.SelectedIndex = _sendOnEnter ? 0 : 1;
        LoadNicList();
        _ = LoadCallDevicesAsync();
        NameBox.Focus(FocusState.Programmatic);
    }

    private async Task LoadCallDevicesAsync()
    {
        try
        {
            await FillDeviceBoxAsync(AudioInBox, await CallDevices.ListAudioInputsAsync(), CallDevices.AudioInKey);
            await FillDeviceBoxAsync(AudioOutBox, await CallDevices.ListAudioOutputsAsync(), CallDevices.AudioOutKey);
            await FillDeviceBoxAsync(VideoInBox, await CallDevices.ListVideoInputsAsync(), CallDevices.VideoInKey);
        }
        catch (Exception ex)
        {
            SettingsStatus.Text = ex.Message;
        }
    }

    private static Task FillDeviceBoxAsync(ComboBox box, IReadOnlyList<CallDeviceItem> items, string key)
    {
        box.Items.Clear();
        var saved = CallDevices.ReadSetting(key);
        CallDeviceItem? selected = null;
        foreach (var item in items)
        {
            box.Items.Add(item);
            if (selected is null || item.Id == saved)
            {
                selected = item;
            }
        }
        box.SelectedItem = selected;
        return Task.CompletedTask;
    }

    private void LoadNicList()
    {
        NicBox.Items.Clear();
        try
        {
            var saved = ChatCore.GetAccountSetting("lan_adapter");
            ChatLanAdapter? selected = null;
            foreach (var adapter in ChatCore.GetLanAdapters())
            {
                NicBox.Items.Add(adapter);
                if (selected == null && (string.IsNullOrEmpty(saved) || adapter.Ipv4 == saved))
                {
                    selected = adapter;
                }
                if (adapter.Ipv4 == saved)
                {
                    selected = adapter;
                }
            }
            NicBox.SelectedItem = selected;
        }
        catch (Exception ex)
        {
            SettingsStatus.Text = ex.Message;
        }
    }

    private void OnSaveSettings(object sender, RoutedEventArgs e)
    {
        try
        {
            var name = (NameBox.Text ?? "").Trim();
            ChatCore.SetAccountName(name);
            ChatCore.SetAccountSetting("block_stranger_message",
                BlockStrangerBox.IsChecked == true ? "1" : "0");
            _sendOnEnter = SendKeyBox.SelectedIndex != 1;
            ChatCore.SetAccountSetting("send_on_enter", _sendOnEnter ? "1" : "0");
            ApplySendKeyHint();
            if (NicBox.SelectedItem is ChatLanAdapter adapter)
            {
                ChatCore.SetLanAdapter(adapter.Ipv4);
            }
            if (AudioInBox.SelectedItem is CallDeviceItem audioIn)
            {
                ChatCore.SetAccountSetting(CallDevices.AudioInKey, audioIn.Id);
            }
            if (AudioOutBox.SelectedItem is CallDeviceItem audioOut)
            {
                ChatCore.SetAccountSetting(CallDevices.AudioOutKey, audioOut.Id);
            }
            if (VideoInBox.SelectedItem is CallDeviceItem videoIn)
            {
                ChatCore.SetAccountSetting(CallDevices.VideoInKey, videoIn.Id);
            }
            ApplyDisplayName(name);
            SettingsStatus.Text = "";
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
        if (_nav == HomeNav.Groups)
        {
            OpenCreateGroup();
            return;
        }
        AddFriendStatus.Text = "";
        AddFriendPanel.Visibility = Visibility.Visible;
        FriendIdBox.Focus(FocusState.Programmatic);
    }

    private void OpenCreateGroup()
    {
        _fillingGroupFriends = true;
        _groupSelection.Clear();
        _groupFriends.Clear();
        try
        {
            foreach (var friend in ChatCore.GetFriends())
            {
                var title = string.IsNullOrEmpty(friend.DisplayName) ? friend.FriendId : friend.DisplayName;
                _groupFriends.Add(new SessionItem(friend.FriendId, title, friend.FriendId, ""));
            }
        }
        catch (Exception ex)
        {
            _fillingGroupFriends = false;
            CreateGroupStatus.Text = ex.Message;
            CreateGroupPanel.Visibility = Visibility.Visible;
            return;
        }
        _fillingGroupFriends = false;
        CreateGroupStatus.Text = _groupFriends.Count < 2 ? "好友不足，至少需要 2 位好友" : "";
        CreateGroupPanel.Visibility = Visibility.Visible;
    }

    private void OnGroupFriendChecked(object sender, RoutedEventArgs e)
    {
        if (_fillingGroupFriends || sender is not CheckBox box || box.Tag is not string id)
        {
            return;
        }
        _groupSelection.Add(id);
    }

    private void OnGroupFriendUnchecked(object sender, RoutedEventArgs e)
    {
        if (_fillingGroupFriends || sender is not CheckBox box || box.Tag is not string id)
        {
            return;
        }
        _groupSelection.Remove(id);
    }

    private void OnCancelCreateGroup(object sender, RoutedEventArgs e)
    {
        CreateGroupPanel.Visibility = Visibility.Collapsed;
        CreateGroupStatus.Text = "";
        _groupSelection.Clear();
    }

    private void OnCreateGroup(object sender, RoutedEventArgs e)
    {
        if (_groupSelection.Count < 2)
        {
            CreateGroupStatus.Text = "至少勾选2个人";
            return;
        }
        try
        {
            ChatCore.CreateGroup(string.Join(",", _groupSelection));
            CreateGroupStatus.Text = "";
            CreateGroupPanel.Visibility = Visibility.Collapsed;
            _groupSelection.Clear();
            RefreshLists();
        }
        catch (Exception ex)
        {
            CreateGroupStatus.Text = ex.Message;
        }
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
        if (sender is not ListView list || list.SelectedItem is not SessionItem item)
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
        if (_nav == HomeNav.Groups)
        {
            ShowGroupProfile(item);
            return;
        }
        if (_nav != HomeNav.Chats)
        {
            return;
        }
        if (item.SessionId == _selectedSessionId && ChatPane.Visibility == Visibility.Visible)
        {
            return;
        }
        OpenExistingChat(item.SessionId, item.Title);
    }

    private void OnChatContextRequested(UIElement sender, ContextRequestedEventArgs e)
    {
        e.Handled = true;
    }

    private void OnInputContextRequested(UIElement sender, ContextRequestedEventArgs e)
    {
        e.Handled = true;
        if (sender is not TextBox box || !box.IsEnabled)
        {
            return;
        }
        if (string.IsNullOrEmpty(box.SelectedText))
        {
            ShowPasteFlyout(box, e);
            return;
        }
        ShowCopyFlyout(box, e, box.SelectedText);
    }

    private void OnMessageContextRequested(UIElement sender, ContextRequestedEventArgs e)
    {
        e.Handled = true;
        if (sender is not TextBlock block || string.IsNullOrEmpty(block.SelectedText))
        {
            return;
        }
        ShowCopyFlyout(block, e, block.SelectedText);
    }

    private void ShowCopyFlyout(FrameworkElement target, ContextRequestedEventArgs e, string text)
    {
        var copy = new MenuFlyoutItem { Text = "复制" };
        copy.Click += (_, _) =>
        {
            var package = new DataPackage();
            package.SetText(text);
            Clipboard.SetContent(package);
        };
        ShowMenuFlyout(target, e, copy);
    }

    private void ShowPasteFlyout(TextBox box, ContextRequestedEventArgs e)
    {
        var paste = new MenuFlyoutItem { Text = "粘贴" };
        paste.Click += async (_, _) => await PasteIntoChatAsync(box);
        ShowMenuFlyout(box, e, paste);
    }

    private void ShowMenuFlyout(FrameworkElement target, ContextRequestedEventArgs e, MenuFlyoutItem item)
    {
        if (!e.TryGetPosition(target, out var point))
        {
            point = new Point(0, 0);
        }
        var flyout = new MenuFlyout();
        flyout.Items.Add(item);
        flyout.Opened += (_, _) => ForceArrowCursor();
        flyout.Closed += (_, _) => ForceArrowCursor();
        flyout.ShowAt(target, point);
        ForceArrowCursor();
    }

    private void ForceArrowCursor()
    {
        SetArrowCursor();
        DispatcherQueue.TryEnqueue(SetArrowCursor);
        var ticks = 0;
        var timer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(16) };
        timer.Tick += (_, _) =>
        {
            SetArrowCursor();
            ticks++;
            if (ticks >= 30)
            {
                timer.Stop();
            }
        };
        timer.Start();
    }

    private static void SetArrowCursor()
    {
        const int arrowCursor = 32512;
        var cursor = LoadCursor(IntPtr.Zero, arrowCursor);
        if (cursor != IntPtr.Zero)
        {
            SetCursor(cursor);
        }
    }

    private async void OnInputPaste(object sender, TextControlPasteEventArgs e)
    {
        try
        {
            var content = Clipboard.GetContent();
            if (!content.Contains(StandardDataFormats.Bitmap) &&
                !content.Contains(StandardDataFormats.StorageItems))
            {
                return;
            }
            e.Handled = true;
            if (sender is TextBox box)
            {
                await PasteIntoChatAsync(box);
            }
        }
        catch (Exception)
        {
        }
    }

    private async Task PasteIntoChatAsync(TextBox box)
    {
        try
        {
            var content = Clipboard.GetContent();
            if (content.Contains(StandardDataFormats.Bitmap))
            {
                await SendClipboardImageAsync(content);
                return;
            }
            if (content.Contains(StandardDataFormats.StorageItems))
            {
                var items = await content.GetStorageItemsAsync();
                foreach (var item in items)
                {
                    if (item is StorageFile file && IsImageFile(file.Name))
                    {
                        await SendChatFileAsync(file.Path);
                        return;
                    }
                }
            }
            box.PasteFromClipboard();
        }
        catch (Exception)
        {
        }
    }

    private async Task SendClipboardImageAsync(DataPackageView content)
    {
        var streamRef = await content.GetBitmapAsync();
        using var input = await streamRef.OpenReadAsync();
        var decoder = await BitmapDecoder.CreateAsync(input);
        var pixels = await decoder.GetPixelDataAsync();
        using var output = new InMemoryRandomAccessStream();
        var encoder = await BitmapEncoder.CreateAsync(BitmapEncoder.PngEncoderId, output);
        encoder.SetPixelData(decoder.BitmapPixelFormat, decoder.BitmapAlphaMode,
            decoder.PixelWidth, decoder.PixelHeight, decoder.DpiX, decoder.DpiY,
            pixels.DetachPixelData());
        await encoder.FlushAsync();
        output.Seek(0);
        var reader = new DataReader(output);
        await reader.LoadAsync((uint)output.Size);
        var bytes = new byte[output.Size];
        reader.ReadBytes(bytes);
        await SendChatBytesAsync(bytes);
    }

    private async Task SendChatFileAsync(string path)
    {
        if (string.IsNullOrEmpty(_selectedSessionId) || string.IsNullOrEmpty(path))
        {
            return;
        }
        var sessionId = _selectedSessionId;
        var name = Path.GetFileName(path);
        await SendOutgoingAsync(sessionId, path, MediaPreview(name),
            () => ChatCore.SendFile(sessionId, path), true);
    }

    private async Task SendChatBytesAsync(byte[] bytes)
    {
        if (string.IsNullOrEmpty(_selectedSessionId) || bytes.Length == 0)
        {
            return;
        }
        var sessionId = _selectedSessionId;
        await SendOutgoingAsync(sessionId, "", "[图片]",
            () => ChatCore.SendBytes(sessionId, bytes), true);
    }

    private static bool IsImageFile(string name)
    {
        var ext = Path.GetExtension(name);
        return ext.Equals(".jpg", StringComparison.OrdinalIgnoreCase) ||
               ext.Equals(".jpeg", StringComparison.OrdinalIgnoreCase) ||
               ext.Equals(".png", StringComparison.OrdinalIgnoreCase) ||
               ext.Equals(".gif", StringComparison.OrdinalIgnoreCase) ||
               ext.Equals(".bmp", StringComparison.OrdinalIgnoreCase) ||
               ext.Equals(".webp", StringComparison.OrdinalIgnoreCase);
    }

    private void LoadSendKeySetting()
    {
        try
        {
            _sendOnEnter = ChatCore.GetAccountSetting("send_on_enter") != "0";
        }
        catch (Exception)
        {
            _sendOnEnter = true;
        }
        ApplySendKeyHint();
    }

    private void ApplySendKeyHint()
    {
        ToolTipService.SetToolTip(SendButton,
            _sendOnEnter ? "Enter 发送，Shift+Enter 换行" : "Shift+Enter 发送，Enter 换行");
    }

    private void OnInputPreviewKeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (e.Key != VirtualKey.Enter)
        {
            return;
        }
        var shift = IsKeyDown(VirtualKey.Shift);
        var send = _sendOnEnter ? !shift : shift;
        if (!send)
        {
            return;
        }
        e.Handled = true;
        OnSend(SendButton, new RoutedEventArgs());
    }

    private static bool IsKeyDown(VirtualKey key) =>
        InputKeyboardSource.GetKeyStateForCurrentThread(key).HasFlag(CoreVirtualKeyStates.Down);

    private async void OnSend(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrEmpty(_selectedSessionId))
        {
            return;
        }
        var body = (InputBox.Text ?? "").Trim();
        if (body.Length == 0)
        {
            return;
        }
        var sessionId = _selectedSessionId;
        InputBox.Text = "";
        await SendOutgoingAsync(sessionId, body, body,
            () => ChatCore.SendMessage(sessionId, body), false);
    }

    private async Task SendOutgoingAsync(string sessionId, string body, string preview,
        Action send, bool mergeAfterSend)
    {
        var session = EnsureSessionData(sessionId, ChatTitle.Text);
        EnsureHistoryLoaded(session);
        var record = session.Add(_account, body, NowMs(), 0, "");
        session.Preview = preview;
        session.UpdatedAtMs = record.SentAtMs;
        if (_selectedSessionId == sessionId && ChatPane.Visibility == Visibility.Visible)
        {
            _messageUserScrollAt = DateTime.MinValue;
            _pinMessagesToEnd = true;
            AppendVisibleMessage(session, record);
        }
        TouchSessionList(session);
        var failed = false;
        await Task.Run(() =>
        {
            try
            {
                send();
            }
            catch (Exception)
            {
                failed = true;
            }
        });
        record.Status = failed ? 2 : 1;
        record.View?.ApplyStatus(record.Status, record.Via, true);
        if (mergeAfterSend)
        {
            MergeHistoryFromDb(session);
        }
    }

    private void RefreshLists()
    {
        if (_nav == HomeNav.Settings)
        {
            return;
        }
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
            try
            {
                foreach (var user in ChatCore.GetLanUsers())
                {
                    var title = string.IsNullOrEmpty(user.DisplayName) ? user.ClientId : user.DisplayName;
                    _allSessions.Add(new SessionItem(user.ClientId, title, user.ClientId, "", user.LanIpv4, user.LanPort));
                }
            }
            catch (Exception)
            {
            }
        }
        else if (_nav == HomeNav.Groups)
        {
            foreach (var group in ChatCore.GetGroups())
            {
                var title = string.IsNullOrEmpty(group.Title) ? group.GroupId : group.Title;
                _allSessions.Add(new SessionItem(group.GroupId, title, group.Members, ""));
            }
        }
        else
        {
            foreach (var conversation in ChatCore.GetSessions())
            {
                var sessionId = conversation.SessionId.ToString();
                var preview = string.IsNullOrEmpty(conversation.LastMessage) ? "暂无消息" : PreviewText(conversation.LastMessage);
                var session = EnsureSessionData(sessionId, conversation.Title);
                session.Title = conversation.Title;
                session.Preview = preview;
                session.UpdatedAtMs = conversation.UpdatedAtMs;
                _allSessions.Add(new SessionItem(
                    sessionId,
                    conversation.Title,
                    preview,
                    FormatListTime(conversation.UpdatedAtMs)));
            }
        }
        ApplyFilter();
    }

    private void UpdateChatSessions()
    {
        if (_nav != HomeNav.Chats)
        {
            return;
        }
        var next = new List<SessionItem>();
        foreach (var conversation in ChatCore.GetSessions())
        {
            var sessionId = conversation.SessionId.ToString();
            var preview = string.IsNullOrEmpty(conversation.LastMessage) ? "暂无消息" : PreviewText(conversation.LastMessage);
            var timeText = FormatListTime(conversation.UpdatedAtMs);
            var session = EnsureSessionData(sessionId, conversation.Title);
            session.Title = conversation.Title;
            if (!string.IsNullOrEmpty(conversation.LastMessage))
            {
                session.Preview = preview;
            }
            if (conversation.UpdatedAtMs > 0)
            {
                session.UpdatedAtMs = conversation.UpdatedAtMs;
            }
            SessionItem? existing = null;
            foreach (var item in _allSessions)
            {
                if (item.SessionId == sessionId)
                {
                    existing = item;
                    break;
                }
            }
            if (existing is null)
            {
                existing = new SessionItem(sessionId, conversation.Title, preview, timeText);
            }
            else
            {
                existing.Update(conversation.Title, preview, timeText);
            }
            next.Add(existing);
        }
        _allSessions.Clear();
        _allSessions.AddRange(next);
        SyncVisibleSessions();
    }

    private void SyncVisibleSessions()
    {
        var query = (SearchBox.Text ?? "").Trim();
        var visible = new List<SessionItem>();
        foreach (var item in _allSessions)
        {
            if (query.Length == 0 ||
                item.Title.Contains(query, StringComparison.OrdinalIgnoreCase) ||
                item.SessionId.Contains(query, StringComparison.OrdinalIgnoreCase) ||
                item.Preview.Contains(query, StringComparison.OrdinalIgnoreCase))
            {
                visible.Add(item);
            }
        }
        for (var i = _sessions.Count - 1; i >= 0; --i)
        {
            if (!visible.Contains(_sessions[i]))
            {
                _sessions.RemoveAt(i);
            }
        }
        for (var i = 0; i < visible.Count; ++i)
        {
            if (i < _sessions.Count && ReferenceEquals(_sessions[i], visible[i]))
            {
                continue;
            }
            var current = _sessions.IndexOf(visible[i]);
            if (current >= 0)
            {
                _sessions.Move(current, i);
            }
            else
            {
                _sessions.Insert(i, visible[i]);
            }
        }
        while (_sessions.Count > visible.Count)
        {
            _sessions.RemoveAt(_sessions.Count - 1);
        }
        if (string.IsNullOrEmpty(_selectedSessionId))
        {
            return;
        }
        if (SessionList.SelectedItem is SessionItem selected &&
            selected.SessionId == _selectedSessionId)
        {
            return;
        }
        foreach (var item in _sessions)
        {
            if (item.SessionId == _selectedSessionId)
            {
                if (!ReferenceEquals(SessionList.SelectedItem, item))
                {
                    SessionList.SelectedItem = item;
                }
                break;
            }
        }
    }

    private void ApplyFilter()
    {
        SyncVisibleSessions();
    }

    private void OpenChat(string obj, string title)
    {
        OpenExistingChat(ChatCore.EnsureSession(obj), title);
    }

    private void OpenExistingChat(string sessionId, string title)
    {
        ShowChatPane();
        _selectedSessionId = sessionId;
        ChatTitle.Text = title;
        InputBox.IsEnabled = true;
        SendButton.IsEnabled = true;
        ImageButton.IsEnabled = true;
        VideoButton.IsEnabled = true;
        FileButton.IsEnabled = true;
        var direct = IsDirectSession(sessionId);
        VoiceCallButton.IsEnabled = direct;
        VideoCallButton.IsEnabled = direct;
        if (_shownSessionId != sessionId || _messages.Count == 0)
        {
            ShowSessionHistory(sessionId);
        }
        else
        {
            ScrollMessagesToEnd();
        }
        StartChatTimer();
    }

    private ChatSessionData EnsureSessionData(string sessionId, string title)
    {
        if (_sessionBook.Sessions.TryGetValue(sessionId, out var session))
        {
            if (!string.IsNullOrEmpty(title))
            {
                session.Title = title;
            }
            return session;
        }
        session = new ChatSessionData(sessionId, title);
        _sessionBook.Sessions[sessionId] = session;
        return session;
    }

    private void EnsureHistoryLoaded(ChatSessionData session)
    {
        if (session.HistoryLoaded)
        {
            return;
        }
        foreach (var message in ChatCore.GetMessages(session.SessionId))
        {
            if (IsCallBody(message.Body))
            {
                continue;
            }
            session.Add(message.SenderId, message.Body, message.SentAtMs, message.Status, message.Via);
        }
        session.HistoryLoaded = true;
        if (session.History.Count > 0)
        {
            var last = session.History.Values.Last();
            session.Preview = PreviewText(last.Body);
            session.UpdatedAtMs = last.SentAtMs;
        }
    }

    private void ShowSessionHistory(string sessionId)
    {
        var session = EnsureSessionData(sessionId, ChatTitle.Text);
        EnsureHistoryLoaded(session);
        if (_shownSessionId == sessionId)
        {
            foreach (var record in session.History.Values)
            {
                if (record.View is null || !_messages.Contains(record.View))
                {
                    AppendVisibleMessage(session, record, false);
                }
            }
            _messageUserScrollAt = DateTime.MinValue;
            ScrollMessagesToEnd();
            return;
        }
        _messages.Clear();
        _shownSessionId = sessionId;
        _shownLastShownMs = 0;
        _messageUserScrollAt = DateTime.MinValue;
        foreach (var record in session.History.Values)
        {
            record.View = null;
            AppendVisibleMessage(session, record, false);
        }
        ScrollMessagesToEnd();
    }

    private void AppendVisibleMessage(ChatSessionData session, ChatHistoryRecord record,
        bool scroll = true)
    {
        var showTime = _shownLastShownMs == 0 ||
                       record.SentAtMs - _shownLastShownMs >= 5 * 60 * 1000;
        if (showTime)
        {
            _shownLastShownMs = record.SentAtMs;
        }
        var mine = record.SenderId == _account;
        record.View = new MessageItem(
            record.Body,
            FirstChar(mine ? _displayName : session.Title),
            FirstChar(_displayName),
            FormatChatTime(record.SentAtMs),
            mine,
            showTime,
            record.Status,
            record.Via);
        _messages.Add(record.View);
        if (scroll)
        {
            ScrollMessagesToEnd();
        }
    }

    private void OnMessageImageOpened(object sender, RoutedEventArgs e)
    {
        if (_pinMessagesToEnd)
        {
            ScrollMessagesToEnd();
        }
    }

    private void ScrollMessagesToEnd()
    {
        if (_messages.Count == 0)
        {
            return;
        }
        _pinMessagesToEnd = true;
        var request = ++_messageScrollRequest;
        var waits = 0;
        void Step()
        {
            if (request != _messageScrollRequest)
            {
                return;
            }
            MessageList.UpdateLayout();
            var ready = MessageList.ContainerFromIndex(_messages.Count - 1) is FrameworkElement element &&
                        element.ActualHeight > 1;
            waits++;
            if (!ready && waits < 8)
            {
                DispatcherQueue.TryEnqueue(Step);
                return;
            }
            _messageProgrammaticScroll = true;
            ApplyMessageScrollToEnd();
            _messageProgrammaticScroll = false;
        }
        DispatcherQueue.TryEnqueue(Step);
    }

    private void ApplyMessageScrollToEnd()
    {
        EnsureMessageScrollHook();
        MessageList.UpdateLayout();
        var viewer = _messageViewer ?? FindScrollViewer(MessageList);
        if (viewer is not null)
        {
            viewer.ChangeView(null, viewer.ScrollableHeight, null, true);
            return;
        }
        if (_messages.Count > 0)
        {
            MessageList.ScrollIntoView(_messages[^1]);
        }
    }

    private void EnsureMessageScrollHook()
    {
        if (_messageViewer is not null)
        {
            return;
        }
        _messageViewer = FindScrollViewer(MessageList);
        if (_messageViewer is null)
        {
            return;
        }
        _messageViewer.ViewChanged += OnMessageViewerChanged;
    }

    private void OnMessageListUserScroll(object sender, PointerRoutedEventArgs e) =>
        MarkMessageUserScroll();

    private void OnMessageListPointerPressed(object sender, PointerRoutedEventArgs e)
    {
        if (IsScrollBarSource(e.OriginalSource as DependencyObject))
        {
            MarkMessageUserScroll();
        }
    }

    private void OnMessageViewerChanged(object? sender, ScrollViewerViewChangedEventArgs e)
    {
        EnsureMessageScrollHook();
        var viewer = _messageViewer ?? FindScrollViewer(MessageList);
        var extent = viewer?.ExtentHeight ?? 0;
        if (_messageProgrammaticScroll)
        {
            _messageExtentHeight = extent;
            return;
        }
        if (_pinMessagesToEnd && extent > _messageExtentHeight + 1)
        {
            _messageExtentHeight = extent;
            ScrollMessagesToEnd();
            return;
        }
        _messageExtentHeight = extent;
        if (IsMessageNearBottom())
        {
            _pinMessagesToEnd = true;
            return;
        }
        _pinMessagesToEnd = false;
        MarkMessageUserScroll();
    }

    private void MarkMessageUserScroll()
    {
        _pinMessagesToEnd = IsMessageNearBottom();
        _messageUserScrollAt = DateTime.UtcNow;
    }

    private bool IsMessageNearBottom()
    {
        EnsureMessageScrollHook();
        var viewer = _messageViewer ?? FindScrollViewer(MessageList);
        if (viewer is null)
        {
            return true;
        }
        return viewer.ScrollableHeight - viewer.VerticalOffset <= 24;
    }

    private bool MessageScrollIdle()
    {
        return (DateTime.UtcNow - _messageUserScrollAt).TotalSeconds >= 3;
    }

    private static bool IsScrollBarSource(DependencyObject? source)
    {
        while (source is not null)
        {
            if (source is ScrollBar)
            {
                return true;
            }
            source = VisualTreeHelper.GetParent(source);
        }
        return false;
    }

    private bool MergeHistoryFromDb(ChatSessionData session)
    {
        EnsureHistoryLoaded(session);
        var records = session.History.Values.ToList();
        var used = new bool[records.Count];
        var changed = false;
        foreach (var message in ChatCore.GetMessages(session.SessionId))
        {
            if (TryConsumeCallMessage(message))
            {
                continue;
            }
            var matchIndex = -1;
            for (var i = 0; i < records.Count; ++i)
            {
                if (used[i] || records[i].SenderId != message.SenderId)
                {
                    continue;
                }
                var sameBody = records[i].Body == message.Body;
                var sameTime = records[i].SentAtMs == message.SentAtMs;
                var localMedia = string.IsNullOrEmpty(records[i].Body) ||
                                 (!records[i].Body.StartsWith('{') && message.Body.StartsWith('{'));
                if (sameBody || sameTime || (localMedia && records[i].SenderId == _account))
                {
                    matchIndex = i;
                    break;
                }
            }
            if (matchIndex >= 0)
            {
                used[matchIndex] = true;
                var match = records[matchIndex];
                match.Status = message.Status;
                match.Via = message.Via;
                match.View?.ApplyStatus(match.Status, match.Via, match.SenderId == _account);
                if (match.Body != message.Body)
                {
                    match.Body = message.Body;
                    session.Preview = PreviewText(message.Body);
                    if (_shownSessionId == session.SessionId)
                    {
                        ReplaceVisibleMessage(session, match);
                    }
                    changed = true;
                }
                continue;
            }
            var added = session.Add(message.SenderId, message.Body, message.SentAtMs,
                message.Status, message.Via);
            session.Preview = PreviewText(message.Body);
            session.UpdatedAtMs = message.SentAtMs;
            if (_shownSessionId == session.SessionId && ChatPane.Visibility == Visibility.Visible)
            {
                AppendVisibleMessage(session, added, MessageScrollIdle());
            }
            changed = true;
        }
        return changed;
    }

    private void ReplaceVisibleMessage(ChatSessionData session, ChatHistoryRecord record)
    {
        if (record.View is null)
        {
            return;
        }
        var index = _messages.IndexOf(record.View);
        if (index < 0)
        {
            return;
        }
        var mine = record.SenderId == _account;
        record.View = new MessageItem(
            record.Body,
            FirstChar(mine ? _displayName : session.Title),
            FirstChar(_displayName),
            FormatChatTime(record.SentAtMs),
            mine,
            record.View.TimeVisibility == Visibility.Visible,
            record.Status,
            record.Via);
        _messages[index] = record.View;
        if (_pinMessagesToEnd)
        {
            ScrollMessagesToEnd();
        }
    }

    private void TouchSessionList(ChatSessionData session)
    {
        if (_nav != HomeNav.Chats)
        {
            return;
        }
        SessionItem? item = null;
        foreach (var current in _allSessions)
        {
            if (current.SessionId == session.SessionId)
            {
                item = current;
                break;
            }
        }
        if (item is null)
        {
            item = new SessionItem(session.SessionId, session.Title,
                string.IsNullOrEmpty(session.Preview) ? "暂无消息" : session.Preview,
                FormatListTime(session.UpdatedAtMs));
            _allSessions.Insert(0, item);
        }
        else
        {
            item.Update(session.Title,
                string.IsNullOrEmpty(session.Preview) ? "暂无消息" : session.Preview,
                FormatListTime(session.UpdatedAtMs));
            var allIndex = _allSessions.IndexOf(item);
            if (allIndex > 0)
            {
                _allSessions.RemoveAt(allIndex);
                _allSessions.Insert(0, item);
            }
        }
        SyncVisibleSessions();
    }

    private static long NowMs() => DateTimeOffset.UtcNow.ToUnixTimeMilliseconds();

    private static string PreviewText(string body)
    {
        if (string.IsNullOrEmpty(body))
        {
            return "暂无消息";
        }
        if (IsCallBody(body))
        {
            return "通话";
        }
        if (body[0] != '{')
        {
            return body;
        }
        try
        {
            using var document = JsonDocument.Parse(body);
            var root = document.RootElement;
            var kind = root.TryGetProperty("kind", out var kindValue) ? kindValue.GetString() ?? "" : "";
            var name = root.TryGetProperty("name", out var nameValue) ? nameValue.GetString() ?? "" : "";
            var preview = MediaPreview(kind, name);
            if (root.TryGetProperty("receiving", out var receivingValue) &&
                receivingValue.ValueKind == JsonValueKind.True &&
                root.TryGetProperty("progress", out var progressValue) &&
                progressValue.TryGetInt32(out var progress))
            {
                preview += " " + progress + "%";
            }
            return preview;
        }
        catch (Exception)
        {
            return body;
        }
    }

    private static string MediaPreview(string name) => MediaPreview(FileKind(name), name);

    private static string MediaPreview(string kind, string name)
    {
        if (kind == "image")
        {
            return "[图片] " + name;
        }
        if (kind == "video")
        {
            return "[视频] " + name;
        }
        if (kind == "audio")
        {
            return "[音频] " + name;
        }
        return "[文件] " + name;
    }

    private static string FileKind(string name)
    {
        var ext = Path.GetExtension(name);
        if (ext.Equals(".jpg", StringComparison.OrdinalIgnoreCase) ||
            ext.Equals(".jpeg", StringComparison.OrdinalIgnoreCase) ||
            ext.Equals(".png", StringComparison.OrdinalIgnoreCase) ||
            ext.Equals(".gif", StringComparison.OrdinalIgnoreCase) ||
            ext.Equals(".bmp", StringComparison.OrdinalIgnoreCase) ||
            ext.Equals(".webp", StringComparison.OrdinalIgnoreCase))
        {
            return "image";
        }
        if (ext.Equals(".mp4", StringComparison.OrdinalIgnoreCase) ||
            ext.Equals(".wmv", StringComparison.OrdinalIgnoreCase) ||
            ext.Equals(".mov", StringComparison.OrdinalIgnoreCase) ||
            ext.Equals(".avi", StringComparison.OrdinalIgnoreCase) ||
            ext.Equals(".mkv", StringComparison.OrdinalIgnoreCase) ||
            ext.Equals(".webm", StringComparison.OrdinalIgnoreCase))
        {
            return "video";
        }
        return "file";
    }

    private bool IsDirectSession(string sessionId)
    {
        try
        {
            var obj = ChatCore.GetSessionObj(sessionId);
            return obj.Length >= 6 && obj.All(char.IsDigit);
        }
        catch (Exception)
        {
            return false;
        }
    }

    private void OnVoiceCall(object sender, RoutedEventArgs e) => StartOutgoingCall(false);

    private void OnVideoCall(object sender, RoutedEventArgs e) => StartOutgoingCall(true);

    private void StartOutgoingCall(bool video)
    {
        if (_callPhase != CallPhase.Idle || _selectedSessionId is null || !IsDirectSession(_selectedSessionId))
        {
            return;
        }
        string peerId;
        try
        {
            peerId = ChatCore.GetSessionObj(_selectedSessionId);
        }
        catch (Exception)
        {
            return;
        }
        _callSessionId = _selectedSessionId;
        _callPeerId = peerId;
        _callPeerTitle = string.IsNullOrWhiteSpace(ChatTitle.Text) ? peerId : ChatTitle.Text;
        _callId = Guid.NewGuid().ToString("N");
        _callMedia = video ? "video" : "audio";
        _callPhase = CallPhase.Outgoing;
        ShowCallOverlay("正在呼叫…", incoming: false);
        SendCallSignal("invite");
        ArmCallTimer(45, OnCallTimeout);
    }

    private void OnCallReceived(string accountId, string action, string callId, string media)
    {
        DispatcherQueue.TryEnqueue(() => HandleCallSignal(accountId, action, callId, media));
    }

    private void StartCallWatch()
    {
        if (_callWatchTimer is null)
        {
            _callWatchTimer = new DispatcherTimer { Interval = TimeSpan.FromSeconds(1) };
            _callWatchTimer.Tick += OnCallWatchTick;
        }
        _callWatchTimer.Start();
    }

    private void StopCallWatch()
    {
        _callWatchTimer?.Stop();
    }

    private void OnCallWatchTick(object? sender, object e)
    {
        try
        {
            foreach (var session in ChatCore.GetSessions())
            {
                foreach (var message in ChatCore.GetMessages(session.SessionId.ToString()))
                {
                    TryConsumeCallMessage(message);
                }
            }
        }
        catch (Exception)
        {
        }
    }

    private static bool IsCallBody(string body) =>
        body.StartsWith("HP2PCALL\n", StringComparison.Ordinal) ||
        body.StartsWith("HP2PCALL\r\n", StringComparison.Ordinal);

    private bool TryConsumeCallMessage(ChatMessage message)
    {
        if (!IsCallBody(message.Body))
        {
            return false;
        }
        if (message.SenderId == _account)
        {
            return true;
        }
        var age = NowMs() - message.SentAtMs;
        if (age > 60_000)
        {
            return true;
        }
        var text = message.Body.Replace("\r\n", "\n");
        var parts = text.Split('\n');
        if (parts.Length < 4)
        {
            return true;
        }
        HandleCallSignal(message.SenderId, parts[1], parts[2], parts[3]);
        return true;
    }

    private void OnStreamReceived(string accountId, int kind, byte[] data)
    {
        DispatcherQueue.TryEnqueue(() => HandleRemoteStream(accountId, kind, data));
    }

    private void HandleCallSignal(string accountId, string action, string callId, string media)
    {
        var key = accountId + "|" + action + "|" + callId;
        if (!_seenCallSignals.Add(key))
        {
            return;
        }
        if (_callPhase == CallPhase.Idle)
        {
            if (action != "invite")
            {
                return;
            }
            string sessionId;
            try
            {
                sessionId = ChatCore.EnsureSession(accountId);
            }
            catch (Exception)
            {
                return;
            }
            _callSessionId = sessionId;
            _callPeerId = accountId;
            _callPeerTitle = PeerTitle(accountId);
            _callId = callId;
            _callMedia = media == "video" ? "video" : "audio";
            _callPhase = CallPhase.Incoming;
            ShowCallOverlay(_callMedia == "video" ? "邀请你视频通话" : "邀请你语音通话", incoming: true);
            ArmCallTimer(45, OnCallTimeout);
            return;
        }
        if (!string.Equals(_callPeerId, accountId, StringComparison.Ordinal) ||
            !string.Equals(_callId, callId, StringComparison.Ordinal))
        {
            if (action == "invite")
            {
                ReplyBusy(accountId, callId, media);
            }
            return;
        }
        if (action == "accept" && _callPhase == CallPhase.Outgoing)
        {
            _ = BeginActiveCallAsync();
            return;
        }
        if (action == "reject")
        {
            EndCall(false, "对方已拒绝");
            return;
        }
        if (action == "busy")
        {
            EndCall(false, "对方忙线中");
            return;
        }
        if (action == "hangup")
        {
            EndCall(false, "通话已结束");
        }
    }

    private void HandleRemoteStream(string accountId, int kind, byte[] data)
    {
        if (_callPhase != CallPhase.Active || !string.Equals(_callPeerId, accountId, StringComparison.Ordinal))
        {
            return;
        }
        if (kind == CallEngine.AudioKind)
        {
            _callEngine?.PushRemoteAudio(data);
            return;
        }
        if (kind != CallEngine.VideoKind || data.Length < 3)
        {
            return;
        }
        if (Interlocked.CompareExchange(ref _callJpegBusy, 1, 0) != 0)
        {
            return;
        }
        _ = ShowCallJpegAsync(RemoteVideoImage, data, hideAudioPane: true);
    }

    private async void OnAcceptCall(object sender, RoutedEventArgs e)
    {
        if (_callPhase != CallPhase.Incoming)
        {
            return;
        }
        SendCallSignal("accept");
        await BeginActiveCallAsync();
    }

    private void OnRejectCall(object sender, RoutedEventArgs e)
    {
        if (_callPhase != CallPhase.Incoming)
        {
            return;
        }
        EndCall(true, "已拒绝", "reject");
    }

    private void OnHangupCall(object sender, RoutedEventArgs e)
    {
        EndCall(true, "通话已结束");
    }

    private async Task BeginActiveCallAsync()
    {
        if (_callPeerId is null || _callPhase == CallPhase.Active)
        {
            return;
        }
        _callPhase = CallPhase.Active;
        StopCallTimer();
        ShowCallOverlay(_callMedia == "video" ? "视频通话中" : "语音通话中", incoming: false);
        try
        {
            _callEngine = new CallEngine(
                _callPeerId,
                _callMedia == "video",
                CallDevices.ReadSetting(CallDevices.AudioInKey),
                CallDevices.ReadSetting(CallDevices.AudioOutKey),
                CallDevices.ReadSetting(CallDevices.VideoInKey));
            _callEngine.LocalJpeg += OnLocalJpeg;
            await _callEngine.StartAsync();
        }
        catch (Exception ex)
        {
            EndCall(true, string.IsNullOrWhiteSpace(ex.Message) ? "无法开始通话" : ex.Message);
        }
    }

    private void OnLocalJpeg(byte[] jpeg)
    {
        DispatcherQueue.TryEnqueue(() => _ = ShowCallJpegAsync(LocalVideoImage, jpeg, hideAudioPane: false));
    }

    private async Task ShowCallJpegAsync(Image target, byte[] jpeg, bool hideAudioPane)
    {
        try
        {
            using var stream = new InMemoryRandomAccessStream();
            using (var writer = new DataWriter(stream))
            {
                writer.WriteBytes(jpeg);
                await writer.StoreAsync();
                await writer.FlushAsync();
                writer.DetachStream();
            }
            stream.Seek(0);
            var image = new BitmapImage();
            await image.SetSourceAsync(stream);
            target.Source = image;
            if (hideAudioPane)
            {
                CallAudioPane.Visibility = Visibility.Collapsed;
                RemoteVideoImage.Visibility = Visibility.Visible;
            }
        }
        catch (Exception)
        {
        }
        finally
        {
            if (hideAudioPane)
            {
                Interlocked.Exchange(ref _callJpegBusy, 0);
            }
        }
    }

    private void EndCall(bool notifyPeer, string status, string action = "hangup")
    {
        StopCallTimer();
        if (notifyPeer && _callPhase != CallPhase.Idle)
        {
            SendCallSignal(action);
        }
        if (_callEngine is not null)
        {
            _callEngine.LocalJpeg -= OnLocalJpeg;
            _callEngine.Dispose();
            _callEngine = null;
        }
        _callPhase = CallPhase.Idle;
        _callSessionId = null;
        _callPeerId = null;
        _callId = "";
        RemoteVideoImage.Source = null;
        LocalVideoImage.Source = null;
        Interlocked.Exchange(ref _callJpegBusy, 0);
        if (string.IsNullOrEmpty(status))
        {
            CallOverlay.Visibility = Visibility.Collapsed;
            return;
        }
        CallStatusText.Text = status;
        CallAcceptButton.Visibility = Visibility.Collapsed;
        CallRejectButton.Visibility = Visibility.Collapsed;
        CallHangupButton.Visibility = Visibility.Collapsed;
        CallOverlay.Visibility = Visibility.Visible;
        ArmCallTimer(2, () => CallOverlay.Visibility = Visibility.Collapsed);
    }

    private void ShowCallOverlay(string status, bool incoming)
    {
        var video = _callMedia == "video";
        CallPeerText.Text = _callPeerTitle;
        CallAvatarText.Text = FirstChar(_callPeerTitle);
        CallStatusText.Text = status;
        CallAudioPane.Visibility = Visibility.Visible;
        RemoteVideoImage.Visibility = video ? Visibility.Visible : Visibility.Collapsed;
        LocalPreviewBorder.Visibility = video ? Visibility.Visible : Visibility.Collapsed;
        CallAcceptButton.Visibility = incoming ? Visibility.Visible : Visibility.Collapsed;
        CallRejectButton.Visibility = incoming ? Visibility.Visible : Visibility.Collapsed;
        CallHangupButton.Visibility = incoming ? Visibility.Collapsed : Visibility.Visible;
        CallOverlay.Visibility = Visibility.Visible;
    }

    private void SendCallSignal(string action)
    {
        var sessionId = _callSessionId;
        var callId = _callId;
        var media = _callMedia;
        if (sessionId is null || string.IsNullOrEmpty(callId))
        {
            return;
        }
        _ = Task.Run(() =>
        {
            try
            {
                ChatCore.SendCallSignal(sessionId, action, callId, media);
            }
            catch (Exception)
            {
            }
        });
    }

    private void ReplyBusy(string accountId, string callId, string media)
    {
        _ = Task.Run(() =>
        {
            try
            {
                var sessionId = ChatCore.EnsureSession(accountId);
                ChatCore.SendCallSignal(sessionId, "busy", callId, media == "video" ? "video" : "audio");
            }
            catch (Exception)
            {
            }
        });
    }

    private string PeerTitle(string accountId)
    {
        foreach (var session in _allSessions)
        {
            try
            {
                if (ChatCore.GetSessionObj(session.SessionId) == accountId)
                {
                    return session.Title;
                }
            }
            catch (Exception)
            {
            }
        }
        try
        {
            foreach (var friend in ChatCore.GetFriends())
            {
                if (friend.FriendId == accountId)
                {
                    return string.IsNullOrWhiteSpace(friend.DisplayName) ? friend.Name : friend.DisplayName;
                }
            }
        }
        catch (Exception)
        {
        }
        return accountId;
    }

    private void ArmCallTimer(int seconds, Action tick)
    {
        StopCallTimer();
        _callTimer = new DispatcherTimer { Interval = TimeSpan.FromSeconds(seconds) };
        _callTimer.Tick += (_, _) =>
        {
            StopCallTimer();
            tick();
        };
        _callTimer.Start();
    }

    private void StopCallTimer()
    {
        _callTimer?.Stop();
        _callTimer = null;
    }

    private void OnCallTimeout()
    {
        if (_callPhase == CallPhase.Outgoing || _callPhase == CallPhase.Incoming)
        {
            EndCall(true, "无人接听");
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
    }

    private void OnChatTimerTick(object? sender, object e)
    {
        if (string.IsNullOrEmpty(_selectedSessionId) || ChatPane.Visibility != Visibility.Visible)
        {
            return;
        }
        try
        {
            var session = EnsureSessionData(_selectedSessionId, ChatTitle.Text);
            if (MergeHistoryFromDb(session))
            {
                TouchSessionList(session);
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
        if (string.IsNullOrEmpty(_selectedSessionId))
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
            var sessionId = _selectedSessionId;
            var name = Path.GetFileName(file.Path);
            await SendOutgoingAsync(sessionId, file.Path, MediaPreview(name),
                () => ChatCore.SendFile(sessionId, file.Path), true);
        }
        catch (Exception)
        {
        }
    }

    private void OnImageDoubleTapped(object sender, DoubleTappedRoutedEventArgs e) =>
        OnMediaDoubleTapped(sender, e);

    private void OnImageContextRequested(UIElement sender, ContextRequestedEventArgs e) =>
        OnMediaContextRequested(sender, e);

    private void OnVideoDoubleTapped(object sender, DoubleTappedRoutedEventArgs e) =>
        OnMediaDoubleTapped(sender, e);

    private void OnVideoContextRequested(UIElement sender, ContextRequestedEventArgs e) =>
        OnMediaContextRequested(sender, e);

    private void OnFileDoubleTapped(object sender, DoubleTappedRoutedEventArgs e) =>
        OnMediaDoubleTapped(sender, e);

    private void OnFileContextRequested(UIElement sender, ContextRequestedEventArgs e) =>
        OnMediaContextRequested(sender, e);

    private void OnMediaPointerEntered(object sender, PointerRoutedEventArgs e) =>
        SetMediaHandCursor(sender);

    private void OnMediaPointerMoved(object sender, PointerRoutedEventArgs e) =>
        SetMediaHandCursor(sender);

    private void OnMediaPointerExited(object sender, PointerRoutedEventArgs e)
    {
        if (sender is UIElement element)
        {
            SetElementCursor(element, InputSystemCursorShape.Arrow);
        }
        SetArrowCursor();
    }

    private static void SetMediaHandCursor(object sender)
    {
        if (sender is UIElement element)
        {
            SetElementCursor(element, InputSystemCursorShape.Hand);
        }
        const int handCursor = 32649;
        var cursor = LoadCursor(IntPtr.Zero, handCursor);
        if (cursor != IntPtr.Zero)
        {
            SetCursor(cursor);
        }
    }

    private static void SetElementCursor(UIElement element, InputSystemCursorShape shape)
    {
        var property = typeof(UIElement).GetProperty("ProtectedCursor",
            BindingFlags.Instance | BindingFlags.NonPublic);
        property?.SetValue(element, InputSystemCursor.Create(shape));
    }

    private static void OnMediaDoubleTapped(object sender, DoubleTappedRoutedEventArgs e)
    {
        if (sender is not FrameworkElement element || element.Tag is not string path || !File.Exists(path))
        {
            return;
        }
        OpenChatMedia(path);
        e.Handled = true;
    }

    private void OnMediaContextRequested(UIElement sender, ContextRequestedEventArgs e)
    {
        e.Handled = true;
        if (sender is not FrameworkElement element || element.Tag is not string path || !File.Exists(path))
        {
            return;
        }
        var openLocation = new MenuFlyoutItem { Text = "打开文件位置" };
        openLocation.Click += (_, _) => OpenChatMediaLocation(path);
        ShowMenuFlyout(element, e, openLocation);
    }

    private static void OpenChatMedia(string path)
    {
        try
        {
            Process.Start(new ProcessStartInfo
            {
                FileName = path,
                UseShellExecute = true,
            });
        }
        catch (Exception)
        {
            try
            {
                Process.Start(new ProcessStartInfo
                {
                    FileName = "openwith.exe",
                    Arguments = $"\"{path}\"",
                    UseShellExecute = true,
                });
            }
            catch (Exception)
            {
            }
        }
    }

    private static void OpenChatMediaLocation(string path)
    {
        try
        {
            Process.Start(new ProcessStartInfo
            {
                FileName = "explorer.exe",
                Arguments = $"/select,\"{path}\"",
                UseShellExecute = true,
            });
        }
        catch (Exception)
        {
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
        Groups,
        Lan,
        Settings,
    }

    private sealed class ChatSessionBook
    {
        public Dictionary<string, ChatSessionData> Sessions { get; } = new();
    }

    private sealed class ChatSessionData
    {
        public ChatSessionData(string sessionId, string title)
        {
            SessionId = sessionId;
            Title = title;
            Preview = "";
        }

        public string SessionId { get; }
        public string Title { get; set; }
        public string Preview { get; set; }
        public long UpdatedAtMs { get; set; }
        public bool HistoryLoaded { get; set; }
        public int NextSeq { get; set; }
        public SortedDictionary<HistoryKey, ChatHistoryRecord> History { get; } =
            new(HistoryKeyComparer.Instance);

        public ChatHistoryRecord Add(string senderId, string body, long sentAtMs, int status, string via)
        {
            foreach (var pair in History)
            {
                if (pair.Value.SenderId == senderId && pair.Value.Body == body &&
                    pair.Value.SentAtMs == sentAtMs)
                {
                    return pair.Value;
                }
            }
            var record = new ChatHistoryRecord
            {
                SenderId = senderId,
                Body = body,
                SentAtMs = sentAtMs,
                Status = status,
                Via = via,
            };
            History[new HistoryKey(sentAtMs, senderId, NextSeq++)] = record;
            return record;
        }
    }

    private readonly struct HistoryKey
    {
        public HistoryKey(long sentAtMs, string senderId, int seq)
        {
            SentAtMs = sentAtMs;
            SenderId = senderId;
            Seq = seq;
        }

        public long SentAtMs { get; }
        public string SenderId { get; }
        public int Seq { get; }
    }

    private sealed class HistoryKeyComparer : IComparer<HistoryKey>
    {
        public static readonly HistoryKeyComparer Instance = new();

        public int Compare(HistoryKey x, HistoryKey y)
        {
            var time = x.SentAtMs.CompareTo(y.SentAtMs);
            if (time != 0)
            {
                return time;
            }
            var sender = string.CompareOrdinal(x.SenderId, y.SenderId);
            if (sender != 0)
            {
                return sender;
            }
            return x.Seq.CompareTo(y.Seq);
        }
    }

    private sealed class ChatHistoryRecord
    {
        public string SenderId { get; set; } = "";
        public string Body { get; set; } = "";
        public long SentAtMs { get; set; }
        public int Status { get; set; }
        public string Via { get; set; } = "";
        public MessageItem? View { get; set; }
    }

    public sealed class SessionItem : INotifyPropertyChanged
    {
        public SessionItem(string sessionId, string title, string preview, string timeText, string lanIpv4 = "", int lanPort = 0)
        {
            SessionId = sessionId;
            Title = title;
            Preview = preview;
            TimeText = timeText;
            Avatar = FirstChar(title);
            LanIpv4 = lanIpv4;
            LanPort = lanPort;
        }

        public event PropertyChangedEventHandler? PropertyChanged;

        public string SessionId { get; }
        public string Title { get; private set; }
        public string Preview { get; private set; }
        public string TimeText { get; private set; }
        public string Avatar { get; private set; }
        public string LanIpv4 { get; }
        public int LanPort { get; }
        public string EndpointText => string.IsNullOrEmpty(LanIpv4) ? "" : LanIpv4 + ":" + LanPort;

        public void Update(string title, string preview, string timeText)
        {
            if (Title != title)
            {
                Title = title;
                Avatar = FirstChar(title);
                OnPropertyChanged(nameof(Title));
                OnPropertyChanged(nameof(Avatar));
            }
            if (Preview != preview)
            {
                Preview = preview;
                OnPropertyChanged(nameof(Preview));
            }
            if (TimeText != timeText)
            {
                TimeText = timeText;
                OnPropertyChanged(nameof(TimeText));
            }
        }

        private void OnPropertyChanged([CallerMemberName] string? name = null) =>
            PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(name));
    }

    public sealed class MessageItem : INotifyPropertyChanged
    {
        public MessageItem(string body, string avatar, string mineAvatar, string timeText, bool mine, bool showTime, int status, string via)
        {
            Body = body;
            Avatar = avatar;
            MineAvatar = mineAvatar;
            TimeText = timeText;
            TimeVisibility = showTime ? Visibility.Visible : Visibility.Collapsed;
            PeerVisibility = mine ? Visibility.Collapsed : Visibility.Visible;
            MineVisibility = mine ? Visibility.Visible : Visibility.Collapsed;
            SendingVisibility = mine && status == 0 ? Visibility.Visible : Visibility.Collapsed;
            FailedVisibility = mine && status == 2 ? Visibility.Visible : Visibility.Collapsed;
            ViaText = mine && status == 1 ? via : "";
            ViaVisibility = string.IsNullOrEmpty(ViaText) ? Visibility.Collapsed : Visibility.Visible;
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

        public event PropertyChangedEventHandler? PropertyChanged;

        public void ApplyStatus(int status, string via, bool mine)
        {
            var sending = mine && status == 0 ? Visibility.Visible : Visibility.Collapsed;
            var failed = mine && status == 2 ? Visibility.Visible : Visibility.Collapsed;
            var viaText = mine && status == 1 ? via : "";
            var viaVisibility = string.IsNullOrEmpty(viaText) ? Visibility.Collapsed : Visibility.Visible;
            if (SendingVisibility != sending)
            {
                SendingVisibility = sending;
                OnPropertyChanged(nameof(SendingVisibility));
            }
            if (FailedVisibility != failed)
            {
                FailedVisibility = failed;
                OnPropertyChanged(nameof(FailedVisibility));
            }
            if (ViaText != viaText)
            {
                ViaText = viaText;
                OnPropertyChanged(nameof(ViaText));
            }
            if (ViaVisibility != viaVisibility)
            {
                ViaVisibility = viaVisibility;
                OnPropertyChanged(nameof(ViaVisibility));
            }
        }

        private void OnPropertyChanged([CallerMemberName] string? name = null) =>
            PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(name));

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
                    !root.TryGetProperty("name", out var nameValue))
                {
                    return;
                }
                var kind = kindValue.GetString() ?? "";
                var name = nameValue.GetString() ?? "";
                var receiving = root.TryGetProperty("receiving", out var receivingValue) &&
                                receivingValue.ValueKind == JsonValueKind.True;
                var progress = 0;
                if (root.TryGetProperty("progress", out var progressValue))
                {
                    progressValue.TryGetInt32(out progress);
                }
                if (receiving || !root.TryGetProperty("path", out var pathValue))
                {
                    FileLabel = receiving ? name + "  " + progress + "%" : name;
                    TextVisibility = Visibility.Collapsed;
                    FileVisibility = Visibility.Visible;
                    return;
                }
                var path = pathValue.GetString() ?? "";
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
        public Visibility SendingVisibility { get; private set; }
        public Visibility FailedVisibility { get; private set; }
        public string ViaText { get; private set; }
        public Visibility ViaVisibility { get; private set; }
        public HorizontalAlignment PeerAlignment { get; }
        public HorizontalAlignment MineAlignment { get; }
        public Visibility TextVisibility { get; private set; }
        public Visibility ImageVisibility { get; private set; }
        public Visibility VideoVisibility { get; private set; }
        public Visibility FileVisibility { get; private set; }
        public string FileLabel { get; private set; }
        public string FilePath { get; private set; }
        public ImageSource? ImageSource { get; private set; }
    }
}
