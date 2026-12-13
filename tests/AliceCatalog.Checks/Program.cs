using System.Text.Json;
using Waveshare.Companion;
using Waveshare.Core;

using var fixture = JsonDocument.Parse("""
{
  "status":"ok","households":[{"id":"home","name":"Квартира"},{"id":"country","name":"Дача"}],
  "rooms":[{"id":"room","name":"Гостиная","household_id":"home"},{"id":"second","name":"Гостиная","household_id":"country","devices":["unknown"]}],
  "devices":[
    {"id":"sensor","room":"room","properties":[
      {"type":"devices.properties.float","parameters":{"instance":"temperature","unit":"unit.temperature.celsius"}},
      {"type":"devices.properties.event","parameters":{"instance":"open"}},
      {"type":"devices.properties.float","parameters":{"instance":"pm2.5_density","unit":"unit.density.mcg_m3"}}]},
    {"id":"unknown","capabilities":[{"type":"vendor.custom"}]},
    {"id":"ir","household_id":"country","room":null,"capabilities":[
      {"type":"devices.capabilities.on_off","retrievable":false,"parameters":{"split":true}},
      {"type":"devices.capabilities.range","parameters":{"instance":"channel","random_access":false,"range":{"precision":2}}},
      {"type":"devices.capabilities.range","retrievable":false,"parameters":{"instance":"volume","range":{"min":3,"max":10,"precision":2}}},
      {"type":"devices.capabilities.mode","parameters":{"instance":"fan_speed","modes":[{"value":"high"}]}},
      {"type":"devices.capabilities.toggle","parameters":{"instance":"mute"}}]},
    {"id":"lamp","capabilities":[
      {"type":"devices.capabilities.color_setting","parameters":{"color_model":"hsv","temperature_k":{"min":3000,"max":4000},
        "color_scene":{"scenes":[{"id":"party"}]}}}]},
    {"id":"rgb","capabilities":[{"type":"devices.capabilities.color_setting","parameters":{"color_model":"rgb"}}]},
    {"id":"tv","capabilities":[{"type":"devices.capabilities.range","retrievable":false,"parameters":{"instance":"channel","random_access":true}}]},
    {"id":"pulse","capabilities":[{"type":"devices.capabilities.on_off","retrievable":false}]}
  ],"scenarios":[{"id":"active","is_active":true},{"id":"inactive","is_active":false}]
}
""");
var catalog = AliceService.ReadCatalog(fixture.RootElement);
var devices = catalog.Devices.ToDictionary(d => d.Id);
void Check(bool condition, string description)
{
    if (!condition) throw new Exception(description);
}
Check(devices.Count == 7 && devices["sensor"].Room == "Гостиная", "Sensor-only device and room");
Check(catalog.Rooms.Select(room => room.Id).SequenceEqual(["room", "second"]) &&
    devices["sensor"].RoomId == "room" && devices["unknown"].RoomId == "second",
    "Room IDs survive duplicate names and membership-only responses");
Check(catalog.Households.Select(home => home.Name).SequenceEqual(["Квартира", "Дача"]) &&
    catalog.Rooms.Select(room => room.HouseholdId).SequenceEqual(["home", "country"]) &&
    devices["sensor"].HouseholdId == "home" && devices["unknown"].HouseholdId == "country" &&
    devices["ir"] is { HouseholdId: "country", RoomId: "" },
    "Households survive direct references, room membership and unassigned devices");
Check(devices["sensor"].Properties.Select(p => (p.Type, p.Unit)).SequenceEqual([("float", "°C"), ("event", ""), ("float", "мкг/м³")]), "Sensor metadata");
Check(devices["unknown"].Unsupported.SequenceEqual(["vendor.custom"]), "Unknown capabilities");
var ir = devices["ir"];
Check(!ir.Toggle && ir.Commands.Where(c => c.Type == "on_off").Select(c => c.Value.GetBoolean()).SequenceEqual([true, false]), "Split IR power");
Check(devices["pulse"] is { Toggle:true, PowerButton:true } && devices["pulse"].Commands.Single().Value.GetBoolean(), "Single IR pulse");
Check(ir.Ranges.Single() is { Instance:"channel", Relative:true, Step:2 }, "Relative channel precision");
Check(ir.Commands.Where(c => c.Type == "range").All(c => c is { Min:3, Max:10, Step:2 }) &&
    ir.Commands.Where(c => c.Type == "range").Select(c => c.Value.GetDouble()).SequenceEqual([3d,9d]), "Write-only absolute range");
Check(ir.Commands.Single(c => c.Type == "mode").Value.GetString() == "high", "Mode values");
Check(ir.Commands.Where(c => c.Type == "toggle").Select(c => c.Value.GetBoolean()).SequenceEqual([true,false]), "Toggle values");
var channel = devices["tv"].Commands.Single();
Check(channel is { Instance:"channel", Type:"range", Step:1, Min:null, Max:null } && channel.Value.GetInt32() == 1, "Direct TV channel without bounds");
var colors = devices["lamp"].Commands;
Check(colors.Single(c => c.Instance == "scene").Value.GetString() == "party", "Scene ID");
Check(colors.Where(c => c.Instance == "temperature_k").Select(c => c.Value.GetInt32()).SequenceEqual([3000,3400,4000]), "Temperature bounds");
Check(colors.Any(c => c.Instance == "hsv" && c.Value.GetProperty("h").GetInt32() == 120), "HSV objects");
Check(devices["rgb"].Commands.Any(c => c.Value.GetInt32() == 0xff0000), "Packed RGB numbers");
Check(catalog.Scenarios.Single().Id == "active", "Active scenarios");
foreach (var command in catalog.Devices.SelectMany(d => d.Commands))
    Check(new AliceTapCommand(command.Type, command.Instance, command.Value).IsValid(), $"Rejected command {command}");
