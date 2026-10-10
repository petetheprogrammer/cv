namespace Apollo.Server.Models;

public sealed record OwnerReportRow(Guid Id, Guid AccountId, Guid DeviceId,
    string Email, string DeviceName, string DeviceKey, string ObservedIp,
    DateTimeOffset CollectedAt, string Gpu, string Driver, string WindowsBuild,
    string ApolloVersion, string Script);
public sealed record OwnerReportTicket(Guid Id, Guid AccountId, string Email, string Subject, DateTimeOffset CreatedAt);
public sealed record OwnerReports(string Search, string Gpu, string Driver, string WindowsBuild,
    string ApolloVersion, string Script, bool History, int UserCount,
    IReadOnlyList<OwnerReportRow> Reports, IReadOnlyList<OwnerReportTicket> Tickets);
