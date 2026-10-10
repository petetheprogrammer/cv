"""Queue terminal snapshots and mocked Windows launch calls; no windows/GPU jobs."""
import json
import os
import shutil
from pathlib import Path
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
WATCH = ROOT/'tools/aim/watch_queue.ps1'
START = ROOT/'tools/aim/start_queue.ps1'
DEAD_PID = 2147483647


def quote(value):
    return "'"+str(value).replace("'", "''")+"'"


@unittest.skipUnless(os.name == 'nt', 'Windows queue terminal')
class QueueTerminalTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.queue = self.root/'queue with spaces'
        self.queue.mkdir()

    def write(self, name, value):
        path = self.queue/name
        path.write_text(json.dumps(value), encoding='utf-8')
        return path

    def powershell(self, script, *arguments):
        result = subprocess.run(['powershell.exe', '-NoProfile', '-NonInteractive',
                                 '-ExecutionPolicy', 'Bypass', '-File', str(script), *map(str, arguments)],
                                capture_output=True, text=True, timeout=15,
                                creationflags=subprocess.CREATE_NO_WINDOW)
        self.assertEqual(result.returncode, 0, result.stdout+'\n'+result.stderr)
        return result.stdout

    def watch(self):
        return self.powershell(WATCH, '-QueueDirectory', self.queue, '-Once')

    def mocked_start(self, switch='-NoWindow'):
        # Exercise the actual launcher in an isolated repository-shaped fixture.
        # Start-Process is mocked below; no installed training runtime is needed
        # and this inert executable is never launched.
        launcher = self.root/'fixture repo/tools/aim/start_queue.ps1'
        launcher.parent.mkdir(parents=True)
        shutil.copyfile(START, launcher)
        python = self.root/'fixture repo/.deps/ApolloTraining/Scripts/python.exe'
        python.parent.mkdir(parents=True)
        python.touch()
        config = self.root/'requested config.json'
        config.write_text(json.dumps({'epochs': 60, 'sources': [{}, {}, {}, {}]}))
        calls = self.root/'calls.json'
        stub = self.root/'mock-launch.ps1'
        stub.write_text("""$ErrorActionPreference='Stop'
$global:LaunchCalls=@()
function Start-Process {
 param($FilePath,$ArgumentList,$WorkingDirectory,$WindowStyle,[switch]$PassThru,$RedirectStandardOutput,$RedirectStandardError)
 $global:LaunchCalls+=@{file=$FilePath;arguments=@($ArgumentList);window=$WindowStyle;stdout=$RedirectStandardOutput;stderr=$RedirectStandardError}
 if($PassThru){return [pscustomobject]@{Id=2147483646}}
}
"""+f"& {quote(launcher)} -Config {quote(config)} -QueueDirectory {quote(self.queue)} {switch}\n"
        +f"ConvertTo-Json -InputObject @($global:LaunchCalls) -Depth 10 | Set-Content -LiteralPath {quote(calls)} -Encoding UTF8\n")
        output = self.powershell(stub)
        return json.loads(calls.read_text(encoding='utf-8-sig')), output

    def test_training_epochs_and_dataset_count_come_from_current_status(self):
        self.write('resolved-config.json', {'epochs': 60, 'sources': [{}, {}, {}, {}]})
        self.write('queue-status.json', {'state': 'training', 'pid': os.getpid(),
                   'progress': {'epoch': 7, 'epochs': 40, 'batch': 3, 'batches': 50}})
        output = self.watch()
        self.assertIn('4 reviewed datasets', output)
        self.assertIn('Epoch: 7 / 40 max | Batch: 3 / 50', output)
        self.assertNotIn('/ 100 max', output)

    def test_dead_monitor_reads_live_child_progress_instead_of_freezing_old_epoch(self):
        run = self.root/'run'
        run.mkdir()
        (run/'status.json').write_text(json.dumps({'epoch': 12, 'epochs': 60, 'gpu': 'test worker'}))
        self.write('queue-status.json', {'state': 'training', 'pid': DEAD_PID, 'child_pid': os.getpid(),
                   'command': ['python', '-u', 'train.py', '--output', str(run)],
                   'progress': {'epoch': 3, 'epochs': 60}})
        output = self.watch()
        self.assertIn('Status: worker_running', output)
        self.assertIn('Epoch: 12 / 60 max', output)
        self.assertNotIn('Epoch: 3', output)

    def test_cancelled_worker_with_dead_monitor_has_final_status(self):
        self.write('queue-status.json', {'state': 'cancelling', 'pid': DEAD_PID, 'child_pid': DEAD_PID})
        (self.queue/'cancel.request').touch()
        output = self.watch()
        self.assertIn('Status: cancelled', output)
        self.assertIn('queue and its worker have stopped', output)

    def test_dead_queue_is_reported_as_interrupted(self):
        self.write('queue-status.json', {'state': 'preparing', 'pid': DEAD_PID})
        output = self.watch()
        self.assertIn('Status: interrupted', output)
        self.assertIn('Reopen the Start shortcut', output)

    def test_reused_python_pid_cannot_make_old_queue_look_alive(self):
        self.write('queue-status.json', {'state': 'training', 'pid': os.getpid(),
                   'started_utc': '2000-01-01T00:00:00Z'})
        self.assertIn('Status: interrupted', self.watch())

    def test_startup_failure_shows_error_log_instead_of_waiting_forever(self):
        self.write('launcher-status.json', {'pid': DEAD_PID, 'stderr': str(self.root/'startup-errors.log')})
        output = self.watch()
        self.assertIn('Status: startup_failed', output)
        self.assertIn('startup-errors.log', output)

    def test_comparison_worker_progress_uses_distinct_output_status(self):
        destination = self.root/'combined-comparison.json'
        (self.root/'combined-comparison-status.json').write_text(json.dumps(
            {'state': 'comparing', 'model': 'new', 'images': 32, 'total': 201}))
        self.write('queue-status.json', {'state': 'comparing', 'pid': DEAD_PID, 'child_pid': os.getpid(),
                   'command': ['python', '-u', 'compare_team_models.py', '--output', str(destination)]})
        self.assertIn('new: 32 / 201 images', self.watch())

    def test_background_launcher_is_hidden_and_records_startup_errors(self):
        calls, _ = self.mocked_start()
        self.assertEqual(len(calls), 1)
        self.assertEqual(calls[0]['window'], 'Hidden')
        self.assertTrue(calls[0]['file'].endswith('python.exe'))
        self.assertIn('--config', calls[0]['arguments'])
        self.assertIn('"'+str(self.queue)+'"', calls[0]['arguments'])
        launch = json.loads((self.queue/'launcher-status.json').read_text(encoding='utf-8-sig'))
        self.assertEqual(launch['stderr'], calls[0]['stderr'])
        self.assertEqual(launch['pid'], 2147483646)

    def test_live_orphan_child_blocks_new_background_launch(self):
        self.write('queue-status.json', {'state': 'error', 'pid': DEAD_PID, 'child_pid': os.getpid()})
        calls, output = self.mocked_start()
        self.assertEqual(calls, [])
        self.assertIn('still running', output)

    def test_watch_only_opens_only_the_requested_visible_progress_window(self):
        calls, _ = self.mocked_start('-WatchOnly')
        self.assertEqual(len(calls), 1)
        self.assertEqual(calls[0]['file'], 'powershell.exe')
        self.assertEqual(calls[0]['window'], 'Normal')
        self.assertFalse((self.queue/'launcher-status.json').exists())


if __name__ == '__main__':
    unittest.main()
