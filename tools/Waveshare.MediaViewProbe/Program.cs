using System.Net.Http.Headers;
using System.Text.Json;
using Waveshare.Companion;
using Waveshare.Core;

var settings = WifiSettings.Load() ?? throw new Exception("Pair the knob first.");
using var wifi = new WifiConnection();
using var http = new HttpClient(new HttpClientHandler { UseProxy = false }) { Timeout = TimeSpan.FromSeconds(8) };
int peakFrameUs = 0, peakPublishUs = 0;
async Task<JsonElement> Json(string path = "/info")
{
    if (wifi.IsOpen) wifi.Send(new { type = "ping", version = 1 });
    using var request = new HttpRequestMessage(HttpMethod.Get, new UriBuilder("http", settings.Host, 18790, path).Uri);
    request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", settings.Key);
    using var response = await http.SendAsync(request); response.EnsureSuccessStatusCode();
    using var document = JsonDocument.Parse(await response.Content.ReadAsStringAsync());
    var info = document.RootElement.Clone();
    if (path == "/info" && info.TryGetProperty("displayLastFrameUs", out var frame))
    {
        peakFrameUs = Math.Max(peakFrameUs, frame.GetInt32());
        peakPublishUs = Math.Max(peakPublishUs, info.GetProperty("displayMaxPublishUs").GetInt32());
        if (info.GetProperty("displayFlushErrors").GetInt32() != 0) throw new Exception("Display DMA publish failed.");
        if (info.TryGetProperty("mediaSnapshotErrors", out var snapshots) && snapshots.GetInt32() != 0) throw new Exception("Media snapshot failed.");
    }
    return info;
}
async Task<JsonElement> Until(Func<JsonElement, bool> matches)
{
    var end = DateTime.UtcNow.AddSeconds(5);
    JsonElement last = default;
    do { var info = await Json(); last = info; if (matches(info)) return info; await Task.Delay(40); } while (DateTime.UtcNow < end);
    throw new Exception($"Media state timeout: target={last.GetProperty("iconTarget")}, displayed={last.GetProperty("mediaDisplayedTarget")}, active={last.GetProperty("mediaTransitionActive")}, count={last.GetProperty("mediaTransitionCount")}, frames={last.GetProperty("displayFrameCount")}, frameUs={last.GetProperty("displayLastFrameUs")}");
}
void State(string id, string title = "Ночная музыка", string artist = "Исполнитель", string playback = "Playing", int value = 50) =>
    wifi.Send(new { type = "state", version = 1, volume = value, muted = false, title, artist, playback,
        position = 0, duration = 120, mixerId = id, mixerAvailable = true, mixerRequest = 0 });
