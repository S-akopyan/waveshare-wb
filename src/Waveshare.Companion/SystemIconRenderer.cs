using System.Drawing.Drawing2D;

namespace Waveshare.Companion;

internal static class SystemIconRenderer
{
    public static Bitmap Render(bool speaker)
    {
        var bitmap = new Bitmap(320, 320);
        using var graphics = Graphics.FromImage(bitmap);
        graphics.Clear(Color.Transparent); graphics.SmoothingMode = SmoothingMode.AntiAlias;
        if (speaker)
        {
            using var outline = new Pen(Color.FromArgb(250, 250, 250), 9)
                { StartCap = LineCap.Round, EndCap = LineCap.Round, LineJoin = LineJoin.Round };
            graphics.DrawPolygon(outline, new PointF[] { new(48, 132), new(98, 132), new(154, 86), new(154, 234), new(98, 188), new(48, 188) });
            graphics.DrawArc(outline, 150, 121, 62, 78, -55, 110);
            graphics.DrawArc(outline, 141, 88, 126, 144, -52, 104);
        }
        else
        {
            using var blue = new SolidBrush(Color.FromArgb(59, 130, 246));
            using var white = new SolidBrush(Color.FromArgb(250, 250, 250));
            graphics.FillRectangle(blue, 45, 45, 100, 100); graphics.FillRectangle(white, 175, 45, 100, 100);
            graphics.FillRectangle(white, 45, 175, 100, 100); graphics.FillRectangle(blue, 175, 175, 100, 100);
        }
        return bitmap;
    }
}

