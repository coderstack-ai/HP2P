using System.Runtime.InteropServices;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Input;
using Windows.Graphics;
using WinRT.Interop;

namespace ClientAppChatWin;

public sealed partial class LoginWindow : Window
{
    private bool _ready;
    private bool _restoring;
    private bool _dragging;
    private CursorPoint _cursorStart;
    private PointInt32 _windowStart;
    private SizeInt32 _fixedSize;

    public LoginWindow()
    {
        InitializeComponent();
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
    }

    private void OnClosed(object sender, WindowEventArgs args)
    {
        App.QuitIfCurrent(this);
    }

    private void CenterOnScreen()
    {
        var display = DisplayArea.GetFromWindowId(AppWindow.Id, DisplayAreaFallback.Primary);
        var area = display.WorkArea;
        var x = area.X + (area.Width - _fixedSize.Width) / 2;
        var y = area.Y + (area.Height - _fixedSize.Height) / 2;
        AppWindow.Move(new PointInt32(x, y));
    }

    private void ApplyFixedSize()
    {
        var dpi = GetDpiForWindow(WindowNative.GetWindowHandle(this));
        var scale = dpi == 0 ? 1.0 : dpi / 96.0;
        _fixedSize = new SizeInt32((int)Math.Round(640 * scale), (int)Math.Round(480 * scale));
        AppWindow.Resize(_fixedSize);
        ApplyRoundedCorners();
    }

    private void ApplyRoundedCorners()
    {
        var hwnd = WindowNative.GetWindowHandle(this);
        var dpi = GetDpiForWindow(hwnd);
        var scale = dpi == 0 ? 1.0 : dpi / 96.0;
        var radius = (int)Math.Round(16 * scale);
        GetWindowRect(hwnd, out var rect);
        var width = rect.Right - rect.Left;
        var height = rect.Bottom - rect.Top;
        var border = unchecked((int)0x00F7F5F5);
        DwmSetWindowAttribute(hwnd, 34, ref border, sizeof(int));
        var region = CreateRoundRectRgn(0, 0, width + 1, height + 1, radius * 2, radius * 2);
        SetWindowRgn(hwnd, region, true);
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
        ApplyRoundedCorners();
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

    private void OnDoubleTapped(object sender, DoubleTappedRoutedEventArgs e)
    {
        e.Handled = true;
        KeepFixedSize();
    }

    private void OnDragPressed(object sender, PointerRoutedEventArgs e)
    {
        if (!e.GetCurrentPoint(DragRegion).Properties.IsLeftButtonPressed)
        {
            return;
        }
        _dragging = true;
        GetCursorPos(out _cursorStart);
        _windowStart = AppWindow.Position;
        DragRegion.CapturePointer(e.Pointer);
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
        if (!_dragging)
        {
            return;
        }
        _dragging = false;
        DragRegion.ReleasePointerCapture(e.Pointer);
        e.Handled = true;
    }

    [DllImport("user32.dll")]
    private static extern uint GetDpiForWindow(IntPtr hwnd);

    [DllImport("user32.dll")]
    private static extern bool GetCursorPos(out CursorPoint point);

    [DllImport("user32.dll")]
    private static extern int SetWindowRgn(IntPtr hwnd, IntPtr region, bool redraw);

    [DllImport("gdi32.dll")]
    private static extern IntPtr CreateRoundRectRgn(int left, int top, int right, int bottom, int width, int height);

    [DllImport("user32.dll")]
    private static extern bool GetWindowRect(IntPtr hwnd, out Rect rect);

    [DllImport("user32.dll")]
    private static extern int GetWindowLong(IntPtr hwnd, int index);

    [DllImport("user32.dll")]
    private static extern int SetWindowLong(IntPtr hwnd, int index, int value);

    [DllImport("user32.dll")]
    private static extern bool SetWindowPos(IntPtr hwnd, IntPtr insertAfter, int x, int y, int cx, int cy, uint flags);

    [DllImport("dwmapi.dll")]
    private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attribute, ref int value, int size);

    [StructLayout(LayoutKind.Sequential)]
    private struct CursorPoint
    {
        public int X;
        public int Y;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Rect
    {
        public int Left;
        public int Top;
        public int Right;
        public int Bottom;
    }

    private void OnLoaded(object sender, RoutedEventArgs e)
    {
        if (_ready)
        {
            return;
        }
        try
        {
            ChatCore.Init();
            LoadLoginHistory();
            _ready = true;
            LoginStatus.Text = "";
        }
        catch (Exception ex)
        {
            LoginStatus.Text = LoginErrorText(ex.Message);
            LoginButton.IsEnabled = false;
        }
    }

    private void LoadLoginHistory()
    {
        var servers = ChatCore.GetServers();
        var usernames = ChatCore.GetUsernames();
        var serverItems = new List<string>(servers.Count);
        foreach (var server in servers)
        {
            serverItems.Add(server.Display);
        }
        ServerBox.ItemsSource = serverItems;
        AccountBox.ItemsSource = usernames;
        if (serverItems.Count > 0)
        {
            ServerBox.Text = serverItems[0];
        }
        if (usernames.Count > 0)
        {
            AccountBox.Text = usernames[0];
        }
    }

    private async void OnLogin(object sender, RoutedEventArgs e)
    {
        if (!ParseServer(ServerBox.Text ?? "", out var host, out var server))
        {
            LoginStatus.Text = "invalid server address";
            return;
        }
        var account = (AccountBox.Text ?? "").Trim();
        LoginButton.IsEnabled = false;
        LoginStatus.Text = "logging in";
        try
        {
            await Task.Run(() => ChatCore.Login(host, server, account, account));
            App.ShowHome(account);
        }
        catch (Exception ex)
        {
            LoginStatus.Text = LoginErrorText(ex.Message);
            LoginButton.IsEnabled = true;
        }
    }

    private static string LoginErrorText(string error)
    {
        return error switch
        {
            "该号码已被占用" => "client id occupied",
            "登录失败" => "login failed",
            "登陆失败" => "login failed",
            "数据库未打开" => "database not open",
            "已经登录" => "already logged in",
            "服务器地址为空" => "server address is empty",
            "客户端id必须是6到12位数字" => "client id must be 6 to 12 digits",
            "读取名称失败" => "failed to read display name",
            "显示名过长" => "display name too long",
            "打开账号数据库失败" => "failed to open account database",
            "保存账号失败" => "failed to save account",
            "打开数据库失败" => "failed to open database",
            "无法获取数据库路径" => "failed to get database path",
            "无法创建数据库目录" => "failed to create database directory",
            "未知错误" => "unknown error",
            _ => string.IsNullOrWhiteSpace(error) ? "login failed" : error
        };
    }

    private void OnExit(object sender, RoutedEventArgs e)
    {
        App.Quit();
    }

    private static bool ParseServer(string value, out string host, out string server)
    {
        value = value.Trim();
        var at = value.IndexOf('@');
        if (at < 0)
        {
            host = value;
            server = value;
            return host.Length > 0;
        }
        host = value[..at].Trim();
        server = value[(at + 1)..].Trim();
        return host.Length > 0 && server.Length > 0 && server.IndexOf('@') < 0;
    }
}
