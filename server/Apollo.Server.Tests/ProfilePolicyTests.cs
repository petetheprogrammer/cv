using Apollo.Server.Diagnostics;
using Apollo.Server.Security;
using Xunit;
namespace Apollo.Server.Tests;
public sealed class ProfilePolicyTests
{
    [Theory]
    [InlineData("password=hunter2", "hunter2")]
    [InlineData("TOKEN:123456", "123456")]
    [InlineData("Bearer abc.def.ghi", "abc.def.ghi")]
    [InlineData("api_key=123secret", "123secret")]
    [InlineData("test@example.com", "test@example.com")]
    [InlineData(@"C:\Users\PrivateName\models\model.json", "PrivateName")]
    public void Structured_fields_redact_common_secrets_and_user_directory(string input, string excluded)
    {
        Assert.DoesNotContain(excluded, ProfilePolicy.Sanitize(input));
    }
    [Theory]
    [InlineData("\0")]
    [InlineData("\r")]
    [InlineData("\u0007")]
    public void Controls_are_rejected(string control) => Assert.Throws<ApiFault>(() => ProfilePolicy.Sanitize("test" + control));
    [Fact]
    public void Oversized_fields_rejected() => Assert.Throws<ApiFault>(() => ProfilePolicy.Sanitize(new string('x', 257)));
}
