using System.Diagnostics;
using System.Net;
using System.Net.Http.Headers;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Waveshare.Core;

namespace Waveshare.Companion;

internal sealed record AliceRange(string Instance, double Min, double Max, double Step, string Unit, bool Relative = false);
internal sealed record AliceCatalogCommand(string Type, string Instance, string Label, JsonElement Value, double? Min = null, double? Max = null, double? Step = null);
internal sealed record AliceCatalogProperty(string Type, string Instance, string Label, string Unit);
internal sealed record AliceDevice(string Id, string Name, string Room, bool Toggle, List<AliceRange> Ranges, bool PowerButton = false)
{
    public string Type { get; init; } = "";
    public string RoomId { get; init; } = "";
    public string HouseholdId { get; init; } = "";
    public List<AliceCatalogCommand> Commands { get; } = [];
    public List<AliceCatalogProperty> Properties { get; } = [];
    public List<string> Unsupported { get; } = [];
}
internal sealed record AliceScenario(string Id, string Name);
internal sealed record AliceHousehold(string Id, string Name);
internal sealed record AliceRoom(string Id, string Name, string HouseholdId);
internal sealed record AliceCatalog(List<AliceDevice> Devices, List<AliceScenario> Scenarios)
{
    internal static AliceCatalog Empty => new([], []);
    public List<AliceRoom> Rooms { get; } = [];
    public List<AliceHousehold> Households { get; } = [];
}

internal static class AliceService
{
    private static readonly HttpClient Client = new(new HttpClientHandler { AllowAutoRedirect = false })
        { Timeout = TimeSpan.FromSeconds(20), MaxResponseContentBufferSize = 8 * 1024 * 1024 };

    internal static async Task<string> LoginAsync(IWin32Window owner, string clientId)
    {
        const string redirect = "https://oauth.yandex.ru/verification_code";
        var verifier = Convert.ToHexStringLower(RandomNumberGenerator.GetBytes(32));
        var challenge = Convert.ToBase64String(SHA256.HashData(Encoding.ASCII.GetBytes(verifier)))
            .TrimEnd('=').Replace('+', '-').Replace('/', '_');
        var url = $"https://oauth.yandex.ru/authorize?response_type=code&client_id={clientId}&redirect_uri={Uri.EscapeDataString(redirect)}" +
            $"&scope=iot%3Aview%20iot%3Acontrol&force_confirm=yes&code_challenge_method=S256&code_challenge={challenge}";
        Process.Start(new ProcessStartInfo(url) { UseShellExecute = true });
        using var prompt = new Form { Text = "Подключение Яндекс ID", StartPosition = FormStartPosition.CenterParent,
            ClientSize = new Size(420, 125), FormBorderStyle = FormBorderStyle.FixedDialog, MinimizeBox = false, MaximizeBox = false };
        var label = new Label { Text = "Разрешите доступ в браузере и введите код от Яндекса.", AutoSize = true, Location = new Point(12, 14) };
        var input = new TextBox { Width = 396, Location = new Point(12, 43), UseSystemPasswordChar = true };
        var ok = new Button { Text = "Подключить", DialogResult = DialogResult.OK, Location = new Point(182, 84), Width = 115 };
        var cancel = new Button { Text = "Отмена", DialogResult = DialogResult.Cancel, Location = new Point(307, 84), Width = 101 };
        prompt.Controls.AddRange([label, input, ok, cancel]); prompt.AcceptButton = ok; prompt.CancelButton = cancel;
        if (prompt.ShowDialog(owner) != DialogResult.OK) throw new IOException("Вход в Яндекс отменён.");
        var code = input.Text.Trim();
        if (code.Length == 0) throw new IOException("Вставьте код подтверждения из браузера целиком.");
        using var content = new FormUrlEncodedContent(new Dictionary<string, string> {
            ["grant_type"] = "authorization_code", ["client_id"] = clientId, ["code"] = code, ["code_verifier"] = verifier });
        using var response = await Client.PostAsync("https://oauth.yandex.ru/token", content);
        if (!response.IsSuccessStatusCode) throw new IOException("Яндекс отклонил вход. Проверьте Client ID, настройки приложения и срок действия кода.");
        using var json = JsonDocument.Parse(await response.Content.ReadAsByteArrayAsync());
        if (json.RootElement.TryGetProperty("scope", out var scope))
        {
            var granted = (scope.GetString() ?? "").Split(' ');
            if (!granted.Contains("iot:view") || !granted.Contains("iot:control"))
                throw new IOException("Яндекс не предоставил права просмотра и управления устройствами. Проверьте настройки OAuth-приложения.");
        }
        return Field(json.RootElement, "access_token");
    }