await wifi.OpenAsync(settings.Host, settings.Key);
wifi.Send(new { type = "wake", version = 1 });
var original = await Until(state => !state.GetProperty("displaySleeping").GetBoolean());
if (args.Contains("--diagnose"))
{
    foreach (var name in new[] {"uptime","resetReason","mediaDisplayedTarget","iconTarget","iconHash","iconWidth","iconZoom","arcValue","arcIndicatorStart","arcIndicatorEnd","displayLastFrameUs","displayMaxPublishUs","displayFlushErrors"})
        Console.WriteLine($"{name}: {original.GetProperty(name)}");
    return;
}
if (args.Contains("--arc-diagnose"))
{
    foreach (int value in new[] {0,50,100})
    {
        State("master", value:value);
        for(int i=0;i<4;i++)
        {
            await Task.Delay(100); var info = await Json();
            Console.WriteLine($"Requested{value}, actual={info.GetProperty("arcValue")}, angles={info.GetProperty("arcIndicatorStart")}..{info.GetProperty("arcIndicatorEnd")}, displayed={info.GetProperty("mediaDisplayedTarget")}");
        }
    }
    return;
}
string originalCard = original.GetProperty("currentCard").GetString()!;
string originalSource = original.GetProperty("iconTarget").GetString()!;
var apps = new AppMixerService().Read().Where(channel => channel.Available && channel.Id != "master").Take(2).ToArray();
try
{
    State("master");
    var master = await Until(s => s.GetProperty("mediaDisplayedTarget").GetString() == "master" && !s.GetProperty("mediaTransitionActive").GetBoolean()
        && s.GetProperty("masterTitle").GetString() == "Ночная музыка" && s.GetProperty("masterArtist").GetString() == "Исполнитель");
    if (!master.GetProperty("masterMetadataVisible").GetBoolean() || master.GetProperty("masterTitle").GetString() != "Ночная музыка" || master.GetProperty("masterArtist").GetString() != "Исполнитель") throw new Exception("Master metadata incorrect.");
    if (master.GetProperty("iconX").GetInt32() != 92 || master.GetProperty("iconY").GetInt32() != 48 || master.GetProperty("iconZoom").GetInt32() != 256) throw new Exception("Master icon geometry incorrect.");
    Console.WriteLine("PASS: compact master icon at92,48 with176px display size; Cyrillic track and artist visible");
    if (master.TryGetProperty("mediaSnapshotCount", out var prepared))
    {
        int before = prepared.GetInt32();
        for (int i = 0; i < 5; i++) State("master");
        await Task.Delay(200);
        if ((await Json()).GetProperty("mediaSnapshotCount").GetInt32() != before) throw new Exception("Unchanged heartbeats rebuild card snapshots.");
        Console.WriteLine("PASS: unchanged heartbeats reuse prepared card snapshot");
    }
    State("master", playback: "Paused");
    await Until(s => s.GetProperty("masterTitle").GetString() == "Ночная музыка");
    State("master", "", "", "Closed");
    await Until(s => s.GetProperty("masterTitle").GetString() == "Ничего не играет" && s.GetProperty("masterArtist").GetString() == "");
    State("master");
    int transitions = master.GetProperty("mediaTransitionCount").GetInt32();
    foreach (var app in apps)
    {
        Console.WriteLine($"Selecting {app.Name}: {app.Id}");
        State(app.Id);
        var info = await Until(s => s.GetProperty("mediaDisplayedTarget").GetString() == app.Id && !s.GetProperty("mediaTransitionActive").GetBoolean());
        if (info.GetProperty("masterMetadataVisible").GetBoolean() || info.GetProperty("iconX").GetInt32() != 48 || info.GetProperty("iconY").GetInt32() != 48 || info.GetProperty("iconZoom").GetInt32() != 256) throw new Exception("App layout incorrect or master text leaked.");
    }
    if (apps.Length > 0)
    {
        for (int i = 0; i < 10; i++) { State("master"); State(apps[0].Id); }
        State("master");
        await Until(s => s.GetProperty("mediaDisplayedTarget").GetString() == "master" && !s.GetProperty("mediaTransitionActive").GetBoolean() && s.GetProperty("mediaTransitionCount").GetInt32() > transitions);
        Console.WriteLine("PASS: bounded264px app art without track labels; media animation and20rapid source changes complete safely");
    }
    Console.WriteLine($"MEDIA sampled peak frame {peakFrameUs / 1000.0:F1}ms, publish {peakPublishUs / 1000.0:F1}ms");
    peakFrameUs = 0;
    var profile = await Json("/profile");
    var group = profile.GetProperty("cards").EnumerateArray().FirstOrDefault(c => c.GetProperty("kind").GetString() == "group");
    if (!original.GetProperty("launcherOpen").GetBoolean() && group.ValueKind != JsonValueKind.Undefined)
    {
        wifi.Send(new { type = "widget_open", version = 1, card = group.GetProperty("id").GetString() });
        await Until(s => !s.GetProperty("transitionActive").GetBoolean() && s.GetProperty("launcherOpen").GetBoolean() && s.GetProperty("transitionAxis").GetString() == "vertical" && s.GetProperty("transitionCrossfade").GetBoolean());
        wifi.Send(new { type = "widget_open", version = 1, card = originalCard });
        await Until(s => !s.GetProperty("transitionActive").GetBoolean() && !s.GetProperty("launcherOpen").GetBoolean());
        Console.WriteLine("PASS: room opens vertically with background crossfade; original section restored");
    }
    var display = await Json();
    if (display.GetProperty("displayFrameCount").GetInt32() <= original.GetProperty("displayFrameCount").GetInt32()) throw new Exception("No assembled display frames published.");
    Console.WriteLine($"PASS: assembled display frames advance, DMA errors0; sampled peak frame {peakFrameUs / 1000.0:F1}ms, publish {peakPublishUs / 1000.0:F1}ms");
}
finally
{
    if (!wifi.IsOpen) await wifi.OpenAsync(settings.Host, settings.Key);
    if (!original.GetProperty("launcherOpen").GetBoolean()) wifi.Send(new { type = "widget_open", version = 1, card = originalCard });
    State(originalSource, "", "", "Closed");
}
