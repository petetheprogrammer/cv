# Changelog

## Unreleased

- Add a pinned, checksum-verified Cloudflare Tunnel setup for the SleetVision
  Windows host, with protected credentials, a least-privilege service account,
  delayed automatic startup and restart recovery. Configuration is fail-closed
  (404 only); it creates no public application or database route.
- Document connector verification/restart, the existing staging-readiness
  limitation and the separate owner-restricted staging steps. Actual host setup
  is pending browser authorization; see the tunnel runbook for verified status.
- Add isolated tunnel-script and CI-scope checks. Operational-only changes do
  not build/test the desktop or produce promotable application artifacts.
  This does not mark the backend ready for paying customers.
