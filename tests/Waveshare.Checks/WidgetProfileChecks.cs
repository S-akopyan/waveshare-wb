using Waveshare.Core;
using System.Text;
using System.Text.Json;

public static class WidgetProfileChecks
{
    public static void Run(Action<bool, string> check)
    {
        check(DeviceCommand.Parse("""{"type":"profile_ack","value":"0123456789abcdef","transfer":"0123456789abcdef0123456789abcdef"}""") is { Type: "profile_ack", Value: "0123456789abcdef", Transfer: "0123456789abcdef0123456789abcdef" }, "profile ACK accepts hash and transfer token");
        check(DeviceCommand.Parse("""{"type":"profile_ack","value":"0123456789abcdef"}""") is null, "profile ACK requires transfer token");
        check(DeviceCommand.Parse("""{"type":"profile_ack","value":"0123456789abcdeg","transfer":"0123456789abcdef0123456789abcdef"}""") is null, "profile ACK rejects malformed hash");
        check(DeviceCommand.Parse("""{"type":"profile_error","reason":"invalid profile","transfer":"0123456789abcdef0123456789abcdef"}""") is { Type: "profile_error", Value: "invalid profile" }, "profile errors preserve correlated reason");
        var profile = WidgetProfile.Default();
        profile.Validate();
        foreach (int size in new[] { 16, 18, 22 })
        {
            var configuredText = profile with { OverviewTextSize = size };
            check(WidgetProfile.DeserializeEnvelope(configuredText.SerializeEnvelope(new(""))).Profile.OverviewTextSize == size,
                $"overview text size {size} survives profile roundtrip");
        }
        var largeDashboardProfile = new WidgetProfile("Тестовая комната", "demo-0",
            Enumerable.Range(0, 98).Select(i => new WidgetCard($"demo-{i}", Kind: "light",
                Name: "Тестовое устройство", DemoInitialOn: i % 2 == 0)).ToArray(), OverviewTextSize: 22);
        largeDashboardProfile.Validate();
        var dashboardJson = JsonSerializer.Serialize(new { requestId = "size-save", action = "profileSave", profile = largeDashboardProfile, broker = new { host = "", port = 1883 } });
        check(dashboardJson.Length > 20_000 && DashboardCommand.Parse(dashboardJson, out var savedRequestId) is { Action: "profileSave" } &&
            savedRequestId == "size-save", "desktop bridge accepts caption changes for 98 cards");
        var oversizedStandardCommand = dashboardJson.Replace("\"profileSave\"", "\"refresh\"", StringComparison.Ordinal);
        check(DashboardCommand.Parse(oversizedStandardCommand, out var refusedRequestId) is null && refusedRequestId == "size-save",
            "ordinary commands keep the shorter size limit and a correlated rejection");
        check(profile.Start == "media" && profile.Cards.Count == 3 && profile.Cards.Count(c => c.Kind == "group") == 2, "default profile starts media with two empty groups");
        bool Rejects(Action action)
        {
            try { action(); return false; }
            catch (InvalidDataException e) { return e.Message.Length > 0; }
        }
        WidgetProfile With(params WidgetCard[] cards) => new("Кабинет", cards.FirstOrDefault()?.Id ?? "missing", cards);
        WidgetProfile Cloud(AliceBinding alice) => With(new WidgetCard("cloud", Kind: "light", Alice: alice));
        var sensor = new AliceBinding("sensor", Property: new("float", "temperature", "°C"));
        check(WidgetProfile.DeserializeEnvelope(Cloud(sensor).SerializeEnvelope(new(""))).Profile.Cards.Single().Alice == sensor,
            "read-only Alice sensors roundtrip without actions");
        var readings = new WidgetCard[] {
            new("mqtt-reading", Kind: "light", Min: -20, Max: 50, Unit: "°C", Mqtt: new(RangeState: "lab/temperature"), Sensor: new(2, Scale: true)),
            new("alice-reading", Kind: "light", Alice: sensor, Sensor: new()),
            new("demo-reading", Kind: "light", Unit: "%", Sensor: new(DemoValue: "20.9")),
        };
        check(WidgetProfile.DeserializeEnvelope(With(readings).SerializeEnvelope(new(""))).Profile.Cards.SequenceEqual(readings),
            "sensor settings for MQTT, Alice and local demo survive a profile roundtrip");
        check(Rejects(() => With(readings[0] with { Mqtt = new(RangeState: "lab/temperature", RangeCommand: "lab/temperature/set") }).Validate()),
            "MQTT sensor cannot publish commands");
        check(Rejects(() => With(readings[1] with { Alice = sensor with { Toggle = true } }).Validate()),
            "Alice sensor cannot control the device");
        check(Rejects(() => With(readings[2] with { Sensor = new(4, "20.9") }).Validate()),
            "sensor precision is bounded");
        check(Rejects(() => With(readings[1] with { Sensor = new(Scale: true), Alice = new("sensor", StatusOnly: true) }).Validate()),
            "status-only Alice sensors cannot use a numeric scale");
        var dimmer = new WidgetCard("demo-dimmer", Kind: "light", DemoBrightness: 0);
        check(WidgetProfile.DeserializeEnvelope(With(dimmer).SerializeEnvelope(new(""))).Profile.Cards.Single() == dimmer,
            "an initially off demo dimmer keeps zero brightness on the wire");
        check(Rejects(() => With(dimmer with { DemoBrightness = 101 }).Validate()) &&
            Rejects(() => With(dimmer with { DemoInitialOn = true }).Validate()) &&
            Rejects(() => With(dimmer with { Mqtt = new() }).Validate()), "demo dimmers reject invalid brightness or additional controls");
        var thermostat = new WidgetCard("demo-thermostat", Kind: "climate", Min: 10, Max: 35, Step: 0.5, Unit: "°C", Thermostat: new(21.5, 23));
        check(WidgetProfile.DeserializeEnvelope(With(thermostat).SerializeEnvelope(new(""))).Profile.Cards.Single() == thermostat,
            "demo thermostat persists current temperature and target separately");
        check(Rejects(() => With(thermostat with { Thermostat = new(21.5, 23.1) }).Validate()),
            "demo thermostat target stays on its configured increment");
        var command = new AliceTapCommand("color_setting", "hsv", JsonSerializer.SerializeToElement(new { h = 120, s = 80, v = 90 }));
        var cloud = sensor with { TapCommand = command };
        var restoredCommand = WidgetProfile.DeserializeEnvelope(Cloud(cloud).SerializeEnvelope(new(""))).Profile.Cards.Single().Alice!.TapCommand!;
        check(restoredCommand.Value.GetProperty("h").GetInt32() == 120, "Alice HSV command stays a JSON object on the wire");
        check(Rejects(() => Cloud(cloud with { Toggle = true }).Validate()), "one gesture cannot send two cloud commands");
        check(Rejects(() => Cloud(sensor with { TapCommand = new("toggle", "mute", JsonSerializer.SerializeToElement("false")) }).Validate()),
            "Yandex boolean commands reject string payloads");
        Cloud(new("television", Range: "channel", Relative: true)).Validate();
        Cloud(new("camera", StatusOnly: true)).Validate();
        var styled = With(new WidgetCard("styled", Kind: "light", Icon: "i-desk-lamp", Device: "wb-demo", Control: "Brightness", Color: "#22C55E"));
        var styledRoundtrip = WidgetProfile.DeserializeEnvelope(styled.SerializeEnvelope(new(""))).Profile.Cards[0];
        check(styledRoundtrip.Color == "#22C55E" && styledRoundtrip.Icon == "i-desk-lamp" && styledRoundtrip.Device == "wb-demo", "icon and color roundtrip preserves device binding");
        check(WidgetIconCatalog.Count >= 40 && WidgetIconCatalog.Contains("i-lights"), "local icon pack covers household categories");
        foreach (var invalid in new[] { "red", "#123", "#GG0000", "22C55E", "#12345678" })
            check(Rejects(() => With(new WidgetCard("bad-color", Color: invalid)).Validate()), "invalid custom color rejected: " + invalid);
        check(Rejects(() => With(new WidgetCard("bad-icon", Icon: "i-unknown")).Validate()), "unknown explicit icon rejected");
        var legacyBytes = JsonSerializer.SerializeToUtf8Bytes(new { v = 1, room = "Room", start = "c0", cards = Enumerable.Range(0, 48).Select(i => new { id = "c" + i, parent = "", kind = "light", name = new string('n', 48), icon = "light", device = new string('d', 39), control = new string('c', 39), min = 0, max = 100, step = 1, unit = "%" }), broker = new { host = "", port = 1883, username = "", password = "" } });
        check(legacyBytes.Length == 12287, "legacy near-limit fixture remains below the original envelope bound");
        var legacy = WidgetProfile.DeserializeEnvelope(legacyBytes);
        check(legacy.Profile.SerializeEnvelope(legacy.Broker).SequenceEqual(legacyBytes), "empty colors do not enlarge or rehash legacy profiles");
        var binding = new WidgetMqttBinding(RangeState: "fixture/brightness/state", RangeCommand: "fixture/brightness/set",
            TapMode: "toggle", TapState: "fixture/power/state", OnTopic: "fixture/power/on", OffTopic: "fixture/power/off",
            OnPayload: """{"power":true}""", OffPayload: "", Quantum: 1, OnState: "enabled", OffState: "disabled");
        var customCard = new WidgetCard("custom", Kind: "light", Mqtt: binding, StepPercent: 4);
        var customProfile = With(customCard) with { EncoderStepPercent = 2.5 };
        var customRestored = WidgetProfile.DeserializeEnvelope(customProfile.SerializeEnvelope(new(""))).Profile;
        check(customRestored.EncoderStepPercent == 2.5 && customRestored.Cards[0] == customCard, "MQTT channels and step policies survive profile roundtrip");
        check(Rejects(() => With(customCard with { Mqtt = binding with { RangeState = "fixture/#" } }).Validate()), "custom MQTT rejects wildcard topic");
        check(Rejects(() => With(customCard with { Mqtt = binding with { RangeState = null } }).Validate()), "numeric writes require a state topic");
        check(Rejects(() => With(customCard with { Mqtt = binding with { OnState = "disabled" } }).Validate()), "toggle rejects ambiguous state values");
        check(Rejects(() => With(customCard with { StepPercent = 0 }).Validate()), "custom encoder step must be positive");
        check(Rejects(() => (profile with { Start = "missing" }).Validate()), "missing startup card rejected");
        check(Rejects(() => (profile with { Cards = [] }).Validate()), "empty card list rejected");
        check(Rejects(() => With(new WidgetCard("a"), new("a")).Validate()), "duplicate card ids rejected");
        check(Rejects(() => With(new WidgetCard("bad/id")).Validate()), "card ids reject path injection");
        check(Rejects(() => With(new WidgetCard("a", Parent: "missing")).Validate()), "dangling parents rejected");
        check(Rejects(() => With(new WidgetCard("a"), new("b", Parent: "a")).Validate()), "parents must be groups");
        check(Rejects(() => With(new WidgetCard("a", Parent: "b", Kind: "group"), new("b", Parent: "a", Kind: "group")).Validate()), "parent cycles rejected");
        var sixLevels = Enumerable.Range(0, 6).Select(i => new WidgetCard("g" + i, Parent: i == 0 ? "" : "g" + (i - 1), Kind: "group")).ToArray();
        With(sixLevels).Validate();
        check(Rejects(() => With([.. sixLevels, new("deep", Parent: "g5")]).Validate()), "nesting beyond six levels rejected");
        var hundred = With([new("room", Kind: "group"), .. Enumerable.Range(1, 99).Select(i =>
            new WidgetCard($"lamp-{i}", Parent: "room", Kind: "light", Alice: new($"alice-id-{i}", Range: "brightness", Toggle: true)))]);
        var hundredBytes = hundred.SerializeEnvelope(new(""));
        check(hundredBytes.Length > 12288 && WidgetProfile.DeserializeEnvelope(hundredBytes).Profile.Cards.Count == 100,
            "100 grouped cards persist and roundtrip beyond the legacy transfer limit");
        check(Rejects(() => (hundred with { Cards = [.. hundred.Cards, new("overflow")] }).Validate()), "card count bounded at 100");
        (profile with { Room = new string('я', 24) }).Validate();
        check(Rejects(() => (profile with { Room = new string('я', 25) }).Validate()), "room bound counts UTF8 bytes");
        check(Rejects(() => With(new WidgetCard("a", Name: new string('я', 25))).Validate()), "card name bound counts UTF8 bytes");
        foreach (var invalid in new[] { "wb/device", "wb+", "wb#", "wb\n" })
            check(Rejects(() => With(new WidgetCard("a", Kind: "light", Device: invalid, Control: "switch")).Validate()), "MQTT binding rejects topic injection " + JsonSerializer.Serialize(invalid));
        check(Rejects(() => With(new WidgetCard("a", Kind: "light", Device: "wb", Control: "")).Validate()), "partial device bindings rejected");
        check(Rejects(() => With(new WidgetCard("a", Kind: "light", Device: new string('я', 49), Control: "switch")).Validate()), "MQTT binding byte length bounded");
        check(Rejects(() => With(new WidgetCard("a", Icon: "https://evil/icon")).Validate()), "external icon URLs rejected");
        foreach (var card in new[] { new WidgetCard("a", Min: 100), new WidgetCard("a", Step: 0), new WidgetCard("a", Step: 101), new WidgetCard("a", Max: double.PositiveInfinity) })
            check(Rejects(() => With(card).Validate()), "invalid card numeric range rejected");
        var broker = new BrokerConfiguration("192.0.2.1", Username: "mqtt-user", Password: "секрет\"\\\n");
        var bytes = profile.SerializeEnvelope(broker);
        var restored = WidgetProfile.DeserializeEnvelope(bytes);
        check(restored.Profile.Room == profile.Room && restored.Profile.Cards.SequenceEqual(profile.Cards) && restored.Broker == broker, "envelope preserves profile and escaped UTF8 broker credentials");
        using var json = JsonDocument.Parse(bytes);
        check(json.RootElement.GetProperty("v").GetInt32() == 1 && json.RootElement.GetProperty("broker").GetProperty("password").GetString() == broker.Password, "wire envelope uses camelCase and explicit broker");
        check(!JsonSerializer.Serialize(profile).Contains("секрет", StringComparison.Ordinal) && !JsonSerializer.Serialize(profile).Contains("Password", StringComparison.Ordinal), "public profile contains no broker secret");
        check(!broker.ToString().Contains(broker.Password, StringComparison.Ordinal) && !restored.ToString().Contains(broker.Password, StringComparison.Ordinal), "record diagnostics redact broker password");
        check(WidgetProfile.Hash16(Encoding.UTF8.GetBytes("abc")) == "ba7816bf8f01cfea", "profile hash uses first 16 lowercase SHA256 hex characters");
        check(Rejects(() => profile.SerializeEnvelope(broker with { Port = 0 })) && Rejects(() => profile.SerializeEnvelope(broker with { Port = 65536 })), "broker port bounded");
        check(Rejects(() => profile.SerializeEnvelope(broker with { Password = new string('я', 65) })), "broker password limit counts UTF8 bytes");
        check(Rejects(() => profile.SerializeEnvelope(broker with { Password = "secret\0suffix" })), "broker password rejects NUL truncation");
        check(Rejects(() => With(new WidgetCard("a", Min: -double.MaxValue, Max: double.MaxValue)).Validate()), "finite endpoints cannot produce an infinite range");
        check(Rejects(() => profile.SerializeEnvelope(broker with { Host = "mqtt://example.com/path" })), "broker rejects URL and path");
        var largeBinding = new WidgetMqttBinding(RangeState: new('s', 240), RangeCommand: new('r', 240), TapMode: "toggle",
            TapState: new('t', 240), OnTopic: new('n', 240), OffTopic: new('f', 240), OnPayload: new('+', 256),
            OffPayload: new('-', 256), HoldTopic: new('h', 240), HoldPayload: new('x', 256));
        var large = With(Enumerable.Range(0, 100).Select(i => new WidgetCard("a" + i, Kind: "light", Mqtt: largeBinding)).ToArray());
        check(Rejects(() => large.SerializeEnvelope(new(""))), "total UTF8 envelope size bounded");
        check(Rejects(() => WidgetProfile.DeserializeEnvelope(new byte[WidgetProfile.MaxEnvelopeBytes + 1])), "oversized incoming envelope rejected before parsing");
        check(Rejects(() => WidgetProfile.DeserializeEnvelope(Encoding.UTF8.GetBytes("{}"))), "envelope requires all top-level fields");
        check(Rejects(() => WidgetProfile.DeserializeEnvelope(Encoding.UTF8.GetBytes(Encoding.UTF8.GetString(bytes).Replace("\"v\":1", "\"v\":1,\"v\":1", StringComparison.Ordinal)))), "duplicate JSON properties rejected");
        check(Rejects(() => WidgetProfile.DeserializeEnvelope([0xff])), "invalid incoming UTF8 rejected");
    }
}
