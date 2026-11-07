"""Exercise runner routing and persistent cache integrity without GitHub writes."""
import copy
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading
import unittest
from unittest.mock import patch
import yaml

ROOT = Path(__file__).resolve().parents[2]


def load(name, filename):
    spec = importlib.util.spec_from_file_location(name, ROOT / 'tools' / filename)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


route = load('runner_route', 'select-windows-runner.py')
cache = load('local_cache', 'local_ci_cache.py')


class RunnerRoutingTests(unittest.TestCase):
    def setUp(self):
        self.event = {'repository': {'private': True, 'full_name': 'petetheprogrammer/cv',
                                     'owner': {'login': 'petetheprogrammer'}},
                      'pull_request': {'head': {'repo': {'full_name': 'petetheprogrammer/cv'}},
                                       'user': {'login': 'petetheprogrammer'}}, 'ref': 'refs/heads/main'}

    def select(self, **changes):
        args = dict(event=self.event, kind='pull_request', actor='petetheprogrammer',
                    triggering_actor='petetheprogrammer', repository='petetheprogrammer/cv', default='prox')
        args.update(changes)
        return route.select(**args)

    def test_default_hosted_explicit_local_and_manual_hosted_override(self):
        self.assertEqual(self.select(default=''), route.HOSTED)
        self.assertEqual(self.select(), route.LOCAL)
        self.assertEqual(self.select(kind='push'), route.LOCAL)
        self.assertEqual(self.select(kind='workflow_dispatch', request='prox', default=''), route.LOCAL)
        self.assertEqual(self.select(request='github'), route.HOSTED)
        with self.assertRaises(ValueError): self.select(default='typo')

    def test_forks_public_repositories_other_actors_and_events_use_hosted(self):
        for changes in [dict(actor='outsider'), dict(triggering_actor='outsider'),
                        dict(repository='other/cv'), dict(kind='pull_request_target')]:
            with self.subTest(changes=changes): self.assertEqual(self.select(**changes), route.HOSTED)
        for mutate in [lambda e: e['repository'].update(private=False),
                       lambda e: e['pull_request']['head']['repo'].update(full_name='fork/cv'),
                       lambda e: e['pull_request']['user'].update(login='outsider')]:
            event = copy.deepcopy(self.event); mutate(event)
            self.assertEqual(self.select(event=event), route.HOSTED)
        self.assertEqual(self.select(kind='push', event=dict(self.event, ref='refs/heads/other')), route.HOSTED)

    def test_workflow_preserves_all_jobs_tests_and_artifact_gates(self):
        data = yaml.load((ROOT / '.github/workflows/verify.yml').read_text(), Loader=yaml.BaseLoader)
        jobs = data['jobs']; windows = jobs['windows']
        self.assertEqual(len(jobs), 5)
        self.assertEqual(windows['runs-on'], '${{ needs.plan.outputs.windows-runner }}')
        self.assertEqual(jobs['backend']['runs-on'], 'ubuntu-24.04')
        self.assertEqual(jobs['contracts']['runs-on'], 'windows-2022')
        self.assertIn("&& '8' || '2'", windows['env']['APOLLO_BUILD_JOBS'])
        self.assertEqual(windows['steps'][0]['if'], "runner.environment == 'self-hosted'")
        for stage in ('Build', 'Bundle'):
            step = next(s for s in windows['steps'] if f'./tools/build.ps1 -Stage {stage}' in s.get('run', ''))
            self.assertIn('-MaxBuildJobs $env:APOLLO_BUILD_JOBS', step['run'])
        test = next(s for s in windows['steps'] if './tools/build.ps1 -Stage Test' in s.get('run', ''))
        self.assertIn('-MaxTestJobs 2', test['run'])
        self.assertNotIn('continue-on-error', str(windows))


