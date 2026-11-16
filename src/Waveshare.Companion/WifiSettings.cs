using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace Waveshare.Companion;

public sealed record WifiSettings(string Host, string Key, string DeviceId)
{
    private static string PathName => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "WaveshareCompanion", "wifi.dat");
    public static WifiSettings? Load()
    {
        try
        {
            var clear = ProtectedData.Unprotect(File.ReadAllBytes(PathName), null, DataProtectionScope.CurrentUser);
            return JsonSerializer.Deserialize<WifiSettings>(clear);
        }
        catch (Exception ex) when (ex is IOException or CryptographicException or JsonException) { return null; }
    }
    public void Save()
    {
        Directory.CreateDirectory(Path.GetDirectoryName(PathName)!);
        var bytes = ProtectedData.Protect(Encoding.UTF8.GetBytes(JsonSerializer.Serialize(this)), null, DataProtectionScope.CurrentUser);
        File.WriteAllBytes(PathName, bytes);
    }
}
