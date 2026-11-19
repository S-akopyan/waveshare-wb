using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text.Json;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;
using Waveshare.Core;

namespace Waveshare.Companion;

public sealed class WebDashboard : UserControl
{
    private readonly WebView2 view = new() { Dock = DockStyle.Fill, DefaultBackgroundColor = Color.FromArgb(9, 9, 11) };
    private readonly Dictionary<string, string> images = new();
    private bool ready, showSettings;
    public event Func<DashboardCommand, Task>? Command;
    public event Action? Ready;
    public event Action<string>? Failed;
    public bool IsReady => ready;

    public WebDashboard() { BackColor = Color.FromArgb(9, 9, 11); Controls.Add(view); }

    public async Task InitializeAsync()
    {
        try
        {
            var folder = Path.Combine(AppContext.BaseDirectory, "ui");
            if (!File.Exists(Path.Combine(folder, "index.html"))) throw new IOException("Не найдена сборка интерфейса. Выполните build-desktop.ps1.");
            var profile = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "WaveshareCompanion", "webview");
            var environment = await CoreWebView2Environment.CreateAsync(userDataFolder: profile);
            await view.EnsureCoreWebView2Async(environment);
            var core = view.CoreWebView2;
            core.Settings.AreDevToolsEnabled = false; core.Settings.AreDefaultContextMenusEnabled = false;
            core.Settings.IsStatusBarEnabled = false; core.Settings.AreHostObjectsAllowed = false;
            core.Settings.IsPasswordAutosaveEnabled = false; core.Settings.IsGeneralAutofillEnabled = false;
            core.SetVirtualHostNameToFolderMapping("mediaknob.local", folder, CoreWebView2HostResourceAccessKind.DenyCors);
            core.NavigationStarting += (_, e) => { if (!DashboardCommand.IsTrustedOrigin(e.Uri)) e.Cancel = true; };
            core.NewWindowRequested += (_, e) => e.Handled = true;
            core.PermissionRequested += (_, e) => e.State = CoreWebView2PermissionState.Deny;
            core.DownloadStarting += (_, e) => e.Cancel = true;
            core.AddWebResourceRequestedFilter("*", CoreWebView2WebResourceContext.All);
            core.WebResourceRequested += (_, e) =>
            {
                if (!DashboardCommand.IsTrustedOrigin(e.Request.Uri) && !e.Request.Uri.StartsWith("data:", StringComparison.Ordinal))
                    e.Response = environment.CreateWebResourceResponse(Stream.Null, 403, "Forbidden", "Content-Type: text/plain");
            };
            core.WebMessageReceived += async (_, e) =>
            {
                if (!DashboardCommand.IsTrustedOrigin(e.Source)) return;
                var command = DashboardCommand.Parse(e.WebMessageAsJson, out var requestId);
                if (command is null) { Reply(requestId ?? "", false, "Некорректные параметры команды. Проверьте введённые данные."); return; }
                if (command.Action == "ready")
                {
                    ready = true; Ready?.Invoke(); Reply(command.RequestId, true);
                    if (showSettings) OpenSettings(); return;
                }
                if (Command is not null) await Command(command);
            };
            view.Source = new Uri("https://mediaknob.local/index.html");
        }
        catch (Exception ex) { Failed?.Invoke("Интерфейс: " + ex.Message); }
    }

    public void Publish(object payload)
    {
        if (!ready || IsDisposed || view.CoreWebView2 is null) return;
        view.CoreWebView2.PostWebMessageAsJson(JsonSerializer.Serialize(new { type = "state", payload }, new JsonSerializerOptions { PropertyNamingPolicy = JsonNamingPolicy.CamelCase }));
    }
    public void Reply(string requestId, bool ok, string? error = null)
    {
        if (ready && !IsDisposed) view.CoreWebView2.PostWebMessageAsJson(JsonSerializer.Serialize(new { type = "result", requestId, ok, error }));
    }
    public void OpenSettings()
    {
        showSettings = !ready;
        if (ready) view.CoreWebView2.PostWebMessageAsJson("{\"type\":\"openSettings\"}");
    }

    public string ImageUri(AppIconData icon)
    {
        if (images.TryGetValue(icon.Hash, out var cached)) return cached;
        using var bitmap = new Bitmap(AppIconService.Size, AppIconService.Size, PixelFormat.Format16bppRgb565);
        var bits = bitmap.LockBits(new Rectangle(0, 0, bitmap.Width, bitmap.Height), ImageLockMode.WriteOnly, bitmap.PixelFormat);
        try
        {
            var littleEndian = new byte[icon.Pixels.Length];
            for (int i = 0; i < littleEndian.Length; i += 2) { littleEndian[i] = icon.Pixels[i + 1]; littleEndian[i + 1] = icon.Pixels[i]; }
            Marshal.Copy(littleEndian, 0, bits.Scan0, littleEndian.Length);
        }
        finally { bitmap.UnlockBits(bits); }
        using var rgba = new Bitmap(bitmap.Width, bitmap.Height);
        using (var graphics = Graphics.FromImage(rgba)) graphics.DrawImageUnscaled(bitmap, 0, 0);
        using var stream = new MemoryStream(); rgba.Save(stream, ImageFormat.Png);
        var url = "data:image/png;base64," + Convert.ToBase64String(stream.ToArray()); images[icon.Hash] = url; return url;
    }

    public async Task CaptureAsync(string path)
    {
        if (!ready) throw new InvalidOperationException("Web UI not ready.");
        await using var stream = File.Create(path);
        await view.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, stream);
    }
    public async Task<string?[]> RenderMediaRowsAsync(string title, string artist)
    {
        if (!ready || IsDisposed || view.CoreWebView2 is null) return [];
        var args = JsonSerializer.Serialize(new[] { title, artist });
        var result = await view.CoreWebView2.ExecuteScriptAsync($"window.renderMediaRows?.(...{args}) ?? []");
        return JsonSerializer.Deserialize<string?[]>(result) ?? [];
    }
    public async Task<string> InspectAsync() => await view.CoreWebView2.ExecuteScriptAsync("JSON.stringify({title:document.title,cards:document.querySelectorAll('[data-channel]').length,settingsButton:!!document.querySelector('[data-testid=settings-button]'),text:document.body.innerText})");
}
