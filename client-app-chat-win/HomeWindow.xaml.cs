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
using Windows.ApplicationModel.DataTransfer;
using Windows.Foundation;
using Windows.Graphics;
using Windows.Graphics.Imaging;
using Windows.Storage;
using Windows.Storage.Pickers;
using Windows.Storage.Streams;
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
    private int _loadedMessageCount;
    private long _loadedLastSentMs;
    private int _loadedLastStatus;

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
            ShowCurrentPage();
            ShowPlaceholderPane();
            RefreshLists();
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
        StopChatTimer();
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
        LoadNicList();
        NameBox.Focus(FocusState.Programmatic);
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
            if (NicBox.SelectedItem is ChatLanAdapter adapter)
            {
                ChatCore.SetLanAdapter(adapter.Ipv4);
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
        await SendAndRefreshAsync(sessionId, () => ChatCore.SendFile(sessionId, path));
    }

    private async Task SendChatBytesAsync(byte[] bytes)
    {
        if (string.IsNullOrEmpty(_selectedSessionId) || bytes.Length == 0)
        {
            return;
        }
        var sessionId = _selectedSessionId;
        await SendAndRefreshAsync(sessionId, () => ChatCore.SendBytes(sessionId, bytes));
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
        await SendAndRefreshAsync(sessionId, () => ChatCore.SendMessage(sessionId, body));
    }

    private async Task SendAndRefreshAsync(string sessionId, Action send)
    {
        var task = Task.Run(() =>
        {
            try
            {
                send();
            }
            catch (Exception)
            {
            }
        });
        while (!task.IsCompleted)
        {
            LoadMessages(sessionId);
            await Task.WhenAny(task, Task.Delay(80));
        }
        LoadMessages(sessionId);
        RefreshLists();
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
                var preview = string.IsNullOrEmpty(conversation.LastMessage) ? "暂无消息" : conversation.LastMessage;
                _allSessions.Add(new SessionItem(
                    conversation.SessionId.ToString(),
                    conversation.Title,
                    preview,
                    FormatListTime(conversation.UpdatedAtMs)));
            }
        }
        ApplyFilter();
        if (_nav == HomeNav.Chats && !string.IsNullOrEmpty(_selectedSessionId))
        {
            try
            {
                LoadMessages(_selectedSessionId);
            }
            catch (Exception)
            {
                ShowPlaceholderPane();
            }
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
                item.SessionId.Contains(query, StringComparison.OrdinalIgnoreCase) ||
                item.Preview.Contains(query, StringComparison.OrdinalIgnoreCase))
            {
                _sessions.Add(item);
            }
        }
        var selectedId = _nav switch
        {
            HomeNav.Lan => _lanSessionId,
            HomeNav.Contacts => _contactSessionId,
            HomeNav.Groups => _groupId,
            HomeNav.Chats => _selectedSessionId,
            _ => null,
        };
        if (!string.IsNullOrEmpty(selectedId))
        {
            foreach (var item in _sessions)
            {
                if (item.SessionId == selectedId)
                {
                    SessionList.SelectedItem = item;
                    break;
                }
            }
        }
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
        _loadedMessageCount = -1;
        LoadMessages(sessionId);
        StartChatTimer();
    }

    private void LoadMessages(string sessionId)
    {
        var messages = ChatCore.GetMessages(sessionId);
        var lastSentMs = messages.Count == 0 ? 0 : messages[^1].SentAtMs;
        var lastStatus = messages.Count == 0 ? 0 : messages[^1].Status;
        if (messages.Count == _loadedMessageCount && lastSentMs == _loadedLastSentMs &&
            lastStatus == _loadedLastStatus && _messages.Count == messages.Count)
        {
            return;
        }
        _loadedMessageCount = messages.Count;
        _loadedLastSentMs = lastSentMs;
        _loadedLastStatus = lastStatus;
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
                showTime,
                message.Status,
                message.Via));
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
        _loadedLastStatus = 0;
    }

    private void OnChatTimerTick(object? sender, object e)
    {
        if (string.IsNullOrEmpty(_selectedSessionId) || ChatPane.Visibility != Visibility.Visible)
        {
            return;
        }
        try
        {
            var before = _loadedMessageCount;
            LoadMessages(_selectedSessionId);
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
            await SendAndRefreshAsync(sessionId, () => ChatCore.SendFile(sessionId, file.Path));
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

    public sealed class SessionItem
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

        public string SessionId { get; }
        public string Title { get; }
        public string Preview { get; }
        public string TimeText { get; }
        public string Avatar { get; }
        public string LanIpv4 { get; }
        public int LanPort { get; }
        public string EndpointText => string.IsNullOrEmpty(LanIpv4) ? "" : LanIpv4 + ":" + LanPort;
    }

    public sealed class MessageItem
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
        public Visibility SendingVisibility { get; }
        public Visibility FailedVisibility { get; }
        public string ViaText { get; }
        public Visibility ViaVisibility { get; }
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