// Offline snapshot of the examples linked by https://yandex.ru/dev/dialogs/smart-home/doc/ru/concepts/device-types
// Fixture IDs reproduce each page slug followed by its one-based example number. Three pages have no public JSON
// example (air fryer, door lock and other). Their fixtures only advertise a type. Camera and relay examples
// had unmatched delimiters corrected. Additional examples come from the mode/toggle/range/event/float instance
// reference pages, with all published alternative measurement units represented.
using var documented = JsonDocument.Parse(File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "documented-catalog.json")));
var documentedDevices = AliceService.ReadCatalog(documented.RootElement).Devices.ToDictionary(d => d.Id);
var typeCount = documentedDevices.Values.Select(d => d.Type).Where(t => t.StartsWith("devices.types.")).Distinct().Count();
Check(typeCount == 54, "All 54 documented device types");
var referenceUnits = new HashSet<string>();
foreach (var example in documented.RootElement.GetProperty("devices").EnumerateArray())
{
    var id = example.GetProperty("id").GetString()!;
    var device = documentedDevices[id];
    Check(example.GetProperty("type").GetString() == device.Type, $"Wrong device type for {id}");
    foreach (var cap in example.GetProperty("capabilities").EnumerateArray())
    {
        var type = cap.GetProperty("type").GetString()!["devices.capabilities.".Length..];
        cap.TryGetProperty("parameters", out var parameters);
        var instance = parameters.ValueKind == JsonValueKind.Object && parameters.TryGetProperty("instance", out var key) ? key.GetString() : "";
        var commands = device.Commands.Where(c => c.Type == type).ToList();
        switch (type)
        {
            case "on_off":
                Check(commands.Count > 0 && commands.All(c => c.Instance == "on"), id);
                break;
            case "range":
                Check(device.Ranges.Any(r => r.Instance == instance) || commands.Any(c => c.Instance == instance), $"{id} range {instance}");
                break;
            case "toggle":
                Check(commands.Where(c => c.Instance == instance).Select(c => c.Value.GetBoolean()).ToHashSet().SetEquals([true, false]), id);
                break;
            case "mode":
                foreach (var mode in parameters.GetProperty("modes").EnumerateArray())
                    Check(commands.Any(c => c.Instance == instance && c.Value.GetString() == mode.GetProperty("value").GetString()), id);
                break;
            case "color_setting":
                if (parameters.TryGetProperty("color_model", out var model))
                    Check(commands.Any(c => c.Instance == model.GetString()), id);
                if (parameters.TryGetProperty("temperature_k", out _))
                    Check(commands.Any(c => c.Instance == "temperature_k"), id);
                if (parameters.TryGetProperty("color_scene", out var scenes))
                    foreach (var scene in scenes.GetProperty("scenes").EnumerateArray())
                        Check(commands.Any(c => c.Instance == "scene" && c.Value.GetString() == scene.GetProperty("id").GetString()), id);
                break;
            case "video_stream":
                Check(device.Unsupported.Contains("devices.capabilities.video_stream") && commands.Count == 0, id);
                break;
            default: throw new Exception($"Unverified capability {type} in {id}");
        }
    }
    foreach (var property in example.GetProperty("properties").EnumerateArray())
    {
        var type = property.GetProperty("type").GetString()!["devices.properties.".Length..];
        var parameters = property.GetProperty("parameters");
        var instance = parameters.GetProperty("instance").GetString();
        var sensor = device.Properties.First(p => p.Type == type && p.Instance == instance);
        if (parameters.TryGetProperty("unit", out var unit))
        {
            referenceUnits.Add(unit.GetString()!);
            Check(sensor.Unit.Length > 0 && (sensor.Unit == "ppm" || sensor.Unit != unit.GetString()!["unit.".Length..]), $"Unlocalized {unit} on {id}");
        }
        ValidateCard(new(id, Property:new(sensor.Type, sensor.Instance, sensor.Unit)));
    }
    foreach (var cmd in device.Commands) ValidateCard(new(id, TapCommand:new(cmd.Type, cmd.Instance, cmd.Value)));
    foreach (var range in device.Ranges)
        ValidateCard(new(id, Range:range.Instance, Relative:range.Relative), range);
    if (device.Toggle) ValidateCard(new(id, Toggle:true, PowerButton:device.PowerButton));
    if (device.Commands.Count == 0 && device.Ranges.Count == 0 && device.Properties.Count == 0) ValidateCard(new(id, StatusOnly:true));
}
Check(referenceUnits.Count == 16, $"Unexpected unit coverage: {referenceUnits.Count}");
Console.WriteLine($"Alice catalog checks passed for {typeCount} documented device types and {documentedDevices.Count} examples.");

static void ValidateCard(AliceBinding binding, AliceRange? range = null)
{
    var card = new WidgetCard("test", Kind:"light", Alice:binding, Min:range?.Min ?? 0, Max:range?.Max ?? 100,
        Step:range?.Step ?? 1, Unit:range?.Unit ?? "");
    new WidgetProfile("Test", "test", [card]).Validate();
}
