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
            using var white = new Pen(Color.FromArgb(250, 250, 250), 12)
                { StartCap = LineCap.Round, EndCap = LineCap.Round, LineJoin = LineJoin.Round };
            graphics.FillEllipse(blue, 28, 28, 264, 264);
            graphics.DrawPolygon(white, new PointF[] { new(94, 139), new(124, 139), new(163, 108), new(163, 212), new(124, 181), new(94, 181) });
            graphics.DrawArc(white, 163, 128, 54, 64, -55, 110);
            graphics.DrawArc(white, 168, 103, 84, 114, -52, 104);
        }
        return bitmap;
    }
}
