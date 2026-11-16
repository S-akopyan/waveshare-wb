using System.Diagnostics;
using System.IO.Ports;
using System.Text;
using System.Text.Json;

var portName = args.FirstOrDefault() ?? "COM3";
using var port = new SerialPort(portName, 115200) { DtrEnable = false, RtsEnable = false,
    ReadTimeout = 500, WriteTimeout = 500, Encoding = Encoding.UTF8, NewLine = "\n" };
port.Open();
void Send(object message) => port.WriteLine(JsonSerializer.Serialize(message));
JsonElement? WaitFor(string type, int seconds = 10)
{
    var watch = Stopwatch.StartNew();
    while (watch.Elapsed.TotalSeconds < seconds)
    {
        string line;
        try { line = port.ReadLine(); } catch (TimeoutException) { continue; }
        try
        {
            using var doc = JsonDocument.Parse(line);
            if (doc.RootElement.TryGetProperty("type", out var field) && field.GetString() == type)
                return doc.RootElement.Clone();
        }
        catch (JsonException) { }
    }
    return null;
}
void Require(bool condition, string name)
{
    if (!condition) throw new Exception("FAIL: " + name);
    Console.WriteLine("PASS: " + name);
}
Send(new { type = "hello", version = 1 });
var hello = WaitFor("hello");
Require(hello?.GetProperty("version").GetInt32() == 1, "firmware handshake v1 on " + portName);
Console.WriteLine(hello);
Send(new { type = "state", version = 1, volume = 37, muted = false,
    title = "Проверка USB", artist = "Waveshare · Кириллица", playback = "Paused", position = 12, duration = 120 });
Send(new { type = "ping", version = 1 });
var pong = WaitFor("pong");
Require(pong?.GetProperty("online").GetBoolean() == true && pong?.GetProperty("volume").GetInt32() == 37, "firmware accepts state");
Send(new { type = "state", version = 1, volume = 43, muted = false,
    title = new string('Я', 256), artist = new string('Ю', 256), playback = "Playing", position = 12, duration = 120 });
Send(new { type = "ping", version = 1 });
pong = WaitFor("pong");
Require(pong?.GetProperty("volume").GetInt32() == 43, "long escaped Cyrillic metadata over USB");
// Neither oversized input nor invalid JSON may change the last accepted state.
port.Write(new string('x', 5000) + "\n{broken\n");
Send(new { type = "state", version = 2, volume = 99 });
Send(new { type = "ping", version = 1 });
pong = WaitFor("pong");
Require(pong?.GetProperty("volume").GetInt32() == 43, "recover after oversized/malformed/incompatible input");
Send(new { type = "state", version = 1, volume = 150, muted = true, playback = "Stopped" });
Send(new { type = "ping", version = 1 });
pong = WaitFor("pong");
Require(pong?.GetProperty("volume").GetInt32() == 100, "volume clamp");
Thread.Sleep(6000);
Send(new { type = "ping", version = 1 });
pong = WaitFor("pong");
Require(pong?.GetProperty("online").GetBoolean() == false, "offline after missing state heartbeat");
Console.WriteLine("Device verification complete. Probe changed display data only; no PC media commands were sent.");
