using Waveshare.Core;

using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.Json;

var checks = 0;
void Check(bool result, string name)
{
    if (!result) throw new Exception("FAIL: " + name);
    Console.WriteLine("PASS: " + name);
    checks++;
}
WidgetProfileChecks.Run(Check);
DevicePreferencesChecks.Run(Check);
IconWireChecks.Run(Check);
var skipCalls = new List<string>();
var skipRoute = await MediaSkipRouter.SendAsync("next", command => { skipCalls.Add(command); return Task.FromResult(false); }, key => { skipCalls.Add(key.ToString("X")); return true; });
Check(skipRoute == MediaSkipRoute.SystemKey && skipCalls.SequenceEqual(new[] { "B0" }), "next uses standard Windows media key first");
skipCalls.Clear();
skipRoute = await MediaSkipRouter.SendAsync("previous", command => { skipCalls.Add(command); return Task.FromResult(false); }, key => { skipCalls.Add(key.ToString("X")); return true; });
Check(skipRoute == MediaSkipRoute.SystemKey && skipCalls.SequenceEqual(new[] { "B1" }), "previous uses standard Windows media key first");
skipRoute = await MediaSkipRouter.SendAsync("next", _ => throw new Exception("Must not send duplicate session command"), _ => true);
Check(skipRoute == MediaSkipRoute.SystemKey, "delivered Windows key is not duplicated through player API");
skipRoute = await MediaSkipRouter.SendAsync("next", _ => Task.FromResult(true), _ => false);
Check(skipRoute == MediaSkipRoute.Session, "player API is used only if Windows input was rejected");
skipRoute = await MediaSkipRouter.SendAsync("previous", _ => Task.FromResult(false), _ => false);
Check(skipRoute == MediaSkipRoute.Unavailable, "failed Windows input is not reported as delivered");
skipRoute = await MediaSkipRouter.SendAsync("other", _ => throw new Exception("Invalid command routed"), _ => throw new Exception("Invalid key sent"));
Check(skipRoute == MediaSkipRoute.Unavailable && MediaSkipRouter.VirtualKey("play_pause") == 0, "skip fallback accepts only next and previous");
var playbackIntent = new PlaybackIntent();
var playbackNow = DateTimeOffset.UtcNow;
var firstToggle = playbackIntent.Next("player", "Playing", playbackNow);
playbackIntent.Accepted("player", firstToggle, playbackNow);
Check(!firstToggle && playbackIntent.Resolve("player", "Playing", playbackNow) == "Paused", "hide stale Windows status after accepted pause");
var secondToggle = playbackIntent.Next("player", "Playing", playbackNow.AddMilliseconds(20));
playbackIntent.Accepted("player", secondToggle, playbackNow.AddMilliseconds(20));
Check(secondToggle, "rapid second tap resumes despite delayed Windows status");
Check(playbackIntent.Resolve("player", "Paused", playbackNow.AddMilliseconds(40)) == "Playing", "late pause state does not overwrite latest play intent");
Check(playbackIntent.Resolve("player", "Playing", playbackNow.AddMilliseconds(45)) == "Playing" &&
    playbackIntent.Resolve("player", "Paused", playbackNow.AddMilliseconds(46)) == "Playing", "briefly matching status cannot release an older delayed pause");
