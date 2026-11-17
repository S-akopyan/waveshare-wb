using System.Diagnostics;
using System.Drawing.Drawing2D;
using System.Reflection;
using Waveshare.Companion;
using Waveshare.Core;

if (args.Contains("--sessions"))
{
    using var enumerator = new NAudio.CoreAudioApi.MMDeviceEnumerator();
    using var standard = enumerator.GetDefaultAudioEndpoint(NAudio.CoreAudioApi.DataFlow.Render, NAudio.CoreAudioApi.Role.Multimedia);
    foreach (var endpoint in enumerator.EnumerateAudioEndPoints(NAudio.CoreAudioApi.DataFlow.Render, NAudio.CoreAudioApi.DeviceState.Active))
    using (endpoint)
    {
        Console.WriteLine($"OUTPUT: {endpoint.FriendlyName}; default={endpoint.ID == standard.ID}");
        endpoint.AudioSessionManager.RefreshSessions();
        for (int i = 0; i < endpoint.AudioSessionManager.Sessions.Count; i++)
        using (var session = endpoint.AudioSessionManager.Sessions[i])
        {
            string processName;
            try { using var process = Process.GetProcessById((int)session.GetProcessID); processName = process.ProcessName; }
            catch { processName = "unavailable"; }
            Console.WriteLine($"  {processName}; PID={session.GetProcessID}; state={session.State}; system={session.IsSystemSoundsSession}; volume={session.SimpleAudioVolume.Volume:P0}");
            Console.WriteLine($"    displayOptions={WindowsMixerVisibility.ReadDisplayOptions(session):X8}; visible={WindowsMixerVisibility.IsVisible(session)}");
        }
    }
    return;
}

if (args.Contains("--export-realtek"))
{
    var folder = Path.GetDirectoryName(Process.GetProcessesByName("RtkUWP").First().MainModule!.FileName)!;
    foreach (var name in Directory.EnumerateFiles(Path.Combine(folder, "Assets"), "*.png").Select(Path.GetFileName))
    {
        using var source = Image.FromFile(Path.Combine(folder, "Assets", name));
        using var output = new Bitmap(source.Width, source.Height);
        using (var graphics = Graphics.FromImage(output)) { graphics.Clear(Color.FromArgb(30,30,30)); graphics.DrawImageUnscaled(source,0,0); }
        var file = Path.GetFullPath(Path.Combine("artifacts", "realtek-source-" + name)); output.Save(file);
        Console.WriteLine($"{name}: {source.Width}x{source.Height} -> {file}");
    }
    var selected = new AppIconService().Get("realtek-export", Path.Combine(folder,"RtkUWP.exe"));
    using var result = new Bitmap(320,320);
    for (int y = 0; y < 320; y++) for (int x = 0; x < 320; x++)
    {
        int offset = (y * 320 + x) * 2, pixel = selected.Pixels[offset] << 8 | selected.Pixels[offset + 1];
        result.SetPixel(x,y,Color.FromArgb((pixel >> 11) * 255 / 31, ((pixel >> 5) & 63) * 255 / 63, (pixel & 31) * 255 / 31));
    }
    result.Save(Path.GetFullPath(Path.Combine("artifacts","realtek-selected-complete.png")));
    return;
}

