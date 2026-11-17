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
        check(profile.Start == "media" && profile.Cards.Count == 3 && profile.Cards.Count(c => c.Kind == "group") == 2, "default profile starts media with two empty groups");
        bool Rejects(Action action)
        {
            try { action(); return false; }
            catch (InvalidDataException e) { return e.Message.Length > 0; }
        }
        WidgetProfile With(params WidgetCard[] cards) => new("Кабинет", cards.FirstOrDefault()?.Id ?? "missing", cards);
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
        check(Rejects(() => With(Enumerable.Range(0, 49).Select(i => new WidgetCard("a" + i)).ToArray()).Validate()), "card count bounded at 48");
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
        var large = With(Enumerable.Range(0, 48).Select(i => new WidgetCard("a" + i, Kind: "light", Name: new string('я', 24), Device: new string('d', 96), Control: new string('c', 96))).ToArray());
        check(Rejects(() => large.SerializeEnvelope(new(""))), "total UTF8 envelope size bounded");
        check(Rejects(() => WidgetProfile.DeserializeEnvelope(new byte[12289])), "oversized incoming envelope rejected before parsing");
        check(Rejects(() => WidgetProfile.DeserializeEnvelope(Encoding.UTF8.GetBytes("{}"))), "envelope requires all top-level fields");
        check(Rejects(() => WidgetProfile.DeserializeEnvelope(Encoding.UTF8.GetBytes(Encoding.UTF8.GetString(bytes).Replace("\"v\":1", "\"v\":1,\"v\":1", StringComparison.Ordinal)))), "duplicate JSON properties rejected");
        check(Rejects(() => WidgetProfile.DeserializeEnvelope([0xff])), "invalid incoming UTF8 rejected");
    }
}