Check(playbackIntent.Resolve("other-player", "Paused", playbackNow.AddMilliseconds(50)) == "Paused", "playback intent does not carry to a different player");
playbackIntent.Accepted("player", false, playbackNow);
Check(playbackIntent.Resolve("player", "Playing", playbackNow.AddSeconds(4)) == "Playing", "unconfirmed playback state expires to actual Windows status");
Check(DashboardCommand.Parse("""{"requestId":"b1","action":"brightness","volume":55}""") is { Volume: 55 }, "brightness bridge accepts bounded level");
Check(DashboardCommand.Parse("""{"requestId":"b2","action":"brightness","volume":0}""") is null, "brightness bridge prevents invisible display");
Check(DashboardCommand.Parse("""{"requestId":"b3","action":"brightness","volume":101}""") is null, "brightness bridge rejects excessive level");
Check(DeviceCommand.Parse("""{"type":"hello","version":1,"brightness":55}""") is { Brightness: 55 }, "device hello reports saved brightness");
Check(DashboardCommand.Parse("{\"requestId\":\"1\",\"action\":\"volume\",\"target\":\"master\",\"volume\":42}") is { Volume: 42, Target: "master" }, "desktop bridge validates volume request");
Check(DashboardCommand.Parse("{\"requestId\":\"1\",\"action\":\"volume\",\"target\":\"master\",\"volume\":101}") is null, "desktop bridge rejects out-of-range volume");
Check(DashboardCommand.Parse("{\"requestId\":\"1\",\"action\":\"execute\",\"text\":\"cmd.exe\"}") is null, "desktop bridge rejects arbitrary actions");
Check(DashboardCommand.Parse("{\"requestId\":\"1\",\"action\":\"select\",\"target\":\"other\"}") is null, "desktop bridge rejects invalid channel IDs");
Check(DashboardCommand.Parse("{\"requestId\":\"1\",\"action\":\"wifiConfigure\",\"port\":\"COM3\",\"ssid\":\"Network\",\"password\":\"12345678\"}") is { Port: "COM3" }, "desktop bridge validates local provisioning");
Check(DashboardCommand.Parse("{\"requestId\":\"1\",\"action\":\"wifiConfigure\",\"port\":\"COM3\",\"ssid\":\"Network\",\"password\":\"short\"}") is null, "desktop bridge rejects invalid network password");
Check(!DashboardCommand.IsTrustedOrigin("https://evil.example/"), "desktop bridge rejects foreign origin");
Check(DashboardCommand.IsTrustedOrigin("https://mediaknob.local/index.html"), "desktop bridge allows bundled UI origin");
Check(DeviceCommand.Parse("{\"type\":\"mixer_select\",\"delta\":1,\"request\":7}") is { Delta: 1, Request: 7 }, "mixer swipe with request id");
Check(DeviceCommand.Parse("{\"type\":\"mixer_select\",\"delta\":2,\"request\":7}") is null, "reject invalid swipe step");
Check(DeviceCommand.Parse("{\"type\":\"mixer_select\",\"delta\":1}") is null, "require swipe request id");
Check(DeviceCommand.Parse("{\"type\":\"mixer_volume_delta\",\"delta\":2}") is null, "require explicit mixer target");
Check(DeviceCommand.Parse("{\"type\":\"mixer_mute\",\"target\":\"master\"}")?.Target == "master", "targeted mixer mute");
Check(IconPixels.EncodeRgb565(new byte[] { 255, 0, 0, 0, 255, 0, 0, 0, 255 }).SequenceEqual(new byte[] { 0xf8, 0, 7, 0xe0, 0, 0x1f }), "icon RGB565 byte order matches display");
var alpha = new byte[64 * 64];
for (int y = 20; y < 50; y++) for (int x = 10; x < 40; x++) alpha[y * 64 + x] = 255;
var bounds = IconGeometry.AlphaBounds(alpha, 64, 64);
Check(bounds == new IconRectangle(10, 20, 30, 30), "trim asymmetric transparent icon padding");
var placement = IconGeometry.FitCentered(bounds, 320, 10);
Check(placement == new IconRectangle(10, 10, 300, 300), "visible icon artwork centered on 320px canvas");
var widePlacement = IconGeometry.FitCentered(new(0, 0, 100, 50), 320, 10);
Check(widePlacement == new IconRectangle(10, 85, 300, 150), "icon centering preserves aspect ratio");
var solidSquare = Enumerable.Repeat((byte)255, 100 * 100).ToArray();
var safeSquare = IconGeometry.FitCircular(solidSquare, 100, 100, new(0, 0, 100, 100), 320, 10, 174);
Check(safeSquare.Width < 250 && safeSquare.Height == safeSquare.Width && safeSquare.X == safeSquare.Y,
    "opaque square logo fits whole inside circular display without clipping corners");
