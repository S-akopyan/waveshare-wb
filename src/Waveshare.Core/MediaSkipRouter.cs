namespace Waveshare.Core;

public enum MediaSkipRoute { Unavailable, Session, SystemKey }

public static class MediaSkipRouter
{
    public static ushort VirtualKey(string command) => command switch { "next" => 0xB0, "previous" => 0xB1, _ => 0 };

    public static async Task<MediaSkipRoute> SendAsync(string command, Func<string, Task<bool>> requestSession, Func<ushort, bool> sendKey)
    {
        var key = VirtualKey(command);
        if (key == 0) return MediaSkipRoute.Unavailable;
        if (sendKey(key)) return MediaSkipRoute.SystemKey;
        return await requestSession(command) ? MediaSkipRoute.Session : MediaSkipRoute.Unavailable;
    }
}
