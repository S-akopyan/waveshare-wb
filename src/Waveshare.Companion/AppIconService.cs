using System.Drawing.Drawing2D;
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
        var key = channel + ":" + reference;
        if (cache.TryGetValue(key, out var cached)) return cached;
        using var bitmap = new Bitmap(Size, Size);
        using var source = channel == "master" ? SystemIconRenderer.Render(true) : Extract(reference);
        var alpha = new byte[source.Width * source.Height];
        for (int y = 0; y < source.Height; y++) for (int x = 0; x < source.Width; x++) alpha[y * source.Width + x] = source.GetPixel(x, y).A;
        var bounds = IconGeometry.AlphaBounds(alpha, source.Width, source.Height);
        var destination = IconGeometry.FitCentered(bounds, Size, 10);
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
        for (int y = 0; y < Size; y++) for (int x = 0; x < Size; x++)
        {
            var color = bitmap.GetPixel(x, y); var offset = (y * Size + x) * 3;
            rgb[offset] = color.R; rgb[offset + 1] = color.G; rgb[offset + 2] = color.B;
        }
        var pixels = IconPixels.EncodeRgb565(rgb);
        var result = new AppIconData(Convert.ToHexStringLower(SHA256.HashData(pixels))[..16], pixels, source.Width, source.Height);
        cache[key] = result; return result;
    }

    private static Bitmap Extract(string? reference)
    {
        if (!string.IsNullOrWhiteSpace(reference))
        {
            var path = Environment.ExpandEnvironmentVariables(reference.Trim()); int resource = 0;
            var comma = path.LastIndexOf(',');
            if (comma > 0 && int.TryParse(path[(comma + 1)..], out var parsed)) { resource = parsed; path = path[..comma]; }
            path = path.Trim('"');
            nint large = 0, small = 0;
            try
            {
                if (SHDefExtractIcon(path, resource, 0, out large, out small, NativeSize) == 0 || ExtractIconEx(path, resource, out large, out small, 1) > 0)
                {
                    var handle = large != 0 ? large : small;
                    if (handle != 0) { using var icon = Icon.FromHandle(handle); return icon.ToBitmap(); }
                }
                using var associated = Icon.ExtractAssociatedIcon(path);
                if (associated is not null) return associated.ToBitmap();
            }
            catch (Exception ex) when (ex is ArgumentException or IOException or System.ComponentModel.Win32Exception) { }
            finally { if (large != 0) DestroyIcon(large); if (small != 0 && small != large) DestroyIcon(small); }
        }
        return SystemIconRenderer.Render(false);
    }

    [DllImport("shell32.dll", CharSet = CharSet.Unicode)]
    private static extern uint ExtractIconEx(string file, int index, out nint large, out nint small, uint count);
    [DllImport("shell32.dll", EntryPoint = "SHDefExtractIconW", CharSet = CharSet.Unicode)]
    private static extern int SHDefExtractIcon(string file, int index, uint flags, out nint large, out nint small, uint size);
    [DllImport("user32.dll")] [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool DestroyIcon(nint icon);
}
