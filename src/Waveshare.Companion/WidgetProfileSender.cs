using Waveshare.Core;

namespace Waveshare.Companion;

public sealed class WidgetProfileSender
{
    private TaskCompletionSource<string>? pending;
    private string transfer = "", hash = "";

    public bool Handle(DeviceCommand command)
    {
        if (command.Type is not ("profile_ack" or "profile_error")) return false;
        if (command.Transfer != transfer || pending is null) return true;
        if (command.Type == "profile_error") pending.TrySetException(new IOException(command.Value ?? "Устройство отклонило профиль."));
        else if (command.Value == hash) pending.TrySetResult(hash);
        return true;
    }

    public void Cancel() { pending?.TrySetCanceled(); }

    public async Task<string> SendAsync(IDeviceConnection connection, byte[] payload)
    {
        if (pending is { Task.IsCompleted: false }) throw new IOException("Передача профиля уже выполняется.");
        var epoch = connection.Generation;
        transfer = Guid.NewGuid().ToString("N"); hash = WidgetProfile.Hash16(payload);
        pending = new(TaskCreationOptions.RunContinuationsAsynchronously);
        var completion = pending;
        try
        {
            connection.Send(new { type = "profile_begin", version = 1, bytes = payload.Length, value = hash, transfer });
            for (int offset = 0; offset < payload.Length; offset += 768)
            {
                if (!connection.IsOpen || connection.Generation != epoch) throw new IOException("Соединение изменилось во время передачи профиля.");
                connection.Send(new { type = "profile_chunk", version = 1, value = hash, transfer, offset,
                    data = Convert.ToBase64String(payload, offset, Math.Min(768, payload.Length - offset)) });
                await Task.Delay(connection is UsbConnection ? 12 : 1);
            }
            connection.Send(new { type = "profile_end", version = 1, value = hash, transfer });
            return await completion.Task.WaitAsync(TimeSpan.FromSeconds(12));
        }
        finally { if (ReferenceEquals(pending, completion)) pending = null; }
    }
}
