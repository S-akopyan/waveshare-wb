using System.Net.Sockets;
using System.Text;
using System.Text.Json;
using System.Security.Cryptography;

namespace Waveshare.Core;

public sealed class WifiConnection : IDeviceConnection
{
    private readonly object gate = new();
    private TcpClient? client;
    private CancellationTokenSource? lifetime;
    private long generation;
    private bool authenticated;
    public long Generation => Interlocked.Read(ref generation);
    public bool IsOpen { get { lock (gate) return client is not null && authenticated; } }
    public event Action<long, DeviceCommand>? CommandReceived;
    public event Action<long, string>? Failed;

    public async Task OpenAsync(string host, string key, int port = 18789)
    {
        if (!PairingProof.IsKey(key)) throw new ArgumentException("Код сопряжения должен содержать 64 шестнадцатеричных символа.");
        Dispose();
        var sourceGeneration = Generation;
        var cancellation = new CancellationTokenSource();
        var candidate = new TcpClient { NoDelay = true, SendTimeout = 500 };
        lock (gate) { lifetime = cancellation; client = candidate; }
        var handshake = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        try
        {
            using var timeout = CancellationTokenSource.CreateLinkedTokenSource(cancellation.Token);
            timeout.CancelAfter(TimeSpan.FromSeconds(8));
            await candidate.ConnectAsync(host, port, timeout.Token);
            _ = ReadLoopAsync(candidate, sourceGeneration, key, cancellation.Token, handshake);
            await handshake.Task.WaitAsync(timeout.Token);
        }
        catch
        {
            lock (gate) if (sourceGeneration == Generation) Dispose();
            throw;
        }
    }

    private async Task ReadLoopAsync(TcpClient socket, long epoch, string key, CancellationToken cancellation,
        TaskCompletionSource handshake)
    {
        try
        {
            using var reader = new StreamReader(socket.GetStream(), new UTF8Encoding(false, true));
            var framer = new LineFramer(); var buffer = new char[2048];
            bool challengeSeen = false, accepted = false;
            string expectedDeviceProof = "";
            while (!cancellation.IsCancellationRequested)
            {
                var count = await reader.ReadAsync(buffer.AsMemory(), cancellation);
                if (count == 0) throw new IOException("Устройство закрыло Wi-Fi-соединение.");
                foreach (var line in framer.Feed(new string(buffer, 0, count)))
                {
                    if (!accepted)
                    {
                        using var doc = JsonDocument.Parse(line);
                        var root = doc.RootElement;
                        var type = root.GetProperty("type").GetString();
                        if (root.GetProperty("version").GetInt32() != 1) throw new IOException("Несовместимый протокол Wi-Fi.");
                        if (!challengeSeen && type == "challenge")
                        {
                            var nonce = root.GetProperty("nonce").GetString() ?? "";
                            if (nonce.Length != 32 || !nonce.All(Uri.IsHexDigit)) throw new IOException("Некорректный запрос сопряжения.");
                            challengeSeen = true;
                            var clientNonce = Convert.ToHexStringLower(RandomNumberGenerator.GetBytes(16));
                            var challenge = nonce + ":" + clientNonce;
                            expectedDeviceProof = PairingProof.Compute(key, "device:" + challenge);
                            Write(socket, new { type = "auth", version = 1, clientNonce, proof = PairingProof.Compute(key, "client:" + challenge) });
                            continue;
                        }
                        if (!challengeSeen || type != "hello" || !root.GetProperty("authenticated").GetBoolean())
                            throw new IOException("Устройство не подтвердило сопряжение.");
                        var deviceProof = root.GetProperty("proof").GetString() ?? "";
                        if (!CryptographicOperations.FixedTimeEquals(Encoding.ASCII.GetBytes(deviceProof), Encoding.ASCII.GetBytes(expectedDeviceProof)))
                            throw new IOException("Устройство не подтвердило ключ сопряжения.");
                        lock (gate)
                        {
                            if (Generation != epoch) return;
                            authenticated = accepted = true;
                        }
                        handshake.TrySetResult();
                    }
                    if (DeviceCommand.Parse(line) is { } command) CommandReceived?.Invoke(epoch, command);
                }
            }
        }
        catch (Exception ex) when (ex is not OutOfMemoryException)
        {
            handshake.TrySetException(new IOException("Wi-Fi: соединение или сопряжение не удалось.", ex));
            lock (gate)
            {
                if (Generation != epoch) return;
                authenticated = false; client = null;
                socket.Dispose();
            }
            if (!cancellation.IsCancellationRequested) Failed?.Invoke(epoch, "Wi-Fi: соединение потеряно или ключ сопряжения неверен.");
        }
    }

    private void Write(TcpClient socket, object message)
    {
        var bytes = Encoding.UTF8.GetBytes(JsonSerializer.Serialize(message) + "\n");
        lock (gate) socket.GetStream().Write(bytes);
    }

    public void Send(object message)
    {
        lock (gate)
        {
            if (client is null || !authenticated) throw new IOException("Wi-Fi не подключён.");
            Write(client, message);
        }
    }

    public void Dispose()
    {
        lock (gate)
        {
            Interlocked.Increment(ref generation);
            authenticated = false;
            lifetime?.Cancel(); lifetime?.Dispose(); lifetime = null;
            client?.Dispose(); client = null;
        }
    }
}
