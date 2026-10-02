namespace Apollo.Server.Configuration;

public sealed class ServerStorageOptions
{
    public const string SectionName = "Storage";

    public string ArtifactRoot { get; init; } = string.Empty;
}
