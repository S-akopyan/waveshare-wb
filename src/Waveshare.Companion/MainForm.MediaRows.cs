using System.Globalization;
using System.Text;
using Waveshare.Core;

namespace Waveshare.Companion;

public sealed partial class MainForm
{
    private (string Title, string Artist)? lastMediaText;
    private string mediaTitle = "", mediaArtist = "", mediaTextKey = "";
    private (string Key, IDeviceConnection Connection, long Generation)? mediaRowsScheduled;
    private Task? mediaRowsTask;
    private string? mediaRowTransfer;
    private TaskCompletionSource? mediaRowAck;

    private static string PanelText(string text)
    {
        var result = new StringBuilder();
        var elements = StringInfo.GetTextElementEnumerator(text);
        var bytes = 0;
        while (elements.MoveNext())
        {
            var element = elements.GetTextElement();
            bytes += Encoding.UTF8.GetByteCount(element);
            if (bytes > 600 || result.Length + element.Length > 256) break;
            result.Append(element.Any(char.IsControl) ? " " : element);
        }
        return result.ToString();
    }

    private void UpdateMediaText()
    {
        if (state.Playback == "Closed")
        {
            lastMediaText = null;
            mediaTitle = mediaArtist = mediaTextKey = "";
            return;
        }
        var metadata = (state.Title, state.Artist);
        if (lastMediaText == metadata) return;
        lastMediaText = metadata;
        mediaTitle = PanelText(metadata.Title);
        mediaArtist = PanelText(metadata.Artist);
        mediaTextKey = Guid.NewGuid().ToString("N")[..16];
    }

    private void ScheduleMediaRows()
    {
        if (mediaTextKey.Length == 0 || mediaRowsTask is { IsCompleted: false } || !dashboard.IsReady ||
            !TryGetWidgetFirmwareVersion(out var version) || version < new Version(0, 19, 24)) return;
        var delivery = (Key: mediaTextKey, Connection: active, Generation: active.Generation);
        if (mediaRowsScheduled == delivery) return;
        mediaRowsScheduled = delivery;
        mediaRowsTask = SendMediaRowsAsync(delivery.Key, mediaTitle, mediaArtist, delivery.Connection, delivery.Generation);
    }

    private void AcknowledgeMediaRow(string? transfer)
    {
        if (transfer != null && transfer == mediaRowTransfer) mediaRowAck?.TrySetResult();
    }

    private async Task SendMediaRowsAsync(string key, string title, string artist, IDeviceConnection connection, long generation)
    {
        bool Current() => !closing && ready && key == mediaTextKey &&
            ReferenceEquals(connection, active) && connection.Generation == generation;
        try
        {
            var rows = await dashboard.RenderMediaRowsAsync(title, artist);
            for (int row = 0; row < Math.Min(rows.Length, 2) && Current(); row++)
            {
                if (rows[row] is not { } encoded) continue;
                var pixels = Convert.FromBase64String(encoded);
                if (pixels.Length != (row == 0 ? 260 : 252) * 24 * 2) continue;
                for (int attempt = 0; attempt < 2 && Current(); attempt++)
                {
                    var transfer = Guid.NewGuid().ToString("N");
                    var acknowledgement = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
                    mediaRowTransfer = transfer;
                    mediaRowAck = acknowledgement;
                    for (int offset = 0; offset < pixels.Length && Current(); offset += 768)
                    {
                        if (connection is UsbConnection) await Task.Delay(12);
                        else if (offset % (768 * 4) == 0) await Task.Yield();
                        if (!Current()) return;
                        Send(new { type = "media_text", version = 1, key, row, transfer, offset,
                            data = Convert.ToBase64String(pixels, offset, Math.Min(768, pixels.Length - offset)) });
                        if (acknowledgement.Task.IsCompleted) break;
                    }
                    if (!Current()) return;
                    try { await acknowledgement.Task.WaitAsync(TimeSpan.FromMilliseconds(900)); break; }
                    catch (TimeoutException) { }
                }
            }
        }
        catch (Exception ex) when (ex is InvalidOperationException or System.Runtime.InteropServices.COMException or FormatException or System.Text.Json.JsonException)
        {
            if (Current()) notice.Text = "Строки мультимедиа: " + ex.Message;
        }
        finally { mediaRowTransfer = null; mediaRowAck = null; }
    }
}
