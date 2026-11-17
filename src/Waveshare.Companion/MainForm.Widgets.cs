using System.Text.Json;
using Waveshare.Core;

namespace Waveshare.Companion;

public sealed partial class MainForm
{
    private readonly WidgetProfileSender profileSender = new();
    private WidgetProfile widgetProfile = WidgetProfile.Default();
    private BrokerConfiguration widgetBroker = new("");
    private string profileDeviceId = "", desiredProfileHash = "", acknowledgedProfileHash = "";
    private bool profileStored, sendingProfile;
    private static readonly JsonSerializerOptions ProfileJsonOptions = new() { PropertyNameCaseInsensitive = true };

    private void EnsureProfileLoaded()
    {
        var id = mode.SelectedIndex == 1 ? wifiSettings?.DeviceId ?? "wifi-unpaired" : "usb-" + (ports.SelectedItem as string ?? "none");
        if (profileDeviceId == id) return;
        profileDeviceId = id; profileStored = false; acknowledgedProfileHash = "";
        widgetProfile = WidgetProfile.Default(); widgetBroker = new("");
        try
        {
            var stored = WidgetProfileStore.Load(id);
            if (stored is not null) { widgetProfile = stored.Profile; widgetBroker = stored.Broker; profileStored = true; }
        }
        catch (Exception ex) when (ex is IOException or System.Security.Cryptography.CryptographicException or JsonException or ArgumentException)
        { notice.Text = "Не удалось прочитать профиль ручки. Сохранённый файл не изменён."; }
        desiredProfileHash = WidgetProfile.Hash16(widgetProfile.SerializeEnvelope(widgetBroker));
    }

    private async Task SaveWidgetProfileAsync(string payload)
    {
        EnsureProfileLoaded();
        using var json = JsonDocument.Parse(payload);
        var root = json.RootElement;
        var profile = root.GetProperty("profile").Deserialize<WidgetProfile>(ProfileJsonOptions) ?? throw new IOException("Профиль пуст.");
        var broker = root.GetProperty("broker");
        string Text(string field) => broker.TryGetProperty(field, out var value) && value.ValueKind == JsonValueKind.String ? value.GetString() ?? "" : "";
        var clear = broker.TryGetProperty("clearPassword", out var clearField) && clearField.ValueKind == JsonValueKind.True;
        var password = Text("password");
        if (password.Length == 0 && !clear) password = widgetBroker.Password;
        var settings = new BrokerConfiguration(Text("host").Trim(), broker.GetProperty("port").GetInt32(), Text("username"), password);
        var bytes = profile.SerializeEnvelope(settings); // Validate everything before changing persistent state.
        WidgetProfileStore.Save(profileDeviceId, profile, settings);
        widgetProfile = profile; widgetBroker = settings; profileStored = true;
        desiredProfileHash = WidgetProfile.Hash16(bytes);
        notice.Text = "Профиль сохранён на ПК.";
        if (ready && active.IsOpen) await SendWidgetProfileAsync();
        else notice.Text = "Профиль сохранён. Подключите ручку для передачи.";
    }

    private async Task SendWidgetProfileAsync()
    {
        if (!ready || !active.IsOpen) throw new IOException("Подключите ручку для передачи профиля.");
        if (!Version.TryParse(connectedFirmware.Replace("MediaKnob-", "", StringComparison.Ordinal), out var version) || version < new Version(0, 9, 0))
            throw new IOException("Для карточек обновите прошивку ручки до 0.9.0 или новее.");
        EnsureProfileLoaded();
        var bytes = widgetProfile.SerializeEnvelope(widgetBroker);
        sendingProfile = true; PublishDashboard();
        try
        {
            acknowledgedProfileHash = await profileSender.SendAsync(active, bytes);
            notice.Text = "Профиль сохранён на ручке, стартовая карточка настроена.";
        }
        finally { sendingProfile = false; PublishDashboard(); }
    }

    private async Task SyncStoredProfileAsync()
    {
        if (sendingProfile || closing) return;
        EnsureProfileLoaded();
        if (!profileStored || !Version.TryParse(connectedFirmware.Replace("MediaKnob-", "", StringComparison.Ordinal), out var version) ||
            version < new Version(0, 9, 0)) return;
        try { await SendWidgetProfileAsync(); }
        catch (Exception ex) { if (!closing) notice.Text = "Профиль: " + ex.Message; }
    }
}
