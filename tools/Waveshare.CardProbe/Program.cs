using System.Collections.Concurrent;
using System.Diagnostics;
using System.Security.Cryptography;
using Waveshare.Companion;
using Waveshare.Core;

var settings = WifiSettings.Load() ?? throw new Exception("No saved pairing.");
using var wifi = new WifiConnection();
var pending = new ConcurrentDictionary<string, TaskCompletionSource<string>>();
wifi.CommandReceived += (_, command) =>
{
    if (command.Type == "icon_ack" && command.Transfer is { } token && pending.TryGetValue(token, out var completion))
        completion.TrySetResult(command.Target + ":" + command.Value);
};
await wifi.OpenAsync(settings.Host, settings.Key);
var mixer = new AppMixerService(); var icons = new AppIconService();
var channels = mixer.Read().Where(c => c.Available).Take(10).ToArray();
var cards = channels.ToDictionary(c => c.Id, c => icons.Get(c.Id, mixer.IconPath(c.Id)));
void State(MixerChannel channel) => wifi.Send(new { type = "state", version = 1, volume = channel.Volume, muted = false,
    title = "", artist = "", playback = "Paused", position = 0, duration = 0, mixerId = channel.Id, mixerName = channel.Name,
    mixerIndex = 1, mixerCount = channels.Length, mixerAvailable = true, mixerRequest = 0 });

async Task Load(MixerChannel channel, bool cached)
{
    State(channel);
    var icon = cards[channel.Id]; var token = Guid.NewGuid().ToString("N");
    var completion = new TaskCompletionSource<string>(TaskCreationOptions.RunContinuationsAsynchronously); pending[token] = completion;
    var watch = Stopwatch.StartNew(); int sent = 0;
    wifi.Send(new { type = "icon_begin", version = 1, target = channel.Id, value = icon.Hash, transfer = token, bytes = icon.Pixels.Length, width = 320, height = 320 });
    for (int offset = 0; offset < icon.Pixels.Length && !completion.Task.IsCompleted; offset += 768)
    {
        if (offset % (768 * 8) == 0) await Task.Delay(1);
        if (completion.Task.IsCompleted) break;
        wifi.Send(new { type = "icon_chunk", version = 1, target = channel.Id, value = icon.Hash, transfer = token, offset,
            data = Convert.ToBase64String(icon.Pixels, offset, Math.Min(768, icon.Pixels.Length - offset)) }); sent++;
        if (sent % 64 == 0) State(channel);
    }
    if (!completion.Task.IsCompleted) wifi.Send(new { type = "icon_end", version = 1, target = channel.Id, value = icon.Hash, transfer = token });
    if (await completion.Task.WaitAsync(TimeSpan.FromSeconds(10)) != channel.Id + ":" + icon.Hash) throw new Exception("Bad ACK: " + channel.Name);
    pending.TryRemove(token, out _);
    var actual = await DeviceHttp.GetInfoAsync(settings);
    if (actual.IconTarget != channel.Id || actual.IconHash != icon.Hash) throw new Exception("Card not displayed: " + channel.Name);
    if (cached && sent >= icon.Pixels.Length / 768) throw new Exception("Cache missed: " + channel.Name);
    Console.WriteLine($"PASS: {channel.Name}, {(cached ? "cached" : "loaded")}, {sent} chunks, {watch.ElapsedMilliseconds}ms");
}

foreach (var channel in channels) await Load(channel, false);
foreach (var channel in channels.Reverse()) await Load(channel, true);

if (channels.Length >= 2)
{
    var a = channels[0]; var b = channels[1]; var original = cards[a.Id];
    State(a);
    var changed = original.Pixels.ToArray(); changed[0] ^= 1;
    var badHash = Convert.ToHexStringLower(SHA256.HashData(changed))[..16]; var oldToken = Guid.NewGuid().ToString("N");
    wifi.Send(new { type = "icon_begin", version = 1, target = a.Id, value = badHash, transfer = oldToken, bytes = changed.Length, width = 320, height = 320 });
    wifi.Send(new { type = "icon_chunk", version = 1, target = a.Id, value = badHash, transfer = oldToken, offset = 0, data = Convert.ToBase64String(changed, 0, 768) });
    State(b); State(a);
    wifi.Send(new { type = "icon_chunk", version = 1, target = a.Id, value = badHash, transfer = oldToken, offset = 768, data = Convert.ToBase64String(changed, 768, 768) });
    await Load(a, true);
    Console.WriteLine("PASS: interrupted transfer A-B-A and stale chunks preserve cached card");
}
var info = await DeviceHttp.GetInfoAsync(settings);
if (info.TransportMenuVisible) throw new Exception("Transport controls should be hidden by default.");
Console.WriteLine("PASS: transport menu hidden by default");
if (info.ArcRotation != 0 || info.ArcStart != 130 || info.ArcEnd != 50 || info.ArcMode != 0 || (info.ArcColor & 255) < 200 || ((info.ArcColor >> 16) & 255) > 80)
    throw new Exception($"Wrong arc appearance: rotation={info.ArcRotation}, color={info.ArcColor:X6}");
if (info.IconCacheCount < channels.Length) throw new Exception("Not all cards retained.");
Console.WriteLine($"PASS: arc rotation {info.ArcRotation}, blue #{info.ArcColor:X6}, {info.IconCacheCount} cached cards");
Console.WriteLine("Card tests did not change Windows audio volumes.");
try
{
    foreach (var value in new[] { 0, 50, 100 })
    {
        wifi.Send(new { type = "state", version = 1, volume = value, muted = false, mixerId = "master", mixerAvailable = true, mixerRequest = 0 });
        await Task.Delay(200);
        var arc = await DeviceHttp.GetInfoAsync(settings);
        if (arc.ArcValue != value || arc.ArcIndicatorStart != 130 || arc.ArcIndicatorEnd % 360 != (130 + value * 280 / 100) % 360)
            throw new Exception($"Incorrect clock arc at {value}%: {arc.ArcIndicatorStart}->{arc.ArcIndicatorEnd}");
    }
    Console.WriteLine("PASS: arc 0/50/100% runs clockwise 130->270->410 degrees, 80-degree lower gap");
    foreach (var value in new[] { 35, info.Brightness })
    {
        wifi.Send(new { type = "brightness", version = 1, value });
        await Task.Delay(200);
        if ((await DeviceHttp.GetInfoAsync(settings)).Brightness != value) throw new Exception("Brightness command not applied.");
    }
    Console.WriteLine("PASS: brightness changed to 35% and restored to original value");
}
finally
{
    wifi.Send(new { type = "brightness", version = 1, value = info.Brightness });
    State(channels[0]);
}
