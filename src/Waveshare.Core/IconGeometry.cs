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

    public static IconRectangle FitCircular(ReadOnlySpan<byte> alpha, int width, int height,
        IconRectangle source, int canvas, int padding, double safeRadius)
    {
        if (alpha.Length != width * height || source.X < 0 || source.Y < 0 ||
            source.X + source.Width > width || source.Y + source.Height > height ||
            !double.IsFinite(safeRadius) || safeRadius <= 0) throw new ArgumentException("Invalid icon geometry.");
        var destination = FitCentered(source, canvas, padding);
        double sx = (double)destination.Width / source.Width, sy = (double)destination.Height / source.Height;
        double center = canvas / 2.0, farthestSquared = 0;
        for (int y = source.Y; y < source.Y + source.Height; y++)
        for (int x = source.X; x < source.X + source.Width; x++)
        {
            if (alpha[y * width + x] < 16) continue;
            double x0 = destination.X + (x - source.X) * sx - center;
            double y0 = destination.Y + (y - source.Y) * sy - center;
            double dx = Math.Max(Math.Abs(x0), Math.Abs(x0 + sx));
            double dy = Math.Max(Math.Abs(y0), Math.Abs(y0 + sy));
            farthestSquared = Math.Max(farthestSquared, dx * dx + dy * dy);
        }
        if (farthestSquared <= safeRadius * safeRadius) return destination;
        double scale = safeRadius / Math.Sqrt(farthestSquared);
        int fittedWidth = Math.Max(1, (int)Math.Floor(destination.Width * scale));
        int fittedHeight = Math.Max(1, (int)Math.Floor(destination.Height * scale));
        return new((canvas - fittedWidth) / 2, (canvas - fittedHeight) / 2, fittedWidth, fittedHeight);
    }
}
