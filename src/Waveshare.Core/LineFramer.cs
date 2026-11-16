using System.Text;

namespace Waveshare.Core;

public sealed class LineFramer
{
    public const int MaxLength = 4096;
    private readonly StringBuilder pending = new();
    private bool dropping;

    public IReadOnlyList<string> Feed(string chunk)
    {
        var lines = new List<string>();
        foreach (var c in chunk)
        {
            if (c == '\n')
            {
                if (!dropping && pending.Length > 0) lines.Add(pending.ToString().TrimEnd('\r'));
                pending.Clear();
                dropping = false;
            }
            else if (!dropping)
            {
                if (pending.Length >= MaxLength) { pending.Clear(); dropping = true; }
                else pending.Append(c);
            }
        }
        return lines;
    }
}
