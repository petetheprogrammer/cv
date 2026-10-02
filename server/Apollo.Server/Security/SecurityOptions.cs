namespace Apollo.Server.Security;

public sealed class SecurityOptions
{
    public string Issuer { get; set; } = "https://localhost:7443/";
    public string SigningCertificatePath { get; set; } = "";
    public string SigningCertificatePassword { get; set; } = "";
    public string EncryptionCertificatePath { get; set; } = "";
    public string EncryptionCertificatePassword { get; set; } = "";
    public string LeaseKeyPath { get; set; } = "";
    public int LeaseSeconds { get; set; } = 900;
    public int TransferCooldownSeconds { get; set; } = 86400;
    public int RetentionDays { get; set; } = 30;
    public int ReportLimitPerDay { get; set; } = 8;
}
