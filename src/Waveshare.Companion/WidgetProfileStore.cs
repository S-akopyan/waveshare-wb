using System.Security.Cryptography;
using System.Text;
using Waveshare.Core;

namespace Waveshare.Companion;

public sealed class WidgetProfileStore
{
    private static string FileName(string deviceId, string category) => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
        "WaveshareCompanion", category, Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(deviceId))) + ".dat");

    public static WidgetProfileEnvelope? Load(string deviceId)
    {
        var bytes = LoadProtected(deviceId, "profiles");
        return bytes == null ? null : WidgetProfile.DeserializeEnvelope(bytes);
    }

    public static void Save(string deviceId, WidgetProfile profile, BrokerConfiguration broker) =>
        SaveProtected(deviceId, "profiles", profile.SerializeEnvelope(broker));

    internal static byte[]? LoadProtected(string deviceId, string category)
    {
        var path = FileName(deviceId, category);
        if (!File.Exists(path)) return null;
        return ProtectedData.Unprotect(File.ReadAllBytes(path), null, DataProtectionScope.CurrentUser);
    }

    internal static void SaveProtected(string deviceId, string category, byte[]? payload)
    {
        var path = FileName(deviceId, category);
        if (payload == null) { if (File.Exists(path)) File.Delete(path); return; }
        var encrypted = ProtectedData.Protect(payload, null, DataProtectionScope.CurrentUser);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        var temporary = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            File.WriteAllBytes(temporary, encrypted);
            if (File.Exists(path)) File.Replace(temporary, path, null);
            else File.Move(temporary, path);
        }
        finally { if (File.Exists(temporary)) File.Delete(temporary); }
    }
}
