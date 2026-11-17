using System.Diagnostics;
using System.Runtime.InteropServices;
using NAudio.CoreAudioApi;
using NAudio.CoreAudioApi.Interfaces;
using Waveshare.Core;

namespace Waveshare.Companion;

public sealed class AppMixerService
{
    private readonly AudioService master = new();
    private readonly Dictionary<string, string> iconPaths = new();
    public string? IconPath(string id) => iconPaths.GetValueOrDefault(id);

    public IReadOnlyList<MixerChannel> Read()
    {
        var result = new List<MixerChannel>();
        try { var state = master.Read(); result.Add(new("master", "Общая громкость", state.Volume, state.Muted, true)); }
        catch (COMException) { result.Add(new("master", "Общая громкость", null, false, false)); }
        var snapshots = new List<AudioSessionSnapshot>();
        VisitSessions((session, identity, name, path) =>
        {
            var volume = session.SimpleAudioVolume;
            snapshots.Add(new(identity, name, (int)Math.Round(volume.Volume * 100), volume.Mute));
            var icon = session.IconPath;
            if (!string.IsNullOrWhiteSpace(icon) || path is not null) iconPaths[MixerChannels.IdFor(identity)] = string.IsNullOrWhiteSpace(icon) ? path! : icon;
        });
        result.AddRange(MixerChannels.Group(snapshots));
        return result;
    }

    public void SetVolume(string id, int volume)
    {
        if (id == "master") { master.SetVolume(volume); return; }
        var changed = 0;
        VisitSessions((session, identity, _, _) =>
        {
            if (MixerChannels.IdFor(identity) != id) return;
            session.SimpleAudioVolume.Volume = Math.Clamp(volume, 0, 100) / 100f; changed++;
        });
        if (changed == 0) throw new IOException("Выбранное приложение больше не имеет аудиосессии.");
    }

    public void SetMute(string id, bool muted)
    {
        if (id == "master") { if (master.Read().Muted != muted) master.ToggleMute(); return; }
        var changed = 0;
        VisitSessions((session, identity, _, _) =>
        {
            if (MixerChannels.IdFor(identity) != id) return;
            session.SimpleAudioVolume.Mute = muted; changed++;
        });
        if (changed == 0) throw new IOException("Выбранное приложение больше не имеет аудиосессии.");
    }

    private static void VisitSessions(Action<AudioSessionControl, string, string, string?> visit)
    {
        using var enumerator = new MMDeviceEnumerator();
        foreach (var device in enumerator.EnumerateAudioEndPoints(DataFlow.Render, DeviceState.Active))
        {
            using (device)
            {
                try
                {
                    var manager = device.AudioSessionManager;
                    manager.RefreshSessions();
                    var sessions = manager.Sessions;
                    for (int i = 0; i < sessions.Count; i++)
                    {
                        using var session = sessions[i];
                        try
                        {
                            if (session.State == AudioSessionState.AudioSessionStateExpired || session.IsSystemSoundsSession) continue;
                            if (!WindowsMixerVisibility.IsVisible(session)) continue;
                            var pid = session.GetProcessID;
                            if (pid == 0) continue;
                            using var process = Process.GetProcessById((int)pid);
                            var name = process.ProcessName;
                            string? path = null;
                            try { path = process.MainModule?.FileName; } catch (Exception ex) when (ex is System.ComponentModel.Win32Exception or InvalidOperationException) { }
                            var displayName = name.ToLowerInvariant() switch
                            {
                                "chrome" => "Google Chrome", "msedge" => "Microsoft Edge", "firefox" => "Firefox", "discord" => "Discord", _ => name
                            };
                            if (displayName == name && path is not null)
                            {
                                try
                                {
                                    var product = FileVersionInfo.GetVersionInfo(path).ProductName;
                                    displayName = !string.IsNullOrWhiteSpace(product) ? product.Trim() :
                                        !string.IsNullOrWhiteSpace(process.MainWindowTitle) ? process.MainWindowTitle : name;
                                }
                                catch (Exception ex) when (ex is IOException or System.ComponentModel.Win32Exception) { }
                            }
                            visit(session, path ?? name, displayName, path);
                        }
                        catch (Exception ex) when (ex is COMException or ArgumentException or InvalidOperationException or System.ComponentModel.Win32Exception) { /* Session/process may disappear between enumeration and read. */ }
                    }
                }
                catch (COMException) { /* A disconnected endpoint must not hide other applications. */ }
            }
        }
    }
}