// Offline only: no device connection, app startup, or profile changes.
var references = new string?[] { null, Path.Combine(Environment.SystemDirectory, "shell32.dll") + ",3", Environment.ProcessPath };
double Median(Func<AppIconData> run)
{
    run();
    return Enumerable.Range(0, 11).Select(_ => { var timer = Stopwatch.StartNew(); run(); return timer.Elapsed.TotalMilliseconds; }).Order().ElementAt(5);
}
foreach (var reference in references)
{
    var channel = reference is null ? "master" : "probe";
    AppIconData Current() => new AppIconService().Get(channel, reference);
    AppIconData Legacy()
    {
        using var source = reference is null ? (Bitmap)typeof(AppIconService).Assembly.GetType("Waveshare.Companion.SystemIconRenderer")!.GetMethod("Render")!.Invoke(null, new object[] { true })! : (Bitmap)typeof(AppIconService).GetMethod("Extract", BindingFlags.Static | BindingFlags.NonPublic)!.Invoke(null, new object?[] { reference })!;
        using var bitmap = new Bitmap(320, 320);
        var alpha = new byte[source.Width * source.Height];
        for (int y = 0; y < source.Height; y++) for (int x = 0; x < source.Width; x++) alpha[y * source.Width + x] = source.GetPixel(x, y).A;
        var bounds = IconGeometry.AlphaBounds(alpha, source.Width, source.Height);
        var destination = channel == "master" ? IconGeometry.FitCentered(bounds, 320, 10)
            : IconGeometry.FitCircular(alpha, source.Width, source.Height, bounds, 320, 10, 174);
        using (var graphics = Graphics.FromImage(bitmap))
        {
            graphics.Clear(Color.FromArgb(9, 9, 11));
            graphics.InterpolationMode = InterpolationMode.HighQualityBicubic;
            graphics.PixelOffsetMode = PixelOffsetMode.HighQuality;
            using var attributes = new System.Drawing.Imaging.ImageAttributes();
            attributes.SetWrapMode(WrapMode.TileFlipXY);
            graphics.DrawImage(source, new Rectangle(destination.X, destination.Y, destination.Width, destination.Height), bounds.X, bounds.Y, bounds.Width, bounds.Height, GraphicsUnit.Pixel, attributes);
        }
        var rgb = new byte[320 * 320 * 3];
        for (int y = 0; y < 320; y++) for (int x = 0; x < 320; x++)
        {
            var color = bitmap.GetPixel(x, y); int offset = (y * 320 + x) * 3;
            rgb[offset] = color.R; rgb[offset + 1] = color.G; rgb[offset + 2] = color.B;
        }
        var pixels = IconPixels.EncodeRgb565(rgb);
        return new(Convert.ToHexStringLower(System.Security.Cryptography.SHA256.HashData(pixels))[..16], pixels, source.Width, source.Height);
    }
    var expected = Legacy(); var actual = Current();
    VerifyWire(actual);
    if (!actual.Pixels.SequenceEqual(expected.Pixels) || actual.Hash != expected.Hash || actual.SourceWidth != expected.SourceWidth || actual.SourceHeight != expected.SourceHeight) throw new Exception("Icon output differs from original pixel implementation.");
    var originalMs = Median(Legacy); var currentMs = Median(Current);
    Console.WriteLine($"{channel} {actual.SourceWidth}x{actual.SourceHeight}: legacy={originalMs:F2}ms current={currentMs:F2}ms ratio={currentMs / originalMs:F3} hash={actual.Hash} bytes={actual.Pixels.Length}");
    if (args.Contains("--verify-speed") && currentMs >= originalMs * .65) throw new Exception("Cold icon rendering must take less than 65% of the original implementation time.");
    var service = new AppIconService(); var cached = service.Get(channel, reference);
    if (!ReferenceEquals(cached, service.Get(channel, reference))) throw new Exception("Cache missed identical icon.");
    var concurrentService = new AppIconService();
    var concurrent = await Task.WhenAll(Enumerable.Range(0, 8).Select(_ => Task.Run(() => concurrentService.Get(channel, reference))));
    if (concurrent.Any(icon => !ReferenceEquals(icon, concurrent[0]))) throw new Exception("Concurrent dashboard/device requests must reuse one cached result.");
}
Console.WriteLine("PASS: exact RGB565 bytes, hash, native dimensions, and cache reuse.");
var pacing = Stopwatch.StartNew();
for (int i = 0; i < 34; i++) await Task.Delay(1);
Console.WriteLine($"Wi-Fi pacing alone (34 x Task.Delay(1)): {pacing.Elapsed.TotalMilliseconds:F2}ms");
pacing.Restart();
for (int i = 0; i < 34; i++) await Task.Yield();
Console.WriteLine($"Cooperative yields (34 x Task.Yield): {pacing.Elapsed.TotalMilliseconds:F2}ms");
var mixer = new AppMixerService(); var iconService = new AppIconService();
foreach (var channel in mixer.Read().Where(channel => channel.Available))
{
    var icon = iconService.Get(channel.Id, mixer.IconPath(channel.Id));
    var wire = VerifyWire(icon);
    Console.WriteLine($"Available {channel.Name} ({icon.SourceWidth}x{icon.SourceHeight}): {wire.Encoding} {wire.Data.Length}/{icon.Pixels.Length} bytes, {(wire.Data.Length + 767) / 768} chunks");
}

IconWirePayload VerifyWire(AppIconData icon)
{
    var wire = IconWirePayload.Create(icon.Pixels);
    if (wire.Encoding == "raw") return wire;
    var decoded = new List<byte>();
    for (int i = 0; i < wire.Data.Length; i += 4)
        for (int count = wire.Data[i] | wire.Data[i + 1] << 8; count > 0; count--)
        { decoded.Add(wire.Data[i + 2]); decoded.Add(wire.Data[i + 3]); }
    if (!decoded.SequenceEqual(icon.Pixels)) throw new Exception("Compressed native icon differs from original RGB565 pixels.");
    return wire;
}

