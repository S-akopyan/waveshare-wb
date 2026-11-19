using System.Security.Cryptography;
using System.Text;
using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.Json.Serialization.Metadata;

namespace Waveshare.Core;

public sealed record WidgetCard(string Id, string Parent = "", string Kind = "media", string Name = "Мультимедиа",
    string Icon = "music", string Device = "", string Control = "", double Min = 0, double Max = 100,
    double Step = 1, string Unit = "%", string Color = "", WidgetMqttBinding? Mqtt = null, double? StepPercent = null, string? OffColor = null, string? OffIcon = null, string? ArtData = null, string? OffArtData = null, string? MediaTap = null, string? MediaHold = null, AliceBinding? Alice = null, bool? DemoInitialOn = null, WidgetSensor? Sensor = null, int? DemoBrightness = null, DemoThermostat? Thermostat = null);

public sealed record DemoThermostat(double Current, double Target);

public sealed record WidgetSensor(int Decimals = 1, string? DemoValue = null, bool? Scale = null);

public sealed record AliceProperty(string Type, string Instance, string Unit = "");

public sealed record AliceTapCommand(string Type, string Instance, JsonElement Value)
{
    public bool IsValid()
    {
        if (!AliceBinding.IsIdentifier(Instance, 32)) return false;
        return Type switch
        {
            "on_off" => Instance == "on" && IsBoolean(Value),
            "toggle" => IsBoolean(Value),
            "mode" => IsIdentifierValue(Value),
            "range" => Value.ValueKind == JsonValueKind.Number && Value.TryGetDouble(out var number) && double.IsFinite(number),
            "color_setting" => Instance switch
            {
                "scene" => IsIdentifierValue(Value),
                "rgb" => IsInteger(Value, 0, 0xFFFFFF),
                "temperature_k" => IsInteger(Value, 1, int.MaxValue),
                "hsv" => Value.ValueKind == JsonValueKind.Object && Value.EnumerateObject().Count() == 3 &&
                    Component("h", 360) && Component("s", 100) && Component("v", 100),
                _ => false
            },
            _ => false
        };
    }

    private bool Component(string name, int maximum) =>
        Value.TryGetProperty(name, out var component) && IsInteger(component, 0, maximum);
    private static bool IsBoolean(JsonElement value) => value.ValueKind is JsonValueKind.True or JsonValueKind.False;
    private static bool IsIdentifierValue(JsonElement value) =>
        value.ValueKind == JsonValueKind.String && AliceBinding.IsIdentifier(value.GetString());
    private static bool IsInteger(JsonElement value, int min, int max) =>
        value.ValueKind == JsonValueKind.Number && value.TryGetInt32(out var n) && n >= min && n <= max;
}

public sealed record AliceBinding(string DeviceId, string? Range = null, bool Toggle = false, string? HoldScenario = null, bool? Relative = null, bool? PowerButton = null,
    AliceTapCommand? TapCommand = null, AliceProperty? Property = null, bool? StatusOnly = null)
{
    public static bool IsIdentifier(string? value, int max = 64) => value is { Length: > 0 } && value.Length <= max &&
        value.All(c => char.IsAsciiLetterOrDigit(c) || c is '-' or '_');
}

public sealed record WidgetMqttBinding(string? RangeState = null, string? RangeCommand = null,
    string? TapMode = null, string? TapState = null, string? OnTopic = null, string? OffTopic = null,
    string? OnPayload = null, string? OffPayload = null, double? Quantum = null,
    string? OnState = null, string? OffState = null, string? HoldTopic = null, string? HoldPayload = null, string? ControlType = null, bool? CommandState = null);

