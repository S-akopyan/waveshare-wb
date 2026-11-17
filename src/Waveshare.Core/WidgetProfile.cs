using System.Security.Cryptography;
using System.Text;
using System.Text.Encodings.Web;
using System.Text.Json;

namespace Waveshare.Core;

public sealed record WidgetCard(string Id, string Parent = "", string Kind = "media", string Name = "Мультимедиа",
    string Icon = "music", string Device = "", string Control = "", double Min = 0, double Max = 100,
    double Step = 1, string Unit = "%");

public sealed record BrokerConfiguration(string Host, int Port = 1883, string Username = "", string Password = "")
{
    public void Validate()
    {
        if (Host is null || Host.Length > 253 || Host.Any(c => char.IsControl(c) || char.IsWhiteSpace(c) || c is '/' or '\\' or '#' or '+' or '?' or '@'))
            throw new InvalidDataException("Broker host must be a hostname or IP address of at most 253 characters, without a scheme or path.");
        if (Port is < 1 or > 65535) throw new InvalidDataException("Broker port must be between 1 and 65535.");
        WidgetProfile.CheckText(Username, 0, 128, "Broker username");
        WidgetProfile.CheckText(Password, 0, 128, "Broker password", allowControls: true);
        if (Password.Contains('\0')) throw new InvalidDataException("Broker password must not contain NUL characters.");
    }

    // Avoid record-generated ToString leaking a secret into diagnostics.
    public override string ToString() => $"BrokerConfiguration {{ Host = {Host}, Port = {Port}, Password = [redacted] }}";
}

public sealed record WidgetProfileEnvelope(WidgetProfile Profile, BrokerConfiguration Broker)
{
    public override string ToString() => $"WidgetProfileEnvelope {{ Room = {Profile.Room}, Broker = [redacted] }}";
}