// A packaged executable without PE icons must use its manifest's high resolution asset.
var fixture = Path.Combine(Path.GetTempPath(), "Waveshare.IconProbe." + Guid.NewGuid().ToString("N"));
Directory.CreateDirectory(Path.Combine(fixture, "Assets"));
try
{
    var executable = Path.Combine(fixture, "Packaged.exe");
    File.WriteAllBytes(executable, []);
    File.WriteAllText(Path.Combine(fixture, "AppxManifest.xml"), """
        <?xml version="1.0" encoding="utf-8"?>
        <Package xmlns="urn:fixture" xmlns:uap="urn:visual"><Applications>
          <Application Executable="Other.exe"><uap:VisualElements Square150x150Logo="Assets\Wrong.png" /></Application>
          <Application Executable="Packaged.exe"><uap:VisualElements Square44x44Logo="Assets\Small.png" Square150x150Logo="Assets\Large.png" /></Application>
        </Applications></Package>
        """);
    SaveAsset("Small.targetsize-48_altform-unplated.png", 48, Color.Green);
    SaveAsset("Large.scale-200.png", 300, Color.Red);
    SaveAsset("Wrong.png", 320, Color.Blue);
    var packaged = new AppIconService().Get("fixture", executable);
    if (packaged.SourceWidth != 300 || packaged.SourceHeight != 300) throw new Exception("Packaged executable did not select its matching manifest application's 300px qualified logo.");
    if (packaged.Pixels[(160 * 320 + 160) * 2] != 0xf8) throw new Exception("Manifest logo pixels did not reach RGB565 payload.");
    // Realtek's large tile already cuts its artwork at the right/bottom edge.
    // Prefer complete artwork, even if a cropped tile has more canvas pixels.
    File.WriteAllText(Path.Combine(fixture, "AppxManifest.xml"), """
        <Package><Applications><Application Executable="Packaged.exe"><VisualElements Square44x44Logo="Assets\Complete.png" Square150x150Logo="Assets\Clipped.png"><DefaultTile Wide310x150Logo="Assets\Wide.png" /></VisualElements></Application></Applications></Package>
        """);
    using (var image = new Bitmap(300,300))
    {
        using (var graphics = Graphics.FromImage(image)) { graphics.Clear(Color.Transparent); graphics.FillEllipse(Brushes.White,80,80,260,260); }
        image.Save(Path.Combine(fixture,"Assets","Clipped.png"));
    }
    using (var image = new Bitmap(88,88))
    {
        using (var graphics = Graphics.FromImage(image)) { graphics.Clear(Color.Transparent); graphics.FillEllipse(Brushes.White,20,20,48,48); }
        image.Save(Path.Combine(fixture,"Assets","Complete.png"));
    }
    if (new AppIconService().Get("fixture",executable).SourceWidth != 88) throw new Exception("Cropped large tile must not replace a complete app icon.");
    using (var image = new Bitmap(620,300))
    {
        using (var graphics = Graphics.FromImage(image)) { graphics.Clear(Color.Transparent); graphics.FillEllipse(Brushes.White,350,70,180,180); }
        image.Save(Path.Combine(fixture,"Assets","Wide.png"));
    }
    var complete = new AppIconService().Get("fixture",executable);
    if (complete.SourceWidth != 620 || complete.SourceHeight != 300) throw new Exception("Complete compact artwork from a wide tile should replace the cropped square tile.");
    File.WriteAllText(Path.Combine(fixture, "AppxManifest.xml"), $$"""
        <Package><Applications><Application Executable="Packaged.exe"><VisualElements Square150x150Logo="..\{{Path.GetFileName(fixture)}}.outside.png" /></Application></Applications></Package>
        """);
    var fallback = new AppIconService().Get("fixture", null);
    var outside = fixture + ".outside.png";
    using (var image = new Bitmap(300, 300)) image.Save(outside);
    try
    {
        if (new AppIconService().Get("fixture", executable).Hash != fallback.Hash) throw new Exception("Manifest artwork must not escape the package directory.");
    }
    finally { File.Delete(outside); }
    File.WriteAllText(Path.Combine(fixture, "AppxManifest.xml"), "<not-valid");
    if (new AppIconService().Get("fixture", executable).Hash != fallback.Hash) throw new Exception("Malformed manifest must fall back without breaking rendering.");
    File.Delete(Path.Combine(fixture, "AppxManifest.xml"));
    var generic = new AppIconService().Get("fixture", executable);
    if (generic.Hash != fallback.Hash) throw new Exception("Generic Windows executable icon must use the deliberate fallback.");
    Console.WriteLine("PASS: packaged executable logo variants and generic executable fallback.");

    void SaveAsset(string name, int size, Color color)
    {
        using var image = new Bitmap(size, size);
        using (var graphics = Graphics.FromImage(image)) graphics.Clear(color);
        image.Save(Path.Combine(fixture, "Assets", name));
    }
}
finally { Directory.Delete(fixture, true); }

using (var fallbackSource = (Bitmap)typeof(AppIconService).Assembly.GetType("Waveshare.Companion.SystemIconRenderer")!.GetMethod("Render")!.Invoke(null, new object[] { false })!)
{
    var white = new List<Point>();
    for (int y = 0; y < 320; y++) for (int x = 0; x < 320; x++)
    {
        var pixel = fallbackSource.GetPixel(x, y);
        if (pixel.A > 128 && pixel.R > 230 && pixel.G > 230 && pixel.B > 230) white.Add(new Point(x, y));
    }
    if (white.Count == 0 || white.Max(point => point.X) - white.Min(point => point.X) > 180 || white.Max(point => point.Y) - white.Min(point => point.Y) > 180)
        throw new Exception("Fallback glyph needs safe padding within its blue badge.");
}
