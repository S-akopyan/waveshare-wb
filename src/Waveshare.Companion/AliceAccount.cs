using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace Waveshare.Companion;

internal sealed record AliceAccount(string ClientId, string Token, string Credential, string KeyHash)
{
    public override string ToString() => "AliceAccount { [redacted] }";

    internal static AliceAccount Create(string clientId, string token, string pairingKey)
    {
        if (token.Length is < 1 or > 512 || token.Any(c => c is < '!' or > '~'))
            throw new IOException("Яндекс вернул токен неподдерживаемого формата.");
        var clear = Encoding.ASCII.GetBytes(token);
        var key = Convert.FromHexString(pairingKey);
        try
        {
            var envelope = new byte[28 + clear.Length];
            var nonce = envelope.AsSpan(0, 12);
            RandomNumberGenerator.Fill(nonce);
            using var aes = new AesGcm(key, 16);
            aes.Encrypt(nonce, clear, envelope.AsSpan(28), envelope.AsSpan(12, 16));
            return new(clientId, token, Convert.ToHexStringLower(envelope), Fingerprint(key));
        }
        finally { CryptographicOperations.ZeroMemory(clear); CryptographicOperations.ZeroMemory(key); }
    }

    internal bool MatchesKey(string pairingKey)
    {
        var key = Convert.FromHexString(pairingKey);
        try { return KeyHash == Fingerprint(key); }
        finally { CryptographicOperations.ZeroMemory(key); }
    }
    private static string Fingerprint(byte[] key) => Convert.ToHexStringLower(SHA256.HashData(key));

    internal static AliceAccount? Load(string deviceId)
    {
        var bytes = WidgetProfileStore.LoadProtected(deviceId, "alice");
        if (bytes == null) return null;
        try { return JsonSerializer.Deserialize<AliceAccount>(bytes); }
        finally { CryptographicOperations.ZeroMemory(bytes); }
    }

    internal static void Save(string deviceId, AliceAccount? account)
    {
        var bytes = account == null ? null : JsonSerializer.SerializeToUtf8Bytes(account);
        try { WidgetProfileStore.SaveProtected(deviceId, "alice", bytes); }
        finally { if (bytes != null) CryptographicOperations.ZeroMemory(bytes); }
    }
}
