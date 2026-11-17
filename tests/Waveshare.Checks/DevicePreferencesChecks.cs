using System.Text.Json;
using Waveshare.Core;

public static class DevicePreferencesChecks
{
    public static void Run(Action<bool, string> check)
    {
        check(DashboardCommand.Parse("""{"requestId":"prefs","action":"deviceSettings","sleepSeconds":30,"hapticsEnabled":false}""") is { Action: "deviceSettings" }, "dashboard accepts device preferences");
        var legacy = DeviceCommand.Parse("""{"type":"hello","version":1,"brightness":55}""");
        check(legacy is { Type: "hello", Brightness: 55, SleepSeconds: null, HapticsEnabled: null, HapticsAvailable: null, DisplaySleeping: null }, "legacy hello does not invent preference capabilities");
        foreach (var seconds in new[] { 0, 15, 30, 60, 120, 300 })
        {
            var hello = DeviceCommand.Parse(JsonSerializer.Serialize(new { type = "hello", version = 1, sleepSeconds = seconds, hapticsEnabled = false, hapticsAvailable = false, displaySleeping = false }));
            check(hello is { HapticsEnabled: false, HapticsAvailable: false, DisplaySleeping: false } && hello.SleepSeconds == seconds, "hello preserves explicit false preferences and allowed sleep " + seconds);
            var request = DashboardCommand.Parse(JsonSerializer.Serialize(new { requestId = "prefs", action = "deviceSettings", sleepSeconds = seconds, hapticsEnabled = false }));
            check(request is { HapticsEnabled: false } && request.SleepSeconds == seconds, "dashboard preserves false haptics and allowed sleep " + seconds);
        }
        check(DeviceCommand.Parse("""{"type":"hello","version":1,"sleepSeconds":60,"hapticsEnabled":true,"hapticsAvailable":true,"displaySleeping":true}""") is { SleepSeconds: 60, HapticsEnabled: true, HapticsAvailable: true, DisplaySleeping: true }, "hello preserves true preference flags");
        check(DashboardCommand.Parse("""{"requestId":"prefs","action":"deviceSettings","sleepSeconds":60,"hapticsEnabled":true}""") is { SleepSeconds: 60, HapticsEnabled: true }, "dashboard accepts enabled haptics");
        foreach (var invalid in new[] { "-1", "1", "16", "301", "2147483648", "15.5", "\"30\"", "true", "null", "{}", "[]" })
        {
            var hello = DeviceCommand.Parse("{\"type\":\"hello\",\"version\":1,\"sleepSeconds\":" + invalid + "}");
            check(hello is { Type: "hello", SleepSeconds: null }, "hello ignores invalid optional sleep " + invalid);
            check(DashboardCommand.Parse("{\"requestId\":\"prefs\",\"action\":\"deviceSettings\",\"sleepSeconds\":" + invalid + ",\"hapticsEnabled\":true}") is null, "dashboard rejects invalid sleep " + invalid);
        }
        foreach (var invalid in new[] { "0", "1", "\"true\"", "null", "{}", "[]" })
        {
            var hello = DeviceCommand.Parse("{\"type\":\"hello\",\"version\":1,\"hapticsEnabled\":" + invalid + ",\"hapticsAvailable\":" + invalid + ",\"displaySleeping\":" + invalid + "}");
            check(hello is { Type: "hello", HapticsEnabled: null, HapticsAvailable: null, DisplaySleeping: null }, "hello ignores mistyped optional flags " + invalid);
            check(DashboardCommand.Parse("{\"requestId\":\"prefs\",\"action\":\"deviceSettings\",\"sleepSeconds\":30,\"hapticsEnabled\":" + invalid + "}") is null, "dashboard rejects mistyped haptics flag " + invalid);
        }
        check(DeviceCommand.Parse("""{"type":"hello","version":1,"brightness":"55","hapticsAvailable":true}""") is { Brightness: null, HapticsAvailable: true }, "mistyped optional brightness does not discard capabilities");
        check(DeviceCommand.Parse("""{"type":"ping","sleepSeconds":60,"hapticsEnabled":true,"hapticsAvailable":true,"displaySleeping":true}""") is { Type: "ping", SleepSeconds: null, HapticsEnabled: null, HapticsAvailable: null, DisplaySleeping: null }, "preferences are only parsed on hello");
        check(DashboardCommand.Parse("""{"requestId":"prefs","action":"deviceSettings","hapticsEnabled":true}""") is null, "settings request requires sleep selection");
        check(DashboardCommand.Parse("""{"requestId":"prefs","action":"deviceSettings","sleepSeconds":30}""") is null, "settings request requires explicit haptics selection");
        foreach (var action in new[] { "wake", "hapticTest" })
            check(DashboardCommand.Parse(JsonSerializer.Serialize(new { requestId = "prefs", action })) is { SleepSeconds: null, HapticsEnabled: null } request && request.Action == action, "dashboard accepts fieldless " + action);
        check(DashboardCommand.Parse("""{"action":"wake"}""") is null, "wake retains request id validation");
        check(DashboardCommand.Parse(new string(' ', 20001)) is null, "preferences retain dashboard payload bound");
        var options = new JsonSerializerOptions { PropertyNamingPolicy = JsonNamingPolicy.CamelCase };
        var roundTrip = DeviceCommand.Parse(JsonSerializer.Serialize(new { type = "hello", version = 1, hapticsEnabled = false, hapticsAvailable = false, displaySleeping = false, sleepSeconds = 0 }, options));
        check(roundTrip is { SleepSeconds: 0, HapticsEnabled: false, HapticsAvailable: false, DisplaySleeping: false }, "camelCase wire round trip preserves disabled preferences");
        var secretRequest = new DashboardCommand("prefs", "deviceSettings", Password: "do-not-log", SleepSeconds: 30, HapticsEnabled: false);
        check(!secretRequest.ToString().Contains("do-not-log", StringComparison.Ordinal), "extended settings record retains secret safe diagnostics");
    }
}
