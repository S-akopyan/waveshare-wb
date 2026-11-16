using System.Diagnostics;
using NAudio.Wave;
using Waveshare.Companion;
using Waveshare.Core;

using var output = new WasapiOut();
output.Init(new SilenceProvider(WaveFormat.CreateIeeeFloatWaveFormat(48000, 2)));
output.Play();
var mixer = new AppMixerService();
using var process = Process.GetCurrentProcess();
var ownId = MixerChannels.IdFor(process.MainModule!.FileName!);
MixerChannel? own = null;
for (int i = 0; i < 30 && own is null; i++) { own = mixer.Read().FirstOrDefault(c => c.Id == ownId); if (own is null) Thread.Sleep(100); }
if (own?.Volume is not int initial) throw new Exception("Own silent test session did not appear.");
var before = mixer.Read().ToDictionary(c => c.Id);
try
{
    mixer.SetVolume(ownId, 36);
    var changed = mixer.Read().Single(c => c.Id == ownId);
    if (changed.Volume != 36) throw new Exception("Per-app volume did not apply.");
    Console.WriteLine("PASS: real WASAPI session volume changed independently");
    mixer.SetMute(ownId, true);
    if (!mixer.Read().Single(c => c.Id == ownId).Muted) throw new Exception("Per-app mute did not apply.");
    Console.WriteLine("PASS: real WASAPI session mute");
    var after = mixer.Read();
    foreach (var other in after.Where(c => c.Id != ownId))
        if (before.TryGetValue(other.Id, out var prior) && (prior.Volume != other.Volume || prior.Muted != other.Muted))
            throw new Exception("Another channel changed: " + other.Name);
    Console.WriteLine("PASS: master and all other app channels unchanged");
    var icon = new AppIconService().Get(ownId, mixer.IconPath(ownId));
    if (icon.Pixels.Length != AppIconService.Size * AppIconService.Size * 2 || icon.Hash.Length != 16) throw new Exception("Icon conversion failed.");
    Console.WriteLine($"PASS: Windows icon extracted ({icon.SourceWidth}x{icon.SourceHeight}) and rendered to {AppIconService.Size}px RGB565");
    var masterIcon = new AppIconService().Get("master", Path.Combine(Environment.SystemDirectory, "SndVol.exe"));
    Console.WriteLine($"Master icon resource: {masterIcon.SourceWidth}x{masterIcon.SourceHeight}");
    Console.WriteLine("Available channels: " + string.Join(", ", after.Where(c => c.Id != ownId).Select(c => c.Name)));
    if (args.Contains("--preview"))
    {
        var previews = after.Where(c => c.Id != ownId).Take(5).ToArray();
        using var canvas = new Bitmap(previews.Length * AppIconService.Size, AppIconService.Size + 40);
        using var graphics = Graphics.FromImage(canvas); graphics.Clear(Color.FromArgb(17, 24, 32));
        using var font = new Font("Segoe UI", 10);
        var extraction = new AppIconService();
        for (int i = 0; i < previews.Length; i++)
        {
            var data = extraction.Get(previews[i].Id, mixer.IconPath(previews[i].Id));
            using var image = new Bitmap(AppIconService.Size, AppIconService.Size);
            for (int y = 0; y < image.Height; y++) for (int x = 0; x < image.Width; x++)
            {
                int offset = (y * image.Width + x) * 2;
                int pixel = (data.Pixels[offset] << 8) | data.Pixels[offset + 1];
                image.SetPixel(x, y, Color.FromArgb(((pixel >> 11) & 31) * 255 / 31, ((pixel >> 5) & 63) * 255 / 63, (pixel & 31) * 255 / 31));
            }
            graphics.DrawImageUnscaled(image, i * AppIconService.Size, 0);
            graphics.DrawString(previews[i].Name, font, Brushes.White, new RectangleF(i * AppIconService.Size + 5, AppIconService.Size + 5, AppIconService.Size - 10, 30));
            Console.WriteLine($"Preview: {previews[i].Name}, resource {data.SourceWidth}x{data.SourceHeight}");
        }
        canvas.Save(Path.GetFullPath("artifacts/icon-preview.png"));
    }
}
finally
{
    mixer.SetVolume(ownId, initial); mixer.SetMute(ownId, own.Muted); output.Stop();
}