    internal static async Task<AliceCatalog> CatalogAsync(string token)
    {
        using var request = new HttpRequestMessage(HttpMethod.Get, "https://api.iot.yandex.net/v1.0/user/info");
        request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", token);
        using var response = await Client.SendAsync(request);
        if (response.StatusCode is HttpStatusCode.Unauthorized or HttpStatusCode.Forbidden)
            throw new IOException("Яндекс отклонил доступ. Выполните вход заново и проверьте права приложения.");
        if (!response.IsSuccessStatusCode) throw new IOException($"Не удалось получить устройства Яндекса (HTTP {(int)response.StatusCode}).");
        using var doc = JsonDocument.Parse(await response.Content.ReadAsByteArrayAsync());
        return ReadCatalog(doc.RootElement);
    }

    internal static AliceCatalog ReadCatalog(JsonElement root)
    {
        if (Field(root, "status") != "ok") throw new IOException("Яндекс не вернул каталог умного дома.");
        var catalog = AliceCatalog.Empty;
        var households = new HashSet<string>();
        foreach (var household in Items(root, "households"))
        {
            var id = Field(household, "id");
            if (id.Length > 0 && households.Add(id)) catalog.Households.Add(new(id, Field(household, "name")));
        }
        var rooms = new Dictionary<string, AliceRoom>();
        var roomByDevice = new Dictionary<string, string>();
        foreach (var room in Items(root, "rooms"))
        {
            var id = Field(room, "id");
            var entry = new AliceRoom(id, Field(room, "name"), Field(room, "household_id"));
            if (id.Length == 0 || !rooms.TryAdd(id, entry)) continue;
            catalog.Rooms.Add(entry);
            foreach (var member in Items(room, "devices"))
                if (member.ValueKind == JsonValueKind.String && member.GetString() is { Length: > 0 } deviceId)
                    roomByDevice.TryAdd(deviceId, id);
        }
        foreach (var device in Items(root, "devices"))
        {
            var id = Field(device, "id");
            if (!AliceBinding.IsIdentifier(id)) continue;
            var capabilities = Items(device, "capabilities").ToList();
            var power = capabilities.FirstOrDefault(c => Field(c, "type") == "devices.capabilities.on_off");
            var readablePower = power.ValueKind == JsonValueKind.Object && Readable(power);
            var powerButton = power.ValueKind == JsonValueKind.Object && !readablePower &&
                Child(Child(power, "parameters"), "split").ValueKind != JsonValueKind.True;
            var roomId = Field(device, "room");
            if (roomId.Length == 0) roomId = roomByDevice.GetValueOrDefault(id, "");
            var room = rooms.GetValueOrDefault(roomId);
            var householdId = Field(device, "household_id");
            var entry = new AliceDevice(id, Field(device, "name"), room?.Name ?? "", readablePower || powerButton, [], powerButton)
            {
                Type = Field(device, "type"), RoomId = roomId,
                HouseholdId = householdId.Length > 0 ? householdId : room?.HouseholdId ?? ""
            };
            foreach (var cap in capabilities) ReadCapability(entry, cap);
            foreach (var property in Items(device, "properties")) ReadProperty(entry, property);
            catalog.Devices.Add(entry);
        }
        foreach (var scenario in Items(root, "scenarios"))
            if (AliceBinding.IsIdentifier(Field(scenario, "id")) && scenario.TryGetProperty("is_active", out var active) && active.ValueKind == JsonValueKind.True)
                catalog.Scenarios.Add(new(Field(scenario, "id"), Field(scenario, "name")));
        return catalog;
    }

