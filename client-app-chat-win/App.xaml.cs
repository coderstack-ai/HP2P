using Microsoft.UI.Xaml;

namespace ClientAppChatWin;

public partial class App : Application
{
    private static App? _current;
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

    public static void Quit()
    {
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
