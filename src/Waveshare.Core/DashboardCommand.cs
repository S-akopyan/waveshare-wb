using System.Text;
using System.Text.Json;

namespace Waveshare.Core;

public sealed record DashboardCommand(string RequestId, string Action, string? Target = null, int Volume = 0,
    string? Text = null, string? Host = null, string? Port = null, string? Ssid = null, string? Password = null, string? Key = null, string? Mode = null, string? Payload = null,
    int? SleepSeconds = null, bool? HapticsEnabled = null)
{
    public override string ToString() => $"DashboardCommand {{ RequestId = {RequestId}, Action = {Action} }}";
    public static bool IsTrustedOrigin(string source) => Uri.TryCreate(source, UriKind.Absolute, out var uri) &&
        uri.Scheme == "https" && uri.Host == "mediaknob.local" && uri.IsDefaultPort && uri.UserInfo.Length == 0;

    private const int StandardCommandLimit = 20_000;
    // WebView may escape a character as six JSON characters. The canonical
    // envelope is still checked against the firmware limit on save.
    private const int ProfileCommandLimit = WidgetProfile.MaxEnvelopeBytes * 6 + 1024;

    public static DashboardCommand? Parse(string json) => Parse(json, out _);

    public static DashboardCommand? Parse(string json, out string? requestId)
    {
        requestId = null;
        if (json.Length > ProfileCommandLimit) return null;
        try
        {
            using var doc = JsonDocument.Parse(json); var root = doc.RootElement;
            if (root.ValueKind != JsonValueKind.Object) return null;
            string? Read(string name, int maximum = 256) => root.TryGetProperty(name, out var field) && field.ValueKind == JsonValueKind.String && field.GetString() is { } value && value.Length <= maximum ? value : null;
            var id = Read("requestId", 80); var action = Read("action", 32);
            if (string.IsNullOrEmpty(id) || !id.All(c => char.IsAsciiLetterOrDigit(c) || c is '-' or '_')) return null;
            requestId = id;
            if (action is null || (action != "profileSave" && json.Length > StandardCommandLimit)) return null;
            var target = Read("target", 24);
            bool TargetValid() => target == "master" || target is { Length: 20 } && target.StartsWith("app:", StringComparison.Ordinal) && target[4..].All(Uri.IsHexDigit);
            bool PortValid(string? port) => port is { Length: >= 4 and <= 9 } && port.StartsWith("COM", StringComparison.Ordinal) && port[3..].All(char.IsAsciiDigit);
            bool HostValid(string? host) => !string.IsNullOrWhiteSpace(host) && Uri.CheckHostName(host) != UriHostNameType.Unknown;
            switch (action)
            {
                case "aliceConnect":
                    var clientId = Read("clientId", 32);
                    return clientId is { Length: 32 } && clientId.All(Uri.IsHexDigit) ? new(id, action, Text: clientId) : null;
                case "aliceCatalog" or "aliceDisconnect" or "ready" or "refresh" or "disconnect" or "rescan" or "ota" or "profileSend" or "wake" or "hapticTest": return new(id, action);
                case "mediaColors":
                    var colors = Read("colors", 12);
                    return colors is { Length: 12 } && colors.All(Uri.IsHexDigit) ? new(id, action, Text: colors) : null;
                case "deviceSettings":
                    return root.TryGetProperty("sleepSeconds", out var sleep) && sleep.ValueKind == JsonValueKind.Number && sleep.TryGetInt32(out var seconds) && seconds is 0 or 15 or 30 or 60 or 120 or 300 &&
                        root.TryGetProperty("hapticsEnabled", out var haptics) && haptics.ValueKind is JsonValueKind.True or JsonValueKind.False
                        ? new(id, action, SleepSeconds: seconds, HapticsEnabled: haptics.GetBoolean()) : null;
                case "profileSave":
                    return root.TryGetProperty("profile", out var profile) && profile.ValueKind == JsonValueKind.Object &&
                        root.TryGetProperty("broker", out var broker) && broker.ValueKind == JsonValueKind.Object ? new(id, action, Payload: json) : null;
                case "select" or "mute": return TargetValid() ? new(id, action, target) : null;
                case "brightness":
                    return root.TryGetProperty("volume", out var brightness) && brightness.TryGetInt32(out var level) && level is >= 1 and <= 100 ? new(id, action, Volume: level) : null;
                case "volume":
                    return TargetValid() && root.TryGetProperty("volume", out var amount) && amount.TryGetInt32(out var volume) && volume is >= 0 and <= 100 ? new(id, action, target, volume) : null;
                case "transport":
                    var text = Read("text", 20); return text is "previous" or "next" or "play_pause" ? new(id, action, Text: text) : null;
                case "connect":
                    var mode = Read("mode", 8); var host = Read("host", 253); var port = Read("port", 9);
                    return mode == "wifi" && HostValid(host) ? new(id, action, Host: host, Mode: mode) : mode == "usb" && PortValid(port) ? new(id, action, Port: port, Mode: mode) : null;
                case "enableAp":
                    var apPort = Read("port", 9); return PortValid(apPort) ? new(id, action, Port: apPort) : null;
                case "wifiConfigure":
                    var ssid = Read("ssid", 32); var password = Read("password", 63); var setupPort = Read("port", 9);
                    return ssid is not null && Encoding.UTF8.GetByteCount(ssid) is >= 1 and <= 32 && password is not null &&
                        (password.Length == 0 || Encoding.UTF8.GetByteCount(password) is >= 8 and <= 63) && PortValid(setupPort)
                        ? new(id, action, Port: setupPort, Ssid: ssid, Password: password) : null;
                case "wifiPair":
                    var pairHost = Read("host", 253); var key = Read("key", 64);
                    return HostValid(pairHost) && key is not null && PairingProof.IsKey(key) ? new(id, action, Host: pairHost, Key: key) : null;
                default: return null;
            }
        }
        catch (Exception ex) when (ex is JsonException or InvalidOperationException) { return null; }
    }
}
