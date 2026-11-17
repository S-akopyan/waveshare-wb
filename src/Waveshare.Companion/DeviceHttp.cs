using System.Net.Http.Headers;
using System.Text.Json;

namespace Waveshare.Companion;

public sealed record DeviceInfo(string DeviceId, string Firmware, int OtaMaxSize, string RunningPartition,
    int IconX = 0, int IconY = 0, int IconWidth = 0, int IconHeight = 0, int IconZoom = 0,
    string IconTarget = "", string IconHash = "", int IconCacheCount = 0, int ArcRotation = 0, int ArcColor = 0,
    int ArcStart = 0, int ArcEnd = 0, int ArcMode = 0, int ArcValue = 0, int ArcIndicatorStart = 0, int ArcIndicatorEnd = 0, int Brightness = 0, bool TransportMenuVisible = false,
    int MediaButtonSize = 0, int MediaButtonHitSize = 0);

public static class DeviceHttp
{
    private static HttpClient Client() => new(new HttpClientHandler { AllowAutoRedirect = false, UseProxy = false })
    { Timeout = TimeSpan.FromSeconds(90) };

    private static HttpRequestMessage Request(HttpMethod method, WifiSettings settings, string path)
    {
        var request = new HttpRequestMessage(method, new UriBuilder("http", settings.Host, 18790, path).Uri);
        request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", settings.Key);
        return request;
    }

    public static async Task<DeviceInfo> GetInfoAsync(WifiSettings settings)
    {
        using var client = Client(); using var request = Request(HttpMethod.Get, settings, "/info");
        using var response = await client.SendAsync(request).WaitAsync(TimeSpan.FromSeconds(8));
        if (response.StatusCode == System.Net.HttpStatusCode.Unauthorized) throw new IOException("Неверный код сопряжения.");
        response.EnsureSuccessStatusCode();
        using var json = JsonDocument.Parse(await response.Content.ReadAsStringAsync());
        var root = json.RootElement;
        if (root.GetProperty("chip").GetString() != "esp32s3") throw new IOException("Это устройство не является MediaKnob ESP32-S3.");
        int Number(string field) => root.TryGetProperty(field, out var value) ? value.GetInt32() : 0;
        string Text(string field) => root.TryGetProperty(field, out var value) ? value.GetString() ?? "" : "";
        return new(root.GetProperty("deviceId").GetString()!, root.GetProperty("firmware").GetString()!, root.GetProperty("otaMaxSize").GetInt32(), root.GetProperty("runningPartition").GetString()!,
            Number("iconX"), Number("iconY"), Number("iconWidth"), Number("iconHeight"), Number("iconZoom"),
            Text("iconTarget"), Text("iconHash"), Number("iconCacheCount"), Number("arcRotation"), Number("arcColor"),
            Number("arcStart"), Number("arcEnd"), Number("arcMode"), Number("arcValue"), Number("arcIndicatorStart"), Number("arcIndicatorEnd"), Number("brightness"),
            root.TryGetProperty("transportMenuVisible", out var menu) && menu.ValueKind == JsonValueKind.True,
            Number("mediaButtonSize"), Number("mediaButtonHitSize"));
    }

    public static async Task UploadAsync(WifiSettings settings, string file)
    {
        var info = await GetInfoAsync(settings);
        if (settings.DeviceId != info.DeviceId) throw new IOException("Адрес принадлежит другому устройству. Выполните сопряжение заново.");
        await using var stream = File.OpenRead(file);
        if (stream.Length < 32 || stream.Length > info.OtaMaxSize) throw new IOException("Размер файла не подходит для OTA. Выберите образ приложения, а не merged/bootloader.");
        var header = new byte[24]; await stream.ReadExactlyAsync(header);
        if (header[0] != 0xe9 || header[12] != 9 || header[13] != 0) throw new IOException("Выберите образ приложения для ESP32-S3.");
        stream.Position = 0;
        using var client = Client(); using var request = Request(HttpMethod.Post, settings, "/update");
        using var form = new MultipartFormDataContent();
        var body = new StreamContent(stream); body.Headers.ContentType = new MediaTypeHeaderValue("application/octet-stream");
        form.Add(body, "firmware", "MediaKnob.bin"); request.Content = form;
        using var response = await client.SendAsync(request);
        if (!response.IsSuccessStatusCode || (await response.Content.ReadAsStringAsync()).Trim() != "OK")
            throw new IOException("Устройство отклонило обновление. Текущая прошивка продолжает работать.");
    }
}
