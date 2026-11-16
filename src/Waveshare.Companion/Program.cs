using System.Text.Json;

namespace Waveshare.Companion;

internal static class Program
{
    [STAThread]
    private static void Main(string[] args)
    {
        ApplicationConfiguration.Initialize();
        if (args.Length == 2 && args[0] == "--smoke-test")
        {
            // Run on a WinForms context so WinRT continuations have a message pump.
            using var probe = new Form { ShowInTaskbar = false, Opacity = 0 };
            probe.Shown += async (_, _) =>
            {
                var report = new Dictionary<string, object>();
                try { var audio = new AudioService().Read(); report["audio"] = new { audio.Volume, audio.Muted }; }
                catch (Exception ex) { report["audioError"] = ex.ToString(); }
                try { report["mixer"] = new AppMixerService().Read(); }
                catch (Exception ex) { report["mixerError"] = ex.ToString(); }
                try
                {
                    var media = new MediaService();
                    await media.InitializeAsync();
                    var result = await media.ReadAsync(false);
                    report["media"] = result.State;
                }
                catch (Exception ex) { report["mediaError"] = ex.ToString(); }
                report["ports"] = System.IO.Ports.SerialPort.GetPortNames();
                File.WriteAllText(args[1], JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
                Environment.ExitCode = report.Keys.Any(k => k.EndsWith("Error")) ? 1 : 0;
                probe.Close();
            };
            Application.Run(probe);
            return;
        }
        Application.Run(new MainForm(args.Length == 2 && args[0] == "--connect" ? args[1] : args.Contains("--wifi") ? "wifi" : null,
            args.Contains("--setup-wifi"), Array.IndexOf(args, "--ui-report") is var reportIndex && reportIndex >= 0 && reportIndex + 1 < args.Length ? args[reportIndex + 1] : null));
    }
}