public sealed record WidgetProfile(string Room, string Start, IReadOnlyList<WidgetCard> Cards, int V = 1)
{
    public const int MaxEnvelopeBytes = 12288;
    public const int MaxCards = 48;
    public const int MaxDepth = 6;
    private static readonly UTF8Encoding StrictUtf8 = new(false, true);
    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
        MaxDepth = 16
    };

    public static WidgetProfile Default() => new("Комната", "media", [
        new("media"),
        new("lighting", Kind: "group", Name: "Освещение", Icon: "light"),
        new("climate", Kind: "group", Name: "Климат", Icon: "thermometer")
    ]);

    public void Validate()
    {
        if (V != 1) throw new InvalidDataException("Profile version must be 1.");
        CheckText(Room, 1, 48, "Room");
        if (Cards is null || Cards.Count is < 1 or > MaxCards) throw new InvalidDataException("Profile must contain between 1 and 48 cards.");
        var byId = new Dictionary<string, WidgetCard>(StringComparer.Ordinal);
        foreach (var card in Cards)
        {
            if (card is null) throw new InvalidDataException("Cards cannot contain null entries.");
            if (!IsIdentifier(card.Id)) throw new InvalidDataException("Card id must contain 1–24 ASCII letters, digits, underscores or hyphens.");
            if (!byId.TryAdd(card.Id, card)) throw new InvalidDataException($"Duplicate card id '{card.Id}'.");
            if (card.Parent is null || (card.Parent.Length != 0 && !IsIdentifier(card.Parent))) throw new InvalidDataException($"Card '{card.Id}' has an invalid parent id.");
            if (card.Kind is not ("group" or "media" or "light" or "climate" or "scenario")) throw new InvalidDataException($"Card '{card.Id}' has an unsupported kind.");
            CheckText(card.Name, 1, 48, $"Card '{card.Id}' name");
            if (!IsIdentifier(card.Icon)) throw new InvalidDataException($"Card '{card.Id}' icon must be a local icon identifier (1–24 ASCII letters, digits, underscores or hyphens).");
            CheckText(card.Unit, 0, 48, $"Card '{card.Id}' unit");
            CheckBinding(card.Device, $"Card '{card.Id}' device");
            CheckBinding(card.Control, $"Card '{card.Id}' control");
            if (string.IsNullOrEmpty(card.Device) != string.IsNullOrEmpty(card.Control)) throw new InvalidDataException($"Card '{card.Id}' requires both device and control, or neither.");
            if (!double.IsFinite(card.Min) || !double.IsFinite(card.Max) || !double.IsFinite(card.Step) ||
                !double.IsFinite(card.Max - card.Min) ||
                card.Min >= card.Max || card.Step <= 0 || card.Step > card.Max - card.Min)
                throw new InvalidDataException($"Card '{card.Id}' needs finite min < max and a positive step no larger than the range.");
        }
        if (Start is null || !byId.ContainsKey(Start)) throw new InvalidDataException("Startup card must reference an existing card.");
        foreach (var card in Cards)
        {
            var visited = new HashSet<string>(StringComparer.Ordinal) { card.Id };
            var current = card;
            var depth = 1;
            while (current.Parent.Length != 0)
            {
                if (!byId.TryGetValue(current.Parent, out var parent)) throw new InvalidDataException($"Card '{current.Id}' references a missing parent.");
                if (parent.Kind != "group") throw new InvalidDataException($"Parent of card '{current.Id}' must be a group.");
                if (!visited.Add(parent.Id)) throw new InvalidDataException($"Card '{card.Id}' belongs to a parent cycle.");
                if (++depth > MaxDepth) throw new InvalidDataException("Card nesting must not exceed 6 levels, counting the root card.");
                current = parent;
            }
        }
        EnsureSize(SerializeUnchecked(new("")));
    }

    public byte[] SerializeEnvelope(BrokerConfiguration broker)
    {
        Validate();
        if (broker is null) throw new InvalidDataException("Broker configuration is required.");
        broker.Validate();
        var bytes = SerializeUnchecked(broker);
        EnsureSize(bytes);
        return bytes;
    }

    private byte[] SerializeUnchecked(BrokerConfiguration broker) =>
        JsonSerializer.SerializeToUtf8Bytes(new { V, Room, Start, Cards, Broker = broker }, JsonOptions);

    public static WidgetProfileEnvelope DeserializeEnvelope(byte[] bytes)
    {
        if (bytes is null) throw new InvalidDataException("Profile payload is required.");
        EnsureSize(bytes);
        try
        {
            // Strict decoding prevents malformed UTF8 from silently changing identifiers or secrets.
            StrictUtf8.GetCharCount(bytes);
            using var doc = JsonDocument.Parse(bytes, new JsonDocumentOptions { MaxDepth = 16 });
            var root = doc.RootElement;
            if (root.ValueKind != JsonValueKind.Object) throw new InvalidDataException("Profile envelope must be a JSON object.");
            RequireUniqueProperties(root);
            foreach (var key in new[] { "v", "room", "start", "cards", "broker" })
                if (!root.TryGetProperty(key, out _)) throw new InvalidDataException($"Profile envelope is missing '{key}'.");
            var profile = new WidgetProfile(root.GetProperty("room").GetString()!, root.GetProperty("start").GetString()!,
                root.GetProperty("cards").Deserialize<WidgetCard[]>(JsonOptions)!, root.GetProperty("v").GetInt32());
            var broker = root.GetProperty("broker").Deserialize<BrokerConfiguration>(JsonOptions)
                ?? throw new InvalidDataException("Broker configuration is required.");
            profile.Validate();
            broker.Validate();
            return new(profile, broker);
        }
        catch (Exception ex) when (ex is JsonException or InvalidOperationException or DecoderFallbackException or FormatException or OverflowException or ArgumentException)
        {
            throw new InvalidDataException("Profile envelope has malformed JSON or invalid field types.");
        }
    }

    public static string Hash16(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes))[..16].ToLowerInvariant();

    private static void EnsureSize(byte[] bytes)
    {
        if (bytes.Length > MaxEnvelopeBytes) throw new InvalidDataException("Profile envelope exceeds the 12288-byte UTF8 limit.");
    }

    private static bool IsIdentifier(string? value) => value is { Length: >= 1 and <= 24 } &&
        value.All(c => c is >= 'a' and <= 'z' or >= 'A' and <= 'Z' or >= '0' and <= '9' or '_' or '-');

    internal static void CheckText(string? value, int min, int max, string field, bool allowControls = false)
    {
        if (value is null) throw new InvalidDataException($"{field} is required.");
        int length;
        try { length = StrictUtf8.GetByteCount(value); }
        catch (EncoderFallbackException) { throw new InvalidDataException($"{field} must contain valid Unicode."); }
        if (length < min || length > max || (!allowControls && value.Any(char.IsControl)))
            throw new InvalidDataException($"{field} must contain {min}–{max} UTF8 bytes{(allowControls ? "." : " without control characters.")}");
    }

    private static void CheckBinding(string? value, string field)
    {
        CheckText(value, 0, 96, field);
        if (value!.IndexOfAny(['/', '+', '#']) >= 0) throw new InvalidDataException($"{field} must not contain MQTT path separators or wildcards.");
    }

    private static void RequireUniqueProperties(JsonElement element)
    {
        if (element.ValueKind == JsonValueKind.Object)
        {
            var names = new HashSet<string>(StringComparer.Ordinal);
            foreach (var property in element.EnumerateObject())
            {
                if (!names.Add(property.Name)) throw new InvalidDataException("Profile JSON contains a duplicate property.");
                RequireUniqueProperties(property.Value);
            }
        }
        else if (element.ValueKind == JsonValueKind.Array)
            foreach (var item in element.EnumerateArray()) RequireUniqueProperties(item);
    }
}
