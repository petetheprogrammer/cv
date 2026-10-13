using System.Net;
using System.Globalization;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.RegularExpressions;

namespace Apollo.UpdateHost;

public sealed record PublishedFile(string File, long Size, string Sha256);
public sealed record PublicationIndex(int Schema, bool PrivateTest, PublishedFile[] Files, bool UnsignedBeta = false);

/// <summary>Immutable, explicitly allowlisted loopback origin. In private mode Access
/// authorization belongs to the authenticated connector; beta exposes only indexed artifacts.</summary>
public sealed class Publication : IDisposable
{
    public static readonly JsonSerializerOptions Json = new() {
        PropertyNameCaseInsensitive = false, PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        UnmappedMemberHandling = JsonUnmappedMemberHandling.Disallow
    };
    private readonly Dictionary<string, (FileStream Stream, PublishedFile Metadata)> files = new(StringComparer.Ordinal);
    private readonly SemaphoreSlim transfers = new(4);
    private static readonly Regex Name = new(@"\AApolloProject\.Apollo-(?:[0-9]+\.[0-9]+\.[0-9]+-(?:stable|staging)-full\.nupkg|(?:stable|staging)-Setup\.exe)\z", RegexOptions.CultureInvariant);
    private static readonly Regex BetaName = new(@"\AApolloProject\.Apollo-(?:[0-9]+\.[0-9]+\.[0-9]+-beta-full\.nupkg|beta-Setup\.exe)\z", RegexOptions.CultureInvariant);

