namespace Waveshare.Core;

public interface IDeviceConnection : IDisposable
{
    long Generation { get; }
    bool IsOpen { get; }
    event Action<long, DeviceCommand>? CommandReceived;
    event Action<long, string>? Failed;
    void Send(object message);
}
