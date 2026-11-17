using Waveshare.Core;

internal static class IconWireChecks
{
    public static void Run(Action<bool, string> check)
    {
        var red = Enumerable.Repeat(new byte[] { 0xf8, 0x00 }, 5).SelectMany(x => x).ToArray();
        var encoded = IconWirePayload.Create(red);
        check(encoded.Encoding == "rle565" && encoded.Data.SequenceEqual(new byte[] { 5, 0, 0xf8, 0 }), "RLE565 count is little endian and pixel retains raw byte order");
        check(Decode(encoded.Data).SequenceEqual(red), "RLE565 preserves raw big endian RGB565 pixels");
        var mixed = new byte[] { 0xf8, 0, 0xf8, 0, 0xf8, 0, 7, 0xe0, 7, 0xe0, 7, 0xe0, 0, 0x1f, 0, 0x1f, 0, 0x1f };
        var mixedWire = IconWirePayload.Create(mixed);
        check(mixedWire.Data.SequenceEqual(new byte[] { 3, 0, 0xf8, 0, 3, 0, 7, 0xe0, 3, 0, 0, 0x1f }) && Decode(mixedWire.Data).SequenceEqual(mixed), "RLE565 distinct color runs preserve boundaries and order");
        var equalSize = new byte[] { 0xf8, 0, 0xf8, 0 };
        check(ReferenceEquals(IconWirePayload.Create(equalSize).Data, equalSize), "equal size encoding keeps raw wire format");
        var runs = new byte[65536 * 2];
        var longRun = IconWirePayload.Create(runs);
        check(longRun.Data.SequenceEqual(new byte[] { 255, 255, 0, 0, 1, 0, 0, 0 }), "RLE565 splits runs at 65535 pixels");
        check(Decode(longRun.Data).SequenceEqual(runs), "RLE565 long run round trip");
        var noise = Enumerable.Range(0, 300).SelectMany(i => new[] { (byte)(i >> 8), (byte)i }).ToArray();
        var raw = IconWirePayload.Create(noise);
        check(raw.Encoding == "raw" && ReferenceEquals(raw.Data, noise), "incompressible pixels keep original raw buffer");
        check(IconWirePayload.Create(red, false).Encoding == "raw", "older firmware always receives raw pixels");
        check(IconWirePayload.SupportsFirmware("0.10.3") && IconWirePayload.SupportsFirmware("0.11.0") && !IconWirePayload.SupportsFirmware("0.10.2") && !IconWirePayload.SupportsFirmware("unknown"), "compressed icons require firmware 0.10.3 or newer");
        check(!IconWirePayload.SupportsFirmware("MediaKnob-0.10.2") && IconWirePayload.SupportsFirmware("MediaKnob-0.10.3") && IconWirePayload.SupportsFirmware("MediaKnob-0.11.0"), "actual MediaKnob hello banners enable compression from 0.10.3");
        check(red.SequenceEqual(Enumerable.Repeat(new byte[] { 0xf8, 0 }, 5).SelectMany(x => x)), "wire encoding leaves raw hash input immutable");
    }

    private static byte[] Decode(byte[] data)
    {
        var pixels = new List<byte>();
        for (int i = 0; i < data.Length; i += 4)
        {
            int count = data[i] | data[i + 1] << 8;
            if (count == 0) throw new Exception("Zero RLE run");
            for (int n = 0; n < count; n++) { pixels.Add(data[i + 2]); pixels.Add(data[i + 3]); }
        }
        return pixels.ToArray();
    }
}
