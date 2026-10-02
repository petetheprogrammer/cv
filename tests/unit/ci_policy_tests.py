from pathlib import Path
import unittest
import yaml

ROOT = Path(__file__).resolve().parents[2]


class WorkflowPolicyTests(unittest.TestCase):
    def test_actions_are_immutable_and_jobs_have_no_production_secrets(self):
        for path in (ROOT / '.github/workflows').glob('*.yml'):
            source = path.read_text(encoding='utf-8')
            data = yaml.load(source, Loader=yaml.BaseLoader)
            self.assertNotIn('pull_request_target', data['on'])
            self.assertNotIn('secrets.', source)
            self.assertEqual(data['permissions']['contents'], 'read')
            for job in data['jobs'].values():
                for step in job.get('steps', []):
                    if 'uses' in step:
                        self.assertRegex(step['uses'], r'^actions/[a-z-]+@[a-f0-9]{40}$')

    def test_database_is_disposable_and_image_pinned(self):
        data = yaml.load((ROOT / '.github/workflows/verify.yml').read_text(), Loader=yaml.BaseLoader)
        job = data['jobs']['backend']
        self.assertEqual(job['env']['APOLLO_TEST_DATABASE_IS_DISPOSABLE'], 'true')
        self.assertRegex(job['services']['postgres']['image'], r'@sha256:[a-f0-9]{64}$')
        self.assertNotIn('self-hosted', str(data))

    def test_release_bypass_is_debug_only(self):
        source = (ROOT / 'CMakeLists.txt').read_text()
        self.assertIn('APOLLO_DEVELOPMENT AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug"', source)
        self.assertIn('message(FATAL_ERROR "APOLLO_DEVELOPMENT is forbidden outside Debug builds")', source)
        self.assertEqual(source.count('$<$<CONFIG:Debug>:APOLLO_DEVELOPMENT=1>'), 2)

    def test_contract_evidence_uses_absolute_workspace_and_is_required(self):
        source = (ROOT / '.github/workflows/verify.yml').read_text()
        data = yaml.load(source, Loader=yaml.BaseLoader)
        self.assertEqual(data['jobs']['backend']['env']['APOLLO_TEST_CONTRACT_PATH'],
                         '${{ github.workspace }}/artifacts/verification/backend/lease-contract.json')
        self.assertIn('test -s "$APOLLO_TEST_CONTRACT_PATH"', source)
        self.assertIn('Test-Path -LiteralPath artifacts/backend-contract/lease-contract.json -PathType Leaf', source)
        self.assertIn('./build/licensing_tests.exe --contract artifacts/backend-contract/lease-contract.json', source)
        upload = next(s for s in data['jobs']['backend']['steps'] if s.get('name') == 'Upload backend evidence')
        self.assertEqual(upload['with']['name'], 'backend-tests-${{ github.sha }}')
        self.assertEqual(upload['with']['if-no-files-found'], 'error')
        download = next(s for s in data['jobs']['windows']['steps'] if s.get('uses', '').startswith('actions/download-artifact@'))
        self.assertEqual(download['with']['name'], upload['with']['name'])
        self.assertEqual(download['with']['path'], 'artifacts/backend-contract')


if __name__ == '__main__':
    unittest.main()
