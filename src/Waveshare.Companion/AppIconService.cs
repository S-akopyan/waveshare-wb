using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using Waveshare.Core;

namespace Waveshare.Companion;

public sealed record AppIconData(string Hash, byte[] Pixels, int SourceWidth, int SourceHeight);

public sealed class AppIconService
{
    public const int Size = 320;
    private const uint NativeSize = 256;
    private readonly Dictionary<string, AppIconData> cache = new();
    public AppIconData Get(string channel, string? reference)
    {
        // The device sender can prepare an icon off the UI thread while the
        // dashboard requests the same icon. Keep one immutable result per key.
        lock (cache) return GetCached(channel, reference);
    }

    private AppIconData GetCached(string channel, string? reference)
    {
        var key = channel + ":" + reference;
        if (cache.TryGetValue(key, out var cached)) return cached;
        using var bitmap = new Bitmap(Size, Size);
        using var source = channel == "master" ? SystemIconRenderer.Render(true) : Extract(reference);
        var sourceBytes = ReadArgb(source);
        var alpha = new byte[source.Width * source.Height];
        for (int i = 0; i < alpha.Length; i++) alpha[i] = sourceBytes[i * 4 + 3];
        var bounds = IconGeometry.AlphaBounds(alpha, source.Width, source.Height);
        // App artwork displays at264px inside radius148. Radius174 on the
        // 320px source leaves extra room for resampling/antialiasing at corners.
        var destination = channel == "master" ? IconGeometry.FitCentered(bounds, Size, 10)
            : IconGeometry.FitCircular(alpha, source.Width, source.Height, bounds, Size, 10, 174);
        using (var graphics = Graphics.FromImage(bitmap))
        {
            graphics.Clear(Color.FromArgb(9, 9, 11));
            graphics.InterpolationMode = InterpolationMode.HighQualityBicubic;
            graphics.PixelOffsetMode = PixelOffsetMode.HighQuality;
            using var attributes = new System.Drawing.Imaging.ImageAttributes();
            attributes.SetWrapMode(WrapMode.TileFlipXY);
            graphics.DrawImage(source, new Rectangle(destination.X, destination.Y, destination.Width, destination.Height),
                bounds.X, bounds.Y, bounds.Width, bounds.Height, GraphicsUnit.Pixel, attributes);
        }
        var rgb = new byte[Size * Size * 3];
        var rendered = ReadArgb(bitmap);
        for (int i = 0; i < Size * Size; i++)
        {
            var offset = i * 3;
            rgb[offset] = rendered[i * 4 + 2]; rgb[offset + 1] = rendered[i * 4 + 1]; rgb[offset + 2] = rendered[i * 4];
        }
        var pixels = IconPixels.EncodeRgb565(rgb);
        var result = new AppIconData(Convert.ToHexStringLower(SHA256.HashData(pixels))[..16], pixels, source.Width, source.Height);
        cache[key] = result; return result;
    }

    private static byte[] ReadArgb(Bitmap bitmap)
    {
        var data = bitmap.LockBits(new Rectangle(0, 0, bitmap.Width, bitmap.Height), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        try
        {
            int rowBytes = bitmap.Width * 4;
            var bytes = new byte[rowBytes * bitmap.Height];
            for (int y = 0; y < bitmap.Height; y++)
                Marshal.Copy(IntPtr.Add(data.Scan0, y * data.Stride), bytes, y * rowBytes, rowBytes);
            return bytes;
        }
        finally { bitmap.UnlockBits(data); }
    }

    private static Bitmap Extract(string? reference)
    {
        if (!string.IsNullOrWhiteSpace(reference))
        {
            var path = Environment.ExpandEnvironmentVariables(reference.Trim()); int resource = 0;
            var comma = path.LastIndexOf(',');
            if (comma > 0 && int.TryParse(path[(comma + 1)..], out var parsed)) { resource = parsed; path = path[..comma]; }
            path = path.Trim('"');
            try
            {
                var packaged = PackageIconResolver.Resolve(path);
                if (packaged is not null) return packaged;
            }
            catch (Exception ex) when (ex is ArgumentException or IOException or UnauthorizedAccessException or System.Xml.XmlException or System.Runtime.InteropServices.ExternalException) { }
            // An EXE without icon resources yields Windows' generic placeholder via
            // ExtractAssociatedIcon. Treat that as missing artwork, not an app logo.
            if (File.Exists(path) && ExtractIconCount(path, -1, 0, 0, 0) == 0)
                return SystemIconRenderer.Render(false);
            nint large = 0, small = 0;
            try
            {
                if (SHDefExtractIcon(path, resource, 0, out large, out small, NativeSize) == 0 || ExtractIconEx(path, resource, out large, out small, 1) > 0)
                {
                    var handle = large != 0 ? large : small;
                    if (handle != 0) { using var icon = Icon.FromHandle(handle); return icon.ToBitmap(); }
                }

            }
            catch (Exception ex) when (ex is ArgumentException or IOException or System.ComponentModel.Win32Exception) { }
            finally { if (large != 0) DestroyIcon(large); if (small != 0 && small != large) DestroyIcon(small); }
        }
        return SystemIconRenderer.Render(false);
    }

    [DllImport("shell32.dll", EntryPoint = "ExtractIconExW", CharSet = CharSet.Unicode)]
    private static extern uint ExtractIconCount(string file, int index, nint large, nint small, uint count);
    [DllImport("shell32.dll", CharSet = CharSet.Unicode)]
    private static extern uint ExtractIconEx(string file, int index, out nint large, out nint small, uint count);
    [DllImport("shell32.dll", EntryPoint = "SHDefExtractIconW", CharSet = CharSet.Unicode)]
    private static extern int SHDefExtractIcon(string file, int index, uint flags, out nint large, out nint small, uint size);
    [DllImport("user32.dll")] [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool DestroyIcon(nint icon);
}
