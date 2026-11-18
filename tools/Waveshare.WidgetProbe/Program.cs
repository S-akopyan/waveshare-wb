using System.Net.Http.Headers;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Waveshare.Companion;
using Waveshare.Core;

var testDevice = "codex-store-test-" + Guid.NewGuid().ToString("N");
var testFile = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "WaveshareCompanion", "profiles",
    Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(testDevice))) + ".dat");
try
{
    var profile = WidgetProfile.Default(); var broker = new BrokerConfiguration("127.0.0.1", 18884, "widget-test", "test-only-secret");
    WidgetProfileStore.Save(testDevice, profile, broker);
    var persisted = WidgetProfileStore.Load(testDevice)!;
    if (persisted.Profile.Room != profile.Room || persisted.Broker.Password != broker.Password) throw new Exception("DPAPI roundtrip failed.");
    if (Encoding.UTF8.GetString(File.ReadAllBytes(testFile)).Contains(broker.Password)) throw new Exception("Profile secret stored in plaintext.");
    WidgetProfileStore.Save(testDevice, profile with { Room = "Atomic replacement" }, broker);
    try { WidgetProfileStore.Save(testDevice, profile with { Start = "missing" }, broker); throw new Exception("Invalid profile saved."); }
    catch (InvalidDataException) { }
    if (WidgetProfileStore.Load(testDevice)!.Profile.Room != "Atomic replacement") throw new Exception("Failed validation overwrote saved profile.");
    Console.WriteLine("PASS: real Windows DPAPI roundtrip, atomic replacement and rejected invalid update");
}
finally { if (File.Exists(testFile)) File.Delete(testFile); }
if (args.Contains("--store-only")) return;
if (args.Contains("--mqtt-matrix"))
{
    await MqttMatrix.Run();
    return;
}

