# Changelog

## Unreleased

- Keep the verified setup bot visible in private Discord categories through a
  bot-member View Channel override, without granting Administrator or Subscriber.
  Add bounded, secret-free local failure diagnostics and expand setup coverage to
  70 checks; document owner repair for an already-created private category.
- Fix Discord setup to verify the selected Server ID and confirm its current
  display name instead of requiring an exact name. Correct Windows PowerShell
  REST-array handling for safe role/channel matching and idempotent retries;
  expand offline setup coverage to 42 checks.
- Prepare disabled-by-default SleetVision Discord linking and one shared
  Subscriber role, using verified paid-through subscriptions (not owner test
  grants). Preserve other roles; queue expiry/revocation/disconnect removals and
  retry outages/rate limits asynchronously.
- Use ASP.NET OAuth with account-bound one-use linking; persist no Discord tokens
  or messages. Add isolated backend/migration/transport security tests and setup
  documentation. No running deployment, payment launch or public-route change.
