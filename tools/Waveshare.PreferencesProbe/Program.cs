using System.Net.Http.Headers;
using System.Text.Json;
using Waveshare.Companion;
using Waveshare.Core;

var settings = WifiSettings.Load() ?? throw new Exception("Pair the knob first.");
using var wifi = new WifiConnection();
using var http = new HttpClient(new HttpClientHandler { UseProxy = false }) { Timeout = TimeSpan.FromSeconds(8) };
async Task<JsonElement> Info(string path = "/info")
{
    // Match Companion's keepalive; the firmware intentionally expires silent TCP peers.
    if (wifi.IsOpen) wifi.Send(new { type = "ping", version = 1 });
    using var request = new HttpRequestMessage(HttpMethod.Get, new UriBuilder("http", settings.Host, 18790, path).Uri);
    request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", settings.Key);
    using var response = await http.SendAsync(request); response.EnsureSuccessStatusCode();
    using var json = JsonDocument.Parse(await response.Content.ReadAsStringAsync());
    return json.RootElement.Clone();
}
async Task<JsonElement> Until(Func<JsonElement, bool> condition, string description, int seconds = 8)
{
    var deadline = DateTime.UtcNow.AddSeconds(seconds);
    do { var state = await Info(); if (condition(state)) return state; await Task.Delay(150); } while (DateTime.UtcNow < deadline);
    throw new Exception("Timed out: " + description);
}
await wifi.OpenAsync(settings.Host, settings.Key);
var original = await Info();
int originalTimeout = args.Contains("--restore-defaults") ? 30 : original.GetProperty("sleepSeconds").GetInt32();
bool originalHaptics = args.Contains("--restore-defaults") || original.GetProperty("hapticsEnabled").GetBoolean();
void Preferences(int seconds, bool haptics) => wifi.Send(new { type = "device_settings", version = 1, sleepSeconds = seconds, hapticsEnabled = haptics });
try
{
    Preferences(15, true);
    await Until(s => s.GetProperty("sleepSeconds").GetInt32() == 15 && s.GetProperty("hapticsEnabled").GetBoolean(), "settings echo");
    wifi.Send(new { type = "wake", version = 1 });
    var awake = await Until(s => !s.GetProperty("displaySleeping").GetBoolean(), "wake");
    int expectedPwm = awake.GetProperty("displayPwm").GetInt32();
    if (expectedPwm == 0) throw new Exception("Awake screen has no backlight.");
    bool available = awake.GetProperty("hapticsAvailable").GetBoolean();
    if (!available) throw new Exception("DRV2605 unavailable.");
    int count = awake.GetProperty("hapticEffectCount").GetInt32();
    await Task.Delay(100);
    wifi.Send(new { type = "haptic_test", version = 1 });
    await Until(s => s.GetProperty("hapticEffectCount").GetInt32() > count, "DRV2605 effect command");
    Console.WriteLine("PASS: DRV2605 detected; vibration effect command accepted");
    if (!awake.GetProperty("launcherOpen").GetBoolean())
    {
        var profile = await Info("/profile");
        var group = profile.GetProperty("cards").EnumerateArray().FirstOrDefault(c => c.GetProperty("kind").GetString() == "group");
        if (group.ValueKind != JsonValueKind.Undefined)
        {
            string originalCard = awake.GetProperty("currentCard").GetString()!;
            int transitions = awake.GetProperty("transitionCount").GetInt32();
            try
            {
                wifi.Send(new { type = "widget_open", version = 1, card = group.GetProperty("id").GetString() });
                await Until(s => s.GetProperty("transitionCount").GetInt32() > transitions && !s.GetProperty("transitionActive").GetBoolean(), "navigation animation completion");
                // Repeated navigation must cancel old animation safely, ending on original card.
                for (int i = 0; i < 5; i++)
                {
                    wifi.Send(new { type = "widget_open", version = 1, card = originalCard });
                    wifi.Send(new { type = "widget_open", version = 1, card = group.GetProperty("id").GetString() });
                }
            }
            finally
            {
                wifi.Send(new { type = "widget_open", version = 1, card = originalCard });
                await Until(s => s.GetProperty("currentCard").GetString() == originalCard && !s.GetProperty("launcherOpen").GetBoolean() && !s.GetProperty("transitionActive").GetBoolean(), "restore original card after rapid transitions");
            }
            Console.WriteLine("PASS: navigation animation completes, rapid transitions cancel safely, original card restored");
        }
    }
    if (args.Contains("--navigation-only")) return;
    var sleeping = await Until(s => s.GetProperty("displaySleeping").GetBoolean(), "idle sleep while HTTP stays alive", 22);
    if (sleeping.GetProperty("displayPwm").GetInt32() != 0) throw new Exception("Backlight not off during sleep.");
    Console.WriteLine("PASS: idle sleep, PWM zero and authenticated Wi-Fi HTTP remains reachable");
    // Routine media state traffic must not wake the display.
    wifi.Send(new { type = "state", version = 1, volume = 50, muted = false, title = "", artist = "", playback = "Paused", position = 0, duration = 0 });
    await Task.Delay(250);
    if (!(await Info()).GetProperty("displaySleeping").GetBoolean()) throw new Exception("Media traffic woke the display.");
    wifi.Send(new { type = "wake", version = 1 });
    var restored = await Until(s => !s.GetProperty("displaySleeping").GetBoolean(), "remote wake");
    if (restored.GetProperty("displayPwm").GetInt32() != expectedPwm) throw new Exception("Saved brightness not restored.");
    Console.WriteLine("PASS: media traffic does not wake; explicit wake restores saved brightness");
    Preferences(0, false);
    var disabled = await Until(s => s.GetProperty("sleepSeconds").GetInt32() == 0 && !s.GetProperty("hapticsEnabled").GetBoolean(), "disable settings");
    count = disabled.GetProperty("hapticEffectCount").GetInt32();
    wifi.Send(new { type = "haptic_test", version = 1 });
    for (int i = 0; i < 32; i++) { wifi.Send(new { type = "ping", version = 1 }); await Task.Delay(500); }
    disabled = await Info();
    if (disabled.GetProperty("displaySleeping").GetBoolean() || disabled.GetProperty("hapticEffectCount").GetInt32() != count)
        throw new Exception("Disabled sleep/haptics still active.");
    Console.WriteLine("PASS: sleep disabled across idle deadline; haptic switch blocks effect commands");
}
finally
{
    if (!wifi.IsOpen) await wifi.OpenAsync(settings.Host, settings.Key);
    Preferences(originalTimeout, originalHaptics);
    await Until(s => s.GetProperty("sleepSeconds").GetInt32() == originalTimeout && s.GetProperty("hapticsEnabled").GetBoolean() == originalHaptics, "restore user preferences");
    wifi.Send(new { type = "wake", version = 1 });
    Console.WriteLine($"PASS: original preferences restored ({originalTimeout}s, haptics {originalHaptics})");
}
