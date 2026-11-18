using System.IO.Ports;
using System.Security.Cryptography;
using System.Text;
using Waveshare.Core;

namespace Waveshare.Companion;

public sealed class WifiSetupForm : Form
{
    private readonly TextBox ssid = new() { Dock = DockStyle.Fill, MaxLength = 32 };
    private readonly TextBox password = new() { Dock = DockStyle.Fill, UseSystemPasswordChar = true, MaxLength = 63 };
    private readonly ComboBox port = new() { Dock = DockStyle.Fill, DropDownStyle = ComboBoxStyle.DropDownList };
    private readonly TextBox host = new() { Dock = DockStyle.Fill };
    private readonly TextBox key = new() { Dock = DockStyle.Fill, UseSystemPasswordChar = true, MaxLength = 64 };
    private readonly Label status = new() { Dock = DockStyle.Fill, Text = "ПК и устройство должны быть в одной локальной сети.", AutoEllipsis = true };
    public WifiSettings? Result { get; private set; }
    private bool working;

    public WifiSetupForm(WifiSettings? saved)
    {
        Text = "Настройка Wi-Fi и сопряжение"; ClientSize = new Size(590, 535); StartPosition = FormStartPosition.CenterParent;
        Font = new Font("Segoe UI", 10); FormBorderStyle = FormBorderStyle.FixedDialog; MaximizeBox = false; MinimizeBox = false;
        var tabs = new TabControl { Dock = DockStyle.Top, Height = 445 };
        var usbTab = new TabPage("Настроить через USB"); var manualTab = new TabPage("Уже настроено / через точку доступа");
        tabs.TabPages.AddRange([usbTab, manualTab]);
        var usbRows = CreateLayout(); usbTab.Controls.Add(usbRows);
        Add(usbRows, "COM-порт устройства", port); Add(usbRows, "Wi-Fi 2,4 ГГц · название сети", ssid); Add(usbRows, "Пароль сети", password);
        var configure = new Button { Text = "Сохранить сеть и подключить", Dock = DockStyle.Fill, Height = 36 };
        usbRows.Controls.Add(configure);
        var ap = new Button { Text = "Включить точку настройки на устройстве", Dock = DockStyle.Fill, Height = 36 }; usbRows.Controls.Add(ap);
        usbRows.Controls.Add(new Label { Text = "Пароль сети передаётся по USB и сохраняется только на устройстве.\nПосле настройки кабель может использоваться только для питания.", AutoSize = true });
        var manualRows = CreateLayout(); manualTab.Controls.Add(manualRows);
        manualRows.Controls.Add(new Label { Text = "Подключитесь телефоном к MediaKnob-XXXX. Пароль виден на экране устройства. Откройте http://192.168.4.1:18790, введите сеть и скопируйте код сопряжения. Затем укажите IP устройства из вашей сети и код ниже.", AutoSize = true, MaximumSize = new Size(510, 0) });
        Add(manualRows, "IP-адрес устройства в домашней сети", host); Add(manualRows, "Код сопряжения (64 символа)", key);
        var pair = new Button { Text = "Проверить и сохранить сопряжение", Dock = DockStyle.Fill, Height = 36 }; manualRows.Controls.Add(pair);
        status.Padding = new Padding(18); Controls.Add(status); Controls.Add(tabs);
        port.Items.AddRange(SerialPort.GetPortNames().Order().Cast<object>().ToArray());
        if (port.Items.Contains("COM3")) port.SelectedItem = "COM3"; else if (port.Items.Count > 0) port.SelectedIndex = 0;
        if (saved is not null) { host.Text = saved.Host; key.Text = saved.Key; }
        configure.Click += async (_, _) => await WorkAsync(async () =>
        {
            if (port.SelectedItem is not string name) throw new IOException("Выберите COM-порт.");
            if (Encoding.UTF8.GetByteCount(ssid.Text) is < 1 or > 32) throw new IOException("Название сети должно занимать 1–32 байта UTF-8.");
            status.Text = "Подключаю устройство к сети… Это может занять до 40 секунд.";
            var generated = Convert.ToHexStringLower(RandomNumberGenerator.GetBytes(32));
            var configured = await WifiProvisioner.ConfigureAsync(name, ssid.Text, password.Text, generated);
            password.Clear();
            // Keep recovery information even if the router isolates Wi-Fi from Ethernet.
            configured.Save(); host.Text = configured.Host; key.Text = configured.Key;
            var info = await DeviceHttp.GetInfoAsync(configured);
            if (info.DeviceId != configured.DeviceId) throw new IOException("Адрес устройства изменился. Проверьте IP на экране.");
            Result = configured; DialogResult = DialogResult.OK; Close();
        });
        pair.Click += async (_, _) => await WorkAsync(async () =>
        {
            if (!PairingProof.IsKey(key.Text.Trim())) throw new IOException("Скопируйте полный код сопряжения из веб-страницы устройства.");
            var settings = new WifiSettings(host.Text.Trim(), key.Text.Trim(), "");
            var info = await DeviceHttp.GetInfoAsync(settings);
            Result = settings with { DeviceId = info.DeviceId }; Result.Save(); DialogResult = DialogResult.OK; Close();
        });
        ap.Click += async (_, _) => await WorkAsync(async () =>
        {
            if (port.SelectedItem is not string name) throw new IOException("Выберите COM-порт.");
            await WifiProvisioner.EnableApAsync(name);
            status.Text = "Точка настройки включена. Данные подключения появятся на экране устройства."; tabs.SelectedTab = manualTab;
        });
        FormClosing += (_, e) => { if (working) e.Cancel = true; };
    }

    private async Task WorkAsync(Func<Task> action)
    {
        if (working) return; working = true;
        try { await action(); }
        catch (Exception ex) { status.Text = ex.Message; }
        finally { working = false; if (Result is not null) { DialogResult = DialogResult.OK; Close(); } }
    }

    private static TableLayoutPanel CreateLayout() => new() { Dock = DockStyle.Fill, ColumnCount = 1, Padding = new Padding(18), AutoScroll = true };
    private static void Add(TableLayoutPanel rows, string text, Control input)
    { rows.Controls.Add(new Label { Text = text, AutoSize = true, Margin = new Padding(0, 8, 0, 4) }); rows.Controls.Add(input); }
}
