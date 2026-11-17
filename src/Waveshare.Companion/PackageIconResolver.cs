using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Xml;
using System.Xml.Linq;

namespace Waveshare.Companion;

// Resolve installed package artwork locally; no shell activation or package enumeration.
internal static class PackageIconResolver
{
    public static Bitmap? Resolve(string executable)
    {
        if (!Path.IsPathFullyQualified(executable)) return null;
        var directory = Path.GetDirectoryName(executable);
        for (int depth = 0; depth < 5 && directory is not null; depth++, directory = Path.GetDirectoryName(directory))
        {
            var manifest = Path.Combine(directory, "AppxManifest.xml");
            if (!File.Exists(manifest)) continue;
            using var reader = XmlReader.Create(manifest, new XmlReaderSettings { DtdProcessing = DtdProcessing.Prohibit, XmlResolver = null });
            var document = XDocument.Load(reader);
            var application = document.Descendants().FirstOrDefault(element => element.Name.LocalName == "Application" &&
                string.Equals(SafeAsset(directory, (string?)element.Attribute("Executable")), executable, StringComparison.OrdinalIgnoreCase));
            if (application is null) return null;
            var visual = application.Elements().FirstOrDefault(element => element.Name.LocalName == "VisualElements");
            if (visual is null) return null;
            Bitmap? best = null;
            Artwork bestArtwork = default;
            int largestSquare = 0; bool largestSquareClipped = false;
            try
            {
                foreach (var name in new[] { "Square150x150Logo", "Square44x44Logo" })
                    Consider((string?)visual.Attribute(name), square: true, primary: true);
                // Some packages intentionally crop their large square tile while
                // keeping the complete symbol in taskbar or wide-tile artwork.
                if (largestSquareClipped)
                {
                    var tile = visual.Elements().FirstOrDefault(element => element.Name.LocalName == "DefaultTile");
                    if (tile is not null)
                        foreach (var name in new[] { "Square310x310Logo", "Square71x71Logo", "Wide310x150Logo" })
                            Consider((string?)tile.Attribute(name), square: name != "Wide310x150Logo", primary: false);
                }
                var result = best; best = null; return result;

                void Consider(string? relative, bool square, bool primary)
                {
                    foreach (var candidate in Assets(directory, relative))
                    {
                        using var image = Image.FromFile(candidate);
                        if (image.Width > 4096 || image.Height > 4096 || (square && image.Width != image.Height)) continue;
                        var replacement = new Bitmap(image.Width, image.Height, PixelFormat.Format32bppArgb);
                        using (var graphics = Graphics.FromImage(replacement)) graphics.DrawImageUnscaled(image, 0, 0);
                        var artwork = Inspect(replacement);
                        if (primary && image.Width > largestSquare)
                        { largestSquare = image.Width; largestSquareClipped = artwork.Clipped; }
                        // A wide banner is only useful if its visible content is
                        // a compact symbol, not a landscape tile or text strip.
                        if (!artwork.HasArt || (!square && (artwork.Aspect < .75 || artwork.Aspect > 1.33)))
                        { replacement.Dispose(); continue; }
                        bool better = best is null || (bestArtwork.Clipped && !artwork.Clipped) ||
                            (bestArtwork.Clipped == artwork.Clipped && artwork.Detail > bestArtwork.Detail);
                        if (!better) { replacement.Dispose(); continue; }
                        best?.Dispose(); best = replacement; bestArtwork = artwork;
                    }
                }
            }
            finally { best?.Dispose(); }
        }
        return null;
    }

    private readonly record struct Artwork(bool HasArt, bool Clipped, int Detail, double Aspect);
    private static Artwork Inspect(Bitmap bitmap)
    {
        int width = bitmap.Width, height = bitmap.Height, left = width, top = height, right = -1, bottom = -1;
        int visible = 0, edgeLeft = 0, edgeRight = 0, edgeTop = 0, edgeBottom = 0;
        var data = bitmap.LockBits(new Rectangle(0,0,width,height), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        try
        {
            var row = new byte[width * 4];
            for (int y = 0; y < height; y++)
            {
                Marshal.Copy(IntPtr.Add(data.Scan0, y * data.Stride), row, 0, row.Length);
                for (int x = 0; x < width; x++)
                {
                    if (row[x * 4 + 3] < 16) continue;
                    visible++; left = Math.Min(left,x); right = Math.Max(right,x); top = Math.Min(top,y); bottom = Math.Max(bottom,y);
                    if (x == 0) edgeLeft++; if (x == width - 1) edgeRight++;
                    if (y == 0) edgeTop++; if (y == height - 1) edgeBottom++;
                }
            }
        }
        finally { bitmap.UnlockBits(data); }
        if (visible == 0) return default;
        bool transparent = visible < width * height * .99;
        bool clipped = transparent && (edgeLeft > height * .05 || edgeRight > height * .05 || edgeTop > width * .05 || edgeBottom > width * .05);
        return new(true, clipped, Math.Min(right - left + 1, bottom - top + 1), (double)(right - left + 1) / (bottom - top + 1));
    }

    private static IEnumerable<string> Assets(string root, string? relative)
    {
        var asset = SafeAsset(root, relative);
        if (asset is null) yield break;
        var directory = Path.GetDirectoryName(asset)!;
        if (!Directory.Exists(directory)) yield break;
        var stem = Path.GetFileNameWithoutExtension(asset); var extension = Path.GetExtension(asset);
        foreach (var candidate in Directory.EnumerateFiles(directory, stem + "*" + extension).Order(StringComparer.OrdinalIgnoreCase))
        {
            var name = Path.GetFileNameWithoutExtension(candidate);
            if (name.Equals(stem, StringComparison.OrdinalIgnoreCase) || name.StartsWith(stem + ".", StringComparison.OrdinalIgnoreCase)) yield return candidate;
        }
    }

    private static string? SafeAsset(string root, string? relative)
    {
        if (string.IsNullOrWhiteSpace(relative) || Path.IsPathRooted(relative) || relative.Contains(':')) return null;
        var path = Path.GetFullPath(Path.Combine(root, relative.Replace('\\', Path.DirectorySeparatorChar)));
        return path.StartsWith(Path.TrimEndingDirectorySeparator(root) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase) ? path : null;
    }
}