var roundAlpha = new byte[100 * 100];
for (int y = 0; y < 100; y++) for (int x = 0; x < 100; x++)
    if ((x - 49.5) * (x - 49.5) + (y - 49.5) * (y - 49.5) <= 49 * 49) roundAlpha[y * 100 + x] = 255;
var roundBounds = IconGeometry.AlphaBounds(roundAlpha, 100, 100);
Check(IconGeometry.FitCircular(roundAlpha, 100, 100, roundBounds, 320, 10, 174) == IconGeometry.FitCentered(roundBounds, 320, 10),
    "already round artwork retains its original size");
Check(IconGeometry.FitCircular(Enumerable.Repeat((byte)255, 100 * 50).ToArray(), 100, 50, new(0,0,100,50), 320, 10, 174) == widePlacement,
    "wide artwork preserves aspect and size when its corners already fit");
Check(IconGeometry.AlphaBounds(new byte[16], 4, 4) == new IconRectangle(0, 0, 4, 4), "transparent icon has safe bounds");
var delivery = new IconDeliveryState();
delivery.Select("A"); var initialTransfer = delivery.BeginTransfer(); delivery.Acknowledge("A", "hash-a", initialTransfer);
Check(!delivery.NeedsSend("A", "hash-a"), "acknowledged current icon is cached");
delivery.Select("B"); delivery.Select("A");
Check(delivery.NeedsSend("A", "hash-a"), "returning before intermediate icon ACK still resends cleared icon");
delivery.Acknowledge("B", "hash-b", initialTransfer);
Check(delivery.NeedsSend("A", "hash-a"), "ignore stale icon ACK");
var replacementTransfer = delivery.BeginTransfer();
delivery.Acknowledge("A", "hash-a", initialTransfer);
Check(delivery.NeedsSend("A", "hash-a"), "reject late ACK from same target before A-B-A transition");
delivery.Acknowledge("A", "hash-a", replacementTransfer);
Check(!delivery.NeedsSend("A", "hash-a"), "only current icon transfer may populate cache");
var delayedDelivery = new IconDeliveryState(); delayedDelivery.Select("A");
var startedAt = DateTimeOffset.UnixEpoch;
var delayedToken = delayedDelivery.BeginTransfer(startedAt);
Check(delayedDelivery.ShouldWaitForAck(startedAt.AddSeconds(2)), "hold completed transmission across delayed ACK and refresh ticks");
delayedDelivery.Acknowledge("A", "hash-a", delayedToken);
Check(!delayedDelivery.ShouldWaitForAck(startedAt.AddSeconds(3)) && !delayedDelivery.NeedsSend("A", "hash-a"), "late ACK completes original transfer without retry");
delayedDelivery.Select("B"); delayedDelivery.BeginTransfer(startedAt);
Check(!delayedDelivery.ShouldWaitForAck(startedAt.AddSeconds(9)), "retry only after explicit ACK timeout");
var largestState = JsonSerializer.Serialize(new { type = "state", version = 1, volume = 100, muted = false, title = new string('Я', 256), artist = new string('Ю', 256), playback = "Playing", position = 99999.5, duration = 99999.5, mixerId = "app:0123456789abcdef", mixerName = new string('Щ', 64), mixerIndex = 100, mixerCount = 100, mixerAvailable = true, mixerRequest = int.MaxValue });
Check(Encoding.UTF8.GetByteCount(largestState) <= 4096, "max Cyrillic mixer state fits firmware frame");
var channels = MixerChannels.Group(new[] {
    new AudioSessionSnapshot("chrome", "Chrome", 70, false),
    new AudioSessionSnapshot("chrome", "Chrome", 40, true),
    new AudioSessionSnapshot("discord", "Discord", 55, true)
});
Check(channels.Count == 2 && channels.Single(c => c.Name == "Chrome").Volume == 70, "group browser sessions into one channel");
Check(!channels.Single(c => c.Name == "Chrome").Muted && channels.Single(c => c.Name == "Discord").Muted, "group mute requires all sessions muted");
var selection = new MixerSelection();
var master = new MixerChannel("master", "Общая громкость", 80, false, true);
selection.Update(new[] { master }.Concat(channels));
selection.Move(1);
var chromeId = selection.Selected.Id;
Check(selection.Selected.Name == "Chrome", "swipe selects browser");
selection.Update(new[] { master }.Concat(channels.Reverse()));
Check(selection.Selected.Id == chromeId, "selection survives session reorder");
selection.Update(new[] { master, channels.Single(c => c.Name == "Discord") });
Check(selection.Selected.Id == chromeId && !selection.Selected.Available, "closed selected app remains unavailable");
Check(!selection.CanControl("master") && !selection.CanControl(chromeId), "missing app never falls back to system volume");
selection.Move(1);
Check(selection.Selected.Available && selection.Selected.Id == "master", "swipe recovers from vanished app");
selection.Move(-1);
Check(selection.Selected.Name == "Discord", "previous swipe wraps");
Check(!selection.CanControl(chromeId), "reject stale command for previous channel");
selection.Update(new[] { master }.Concat(channels));
Check(selection.Selected.Name == "Discord", "new app does not steal selection");
Check(DeviceCommand.Parse("{\"type\":\"hello\",\"version\":1}")?.Type == "hello", "hello v1");
Check(DeviceCommand.Parse("{\"type\":\"hello\",\"version\":2}") is null, "reject incompatible protocol");
Check(DeviceCommand.Parse("{\"type\":\"hello\"}") is null, "require version");
Check(DeviceCommand.Parse("{\"type\":\"volume_delta\",\"delta\":-2}")?.Delta == -2, "signed volume change");
foreach (var delta in new[] { -101, 101, int.MaxValue })
    Check(DeviceCommand.Parse($"{{\"type\":\"volume_delta\",\"delta\":{delta}}}") is null, $"reject delta {delta}");
