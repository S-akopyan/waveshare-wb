namespace Waveshare.Core;

// Windows may acknowledge a command before GSMTC reports its new status.
public sealed class PlaybackIntent
{
    private string? session;
    private bool? desired;
    private DateTimeOffset expires;

    public string Resolve(string sessionId, string observed, DateTimeOffset now)
    {
        if (session != sessionId || now >= expires) Reset();
        if (desired is not bool target) return observed;
        var expected = target ? "Playing" : "Paused";
        // Retain the latest intent briefly even after a matching sample: an older
        // pause/play notification can still arrive after a newer command.
        return expected;
    }

    public bool Next(string sessionId, string observed, DateTimeOffset now) => Resolve(sessionId, observed, now) != "Playing";
    public void Accepted(string sessionId, bool playing, DateTimeOffset now)
    { session = sessionId; desired = playing; expires = now.AddSeconds(3); }
    public void Reset() { session = null; desired = null; }
}
