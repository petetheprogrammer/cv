import importlib.util
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('tunnel_scope', ROOT / 'tools/ci/tunnel_scope.py')
scope = importlib.util.module_from_spec(spec)
spec.loader.exec_module(scope)


class TunnelScopeTests(unittest.TestCase):
    def test_tunnel_docs_and_helpers_are_operational_only(self):
        self.assertTrue(scope.tunnel_only(['docs/cloudflare-tunnel-host.md',
                                         'server/scripts/tunnel/New-TunnelConfig.ps1']))

    def test_empty_or_unknown_requires_full_checks(self):
        for paths in ([], ['docs/unreviewed.md'], ['server/scripts/tunnel/new-code.ps1']):
            self.assertFalse(scope.tunnel_only(paths))

    def test_application_or_test_change_requires_full_checks(self):
        for path in ('src/app/main.cpp', 'server/Apollo.Server/Program.cs',
                     'tests/unit/licensing_tests.cpp', 'CMakeLists.txt', 'tools/build.ps1'):
            self.assertFalse(scope.tunnel_only(['docs/cloudflare-tunnel-host.md', path]))

    def test_paths_are_exact_not_prefix_or_traversal_matches(self):
        for path in ('server/scripts/tunnel/../Start-Staging.ps1', 'CHANGELOG.md.exe',
                     'Server/README.md', './server/README.md'):
            self.assertFalse(scope.tunnel_only([path]))

    def test_staging_requires_backend_and_operations_checks(self):
        paths = ['server/scripts/staging/Install-StagingServices.ps1', 'docs/backend-operations.md']
        self.assertTrue(scope.backend_ops_only(paths))
        self.assertFalse(scope.tunnel_only(paths))

    def test_staging_cannot_hide_application_changes(self):
        for path in ('server/Apollo.Server/Program.cs', 'src/main.cpp', 'CMakeLists.txt',
                     'server/scripts/staging/unknown.ps1', 'server/scripts/staging/../New-Staging.ps1'):
            self.assertFalse(scope.backend_ops_only(['docs/licensing-staging-recovery.md', path]))

    def test_empty_and_tunnel_only_are_not_backend_ops(self):
        self.assertFalse(scope.backend_ops_only([]))
        self.assertFalse(scope.backend_ops_only(['server/scripts/tunnel/New-TunnelConfig.ps1']))


if __name__ == '__main__':
    unittest.main()
