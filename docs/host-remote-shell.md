# Private host management from PROX

On October 16, 2026 the owner authorized persistent SSH management from the
development PC to the existing Windows host. This is operational access, not an
application update or a change to the licensing or deployment approval rules.

## Use

In PROX's ordinary terminal, `ssh apollo-host` opens the configured host shell.
`scp` and `sftp` use the same alias for release transfers. An agent can use these
commands directly; Chrome Remote Desktop and prompts to a second Codex session
are no longer needed for routine authorized host operations.

The local SSH configuration and identity live under the owner's `.ssh` directory.
The connection is limited to the recorded home-network addresses. It is not
available through the public API or update hostname. If either DHCP address
changes, verify the new address and update the narrow restrictions deliberately;
do not weaken host-key checking or open SSH to the internet. Access from another
network would require a separately configured private VPN connection.

## Verified setup

- Microsoft's Windows OpenSSH Server feature, with automatic service startup.
- Dedicated Ed25519 client identity, protected by local Windows file permissions.
  Its private key stays on PROX; only the public key was installed on the host.
- Host key fingerprint independently compared through the existing Remote
  Desktop session, then pinned in a separate known-hosts file. Strict checking
  remains enabled. Unexpected replacement keys are refused.
- Only the existing host administrator account from PROX's recorded address is
  allowed. Public-key authentication is required; password authentication,
  agent forwarding, and TCP forwarding are disabled.
- SSH listens only on the host LAN address. Its firewall rule limits the source,
  destination, port, executable, Ethernet interface, and Private network profile.
  The default broad OpenSSH firewall rule is disabled. No public route or router
  port forwarding was added.
- A direct administrative command and an SFTP file transfer succeeded. An attempt
  without public-key authentication was rejected. The five Apollo hosting
  services retained their process IDs throughout this setup.

This is administrative access to the host, so the PROX key must be treated as an
administrator credential. Do not copy it to Git, release artifacts, or chat.
The connection authorizes transport; every deployment still requires the owner's
scope, exact tested artifacts, backups, migrations, rollback and health checks.
It does not fabricate a GitHub verification or approval run.

## Operational evidence and recovery

PROX retains non-secret setup/verification notes in
`%LOCALAPPDATA%\ApolloProject\HostAccess`. The host retains its baseline and
verification under `%ProgramData%\ApolloHostAccess\setup-20261016`.

The initial service start failed because the newly created SSH data directory
inherited unsuitable Windows permissions. Its directory and key ACLs were
restricted to SYSTEM and Administrators, and startup then passed. The in-box
service has no service SID, so the firewall rule matches its executable rather
than a service-SID filter. Source and destination restrictions remain in force.

To revoke this access, use the existing Remote Desktop/admin route to disable
the `Apollo-PROX-SSH` firewall rule, stop `sshd`, and set its startup type to
Disabled. Preserve the setup evidence and host keys while investigating; no
Apollo application service needs to be stopped. Re-enabling access requires
checking the pinned host identity and exact source restrictions again.

References: [Microsoft OpenSSH configuration](https://learn.microsoft.com/en-us/windows-server/administration/openssh/openssh-server-configuration),
[key management](https://learn.microsoft.com/en-us/windows-server/administration/openssh/openssh_keymanagement),
and [Windows OpenSSH data-directory permission failure](https://learn.microsoft.com/en-us/troubleshoot/windows-server/system-management-components/error-1053-1067-7034-after-update-openssh-doesnt-start).
