using Waveshare.Companion;

internal static class Program
{
    [STAThread]
    private static void Main(string[] args)
    {
        ApplicationConfiguration.Initialize();
        using var form = new Form { Opacity = 0, ShowInTaskbar = false };
        form.Shown += async (_, _) =>
        {
            var service = new MediaService { Diagnostics = Console.WriteLine }; var observer = new MediaService();
            string? original = null;
            string? originalApp = null;
            try
            {
                await service.InitializeAsync(); await observer.InitializeAsync();
                var before = (await observer.ReadAsync(false)).State;
                if (before.Playback is not ("Playing" or "Paused")) throw new Exception("No controllable media session.");
                original = before.Playback;
                originalApp = before.App;
                Console.WriteLine("Initial playback=" + original);
                if (args.Contains("--skip"))
                {
                    var nativeInput = typeof(WindowsMediaKeys).GetNestedType("Input", System.Reflection.BindingFlags.NonPublic)!;
                    if (System.Runtime.InteropServices.Marshal.SizeOf(nativeInput) != (IntPtr.Size == 8 ? 40 : 28)) throw new Exception("Native INPUT layout is invalid.");
                    foreach (var command in new[] { "next", "previous" })
                    {
                        if (!await service.ExecuteAsync(command)) throw new Exception("Windows did not accept " + command);
                        Console.WriteLine("PASS: " + command + " delivered; " + service.LastResultMessage);
                        await Task.Delay(250);
                    }
                    return;
                }
                var result = await Task.WhenAll(Enumerable.Range(0, 4).Select(_ => service.ExecuteAsync("play_pause")));
                if (!result.All(accepted => accepted)) throw new Exception("Player rejected one or more commands.");
                await Task.Delay(1500);
                var after = (await observer.ReadAsync(false)).State;
                Console.WriteLine("Final playback=" + after.Playback);
                if (before.App != after.App || original != after.Playback) throw new Exception("Four rapid taps did not preserve actual player state.");
                Console.WriteLine("PASS: four concurrent play/pause requests serialize and preserve actual Windows playback state");
            }
            catch (Exception ex) { Environment.ExitCode = 1; Console.WriteLine("FAIL: " + ex.Message); }
            finally
            {
                if (original is not null)
                {
                    var actual = (await observer.ReadAsync(false)).State;
                    if (actual.App == originalApp && actual.Playback is "Playing" or "Paused" && actual.Playback != original)
                        await observer.ExecuteAsync("play_pause");
                }
                form.Close();
            }
        };
        Application.Run(form);
    }
}
