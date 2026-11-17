namespace Waveshare.Core;

public sealed record IconWirePayload(string Encoding, byte[] Data)
{
    public static bool SupportsFirmware(string firmware)
    {
        const string prefix = "MediaKnob-";
        var number = firmware.StartsWith(prefix, StringComparison.Ordinal) ? firmware[prefix.Length..] : firmware;
        return Version.TryParse(number, out var version) && version >= new Version(0, 10, 3);
    }

    // Runs contain a little-endian count followed by the two original RGB565
    // bytes in their existing wire order. Hashes always use the decoded pixels.
    public static IconWirePayload Create(byte[] pixels, bool allowCompression = true)
    {
        if (pixels.Length % 2 != 0) throw new ArgumentException("Expected complete RGB565 pixels.", nameof(pixels));
        if (!allowCompression || pixels.Length == 0) return new("raw", pixels);
        var encoded = new List<byte>();
        for (int offset = 0; offset < pixels.Length;)
        {
            int count = 1;
            while (count < ushort.MaxValue && offset + count * 2 < pixels.Length &&
                pixels[offset + count * 2] == pixels[offset] && pixels[offset + count * 2 + 1] == pixels[offset + 1]) count++;
            encoded.Add((byte)count); encoded.Add((byte)(count >> 8));
            encoded.Add(pixels[offset]); encoded.Add(pixels[offset + 1]);
            if (encoded.Count >= pixels.Length) return new("raw", pixels);
            offset += count * 2;
        }
        return new("rle565", encoded.ToArray());
    }
}
