using System.Security.Cryptography;
using System.Text;

namespace Waveshare.Core;

public sealed record AudioSessionSnapshot(string Identity, string Name, int Volume, bool Muted);
public sealed record MixerChannel(string Id, string Name, int? Volume, bool Muted, bool Available)
{
    public override string ToString() => Name + (Available ? "" : " · недоступно");
}

public static class MixerChannels
{
    public static string IdFor(string identity) => "app:" + Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(identity.ToLowerInvariant())))[..16];
    public static IReadOnlyList<MixerChannel> Group(IEnumerable<AudioSessionSnapshot> sessions) => sessions
        .GroupBy(s => s.Identity, StringComparer.OrdinalIgnoreCase)
        .Select(g => new MixerChannel(IdFor(g.Key), g.First().Name, g.Max(s => Math.Clamp(s.Volume, 0, 100)), g.All(s => s.Muted), true))
        .OrderBy(c => c.Name, StringComparer.OrdinalIgnoreCase).ThenBy(c => c.Id, StringComparer.Ordinal).ToArray();
}

public sealed class MixerSelection
{
    private List<MixerChannel> channels = [new("master", "Общая громкость", null, false, false)];
    public IReadOnlyList<MixerChannel> Channels => channels;
    public MixerChannel Selected { get; private set; } = new("master", "Общая громкость", null, false, false);
    public int Index => channels.FindIndex(c => c.Id == Selected.Id);

    public void Update(IEnumerable<MixerChannel> current)
    {
        channels = current.DistinctBy(c => c.Id).ToList();
        if (channels.All(c => c.Id != Selected.Id)) channels.Add(Selected with { Available = false, Volume = null });
        Selected = channels.First(c => c.Id == Selected.Id);
    }

    public void Move(int delta)
    {
        if (channels.Count == 0) return;
        var index = Index;
        for (int count = 0; count < channels.Count; count++)
        {
            index = (index + Math.Sign(delta) + channels.Count) % channels.Count;
            if (channels[index].Available) { Selected = channels[index]; return; }
        }
    }

    public void Select(string id) { if (channels.Find(c => c.Id == id) is { } found) Selected = found; }
    public bool CanControl(string? id) => id == Selected.Id && Selected.Available;
}
