using System.Runtime.InteropServices;

namespace Waveshare.Companion;

public static class WindowsMediaKeys
{
    public static bool Send(ushort key)
    {
        if (key is not (0xB0 or 0xB1)) return false;
        var inputs = new[] {
            new Input { Type = 1, Data = new InputData { Keyboard = new KeyboardInput { VirtualKey = key } } },
            new Input { Type = 1, Data = new InputData { Keyboard = new KeyboardInput { VirtualKey = key, Flags = 2 } } }
        };
        var inserted = SendInput((uint)inputs.Length, inputs, Marshal.SizeOf<Input>());
        // Once key-down was delivered, never dispatch a second skip through SMTC.
        if (inserted == 1) SendInput(1, [inputs[1]], Marshal.SizeOf<Input>());
        return inserted > 0;
    }

    // Include the full native union so INPUT has the required 40-byte x64 layout.
    [StructLayout(LayoutKind.Sequential)]
    private struct Input { public uint Type; public InputData Data; }
    [StructLayout(LayoutKind.Explicit)]
    private struct InputData {
        [FieldOffset(0)] public KeyboardInput Keyboard;
        [FieldOffset(0)] public MouseInput Mouse;
    }
    [StructLayout(LayoutKind.Sequential)]
    private struct KeyboardInput { public ushort VirtualKey, ScanCode; public uint Flags, Time; public UIntPtr ExtraInfo; }
    [StructLayout(LayoutKind.Sequential)]
    private struct MouseInput { public int X, Y; public uint MouseData, Flags, Time; public UIntPtr ExtraInfo; }
    [DllImport("user32.dll", SetLastError = true)]
    private static extern uint SendInput(uint count, [In] Input[] inputs, int size);
}