    private static void ReadCapability(AliceDevice device, JsonElement cap)
    {
        var fullType = Field(cap, "type");
        var parameters = Child(cap, "parameters");
        var instance = Field(parameters, "instance");
        var validInstance = AliceBinding.IsIdentifier(instance, 32);
        switch (fullType)
        {
            case "devices.capabilities.on_off":
                if (device.PowerButton) AddCommand(device, "on_off", "on", "Кнопка питания", true);
                else
                {
                    AddCommand(device, "on_off", "on", "Включить питание", true);
                    AddCommand(device, "on_off", "on", "Выключить питание", false);
                }
                return;
            case "devices.capabilities.toggle" when validInstance:
                AddCommand(device, "toggle", instance, $"{Label(instance)} · включить", true);
                AddCommand(device, "toggle", instance, $"{Label(instance)} · выключить", false);
                return;
            case "devices.capabilities.mode" when validInstance:
                var modes = Items(parameters, "modes").Select(m => Field(m, "value")).Where(m => AliceBinding.IsIdentifier(m)).Distinct().ToList();
                foreach (var mode in modes) AddCommand(device, "mode", instance, $"{Label(instance)} · {Label(mode)}", mode);
                if (modes.Count > 0) return;
                break;
            case "devices.capabilities.range" when validInstance:
                if (ReadRange(device, cap, parameters, instance)) return;
                break;
            case "devices.capabilities.color_setting":
                var before = device.Commands.Count;
                ReadColors(device, parameters);
                if (device.Commands.Count > before) return;
                break;
        }
        Unsupported(device, fullType, instance);
    }

    private static bool ReadRange(AliceDevice device, JsonElement cap, JsonElement parameters, string instance)
    {
        var relative = Child(parameters, "random_access").ValueKind == JsonValueKind.False;
        var bounds = Child(parameters, "range");
        var percent = instance is "brightness" or "humidity" or "open" || Field(parameters, "unit") == "unit.percent";
        var unit = Unit(Field(parameters, "unit"));
        if (unit == "" && percent) unit = "%";
        var step = Child(bounds, "precision").ValueKind == JsonValueKind.Undefined ? 1 :
            Number(bounds, "precision", out var precision) ? precision : double.NaN;
        if (!double.IsFinite(step) || step <= 0) return false;
        var hasMin = Number(bounds, "min", out var min);
        var hasMax = Number(bounds, "max", out var max);
        if (!hasMin && Child(bounds, "min").ValueKind != JsonValueKind.Undefined ||
            !hasMax && Child(bounds, "max").ValueKind != JsonValueKind.Undefined) return false;
        if (!hasMin || !hasMax)
        {
            if (!percent && !relative)
            {
                // Channel and volume may support direct entry without declaring a physical range.
                var initial = hasMin ? min : instance == "channel" ? 1 : 0;
                if (hasMax && initial > max) initial = max;
                AddCommand(device, "range", instance, Label(instance), initial,
                    hasMin ? min : null, hasMax ? max : null, step);
                return true;
            }
            if (!hasMin) min = hasMax && !percent ? max - step * 100 : 0;
            if (!hasMax) max = percent ? 100 : min + step * 100;
        }
        if (!double.IsFinite(max - min) || max <= min || step > max - min) return false;
        if (relative || Readable(cap)) device.Ranges.Add(new(instance, min, max, step, unit, relative));
        else
        {
            AddCommand(device, "range", instance, $"{Label(instance)} · {min} {unit}".TrimEnd(), min, min, max, step);
            var last = min + Math.Floor((max - min) / step + 1e-10) * step;
            if (double.IsFinite(last) && last > min)
            {
                last = Math.Min(max, last);
                AddCommand(device, "range", instance, $"{Label(instance)} · {last} {unit}".TrimEnd(), last, min, max, step);
            }
        }
        return true;
    }

    private static void ReadColors(AliceDevice device, JsonElement parameters)
    {
        var model = Field(parameters, "color_model");
        if (model is "rgb" or "hsv")
        {
            (string Name, int Rgb, int Hue, int Saturation)[] palette = [
                ("Белый", 0xffffff, 0, 0), ("Красный", 0xff0000, 0, 100), ("Жёлтый", 0xffff00, 60, 100),
                ("Зелёный", 0x00ff00, 120, 100), ("Голубой", 0x00ffff, 180, 100),
                ("Синий", 0x0000ff, 240, 100), ("Пурпурный", 0xff00ff, 300, 100)];
            foreach (var color in palette)
                AddCommand(device, "color_setting", model, color.Name,
                    model == "rgb" ? color.Rgb : new { h = color.Hue, s = color.Saturation, v = 100 });
        }
        else if (model != "") Unsupported(device, "color_model", model);

        var temperature = Child(parameters, "temperature_k");
        if (temperature.ValueKind == JsonValueKind.Object)
        {
            var minField = Child(temperature, "min");
            var maxField = Child(temperature, "max");
            int min = 1, max = int.MaxValue;
            if ((minField.ValueKind == JsonValueKind.Undefined || minField.ValueKind == JsonValueKind.Number && minField.TryGetInt32(out min)) &&
                (maxField.ValueKind == JsonValueKind.Undefined || maxField.ValueKind == JsonValueKind.Number && maxField.TryGetInt32(out max)) &&
                min > 0 && min <= max)
            {
                int[] presets = [1500, 2700, 3400, 4500, 5600, 6500, 7500, 9000];
                var values = new SortedSet<int>(presets.Where(k => k >= min && k <= max));
                if (minField.ValueKind == JsonValueKind.Number) values.Add(min);
                if (maxField.ValueKind == JsonValueKind.Number) values.Add(max);
                foreach (var k in values) AddCommand(device, "color_setting", "temperature_k", $"{k} K", k, min, max, 1);
            }
            else Unsupported(device, "color_setting", "temperature_k");
        }
        foreach (var scene in Items(Child(parameters, "color_scene"), "scenes").Select(s => Field(s, "id")).Distinct())
            if (AliceBinding.IsIdentifier(scene)) AddCommand(device, "color_setting", "scene", $"Сцена · {Label(scene)}", scene);
    }

