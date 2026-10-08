using Apollo.Server.Security;

namespace Apollo.Server.Models;

public sealed record VerificationNotice(string ReturnUrl, AccountMailQueueResult Delivery);
