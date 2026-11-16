namespace Waveshare.Core;

public readonly record struct IconRectangle(int X, int Y, int Width, int Height);

public static class IconGeometry
{
    public static IconRectangle AlphaBounds(ReadOnlySpan<byte> alpha, int width, int height)
    {
        if (width <= 0 || height <= 0 || alpha.Length != width * height) throw new ArgumentException("Invalid alpha plane.");
        int left = width, top = height, right = -1, bottom = -1;
        for (int y = 0; y < height; y++) for (int x = 0; x < width; x++)
        {
            if (alpha[y * width + x] < 16) continue;
            left = Math.Min(left, x); right = Math.Max(right, x);
            top = Math.Min(top, y); bottom = Math.Max(bottom, y);
        }
        return right < left ? new(0, 0, width, height) : new(left, top, right - left + 1, bottom - top + 1);
    }

    public static IconRectangle FitCentered(IconRectangle source, int canvas, int padding)
    {
        if (source.Width <= 0 || source.Height <= 0 || canvas <= padding * 2 || padding < 0) throw new ArgumentException("Invalid icon geometry.");
        double scale = (double)(canvas - padding * 2) / Math.Max(source.Width, source.Height);
        int width = Math.Max(1, (int)Math.Round(source.Width * scale)), height = Math.Max(1, (int)Math.Round(source.Height * scale));
        return new((canvas - width) / 2, (canvas - height) / 2, width, height);
    }
}
