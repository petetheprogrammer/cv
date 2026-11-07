"""Exercise real overlap, resource admission, cancellation and stage isolation."""
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading
import time
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('local_verification_scheduler_fixture', ROOT / 'tools/local_verification.py')
local = importlib.util.module_from_spec(spec)
spec.loader.exec_module(local)
scheduler = local.scheduler


def memory(available=24576):
    return dict(totalMiB=32768, availableMiB=available)


def stages(*keys):
    return [dict(name=scheduler.NAMES[k], shell='powershell', command='Write-Output done') for k in keys]


class SchedulerTests(unittest.TestCase):
    def test_full_plan_overlaps_build_with_python_and_bundle_with_backend(self):
        plan = local.selected_plan(ROOT, 'release', customer_models=True)
        graph = scheduler.graph(plan)
        compiling, python, backend, bundle = (threading.Event() for _ in range(4))
        lock = threading.Lock()
        active, done, observed = set(), set(), []
        def execute(i, allocation, update, cancel):
            node = graph[i]
            with lock:
                self.assertTrue(node['dependencies'] <= done)
                for j in active:
                    self.assertFalse(node['locks'] & graph[j]['locks'])
                active.add(i)
                observed.append((node['key'], allocation['workers']))
            if node['key'] == 'cpp':
                compiling.set()
                self.assertTrue(python.wait(5), 'Python did not overlap compilation')
            elif node['key'] == 'python':
                self.assertTrue(compiling.wait(5))
                python.set()
            elif node['key'] == 'backend':
                backend.set()
                self.assertTrue(bundle.wait(5), 'Bundle did not overlap backend')
            elif node['key'] == 'bundle':
                self.assertTrue(backend.wait(5))
                bundle.set()
            time.sleep(.005)
            with lock:
                active.remove(i)
                done.add(i)
        reports = []
        def notify(records, info):
            running = [r for r in records if r['status'] == 'running']
            self.assertLessEqual(sum(r['workers'] for r in running), 20)
            self.assertLessEqual(sum(r['memoryReservationMiB'] for r in running), info['memoryBudgetMiB'])
            self.assertLessEqual(len(running), 3)
            reports.append([dict(r) for r in records])
        scheduler.run(plan, execute, notify, cpus=24, memory=memory, interval=.005)
        self.assertIn(('cpp', 16), observed)
        self.assertIn(('backend', 16), observed)
        self.assertIn(('ctest', 16), observed)
        self.assertTrue(all(r['status'] == 'passed' for r in reports[-1]))

    def test_serial_profile_keeps_original_order_and_old_worker_limits(self):
        plan = local.selected_plan(ROOT, 'release', customer_models=True)
        observed = []
        def execute(i, chosen, *_):
            self.assertEqual(i, len(observed))
            self.assertLessEqual(chosen['workers'], 2 if chosen['kind'] in ('backend', 'ctest', 'tools') else 8)
            observed.append(i)
        scheduler.run(plan, execute, lambda *_: None, profile='serial', cpus=24, memory=memory, interval=.001)
        self.assertEqual(len(observed), len(plan))

    def test_failure_cancels_active_workers_and_does_not_start_dependents(self):
        plan = stages('tools', 'compiler', 'cpp', 'python', 'stats')
        compiling, cleaned = threading.Event(), threading.Event()
        seen, reports = [], []
        def execute(i, chosen, update, cancel):
            key = scheduler.graph(plan)[i]['key']
            seen.append(key)
            if key == 'cpp':
                compiling.set()
                self.assertTrue(cancel.wait(5))
                cleaned.set()
                raise InterruptedError('cancelled')
            if key == 'python':
                self.assertTrue(compiling.wait(5))
                raise ValueError('intentional regression failure')
        with self.assertRaisesRegex(ValueError, 'regression failure'):
            scheduler.run(plan, execute, lambda records, _: reports.append([dict(r) for r in records]),
                          cpus=24, memory=memory, interval=.005)
        self.assertTrue(cleaned.is_set())
        self.assertNotIn('stats', seen)
        self.assertEqual([r['status'] for r in reports[-1]], ['passed', 'passed', 'cancelled', 'failed', 'not run'])

    def test_memory_pressure_waits_recovers_and_reduces_compiler_workers(self):
        samples, observed = [], []
        def available():
            samples.append(1)
            return memory(4300 if len(samples) < 4 else 8192)
        def execute(i, chosen, *_):
            self.assertGreaterEqual(len(samples), 4)
            observed.append(chosen)
        scheduler.run(stages('tools', 'compiler', 'cpp'), execute, lambda *_: None,
                      cpus=24, memory=available, interval=.001)
        cpp = observed[-1]
        self.assertLess(cpp['workers'], 16)
        self.assertLessEqual(cpp['memoryMiB'], 4096)
        with self.assertRaisesRegex(TimeoutError, 'free RAM'):
            scheduler.run(stages('tools'), lambda *_: self.fail('started under memory pressure'), lambda *_: None,
                          cpus=24, memory=lambda: memory(4300), interval=.001, stall_timeout=.01)

    def test_small_cpu_and_unknown_stage_fail_safely(self):
        observed = []
        scheduler.run(stages('tools', 'compiler', 'cpp'),
                      lambda i, chosen, *_: observed.append(chosen['workers']), lambda *_: None,
                      cpus=4, memory=memory, interval=.001)
        self.assertTrue(all(n <= 2 for n in observed))
        with self.assertRaisesRegex(ValueError, 'mapping'):
            scheduler.graph([dict(name='unreviewed command')])
        with self.assertRaisesRegex(ValueError, 'duplicate'):
            scheduler.graph(stages('tools', 'tools'))
        for scope in ('python', 'desktop', 'backend', 'all'):
            scheduler.graph(local.selected_plan(ROOT, scope=scope))

    def test_ctest_worker_allocation_reaches_the_real_command_and_tools_budget(self):
        plan = stages('tools', 'ctest', 'backend')
        plan[1]['command'] = './tools/build.ps1 -Stage Test -MaxTestJobs 2'
        plan[2]['command'] = './server/scripts/Test-Backend.ps1 -MaxBuildJobs 2'
        observed = []
        def execute_step(number, step, root, run, env, *_):
            observed.append((step['command'], env))
            return {}
        real_run = scheduler.run
        state = dict(steps=[])
        with patch.object(local, 'execute_step', side_effect=execute_step), patch.object(local, 'save_state'), \
             patch.object(scheduler, 'run', side_effect=lambda *a, **kw: real_run(*a, **kw, cpus=24, memory=memory, interval=.001)):
            local.execute_stages(plan, ROOT, ROOT, {}, state, ROOT, 'fast')
        self.assertEqual(observed[0][1]['APOLLO_CACHE_HASH_WORKERS'], '8')
        self.assertIn('-MaxTestJobs 16', observed[1][0])
        self.assertEqual(observed[2][1]['DOTNET_PROCESSOR_COUNT'], '16')
        self.assertIn('-MaxBuildJobs 16', observed[2][0])

    @unittest.skipUnless(os.name == 'nt', 'Windows subprocess execution')
    def test_real_parallel_processes_isolate_environment_and_keep_compiler_export(self):
        plan = stages('tools', 'compiler', 'cpp', 'python')
        plan[1]['command'] = "'CMAKE_CXX_COMPILER_LAUNCHER=fixture-cache' | Out-File $env:GITHUB_ENV -Encoding utf8"
        for i, mine, other in ((2, 'cpp', 'python'), (3, 'python', 'cpp')):
            plan[i]['command'] = f'''
$ErrorActionPreference='Stop'
if ('{mine}' -eq 'cpp' -and $env:CMAKE_CXX_COMPILER_LAUNCHER -ne 'fixture-cache') {{ throw 'missing compiler export' }}
New-Item -ItemType File -Path '{mine}-started' | Out-Null
$deadline=[DateTime]::UtcNow.AddSeconds(10)
while (!(Test-Path '{other}-started')) {{
    if ([DateTime]::UtcNow -gt $deadline) {{ throw 'no overlap' }}
    Start-Sleep -Milliseconds 20
}}
@{{environment=$env:GITHUB_ENV;build=$env:APOLLO_BUILD_JOBS;dotnet=$env:DOTNET_PROCESSOR_COUNT;math=$env:OMP_NUM_THREADS}} | ConvertTo-Json -Compress
'''
        # The real Python runner's worker argument is replaced by execute_stages.
        plan[3]['command'] += "\n# --jobs 8\n"
        with tempfile.TemporaryDirectory(prefix='apollo-stage-') as temporary:
            root = Path(temporary)
            run, home = root/'run', root/'home'
            run.mkdir(); home.mkdir()
            env = local.environment(root, run, 'a'*40)
            state = dict(status='running', commit='a'*40, directory=str(run), steps=[])
            real_run = scheduler.run
            with patch.object(scheduler, 'run', side_effect=lambda *a, **kw: real_run(*a, **kw, cpus=24, memory=memory, interval=.01)):
                local.execute_stages(plan, root, run, env, state, home, 'fast')
            self.assertTrue(all(r['status'] == 'passed' for r in state['steps']))
            outputs = [json.loads((run/f'{i:02d}.log').read_text().strip()) for i in (3, 4)]
            self.assertNotEqual(outputs[0]['environment'], outputs[1]['environment'])
            self.assertEqual(outputs[0]['build'], str(state['steps'][2]['workers']))
            self.assertLessEqual(sum(r['workers'] for r in state['steps'][2:]), 20)
            self.assertTrue(all(item['math'] == '1' for item in outputs))
            self.assertNotIn('CMAKE_CXX_COMPILER_LAUNCHER', env)

    @unittest.skipUnless(os.name == 'nt', 'Windows process-tree cancellation')
    def test_failure_drains_service_wrapper_finally_cleanup(self):
        plan = stages('tools', 'compiler', 'cpp', 'backend', 'bundle')
        plan[3]['command'] = '''
try {
    New-Item -ItemType File backend-started | Out-Null
    Start-Sleep -Seconds 2
} finally { New-Item -ItemType File backend-cleaned | Out-Null }
'''
        plan[4]['command'] = '''
$deadline=[DateTime]::UtcNow.AddSeconds(10)
while (!(Test-Path backend-started)) {
    if ([DateTime]::UtcNow -gt $deadline) { throw 'backend did not start' }
    Start-Sleep -Milliseconds 20
}
throw 'bundle failed intentionally'
'''
        with tempfile.TemporaryDirectory(prefix='apollo-drain-') as temporary:
            root = Path(temporary)
            (root/'run').mkdir(); (root/'home').mkdir()
            state = dict(status='running', commit='a'*40, directory=str(root/'run'), steps=[])
            real_run = scheduler.run
            with patch.object(scheduler, 'run', side_effect=lambda *a, **kw: real_run(*a, **kw, cpus=24, memory=memory, interval=.01)):
                with self.assertRaisesRegex(ValueError, 'failed'):
                    local.execute_stages(plan, root, root/'run', local.environment(root, root/'run', 'a'*40), state, root/'home', 'fast')
            self.assertTrue((root/'backend-cleaned').exists())
            self.assertEqual(state['steps'][3]['status'], 'finished after failure')
            self.assertEqual(state['steps'][4]['status'], 'failed')

    @unittest.skipUnless(os.name == 'nt', 'Windows process-tree cancellation')
    def test_cancellation_stops_real_stage_process(self):
        with tempfile.TemporaryDirectory(prefix='apollo-cancel-') as temporary:
            root = Path(temporary)
            cancel = threading.Event()
            pid_file = root/'pid.txt'
            def cancel_when_started():
                deadline = time.monotonic() + 10
                while not pid_file.exists() and time.monotonic() < deadline:
                    time.sleep(.02)
                cancel.set()
            thread = threading.Thread(target=cancel_when_started)
            thread.start()
            try:
                with self.assertRaises(InterruptedError):
                    local.execute_step(1, dict(name='cancel probe', shell='powershell',
                        command="$PID | Set-Content pid.txt; Start-Sleep -Seconds 120"), root, root,
                        local.environment(root, root, 'a'*40), lambda *_: None, cancel)
            finally:
                thread.join(12)
            self.assertTrue(pid_file.exists())
            pid = int(pid_file.read_text(encoding='utf-8-sig').strip())
            result = subprocess.run(['powershell.exe', '-NoProfile', '-Command',
                                     f'if (Get-Process -Id {pid} -ErrorAction SilentlyContinue) {{ exit 1 }}'],
                                    capture_output=True, timeout=10)
            self.assertEqual(result.returncode, 0)


if __name__ == '__main__':
    unittest.main()
