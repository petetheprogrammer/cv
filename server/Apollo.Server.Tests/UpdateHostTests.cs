using System.Net;
using System.Security.Cryptography;
using System.Text.Json;
using Apollo.UpdateHost;
using Microsoft.AspNetCore.Http;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class UpdateHostTests : IDisposable
{
    private readonly string root = Path.Combine(Path.GetTempPath(), "apollo-update-host-test-" + Guid.NewGuid().ToString("N"));
    public UpdateHostTests() { Directory.CreateDirectory(root); WriteIndex("manifest.json", "test signed envelope bytes"u8.ToArray()); }
    private void WriteIndex(string name, byte[] bytes, bool privateTest = true) {
        File.WriteAllBytes(Path.Combine(root, name), bytes);
        var index = new PublicationIndex(1, privateTest, [new(name, bytes.Length, Convert.ToHexStringLower(SHA256.HashData(bytes)))]);
        File.WriteAllText(Path.Combine(root, "publication.json"), JsonSerializer.Serialize(index, Publication.Json));
    }
    private static DefaultHttpContext Context(string path, string method = "GET", string ip = "127.0.0.1") {
        var context = new DefaultHttpContext(); context.Connection.RemoteIpAddress = IPAddress.Parse(ip);
        context.Request.Path = path; context.Request.Method = method; context.Response.Body = new MemoryStream(); return context;
    }
    [Fact] public async Task AllowlistedBytesAndHeadAreExact() {
        using var host = new Publication(root);
        var get = Context("/manifest.json"); await host.Handle(get);
        Assert.Equal(200, get.Response.StatusCode); Assert.Equal("private, no-store", get.Response.Headers.CacheControl);
        Assert.Equal(File.ReadAllBytes(Path.Combine(root, "manifest.json")), ((MemoryStream)get.Response.Body).ToArray());
        var head = Context("/manifest.json", "HEAD"); await host.Handle(head);
        Assert.Equal(200, head.Response.StatusCode); Assert.Equal(get.Response.ContentLength, head.Response.ContentLength); Assert.Equal(0, head.Response.Body.Length);
    }
    [Theory] [InlineData("/", 404)] [InlineData("/publication.json", 404)] [InlineData("/../secret.key", 404)]
    [InlineData("/owner", 404)] [InlineData("/MANIFEST.JSON", 404)] [InlineData("/health/ready", 204)]
    public async Task NoDirectoryOrBackendExposure(string path, int status) { using var host = new Publication(root); var c = Context(path); await host.Handle(c); Assert.Equal(status, c.Response.StatusCode); }
    [Fact] public async Task NonLoopbackAndWritesAreRejected() {
        using var host = new Publication(root);
        var remote = Context("/manifest.json", ip: "192.0.2.1"); await host.Handle(remote); Assert.Equal(403, remote.Response.StatusCode);
        var post = Context("/manifest.json", "POST"); await host.Handle(post); Assert.Equal(405, post.Response.StatusCode);
        var query = Context("/manifest.json"); query.Request.QueryString = new("?token=not-logged"); await host.Handle(query); Assert.Equal(404, query.Response.StatusCode);
    }
    [Fact] public void AlteredContentFailsStartup() { File.WriteAllText(Path.Combine(root, "manifest.json"), "changed"); Assert.Throws<InvalidDataException>(() => new Publication(root)); }
    [Fact] public void PublicPromotionIsNotSupported() { WriteIndex("manifest.json", [1], false); Assert.Throws<InvalidDataException>(() => new Publication(root)); }
    private void WriteBetaIndex(string channel = "beta", bool includeSetup = true) {
        var names = new List<string> { "manifest.json", $"ApolloProject.Apollo-1.0.1-{channel}-full.nupkg" };
        if (includeSetup) names.Add($"ApolloProject.Apollo-{channel}-Setup.exe");
        var entries = names.Select(name => {
            var bytes = System.Text.Encoding.UTF8.GetBytes("inert fixture " + name);
            File.WriteAllBytes(Path.Combine(root, name), bytes);
            return new PublishedFile(name, bytes.Length, Convert.ToHexStringLower(SHA256.HashData(bytes)));
        }).ToArray();
        File.WriteAllText(Path.Combine(root, "publication.json"), JsonSerializer.Serialize(new PublicationIndex(2, false, entries, true), Publication.Json));
    }
    [Fact] public async Task ExplicitBetaHostServesOnlyBetaPublication() {
        WriteBetaIndex();
        Assert.Throws<InvalidDataException>(() => new Publication(root));
        using var host = new Publication(root, allowUnsignedBeta: true);
        foreach (var name in new[] { "manifest.json", "ApolloProject.Apollo-1.0.1-beta-full.nupkg", "ApolloProject.Apollo-beta-Setup.exe" }) {
            var context = Context("/" + name); await host.Handle(context);
            Assert.Equal(200, context.Response.StatusCode);
            Assert.Equal(File.ReadAllBytes(Path.Combine(root, name)), ((MemoryStream)context.Response.Body).ToArray());
        }
        var denied = Context("/owner/models"); await host.Handle(denied); Assert.Equal(404, denied.Response.StatusCode);
    }
    [Theory] [InlineData("stable")] [InlineData("staging")]
    public void BetaHostCannotPublishOtherChannels(string channel) { WriteBetaIndex(channel); Assert.Throws<InvalidDataException>(() => new Publication(root, true)); }
    [Fact] public void BetaHostRejectsIncompletePublication() { WriteBetaIndex(includeSetup: false); Assert.Throws<InvalidDataException>(() => new Publication(root, true)); }
    [Fact] public void BetaHostRejectsPrivatePublication() { Assert.Throws<InvalidDataException>(() => new Publication(root, true)); }
    [Fact] public void BetaContentCannotChangeAfterIndexing() {
        WriteBetaIndex(); File.WriteAllText(Path.Combine(root, "ApolloProject.Apollo-beta-Setup.exe"), "changed");
        Assert.Throws<InvalidDataException>(() => new Publication(root, true));
    }
    [Fact] public void UnapprovedFilesFailStartup() { WriteIndex("secret.key", [1]); Assert.Throws<InvalidDataException>(() => new Publication(root)); }
    [Fact] public void RelativeRootFailsStartup() { Assert.Throws<InvalidDataException>(() => new Publication("relative")); }
    [Fact] public void RedirectedPublicationRootIsRejected() {
        var link = root + "-redirect";
        try {
            if (OperatingSystem.IsWindows()) {
                var start = new System.Diagnostics.ProcessStartInfo("cmd.exe") { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
                foreach (var arg in new[] { "/c", "mklink", "/J", link, root }) start.ArgumentList.Add(arg);
                using var process = System.Diagnostics.Process.Start(start)!; process.WaitForExit(); Assert.Equal(0, process.ExitCode);
            } else Directory.CreateSymbolicLink(link, root);
            Assert.Throws<InvalidDataException>(() => new Publication(link));
        } finally { if (Directory.Exists(link)) Directory.Delete(link); }
    }
    [Fact] public void WindowsPublicationBytesCannotBeModifiedWhileServing() {
        using var host = new Publication(root);
        if (OperatingSystem.IsWindows()) Assert.Throws<IOException>(() => File.WriteAllText(Path.Combine(root, "manifest.json"), "changed"));
        // Non-Windows CI still validates the checksum/startup boundary; Windows owns service deployment.
    }
    [Fact] public void UnknownIndexFieldsFailStartup() {
        var path = Path.Combine(root, "publication.json"); File.WriteAllText(path, File.ReadAllText(path).Replace("\"schema\":1", "\"schema\":1,\"unexpected\":true"));
        Assert.Throws<JsonException>(() => new Publication(root));
    }
    [Fact] public async Task ConcurrentReadsDoNotShareStreamPosition() {
        var bytes = new byte[16000]; RandomNumberGenerator.Fill(bytes); WriteIndex("manifest.json", bytes);
        using var host = new Publication(root);
        var contexts = Enumerable.Range(0, 4).Select(_ => Context("/manifest.json")).ToArray();
        await Task.WhenAll(contexts.Select(host.Handle));
        foreach (var c in contexts) { Assert.Equal(200, c.Response.StatusCode); Assert.Equal(bytes, ((MemoryStream)c.Response.Body).ToArray()); }
    }
    [Theory]
    [InlineData("bytes=0-4", 0, 4)] [InlineData("bytes=5-", 5, 25)]
    [InlineData("bytes=-4", 22, 25)] [InlineData("bytes=20-999", 20, 25)]
    [InlineData("bytes=-999", 0, 25)] [InlineData("bytes=25-25", 25, 25)]
    public async Task ByteRangesReturnExactImmutableBytes(string range, int start, int end) {
        using var host = new Publication(root);
        var c = Context("/manifest.json"); c.Request.Headers.Range = range; await host.Handle(c);
        var all = File.ReadAllBytes(Path.Combine(root, "manifest.json"));
        Assert.Equal(206, c.Response.StatusCode);
        Assert.Equal($"bytes {start}-{end}/{all.Length}", c.Response.Headers.ContentRange.ToString());
        Assert.Equal(end - start + 1, c.Response.ContentLength);
        Assert.Equal(all[start..(end + 1)], ((MemoryStream)c.Response.Body).ToArray());
        Assert.Equal("bytes", c.Response.Headers.AcceptRanges.ToString());
        Assert.Equal("\"" + Convert.ToHexStringLower(SHA256.HashData(all)) + "\"", c.Response.Headers.ETag.ToString());
    }
    [Theory]
    [InlineData("bytes=26-")] [InlineData("bytes=10-2")] [InlineData("bytes=-0")]
    [InlineData("bytes=-")] [InlineData("bytes=0-1,3-4")] [InlineData("bytes=9223372036854775808-")]
    [InlineData("items=0-1")] [InlineData("bytes=0-9999999999999999999999999")]
    public async Task InvalidOrMultipleRangesHaveEmpty416(string range) {
        using var host = new Publication(root);
        var c = Context("/manifest.json"); c.Request.Headers.Range = range; await host.Handle(c);
        Assert.Equal(416, c.Response.StatusCode); Assert.Equal(0, c.Response.ContentLength);
        Assert.Equal("bytes */26", c.Response.Headers.ContentRange.ToString()); Assert.Equal(0, c.Response.Body.Length);
    }
    [Fact] public async Task IfRangeMustMatchStrongValidatorAndHeadRemainsFull() {
        using var host = new Publication(root);
        var head = Context("/manifest.json", "HEAD"); head.Request.Headers.Range = "bytes=1-2";
        await host.Handle(head); Assert.Equal(200, head.Response.StatusCode); Assert.Equal(26, head.Response.ContentLength);
        Assert.Equal(0, head.Response.Body.Length);
        foreach (var validator in new[] { head.Response.Headers.ETag.ToString(), "\"old\"", "W/" + head.Response.Headers.ETag, "Wed, 21 Oct 2015 07:28:00 GMT" }) {
            var c = Context("/manifest.json"); c.Request.Headers.Range = "bytes=1-2"; c.Request.Headers.IfRange = validator;
            await host.Handle(c);
            var matches = validator == head.Response.Headers.ETag.ToString();
            Assert.Equal(matches ? 206 : 200, c.Response.StatusCode); Assert.Equal(matches ? 2 : 26, c.Response.Body.Length);
        }
    }
    [Fact] public async Task ConcurrentRangesAndFullDownloadDoNotSharePosition() {
        WriteBetaIndex(); using var host = new Publication(root, true);
        const string name = "ApolloProject.Apollo-1.0.1-beta-full.nupkg";
        var contexts = Enumerable.Range(0, 4).Select(i => { var c = Context("/" + name); if(i < 3)c.Request.Headers.Range = $"bytes={i}-{i+3}"; return c; }).ToArray();
        await Task.WhenAll(contexts.Select(host.Handle)); var all = File.ReadAllBytes(Path.Combine(root, name));
        for(var i=0;i<4;++i) {
            Assert.Equal(i < 3 ? 206 : 200, contexts[i].Response.StatusCode);
            Assert.Equal(i < 3 ? all[i..(i+4)] : all, ((MemoryStream)contexts[i].Response.Body).ToArray());
        }
        var denied = Context("/owner"); denied.Request.Headers.Range = "bytes=0-1"; await host.Handle(denied); Assert.Equal(404, denied.Response.StatusCode);
    }
    public void Dispose() { Directory.Delete(root, true); }
}