class LocalCacheTests(unittest.TestCase):
    def test_parallel_inventory_reads_every_file_propagates_errors_and_bounds_workers(self):
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary)
            for i in range(16):(root/str(i)).write_bytes(str(i).encode())
            expected=cache.inventory(root,workers=1)
            barrier=threading.Barrier(16)
            real_digest=cache.digest
            def digest(path):
                barrier.wait(timeout=10)
                return real_digest(path)
            with patch.object(cache,'digest',side_effect=digest):
                self.assertEqual(cache.inventory(root,workers=16),expected)
            with patch.object(cache,'digest',side_effect=OSError('cannot read')):
                with self.assertRaisesRegex(OSError,'cannot read'):cache.inventory(root,workers=8)
            for invalid in (0,17):
                with self.assertRaises(ValueError):cache.inventory(root,workers=invalid)

    def test_roundtrip_source_change_corruption_and_nonempty_restore(self):
        with tempfile.TemporaryDirectory() as temporary:
            base = Path(temporary); source = base / 'checkout'; saved = base / 'cache'
            source.mkdir(); (source / 'pin').write_text('version1')
            item = source / 'dependency'; item.mkdir(); (item / 'tool').write_bytes(b'tool bytes')
            with patch.object(cache, 'ITEMS', {'test': ('dependency', ['pin'])}):
                cache.transfer('save', source, saved)
                with self.assertRaisesRegex(ValueError, 'clean checkout'):
                    cache.transfer('restore', source, saved)
                (item / 'tool').unlink(); item.rmdir()
                cache.transfer('restore', source, saved)
                self.assertEqual((item / 'tool').read_bytes(), b'tool bytes')
                (item / 'tool').unlink(); item.rmdir()
                oldkey = cache.key(source, ['pin'])
                (source / 'pin').write_text('version2')
                cache.transfer('restore', source, saved)
                self.assertFalse(item.exists(), 'Changed dependency pins must miss the old cache')
                (source / 'pin').write_text('version1')
                (saved / 'test' / oldkey / 'files' / 'tool').write_bytes(b'tampered')
                with self.assertRaisesRegex(ValueError, 'checksum mismatch'):
                    cache.transfer('restore', source, saved)
                self.assertFalse(item.exists())

    @unittest.skipUnless(os.name == 'nt', 'Windows junction containment')
    def test_cache_rejects_junction_to_another_directory(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary); target = root / 'outside'; target.mkdir()
            link = root / 'link'
            script = "$ErrorActionPreference='Stop'; New-Item -ItemType Junction -Path $env:TEST_LINK -Target $env:TEST_TARGET | Out-Null"
            result = subprocess.run(['powershell.exe', '-NoProfile', '-Command', script],
                                    env=dict(os.environ, TEST_LINK=str(link), TEST_TARGET=str(target)),
                                    capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            try:
                with self.assertRaisesRegex(ValueError, 'links'): cache.inventory(link)
                with self.assertRaisesRegex(ValueError, 'links'): cache.inventory(root)
            finally: link.rmdir()

    def test_only_dependencies_are_cached(self):
        self.assertEqual({x[0] for x in cache.ITEMS.values()},
                         {'.deps/Qt', '.tools/playwright', '.deps/customer-runtime-cache'})


@unittest.skipUnless(os.name == 'nt', 'Windows runner preflight')
class LocalRunnerGuardTests(unittest.TestCase):
    def test_verified_bootstrap_skips_pip_and_prepares_updater_once(self):
        import shutil
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary);(root/'tools').mkdir()
            shutil.copy2(ROOT/'tools/bootstrap.ps1',root/'tools/bootstrap.ps1')
            for name in ('.tools/bootstrap/Scripts/python.exe',
                         '.deps/Qt/6.11.3/mingw_64/lib/cmake/Qt6/Qt6Config.cmake',
                         '.deps/Qt/6.11.3/mingw_64/lib/cmake/Qt6NetworkAuth/Qt6NetworkAuthConfig.cmake',
                         '.deps/Qt/Tools/mingw1310_64/bin/g++.exe'):
                path=root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(b'inert')
            (root/'tools/prepare-updater.ps1').write_text('param([switch]$PackTool)\n"PACK=$PackTool" | Add-Content "$PSScriptRoot/calls"\n')
            script=root/'run.ps1'
            script.write_text('function cmake {}\nfunction ninja {}\n& "$PSScriptRoot/tools/bootstrap.ps1" -PreparedBootstrap -PackTool\n')
            result=subprocess.run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(script)],capture_output=True,text=True,timeout=20)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            self.assertEqual((root/'tools/calls').read_text().strip(),'PACK=True')
            (root/'.tools/bootstrap/Scripts/python.exe').unlink()
            result=subprocess.run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(script)],capture_output=True,text=True,timeout=20)
            self.assertNotEqual(result.returncode,0)
            self.assertIn('Verified bootstrap environment is missing',result.stderr)

    def test_sixteen_ctest_jobs_reach_ctest_and_seventeen_are_rejected(self):
        import shutil
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary); (root/'tools').mkdir()
            shutil.copy2(ROOT/'tools/build.ps1',root/'tools/build.ps1')
            harness=root/'probe.ps1'
            harness.write_text('''param([int]$Jobs)
$ErrorActionPreference='Stop'
function ctest { Write-Output ('CTEST: '+($args -join ' ')); $global:LASTEXITCODE=0 }
& "$PSScriptRoot/tools/build.ps1" -Stage Test -MaxTestJobs $Jobs
''')
            for jobs, succeeds in [(2,True),(16,True),(17,False)]:
                result=subprocess.run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(harness),'-Jobs',str(jobs)],capture_output=True,text=True,timeout=30)
                self.assertEqual(result.returncode==0,succeeds,result.stdout+result.stderr)
                if succeeds: self.assertIn('--parallel '+str(jobs),result.stdout)

    def test_wrong_windows_sid_rejected_even_with_matching_username(self):
        import shutil
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary)
            (root/'runner-settings.json').write_text(json.dumps({'schema':1,'ownerSid':'S-1-5-21-1-2-3-1001'}))
            for script in ('Start-ApolloCI.ps1', 'Prepare-LocalCiJob.ps1'):
                shutil.copy2(ROOT/'tools/ci-runner'/script,root/script)
                env=dict(os.environ, APOLLO_CI_HOME=r'C:\ApolloCI',RUNNER_ENVIRONMENT='self-hosted',
                         GITHUB_REPOSITORY='petetheprogrammer/cv',GITHUB_ACTOR='petetheprogrammer',
                         GITHUB_TRIGGERING_ACTOR='petetheprogrammer',GITHUB_WORKSPACE=r'C:\ApolloCI\runner\_work\cv\cv')
                result=subprocess.run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(root/script)],
                                      env=env,capture_output=True,text=True,timeout=30)
                self.assertNotEqual(result.returncode,0,result.stdout+result.stderr)
                self.assertIn('Windows',result.stderr)
                self.assertNotIn('Cannot find',result.stderr)

    def test_sixteen_compiler_jobs_reach_cmake_but_seventeen_are_rejected(self):
        import shutil
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary); (root/'tools').mkdir()
            shutil.copy2(ROOT/'tools/build.ps1',root/'tools/build.ps1')
            harness=root/'probe.ps1'
            harness.write_text('''param([int]$Jobs)
$ErrorActionPreference='Stop'
function cmake { Write-Output ('CMAKE: '+($args -join ' ')); $global:LASTEXITCODE=0 }
& "$PSScriptRoot/tools/build.ps1" -Stage Build -MaxBuildJobs $Jobs
''')
            for jobs, succeeds in [(8,True),(16,True),(17,False)]:
                result=subprocess.run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(harness),'-Jobs',str(jobs)],capture_output=True,text=True,timeout=30)
                self.assertEqual(result.returncode==0,succeeds,result.stdout+result.stderr)
                if succeeds: self.assertIn('--parallel '+str(jobs),result.stdout)

    def test_non_ci_invocation_is_rejected_before_any_cleanup(self):
        result = subprocess.run(['powershell.exe', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
                                 str(ROOT / 'tools/ci-runner/Prepare-LocalCiJob.ps1')],
                                env=dict(os.environ, APOLLO_CI_HOME='not-the-ci-directory'),
                                capture_output=True, text=True, timeout=30)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('Unexpected local runner identity', result.stderr)

    def test_install_requires_elevation_before_any_machine_change(self):
        import ctypes
        if ctypes.windll.shell32.IsUserAnAdmin(): self.skipTest('Must exercise non-elevated refusal')
        result = subprocess.run(['powershell.exe', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
                                 str(ROOT / 'tools/ci-runner/Install-ProxRunner.ps1'),
                                 '-BundleDirectory', str(ROOT), '-OwnerSid', 'S-1-5-21-1-2-3-1001',
                                 '-PythonExecutable', 'not-executed.exe'],
                                capture_output=True, text=True, timeout=30)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('administrator approval', result.stderr)


if __name__ == '__main__': unittest.main()
