using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;
using System.Drawing;

internal static class Program
{
    [STAThread]
    static void Main()
    {
        ApplicationConfiguration.Initialize();
        Application.Run(new ForgeWindow());
    }
}

internal sealed class ForgeWindow : Form
{
    const string Product = "JA_AnimForge";
    readonly WebView2 view = new() {
        Dock = DockStyle.Fill, DefaultBackgroundColor = Color.FromArgb(12,16,22)
    };
    public ForgeWindow()
    {
        Text = Product;
        Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        MinimumSize = new Size(800, 600);
        Size = new Size(1520, 980);
        StartPosition = FormStartPosition.CenterScreen;
        WindowState = FormWindowState.Maximized;
        BackColor = view.DefaultBackgroundColor;
        Controls.Add(view);
        Shown += Open;
    }

    async void Open(object? sender, EventArgs e)
    {
        try {
            var root = AppContext.BaseDirectory;
            if (!File.Exists(Path.Combine(root,"JA_AnimForge.html")) || !Directory.Exists(Path.Combine(root,"ForgeData")))
                throw new FileNotFoundException("Keep JA_AnimForge.exe beside JA_AnimForge.html and its ForgeData folder.");
            var profile = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),Product,"Profile");
            var env = await CoreWebView2Environment.CreateAsync(null,profile);
            if (IsDisposed) return;
            await view.EnsureCoreWebView2Async(env);
            var browser = view.CoreWebView2;
            browser.Settings.IsStatusBarEnabled=false;
            browser.Settings.AreDefaultContextMenusEnabled=false;
            browser.Settings.AreDevToolsEnabled=false;
            browser.Settings.IsZoomControlEnabled=true;
            browser.NewWindowRequested += (_,args)=>args.Handled=true;
            browser.PermissionRequested += (_,args)=>args.State=CoreWebView2PermissionState.Deny;
            const string address="https://animforge.local/JA_AnimForge.html";
            browser.SetVirtualHostNameToFolderMapping("animforge.local",root,CoreWebView2HostResourceAccessKind.DenyCors);
            browser.NavigationStarting += (_,args)=>args.Cancel = args.Uri.Split('#')[0]!=address;
            browser.DownloadStarting += Save;
            browser.NavigationCompleted += (_,args)=>{
                if (!args.IsSuccess && !IsDisposed)
                    MessageBox.Show(this,"Could not load the picker. "+args.WebErrorStatus,Product);
            };
            browser.Navigate(address);
            view.Focus();
        } catch(Exception error) {
            if (IsDisposed) return;
            MessageBox.Show(this,error.Message,Product,MessageBoxButtons.OK,MessageBoxIcon.Error);
            Close();
        }
    }

    void Save(object? sender, CoreWebView2DownloadStartingEventArgs args)
    {
        var deferral=args.GetDeferral();
        args.Handled=true;
        BeginInvoke((Action)(()=>{
            try {
                using var dialog = new SaveFileDialog { Title="Export animation decisions and favorites",
                    FileName="JA_AnimForge-picks.json",Filter="Animation decisions (*.json)|*.json",
                    AddExtension=true,OverwritePrompt=true,DefaultExt="json" };
                if(dialog.ShowDialog(this)==DialogResult.OK) args.ResultFilePath=dialog.FileName;
                else args.Cancel=true;
            } finally {deferral.Complete();}
        }));
    }
}
