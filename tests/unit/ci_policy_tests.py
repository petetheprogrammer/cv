from pathlib import Path
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import yaml

ROOT = Path(__file__).resolve().parents[2]


def windows_powershell_environment():
    # Python launched by pwsh inherits its PowerShell 7 module paths. Windows
    # PowerShell 5.1 must construct its own defaults, including Utility (hashing).
    return {key: value for key, value in os.environ.items() if key.upper() != 'PSMODULEPATH'}


class WorkflowPolicyTests(unittest.TestCase):
    @unittest.skipUnless(os.name == 'nt', 'Windows PowerShell runner contract')
    def test_windows_powershell_gets_its_own_builtin_modules(self):
        with tempfile.TemporaryDirectory(prefix='apollo-foreign-modules-') as folder:
            with patch.dict(os.environ, {'PSModulePath': folder}):
                environment = windows_powershell_environment()
                self.assertFalse(any(key.upper() == 'PSMODULEPATH' for key in environment))
                result = subprocess.run(['powershell.exe', '-NoProfile', '-Command',
                                         "$ErrorActionPreference='Stop'; Get-Command Get-FileHash -ErrorAction Stop | Out-Null"],
                                        env=environment, capture_output=True, text=True, timeout=30)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    @unittest.skipUnless(os.name == 'nt', 'Windows PowerShell runner contract')
    def test_safety_suites_report_success_through_actions_epilogue(self):
        with tempfile.TemporaryDirectory(prefix='apollo-ci-exit-') as folder:
            for name, argument, expected in (
                ('Test-StagingServiceSetup.ps1', 'OutputDirectory', 10),
                ('Test-StagingUpgradeSafety.ps1', 'OutputDirectory', 4),
                ('Test-PublicHostingSafety.ps1', 'Results', 11),
                ('Test-PublicHostingTransition.ps1', 'Results', 19),
                ('Test-AccountMailSetup.ps1', 'Results', 24),
                ('deployment/Test-Deployment.ps1', 'Results', 30),
            ):
                with self.subTest(script=name):
                    output = Path(folder) / name
                    command = ("$ErrorActionPreference='Stop'; & '" +
                               str(ROOT / 'server/scripts' / name).replace("'", "''") +
                               "' -" + argument + " '" + str(output).replace("'", "''") +
                               "'; if (Test-Path variable:\\LASTEXITCODE) { exit $LASTEXITCODE }")
                    result = subprocess.run(['powershell.exe', '-NoProfile', '-ExecutionPolicy',
                                             'Bypass', '-Command', command], cwd=ROOT,
                                            env=windows_powershell_environment(),
                                            capture_output=True, text=True, timeout=90)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    self.assertIn(f'{expected} passed', result.stdout)

    @unittest.skipUnless(os.name == 'nt', 'Windows PowerShell runner contract')
    def test_safety_assertion_failure_remains_a_failed_process(self):
        with tempfile.TemporaryDirectory(prefix='apollo-ci-fail-') as folder:
            fixture = Path(folder)
            source = ROOT / 'server/scripts/Test-PublicHostingSafety.ps1'
            # Invert the known valid-fixture assertion only in a disposable copy.
            # The new successful epilogue must never hide an earlier assertion.
            original = source.read_text(encoding='utf-8')
            self.assertEqual(original.count('CheckConfig $true'), 2)
            (fixture / source.name).write_text(original.replace('CheckConfig $true', 'CheckConfig $false', 1),
                                              encoding='utf-8')
            shutil.copy2(ROOT / 'server/scripts/Test-PublicHostingPreflight.ps1', fixture)
            command = ("$ErrorActionPreference='Stop'; & '" + str(fixture / source.name).replace("'", "''") +
                       "'; if (Test-Path variable:\\LASTEXITCODE) { exit $LASTEXITCODE }")
            result = subprocess.run(['powershell.exe', '-NoProfile', '-ExecutionPolicy', 'Bypass',
                                     '-Command', command], cwd=ROOT, env=windows_powershell_environment(),
                                    capture_output=True, text=True, timeout=30)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('Public preflight failed', result.stderr)

    @unittest.skipUnless(os.name == 'nt', 'Windows junction cleanup')
    def test_staging_fixture_removes_only_its_junction_on_success_and_failure(self):
        with tempfile.TemporaryDirectory(prefix='apollo-ci-junction-') as temporary:
            fixture = Path(temporary)
            source = ROOT / 'server/scripts/Test-StagingServiceSetup.ps1'
            original = source.read_text(encoding='utf-8')
            assertion = "Test-Case 'Reject redirected release junction' $false $junction"
            self.assertEqual(original.count(assertion), 1)
            shutil.copy2(ROOT / 'server/scripts/Install-StagingServices.ps1', fixture)
            for failure in (False, True):
                with self.subTest(assertion_failure=failure):
                    script = fixture / source.name
                    script.write_text(original.replace(assertion, "throw 'Forced fixture assertion failure'")
                                      if failure else original, encoding='utf-8')
                    output = fixture / ('failed' if failure else 'passed')
                    result = subprocess.run(['powershell.exe', '-NoProfile', '-ExecutionPolicy', 'Bypass',
                                             '-File', str(script), '-OutputDirectory', str(output)],
                                            cwd=ROOT, env=windows_powershell_environment(),
                                            capture_output=True, text=True, timeout=90)
                    self.assertEqual(result.returncode == 0, not failure, result.stdout + result.stderr)
                    if failure: self.assertIn('Forced fixture assertion failure', result.stderr)
                    else: self.assertEqual(json.loads((output / 'results.json').read_text())['passed'], 10)
                    link = output / 'staging/releases/redirected'
                    self.assertFalse(link.exists())
                    self.assertFalse(link.is_junction())
                    target = output / 'staging/releases/fixture'
                    self.assertFalse(target.is_junction())
                    for name in ('Apollo.Server.exe', 'Microsoft.Extensions.Hosting.WindowsServices.dll'):
                        self.assertEqual((target / name).read_text(), 'inert fixture; never executed')

    def test_actions_are_immutable_and_jobs_have_no_production_secrets(self):
        for path in (ROOT / '.github/workflows').glob('*.yml'):
            source = path.read_text(encoding='utf-8')
            data = yaml.load(source, Loader=yaml.BaseLoader)
            self.assertNotIn('pull_request_target', data['on'])
            self.assertNotIn('secrets.', source)
            self.assertEqual(data['permissions']['contents'], 'read')
            for job_name, job in data['jobs'].items():
                permissions = job.get('permissions', data['permissions'])
                if path.name == 'desktop-releases.yml' and job_name == 'approve':
                    # Drafts require push access. Only this owner-dispatched main
                    # job may receive it; the approval CLI itself only reads.
                    self.assertEqual(permissions, {'contents': 'write', 'actions': 'read'})
                    self.assertEqual(set(data['on']), {'workflow_dispatch'})
                    self.assertEqual(job['if'], "github.ref == 'refs/heads/main' && github.actor == github.repository_owner && github.triggering_actor == github.repository_owner")
                    checkout = next(step for step in job['steps'] if step.get('uses', '').startswith('actions/checkout@'))
                    self.assertEqual(checkout['with']['persist-credentials'], 'false')
                    verify = next(step for step in job['steps'] if step.get('id') == 'release')
                    self.assertEqual(verify['run'], 'python tools/desktop_release.py approve')
                    self.assertEqual(verify['env']['GH_TOKEN'], '${{ github.token }}')
                else:
                    self.assertEqual(permissions.get('contents', 'none'), 'read')
                for step in job.get('steps', []):
                    if 'uses' in step:
                        self.assertRegex(step['uses'], r'^actions/[a-z-]+@[a-f0-9]{40}$')

    def test_database_is_disposable_and_image_pinned(self):
        data = yaml.load((ROOT / '.github/workflows/verify.yml').read_text(), Loader=yaml.BaseLoader)
        job = data['jobs']['backend']
        self.assertEqual(job['env']['APOLLO_TEST_DATABASE_IS_DISPOSABLE'], 'true')
        self.assertNotIn('services', job)
        start = next(step for step in job['steps'] if step.get('id') == 'postgres')
        self.assertEqual(start['run'], 'python tools/ci_postgres.py start')
        # Fresh contracts still require a real database when full PR tests reuse.
        self.assertNotIn('if', start)
        stop = next(step for step in job['steps'] if step.get('run') == 'python tools/ci_postgres.py stop')
        self.assertEqual(stop['if'], 'always()')
        self.assertEqual(job['runs-on'], 'ubuntu-24.04')
        self.assertNotIn('self-hosted', str(job))

    def test_backend_restore_build_tests_and_migrations_fail_as_separate_steps(self):
        data = yaml.load((ROOT / '.github/workflows/verify.yml').read_text(), Loader=yaml.BaseLoader)
        steps = data['jobs']['backend']['steps']
        commands = ('dotnet restore server/Apollo.Server.Tests', 'dotnet build server/Apollo.Server.Tests',
                    'playwright.ps1 install', 'dotnet test server/Apollo.Server.Tests',
                    'dotnet tool restore', 'dotnet ef migrations has-pending-model-changes')
        indices = [next(i for i, step in enumerate(steps) if command in step.get('run', '')) for command in commands]
        self.assertEqual(indices, sorted(set(indices)))
        self.assertIn('--locked-mode', steps[indices[0]]['run'])
        self.assertIn('--no-restore', steps[indices[1]]['run'])
        self.assertIn('--no-build --no-restore', steps[indices[3]]['run'])
        self.assertIn('--logger trx', steps[indices[3]]['run'])
        self.assertEqual(steps[indices[-1]]['working-directory'], 'server')
        for index in indices:
            self.assertNotIn('continue-on-error', steps[index])
        evidence = next(s for s in steps if s.get('name') == 'Upload backend evidence')
        self.assertEqual(evidence['if'], 'always()')

    def test_backend_deployment_requires_owner_exact_main_and_hosted_checks(self):
        path = ROOT / '.github/workflows/backend-deployment.yml'
        data = yaml.load(path.read_text(), Loader=yaml.BaseLoader)
        self.assertEqual(set(data['on']), {'workflow_dispatch'})
        job = data['jobs']['approve']
        self.assertEqual(job['runs-on'], 'windows-2022')
        self.assertIn("github.ref == 'refs/heads/main'", job['if'])
        self.assertIn('github.actor == github.repository_owner', job['if'])
        self.assertIn('github.triggering_actor == github.repository_owner', job['if'])
        self.assertNotIn('self-hosted', path.read_text())
        steps = job['steps']
        gate = next(i for i, step in enumerate(steps) if step.get('name', '').startswith('Validate exact source'))
        download = next(i for i, step in enumerate(steps) if step.get('uses', '').startswith('actions/download-artifact@'))
        upload = next(i for i, step in enumerate(steps) if step.get('uses', '').startswith('actions/upload-artifact@'))
        self.assertLess(gate, download)
        self.assertLess(download, upload)
        summary = next(step for step in steps if step.get('name') == 'Publish small dashboard summary')
        self.assertEqual(summary['with']['path'], 'approved/request.json')
        self.assertEqual(summary['with']['name'], 'backend-control-${{ github.run_id }}')
        self.assertIn('inputs.action', data['run-name'])
        source = (ROOT / 'server/scripts/deployment/New-BackendRequest.ps1').read_text()
        self.assertIn('Assert-VerificationRun', source)
        self.assertIn('$env:GITHUB_SHA -cne $request.commit', source)
        host = (ROOT / 'server/scripts/deployment/Host.Common.ps1').read_text()
        self.assertIn('AUTO_SCHEMA_CHANGE_BLOCKED', host)
        self.assertNotIn('--initialize', host)
        self.assertNotIn('dotnet publish', host)
        self.assertNotIn('dotnet build', host)
        agent = (ROOT / 'server/scripts/deployment/Invoke-BackendAgent.ps1').read_text()
        self.assertLess(agent.index('Restore-BackendTransaction'), agent.index('ProtectedData]::Unprotect'))
        self.assertIn('Test-DeploymentDue $state.pending.request $state.paused', agent)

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
        self.assertIn('./artifacts/contract-runner/licensing_tests.exe --contract artifacts/backend-contract/lease-contract.json', source)
        upload = next(s for s in data['jobs']['backend']['steps'] if s.get('name') == 'Upload backend evidence')
        self.assertEqual(upload['with']['name'], 'backend-tests-${{ github.sha }}')
        self.assertEqual(upload['with']['if-no-files-found'], 'error')
        download = next(s for s in data['jobs']['contracts']['steps'] if s.get('with', {}).get('name') == upload['with']['name'])
        self.assertEqual(download['with']['name'], upload['with']['name'])
        self.assertEqual(download['with']['path'], 'artifacts/backend-contract')

    def test_independent_jobs_join_for_real_same_run_contract_before_release(self):
        jobs = yaml.load((ROOT / '.github/workflows/verify.yml').read_text(), Loader=yaml.BaseLoader)['jobs']
        self.assertEqual(jobs['windows']['needs'], ['plan'])
        self.assertEqual(jobs['backend']['needs'], ['plan'])
        self.assertEqual(set(jobs['contracts']['needs']), {'windows', 'backend'})
        self.assertEqual(set(jobs['release-gate']['needs']), set(jobs) - {'release-gate'})
        self.assertIn('always()', jobs['release-gate']['if'])
        upload = next(s for s in jobs['windows']['steps'] if s.get('with', {}).get('name') == 'desktop-contract-runner-${{ github.sha }}')
        self.assertEqual(upload['with']['if-no-files-found'], 'error')
        self.assertNotIn('if', upload)
        downloads = [s['with'] for s in jobs['contracts']['steps'] if s.get('uses', '').startswith('actions/download-artifact@')]
        self.assertEqual({s['name'] for s in downloads}, {'desktop-contract-runner-${{ github.sha }}', 'backend-tests-${{ github.sha }}'})
        for download in downloads:
            self.assertNotIn('run-id', download)  # Current run only, never a previous green build.
            self.assertNotIn('repository', download)
        for job in jobs.values():
            self.assertNotIn('continue-on-error', job)
            for step in job['steps']:
                self.assertNotIn('continue-on-error', step)

    def test_release_gate_rejects_failed_skipped_cancelled_and_missing_jobs(self):
        jobs = yaml.load((ROOT / '.github/workflows/verify.yml').read_text(), Loader=yaml.BaseLoader)['jobs']
        step = jobs['release-gate']['steps'][0]
        self.assertEqual(step['shell'], 'python')
        self.assertEqual(step['env']['NEEDS_JSON'], '${{ toJSON(needs) }}')
        passed = {name: {'result': 'success'} for name in jobs['release-gate']['needs']}

        def check(results, succeeds):
            with tempfile.TemporaryDirectory() as scratch:
                result = subprocess.run([sys.executable, '-c', step['run']],
                                        env=dict(os.environ, NEEDS_JSON=json.dumps(results),
                                                 GITHUB_STEP_SUMMARY=str(Path(scratch) / 'summary')),
                                        capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode == 0, succeeds, result.stdout + result.stderr)

        check(passed, True)
        for name in passed:
            for status in ('failure', 'cancelled', 'skipped', None):
                with self.subTest(job=name, status=status):
                    check(dict(passed, **{name: {'result': status}}), False)
            check({key: value for key, value in passed.items() if key != name}, False)
        check({}, False)

    def test_dependency_caches_invalidate_on_pins_and_never_cache_test_results(self):
        data = yaml.load((ROOT / '.github/workflows/verify.yml').read_text(), Loader=yaml.BaseLoader)
        expected_paths = {'.deps/Qt', '.deps/velopack/*/sdk.zip', '.deps/velopack/*/vpk.zip',
                          '.deps/cloudflared', '.tools/postgres-test/*.zip',
                          '.tools/age-*-windows-amd64.zip', '.tools/playwright', '.tools/compiler-cache', '.deps/customer-runtime-cache'}
        paths = set()
        for job in data['jobs'].values():
            for step in job['steps']:
                self.assertNotIn('cache-hit', step.get('if', ''))
                if step.get('uses', '').startswith('actions/cache@'):
                    settings = step['with']
                    paths.update(settings['path'].splitlines())
                    self.assertIn('${{ runner.os }}-${{ runner.arch }}-', settings['key'])
                    self.assertIn('hashFiles(', settings['key'])
                    if settings['path'] == '.tools/compiler-cache':
                        # Compiler inputs are checked by ccache. Only this cache
                        # may reuse another commit, within the exact toolchain.
                        self.assertTrue(settings['key'].endswith('-${{ github.sha }}'))
                        self.assertEqual(settings['restore-keys'].strip(),
                                         settings['key'].removesuffix('${{ github.sha }}'))
                        for pin in ('tools/Get-CompilerCache.ps1', 'tools/ccache.conf',
                                    'tools/bootstrap.ps1', 'tools/bootstrap-requirements.txt',
                                    'tools/prepare-ci-windows.ps1', 'CMakePresets.json'):
                            self.assertIn("'" + pin + "'", settings['key'])
                    else:
                        self.assertNotIn('restore-keys', settings)
                elif step.get('uses', '').startswith('actions/setup-dotnet@'):
                    self.assertEqual(step['with']['cache'], 'true')
                    self.assertIn('server/**/packages.lock.json', step['with']['cache-dependency-path'])
                elif step.get('uses', '').startswith('actions/setup-python@'):
                    self.assertEqual(step['with']['cache'], 'pip')
                    for path in ('tools/test-requirements.txt', 'tools/bootstrap-requirements.txt',
                                 'tools/setup-cv.ps1', 'tools/prepare-ci-windows.ps1'):
                        self.assertIn(path, step['with']['cache-dependency-path'])
        self.assertEqual(paths, expected_paths)
        self.assertEqual(data['env']['NUGET_PACKAGES'], '${{ github.workspace }}/.tools/nuget')
        restore = next(s for s in data['jobs']['backend']['steps'] if s.get('name') == 'Restore pinned backend dependencies')
        self.assertIn('--locked-mode', restore['run'])

    def test_desktop_build_tests_and_bundle_are_separate_required_steps(self):
        data = yaml.load((ROOT / '.github/workflows/verify.yml').read_text(), Loader=yaml.BaseLoader)
        steps = data['jobs']['windows']['steps']
        positions = []
        for stage in ('Build', 'Test', 'Bundle'):
            selected = [(i, step) for i, step in enumerate(steps)
                        if f'./tools/build.ps1 -Stage {stage}' in step.get('run', '')]
            self.assertEqual(len(selected), 1)
            position, step = selected[0]
            positions.append(position)
            # The only bypass is digest-checked identical-source PR verification.
            # GitHub's implicit success() still prevents execution after failure.
            self.assertEqual(step['if'], "steps.reuse.outputs.reused != 'true'")
            self.assertNotIn('continue-on-error', step)
        self.assertEqual(positions, sorted(positions))
        self.assertIn('-MaxTestJobs 2', steps[positions[1]]['run'])
        package = next(i for i, s in enumerate(steps) if 'package-verified.ps1' in s.get('run', ''))
        self.assertLess(positions[-1], package)

    def test_real_native_signin_is_required_and_cannot_pass_by_skipping(self):
        data = yaml.load((ROOT / '.github/workflows/verify.yml').read_text(), Loader=yaml.BaseLoader)
        step = next(s for s in data['jobs']['windows']['steps'] if s.get('name', '').startswith('Actual Qt browser'))
        self.assertIn('APOLLO_TEST_NATIVE_CLIENT', step['run'])
        self.assertIn('Get-PostgresTestTool.ps1', step['run'])
        self.assertIn('Counters.passed', step['run'])
        self.assertIn('Counters.notExecuted', step['run'])
        self.assertIn("throw 'Native sign-in or maintenance evidence missing or skipped.'", step['run'])
        self.assertIn('Real_dump_restore_and_installed_wrapper_rehearse_before_apply', step['run'])
        self.assertIn("Counters.notExecuted -ne '0'", step['run'])
        self.assertIn("$_.outcome -ceq 'Passed'", step['run'])


if __name__ == '__main__':
    unittest.main()
