"""Narrow operational-only CI routing. Mixed/unknown changes require full CI."""
import os
import subprocess

ALLOWED = frozenset({
    '.github/workflows/verify.yml', 'tools/ci/tunnel_scope.py',
    'tests/tunnel/test_tunnel_scope.py', 'CHANGELOG.md',
    'server/README.md', 'docs/backend-operations.md', 'docs/cloudflare-tunnel-host.md',
    'server/scripts/tunnel/Get-Cloudflared.ps1',
    'server/scripts/tunnel/Assert-TunnelDestination.ps1',
    'server/scripts/tunnel/Connect-CloudflareAccount.ps1',
    'server/scripts/tunnel/Install-TunnelService.ps1',
    'server/scripts/tunnel/Test-TunnelScripts.ps1',
    'server/scripts/tunnel/New-TunnelConfig.ps1',
})

STAGING = frozenset({
    'server/scripts/staging/Staging.Common.ps1',
    'server/scripts/staging/Get-WinSW.ps1',
    'server/scripts/staging/New-StagingServiceXml.ps1',
    'server/scripts/staging/Install-StagingServices.ps1',
    'server/scripts/staging/Test-StagingBackup.ps1',
    'server/scripts/staging/Test-StagingScripts.ps1',
    'server/scripts/Test-Backend.ps1',
    'docs/licensing-staging-recovery.md',
})


def tunnel_only(paths):
    return bool(paths) and all(path in ALLOWED for path in paths)


def backend_ops_only(paths):
    return (bool(paths) and any(path in STAGING for path in paths)
            and all(path in ALLOWED or path in STAGING for path in paths))


if __name__ == '__main__':
    event = os.environ.get('CI_EVENT', '')
    base = os.environ.get('CI_BASE', '')
    only = False
    backend_ops = False
    if event in ('pull_request', 'push') and len(base) == 40 and base != '0' * 40:
        # --no-renames includes both names, so moving application code cannot hide it.
        diff = subprocess.check_output(['git', 'diff', '--no-renames', '--name-only', '-z', base, 'HEAD'])
        paths = diff.decode('utf-8').rstrip('\0').split('\0') if diff else []
        only = tunnel_only(paths)
        backend_ops = backend_ops_only(paths)
    with open(os.environ['GITHUB_OUTPUT'], 'a', encoding='utf-8') as output:
        output.write(f'tunnel_only={str(only).lower()}\n')
        output.write(f'backend_ops_only={str(backend_ops).lower()}\n')
    print('Tunnel-only verification; no release artifacts.' if only else
          'Staging operations + backend verification; no application promotion.' if backend_ops else
          'Full application verification required.')
