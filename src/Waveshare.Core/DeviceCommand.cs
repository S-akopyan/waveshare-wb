using System.Text.Json;

namespace Waveshare.Core;

public sealed record DeviceCommand(string Type, int Delta = 0, string? Target = null, int Request = 0, string? Value = null, string? Transfer = null, int? Brightness = null,
    int? SleepSeconds = null, bool? HapticsEnabled = null, bool? HapticsAvailable = null, bool? DisplaySleeping = null, int? BatteryPercent = null, bool? ExternalPower = null)
{
    public static DeviceCommand? Parse(string line)
    {
        if (line.Length > LineFramer.MaxLength) return null;
        try
        {
            using var doc = JsonDocument.Parse(line);
            var root = doc.RootElement;
            if (root.ValueKind != JsonValueKind.Object ||
                !root.TryGetProperty("type", out var type) || type.ValueKind != JsonValueKind.String) return null;
            var name = type.GetString();
            bool? OptionalBoolean(string property) => root.TryGetProperty(property, out var field) &&
                field.ValueKind is JsonValueKind.True or JsonValueKind.False ? field.GetBoolean() : null;
            if (name is "profile_ack" or "profile_error")
            {
                if (!root.TryGetProperty("transfer", out var profileTransfer) || profileTransfer.ValueKind != JsonValueKind.String ||
                    profileTransfer.GetString() is not { Length: 32 } token || !token.All(Uri.IsHexDigit)) return null;
                if (name == "profile_ack")
                    return root.TryGetProperty("value", out var profileHash) && profileHash.ValueKind == JsonValueKind.String &&
                        profileHash.GetString() is { Length: 16 } hash && hash.All(Uri.IsHexDigit)
                        ? new(name, Value: hash, Transfer: token) : null;
                return root.TryGetProperty("reason", out var reason) && reason.ValueKind == JsonValueKind.String &&
                    reason.GetString() is { Length: > 0 and <= 160 } message && !message.Any(char.IsControl)
                    ? new(name, Value: message, Transfer: token) : null;
            }
            if (name == "mixer_select")
            {
                return root.TryGetProperty("delta", out var step) && step.TryGetInt32(out var delta) && delta is -1 or 1 &&
                    root.TryGetProperty("request", out var request) && request.TryGetInt32(out var sequence) && sequence > 0
                    ? new(name, delta, Request: sequence) : null;
            }
            if (name == "media_text_ack")
                return root.TryGetProperty("transfer", out var mediaTransfer) && mediaTransfer.ValueKind == JsonValueKind.String &&
                    mediaTransfer.GetString() is { Length: 32 } mediaToken && mediaToken.All(Uri.IsHexDigit)
                    ? new(name, Transfer: mediaToken) : null;
            if (name is "mixer_volume_delta" or "mixer_mute" or "icon_ack")
            {
                if (!root.TryGetProperty("target", out var target) || target.ValueKind != JsonValueKind.String) return null;
                var id = target.GetString()!;
                if (id != "master" && !(id.Length == 20 && id.StartsWith("app:", StringComparison.Ordinal) && id[4..].All(Uri.IsHexDigit))) return null;
                if (name == "icon_ack")
                {
                    string? token = null;
                    if (root.TryGetProperty("transfer", out var transfer))
                    {
                        if (transfer.ValueKind != JsonValueKind.String || transfer.GetString() is not { Length: 32 } text || !text.All(Uri.IsHexDigit)) return null;
                        token = text;
                    }
                    return root.TryGetProperty("value", out var hash) && hash.ValueKind == JsonValueKind.String && hash.GetString() is { Length: 16 } value && value.All(Uri.IsHexDigit)
                        ? new(name, Target: id, Value: value, Transfer: token) : null;
                }
                if (name == "mixer_mute") return new(name, Target: id);
                return root.TryGetProperty("delta", out var amount) && amount.TryGetInt32(out var delta) && delta is >= -100 and <= 100
                    ? new(name, delta, id) : null;
            }
            return name switch
            {
                "hello" when root.TryGetProperty("version", out var v) && v.TryGetInt32(out var version) && version == 1 => new("hello", Value: root.TryGetProperty("firmware", out var firmware) && firmware.ValueKind == JsonValueKind.String ? firmware.GetString()?[..Math.Min(firmware.GetString()!.Length, 80)] : null,
                    Brightness: root.TryGetProperty("brightness", out var brightness) && brightness.ValueKind == JsonValueKind.Number && brightness.TryGetInt32(out var level) && level is >= 1 and <= 100 ? level : null,
                    SleepSeconds: root.TryGetProperty("sleepSeconds", out var sleep) && sleep.ValueKind == JsonValueKind.Number && sleep.TryGetInt32(out var seconds) && seconds is 0 or 15 or 30 or 60 or 120 or 300 ? seconds : null,
                    HapticsEnabled: OptionalBoolean("hapticsEnabled"), HapticsAvailable: OptionalBoolean("hapticsAvailable"), DisplaySleeping: OptionalBoolean("displaySleeping"), ExternalPower: OptionalBoolean("externalPower"),
                    BatteryPercent: root.TryGetProperty("batteryPercent",out var battery) && battery.ValueKind==JsonValueKind.Number && battery.TryGetInt32(out var percent) && percent is >=0 and <=100 ? percent : null),
                "volume_delta" when root.TryGetProperty("delta", out var d) && d.ValueKind == JsonValueKind.Number &&
                    d.TryGetInt32(out var delta) && delta is >= -100 and <= 100 => new(name, delta),
                "play_pause" or "next" or "previous" or "mute" or "ping" => new(name),
                _ => null
            };
        }
        catch (JsonException) { return null; }
        catch (InvalidOperationException) { return null; }
    }
}
