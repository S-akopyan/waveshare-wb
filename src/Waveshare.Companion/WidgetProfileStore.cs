using System.Security.Cryptography;
using System.Text;
using Waveshare.Core;

namespace Waveshare.Companion;

public sealed class WidgetProfileStore
{
    private static string FileName(string deviceId) => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
        "WaveshareCompanion", "profiles", Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(deviceId))) + ".dat");

    public static WidgetProfileEnvelope? Load(string deviceId)
    {
        var path = FileName(deviceId);
        if (!File.Exists(path)) return null;
        var bytes = ProtectedData.Unprotect(File.ReadAllBytes(path), null, DataProtectionScope.CurrentUser);
        return WidgetProfile.DeserializeEnvelope(bytes);
    }

    public static void Save(string deviceId, WidgetProfile profile, BrokerConfiguration broker)
    {
        var payload = profile.SerializeEnvelope(broker);
        var encrypted = ProtectedData.Protect(payload, null, DataProtectionScope.CurrentUser);
        var path = FileName(deviceId); Directory.CreateDirectory(Path.GetDirectoryName(path)!);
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
