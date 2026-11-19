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
    private AliceAccount? aliceAccount;
    private bool aliceLoadFailed;
    private AliceCatalog aliceCatalog = AliceCatalog.Empty;
    private static readonly JsonSerializerOptions ProfileJsonOptions = new() { PropertyNameCaseInsensitive = true };

    private void EnsureProfileLoaded()
    {
        var id = mode.SelectedIndex == 1 ? wifiSettings?.DeviceId ?? "wifi-unpaired" : "usb-" + (ports.SelectedItem as string ?? "none");
        if (profileDeviceId == id) return;
        profileDeviceId = id; profileStored = false; acknowledgedProfileHash = "";
        widgetProfile = WidgetProfile.Default(); widgetBroker = new("");
        aliceAccount = null; aliceLoadFailed = false; aliceCatalog = AliceCatalog.Empty;
        try
        {
            var stored = WidgetProfileStore.Load(id);
            if (stored is not null) { widgetProfile = stored.Profile; widgetBroker = stored.Broker with { AliceCredential = null }; profileStored = true; }
        }
        catch (Exception ex) when (ex is IOException or System.Security.Cryptography.CryptographicException or JsonException or ArgumentException)
        { notice.Text = "Не удалось прочитать профиль устройства. Сохранённый файл не изменён."; }
        try
        {
            if (mode.SelectedIndex == 1 && wifiSettings != null) aliceAccount = AliceAccount.Load(id);
            widgetBroker = WithAliceCredential(widgetProfile, widgetBroker);
        }
        catch (Exception ex) when (ex is IOException or InvalidDataException or System.Security.Cryptography.CryptographicException or JsonException or ArgumentException)
        {
            aliceLoadFailed = true;
            notice.Text = "Не удалось прочитать учётные данные Алисы. Повторите вход в Яндекс.";
        }
        desiredProfileHash = WidgetProfile.Hash16(widgetProfile.SerializeEnvelope(widgetBroker));
        if (aliceAccount != null) _ = LoadInitialAliceCatalogAsync(aliceAccount, id, aliceCatalog);
    }

    private async Task LoadInitialAliceCatalogAsync(AliceAccount account, string id, AliceCatalog initial)
    {
        bool IsCurrent() => !closing && profileDeviceId == id && ReferenceEquals(aliceAccount, account) && ReferenceEquals(aliceCatalog, initial);
        try
        {
            var catalog = await AliceService.CatalogAsync(account.Token);
            if (!IsCurrent()) return;
            aliceCatalog = catalog;
            PublishDashboard();
        }
        catch (Exception ex) when (ex is HttpRequestException or IOException or JsonException or OperationCanceledException)
        {
            if (IsCurrent()) notice.Text = "Не удалось загрузить устройства Яндекса. Нажмите «Обновить каталог».";
        }
    }

    private WifiSettings AlicePairing()
    {
        if (mode.SelectedIndex != 1 || wifiSettings == null || wifiSettings.DeviceId != profileDeviceId || !PairingProof.IsKey(wifiSettings.Key))
            throw new IOException("Для Алисы выберите устройство, сопряжённое по Wi-Fi.");
        return wifiSettings;
    }

    private BrokerConfiguration WithAliceCredential(WidgetProfile profile, BrokerConfiguration broker)
    {
        if (!profile.Cards.Any(c => c.Alice != null)) return broker with { AliceCredential = null };
        if (aliceLoadFailed) throw new IOException("Повторите вход в Яндекс, чтобы передать настройки Алисы.");
        if (aliceAccount == null)
            return broker with { AliceCredential = null };
        var pairing = AlicePairing();
        if (!aliceAccount.MatchesKey(pairing.Key))
        {
            var updated = AliceAccount.Create(aliceAccount.ClientId, aliceAccount.Token, pairing.Key);
            AliceAccount.Save(profileDeviceId, updated); aliceAccount = updated;
        }
        return broker with { AliceCredential = aliceAccount.Credential };
    }

    private async Task UpdateAliceAsync(string action, string? clientId)
    {
        EnsureProfileLoaded();
        var pairing = AlicePairing();
        if (action == "aliceCatalog")
        {
            if (aliceAccount == null) throw new IOException("Сначала войдите в Яндекс.");
            var refreshed = await AliceService.CatalogAsync(aliceAccount.Token);
            if (AlicePairing() != pairing) throw new IOException("Сопряжённое устройство изменилось.");
            aliceCatalog = refreshed;
            notice.Text = "Каталог Алисы обновлён.";
            return;
        }
        AliceAccount? account = null;
        var catalog = AliceCatalog.Empty;
        if (action == "aliceConnect")
        {
            var token = await AliceService.LoginAsync(this, clientId!);
            account = AliceAccount.Create(clientId!, token, pairing.Key);
            catalog = await AliceService.CatalogAsync(token);
        }
        if (AlicePairing() != pairing) throw new IOException("Сопряжённое устройство изменилось.");
        var hasBindings = widgetProfile.Cards.Any(c => c.Alice != null);
        var broker = widgetBroker with { AliceCredential = hasBindings ? account?.Credential : null };
        var bytes = widgetProfile.SerializeEnvelope(broker);
        AliceAccount.Save(profileDeviceId, account);
        aliceAccount = account; aliceLoadFailed = false; aliceCatalog = catalog; widgetBroker = broker;
        desiredProfileHash = WidgetProfile.Hash16(bytes);
        if (hasBindings && ready && active.IsOpen) await SendWidgetProfileAsync();
        notice.Text = account != null ? "Яндекс ID подключён." :
            hasBindings && acknowledgedProfileHash != desiredProfileHash ? "Вы вышли из Яндекса на ПК. Подключите панель по Wi-Fi, чтобы удалить с неё доступ." : "Яндекс ID отключён.";
    }

    private async Task SaveWidgetProfileAsync(string payload)
    {
        EnsureProfileLoaded();
        using var json = JsonDocument.Parse(payload);
        var root = json.RootElement;
        var profile = root.GetProperty("profile").Deserialize<WidgetProfile>(ProfileJsonOptions) ?? throw new IOException("Профиль пуст.");
        profile.Validate();
        var broker = root.GetProperty("broker");
        string Text(string field) => broker.TryGetProperty(field, out var value) && value.ValueKind == JsonValueKind.String ? value.GetString() ?? "" : "";
        var clear = broker.TryGetProperty("clearPassword", out var clearField) && clearField.ValueKind == JsonValueKind.True;
        var password = Text("password");
        if (password.Length == 0 && !clear) password = widgetBroker.Password;
        var settings = new BrokerConfiguration(Text("host").Trim(), broker.GetProperty("port").GetInt32(), Text("username"), password);
        if (profile.Cards.Any(c => c.Alice != null)) AlicePairing();
        settings = WithAliceCredential(profile, settings);
        var bytes = profile.SerializeEnvelope(settings); // Validate everything before changing persistent state.
        WidgetProfileStore.Save(profileDeviceId, profile, settings with { AliceCredential = null });
        widgetProfile = profile; widgetBroker = settings; profileStored = true;
        desiredProfileHash = WidgetProfile.Hash16(bytes);
        notice.Text = "Профиль сохранён на ПК.";
        if (ready && active.IsOpen) await SendWidgetProfileAsync();
        else notice.Text = "Профиль сохранён. Подключите устройство для передачи.";
    }

    private async Task SendWidgetProfileAsync()
    {
        if (!ready || !active.IsOpen) throw new IOException("Подключите устройство для передачи профиля.");
        if (!TryGetWidgetFirmwareVersion(out var version) || version < new Version(0, 9, 0))
            throw new IOException("Для карточек обновите прошивку устройства до 0.9.0 или новее.");
        EnsureProfileLoaded();
        if (widgetProfile.Cards.Any(c => c.Alice != null))
        {
            if (version < new Version(0,18,0) && widgetProfile.Cards.Any(c => c.Alice is { } a &&
                (a.TapCommand != null || a.Property != null || a.StatusOnly == true || a.Relative == true && a.Range != "volume")))
                throw new IOException("Для выбранных возможностей Яндекса обновите прошивку до 0.18.0.");
            if(version < new Version(0,17,1) && widgetProfile.Cards.Any(c=>c.Alice?.Relative==true || c.Alice?.PowerButton==true))throw new IOException("Для управления ТВ обновите прошивку до 0.17.1.");
            if (version < new Version(0,17,0)) throw new IOException("Для Алисы обновите прошивку устройства до 0.17.0.");
            AlicePairing();
            widgetBroker = WithAliceCredential(widgetProfile, widgetBroker);
        }
        var bytes = widgetProfile.SerializeEnvelope(widgetBroker);
        desiredProfileHash = WidgetProfile.Hash16(bytes);
        if (version < new Version(0, 19, 0) && (widgetProfile.Cards.Count > 48 || bytes.Length > 12288))
            throw new IOException("Для большого профиля обновите прошивку панели до 0.19.0.");
        if (version < new Version(0,19,3) && widgetProfile.Cards.Any(c => c.DemoInitialOn.HasValue))
            throw new IOException("Для демонстрационных карточек обновите прошивку до 0.19.3.");
        if (version < new Version(0,19,11) && widgetProfile.OverviewTextSize.HasValue)
            throw new IOException("Для настройки размера подписей обновите прошивку до 0.19.11.");
        if (version < new Version(0,19,12) && widgetProfile.Cards.Any(c => c.Sensor != null))
            throw new IOException("Для карточек датчиков обновите прошивку до 0.19.12.");
        if (version < new Version(0,19,13) && widgetProfile.Cards.Any(c => c.Sensor?.Scale == true))
            throw new IOException("Для шкал датчиков обновите прошивку до 0.19.13.");
        if (version < new Version(0,19,15) && widgetProfile.Cards.Any(c => c.DemoBrightness.HasValue))
            throw new IOException("Для диммируемых демо-светильников обновите прошивку до 0.19.15.");
        if (version < new Version(0,19,16) && widgetProfile.Cards.Any(c => c.Thermostat != null))
            throw new IOException("Для демонстрационных термостатов обновите прошивку до 0.19.16.");
        if (version < new Version(0,16,15) && widgetProfile.Cards.Any(c => c.Mqtt?.CommandState==true || c.Kind=="media" && (c.MediaTap!=null || c.MediaHold!=null || c.OffIcon!=null || c.OffArtData!=null || c.OffColor!=null)))
            throw new IOException("Для настройки состояний мультимедиа обновите прошивку до 0.16.15.");
        if (version < new Version(0,16,14) && widgetProfile.Cards.Any(c => c.Mqtt?.ControlType != null))
            throw new IOException("Для выбора типа управления обновите прошивку до 0.16.14.");
        if (version < new Version(0,16,13) && widgetProfile.Cards.Any(c => c.OffIcon != null || c.ArtData != null || c.OffArtData != null))
            throw new IOException("Для значков состояний обновите прошивку до 0.16.13.");
        if (version < new Version(0, 16, 11) && widgetProfile.Cards.Any(c => c.OffColor != null || c.Mqtt?.HoldTopic != null))
            throw new IOException("Для цветов состояний и удержания обновите прошивку до 0.16.11 или новее.");
        if (version < new Version(0, 16, 0) && (widgetProfile.EncoderStepPercent.HasValue ||
            widgetProfile.Cards.Any(c => c.Mqtt is not null || c.StepPercent.HasValue)))
            throw new IOException("Для настройки каналов MQTT и шага энкодера обновите прошивку до 0.16.0 или новее.");
        if (version < new Version(0, 10, 13) && widgetProfile.Cards.Any(c => c.Color.Length != 0 || c.Icon.StartsWith("i-", StringComparison.Ordinal)))
            throw new IOException("Для выбора значков и цветов обновите прошивку устройства до 0.10.13 или новее.");
        sendingProfile = true; PublishDashboard();
        try
        {
            acknowledgedProfileHash = await profileSender.SendAsync(active, bytes);
            notice.Text = "Профиль сохранён.";
        }
        finally { sendingProfile = false; PublishDashboard(); }
    }

    private bool TryGetWidgetFirmwareVersion([System.Diagnostics.CodeAnalysis.NotNullWhen(true)] out Version? version)
    {
        var release = connectedFirmware.Replace("MediaKnob-", "", StringComparison.Ordinal).Split('-', 2)[0];
        return Version.TryParse(release, out version);
    }

    private async Task SyncStoredProfileAsync()
    {
        if (sendingProfile || closing) return;
        EnsureProfileLoaded();
        if (!profileStored || !TryGetWidgetFirmwareVersion(out var version) ||
            version < new Version(0, 9, 0)) return;
        try { await SendWidgetProfileAsync(); }
        catch (Exception ex) { if (!closing) notice.Text = "Профиль: " + ex.Message; }
    }
}
