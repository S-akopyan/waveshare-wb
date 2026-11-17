using Windows.Media.Control;
using Waveshare.Core;

namespace Waveshare.Companion;

public sealed record MediaState(string Title, string Artist, string Playback, string App, double Position, double Duration);

public sealed class MediaService
{
    public Action<string>? Diagnostics { get; set; }
    public string? LastResultMessage { get; private set; }
    private GlobalSystemMediaTransportControlsSessionManager? manager;
    private readonly SemaphoreSlim gate = new(1, 1);
    private readonly PlaybackIntent intent = new();
    private GlobalSystemMediaTransportControlsSession? Session => manager?.GetCurrentSession();

    public async Task InitializeAsync() => manager = await GlobalSystemMediaTransportControlsSessionManager.RequestAsync();

    public async Task<(MediaState State, Image? Cover)> ReadAsync(bool loadCover)
    {
        await gate.WaitAsync();
        try { return await ReadCoreAsync(loadCover); }
        finally { gate.Release(); }
    }

    private async Task<(MediaState State, Image? Cover)> ReadCoreAsync(bool loadCover)
    {
        var session = Session;
        if (session is null) { intent.Reset(); return (new("Нет активного проигрывателя", "Запустите музыку или видео", "Closed", "", 0, 0), null); }
        var props = await session.TryGetMediaPropertiesAsync();
        var info = session.GetPlaybackInfo();
        var timeline = session.GetTimelineProperties();
        var duration = Math.Max(0, (timeline.EndTime - timeline.StartTime).TotalSeconds);
        var position = (timeline.Position - timeline.StartTime).TotalSeconds;
        if (info.PlaybackStatus == GlobalSystemMediaTransportControlsSessionPlaybackStatus.Playing)
            position += Math.Max(0, (DateTimeOffset.UtcNow - timeline.LastUpdatedTime).TotalSeconds) * (info.PlaybackRate ?? 1);
        Image? cover = null;
        if (loadCover && props.Thumbnail is not null)
        {
            try
            {
                using var stream = await props.Thumbnail.OpenReadAsync();
                if (stream.Size <= 8 * 1024 * 1024)
                {
                    using var reader = new Windows.Storage.Streams.DataReader(stream);
                    await reader.LoadAsync((uint)stream.Size);
                    var bytes = new byte[(int)stream.Size];
                    reader.ReadBytes(bytes);
                    using var memory = new MemoryStream(bytes);
                    using var original = Image.FromStream(memory);
                    cover = new Bitmap(original, 240, 240);
                }
            }
            catch (Exception ex) when (ex is not OutOfMemoryException) { /* Artwork is optional. */ }
        }
        var playback = intent.Resolve(session.SourceAppUserModelId, info.PlaybackStatus.ToString(), DateTimeOffset.UtcNow);
        return (new(props.Title, props.Artist, playback, session.SourceAppUserModelId,
            Math.Clamp(position, 0, duration), duration), cover);
    }

    public async Task<bool> ExecuteAsync(string command)
    {
        await gate.WaitAsync();
        try { LastResultMessage = null; return await ExecuteCoreAsync(command); }
        finally { gate.Release(); }
    }

    private async Task<bool> ExecuteCoreAsync(string command)
    {
        var session = Session;
        if (command is "next" or "previous")
        {
            intent.Reset();
            var route = await MediaSkipRouter.SendAsync(command, async requested =>
            {
                if (session is null) return false;
                try { return requested == "next" ? await session.TrySkipNextAsync() : await session.TrySkipPreviousAsync(); }
                catch (Exception ex) when (ex is System.Runtime.InteropServices.COMException or InvalidOperationException) { return false; }
            }, WindowsMediaKeys.Send);
            LastResultMessage = route switch {
                MediaSkipRoute.Session => "Команда передана проигрывателю",
                MediaSkipRoute.SystemKey => command == "next" ? "Windows отправлена медиаклавиша «Далее»" : "Windows отправлена медиаклавиша «Назад»",
                _ => "Windows не приняла медиакоманду"
            };
            Diagnostics?.Invoke($"skip={command}, route={route}");
            return route != MediaSkipRoute.Unavailable;
        }
        if (session is null) return false;
        var info = session.GetPlaybackInfo();
        var controls = info.Controls;
        if (command == "play_pause")
        {
            var target = intent.Next(session.SourceAppUserModelId, info.PlaybackStatus.ToString(), DateTimeOffset.UtcNow);
            Diagnostics?.Invoke($"toggle observed={info.PlaybackStatus}, target={(target ? "Playing" : "Paused")}, play={controls.IsPlayEnabled}, pause={controls.IsPauseEnabled}, toggle={controls.IsPlayPauseToggleEnabled}");
            // Explicit play/pause preserves the parity of fast taps while status lags.
            var accepted = target && controls.IsPlayEnabled ? await session.TryPlayAsync()
                : !target && controls.IsPauseEnabled ? await session.TryPauseAsync()
                : controls.IsPlayPauseToggleEnabled && await session.TryTogglePlayPauseAsync();
            if (accepted) intent.Accepted(session.SourceAppUserModelId, target, DateTimeOffset.UtcNow);
            Diagnostics?.Invoke($"accepted={accepted}, after={session.GetPlaybackInfo().PlaybackStatus}");
            if (!accepted) return false;
            // GSMTC's async result means queued, not applied. Do not dispatch the
            // next toggle while controls/status still describe the previous one.
            var expected = target ? GlobalSystemMediaTransportControlsSessionPlaybackStatus.Playing : GlobalSystemMediaTransportControlsSessionPlaybackStatus.Paused;
            for (var attempt = 0; attempt < 60; attempt++)
            {
                if (session.GetPlaybackInfo().PlaybackStatus == expected)
                { Diagnostics?.Invoke($"confirmed={expected}, wait={attempt * 25}ms"); return true; }
                await Task.Delay(25);
            }
            intent.Reset(); Diagnostics?.Invoke("confirmation timed out");
            return false;
        }
        intent.Reset();
        return false;
    }
}
