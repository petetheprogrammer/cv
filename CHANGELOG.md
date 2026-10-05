# Changelog

## Unreleased

- Withhold Dataset Studio and NetX from normal/customer builds: no panels,
  menus, saved-layout reopening or CLI launch routes. Omit their implementations
  and training/annotation helpers from customer bundles; reject stale helper
  files at packaging. Keep private development tools behind an explicit Debug-only
  build option, without changing licensing. Preserve existing data, models and
  script settings, with regression tests for layout, startup and packaging.

- Embed the four bundled Titan receivers as reproducibly compiled bytecode in
  Apollo and its native installer. Remove bundled GPC source exports and reject
  loose controller sources, includes, listings and bytecode during packaging.
- Add an ID-only resource drag/install path with offline image/installer checks,
  fresh slot review and existing safe cancellation. Preserve custom GPC imports
  and original private sources; no Titan programming is performed by tests.
  Source-free delivery is not encryption, paid-access enforcement or standalone
  subscription revocation; commercial release readiness remains blocked.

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
