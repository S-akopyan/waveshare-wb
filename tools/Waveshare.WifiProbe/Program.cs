using Waveshare.Companion;
using Waveshare.Core;
using System.Security.Cryptography;

var settings = WifiSettings.Load() ?? throw new Exception("Enter network settings in Companion first.");
var info = await DeviceHttp.GetInfoAsync(settings);
if (info.DeviceId != settings.DeviceId) throw new Exception("Device identity changed.");
Console.WriteLine($"PASS: authenticated HTTP info, {info.Firmware}, partition {info.RunningPartition}");
if (args.Contains("--diagnose"))
{
    using var socket = new System.Net.Sockets.TcpClient();
    await socket.ConnectAsync(settings.Host, 18789).WaitAsync(TimeSpan.FromSeconds(5));
    using var reader = new StreamReader(socket.GetStream());
    var line = await reader.ReadLineAsync().WaitAsync(TimeSpan.FromSeconds(8));
    using var document = System.Text.Json.JsonDocument.Parse(line ?? "{}");
    Console.WriteLine("TCP first message: " + document.RootElement.GetProperty("type").GetString());
    return;
}
using (var client = new HttpClient(new HttpClientHandler { UseProxy = false }))
{
    var response = await client.GetAsync($"http://{settings.Host}:18790/info");
    if (response.StatusCode != System.Net.HttpStatusCode.Unauthorized) throw new Exception("Unauthenticated info was accepted.");
    Console.WriteLine("PASS: reject unauthenticated HTTP request");
    using var request = new HttpRequestMessage(HttpMethod.Post, $"http://{settings.Host}:18790/update");
    using var form = new MultipartFormDataContent(); form.Add(new ByteArrayContent(new byte[128]), "firmware", "invalid.bin"); request.Content = form;
    response = await client.SendAsync(request);
    if (response.StatusCode != System.Net.HttpStatusCode.Unauthorized) throw new Exception("Unauthenticated update was accepted.");
    Console.WriteLine("PASS: reject unauthenticated OTA");
}
using (var wifi = new WifiConnection())
{
    var hello = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
    var iconAccepted = new TaskCompletionSource<string>(TaskCreationOptions.RunContinuationsAsynchronously);
    wifi.CommandReceived += (_, command) => { if (command.Type == "hello") hello.TrySetResult(); if (command.Type == "icon_ack") iconAccepted.TrySetResult(command.Value!); };
    await wifi.OpenAsync(settings.Host, settings.Key);
    await hello.Task.WaitAsync(TimeSpan.FromSeconds(8));
    wifi.Send(new { type = "state", version = 1, volume = 45, muted = false, title = "Проверка Wi-Fi", artist = "MediaKnob", playback = "Paused", position = 15, duration = 120,
        mixerId = "app:0123456789abcdef", mixerName = "Проверка микшера", mixerIndex = 2, mixerCount = 6, mixerAvailable = true, mixerRequest = 0 });
    Console.WriteLine("PASS: mutual HMAC TCP authentication and state write");
    if (info.Firmware.Contains("0.3.") || info.Firmware.Contains("0.4.") || info.Firmware.Contains("0.5.") || info.Firmware.Contains("0.6.") || info.Firmware.Contains("0.7.") || info.Firmware.Contains("0.8."))
    {
        var pixels = new AppIconService().Get("master", Path.Combine(Environment.SystemDirectory, "SndVol.exe")).Pixels;
        int size = AppIconService.Size;
        if (!info.Firmware.Contains("0.5.") && !info.Firmware.Contains("0.6.") && !info.Firmware.Contains("0.7.") && !info.Firmware.Contains("0.8."))
        {
            int legacySize = info.Firmware.Contains("0.3.") ? 48 : 96;
            var legacy = new byte[legacySize * legacySize * 2];
            for (int y = 0; y < legacySize; y++) for (int x = 0; x < legacySize; x++)
                Array.Copy(pixels, ((y * AppIconService.Size / legacySize) * AppIconService.Size + x * AppIconService.Size / legacySize) * 2, legacy, (y * legacySize + x) * 2, 2);
            pixels = legacy; size = legacySize;
        }
        var hash = Convert.ToHexStringLower(SHA256.HashData(pixels))[..16];
        wifi.Send(new { type = "icon_begin", version = 1, target = "app:0123456789abcdef", value = hash, bytes = pixels.Length, width = size, height = size });
        for (int offset = 0; offset < pixels.Length; offset += 768)
        {
            await Task.Delay(2);
            wifi.Send(new { type = "icon_chunk", version = 1, target = "app:0123456789abcdef", value = hash, offset,
                data = Convert.ToBase64String(pixels, offset, Math.Min(768, pixels.Length - offset)) });
        }
        wifi.Send(new { type = "icon_end", version = 1, target = "app:0123456789abcdef", value = hash });
        if (await iconAccepted.Task.WaitAsync(TimeSpan.FromSeconds(5)) != hash) throw new Exception("Icon integrity check failed on device.");
        Console.WriteLine("PASS: Windows icon streamed to device and SHA256 acknowledged");
        if (info.Firmware.Contains("0.5.") || info.Firmware.Contains("0.6.") || info.Firmware.Contains("0.7.") || info.Firmware.Contains("0.8."))
        {
            var geometry = await DeviceHttp.GetInfoAsync(settings);
            if (geometry.IconX != 20 || geometry.IconY != 20 || geometry.IconWidth != 320 || geometry.IconHeight != 320 || geometry.IconZoom != 256)
                throw new Exception($"Incorrect physical icon geometry: ({geometry.IconX},{geometry.IconY}), {geometry.IconWidth}x{geometry.IconHeight}, zoom {geometry.IconZoom}");
            Console.WriteLine("PASS: device image exactly centered at (20,20), 320x320, native 1:1 pixels");
        }
    }
}
if (args.Length == 2 && args[0] == "--ota")
{
    await DeviceHttp.UploadAsync(settings, args[1]);
    Console.WriteLine("PASS: OTA upload accepted");
    var rebooted = false;
    for (var i = 0; i < 20; i++)
    {
        await Task.Delay(2000);
        try
        {
            var after = await DeviceHttp.GetInfoAsync(settings);
            if (after.DeviceId == info.DeviceId && after.RunningPartition != info.RunningPartition)
            { Console.WriteLine($"PASS: OTA rebooted to {after.RunningPartition}"); rebooted = true; break; }
        }
        catch (Exception) { }
    }
    if (!rebooted) throw new Exception("OTA activation was not confirmed.");
    using var reconnected = new WifiConnection();
    await reconnected.OpenAsync(settings.Host, settings.Key);
    Console.WriteLine("PASS: TCP reconnect after OTA with saved pairing");
}


