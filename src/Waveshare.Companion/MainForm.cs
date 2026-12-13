using System.IO.Ports;
using Waveshare.Core;

namespace Waveshare.Companion;

public sealed partial class MainForm : Form
{
    private readonly AudioService audio = new();
    private readonly AppMixerService mixerAudio = new();
    private readonly MixerSelection mixer = new();
    private readonly AppIconService icons = new();
    private readonly ComboBox channels = new() { Dock = DockStyle.Fill, DropDownStyle = ComboBoxStyle.DropDownList };
    private bool updatingChannels;
    private int mixerRequest;
    private readonly IconDeliveryState iconDelivery = new();
    private DateTime iconLastSent;
    private Task? iconTask;
    private CancellationTokenSource? iconCancellation;
    private string iconTaskTarget = "";
    private long iconTaskEpoch;
    private readonly MediaService media = new();
    private readonly UsbConnection usb = new();
    private readonly WifiConnection wifi = new();
    private IDeviceConnection active;
    private WifiSettings? wifiSettings = WifiSettings.Load();
    private readonly ComboBox mode = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 80 };
    private readonly TextBox wifiHost = new() { Width = 145, PlaceholderText = "IP устройства" };
    private bool connectingWifi, wifiWanted, updating;
    private DateTime reconnectAfter;
    private readonly System.Windows.Forms.Timer timer = new() { Interval = 1000 };
    private readonly Label title = TextLabel("Нет активного проигрывателя", 19);
    private readonly Label artist = TextLabel("Запустите музыку или видео", 11);
    private readonly Label playback = TextLabel("Ожидание медиасессии", 10);
    private readonly Label volumeText = TextLabel("Громкость", 12);
    private readonly Label connection = TextLabel("Устройство не подключено", 10);
    private readonly Label notice = TextLabel("Можно управлять музыкой без подключённого устройства.", 10);
    private readonly Label elapsed = TextLabel("0:00 / 0:00", 10);
    private readonly PictureBox artwork = new() { Dock = DockStyle.Fill, SizeMode = PictureBoxSizeMode.Zoom,
        BackColor = Color.FromArgb(29, 39, 48), Margin = new Padding(0, 0, 20, 0) };
    private readonly TrackBar volume = new() { Minimum = 0, Maximum = 100, TickStyle = TickStyle.None, Dock = DockStyle.Fill };
    private readonly ProgressBar progress = new() { Maximum = 1000, Dock = DockStyle.Fill, Height = 8 };
    private readonly ComboBox ports = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 145 };
    private readonly Button connect = MakeButton("Подключить");
    private readonly Button pause = MakeButton("Пуск / пауза");
    private MediaState state = new("", "", "Closed", "", 0, 0);
    private bool refreshing, closing, ready, mediaReady;
    private int poll;
    private DateTime handshakeDeadline;
    private readonly string? initialPort;
    private readonly WebDashboard dashboard = new() { Dock = DockStyle.Fill };
    private bool webBusy;
    private string connectedFirmware = "";
    private int? deviceBrightness;
    private int? deviceSleepSeconds;
    private int? batteryPercent;
    private bool? externalPower;
    private bool? deviceHapticsEnabled, deviceHapticsAvailable, deviceDisplaySleeping;
    private int mediaRevision;
    private bool refreshAgain;

    public MainForm(string? initialPort = null, bool setupWifi = false, string? uiReport = null)
    {
        active = usb;
        this.initialPort = initialPort;
        Text = "Waveshare Companion";
        ClientSize = new Size(1200, 820);
        MinimumSize = new Size(940, 740);
        StartPosition = FormStartPosition.CenterScreen;
        BackColor = Color.FromArgb(17, 24, 32);
        ForeColor = Color.FromArgb(231, 238, 244);
        Font = new Font("Segoe UI", 10);
        AutoScaleMode = AutoScaleMode.Dpi;

        var root = new TableLayoutPanel { Dock = DockStyle.Fill, Padding = new Padding(28), ColumnCount = 1, RowCount = 13 };
        foreach (var height in new[] { 40, 25, 170, 28, 40, 36, 42, 36, 38, 36, 40, 42, 50 })
            root.RowStyles.Add(new RowStyle(SizeType.Absolute, height));
        root.Controls.Add(TextLabel("WAVESHARE  /  COMPANION", 17), 0, 0);
        var sub = TextLabel("Мультимедиа · Windows · USB / Wi-Fi", 10); sub.ForeColor = Color.FromArgb(113, 199, 192);
        root.Controls.Add(sub, 0, 1);
        var track = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 2, Margin = new Padding(0, 10, 0, 10) };
        track.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 170));
        track.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
        track.Controls.Add(artwork, 0, 0);
        var metadata = new TableLayoutPanel { Dock = DockStyle.Fill, RowCount = 3, ColumnCount = 1 };
        metadata.RowStyles.Add(new RowStyle(SizeType.Percent, 55));
        metadata.RowStyles.Add(new RowStyle(SizeType.Percent, 25));
        metadata.RowStyles.Add(new RowStyle(SizeType.Percent, 20));
        title.AutoEllipsis = true; artist.AutoEllipsis = true; playback.AutoEllipsis = true;
        metadata.Controls.Add(title, 0, 0); metadata.Controls.Add(artist, 0, 1); metadata.Controls.Add(playback, 0, 2);
        track.Controls.Add(metadata, 1, 0); root.Controls.Add(track, 0, 2);
        var time = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 2 };
        time.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 65)); time.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 35));
        progress.Anchor = AnchorStyles.Left | AnchorStyles.Right; elapsed.TextAlign = ContentAlignment.MiddleRight;
        time.Controls.Add(progress, 0, 0); time.Controls.Add(elapsed, 1, 0); root.Controls.Add(time, 0, 3);
        var controls = new FlowLayoutPanel { Dock = DockStyle.Fill, WrapContents = false };
        AddAction(controls, "Предыдущий", "previous"); controls.Controls.Add(pause);
        pause.Click += async (_, _) => await ExecuteAsync(new("play_pause"));
        AddAction(controls, "Следующий", "next"); root.Controls.Add(controls, 0, 4);
        var mixerRow = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 2, Margin = Padding.Empty };
        mixerRow.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 58)); mixerRow.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 42));
        mixerRow.Controls.Add(channels, 0, 0); mixerRow.Controls.Add(volumeText, 1, 0);
        root.Controls.Add(mixerRow, 0, 5); root.Controls.Add(volume, 0, 6);
        channels.SelectedIndexChanged += async (_, _) => { if (!updatingChannels && channels.SelectedItem is MixerChannel channel) { mixer.Select(channel.Id); await RefreshAsync(); } };
        volume.Scroll += async (_, _) => { if (mixer.Selected.Available) TryAudio(() => mixerAudio.SetVolume(mixer.Selected.Id, volume.Value)); await RefreshAsync(); };
        var muteRow = new FlowLayoutPanel { Dock = DockStyle.Fill };
        var muteSelected = MakeButton("Вкл. / выкл. звук канала");
        muteSelected.Click += async (_, _) => await ExecuteAsync(new("mixer_mute", Target: mixer.Selected.Id));
        muteRow.Controls.Add(muteSelected); root.Controls.Add(muteRow, 0, 7);
        root.Controls.Add(TextLabel("ПОДКЛЮЧЕНИЕ К КОНТРОЛЛЕРУ", 11), 0, 8);
        var portRow = new FlowLayoutPanel { Dock = DockStyle.Fill, WrapContents = false };
        var rescan = MakeButton("Обновить"); rescan.Click += (_, _) => RefreshPorts();
        connect.Click += async (_, _) => { if (mode.SelectedIndex == 1) { if (wifiWanted) Disconnect("Устройство отключено"); else await ConnectWifiAsync(); } else ToggleConnection(); };
        mode.Items.AddRange(["USB", "Wi-Fi"]); mode.SelectedIndex = 0;
        mode.SelectedIndexChanged += (_, _) => { Disconnect("Выберите устройство и подключитесь"); ports.Visible = mode.SelectedIndex == 0; wifiHost.Visible = mode.SelectedIndex == 1; active = mode.SelectedIndex == 1 ? wifi : usb; };
        wifiHost.Visible = false; wifiHost.Text = wifiSettings?.Host ?? "";
        portRow.Controls.AddRange([mode, ports, wifiHost, rescan, connect]); root.Controls.Add(portRow, 0, 9);
        connection.AutoEllipsis = true; root.Controls.Add(connection, 0, 10);
        var networkActions = new FlowLayoutPanel { Dock = DockStyle.Fill, WrapContents = false };
        var setup = MakeButton("Настроить Wi-Fi"); setup.Click += async (_, _) => await SetupWifiAsync();
        var ota = MakeButton("Обновить прошивку OTA"); ota.Click += async (_, _) => await UpdateFirmwareAsync();
        networkActions.Controls.AddRange([setup, ota]); root.Controls.Add(networkActions, 0, 11);
        notice.ForeColor = Color.FromArgb(160, 179, 194); root.Controls.Add(notice, 0, 12);
        Controls.Add(root);
        Controls.Add(dashboard); dashboard.BringToFront(); root.Visible = false;
        dashboard.Command += HandleDashboardCommandAsync;
        dashboard.Ready += () => PublishDashboard();
        dashboard.Failed += message => { dashboard.Hide(); root.Show(); notice.Text = message; };
        if (uiReport is not null) dashboard.Ready += async () =>
        {
            try { await Task.Delay(2500); if (closing) return; await dashboard.CaptureAsync(uiReport + ".png"); await File.WriteAllTextAsync(uiReport + ".json", await dashboard.InspectAsync()); }
            catch (Exception ex) { await File.WriteAllTextAsync(uiReport + ".error", ex.ToString()); }
        };

        foreach (var transport in new IDeviceConnection[] { usb, wifi })
        {
        transport.CommandReceived += (generation, command) => Post(async () =>
        {
            if (!ReferenceEquals(transport, active) || generation != transport.Generation || !transport.IsOpen) return;
            if (profileSender.Handle(command)) return;
            if (command.Type == "hello")
            {
                connectedFirmware = command.Value ?? "";
                if (command.Brightness is int brightness) deviceBrightness = brightness;
                batteryPercent=command.BatteryPercent; externalPower=command.ExternalPower;
                deviceSleepSeconds = command.SleepSeconds;
                deviceHapticsEnabled = command.HapticsEnabled;
                deviceHapticsAvailable = command.HapticsAvailable;
                deviceDisplaySleeping = command.DisplaySleeping;
                var firstHello = !ready;
                if (firstHello) { CancelIcon(); iconDelivery.Reset(); mixerRequest = 0; }
                ready = true; connection.Text = mode.SelectedIndex == 1 ? "Wi-Fi · " + wifiHost.Text + " · контроллер готов" : "Контроллер готов · протокол v1";
                if (firstHello) Send(new { type = "hello", version = 1, app = "Waveshare.Companion" });
                await RefreshAsync();
                if (firstHello) _ = SyncStoredProfileAsync();
            }
            else if (ready) await ExecuteAsync(command);
        });
        transport.Failed += (generation, message) => Post(() =>
        {
            if (ReferenceEquals(transport, active) && generation == transport.Generation) Disconnect(message, false);
            return Task.CompletedTask;
        });
        }
        timer.Tick += async (_, _) =>
        {
            await RefreshAsync();
            if (wifiWanted && !active.IsOpen && !connectingWifi && !updating && !webBusy && DateTime.UtcNow >= reconnectAfter) await ConnectWifiAsync();
        };
        Shown += async (_, _) =>
        {
            await dashboard.InitializeAsync();
            RefreshPorts();
            try { await media.InitializeAsync(); mediaReady = true; }
            catch (Exception ex) { notice.Text = "Медиасессии недоступны: " + ex.Message; }
            if (closing) return;
            await RefreshAsync(); timer.Start();
            if (setupWifi) { dashboard.OpenSettings(); return; }
            if (initialPort == "wifi" || (initialPort is null && wifiSettings is not null))
            { mode.SelectedIndex = 1; await ConnectWifiAsync(); }
            else if (initialPort is not null)
            {
                if (ports.Items.Contains(initialPort)) ToggleConnection();
                else connection.Text = "Порт " + initialPort + " не найден";
            }
        };
        FormClosing += (_, e) => { if (updating || connectingWifi || webBusy || sendingProfile) { e.Cancel = true; return; } closing = true; timer.Stop(); CancelIcon(); profileSender.Cancel(); usb.Dispose(); wifi.Dispose(); };
        FormClosed += (_, _) => { timer.Dispose(); artwork.Image?.Dispose(); };
    }

    private static Label TextLabel(string text, float size) => new()
    { Text = text, Font = new Font("Segoe UI", size), Dock = DockStyle.Fill, TextAlign = ContentAlignment.MiddleLeft, Margin = Padding.Empty };

    private static Button MakeButton(string text) => new()
    { Text = text, AutoSize = true, Height = 30, FlatStyle = FlatStyle.Flat,
        BackColor = Color.FromArgb(35, 53, 66), ForeColor = Color.White, Margin = new Padding(0, 0, 9, 0) };

    private void AddAction(FlowLayoutPanel row, string label, string command)
    {
        var button = MakeButton(label);
        button.Click += async (_, _) => await ExecuteAsync(new(command)); row.Controls.Add(button);
    }

    private void Post(Func<Task> action)
    {
        if (closing || !IsHandleCreated) return;
        try { BeginInvoke((Action)(async () => { if (!closing) await action(); })); }
        catch (InvalidOperationException) { /* Window is closing. */ }
    }

    private void TryAudio(Action action)
    {
        try { action(); }
        catch (Exception ex) { notice.Text = "Аудио: " + ex.Message; }
    }

    private async Task ExecuteAsync(DeviceCommand command)
    {
        try
        {
            switch (command.Type)
            {
                case "mixer_select":
                    RefreshMixer();
                    if (mixerRequest != command.Request) { mixer.Move(command.Delta); mixerRequest = command.Request; }
                    break;
                case "mixer_volume_delta":
                    RefreshMixer();
                    if (mixer.CanControl(command.Target) && mixer.Selected.Volume is int selectedVolume)
                        mixerAudio.SetVolume(command.Target!, selectedVolume + command.Delta);
                    else notice.Text = "Канал изменился или приложение закрылось. Выберите его свайпом.";
                    break;
                case "mixer_mute":
                    RefreshMixer();
                    if (mixer.CanControl(command.Target)) mixerAudio.SetMute(command.Target!, !mixer.Selected.Muted);
                    else notice.Text = "Выбранный канал недоступен.";
                    break;
                case "icon_ack": iconDelivery.Acknowledge(command.Target!, command.Value!, command.Transfer); break;
                case "media_text_ack": AcknowledgeMediaRow(command.Transfer); break;
                case "volume_delta": audio.SetVolume(audio.Read().Volume + command.Delta); break;
                case "mute": audio.ToggleMute(); break;
                case "ping": Send(new { type = "pong", version = 1 }); break;
                default:
                    mediaRevision++;
                    try {
                        var accepted = await media.ExecuteAsync(command.Type);
                        notice.Text = media.LastResultMessage ?? (accepted ? "Команда выполнена" : "Проигрыватель не подтвердил выполнение команды");
                    }
                    finally { mediaRevision++; }
                    break;
            }
        }
        catch (Exception ex) { notice.Text = "Команда: " + ex.Message; }
        await RefreshAsync();
    }

    private async Task RefreshAsync()
    {
        if (closing) return;
        if (refreshing) { refreshAgain = true; return; }
        refreshing = true;
        try
        {
            if (active.IsOpen && !ready && DateTime.UtcNow > handshakeDeadline)
                Disconnect("Прошивка не ответила hello v1 за 10 секунд. Проверьте порт и прошивку.");
            try { RefreshMixer(); } catch (Exception ex) { notice.Text = "Микшер: " + ex.Message; }
            var selected = mixer.Selected;
            var level = selected.Available ? selected.Volume : null;
            bool? muted = selected.Available ? selected.Muted : null;
            volume.Enabled = selected.Available;
            if (level is int value) volume.Value = value;
            volumeText.Text = level is null ? "Канал недоступен" : $"{level}%" + (selected.Muted ? " · без звука" : "");
            if (mediaReady)
            {
                try
                {
                    var loadCover = poll++ % 3 == 0;
                    var revision = mediaRevision;
                    var result = await media.ReadAsync(loadCover);
                    if (closing) { result.Cover?.Dispose(); return; }
                    if (revision != mediaRevision) { result.Cover?.Dispose(); refreshAgain = true; return; }
                    var changed = state.Title != result.State.Title || state.App != result.State.App;
                    state = result.State;
                    title.Text = string.IsNullOrEmpty(state.Title) ? "Без названия" : state.Title;
                    artist.Text = state.Artist;
                    playback.Text = state.Playback switch { "Playing" => "Воспроизведение", "Paused" => "Пауза", "Closed" => "Нет медиасессии", _ => "Остановлено" };
                    if (loadCover || changed)
                    { var old = artwork.Image; artwork.Image = result.Cover; old?.Dispose(); }
                    progress.Value = state.Duration > 0 ? Math.Clamp((int)(state.Position / state.Duration * 1000), 0, 1000) : 0;
                    elapsed.Text = $"{FormatTime(state.Position)} / {FormatTime(state.Duration)}";
                }
                catch (Exception ex) { notice.Text = "Медиасессия: " + ex.Message; state = new("", "", "Closed", "", 0, 0); }
            }
            if (ready)
            {
                // Selection can change while awaiting the media API above.
                selected = mixer.Selected;
                iconDelivery.Select(selected.Id);
                level = selected.Available ? selected.Volume : null;
                muted = selected.Available ? selected.Muted : null;
                UpdateMediaText();
                Send(new { type = "state", version = 1, volume = level, muted, volumeColor = Convert.ToInt32(mediaColors[..6], 16), muteColor = Convert.ToInt32(mediaColors[6..], 16), title = mediaTitle,
                    artist = mediaArtist, metadataKey = mediaTextKey, playback = state.Playback, position = state.Position, duration = state.Duration,
                    mixerId = selected.Id, mixerName = Limit(selected.Name, 64), mixerIndex = mixer.Index + 1,
                    mixerCount = mixer.Channels.Count, mixerAvailable = selected.Available, mixerRequest });
                ScheduleIcon(selected);
                if (selected.Id == "master") ScheduleMediaRows();
            }
        }
        finally
        {
            refreshing = false;
            if (!closing) { PublishDashboard(); if (refreshAgain) { refreshAgain = false; Post(RefreshAsync); } }
        }
    }

    private const string MediaKey = @"HKEY_CURRENT_USER\Software\WaveshareCompanion";
    private string mediaColors = Microsoft.Win32.Registry.GetValue(MediaKey, "MediaColors", null) is string { Length: 12 } savedColors && savedColors.All(Uri.IsHexDigit)
        ? savedColors : "3B82F6E87987";

    private void PublishDashboard()
    {
        if (!dashboard.IsReady || closing) return;
        EnsureProfileLoaded();
        dashboard.Publish(new {
            selectedId = mixer.Selected.Id,
            channels = mixer.Channels.Select(channel => new { id = channel.Id, name = channel.Name, volume = channel.Volume,
                muted = channel.Muted, available = channel.Available,
                iconUrl = dashboard.ImageUri(icons.Get(channel.Id, channel.Id == "master" ? null : mixerAudio.IconPath(channel.Id))) }).ToArray(),
            connection = new { connected = ready && active.IsOpen, mode = mode.SelectedIndex == 1 ? "wifi" : "usb", host = wifiHost.Text,
                port = ports.SelectedItem as string ?? "", ports = ports.Items.Cast<string>().ToArray(), paired = wifiSettings is not null,
                firmware = connectedFirmware, status = connection.Text, brightness = deviceBrightness,
                sleepSeconds = deviceSleepSeconds, hapticsEnabled = deviceHapticsEnabled,
                batteryPercent, externalPower, hapticsAvailable = deviceHapticsAvailable, displaySleeping = deviceDisplaySleeping },
            mediaColors,
            alice = new { connected = aliceAccount != null, clientId = aliceAccount?.ClientId ?? "", devices = aliceCatalog.Devices, scenarios = aliceCatalog.Scenarios, rooms = aliceCatalog.Rooms, households = aliceCatalog.Households },
            media = new { title = state.Title, artist = state.Artist, playback = state.Playback, position = state.Position, duration = state.Duration },
            widgets = new { profile = widgetProfile, broker = new { host = widgetBroker.Host, port = widgetBroker.Port, username = widgetBroker.Username,
                passwordSet = !string.IsNullOrEmpty(widgetBroker.Password) }, saved = profileStored, sending = sendingProfile,
                applied = acknowledgedProfileHash == desiredProfileHash, hash = desiredProfileHash, deviceId = profileDeviceId },
            busy = webBusy || updating || connectingWifi || sendingProfile, notice = notice.Text
        });
    }

    private async Task HandleDashboardCommandAsync(DashboardCommand command)
    {
        bool exclusive = command.Action is "connect" or "disconnect" or "wifiPair" or "wifiConfigure" or "enableAp" or "ota" or "profileSave" or "profileSend"
            or "aliceConnect" or "aliceDisconnect" or "aliceCatalog";
        if (exclusive && (webBusy || updating || connectingWifi || sendingProfile)) { dashboard.Reply(command.RequestId, false, "Дождитесь завершения текущей операции."); return; }
        if (exclusive) webBusy = true;
        try
        {
            PublishDashboard();
            switch (command.Action)
            {
                case "aliceConnect" or "aliceDisconnect" or "aliceCatalog":
                    await UpdateAliceAsync(command.Action, command.Text); break;
                case "mediaColors":
                    Microsoft.Win32.Registry.SetValue(MediaKey, "MediaColors", command.Text!);
                    mediaColors = command.Text!;
                    await RefreshAsync();
                    break;
                case "profileSave": await SaveWidgetProfileAsync(command.Payload!); break;
                case "profileSend": await SendWidgetProfileAsync(); break;
                case "deviceSettings":
                    if (!ready || !active.IsOpen) throw new IOException("Сначала подключите устройство.");
                    if (deviceSleepSeconds is null || deviceHapticsEnabled is null || deviceHapticsAvailable is null)
                        throw new IOException("Обновите прошивку устройства для настройки сна и вибрации.");
                    if (command.HapticsEnabled == true && deviceHapticsEnabled != true && deviceHapticsAvailable != true)
                        throw new IOException("Вибромотор на этом устройстве недоступен.");
                    active.Send(new { type = "device_settings", version = 1, sleepSeconds = command.SleepSeconds, hapticsEnabled = command.HapticsEnabled });
                    break;
                case "wake":
                    if (!ready || !active.IsOpen) throw new IOException("Сначала подключите устройство.");
                    if (deviceSleepSeconds is null || deviceDisplaySleeping is null) throw new IOException("Прошивка устройства не поддерживает управление сном.");
                    active.Send(new { type = "wake", version = 1 });
                    break;
                case "hapticTest":
                    if (!ready || !active.IsOpen) throw new IOException("Сначала подключите устройство.");
                    if (deviceHapticsAvailable != true) throw new IOException("Вибромотор на этом устройстве недоступен.");
                    if (deviceHapticsEnabled != true) throw new IOException("Сначала включите вибрацию и сохраните настройки.");
                    active.Send(new { type = "haptic_test", version = 1 });
                    break;
                case "brightness":
                    if (!ready || !active.IsOpen) throw new IOException("Сначала подключите устройство.");
                    if (deviceBrightness is null) throw new IOException("Обновите прошивку устройства до 0.7.1 или новее.");
                    Send(new { type = "brightness", version = 1, value = command.Volume }); break;
                case "select": RefreshMixer(); mixer.Select(command.Target!); break;
                case "volume":
                case "mute":
                    RefreshMixer();
                    var channel = mixer.Channels.FirstOrDefault(c => c.Id == command.Target && c.Available);
                    if (channel is null) throw new IOException("Приложение больше не воспроизводит звук.");
                    if (command.Action == "volume") mixerAudio.SetVolume(channel.Id, command.Volume);
                    else mixerAudio.SetMute(channel.Id, !channel.Muted);
                    break;
                case "transport": await ExecuteAsync(new(command.Text!)); break;
                case "rescan": RefreshPorts(); break;
                case "disconnect": Disconnect("Устройство отключено"); break;
                case "connect":
                    Disconnect("Подключение"); mode.SelectedIndex = command.Mode == "wifi" ? 1 : 0;
                    if (command.Mode == "wifi")
                    {
                        if (wifiSettings is null) throw new IOException("Сначала выполните сопряжение во вкладке Wi-Fi.");
                        wifiHost.Text = command.Host; await ConnectWifiAsync();
                    }
                    else
                    {
                        RefreshPorts();
                        if (!ports.Items.Contains(command.Port!)) throw new IOException("COM-порт не найден.");
                        ports.SelectedItem = command.Port; ToggleConnection();
                    }
                    if (!active.IsOpen) throw new IOException(connection.Text);
                    break;
                case "wifiConfigure":
                    Disconnect("Настройка сети…");
                    var generated = Convert.ToHexStringLower(System.Security.Cryptography.RandomNumberGenerator.GetBytes(32));
                    var configured = await WifiProvisioner.ConfigureAsync(command.Port!, command.Ssid!, command.Password!, generated);
                    configured.Save(); wifiSettings = configured; wifiHost.Text = configured.Host;
                    var configuredInfo = await DeviceHttp.GetInfoAsync(configured);
                    if (configuredInfo.DeviceId != configured.DeviceId) throw new IOException("Проверьте IP-адрес устройства.");
                    mode.SelectedIndex = 1; await ConnectWifiAsync(); break;
                case "wifiPair":
                    Disconnect("Проверка сопряжения…");
                    var settings = new WifiSettings(command.Host!, command.Key!, "");
                    var info = await DeviceHttp.GetInfoAsync(settings);
                    Disconnect("Сопряжение"); wifiSettings = settings with { DeviceId = info.DeviceId }; wifiSettings.Save();
                    wifiHost.Text = settings.Host; mode.SelectedIndex = 1; await ConnectWifiAsync(); break;
                case "enableAp":
                    Disconnect("Включение точки настройки"); await WifiProvisioner.EnableApAsync(command.Port!);
                    notice.Text = "Данные подключения к точке настройки появятся на экране устройства."; break;
                case "ota": await UpdateFirmwareAsync(); break;
            }
            dashboard.Reply(command.RequestId, true);
        }
        catch (Exception ex) { notice.Text = ex.Message; dashboard.Reply(command.RequestId, false, ex.Message); }
        finally { if (exclusive) webBusy = false; await RefreshAsync(); PublishDashboard(); }
    }

    private static string FormatTime(double seconds)
    {
        var value = TimeSpan.FromSeconds(Math.Max(0, seconds));
        return value.TotalHours >= 1 ? value.ToString(@"h\:mm\:ss") : value.ToString(@"m\:ss");
    }

    private static string Limit(string text, int maximum = 256) => text.Length <= maximum ? text : text[..maximum];

    private void RefreshMixer()
    {
        mixer.Update(mixerAudio.Read());
        updatingChannels = true;
        try
        {
            var current = channels.Items.Cast<MixerChannel>().ToArray();
            if (!current.SequenceEqual(mixer.Channels))
            {
                channels.BeginUpdate(); channels.Items.Clear(); channels.Items.AddRange(mixer.Channels.Cast<object>().ToArray()); channels.EndUpdate();
            }
            channels.SelectedIndex = mixer.Index;
        }
        finally { updatingChannels = false; }
    }

    private void CancelIcon()
    {
        iconCancellation?.Cancel(); iconCancellation?.Dispose(); iconCancellation = null;
    }

    private void ScheduleIcon(MixerChannel selected)
    {
        bool same = iconTaskTarget == selected.Id && iconTaskEpoch == active.Generation;
        if (same && iconTask is { IsCompleted: false }) return;
        if (iconDelivery.ShouldWaitForAck()) return;
        if (same && DateTime.UtcNow - iconLastSent < TimeSpan.FromMilliseconds(500)) return;
        CancelIcon(); iconCancellation = new();
        iconTaskTarget = selected.Id; iconTaskEpoch = active.Generation;
        iconLastSent = DateTime.UtcNow;
        iconTask = SendIconAsync(selected, active, active.Generation, iconCancellation.Token);
    }

    private async Task SendIconAsync(MixerChannel selected, IDeviceConnection source, long epoch, CancellationToken cancellation)
    {
        bool Current() => !cancellation.IsCancellationRequested && !closing && ready && ReferenceEquals(active, source) && source.Generation == epoch && selected.Id == mixer.Selected.Id;
        try
        {
            await Task.Yield();
            if (!Current()) return;
            var reference = selected.Id == "master" ? null : mixerAudio.IconPath(selected.Id);
            var icon = await Task.Run(() => icons.Get(selected.Id, reference), cancellation);
            if (!Current()) return;
            if (!iconDelivery.NeedsSend(selected.Id, icon.Hash)) return;
            var wire = IconWirePayload.Create(icon.Pixels, IconWirePayload.SupportsFirmware(connectedFirmware));
            var transfer = iconDelivery.BeginTransfer();
            Send(new { type = "icon_begin", version = 1, target = selected.Id, value = icon.Hash, transfer, bytes = icon.Pixels.Length, width = AppIconService.Size, height = AppIconService.Size,
                encoding = wire.Encoding, encodedBytes = wire.Data.Length });
            for (int offset = 0; offset < wire.Data.Length; offset += 768)
            {
                if (source is UsbConnection) await Task.Delay(12, cancellation);
                // Yield for UI commands/ACKs without paying Windows' ~15ms
                // timer quantum on every eight Wi-Fi frames. TCP supplies backpressure.
                else if (offset % (768 * 8) == 0) await Task.Yield();
                if (!Current() || !iconDelivery.NeedsSend(selected.Id, icon.Hash)) return;
                Send(new { type = "icon_chunk", version = 1, target = selected.Id, value = icon.Hash, transfer, offset,
                    data = Convert.ToBase64String(wire.Data, offset, Math.Min(768, wire.Data.Length - offset)) });
            }
            if (Current()) Send(new { type = "icon_end", version = 1, target = selected.Id, value = icon.Hash, transfer });
        }
        catch (OperationCanceledException) { }
        catch (Exception ex) { if (Current()) notice.Text = "Значок: " + ex.Message; }
    }

    private void RefreshPorts()
    {
        var selected = ports.SelectedItem as string ?? initialPort;
        ports.Items.Clear(); ports.Items.AddRange(SerialPort.GetPortNames().Order().Cast<object>().ToArray());
        if (selected is not null && ports.Items.Contains(selected)) ports.SelectedItem = selected;
        else if (ports.Items.Count > 0) ports.SelectedIndex = 0;
    }

    private void ToggleConnection()
    {
        if (active.IsOpen) { Disconnect("Устройство отключено"); return; }
        if (ports.SelectedItem is not string name) { connection.Text = "Выберите COM-порт"; return; }
        try
        {
            active = usb; usb.Open(name); ready = false; connect.Text = "Отключить"; ports.Enabled = false;
            handshakeDeadline = DateTime.UtcNow.AddSeconds(10);
            connection.Text = name + " открыт · ожидаем hello v1 от прошивки";
            Send(new { type = "hello", version = 1, app = "Waveshare.Companion" });
        }
        catch (Exception ex) { Disconnect("Не удалось открыть порт: " + ex.Message); }
    }

    private void Send(object message)
    {
        try { active.Send(message); }
        catch (Exception ex) { Disconnect("Связь потеряна: " + ex.Message, false); }
    }

    private void Disconnect(string message, bool manual = true)
    {
        profileSender.Cancel(); acknowledgedProfileHash = "";
        CancelIcon();
        if (manual) wifiWanted = false;
        reconnectAfter = DateTime.UtcNow.AddSeconds(3);
        ready = false;
        deviceBrightness = null;
        deviceSleepSeconds = null;
        batteryPercent=null; externalPower=null;
        deviceHapticsEnabled = deviceHapticsAvailable = deviceDisplaySleeping = null;
        try { active.Dispose(); } catch (IOException) { }
        connect.Text = "Подключить"; ports.Enabled = true; connection.Text = message;
    }

    private async Task ConnectWifiAsync()
    {
        if (connectingWifi || closing || updating) return;
        if (wifiSettings is null) { notice.Text = "Сначала нажмите «Настроить Wi-Fi»."; return; }
        connectingWifi = true; wifiWanted = true; active = wifi; ready = false;
        handshakeDeadline = DateTime.UtcNow.AddSeconds(12);
        connect.Text = "Отключить"; connect.Enabled = mode.Enabled = false;
        connection.Text = "Подключение по Wi-Fi к " + wifiHost.Text + "…";
        try
        {
            var settings = wifiSettings with { Host = wifiHost.Text.Trim() };
            await wifi.OpenAsync(settings.Host, settings.Key);
            wifiSettings = settings; settings.Save();
            // If hello was posted while awaiting OpenAsync, the normal event sets ready.
        }
        catch (Exception ex) { Disconnect("Wi-Fi: " + ex.Message + " · повтор через 3 с", false); }
        finally { connectingWifi = false; connect.Enabled = mode.Enabled = true; }
    }

    private async Task SetupWifiAsync()
    {
        if (connectingWifi || updating) return;
        Disconnect("Настройка Wi-Fi");
        using var dialog = new WifiSetupForm(wifiSettings);
        if (dialog.ShowDialog(this) != DialogResult.OK || dialog.Result is null) return;
        wifiSettings = dialog.Result; wifiHost.Text = wifiSettings.Host; mode.SelectedIndex = 1;
        await ConnectWifiAsync();
    }

    private async Task UpdateFirmwareAsync()
    {
        if (updating || connectingWifi) return;
        if (wifiSettings is null || mode.SelectedIndex != 1 || !ready) { notice.Text = "Для OTA сначала подключитесь к устройству по Wi-Fi."; return; }
        using var picker = new OpenFileDialog { Filter = "Прошивка приложения (*.bin)|*.bin", Title = "Выберите MediaKnob.ino.bin",
            InitialDirectory = Path.GetFullPath(Path.Combine(AppContext.BaseDirectory, "../firmware")) };
        if (picker.ShowDialog(this) != DialogResult.OK) return;
        updating = true; notice.Text = "Загружаю обновление… Не отключайте питание устройства.";
        mode.Enabled = connect.Enabled = wifiHost.Enabled = false;
        try
        {
            await DeviceHttp.UploadAsync(wifiSettings, picker.FileName);
            Disconnect("Прошивка загружена · ожидаем перезапуск", false);
            wifiWanted = true; reconnectAfter = DateTime.UtcNow.AddSeconds(6);
            notice.Text = "Обновление принято. Приложение подключится повторно после перезапуска.";
        }
        catch (Exception ex) { notice.Text = "OTA: " + ex.Message; }
        finally { updating = false; mode.Enabled = connect.Enabled = wifiHost.Enabled = true; }
    }
}


