namespace Waveshare.Core;

public static class IconPixels
{
    // Big-endian RGB565 matches LVGL's LV_COLOR_16_SWAP=1 display buffer.
    public static byte[] EncodeRgb565(ReadOnlySpan<byte> rgb)
    {
        if (rgb.Length % 3 != 0) throw new ArgumentException("Expected RGB24 pixels.");
        var output = new byte[rgb.Length / 3 * 2];
        for (var pixel = 0; pixel < rgb.Length / 3; pixel++)
        {
            var value = (ushort)(((rgb[pixel * 3] >> 3) << 11) | ((rgb[pixel * 3 + 1] >> 2) << 5) | (rgb[pixel * 3 + 2] >> 3));
            output[pixel * 2] = (byte)(value >> 8); output[pixel * 2 + 1] = (byte)value;
        }
        return output;
    }
}
