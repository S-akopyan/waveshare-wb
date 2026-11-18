using System.Diagnostics;
using System.Net.Http.Headers;
using System.Text.Json;
using Waveshare.Companion;
using Waveshare.Core;

internal static class MqttMatrix
{
    private record Expected(string Gesture, string? Topic = null, string? Payload = null, double? Value = null, bool? Switch = null, int Delta = 1);
    private record Fixture(WidgetCard Card, double? Initial = null, bool? InitialSwitch = null);

    public static async Task Run()
    {
        if (Process.GetProcessesByName("Waveshare.Companion").Length != 0)
            throw new IOException("Close Companion before running the temporary panel probe.");
        var wifi = WifiSettings.Load() ?? throw new IOException("Pair the panel first.");
        var original = WidgetProfileStore.Load(wifi.DeviceId) ?? throw new IOException("Save the current profile on the PC first.");
        var broker = original.Broker;
        if (original.Profile.Cards.Any(card => card.Alice != null))
        {
            var type = typeof(WidgetProfileStore).Assembly.GetType("Waveshare.Companion.AliceAccount", true)!;
            var account = type.GetMethod("Load", System.Reflection.BindingFlags.Static | System.Reflection.BindingFlags.NonPublic)!
                .Invoke(null, [wifi.DeviceId]);
            broker = broker with { AliceCredential = account == null ? null : (string?)type.GetProperty("Credential")!.GetValue(account) };
        }
        var originalBytes = original.Profile.SerializeEnvelope(broker);
        var originalHash = WidgetProfile.Hash16(originalBytes);
        using var http = new HttpClient(new HttpClientHandler { UseProxy = false }) { Timeout = TimeSpan.FromSeconds(5) };
        async Task<JsonElement> Info()
        {
            using var request = new HttpRequestMessage(HttpMethod.Get, new UriBuilder("http", wifi.Host, 18790, "/info").Uri);
            request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", wifi.Key);
            using var reply = await http.SendAsync(request);
            reply.EnsureSuccessStatusCode();
            using var json = JsonDocument.Parse(await reply.Content.ReadAsByteArrayAsync());
            return json.RootElement.Clone();
        }
        async Task<JsonElement> FixtureStatus()
        {
            using var json = JsonDocument.Parse(await http.GetStringAsync("http://127.0.0.1:18886/status"));
            return json.RootElement.Clone();
        }
        async Task WaitFor(Func<JsonElement, bool> predicate, string description)
        {
            for (var i = 0; i < 45; i++)
            {
                if (predicate(await Info())) return;
                await Task.Delay(100);
            }
            throw new IOException("Timed out waiting for " + description);
        }
        if (!(await Info()).TryGetProperty("profileHash", out var onPanel) || onPanel.GetString() != originalHash)
            throw new IOException("Local and panel profile differ. Refusing to overwrite.");
        var status = await FixtureStatus();
        var prefix = status.GetProperty("prefix").GetString()!;
        var device = prefix.Split('/')[2];
        if (!device.StartsWith("waveshare-matrix-") || prefix != $"/devices/{device}/controls/")
            throw new IOException("Unexpected fixture MQTT namespace.");
        var fixtureBroker = new BrokerConfiguration(status.GetProperty("host").GetString()!, status.GetProperty("port").GetInt32(),
            status.GetProperty("username").GetString()!, status.GetProperty("password").GetString()!);

        string Topic(string suffix) => prefix + suffix;
        WidgetCard Legacy(string id, string control, string kind = "light", double min = 0, double max = 100, double step = 1) =>
            new(id, Kind: kind, Name: id, Device: device, Control: control, Min: min, Max: max, Step: step);
        WidgetCard Custom(string id, WidgetMqttBinding binding) =>
            new(id, Kind: "light", Name: id, Mqtt: binding);
        WidgetMqttBinding Hold(string name) => new(HoldTopic: Topic(name + "/hold"), HoldPayload: """{"button":"hold"}""");
        var fixtures = new[]
        {
            new Fixture(Legacy("legacy-light", "Brightness"), 37),
            new Fixture(Legacy("legacy-climate", "Setpoint", "climate", 10, 35, .5), 21.5),
            new Fixture(Legacy("legacy-scenario", "Scenario", "scenario")),
            new Fixture(Custom("range", Hold("Range") with { RangeState = Topic("Range"), RangeCommand = Topic("Range/on"), TapMode = "range" }), 40),
            new Fixture(Custom("confirmed", Hold("Toggle") with { TapMode = "toggle", ControlType = "switch", TapState = Topic("Toggle"),
                OnTopic = Topic("Toggle/on"), OffTopic = Topic("Toggle/off"), OnPayload = "start", OffPayload = "stop",
                OnState = "running", OffState = "idle" }), InitialSwitch: false),
            new Fixture(Custom("command", Hold("Command") with { TapMode = "toggle", ControlType = "switch", CommandState = true,
                OnTopic = Topic("Command/on"), OnPayload = "1", OffPayload = "" }), InitialSwitch: false),
            new Fixture(Custom("action", Hold("Action") with { TapMode = "action", ControlType = "switch", OnTopic = Topic("Action/on"),
                OnPayload = """{"scene":"night"}""" })),
            new Fixture(Custom("none", Hold("None") with { TapMode = "none" })),
            new Fixture(Custom("observe", new WidgetMqttBinding(RangeState: Topic("Observe"), TapMode: "none")), 16),
            new Fixture(Custom("combo", Hold("Combo") with { RangeState = Topic("ComboRange"), RangeCommand = Topic("ComboRange/on"),
                TapMode = "toggle", TapState = Topic("ComboToggle"), OnTopic = Topic("ComboToggle/on"), OnPayload = "1", OffPayload = "0" }), 24, false),
            new Fixture(Custom("shared", new WidgetMqttBinding(TapMode: "toggle", TapState: Topic("Shared"),
                RangeState: Topic("Shared"), RangeCommand: Topic("Shared/on"), OnTopic: Topic("Shared/on"))), 0, false),
            new Fixture(Custom("bad-state", new WidgetMqttBinding(TapMode: "toggle", TapState: Topic("Invalid"), OnTopic: Topic("Invalid/on"))))
        };
        var fixtureProfile = new WidgetProfile("Wiren Board interaction test", fixtures[0].Card.Id, fixtures.Select(f => f.Card).ToArray());
        var fixtureBytes = fixtureProfile.SerializeEnvelope(fixtureBroker);
        var cases = new Dictionary<string, Expected[]>
        {
            ["legacy-light"] = [new("delta", "Brightness/on", "42", 42, Delta: 5), new("tap", "Brightness/on", "0", 0), new("tap", "Brightness/on", "100", 100), new("hold")],
            ["legacy-climate"] = [new("delta", "Setpoint/on", "22", 22), new("tap"), new("hold"), new("delta", "Setpoint/on", "21.5", 21.5, Delta: -1)],
            ["legacy-scenario"] = [new("tap", "Scenario/on", "1"), new("hold"), new("delta")],
            ["range"] = [new("delta", "Range/on", "42", 42), new("tap", "Range/on", "0", 0), new("tap", "Range/on", "100", 100), new("hold", "Range/hold", """{"button":"hold"}""")],
            ["confirmed"] = [new("tap", "Toggle/on", "start", Switch: true), new("tap", "Toggle/off", "stop", Switch: false),
                new("delta"), new("hold", "Toggle/hold", """{"button":"hold"}""")],
            ["command"] = [new("tap", "Command/on", "1", Switch: true), new("tap", "Command/on", "", Switch: false),
                new("delta"), new("hold", "Command/hold", """{"button":"hold"}""")],
            ["action"] = [new("tap", "Action/on", """{"scene":"night"}"""), new("delta"), new("hold", "Action/hold", """{"button":"hold"}""")],
            ["none"] = [new("tap"), new("delta"), new("hold", "None/hold", """{"button":"hold"}""")],
            ["observe"] = [new("tap"), new("delta"), new("hold")],
            ["combo"] = [new("delta", "ComboRange/on", "26", 26), new("tap", "ComboToggle/on", "1", Switch: true),
                new("tap", "ComboToggle/on", "0", Switch: false), new("hold", "Combo/hold", """{"button":"hold"}""")],
            ["shared"] = [new("tap", "Shared/on", "1", 1, true), new("tap", "Shared/on", "0", 0, false), new("hold")],
            ["bad-state"] = [new("tap"), new("delta"), new("hold")]
        };
        using var connection = new WifiConnection();
        var sender = new WidgetProfileSender();
        connection.CommandReceived += (_, command) => sender.Handle(command);
        await connection.OpenAsync(wifi.Host, wifi.Key);
        int passed = 0;
        int initialCommands = status.GetProperty("commands").GetArrayLength();
        int expectedCommands = initialCommands;
        static bool State(JsonElement info, double? value, bool? toggle) =>
            (!value.HasValue || info.TryGetProperty("currentValue", out var number) && Math.Abs(number.GetDouble() - value.Value) < .0001) &&
            (!toggle.HasValue || info.TryGetProperty("currentSwitch", out var power) && power.GetBoolean() == toggle.Value);
        try
        {
            await sender.SendAsync(connection, fixtureBytes);
            await WaitFor(s => s.GetProperty("brokerConnected").GetBoolean(), "MQTT connection");
            foreach (var fixture in fixtures)
            {
                string card = fixture.Card.Id;
                connection.Send(new { type = "widget_open", card, version = 1 });
                await WaitFor(s => s.GetProperty("currentCard").GetString() == card && State(s, fixture.Initial, fixture.InitialSwitch), card + " initial state");
                foreach (var action in cases[card])
                {
                    string type = action.Gesture switch { "tap" => "widget_activate", "hold" => "widget_hold", _ => "widget_delta" };
                    connection.Send(new { type, card, version = 1, delta = action.Delta });
                    if (action.Topic != null)
                    {
                        expectedCommands++;
                        for (int i = 0; i < 30; ++i)
                        {
                            status = await FixtureStatus();
                            if (status.GetProperty("commands").GetArrayLength() >= expectedCommands) break;
                            await Task.Delay(100);
                        }
                        var writes = status.GetProperty("commands");
                        if (writes.GetArrayLength() != expectedCommands ||
                            writes[expectedCommands - 1].GetProperty("topic").GetString() != Topic(action.Topic) ||
                            writes[expectedCommands - 1].GetProperty("payload").GetString() != action.Payload)
                            throw new IOException($"Incorrect MQTT write for {card}/{action.Gesture}; expected {action.Topic} = {action.Payload}");
                        await WaitFor(s => State(s, action.Value, action.Switch), card + " " + action.Gesture + " state");
                    }
                    else
                    {
                        await Task.Delay(320);
                        if ((await FixtureStatus()).GetProperty("commands").GetArrayLength() != expectedCommands)
                            throw new IOException($"Unexpected MQTT write for {card}/{action.Gesture}.");
                    }
                    passed++;
                }
                Console.WriteLine($"PASS: {card} ({cases[card].Length} gestures)");
            }
            Console.WriteLine($"PASS: {passed} gesture combinations, {expectedCommands - initialCommands} exact MQTT writes");

            connection.Send(new { type = "wake", version = 1 });
            connection.Send(new { type = "overview", action = "open", version = 1 });
            uint? OverviewColor(JsonElement info, string card) =>
                info.TryGetProperty("overviewItems", out var items)
                    ? items.EnumerateArray().Where(item => item.GetProperty("id").GetString() == card)
                        .Select(item => (uint?)item.GetProperty("color").GetUInt32()).FirstOrDefault()
                    : null;
            await WaitFor(s => OverviewColor(s, "confirmed").HasValue, "switch icon in overview");
            uint? offColor = OverviewColor(await Info(), "confirmed");
            var latency = Stopwatch.StartNew();
            using (var published = await http.PostAsync("http://127.0.0.1:18886/external-state", null))
                published.EnsureSuccessStatusCode();
            await WaitFor(s => OverviewColor(s, "confirmed") is uint color && color != offColor, "external switch icon color");
            var firstLatency = latency.ElapsedMilliseconds;
            connection.Send(new { type = "overview", action = "close", version = 1 });
            connection.Send(new { type = "widget_open", card = "observe", version = 1 });
            await WaitFor(s => s.GetProperty("currentCard").GetString() == "observe" && State(s, 51, null), "external read-only state");
            connection.Send(new { type = "widget_open", card = "confirmed", version = 1 });
            await WaitFor(s => s.GetProperty("currentCard").GetString() == "confirmed" && State(s, null, true), "external switch state");
            connection.Send(new { type = "widget_open", card = "shared", version = 1 });
            await WaitFor(s => s.GetProperty("currentCard").GetString() == "shared" && State(s, 1, true), "external shared numeric and switch state");
            connection.Send(new { type = "widget_open", card = "legacy-light", version = 1 });
            await WaitFor(s => s.GetProperty("currentCard").GetString() == "legacy-light" &&
                !s.TryGetProperty("currentValue", out _) && s.GetProperty("lightVisualState").GetString() == "unavailable",
                "removed legacy state");
            if ((await FixtureStatus()).GetProperty("commands").GetArrayLength() != expectedCommands)
                throw new IOException("An incoming state event generated an outgoing command.");
            Console.WriteLine($"PASS: four unsolicited QoS 1 publications, including a removed value, refreshed the panel without a command. First update observed in {firstLatency} ms.");
        }
        finally
        {
            if (!connection.IsOpen) await connection.OpenAsync(wifi.Host, wifi.Key);
            await sender.SendAsync(connection, originalBytes);
            await WaitFor(s => s.GetProperty("profileHash").GetString() == originalHash, "original profile restoration");
            Console.WriteLine("PASS: original profile restored.");
        }
    }
}
