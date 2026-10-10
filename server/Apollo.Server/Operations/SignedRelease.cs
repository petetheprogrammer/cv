using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;
using Apollo.Server.Licensing;

namespace Apollo.Server.Operations;

public sealed record SignedRelease(string Product, string PackageId, string Version, string Sha256, long SizeBytes)
{
    public string ObjectKey => $"local-tests/{Product}/{Version}/{Product}.apkg";

    // Only public, signed native descriptors are accepted. This does not issue access.
    public static SignedRelease Read(string encoded, string pinnedPublisher)
    {
        if (encoded.Length > 16384) throw new MaintenanceFault("package_size");
        var bytes = Convert.FromBase64String(encoded);
        if (bytes.Length is < 76 or > 12288 || !bytes.AsSpan(0, 6).SequenceEqual("APKG1\0"u8))
            throw new MaintenanceFault("package_format");
        var length = checked((int)BinaryPrimitives.ReadUInt32BigEndian(bytes.AsSpan(6, 4)));
        if (length is < 2 or > 4096 || 10 + length + 64 >= bytes.Length)
            throw new MaintenanceFault("package_format");
        var manifest = bytes.AsSpan(10, length).ToArray();
        using var document = JsonDocument.Parse(manifest);
        var root = document.RootElement;
        string[] names = ["packageId", "payloadBytes", "payloadSha256", "product", "runtime", "schema", "version"];
        if (root.ValueKind != JsonValueKind.Object || !root.EnumerateObject().Select(x => x.Name).SequenceEqual(names))
            throw new MaintenanceFault("package_manifest");
        var product = root.GetProperty("product").GetString()!;
        var version = root.GetProperty("version").GetString()!;
        if (!PaidProducts.All.ContainsKey(product) || !Regex.IsMatch(version, @"\A[a-zA-Z0-9][a-zA-Z0-9._-]{0,49}\z")
            || root.GetProperty("schema").GetInt32() != 1 || root.GetProperty("runtime").GetString() != "apollo-native-v1"
            || root.GetProperty("packageId").GetString() != product + ".native")
            throw new MaintenanceFault("package_identity");
        var payload = bytes.AsSpan(10 + length + 64);
        var payloadHash = Convert.ToHexStringLower(SHA256.HashData(payload));
        if (root.GetProperty("payloadBytes").GetInt32() != payload.Length
            || root.GetProperty("payloadSha256").GetString() != payloadHash)
            throw new MaintenanceFault("package_payload");
        var canonical = JsonSerializer.SerializeToUtf8Bytes(new SortedDictionary<string, object> {
            ["packageId"] = product + ".native", ["payloadBytes"] = payload.Length,
            ["payloadSha256"] = payloadHash, ["product"] = product, ["runtime"] = "apollo-native-v1",
            ["schema"] = 1, ["version"] = version });
        if (!manifest.AsSpan().SequenceEqual(canonical)) throw new MaintenanceFault("package_canonical");
        using var key = ECDsa.Create();
        var spki = Convert.FromBase64String(pinnedPublisher);
        key.ImportSubjectPublicKeyInfo(spki, out var read);
        if (read != spki.Length || key.ExportParameters(false).Curve.Oid.Value != "1.2.840.10045.3.1.7"
            || !key.VerifyData([.. Encoding.ASCII.GetBytes("apollo-package-v1\n"), .. manifest],
                bytes.AsSpan(10 + length, 64), HashAlgorithmName.SHA256, DSASignatureFormat.IeeeP1363FixedFieldConcatenation))
            throw new MaintenanceFault("package_signature");
        using var descriptor = JsonDocument.Parse(payload.ToArray());
        var d = descriptor.RootElement;
        var expected = product switch {
            "auto-swing" => ("apollo.mlb.calibrated/1", "apollo.ball-detections/1", "APSW/3"),
            "aim-engine" => ("apollo.aim.tracker/1", "apollo.aim-detections/1", "APAI/1"),
            _ => ("apollo.green.planner/1", "apollo.meter-detections/1", "APMG/1")
        };
        if (d.ValueKind != JsonValueKind.Object || d.EnumerateObject().Count() != 5
            || d.GetProperty("schema").GetInt32() != 1 || d.GetProperty("engine").GetString() != expected.Item1
            || d.GetProperty("input").GetString() != expected.Item2 || d.GetProperty("output").GetString() != expected.Item3
            || !Regex.IsMatch(d.GetProperty("implementationSha256").GetString() ?? "", @"\A[a-f0-9]{64}\z"))
            throw new MaintenanceFault("package_descriptor");
        return new(product, product + ".native", version, Convert.ToHexStringLower(SHA256.HashData(bytes)), bytes.Length);
    }
}

public sealed class MaintenanceFault(string code) : Exception(code);
