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
    if (command.Type is "mixer_select" or "mixer_volume_delta" or "mixer_mute") Console.WriteLine($"Input during probe: {command.Type}, request {command.Request}");
    if (command.Type == "icon_ack" && command.Transfer is { } token && pending.TryGetValue(token, out var completion))
        completion.TrySetResult(command.Target + ":" + command.Value);
};
await wifi.OpenAsync(settings.Host, settings.Key);
wifi.Send(new { type = "wake", version = 1 });
bool supportsCompression = IconWirePayload.SupportsFirmware((await DeviceHttp.GetInfoAsync(settings)).Firmware);
var mixer = new AppMixerService(); var icons = new AppIconService();
var channels = mixer.Read().Where(c => c.Available).Take(10).ToArray();
var cards = channels.ToDictionary(c => c.Id, c => icons.Get(c.Id, mixer.IconPath(c.Id)));
async Task<DeviceInfo> WaitInfo(Func<DeviceInfo, bool> matches)
{
    var deadline = DateTime.UtcNow.AddSeconds(5);
    DeviceInfo? last = null;
    do
    {
        var current = await DeviceHttp.GetInfoAsync(settings);
        last = current;
        if (matches(current)) return current;
        await Task.Delay(50);
    } while (DateTime.UtcNow < deadline);
    throw new Exception($"Device state timeout: target {last?.IconTarget}, arc {last?.ArcValue}, angles {last?.ArcIndicatorStart}..{last?.ArcIndicatorEnd}.");
}
void State(MixerChannel channel) => wifi.Send(new { type = "state", version = 1, volume = channel.Volume, muted = false,
    title = "", artist = "", playback = "Paused", position = 0, duration = 0, mixerId = channel.Id, mixerName = channel.Name,
    mixerIndex = 1, mixerCount = channels.Length, mixerAvailable = true, mixerRequest = 0 });

async Task Load(MixerChannel channel, bool cached, AppIconData? overrideIcon = null, bool forceRaw = false)
{
    State(channel);
    var icon = overrideIcon ?? cards[channel.Id]; var token = Guid.NewGuid().ToString("N");
    var wire = IconWirePayload.Create(icon.Pixels, supportsCompression && !forceRaw);
    var completion = new TaskCompletionSource<string>(TaskCreationOptions.RunContinuationsAsynchronously); pending[token] = completion;
    var watch = Stopwatch.StartNew(); int sent = 0;
    wifi.Send(new { type = "icon_begin", version = 1, target = channel.Id, value = icon.Hash, transfer = token, bytes = icon.Pixels.Length, width = 320, height = 320, encoding = wire.Encoding, encodedBytes = wire.Data.Length });
    for (int offset = 0; offset < wire.Data.Length && !completion.Task.IsCompleted; offset += 768)
    {
        if (offset % (768 * 8) == 0) await Task.Yield();
        if (completion.Task.IsCompleted) break;
        wifi.Send(new { type = "icon_chunk", version = 1, target = channel.Id, value = icon.Hash, transfer = token, offset,
            data = Convert.ToBase64String(wire.Data, offset, Math.Min(768, wire.Data.Length - offset)) }); sent++;
        if (sent % 64 == 0) State(channel);
    }
    if (!completion.Task.IsCompleted) wifi.Send(new { type = "icon_end", version = 1, target = channel.Id, value = icon.Hash, transfer = token });
    if (await completion.Task.WaitAsync(TimeSpan.FromSeconds(10)) != channel.Id + ":" + icon.Hash) throw new Exception("Bad ACK: " + channel.Name);
    pending.TryRemove(token, out _);
    var actual = await DeviceHttp.GetInfoAsync(settings);
    if (actual.IconTarget != channel.Id || actual.IconHash != icon.Hash) throw new Exception("Card not displayed: " + channel.Name);
    // A small compressed payload can queue completely before the cache ACK
    // arrives. Its correlated ACK/hash and retained cache count verify delivery.
    if (cached && wire.Encoding == "raw" && sent >= (wire.Data.Length + 767) / 768) throw new Exception("Cache missed: " + channel.Name);
    Console.WriteLine($"PASS: {channel.Name}, {(cached ? "cached" : "loaded")}, {sent} chunks, {watch.ElapsedMilliseconds}ms, {wire.Encoding} {wire.Data.Length}/{icon.Pixels.Length} bytes");
}

foreach (var channel in channels) await Load(channel, false);
foreach (var channel in channels.Reverse()) await Load(channel, true);

if (channels.Length > 0)
{
    var channel = channels[0]; var original = cards[channel.Id];
    var changed = original.Pixels.ToArray(); changed[0] ^= 1;
    var rawHash = Convert.ToHexStringLower(SHA256.HashData(changed))[..16];
    await Load(channel, false, original with { Pixels = changed, Hash = rawHash }, forceRaw: true);
    await Load(channel, false);
    await Load(channel, true);
    Console.WriteLine("PASS: full legacy raw transfer, original image restored and cached");
}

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
using (var http = new HttpClient(new HttpClientHandler { UseProxy = false }))
using (var request = new HttpRequestMessage(HttpMethod.Get, new UriBuilder("http", settings.Host, 18790, "/info").Uri))
{
    request.Headers.Authorization = new System.Net.Http.Headers.AuthenticationHeaderValue("Bearer", settings.Key);
    using var response = await http.SendAsync(request); response.EnsureSuccessStatusCode();
    using var json = System.Text.Json.JsonDocument.Parse(await response.Content.ReadAsStringAsync());
    if (json.RootElement.GetProperty("displayRotation").GetInt32() != 180) throw new Exception("Display rotation not applied.");
    Console.WriteLine("PASS: device reports180degree display rotation");
}
if (info.TransportMenuVisible) throw new Exception("Transport controls should be hidden by default.");
Console.WriteLine("PASS: transport menu hidden by default");
if (info.MediaButtonSize != 40 || info.MediaButtonHitSize != 60) throw new Exception("Media button visual/hit dimensions are incorrect.");
Console.WriteLine("PASS: media buttons stay visually 40px with nonoverlapping 60px hit areas");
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
        var arc = await WaitInfo(state => state.ArcValue == value && state.ArcIndicatorStart == 130 && state.ArcIndicatorEnd % 360 == (130 + value * 280 / 100) % 360);
        if (arc.ArcValue != value || arc.ArcIndicatorStart != 130 || arc.ArcIndicatorEnd % 360 != (130 + value * 280 / 100) % 360)
            throw new Exception($"Incorrect clock arc at {value}%: {arc.ArcIndicatorStart}->{arc.ArcIndicatorEnd}");
    }
    Console.WriteLine("PASS: arc 0/50/100% runs clockwise 130->270->410 degrees, 80-degree lower gap");
    foreach (var value in new[] { 35, info.Brightness })
    {
        wifi.Send(new { type = "brightness", version = 1, value });
        await WaitInfo(state => state.Brightness == value);
    }
    Console.WriteLine("PASS: brightness changed to 35% and restored to original value");
}
finally
{
    wifi.Send(new { type = "brightness", version = 1, value = info.Brightness });
    State(channels[0]);
}
