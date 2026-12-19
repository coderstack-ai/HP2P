using System.Runtime.InteropServices;

namespace ClientAppChatWin;

internal sealed class TrayIcon : IDisposable
{
    private const int NIM_ADD = 0;
    private const int NIM_DELETE = 2;
    private const int NIF_MESSAGE = 0x00000001;
    private const int NIF_ICON = 0x00000002;
    private const int NIF_TIP = 0x00000004;
    private const int WM_TRAYICON = 0x8001;
    private const int WM_LBUTTONUP = 0x0202;
    private const int WM_LBUTTONDBLCLK = 0x0203;
    private const int WM_RBUTTONUP = 0x0205;
    private const int WM_NULL = 0x0000;
    private const int GWLP_WNDPROC = -4;
    private const int IDI_APPLICATION = 32512;
    private const int TPM_RIGHTBUTTON = 0x0002;
    private const int TPM_RETURNCMD = 0x0100;
    private const int MF_STRING = 0x0000;
    private const int MenuOpen = 1;
    private const int MenuExit = 2;

    private readonly IntPtr _hwnd;
    private readonly WndProc _wndProc;
    private readonly IntPtr _oldWndProc;
    private IntPtr _icon;
    private bool _ownsIcon;
    private bool _visible;
    private bool _disposed;

    public TrayIcon(IntPtr hwnd)
    {
        _hwnd = hwnd;
        _wndProc = HookWndProc;
        _oldWndProc = SetWindowLongPtr(_hwnd, GWLP_WNDPROC, Marshal.GetFunctionPointerForDelegate(_wndProc));
        _icon = LoadAppIcon();
    }

    public event Action? OpenRequested;
    public event Action? ExitRequested;

    public void Show()
    {
        if (_visible)
        {
            return;
        }
        var data = CreateData();
        Shell_NotifyIcon(NIM_ADD, ref data);
        _visible = true;
    }

    public void Hide()
    {
        if (!_visible)
        {
            return;
        }
        var data = CreateData();
        Shell_NotifyIcon(NIM_DELETE, ref data);
        _visible = false;
    }

    public void Dispose()
    {
        if (_disposed)
        {
            return;
        }
        Hide();
        if (_oldWndProc != IntPtr.Zero)
        {
            SetWindowLongPtr(_hwnd, GWLP_WNDPROC, _oldWndProc);
        }
        if (_ownsIcon && _icon != IntPtr.Zero)
        {
            DestroyIcon(_icon);
            _icon = IntPtr.Zero;
        }
        _disposed = true;
    }

    private IntPtr HookWndProc(IntPtr hwnd, uint msg, IntPtr wParam, IntPtr lParam)
    {
        if (msg == WM_TRAYICON)
        {
            var mouse = lParam.ToInt32();
            if (mouse == WM_LBUTTONUP || mouse == WM_LBUTTONDBLCLK)
            {
                OpenRequested?.Invoke();
            }
            else if (mouse == WM_RBUTTONUP)
            {
                ShowMenu();
            }
            return IntPtr.Zero;
        }
        return CallWindowProc(_oldWndProc, hwnd, msg, wParam, lParam);
    }

    private void ShowMenu()
    {
        var menu = CreatePopupMenu();
        AppendMenu(menu, MF_STRING, MenuOpen, "打开");
        AppendMenu(menu, MF_STRING, MenuExit, "退出");
        GetCursorPos(out var point);
        SetForegroundWindow(_hwnd);
        var command = TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD, point.X, point.Y, 0, _hwnd, IntPtr.Zero);
        DestroyMenu(menu);
        PostMessage(_hwnd, WM_NULL, IntPtr.Zero, IntPtr.Zero);
        if (command == MenuOpen)
        {
            OpenRequested?.Invoke();
        }
        else if (command == MenuExit)
        {
            ExitRequested?.Invoke();
        }
    }

    private NOTIFYICONDATA CreateData()
    {
        return new NOTIFYICONDATA
        {
            cbSize = Marshal.SizeOf<NOTIFYICONDATA>(),
            hWnd = _hwnd,
            uID = 1,
            uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP,
            uCallbackMessage = WM_TRAYICON,
            hIcon = _icon,
            szTip = "HP2P",
        };
    }

    private IntPtr LoadAppIcon()
    {
        var path = Environment.ProcessPath;
        if (!string.IsNullOrEmpty(path))
        {
            var icon = ExtractIcon(IntPtr.Zero, path, 0);
            if (icon != IntPtr.Zero && icon != new IntPtr(1))
            {
                _ownsIcon = true;
                return icon;
            }
        }
        _ownsIcon = false;
        return LoadIcon(IntPtr.Zero, new IntPtr(IDI_APPLICATION));
    }

    private delegate IntPtr WndProc(IntPtr hwnd, uint msg, IntPtr wParam, IntPtr lParam);

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct NOTIFYICONDATA
    {
        public int cbSize;
        public IntPtr hWnd;
        public int uID;
        public int uFlags;
        public int uCallbackMessage;
        public IntPtr hIcon;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)]
        public string szTip;
        public int dwState;
        public int dwStateMask;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)]
        public string szInfo;
        public int uVersion;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 64)]
        public string szInfoTitle;
        public int dwInfoFlags;
        public Guid guidItem;
        public IntPtr hBalloonIcon;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Point
    {
        public int X;
        public int Y;
    }

    [DllImport("shell32.dll", CharSet = CharSet.Unicode)]
    private static extern bool Shell_NotifyIcon(int message, ref NOTIFYICONDATA data);

    [DllImport("shell32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr ExtractIcon(IntPtr hInst, string lpszExeFileName, int nIconIndex);

    [DllImport("user32.dll")]
    private static extern IntPtr LoadIcon(IntPtr hInstance, IntPtr lpIconName);

    [DllImport("user32.dll")]
    private static extern bool DestroyIcon(IntPtr hIcon);

    [DllImport("user32.dll", EntryPoint = "CallWindowProcW")]
    private static extern IntPtr CallWindowProc(IntPtr lpPrevWndFunc, IntPtr hWnd, uint msg, IntPtr wParam, IntPtr lParam);

    [DllImport("user32.dll", EntryPoint = "SetWindowLongPtrW")]
    private static extern IntPtr SetWindowLongPtr(IntPtr hWnd, int nIndex, IntPtr dwNewLong);

    [DllImport("user32.dll")]
    private static extern IntPtr CreatePopupMenu();

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern bool AppendMenu(IntPtr hMenu, int uFlags, int uIDNewItem, string lpNewItem);

    [DllImport("user32.dll")]
    private static extern bool DestroyMenu(IntPtr hMenu);

    [DllImport("user32.dll")]
    private static extern int TrackPopupMenu(IntPtr hMenu, int uFlags, int x, int y, int nReserved, IntPtr hWnd, IntPtr prcRect);

    [DllImport("user32.dll")]
    private static extern bool GetCursorPos(out Point point);

    [DllImport("user32.dll")]
    private static extern bool SetForegroundWindow(IntPtr hWnd);

    [DllImport("user32.dll")]
    private static extern bool PostMessage(IntPtr hWnd, int msg, IntPtr wParam, IntPtr lParam);
}
