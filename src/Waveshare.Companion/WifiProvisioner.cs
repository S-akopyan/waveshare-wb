using System.Diagnostics;
using System.IO.Ports;
using System.Text;
using System.Text.Json;

namespace Waveshare.Companion;

public static class WifiProvisioner
{
    public static Task<WifiSettings> ConfigureAsync(string portName, string ssid, string password, string key) => Task.Run(() =>
    {
        using var port = new SerialPort(portName, 115200) { Encoding = Encoding.UTF8, NewLine = "\n", DtrEnable = false,
            RtsEnable = false, ReadTimeout = 500, WriteTimeout = 1000 };
        port.Open();
        port.WriteLine(JsonSerializer.Serialize(new { type = "wifi_config", version = 1, ssid, password, key }));
        var watch = Stopwatch.StartNew();
        while (watch.Elapsed < TimeSpan.FromSeconds(40))
        {
            string line; try { line = port.ReadLine(); } catch (TimeoutException) { continue; }
            try
            {
                using var doc = JsonDocument.Parse(line); var root = doc.RootElement;
                if (!root.TryGetProperty("type", out var type) || type.GetString() != "wifi_status") continue;
                var status = root.GetProperty("status").GetString();
                if (status == "connected") return new WifiSettings(root.GetProperty("ip").GetString()!, key, root.GetProperty("deviceId").GetString()!);
                if (status == "invalid_config") throw new IOException("Проверьте название сети и пароль (8–63 символа либо пустой для открытой сети).");
                if (status == "connection_failed") throw new IOException("Не удалось войти в Wi-Fi. Проверьте пароль и доступность сети 2,4 ГГц.");
            }
            catch (JsonException) { }
        }
        throw new IOException("Устройство не подключилось за 40 секунд. Проверьте COM-порт, прошивку и сеть 2,4 ГГц.");
    });

    public static Task EnableApAsync(string name) => Task.Run(() =>
    {
        using var port = new SerialPort(name, 115200) { WriteTimeout = 1000, DtrEnable = false, RtsEnable = false };
        port.Open(); port.WriteLine("{\"type\":\"wifi_ap\",\"version\":1}");
        Thread.Sleep(300);
    });
}
