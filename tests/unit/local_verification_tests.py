import importlib.util
import json
import os
import subprocess
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import yaml

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('local_verification', ROOT / 'tools/local_verification.py')
local = importlib.util.module_from_spec(spec)
spec.loader.exec_module(local)


class LocalVerificationTests(unittest.TestCase):
    def test_status_retries_transient_reader_lock_without_exposing_partial_json(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'status.json'
            path.write_text('{"status":"running"}')
            replace = os.replace
            attempts = []
            def locked_then_replace(source, destination):
                attempts.append(destination)
                self.assertEqual(json.loads(path.read_text()), {'status': 'running'})
                if len(attempts) < 3:
                    raise PermissionError('reader holds report')
                replace(source, destination)
            with patch.object(local.os, 'replace', side_effect=locked_then_replace), patch.object(local.time, 'sleep') as sleep:
                local.atomic_json(path, {'status': 'passed'})
            self.assertEqual(json.loads(path.read_text()), {'status': 'passed'})
            self.assertEqual(sleep.call_count, 2)
            self.assertFalse(path.with_suffix('.pending').exists())

    def test_persistent_report_denial_still_fails_and_preserves_previous_status(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'status.json'
            path.write_text('{"status":"running"}')
            with patch.object(local.os, 'replace', side_effect=PermissionError('permanent denial')) as replace, patch.object(local.time, 'sleep') as sleep:
                with self.assertRaisesRegex(PermissionError, 'permanent denial'):
                    local.atomic_json(path, {'status': 'passed'})
            self.assertEqual(json.loads(path.read_text()), {'status': 'running'})
            self.assertEqual(replace.call_count, 21)
            self.assertLessEqual(sum(call.args[0] for call in sleep.call_args_list), 2)
            with patch.object(local.os, 'replace', side_effect=OSError('disk failure')), patch.object(local.time, 'sleep') as sleep:
                with self.assertRaisesRegex(OSError, 'disk failure'):
                    local.atomic_json(path, {'status': 'passed'})
                sleep.assert_not_called()

    @unittest.skipUnless(os.name == 'nt', 'Real Windows delete-sharing restriction')
    def test_status_recovers_after_real_windows_reader_releases_handle(self):
        import ctypes
        from ctypes import wintypes
        kernel = ctypes.WinDLL('kernel32', use_last_error=True)
        kernel.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD,
                                      ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
        kernel.CreateFileW.restype = wintypes.HANDLE
        kernel.CloseHandle.argtypes = [wintypes.HANDLE]
        kernel.CloseHandle.restype = wintypes.BOOL
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'status.json'
            path.write_text('{"status":"running"}')
            handle = kernel.CreateFileW(str(path), 0x80000000, 3, None, 3, 0x80, None)
            self.assertNotEqual(handle, ctypes.c_void_p(-1).value)
            def release_reader(delay):
                nonlocal handle
                self.assertTrue(kernel.CloseHandle(handle))
                handle = None
            try:
                with patch.object(local.time, 'sleep', side_effect=release_reader) as sleep:
                    local.atomic_json(path, {'status': 'passed'})
                sleep.assert_called_once()
                self.assertEqual(json.loads(path.read_text()), {'status': 'passed'})
            finally:
                if handle is not None:
                    kernel.CloseHandle(handle)

    @unittest.skipUnless(os.name == 'nt' and Path(r'C:\ApolloCI\python\Scripts\python.exe').is_file(), 'Installed PROX launcher tools')
    def test_launcher_resolves_its_source_in_both_windows_shells(self):
        for shell in ('powershell.exe', r'C:\ApolloCI\pwsh\pwsh.exe'):
            with self.subTest(shell=shell):
                result = subprocess.run([shell, '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
                                         str(ROOT / 'tools/Start-LocalVerification.ps1'), '-Plan', '-NoBrowser'],
                                        cwd=tempfile.gettempdir(), capture_output=True, text=True, timeout=30)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertEqual(len(json.loads(result.stdout)), len(local.selected_plan(ROOT)))

    def test_development_scopes_omit_release_work_and_release_cannot_be_filtered(self):
        for scope in ('all', 'python', 'desktop', 'backend'):
            stages = local.selected_plan(ROOT, scope=scope)
            commands = '\n'.join(s['command'] for s in stages)
            self.assertNotIn('-Stage Bundle', commands)
            self.assertNotIn('package-verified.ps1', commands)
            self.assertNotIn('Test-StagingServiceSetup.ps1', commands)
            self.assertNotIn('Compress-Archive', commands)
            if scope == 'python':
                self.assertEqual(len(stages), 2)
                self.assertNotIn('-Stage Build', commands)
                self.assertNotIn('Test-Backend.ps1', commands)
            if scope in ('all', 'backend'):
                self.assertIn('licensing_tests.exe --contract', commands)
                self.assertIn('Test-Backend.ps1', commands)
        release = local.selected_plan(ROOT, 'release')
        self.assertEqual(len(release), len(local.plan(ROOT)))
        self.assertEqual([n['key'] for n in local.scheduler.graph(release)],
                         [n['key'] for n in local.scheduler.graph(local.plan(ROOT))])
        self.assertIn('-PreparedBootstrap -PackTool', release[0]['command'])
        self.assertNotIn('./tools/prepare-updater.ps1', release[0]['command'])
        for kwargs in ({'scope':'python'}, {'python_tests':['local_verification_tests.py']}, {'ctest_regex':'licensing'}):
            with self.assertRaisesRegex(ValueError, 'cannot use'):
                local.selected_plan(ROOT, mode='release', **kwargs)
        with self.assertRaisesRegex(ValueError, 'requires release'):
            local.selected_plan(ROOT, customer_models=True)

    def test_explicit_selections_are_recorded_in_commands_and_cannot_inject_shell(self):
        stages = local.selected_plan(ROOT, python_tests=['local_verification_tests.py'], ctest_regex="a'; throw 'bad")
        commands = '\n'.join(s['command'] for s in stages)
        self.assertIn("--test 'local_verification_tests.py'", commands)
        self.assertIn("-CTestRegex 'a''; throw ''bad'", commands)
        self.assertIn('--jobs 8', commands)
        for names in (['../bad.py'], ['missing_tests.py'], ['local_verification_tests.py'] * 2):
            with self.assertRaises(ValueError): local.selected_plan(ROOT, python_tests=names)

    def test_development_report_cannot_be_mistaken_for_release_validation(self):
        state = dict(status='passed', mode='development', scope='python', commit='a'*40,
                     directory='run', updatedAt='now', steps=[])
        self.assertIn('Not full release verification', local.report_html(state))

    @unittest.skipUnless(os.name == 'nt', 'Windows command binding')
    def test_ctest_filter_is_bound_to_build_command_after_yaml_trailing_newline(self):
        selection="^(mlb_native|swing_python)$'; throw 'must remain data"
        stages=local.selected_plan(ROOT,scope='desktop',ctest_regex=selection)
        command=next(s['command'] for s in stages if s['name'].startswith('Selected CTest'))
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);(root/'tools').mkdir()
            (root/'tools/build.ps1').write_text(
                'param([string]$Stage,[int]$MaxTestJobs,[string]$CTestRegex)\n'
                '@{stage=$Stage;jobs=$MaxTestJobs;filter=$CTestRegex} | ConvertTo-Json -Compress\n')
            script=root/'run.ps1';script.write_text("$ErrorActionPreference='Stop'\n"+command)
            for shell in ('powershell.exe',r'C:\ApolloCI\pwsh\pwsh.exe'):
                if os.path.isabs(shell) and not Path(shell).is_file():continue
                with self.subTest(shell=shell):
                    run=subprocess.run([shell,'-NoProfile','-ExecutionPolicy','Bypass','-File',str(script)],cwd=root,
                                       capture_output=True,text=True,timeout=15)
                    self.assertEqual(run.returncode,0,run.stdout+run.stderr)
                    self.assertEqual(json.loads(run.stdout),dict(stage='Test',jobs=2,filter=selection))

    def test_python_filters_and_workers_stay_on_the_invocation_line(self):
        stage={'name':'Python regression suite','shell':'pwsh',
               'command':'python tools/run-python-tests.py\r\n  '}
        tools={'name':'Install pinned test/build tools and Qt','shell':'pwsh','command':'prepare'}
        with patch.object(local,'plan',return_value=[tools,stage]):
            selected=local.selected_plan(ROOT,scope='python',python_tests=['local_verification_tests.py'])
        self.assertEqual(selected[1]['command'],
                         "python tools/run-python-tests.py --jobs 8 --test 'local_verification_tests.py'")

    def test_all_workflow_test_commands_are_included_without_actions_uploads(self):
        stages = local.plan(ROOT)
        commands = '\n'.join(s['command'] for s in stages)
        for required in ('run-python-tests.py', '-Stage Build', '-Stage Test', '-Stage Bundle',
                         'Test-DiscordSetup.ps1', 'Test-StagingServiceSetup.ps1',
                         'Test-HostAgent.ps1', 'Test-DesktopAgent.ps1', 'Test-TunnelScripts.ps1',
                         'Test-EncryptedBackup.ps1', 'test-updater.ps1', 'beta_update_publication.py',
                         'Test-Backend.ps1', 'Test-UpdateAccessBuild.ps1', 'package-verified.ps1',
                         'has-pending-model-changes', 'licensing_tests.exe --contract', 'New-BackendManifest.ps1'):
            self.assertIn(required, commands)
        self.assertNotIn(' -Filter ', commands)
        self.assertNotIn('ci_verification.py', commands)
        self.assertNotIn('local_ci_cache.py', commands)
        self.assertNotIn('upload-artifact', commands)
        self.assertNotIn('$env:GITHUB_SHA', commands)
        display = next(s for s in stages if s['name'].startswith('Verify native test display'))
        self.assertEqual(display['command'], './tools/prepare-ci-display.ps1 -CheckOnly')

    def test_new_workflow_test_is_not_silently_skipped(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            workflow = root / '.github/workflows/verify.yml'
            workflow.parent.mkdir(parents=True)
            data = yaml.load((ROOT / '.github/workflows/verify.yml').read_text(), Loader=yaml.BaseLoader)
            data['jobs']['windows']['steps'].append({'name': 'New real regression', 'run': 'throw "test"', 'shell': 'pwsh'})
            workflow.write_text(yaml.safe_dump(data))
            self.assertTrue(any(s['name'] == 'New real regression' for s in local.plan(root)))
            with self.assertRaisesRegex(ValueError, 'New workflow stage'):
                local.selected_plan(root)
            data['jobs']['windows']['steps'].append({'uses': 'third-party/new-tests@1234'})
            workflow.write_text(yaml.safe_dump(data))
            with self.assertRaisesRegex(ValueError, 'new workflow action'):
                local.plan(root)

    def test_customer_models_are_tested_before_the_exact_bundle_is_archived(self):
        stages=local.plan(ROOT,True)
        names=[s['name'] for s in stages]
        index=names.index('Equip reviewed encrypted MLB model and verify fresh customer defaults')
        self.assertEqual(names[index-1],'Assemble tested desktop bundle')
        self.assertLess(index,names.index('Package allowlisted desktop and run bundle smoke test'))
        self.assertIn('stage-customer-models.py',stages[index]['command'])
        self.assertIn('--customer-bundle',stages[index]['command'])
        self.assertNotIn(names[index],[s['name'] for s in local.plan(ROOT)])

    def test_environment_drops_credentials_production_and_import_overrides(self):
        hostile = {'GH_TOKEN': 'secret', 'GITHUB_TOKEN': 'secret', 'APOLLO_AUTH_ISSUER': 'https://production.invalid',
                   'APOLLO_TEST_PG_CONNECTION': 'production', 'ConnectionStrings__Postgres': 'secret',
                   'PYTHONPATH': 'foreign', 'PSModulePath': 'foreign', 'QT_PLUGIN_PATH': 'foreign',
                   'APOLLO_CUSTOMER_MODELS': 'unreviewed', 'PATH': 'untrusted', 'SystemRoot': r'C:\Windows'}
        with patch.dict(os.environ, hostile):
            env = local.environment(Path('checkout'), Path('run'), 'a' * 40)
        for key in hostile:
            if key not in ('PATH', 'SystemRoot'):
                self.assertNotIn(key, env)
        self.assertNotIn('GITHUB_ACTIONS', env)
        self.assertNotIn('GITHUB_RUN_ID', env)
        self.assertNotIn('untrusted', env['PATH'])
        self.assertEqual(env['APOLLO_TEST_NO_HARDWARE'], '1')
        self.assertEqual(env['APOLLO_BUILD_JOBS'], '8')
        self.assertEqual(env['DOTNET_PROCESSOR_COUNT'], '2')

    def test_html_escapes_process_output_and_failure_does_not_look_passed(self):
        state = dict(status='failed', commit='a' * 40, directory='<script>bad()</script>',
                     updatedAt='today', message='<img src=x>', output='<script>alert(1)</script>',
                     steps=[{'name': '<bad>', 'status': 'failed'}])
        page = local.report_html(state)
        self.assertNotIn('<script>', page)
        self.assertIn('&lt;script&gt;', page)
        self.assertIn('0/1 stages passed', page)
        self.assertNotIn('http-equiv="refresh"', page)
        state['status'] = 'running'
        self.assertIn('http-equiv="refresh"', local.report_html(state))

    def test_evidence_requires_full_backend_without_skipped_native_fixture(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            python = root / 'artifacts/verification/python/summary.json'
            python.parent.mkdir(parents=True)
            python.write_text(json.dumps({'files': [{'exit': 0}], 'totals': {'passed': 5}}))
            ctest = root / 'build/test-results.xml'
            ctest.parent.mkdir()
            ctest.write_text('<testsuite tests="3" failures="0" errors="0"/>')
            backend = root / 'artifacts/verification/native-signin/backend.trx'
            backend.parent.mkdir()
            template = '<TestRun xmlns="http://microsoft.com/schemas/VisualStudio/TeamTest/2010"><ResultSummary><Counters passed="258" failed="0" error="0" notExecuted="{}"/></ResultSummary></TestRun>'
            backend.write_text(template.format(0))
            self.assertEqual(local.check_evidence(root)['backend']['passed'], '258')
            backend.write_text(template.format(1))
            with self.assertRaisesRegex(ValueError, 'skipped'):
                local.check_evidence(root)
            backend.write_text(template.format(0))
            ctest.write_text('<testsuite tests="3" failures="1" errors="0"/>')
            with self.assertRaisesRegex(ValueError, r'C\+\+'):
                local.check_evidence(root)

    @unittest.skipUnless(os.name == 'nt', 'Windows runner lock')
    def test_second_run_cannot_take_active_lock_and_lock_releases(self):
        with tempfile.TemporaryDirectory() as folder:
            home = Path(folder)
            with local.run_lock(home):
                with self.assertRaisesRegex(ValueError, 'already active'):
                    with local.run_lock(home):
                        self.fail('Second run acquired active lock')
            with local.run_lock(home):
                pass

    @unittest.skipUnless(os.name == 'nt', 'Real PowerShell failure boundary')
    def test_real_failing_step_preserves_failure_and_output(self):
        with tempfile.TemporaryDirectory() as folder:
            run = Path(folder)
            env = local.environment(ROOT, run, 'a' * 40)
            updates = []
            with self.assertRaisesRegex(ValueError, 'failed'):
                local.execute_step(1, {'name': 'Intentional failure', 'shell': 'powershell',
                                      'command': "Write-Output 'fixture started'; throw 'fixture failed'"},
                                   ROOT, run, env, lambda output, seconds: updates.append(output))
            self.assertIn('fixture failed', (run / '01.log').read_text())
            self.assertTrue(updates)


if __name__ == '__main__':
    unittest.main()