    private static void ReadProperty(AliceDevice device, JsonElement property)
    {
        var fullType = Field(property, "type");
        var parameters = Child(property, "parameters");
        var instance = Field(parameters, "instance");
        if (instance == "") instance = Field(Child(property, "state"), "instance");
        if ((fullType is "devices.properties.float" or "devices.properties.event") && (AliceBinding.IsIdentifier(instance, 32) || instance == "pm2.5_density"))
            device.Properties.Add(new(fullType["devices.properties.".Length..], instance, Label(instance), Unit(Field(parameters, "unit"))));
        else Unsupported(device, fullType, instance);
    }

    private static void AddCommand(AliceDevice device, string type, string instance, string label, object value, double? min = null, double? max = null, double? step = null) =>
        device.Commands.Add(new(type, instance, label, JsonSerializer.SerializeToElement(value), min, max, step));

    private static void Unsupported(AliceDevice device, string type, string instance)
    {
        var label = string.IsNullOrEmpty(instance) ? type : $"{type} · {instance}";
        if (label.Length > 0 && !device.Unsupported.Contains(label)) device.Unsupported.Add(label);
    }

    private static string Unit(string unit) => unit switch
    {
        "unit.percent" => "%", "unit.temperature.celsius" => "°C", "unit.temperature.kelvin" => "K",
        "unit.illumination.lux" => "лк", "unit.ppm" => "ppm", "unit.volt" => "В", "unit.ampere" => "А",
        "unit.watt" => "Вт", "unit.kilowatt_hour" => "кВт·ч", "unit.pressure.mmhg" => "мм рт. ст.",
        "unit.pressure.atm" => "атм", "unit.pressure.pascal" => "Па", "unit.pressure.bar" => "бар",
        "unit.density.mcg_m3" => "мкг/м³", "unit.cubic_meter" => "м³", "unit.gigacalorie" => "Гкал",
        "unit.meter" => "м", "unit.meter_per_second" => "м/с",
        _ => unit.StartsWith("unit.", StringComparison.Ordinal) ? unit[5..] : unit
    };

