# Changelog

## Unreleased

- Recover the original licensing-staging PostgreSQL cluster with normal WAL
  recovery, preserving its configuration, keys, migrations and seeded records.
  Verify a real staging dump/restore against a separate temporary cluster.
- Add reviewed, pinned WinSW service setup with distinct Windows virtual
  identities, loopback-only endpoints, graceful PostgreSQL stops, bounded logs
  and restart recovery. Installation/handoff requires administrator approval;
  see the recovery runbook for actual host status rather than assuming completion.
- Add staging-operation safety/CI checks and cap backend builds at two jobs.
  No deployment upgrade, account reset, key regeneration or public route is part
  of this repair; the older foundation and Cloudflare connector remain separate.

- Add a pinned, checksum-verified Cloudflare Tunnel setup for the SleetVision
  Windows host, with protected credentials, a least-privilege service account,
  delayed automatic startup and restart recovery. Configuration is fail-closed
  (404 only); it creates no public application or database route.
- Connect the host and verify Cloudflare Healthy, Windows service startup/recovery
  settings and a controlled connector-only restart; the owner confirmed the
  dashboard shows No routes. Existing deployments and protected files remain
  unchanged. Account-wide DNS/route auditing remains
  unverified with the available certificate permissions.
- Document verification/restart, the existing staging-readiness limitation and
  the separate owner-restricted staging steps. Fix hidden ProgramData inspection
  without relaxing redirected-path checks, with regression coverage.
- Add isolated tunnel-script and CI-scope checks. Operational-only changes do
  not build/test the desktop or produce promotable application artifacts.
  This does not mark the backend ready for paying customers.
