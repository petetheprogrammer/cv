using System.Globalization;

namespace Apollo.Server.Models;

// Display only: stored timestamps and authorization deadlines remain UTC.
public static class OwnerTime
{
    private static readonly TimeZoneInfo Eastern = FindEastern();
    private static TimeZoneInfo FindEastern()
    {
        try { return TimeZoneInfo.FindSystemTimeZoneById("America/New_York"); }
        catch (TimeZoneNotFoundException) { return TimeZoneInfo.FindSystemTimeZoneById("Eastern Standard Time"); }
    }
    public static string Format(DateTimeOffset? value, string empty = "Not yet")
    {
        if (value is not { } instant) return empty;
        var local = TimeZoneInfo.ConvertTime(instant, Eastern);
        return local.ToString("MMM d, yyyy 'at' h:mm tt", CultureInfo.InvariantCulture)
            + (Eastern.IsDaylightSavingTime(instant) ? " EDT" : " EST");
    }
}
