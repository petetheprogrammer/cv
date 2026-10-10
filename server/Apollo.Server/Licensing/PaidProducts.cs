namespace Apollo.Server.Licensing;

public static class PaidProducts
{
    public static readonly IReadOnlyDictionary<string, string> All = new Dictionary<string, string>
    {
        ["auto-swing"] = "Auto Swing", ["aim-engine"] = "Aim Engine", ["auto-green"] = "Auto Green"
    };
}