public sealed record BrokerConfiguration(string Host, int Port = 1883, string Username = "", string Password = "", string? AliceCredential = null)
{
    public void Validate()
    {
        if (AliceCredential is { } credential && (credential.Length is < 58 or > 1080 || credential.Length % 2 != 0 || !credential.All(Uri.IsHexDigit)))
            throw new InvalidDataException("Некорректные зашифрованные данные Алисы.");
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

public sealed record WidgetProfile(string Room, string Start, IReadOnlyList<WidgetCard> Cards, int V = 1,
    double? EncoderStepPercent = null, int? OverviewTextSize = null)
{
    public const int MaxEnvelopeBytes = 128 * 1024;
    public const int MaxCards = 100;
    public const int MaxDepth = 6;
    private static readonly UTF8Encoding StrictUtf8 = new(false, true);
    private static readonly JsonSerializerOptions JsonOptions = CreateJsonOptions();
    private static JsonSerializerOptions CreateJsonOptions()
    {
        var resolver = new DefaultJsonTypeInfoResolver();
        resolver.Modifiers.Add(type =>
        {
            if (type.Type == typeof(WidgetCard))
                type.Properties.First(property => property.Name == "color").ShouldSerialize = (_, value) => value is string { Length: > 0 };
        });
        return new()
        {
        TypeInfoResolver = resolver,
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
            DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull,
        Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
        MaxDepth = 16
        };
    }

    public static WidgetProfile Default() => new("Комната", "media", [
        new("media"),
        new("lighting", Kind: "group", Name: "Освещение", Icon: "light"),
        new("climate", Kind: "group", Name: "Климат", Icon: "thermometer")
    ]);

    public void Validate()
    {
        if (V != 1) throw new InvalidDataException("Profile version must be 1.");
        CheckText(Room, 1, 48, "Room");
        CheckPercent(EncoderStepPercent);
        if (OverviewTextSize is not (null or 16 or 18 or 22))
            throw new InvalidDataException("Допустимые размеры подписей: 16, 18 или 22.");
        if (Cards is null || Cards.Count is < 1 or > MaxCards) throw new InvalidDataException($"Profile must contain between 1 and {MaxCards} cards.");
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
            if (card.Icon.StartsWith("i-", StringComparison.Ordinal) && !WidgetIconCatalog.Contains(card.Icon)) throw new InvalidDataException($"Card '{card.Id}' uses an unknown local icon.");
            if (card.Color is null || (card.Color.Length != 0 && (card.Color.Length != 7 || card.Color[0] != '#' || !card.Color.AsSpan(1).ToArray().All(Uri.IsHexDigit))))
                throw new InvalidDataException($"Card '{card.Id}' color must be empty or #RRGGBB.");
            if (card.OffIcon is not null && !WidgetIconCatalog.Contains(card.OffIcon)) throw new InvalidDataException("Неизвестный значок выключенного устройства.");
            foreach (var art in new[]{card.ArtData,card.OffArtData})
                if (art != null && (art.Length > 327 || art.Split('.') is var lines && (lines.Length > 8 || lines.Any(line => line.Length is < 4 or > 40 || line.Length % 2 != 0 || line.Any(c => c is < 'A' or > 'q')))))
                    throw new InvalidDataException("Неверный формат пользовательского значка.");
            if (card.OffColor is { } off && (off.Length != 7 || off[0] != '#' || !off.Skip(1).All(Uri.IsHexDigit)))
                throw new InvalidDataException("Цвет выключенного устройства должен быть в формате #RRGGBB.");
            foreach (var action in new[]{card.MediaTap,card.MediaHold})
                if (action is not (null or "play_pause" or "mute" or "previous" or "next" or "none"))
                    throw new InvalidDataException("Неизвестное действие мультимедиа.");
            CheckText(card.Unit, 0, 48, $"Card '{card.Id}' unit");
            CheckBinding(card.Device, $"Card '{card.Id}' device");
            CheckBinding(card.Control, $"Card '{card.Id}' control");
            if (string.IsNullOrEmpty(card.Device) != string.IsNullOrEmpty(card.Control)) throw new InvalidDataException($"Card '{card.Id}' requires both device and control, or neither.");
            if (!double.IsFinite(card.Min) || !double.IsFinite(card.Max) || !double.IsFinite(card.Step) ||
                !double.IsFinite(card.Max - card.Min) ||
                card.Min >= card.Max || card.Step <= 0 ||
                (card.Mqtt is null && card.Step > card.Max - card.Min))
                throw new InvalidDataException($"Card '{card.Id}' needs finite min < max and a positive step no larger than the range.");
            CheckPercent(card.StepPercent);
            if ((card.DemoInitialOn.HasValue || card.DemoBrightness.HasValue) && (card.Kind != "light" || card.Mqtt != null || card.Alice != null ||
                card.Device.Length != 0 || card.Control.Length != 0))
                throw new InvalidDataException("Демонстрационная карточка должна иметь локальное управление.");
            if (card.DemoBrightness is { } brightness && (brightness is < 0 or > 100 || card.DemoInitialOn.HasValue ||
                card.Min != 0 || card.Max != 100))
                throw new InvalidDataException("Начальная яркость демо-светильника должна быть от 0 до 100 %.");
            if (card.Thermostat is { } thermostat && (card.Kind != "climate" || card.Sensor != null ||
                card.DemoInitialOn.HasValue || card.DemoBrightness.HasValue || card.Alice != null || card.Mqtt != null ||
                card.Device.Length != 0 || card.Control.Length != 0 || card.Min != 10 || card.Max != 35 || card.Step != 0.5 ||
                !double.IsFinite(thermostat.Current) || thermostat.Current is < -80 or > 80 ||
                !double.IsFinite(thermostat.Target) || thermostat.Target is < 10 or > 35 || thermostat.Target * 2 % 1 != 0))
                throw new InvalidDataException("Проверьте показания демо-термостата. Цель задаётся от 10 до 35 °C с шагом 0,5 °C.");
            if (card.Alice is { } alice)
            {
                if (card.Kind != "light" || card.Mqtt != null || card.Device.Length != 0 || card.Control.Length != 0)
                    throw new InvalidDataException("Привязка Алисы доступна для карточки устройства без MQTT.");
                if (!AliceBinding.IsIdentifier(alice.DeviceId) || alice.Range != null && !AliceBinding.IsIdentifier(alice.Range, 32) ||
                    alice.HoldScenario != null && !AliceBinding.IsIdentifier(alice.HoldScenario))
                    throw new InvalidDataException("Некорректный идентификатор устройства, регулятора или сценария Алисы.");
                if ((alice.Relative == true && alice.Range == null) || (alice.PowerButton == true && !alice.Toggle))
                    throw new InvalidDataException("Проверьте параметры управления без обратной связи.");
                if (alice.TapCommand is { } command && (alice.Toggle || !command.IsValid()))
                    throw new InvalidDataException("Проверьте команду Яндекса для касания и её значение.");
                if (alice.Property is { } sensor)
                {
                    if (sensor.Type is not ("float" or "event") ||
                        !(AliceBinding.IsIdentifier(sensor.Instance, 32) || sensor.Instance == "pm2.5_density"))
                        throw new InvalidDataException("Проверьте выбранное свойство устройства Яндекса.");
                    CheckText(sensor.Unit, 0, 16, "Единица измерения");
                }
                if (alice.Range == null && !alice.Toggle && alice.HoldScenario == null && alice.TapCommand == null && alice.Property == null && alice.StatusOnly != true)
                    throw new InvalidDataException("Выберите действие для карточки Алисы.");
            }
            if (card.Sensor is { } readout)
            {
                CheckText(readout.DemoValue ?? "", 0, 64, "Демонстрационное показание");
                var validSource = card.Alice is { } source
                    ? (source.Property != null || source.StatusOnly == true) && source.Range == null &&
                      !source.Toggle && source.TapCommand == null && source.HoldScenario == null && readout.DemoValue == null
                    : card.Mqtt is { } channel
                        ? !string.IsNullOrWhiteSpace(channel.RangeState) && string.IsNullOrEmpty(channel.RangeCommand) &&
                          channel.ControlType != "switch" && channel.TapMode is null or "none" &&
                          string.IsNullOrEmpty(channel.HoldTopic) && readout.DemoValue == null
                        : !string.IsNullOrWhiteSpace(readout.DemoValue);
                if (card.Kind != "light" || card.Device.Length != 0 || card.Control.Length != 0 ||
                    card.DemoInitialOn.HasValue || card.DemoBrightness.HasValue || readout.Decimals is < 0 or > 3 || !validSource)
                    throw new InvalidDataException($"«{card.Name}» — проверьте источник показания датчика.");
                if (readout.Scale == true && card.Alice is { } sensorAlice && sensorAlice.Property?.Type != "float")
                    throw new InvalidDataException($"«{card.Name}» — шкала доступна для числового свойства.");
            }
            if (card.Mqtt is { } mqtt) CheckMqtt(card, mqtt);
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
        JsonSerializer.SerializeToUtf8Bytes(new { V, Room, Start, Cards, Broker = broker, EncoderStepPercent, OverviewTextSize }, JsonOptions);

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
                root.GetProperty("cards").Deserialize<WidgetCard[]>(JsonOptions)!, root.GetProperty("v").GetInt32(),
                root.TryGetProperty("encoderStepPercent", out var step) ? step.GetDouble() : null,
                root.TryGetProperty("overviewTextSize", out var textSize) ? textSize.GetInt32() : null);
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
        if (bytes.Length > MaxEnvelopeBytes) throw new InvalidDataException($"Profile envelope exceeds the {MaxEnvelopeBytes / 1024} KiB UTF8 limit.");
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

    private static void CheckPercent(double? value)
    {
        if (value is double percent && (!double.IsFinite(percent) || percent < 0.01 || percent > 100))
            throw new InvalidDataException("Шаг энкодера должен быть от 0,01 до 100 % диапазона.");
    }

    private static void CheckMqtt(WidgetCard card, WidgetMqttBinding mqtt)
    {
        if (card.Kind is "media" or "group") throw new InvalidDataException("Эта карточка не поддерживает привязку MQTT.");
        foreach (var topic in new[] { mqtt.RangeState, mqtt.RangeCommand, mqtt.TapState, mqtt.OnTopic, mqtt.OffTopic, mqtt.HoldTopic })
        {
            CheckText(topic ?? "", 0, 240, "Топик MQTT");
            if (topic?.IndexOfAny(['+', '#']) >= 0) throw new InvalidDataException("В топике MQTT нельзя использовать + или #.");
        }
        foreach (var payload in new[] { mqtt.OnPayload, mqtt.OffPayload, mqtt.OnState, mqtt.OffState, mqtt.HoldPayload })
        {
            CheckText(payload ?? "", 0, 256, "Сообщение MQTT", allowControls: true);
            if (payload?.Contains('\0') == true) throw new InvalidDataException("Сообщение MQTT содержит нулевой символ.");
        }
        if (mqtt.ControlType is not (null or "range" or "switch"))
            throw new InvalidDataException("Неизвестный тип управления.");
        if (mqtt.ControlType == "switch" && mqtt.TapMode == "range")
            throw new InvalidDataException("Для команды числового канала включите регулятор.");
        if (mqtt.ControlType != "switch" && !string.IsNullOrEmpty(mqtt.RangeCommand) && string.IsNullOrEmpty(mqtt.RangeState))
            throw new InvalidDataException("Для изменения числового значения укажите топик состояния.");
        if (mqtt.TapMode is not (null or "none" or "toggle" or "action" or "range"))
            throw new InvalidDataException("Неизвестное действие касания.");
        if ((mqtt.TapMode is "action" or "toggle") && string.IsNullOrEmpty(mqtt.OnTopic))
            throw new InvalidDataException("Укажите топик команды касания.");
        if (mqtt.TapMode == "toggle" && mqtt.CommandState != true && string.IsNullOrWhiteSpace(mqtt.TapState))
            throw new InvalidDataException($"«{card.Name}» — заполните поле «Топик состояния Вкл / Выкл».");
        if (mqtt.TapMode == "toggle" && mqtt.CommandState != true && (mqtt.OnState ?? "1") == (mqtt.OffState ?? "0"))
            throw new InvalidDataException("Значения включения и выключения должны отличаться.");
        if (mqtt.HoldPayload != null && string.IsNullOrEmpty(mqtt.HoldTopic)) throw new InvalidDataException("Укажите топик команды удержания.");
        if (mqtt.Quantum is double quantum && (!double.IsFinite(quantum) || quantum < 0 || quantum > card.Max - card.Min))
            throw new InvalidDataException("Проверьте точность числового канала.");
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
