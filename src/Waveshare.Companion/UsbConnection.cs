using System.IO.Ports;
using System.Text;
using System.Text.Json;
using Waveshare.Core;

namespace Waveshare.Companion;

public sealed class UsbConnection : IDeviceConnection
{
    private SerialPort? port;
    private readonly object gate = new();
    private LineFramer framer = new();
    private long generation;
    public long Generation => Interlocked.Read(ref generation);
    public bool IsOpen => port?.IsOpen == true;
    public event Action<long, DeviceCommand>? CommandReceived;
    public event Action<long, string>? Failed;

    public void Open(string name)
    {
        Dispose();
        framer = new();
        var candidate = new SerialPort(name, 115200) { Encoding = Encoding.UTF8, NewLine = "\n", DtrEnable = false,
            RtsEnable = false, ReadTimeout = 300, WriteTimeout = 300 };
        try
        {
            candidate.Open();
            port = candidate;
            candidate.DataReceived += OnData;
        }
        catch { candidate.Dispose(); throw; }
    }

    private void OnData(object sender, SerialDataReceivedEventArgs args)
    {
        long sourceGeneration = -1;
        try
        {
            IReadOnlyList<string> lines;
            lock (gate)
            {
                if (!ReferenceEquals(sender, port) || port?.IsOpen != true) return;
                sourceGeneration = Generation;
                lines = framer.Feed(port.ReadExisting());
            }
            foreach (var line in lines)
                if (DeviceCommand.Parse(line) is { } command) CommandReceived?.Invoke(sourceGeneration, command);
        }
        catch (Exception ex) when (ex is IOException or InvalidOperationException or UnauthorizedAccessException)
        { Failed?.Invoke(sourceGeneration, ex.Message); }
    }

    public void Send(object message)
    {
        lock (gate)
        {
            if (port?.IsOpen == true) port.WriteLine(JsonSerializer.Serialize(message));
        }
    }

    public void Dispose()
    {
        SerialPort? old;
        lock (gate) { Interlocked.Increment(ref generation); old = port; port = null; }
        if (old is null) return;
        old.DataReceived -= OnData;
        old.Dispose();
    }
}
