# Changelog

## Unreleased

- Prepare disabled-by-default SleetVision Discord linking and one shared
  Subscriber role, using verified paid-through subscriptions (not owner test
  grants). Preserve other roles; queue expiry/revocation/disconnect removals and
  retry outages/rate limits asynchronously.
- Use ASP.NET OAuth with account-bound one-use linking; persist no Discord tokens
  or messages. Add isolated backend/migration/transport security tests and setup
  documentation. No running deployment, payment launch or public-route change.
