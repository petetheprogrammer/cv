using System.Globalization;

namespace Apollo.Server.Community;

public sealed class DiscordOptions
{
    public bool Enabled { get; set; }
    public string ClientId { get; set; } = "";
    public string ClientSecret { get; set; } = "";
    public string BotToken { get; set; } = "";
    public string GuildId { get; set; } = "";
    public string SubscriberRoleId { get; set; } = "";
    public string InviteUrl { get; set; } = "";

    public static bool Snowflake(string? value) => value is { Length: >= 17 and <= 20 }
        && value.All(c => c is >= '0' and <= '9') && value[0] != '0'
        && ulong.TryParse(value, NumberStyles.None, CultureInfo.InvariantCulture, out _);

    public void Validate()
    {
        if (!Enabled) return;
        if (!Snowflake(ClientId) || !Snowflake(GuildId) || !Snowflake(SubscriberRoleId)
            || GuildId == SubscriberRoleId || !Credential(ClientSecret) || !Credential(BotToken)
            || !Uri.TryCreate(InviteUrl, UriKind.Absolute, out var invite)
            || invite.Scheme != "https" || invite.Host != "discord.gg" || !invite.IsDefaultPort
            || invite.UserInfo != "" || invite.Query != "" || invite.Fragment != ""
            || invite.AbsolutePath.Length < 2 || !invite.AbsolutePath[1..].All(char.IsAsciiLetterOrDigit))
            throw new InvalidOperationException("Discord configuration is incomplete or invalid. Check the protected configuration; do not log its values.");
    }

    private static bool Credential(string value) => value is { Length: > 0 and <= 256 } && !value.Any(char.IsWhiteSpace);
}
