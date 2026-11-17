using NAudio.CoreAudioApi;
using Waveshare.Companion;
using Waveshare.Core;

// Creates silent, never-started streams belonging only to this diagnostic process.
// Does not change other applications or the endpoint master volume.
using var enumerator = new MMDeviceEnumerator();
using var device = enumerator.GetDefaultAudioEndpoint(DataFlow.Render, Role.Multimedia);
using var hiddenClient = device.AudioClient;
using var visibleClient = device.AudioClient;
var hiddenId = Guid.NewGuid(); var visibleId = Guid.NewGuid();
hiddenClient.Initialize(AudioClientShareMode.Shared, (AudioClientStreamFlags)0x20000000, 1000000, 0, hiddenClient.MixFormat, hiddenId);
device.AudioSessionManager.RefreshSessions();
using var hidden = Find(hiddenId);
var mixer = new AppMixerService();
var channelId = MixerChannels.IdFor(Environment.ProcessPath!);
Check(mixer.Read().All(c => c.Id != channelId), "application with only a hidden session does not appear");
visibleClient.Initialize(AudioClientShareMode.Shared, 0, 1000000, 0, visibleClient.MixFormat, visibleId);
device.AudioSessionManager.RefreshSessions();
using var visible = Find(visibleId);
hidden.SimpleAudioVolume.Volume = .9f;
visible.SimpleAudioVolume.Volume = .65f;
Console.WriteLine($"Hidden options={WindowsMixerVisibility.ReadDisplayOptions(hidden):X8}; visible options={WindowsMixerVisibility.ReadDisplayOptions(visible):X8}");
var channel = mixer.Read().Single(c => c.Id == channelId);
foreach (var endpoint in enumerator.EnumerateAudioEndPoints(DataFlow.Render, DeviceState.Active))
using (endpoint)
{
    endpoint.AudioSessionManager.RefreshSessions();
    var all = Enumerable.Range(0, endpoint.AudioSessionManager.Sessions.Count).Select(i => endpoint.AudioSessionManager.Sessions[i]).ToArray();
    try
    {
        foreach (var session in all.Where(s => s.GetProcessID != 0 && (WindowsMixerVisibility.ReadDisplayOptions(s).GetValueOrDefault() & 0x20200000) != 0))
        {
            using var process = System.Diagnostics.Process.GetProcessById((int)session.GetProcessID);
            var identity = process.MainModule?.FileName;
            if (identity is null || all.Any(s => s.GetProcessID == session.GetProcessID && (WindowsMixerVisibility.ReadDisplayOptions(s).GetValueOrDefault() & 0x20200000) == 0)) continue;
            Check(mixer.Read().All(c => c.Id != MixerChannels.IdFor(identity)), $"session hidden by Windows Settings is absent: {process.ProcessName}");
        }
    }
    finally { foreach (var session in all) session.Dispose(); }
}
Check(channel.Volume == 65, "hidden session does not contribute to the application volume; inactive visible session remains");
mixer.SetVolume(channelId, 44);
Check(Math.Abs(visible.SimpleAudioVolume.Volume - .44f) < .001 && Math.Abs(hidden.SimpleAudioVolume.Volume - .9f) < .001, "volume command changes only visible sessions");
mixer.SetMute(channelId, true);
Check(visible.SimpleAudioVolume.Mute && !hidden.SimpleAudioVolume.Mute, "mute command changes only visible sessions");
Console.WriteLine("Visible applications: " + string.Join(", ", mixer.Read().Where(c => c.Id != channelId).Select(c => c.Name)));

AudioSessionControl Find(Guid id)
{
    for (int i = 0; i < device.AudioSessionManager.Sessions.Count; i++)
    {
        var session = device.AudioSessionManager.Sessions[i];
        if (session.GetSessionIdentifier.Contains(id.ToString(), StringComparison.OrdinalIgnoreCase)) return session;
        session.Dispose();
    }
    throw new Exception("Test session was not enumerated: " + id);
}
void Check(bool condition, string name)
{
    if (!condition) throw new Exception("FAIL: " + name);
    Console.WriteLine("PASS: " + name);
}