foreach (var line in new[] { "", "null", "[]", "{", "{\"type\":4}", "{\"type\":\"volume_delta\",\"delta\":1.5}", "{\"type\":\"unknown\"}" })
    Check(DeviceCommand.Parse(line) is null, "reject malformed input " + line);
foreach (var type in new[] { "play_pause", "next", "previous", "mute", "ping" })
    Check(DeviceCommand.Parse($"{{\"type\":\"{type}\"}}")?.Type == type, "command " + type);
var framer = new LineFramer();
Check(framer.Feed("hel").Count == 0, "buffer partial line");
Check(framer.Feed("lo\r\nnext\n").SequenceEqual(new[] { "hello", "next" }), "split CRLF and multiple lines");
Check(framer.Feed(new string('x', 5000)).Count == 0, "drop oversized line");
Check(framer.Feed("tail\nvalid\n").SequenceEqual(new[] { "valid" }), "recover only after newline");
Check(DeviceCommand.Parse(new string('x', 5000)) is null, "reject oversized command");
Check(PairingProof.Compute("Jefe", "what do ya want for nothing?") == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", "RFC 4231 HMAC vector");
var listener = new TcpListener(IPAddress.Loopback, 0); listener.Start();
var endpoint = (IPEndPoint)listener.LocalEndpoint;
using var wifi = new WifiConnection();
var helloReceived = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
var commandReceived = new TaskCompletionSource<int>(TaskCreationOptions.RunContinuationsAsynchronously);
var disconnected = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
wifi.CommandReceived += (_, c) => { if (c.Type == "hello") helloReceived.TrySetResult(); if (c.Type == "volume_delta") commandReceived.TrySetResult(c.Delta); };
wifi.Failed += (_, _) => disconnected.TrySetResult();
var key = new string('a', 64); var nonce = new string('b', 32);
var server = Task.Run(async () =>
{
    using var socket = await listener.AcceptTcpClientAsync();
    using var stream = socket.GetStream(); using var reader = new StreamReader(stream, Encoding.UTF8, leaveOpen: true);
    async Task Write(string value) => await stream.WriteAsync(Encoding.UTF8.GetBytes(value));
    await Write($"{{\"type\":\"challenge\",\"version\":1,\"nonce\":\"{nonce}\"}}\n");
    var auth = await reader.ReadLineAsync();
    using var authDoc = JsonDocument.Parse(auth!);
    var challenge = nonce + ":" + authDoc.RootElement.GetProperty("clientNonce").GetString();
    Check(auth?.Contains(PairingProof.Compute(key, "client:" + challenge)) == true, "TCP challenge response");
    await Write($"{{\"type\":\"hello\",\"version\":1,\"authenticated\":true,\"proof\":\"{PairingProof.Compute(key, "device:" + challenge)}\"}}\n");
    // A Unicode field deliberately splits a multibyte character across reads.
    var bytes = Encoding.UTF8.GetBytes("{\"type\":\"volume_delta\",\"delta\":-2,\"note\":\"Я\"}\n");
    await stream.WriteAsync(bytes.AsMemory(0, bytes.Length - 4));
    await stream.WriteAsync(bytes.AsMemory(bytes.Length - 4));
    var state = await reader.ReadLineAsync(); Check(state?.Contains("state") == true, "TCP send after authentication");
});
await wifi.OpenAsync("127.0.0.1", key, endpoint.Port);
await helloReceived.Task.WaitAsync(TimeSpan.FromSeconds(5));
Check(await commandReceived.Task.WaitAsync(TimeSpan.FromSeconds(5)) == -2, "TCP framed UTF8 command");
wifi.Send(new { type = "state", version = 1 });
await server.WaitAsync(TimeSpan.FromSeconds(5));
await disconnected.Task.WaitAsync(TimeSpan.FromSeconds(5));
Check(!wifi.IsOpen, "TCP disconnect detected");
listener.Stop();
var rejectedListener = new TcpListener(IPAddress.Loopback, 0); rejectedListener.Start();
var rejectedPort = ((IPEndPoint)rejectedListener.LocalEndpoint).Port;
using var rejectedWifi = new WifiConnection();
var unauthorizedCommand = false;
rejectedWifi.CommandReceived += (_, _) => unauthorizedCommand = true;
var rejectedServer = Task.Run(async () =>
{
    using var socket = await rejectedListener.AcceptTcpClientAsync();
    await socket.GetStream().WriteAsync(Encoding.UTF8.GetBytes("{\"type\":\"volume_delta\",\"version\":1,\"delta\":100}\n"));
});
bool rejected = false;
try { await rejectedWifi.OpenAsync("127.0.0.1", key, rejectedPort); } catch (IOException) { rejected = true; }
await rejectedServer;
Check(rejected && !unauthorizedCommand && !rejectedWifi.IsOpen, "reject command before Wi-Fi authentication");
rejectedListener.Stop();
var forgedListener = new TcpListener(IPAddress.Loopback, 0); forgedListener.Start();
using var forgedWifi = new WifiConnection(); bool forgedCommand = false;
forgedWifi.CommandReceived += (_, _) => forgedCommand = true;
var forgedServer = Task.Run(async () =>
{
    using var socket = await forgedListener.AcceptTcpClientAsync();
    var stream = socket.GetStream(); using var reader = new StreamReader(stream, Encoding.UTF8, leaveOpen: true);
    await stream.WriteAsync(Encoding.UTF8.GetBytes($"{{\"type\":\"challenge\",\"version\":1,\"nonce\":\"{nonce}\"}}\n"));
    await reader.ReadLineAsync();
    await stream.WriteAsync(Encoding.UTF8.GetBytes("{\"type\":\"hello\",\"version\":1,\"authenticated\":true,\"proof\":\"forged\"}\n{\"type\":\"mute\"}\n"));
});
bool forgeryRejected = false;
try { await forgedWifi.OpenAsync("127.0.0.1", key, ((IPEndPoint)forgedListener.LocalEndpoint).Port); } catch (IOException) { forgeryRejected = true; }
await forgedServer;
Check(forgeryRejected && !forgedCommand, "reject server without device HMAC proof");
forgedListener.Stop();
Console.WriteLine($"{checks} checks passed.");