    public Publication(string root, bool allowUnsignedBeta = false)
    {
        try {
            if (!Path.IsPathFullyQualified(root) || root.StartsWith(@"\\", StringComparison.Ordinal))
                throw new InvalidDataException("Publication must be a local absolute directory.");
            RejectLinks(root);
            var indexPath = Path.Combine(root, "publication.json");
            RejectLinks(indexPath);
            if (new FileInfo(indexPath).Length > 16384) throw new InvalidDataException("Index too large.");
            var index = JsonSerializer.Deserialize<PublicationIndex>(File.ReadAllBytes(indexPath), Json);
            var beta = index is { Schema: 2, PrivateTest: false, UnsignedBeta: true } && allowUnsignedBeta;
            var staging = index is { Schema: 1, PrivateTest: true, UnsignedBeta: false } && !allowUnsignedBeta;
            if ((!beta && !staging) || index!.Files is null || index.Files.Length is < 1 or > 8)
                throw new InvalidDataException("Publication must match the explicitly configured private-test or unsigned-beta host mode.");
            var names = beta ? BetaName : Name;
            foreach (var entry in index.Files) {
                if (entry is null || entry.File is null || entry.Sha256 is null ||
                    !(entry.File == "manifest.json" || names.IsMatch(entry.File)) ||
                    entry.Size < 1 || entry.Size > (entry.File == "manifest.json" ? 16384L : 2147483648L) ||
                    !Regex.IsMatch(entry.Sha256, @"\A[a-f0-9]{64}\z", RegexOptions.CultureInvariant))
                    throw new InvalidDataException("Invalid publication entry.");
                var path = Path.Combine(root, entry.File);
                RejectLinks(path);
                // Windows FileShare.Read denies mutation/deletion of served bytes until service exit.
                var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, 65536, FileOptions.Asynchronous | FileOptions.RandomAccess);
                try {
                    if (stream.Length != entry.Size || Convert.ToHexStringLower(SHA256.HashData(stream)) != entry.Sha256 ||
                        !files.TryAdd("/" + entry.File, (stream, entry)))
                        throw new InvalidDataException("Publication content does not match its immutable index.");
                } catch { stream.Dispose(); throw; }
            }
            if (!files.ContainsKey("/manifest.json")) throw new InvalidDataException("A manifest is required.");
            if (beta && (files.Count != 3 || !files.ContainsKey("/ApolloProject.Apollo-beta-Setup.exe") ||
                files.Keys.Count(x => x.EndsWith("-beta-full.nupkg", StringComparison.Ordinal)) != 1))
                throw new InvalidDataException("Beta publication requires exactly one manifest, full package and Setup.");
        } catch { Dispose(); throw; }
    }

    private static void RejectLinks(string path)
    {
        for (var item = Path.GetFullPath(path); item is not null; item = Path.GetDirectoryName(item))
            if ((File.GetAttributes(item) & FileAttributes.ReparsePoint) != 0)
                throw new InvalidDataException("Redirected publication paths are forbidden.");
    }

    public async Task Handle(HttpContext context)
    {
        var response = context.Response;
        response.Headers.CacheControl = "private, no-store";
        response.Headers.XContentTypeOptions = "nosniff";
        if (context.Connection.RemoteIpAddress is not { } ip || !IPAddress.IsLoopback(ip)) { response.StatusCode = 403; return; }
        if (!HttpMethods.IsGet(context.Request.Method) && !HttpMethods.IsHead(context.Request.Method)) { response.StatusCode = 405; return; }
        if (context.Request.QueryString.HasValue) { response.StatusCode = 404; return; }
        if (context.Request.Path == "/health/ready") { response.StatusCode = 204; return; }
        if (!files.TryGetValue(context.Request.Path.Value ?? "", out var file)) { response.StatusCode = 404; return; }
        if (!await transfers.WaitAsync(0, context.RequestAborted)) { response.StatusCode = 503; return; }
        try {
            response.ContentType = file.Metadata.File == "manifest.json" ? "application/json" : "application/octet-stream";
            response.ContentLength = file.Metadata.Size;
            var etag = "\"" + file.Metadata.Sha256 + "\"";
            response.Headers.ETag = etag;
            response.Headers.AcceptRanges = "bytes";
            if (HttpMethods.IsHead(context.Request.Method)) return;
            long offset = 0, end = file.Metadata.Size - 1;
            // A mismatched/unsupported If-Range validator uses the complete file.
            // Dates are deliberately unsupported: our validator is its immutable hash.
            var range = context.Request.Headers.Range.ToString();
            var ifRange = context.Request.Headers.IfRange.ToString();
            if (range.Length != 0 && (ifRange.Length == 0 || ifRange == etag)) {
                if (!TryRange(range, file.Metadata.Size, out offset, out end)) {
                    response.StatusCode = 416; response.ContentLength = 0;
                    response.Headers.ContentRange = $"bytes */{file.Metadata.Size}"; return;
                }
                response.StatusCode = 206; response.ContentLength = end - offset + 1;
                response.Headers.ContentRange = $"bytes {offset}-{end}/{file.Metadata.Size}";
            }
            var buffer = new byte[65536];
            while (offset <= end) {
                var read = await RandomAccess.ReadAsync(file.Stream.SafeFileHandle, buffer.AsMemory(0, (int)Math.Min(buffer.Length, end - offset + 1)), offset, context.RequestAborted);
                if (read == 0) { context.Abort(); return; }
                await response.Body.WriteAsync(buffer.AsMemory(0, read), context.RequestAborted);
                offset += read;
            }
        } finally { transfers.Release(); }
    }

    private static bool TryRange(string value, long size, out long start, out long end)
    {
        start = 0; end = size - 1;
        // One bounded range per request. No multipart allocation or integer overflow.
        var match = Regex.Match(value, @"\Abytes=([0-9]{0,19})-([0-9]{0,19})\z", RegexOptions.CultureInvariant);
        if (!match.Success) return false;
        var first = match.Groups[1].Value; var last = match.Groups[2].Value;
        if (first.Length == 0) {
            if (!long.TryParse(last, NumberStyles.None, CultureInfo.InvariantCulture, out var suffix) || suffix <= 0) return false;
            start = size - Math.Min(size, suffix); return true;
        }
        if (!long.TryParse(first, NumberStyles.None, CultureInfo.InvariantCulture, out start) || start >= size) return false;
        if (last.Length != 0) {
            if (!long.TryParse(last, NumberStyles.None, CultureInfo.InvariantCulture, out end) || end < start) return false;
            end = Math.Min(end, size - 1);
        }
        return true;
    }

    public void Dispose() { foreach (var file in files.Values) file.Stream.Dispose(); files.Clear(); transfers.Dispose(); }
}
