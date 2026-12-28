using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;
using System.Drawing;

internal static class Program
{
    [STAThread]
    static void Main(string[] args)
    {
        ApplicationConfiguration.Initialize();
        var root = AppContext.BaseDirectory;
        var review = args.Contains("--review", StringComparer.OrdinalIgnoreCase) ||
                     (!File.Exists(Path.Combine(root, "JA_AnimForge.html")) &&
                       File.Exists(Path.Combine(root, "Review.html")));
        Application.Run(new ForgeWindow(review));
    }
}

internal sealed class ForgeWindow : Form
{
    const string Product = "JA_AnimForge";
    readonly WebView2 view = new() {
        Dock = DockStyle.Fill, DefaultBackgroundColor = Color.FromArgb(12,16,22)
    };
    readonly bool review;
    public ForgeWindow(bool review)
    {
        this.review = review;
        Text = review ? Product + "  ·  In-game review" : Product;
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
            var entry = review ? "Review.html" : "JA_AnimForge.html";
            var data = review ? "In game" : "ForgeData";
            if (!File.Exists(Path.Combine(root,entry)) || !Directory.Exists(Path.Combine(root,data)))
                throw new FileNotFoundException($"Keep JA_AnimForge.exe beside {entry} and its {data} folder.");
            var profile = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),Product,"Profile");
            var env = await CoreWebView2Environment.CreateAsync(null,profile);
            if (IsDisposed) return;
            await view.EnsureCoreWebView2Async(env);
            var browser = view.CoreWebView2;
            browser.Settings.AreHostObjectsAllowed=false;
            browser.Settings.IsWebMessageEnabled=false;
            browser.Settings.IsStatusBarEnabled=false;
            browser.Settings.AreDefaultContextMenusEnabled=false;
            browser.Settings.AreDevToolsEnabled=false;
            browser.Settings.IsZoomControlEnabled=true;
            browser.NewWindowRequested += (_,args)=>args.Handled=true;
            browser.PermissionRequested += (_,args)=>args.State=CoreWebView2PermissionState.Deny;
            var host = review ? "review.animforge.local" : "animforge.local";
            var address = $"https://{host}/{entry}";
            var library = Path.Combine(root,data);
            if (!review && (File.GetAttributes(library) & FileAttributes.ReparsePoint)!=0)
                MapLinkedPicker(browser,env,address,Path.Combine(root,entry),library);
            else
                browser.SetVirtualHostNameToFolderMapping(host,root,CoreWebView2HostResourceAccessKind.DenyCors);
            browser.NavigationStarting += (_,args)=>args.Cancel = args.Uri.Split('#')[0]!=address;
            if (review) {
                // A report may load bundled captures, but never leave the review
                // origin or contact an outside asset or analytics service.
                browser.AddWebResourceRequestedFilter("*", CoreWebView2WebResourceContext.All);
                browser.WebResourceRequested += (_,args)=>{
                    var uri=args.Request.Uri;
                    if (!uri.StartsWith($"https://{host}/", StringComparison.OrdinalIgnoreCase) &&
                        !uri.StartsWith($"blob:https://{host}/", StringComparison.OrdinalIgnoreCase) &&
                        !uri.StartsWith("data:", StringComparison.OrdinalIgnoreCase))
                        args.Response=env.CreateWebResourceResponse(null,403,"Offline","");
                };
            }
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

    // WebView2's virtual folder may reject a junction that resolves outside
    // the installation. Keep the picker origin and settings, and expose
    // only its entry point and the flat, generated motion script library.
    static void MapLinkedPicker(CoreWebView2 browser, CoreWebView2Environment env,
                                string address, string page, string library)
    {
        const string prefix = "https://animforge.local/ForgeData/";
        var directory = new DirectoryInfo(library).ResolveLinkTarget(true);
        if (directory is not DirectoryInfo || !directory.Exists ||
            new Uri(directory.FullName).IsUnc)
            throw new DirectoryNotFoundException("Connect the drive containing ForgeData and try again.");

        browser.AddWebResourceRequestedFilter("https://animforge.local/*",
                                              CoreWebView2WebResourceContext.All);
        browser.WebResourceRequested += (_,args)=>{
            var uri=args.Request.Uri;
            string? path=null;
            string mime="text/javascript";
            if (args.Request.Method=="GET") {
                if (uri==address && args.ResourceContext==CoreWebView2WebResourceContext.Document) {
                    path=page;
                    mime="text/html; charset=utf-8";
                } else if (uri.StartsWith(prefix,StringComparison.Ordinal) &&
                           args.ResourceContext==CoreWebView2WebResourceContext.Script) {
                    var name=uri[prefix.Length..];
                    if (name.Length is >3 and <=255 && name.EndsWith(".js",StringComparison.Ordinal) &&
                        name[..^3].All(c=>char.IsAsciiLetterOrDigit(c) || c=='_' || c=='-'))
                        path=Path.Combine(directory.FullName,name);
                }
            }
            if (path!=null) {
                try {
                    var attr=File.GetAttributes(path);
                    if ((attr & (FileAttributes.Directory | FileAttributes.ReparsePoint))==0) {
                        var content=new MemoryStream(File.ReadAllBytes(path),false);
                        args.Response=env.CreateWebResourceResponse(content,200,"OK",
                            "Content-Type: "+mime+"\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff");
                        return;
                    }
                } catch (IOException) {
                    // A detached library should produce the picker's missing-clip message.
                } catch (UnauthorizedAccessException) { }
            }
            args.Response=env.CreateWebResourceResponse(null,404,"Not found","");
        };
    }

    void Save(object? sender, CoreWebView2DownloadStartingEventArgs args)
    {
        var deferral=args.GetDeferral();
        args.Handled=true;
        BeginInvoke((Action)(()=>{
            try {
                string name = review ? "Parts.csv" : "JA_AnimForge-picks.json";
                if (review) {
                    var requested = args.DownloadOperation.Uri;
                    if (requested.StartsWith("https://review.animforge.local/", StringComparison.OrdinalIgnoreCase)) {
                        var leaf = Path.GetFileName(Uri.UnescapeDataString(new Uri(requested).AbsolutePath));
                        if (!leaf.EndsWith(".csv", StringComparison.OrdinalIgnoreCase)) {
                            args.Cancel=true;
                            return;
                        }
                        name=leaf;
                    } else if (!requested.StartsWith("blob:https://review.animforge.local/", StringComparison.OrdinalIgnoreCase)) {
                        args.Cancel=true;
                        return;
                    }
                }
                using var dialog = new SaveFileDialog {
                    Title=review ? "Save review CSV" : "Export animation decisions and favorites",
                    FileName=name,
                    Filter=review ? "Review table (*.csv)|*.csv" : "Animation decisions (*.json)|*.json",
                    AddExtension=true,OverwritePrompt=true,DefaultExt=review ? "csv" : "json"
                };
                if(dialog.ShowDialog(this)==DialogResult.OK) args.ResultFilePath=dialog.FileName;
                else args.Cancel=true;
            } catch (Exception error) {
                args.Cancel=true;
                if (!IsDisposed) MessageBox.Show(this,error.Message,Product);
            } finally {deferral.Complete();}
        }));
    }
}