var wifiSettings = WifiSettings.Load() ?? throw new Exception("Pair the knob first.");
using var http = new HttpClient(new HttpClientHandler { UseProxy = false }) { Timeout = TimeSpan.FromSeconds(8) };
async Task<JsonDocument> DeviceJson(string path)
{
    using var request = new HttpRequestMessage(HttpMethod.Get, new UriBuilder("http", wifiSettings.Host, 18790, path).Uri);
    request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", wifiSettings.Key);
    using var response = await http.SendAsync(request); response.EnsureSuccessStatusCode();
    return JsonDocument.Parse(await response.Content.ReadAsStringAsync());
}
async Task WaitFor(Func<JsonElement, bool> predicate, string description)
{
    var deadline = DateTime.UtcNow.AddSeconds(30);
    while (DateTime.UtcNow < deadline)
    {
        try { using var json = await DeviceJson("/info"); if (predicate(json.RootElement)) return; }
        catch (Exception ex) when (ex is HttpRequestException or TaskCanceledException) { }
        await Task.Delay(200);
    }
    throw new Exception("Timed out: " + description);
}
using var originalJson = await DeviceJson("/profile");
var originalRoot = originalJson.RootElement;
if (args.Contains("--recover-fixture"))
{
    if (originalRoot.GetProperty("room").GetString() != "Codex widget test" || originalRoot.GetProperty("broker").GetProperty("username").GetString() != "widget-test")
        throw new Exception("Only the known disposable integration fixture can be recovered.");
    using var recoveryConnection = new WifiConnection(); var recoverySender = new WidgetProfileSender();
    recoveryConnection.CommandReceived += (_, command) => recoverySender.Handle(command);
    await recoveryConnection.OpenAsync(wifiSettings.Host, wifiSettings.Key);
    await recoverySender.SendAsync(recoveryConnection, WidgetProfile.Default().SerializeEnvelope(new BrokerConfiguration("")));
    Console.WriteLine("RESTORED: known disposable test profile replaced by clean media default"); return;
}
// Do not overwrite a profile owned by the user or any existing unknown secret.
if (originalRoot.GetProperty("room").GetString() is not ("Комната" or "Codex widget test")) throw new Exception("Non-default profile exists; refusing integration test overwrite.");
var originalEnvelope = WidgetProfile.DeserializeEnvelope(Encoding.UTF8.GetBytes(originalRoot.GetRawText()));
if (!string.IsNullOrEmpty(originalEnvelope.Broker.Host)) throw new Exception("Configured broker exists; refusing integration test overwrite.");
using var connection = new WifiConnection(); var sender = new WidgetProfileSender();
connection.CommandReceived += (_, command) => sender.Handle(command);
await connection.OpenAsync(wifiSettings.Host, wifiSettings.Key);
var fixtureHost = args.FirstOrDefault(arg => arg.StartsWith("--broker-host="))?.Split('=', 2)[1] ?? "192.168.1.149";
var cards = new WidgetCard[] {
    new("media"), new("lights", Kind: "group", Name: "Lighting", Icon: "folder"),
    new("lamp", Parent: "lights", Kind: "light", Name: "Fixture light", Icon: "light", Device: "codex-widget-test", Control: "Brightness"),
    new("thermostat", Kind: "climate", Name: "Fixture climate", Icon: "thermometer", Device: "codex-widget-test", Control: "Setpoint", Min: 10, Max: 35, Step: 0.5, Unit: "°C")
};
var fixtureProfile = new WidgetProfile("Codex widget test", "lights", cards);
var fixtureBroker = new BrokerConfiguration(fixtureHost, 18884, "widget-test", "temporary-local-test");
try
{
    var payload = fixtureProfile.SerializeEnvelope(fixtureBroker);
    var hash = await sender.SendAsync(connection, payload);
    await WaitFor(root => root.GetProperty("profileHash").GetString() == hash && root.GetProperty("launcherOpen").GetBoolean() && root.GetProperty("launcherGroup").GetString() == "lights", "group startup");
    using (var info = await DeviceJson("/info")) if (!info.RootElement.GetProperty("profileCodecVerified").GetBoolean()) throw new Exception("Firmware codec checks failed.");
    using (var safe = await DeviceJson("/profile")) if (safe.RootElement.GetProperty("broker").TryGetProperty("password", out _)) throw new Exception("Device profile API exposes password.");
    Console.WriteLine("PASS: profile chunk transfer/hash/ACK, native group startup and secret-safe readback");
    if (args.Contains("--reboot-check"))
    {
        var before = await DeviceHttp.GetInfoAsync(wifiSettings);
        connection.Dispose();
        await DeviceHttp.UploadAsync(wifiSettings, Path.GetFullPath("artifacts/firmware/MediaKnob.ino.bin"));
        await WaitFor(root => root.GetProperty("runningPartition").GetString() != before.RunningPartition && root.GetProperty("profileHash").GetString() == hash &&
            root.GetProperty("launcherGroup").GetString() == "lights" && root.GetProperty("launcherOpen").GetBoolean(), "startup profile persisted through actual OTA reboot");
        await connection.OpenAsync(wifiSettings.Host, wifiSettings.Key);
        Console.WriteLine("PASS: compressed NVS profile, credentials and group startup survive actual OTA reboot");
    }
    // Save again with direct leaf startup, then send read/write through the knob itself.
    payload = (fixtureProfile with { Start = "lamp" }).SerializeEnvelope(fixtureBroker);
    await sender.SendAsync(connection, payload);
    await WaitFor(root => root.GetProperty("currentCard").GetString() == "lamp" && root.TryGetProperty("currentValue", out var value) && value.GetDouble() == 37, "retained MQTT light state");
    connection.Send(new { type = "widget_delta", version = 1, card = "lamp", delta = 5 });
    await WaitFor(root => root.TryGetProperty("currentValue", out var value) && value.GetDouble() == 42, "light command readback");
    using (var state = JsonDocument.Parse(await http.GetStringAsync("http://127.0.0.1:18885/status")))
        if (state.RootElement.GetProperty("lastValue").GetDouble() != 42 || state.RootElement.GetProperty("commands").GetInt32() < 1) throw new Exception("No actual MQTT command received by broker.");
    Console.WriteLine("PASS: standalone ESP32 MQTT retained light state, +5 write and actual broker readback");
    for (int i = 0; i < 3; i++) connection.Send(new { type = "widget_delta", version = 1, card = "lamp", delta = 1 });
    await WaitFor(root => root.TryGetProperty("currentValue", out var value) && value.GetDouble() == 45, "rapid detents accumulated before delayed echoes");
    using (var state = JsonDocument.Parse(await http.GetStringAsync("http://127.0.0.1:18885/status")))
        if (!state.RootElement.GetProperty("commandValues").EnumerateArray().TakeLast(3).Select(v => v.GetDouble()).SequenceEqual(new[] { 43d, 44d, 45d }))
            throw new Exception("Rapid MQTT commands lost increments.");
    Console.WriteLine("PASS: three rapid steps accumulate 43/44/45 with delayed MQTT confirmations");
    connection.Send(new { type = "widget_open", version = 1, card = "thermostat" });
    await WaitFor(root => root.GetProperty("currentCard").GetString() == "thermostat" && root.TryGetProperty("currentValue", out var value) && value.GetDouble() == 21.5, "climate retained state");
    connection.Send(new { type = "widget_delta", version = 1, card = "thermostat", delta = 1 });
    await WaitFor(root => root.TryGetProperty("currentValue", out var value) && value.GetDouble() == 22, "climate half-degree step");
    Console.WriteLine("PASS: direct climate card and 0.5 degree MQTT step");
    using (var before = await DeviceJson("/info"))
    {
        var beforeHash = before.RootElement.GetProperty("profileHash").GetString();
        var invalid = Encoding.UTF8.GetBytes("""{"v":1,"room":"Invalid","start":"a","cards":[{"id":"a","parent":"b","kind":"group"},{"id":"b","parent":"a","kind":"group"}],"broker":{"host":"","port":1883}}""");
        bool rejected = false; try { await sender.SendAsync(connection, invalid); } catch (IOException) { rejected = true; }
        using var after = await DeviceJson("/info");
        if (!rejected || after.RootElement.GetProperty("profileHash").GetString() != beforeHash) throw new Exception("Invalid profile replaced previous profile.");
    }
    Console.WriteLine("PASS: invalid cyclic profile rejected without replacing persisted profile");
}
catch (Exception ex) { Console.WriteLine("FAIL: " + ex.Message); throw; }
finally
{
    await sender.SendAsync(connection, originalEnvelope.Profile.SerializeEnvelope(originalEnvelope.Broker));
    Console.WriteLine("RESTORED: original default profile; test broker credentials removed from knob");
}
