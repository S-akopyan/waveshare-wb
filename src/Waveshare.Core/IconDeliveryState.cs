namespace Waveshare.Core;

public sealed class IconDeliveryState
{
    private string target = "", acknowledged = "", transfer = "";
    private DateTimeOffset transferStarted;
    public void Select(string selected)
    {
        if (target == selected) return;
        target = selected; acknowledged = transfer = "";
    }
    public string BeginTransfer(DateTimeOffset? startedAt = null)
    { transferStarted = startedAt ?? DateTimeOffset.UtcNow; return transfer = Guid.NewGuid().ToString("N"); }
    public bool ShouldWaitForAck(DateTimeOffset? now = null) => transfer.Length > 0 && acknowledged.Length == 0 &&
        (now ?? DateTimeOffset.UtcNow) - transferStarted < TimeSpan.FromSeconds(8);
    public void Acknowledge(string selected, string hash, string? token)
    { if (target == selected && transfer.Length > 0 && token == transfer) acknowledged = hash; }
    public bool NeedsSend(string selected, string hash) => target != selected || acknowledged != hash;
    public void Reset() { target = acknowledged = transfer = ""; }
}
