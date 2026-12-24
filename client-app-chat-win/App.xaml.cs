using Microsoft.UI.Xaml;

namespace ClientAppChatWin;

public partial class App : Application
{
    private static App? _current;
    private static bool _quitting;
    private Window? _window;

    public App()
    {
        InitializeComponent();
        _current = this;
    }

    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        _window = new LoginWindow();
        _window.Activate();
    }

    public static void ShowHome(string account)
    {
        if (_current is null)
        {
            return;
        }
        var home = new HomeWindow(account);
        var login = _current._window;
        _current._window = home;
        home.Activate();
        login?.Close();
    }

    public static void QuitIfCurrent(Window window)
    {
        if (_current?._window == window)
        {
            Quit();
        }
    }

    public static void Quit()
    {
        if (_quitting)
        {
            return;
        }
        _quitting = true;
        try
        {
            ChatCore.Shutdown();
        }
        catch (Exception)
        {
        }
        _current?.Exit();
    }
}
