using System.Text.Json;
using Apollo.Server.Diagnostics;
using Microsoft.AspNetCore.Http;
using Xunit;

namespace Apollo.Server.Tests;
public sealed class NativeSignInChecksTests
{
    private static DefaultHttpContext Request(string method, string path, string reference)
    {
        var http = new DefaultHttpContext(); http.Request.Method = method; http.Request.Path = path;
        http.Request.Headers["X-Apollo-SignIn-Reference"] = reference;
        http.Request.Headers.Authorization = "Bearer secret-token-marker";
        http.Request.QueryString = new("?code=secret-code-marker");
        http.Request.Body = new MemoryStream(System.Text.Encoding.UTF8.GetBytes("password=secret-password-marker"));
        http.Response.StatusCode = 401; return http;
    }
    [Fact] public void Only_fixed_stages_statuses_and_random_reference_are_retained()
    {
        var checks = new NativeSignInChecks(new TestClock()); var id = new string('a',32);
        checks.Record(Request("POST", "/connect/token", id));
        checks.Record(Request("GET", "/connect/token", id));
        checks.Record(Request("POST", "/account/login", id));
        checks.Record(Request("POST", "/api/devices/register", "malformed-secret-marker"));
        var entry = Assert.Single(checks.Snapshot());
        Assert.Equal("token", entry.Stage); Assert.Equal(401, entry.Status); Assert.Equal(id, entry.Reference);
        var json = JsonSerializer.Serialize(checks.Snapshot());
        Assert.DoesNotContain("secret", json); Assert.DoesNotContain("/connect", json);
    }
    [Fact] public void Storage_is_bounded_expires_and_contains_no_persistent_identity()
    {
        var clock = new TestClock(); var checks = new NativeSignInChecks(clock);
        for (var i=0;i<300;i++) checks.Record(Request("GET", "/api/account", Guid.NewGuid().ToString("N")));
        Assert.Equal(128, checks.Snapshot().Length);
        clock.Now = clock.Now.AddMinutes(21); Assert.Empty(checks.Snapshot());
        Assert.Empty(new NativeSignInChecks(clock).Snapshot());
    }
}
