using System.Net;
using Apollo.Server.Data;
using Apollo.Server.Models;
using Xunit;

namespace Apollo.Server.Tests;

public sealed class OwnerReportsTests : IAsyncLifetime
{
    private readonly TestServer server = new();
    public Task InitializeAsync() => server.InitializeAsync();
    public Task DisposeAsync() => ((IAsyncLifetime)server).DisposeAsync();

    [Theory]
    [InlineData("2026-10-10T16:46:03Z", "Oct 10, 2026 at 12:46 PM EDT")]
    [InlineData("2026-01-10T16:46:03Z", "Jan 10, 2026 at 11:46 AM EST")]
    [InlineData("2026-11-01T05:30:00Z", "Nov 1, 2026 at 1:30 AM EDT")]
    [InlineData("2026-11-01T06:30:00Z", "Nov 1, 2026 at 1:30 AM EST")]
    public void Eastern_time_uses_the_offset_at_the_collected_instant(string utc, string expected)
        => Assert.Equal(expected, OwnerTime.Format(DateTimeOffset.Parse(utc)));

    [Fact]
    public async Task Reports_show_email_latest_per_pc_history_filters_and_only_allowed_fields()
    {
        using var owner = new Customer(server); await owner.Create(true);
        using var customer = new Customer(server); await customer.Create(); await customer.Register();
        var first = Guid.NewGuid(); var latest = Guid.NewGuid(); var expired = Guid.NewGuid();
        await server.WithDb(async db => {
            foreach (var (id, age, keep) in new[] { (first, 2, true), (latest, 1, true), (expired, 0, false) })
                db.DiagnosticReports.Add(new DiagnosticReport { Id = id, AccountId = customer.AccountId, DeviceId = customer.DeviceId,
                    CollectedAt = server.Clock.Now.AddHours(-age), ReceivedAt = server.Clock.Now.AddHours(-age),
                    DeleteAfter = server.Clock.Now.AddDays(keep ? 1 : -1), Gpu = "NVIDIA sample", Driver = "32.0", WindowsBuild = "26200",
                    ApolloVersion = "0.4.0", Script = "auto-swing", ObservedIp = "192.0.2.10", ProfileJson = "{\"private-profile-not-for-list\":true}" });
            await db.SaveChangesAsync();
        });
        var html = await owner.Browser.GetStringAsync("/owner");
        Assert.Contains(customer.Email, html); Assert.Contains($"/owner/users/{customer.AccountId}", html);
        Assert.Contains($"data-report-id=\"{latest}\"", html); Assert.DoesNotContain($"data-report-id=\"{first}\"", html);
        Assert.DoesNotContain($"data-report-id=\"{expired}\"", html); Assert.DoesNotContain("private-profile-not-for-list", html);
        Assert.Contains("192.0.2.10", html); Assert.Contains("Device key / HWID", html);
        var history = await owner.Browser.GetStringAsync("/owner?history=true");
        Assert.Contains($"data-report-id=\"{first}\"", history); Assert.Contains($"data-report-id=\"{latest}\"", history);
        Assert.DoesNotContain($"data-report-id=\"{expired}\"", history);
        var filtered = await owner.Browser.GetStringAsync("/owner?q=nobody-matches&history=true");
        Assert.DoesNotContain($"data-report-id=\"{latest}\"", filtered);
        Assert.Equal(HttpStatusCode.Forbidden, (await customer.Browser.GetAsync("/owner?history=true")).StatusCode);
    }
}