    private static string Label(string name) => name switch
    {
        "temperature" => "Температура", "humidity" => "Влажность", "pressure" => "Давление",
        "illumination" => "Освещённость", "open" => "Открытие", "motion" => "Движение",
        "water_leak" => "Протечка", "smoke" => "Дым", "gas" => "Газ", "button" => "Кнопка",
        "battery_level" => "Заряд батареи", "power" => "Мощность", "electricity_meter" => "Электросчётчик",
        "voltage" => "Напряжение", "amperage" => "Сила тока", "co2_level" => "Уровень CO₂",
        "backlight" => "Подсветка", "mute" => "Без звука", "pause" => "Пауза", "oscillation" => "Качание",
        "thermostat" => "Термостат", "fan_speed" => "Скорость вентилятора", "swing" => "Направление обдува",
        "brightness" => "Яркость", "volume" => "Громкость", "channel" => "Канал", "auto" => "Авто",
        "heat" => "Нагрев", "cool" => "Охлаждение", "dry" => "Осушение", "fan_only" => "Вентиляция",
        "low" => "Низкая", "medium" => "Средняя", "high" => "Высокая", "eco" => "Экономичный",
        "cleanup_mode" => "Режим уборки", "coffee_mode" => "Режим кофе", "dishwashing" => "Режим мытья посуды",
        "input_source" => "Источник сигнала", "program" => "Программа", "tea_mode" => "Режим заваривания",
        "ventilation_mode" => "Режим вентиляции", "work_speed" => "Скорость работы",
        "controls_locked" => "Блокировка управления", "ionization" => "Ионизация", "keep_warm" => "Поддержание тепла",
        "meter" => "Показание счётчика", "vibration" => "Вибрация",
        "water_meter" => "Счётчик воды", "gas_meter" => "Счётчик газа", "heat_meter" => "Счётчик тепла",
        "water_level" => "Уровень воды", "food_level" => "Уровень корма", "water_level_low" => "Мало воды",
        "pm1_density" => "Частицы PM1", "pm2.5_density" => "Частицы PM2.5", "pm2_5_density" => "Частицы PM2.5",
        "pm10_density" => "Частицы PM10", "tvoc" => "Летучие органические соединения",
        "alarm" => "Тревога", "alice" => "Алиса", "candle" => "Свеча", "dinner" => "Ужин",
        "fantasy" => "Фантазия", "garland" => "Гирлянда", "jungle" => "Джунгли", "neon" => "Неон",
        "ocean" => "Океан", "rest" => "Отдых", "romance" => "Романтика", "siren" => "Сирена",
        "party" => "Вечеринка", "reading" => "Чтение", "night" => "Ночь", "movie" => "Кино",
        "wet_cleaning" => "Влажная уборка", "dry_cleaning" => "Сухая уборка", "mixed_cleaning" => "Комбинированная уборка",
        "smart" => "Умный режим", "turbo" => "Турбо", "preheat" => "Предварительный нагрев",
        "max" => "Максимум", "min" => "Минимум", "fast" => "Быстро", "slow" => "Медленно",
        "express" => "Экспресс", "normal" => "Обычный", "quiet" => "Тихий",
        "horizontal" => "По горизонтали", "stationary" => "Без движения", "vertical" => "По вертикали",
        "supply_air" => "Приток", "extraction_air" => "Вытяжка",
        "one" => "1", "two" => "2", "three" => "3", "four" => "4", "five" => "5",
        "six" => "6", "seven" => "7", "eight" => "8", "nine" => "9", "ten" => "10",
        "americano" => "Американо", "cappuccino" => "Капучино", "double_espresso" => "Двойной эспрессо",
        "espresso" => "Эспрессо", "latte" => "Латте", "black_tea" => "Чёрный чай", "flower_tea" => "Цветочный чай",
        "green_tea" => "Зелёный чай", "herbal_tea" => "Травяной чай", "oolong_tea" => "Улун",
        "puerh_tea" => "Пуэр", "red_tea" => "Красный чай", "white_tea" => "Белый чай",
        "glass" => "Стекло", "intensive" => "Интенсивный", "pre_rinse" => "Предварительное ополаскивание",
        "aspic" => "Холодец", "baby_food" => "Детское питание", "baking" => "Выпечка", "bread" => "Хлеб",
        "boiling" => "Кипячение", "cereals" => "Крупы", "cheesecake" => "Чизкейк", "deep_fryer" => "Фритюр",
        "dessert" => "Десерт", "fowl" => "Птица", "frying" => "Жарка", "macaroni" => "Макароны",
        "milk_porridge" => "Молочная каша", "multicooker" => "Мультиповар", "pasta" => "Паста", "pilaf" => "Плов",
        "pizza" => "Пицца", "sauce" => "Соус", "slow_cook" => "Томление", "soup" => "Суп",
        "steam" => "На пару", "stewing" => "Тушение", "vacuum" => "Су-вид", "yogurt" => "Йогурт",
        _ => name.Replace('_', ' ')
    };

    private static bool Readable(JsonElement capability) => Child(capability, "retrievable").ValueKind != JsonValueKind.False;
    private static JsonElement Child(JsonElement obj, string name) =>
        obj.ValueKind == JsonValueKind.Object && obj.TryGetProperty(name, out var child) ? child : default;
    private static IEnumerable<JsonElement> Items(JsonElement obj, string name) =>
        Child(obj, name) is { ValueKind: JsonValueKind.Array } items ? items.EnumerateArray() : [];
    private static string Field(JsonElement obj, string name) =>
        Child(obj, name) is { ValueKind: JsonValueKind.String } value ? value.GetString()! : "";
    private static bool Number(JsonElement obj, string name, out double number)
    {
        number = 0;
        return obj.ValueKind == JsonValueKind.Object && obj.TryGetProperty(name, out var f) && f.ValueKind == JsonValueKind.Number && f.TryGetDouble(out number) && double.IsFinite(number);
    }
}
