# Changelog

## Unreleased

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
