using System.Diagnostics;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using NAudio.CoreAudioApi;
using NAudio.CoreAudioApi.Interfaces;

namespace Waveshare.Companion;

public static class WindowsMixerVisibility
{
    // Windows 11 AudioHandlers!AppList::GetSessionInfo tests this exact mask:
    // documented DISPLAY_HIDE plus the internal 0x00200000 exclusion bit.
    // Realtek's session carries the latter, not DISPLAY_HIDE.
    private const uint HiddenFromSettings = 0x20200000;
    private static int unavailableReported;

    public static bool IsVisible(AudioSessionControl session) =>
        (ReadDisplayOptions(session).GetValueOrDefault() & HiddenFromSettings) == 0;

    public static uint? ReadDisplayOptions(AudioSessionControl session)
    {
        try
        {
            var native = (IAudioSessionControlInternal)NativeControl(session);
            Marshal.ThrowExceptionForHR(native.GetDisplayOptions(out var options));
            return options;
        }
        catch (Exception ex) when (ex is InvalidCastException or COMException or MissingFieldException)
        {
            // This Windows interface is internal. Preserve ordinary applications
            // if a future Windows/NAudio version does not expose the capability.
            if (Interlocked.Exchange(ref unavailableReported, 1) == 0)
                Trace.WriteLine($"Audio session visibility is unavailable: {ex.Message}");
            return null;
        }
    }

    // Adapter for the pinned NAudio 2.2.1 wrapper, which has no native accessor.
    [UnsafeAccessor(UnsafeAccessorKind.Field, Name = "audioSessionControlInterface")]
    private static extern ref IAudioSessionControl NativeControl(AudioSessionControl session);

    // Extends IAudioSessionControl2. IID and slots were verified against the
    // installed Microsoft AudioSes.dll symbols and with DISPLAY_HIDE test streams.
    // Keep the full inherited ABI here; COM interface inheritance alone does not
    // reproduce these slots for classic .NET COM interop.
    [ComImport, Guid("1167B081-0746-45F0-9ECD-97CC50DE3A1F")]
    [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IAudioSessionControlInternal
    {
        void GetState(out AudioSessionState state);
        void GetDisplayName([MarshalAs(UnmanagedType.LPWStr)] out string name);
        void SetDisplayName([MarshalAs(UnmanagedType.LPWStr)] string name, ref Guid context);
        void GetIconPath([MarshalAs(UnmanagedType.LPWStr)] out string path);
        void SetIconPath([MarshalAs(UnmanagedType.LPWStr)] string path, ref Guid context);
        void GetGroupingParam(out Guid grouping);
        void SetGroupingParam(ref Guid grouping, ref Guid context);
        void RegisterAudioSessionNotification(IAudioSessionEvents notifications);
        void UnregisterAudioSessionNotification(IAudioSessionEvents notifications);
        void GetSessionIdentifier([MarshalAs(UnmanagedType.LPWStr)] out string identifier);
        void GetSessionInstanceIdentifier([MarshalAs(UnmanagedType.LPWStr)] out string identifier);
        [PreserveSig] int GetProcessId(out uint pid);
        [PreserveSig] int IsSystemSoundsSession();
        void SetDuckingPreference([MarshalAs(UnmanagedType.Bool)] bool optOut);
        void GetLastActivation(out double time);
        void GetLastInactivation(out double time);
        [PreserveSig] int GetDisplayOptions(out uint options);
    }
}
