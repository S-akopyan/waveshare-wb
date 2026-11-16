using System.Security.Cryptography;
using System.Text;

namespace Waveshare.Core;

public static class PairingProof
{
    public static string Compute(string key, string nonce) =>
        Convert.ToHexStringLower(HMACSHA256.HashData(Encoding.UTF8.GetBytes(key), Encoding.UTF8.GetBytes(nonce)));
    public static bool IsKey(string key) => key.Length == 64 && key.All(Uri.IsHexDigit);
}
