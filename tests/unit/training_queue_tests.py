"""Real ZIP discovery and queue orchestration guards; never start a GPU job."""
from contextlib import redirect_stdout
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
from types import SimpleNamespace
import zipfile

import yaml

sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'tools/aim'))
import training_queue as queue


class QueueTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.downloads = self.root/'Downloads'
        self.downloads.mkdir()
        self.config = {'schema': 'apollo.overwatch-training-queue/1',
                       'watch_dirs': [str(self.downloads)], 'stable_seconds': 20,
                       'epochs': 100, 'patience': 20, 'pause_apollo_vision': False,
                       'sources': [{'id': source, 'name': source, 'workspace': 'ow2',
                                    'project': source, 'version': 4,
                                    'url': f'https://universe.roboflow.com/ow2/{source}/dataset/4'}
                                   for source in ('bodies', 'teams', 'players')]}

    def archive(self, filename, source=None, obb=False):
        source = source or self.config['sources'][0]
        path = self.downloads/filename
        metadata = {'names': ['ally', 'enemy'], 'train': 'train/images', 'val': 'valid/images'}
        if not obb:
            metadata['roboflow'] = {key: source[key] for key in ('workspace', 'project', 'version')}
        with zipfile.ZipFile(path, 'w') as archive:
            archive.writestr('data.yaml', yaml.safe_dump(metadata))
            archive.writestr('README.dataset.txt', f'https://universe.roboflow.com/{source["workspace"]}/{source["project"]}\n')
            archive.writestr('README.roboflow.txt', f'OW body detector - v{source["version"]} 2026-09-21\nNo augmentations.\n')
            archive.writestr('train/labels/frame.txt', '1 .2 .2 .4 .2 .4 .5 .2 .5\n' if obb else '1 .3 .35 .2 .3\n')
        return path

    def stable_scan(self, config=None):
        scanner = queue.DownloadScanner(stable_seconds=20)
        first = scanner.scan(config or self.config, now=0)
        return first, scanner.scan(config or self.config, now=21)

    def resumed_queue(self, training_complete):
        directory = self.root/'queue'
        directory.mkdir()
        output = self.root/'model-run'
        data, report, baseline = (self.root/name for name in ('prepared.yaml', 'combination.json', 'baseline.yaml'))
        for path in (data, report, baseline):
            path.write_text('{}')
        checkpoint = self.root/'parent.pt'
        checkpoint.write_bytes(b'test checkpoint; never loaded')
        parent = {'sha256': 'test-parent-sha', 'classes': ['ally', 'enemy'],
                  'checkpoint': str(checkpoint), 'original': {'data': str(baseline)}}
        config = {**self.config, 'parent_manifest': str(self.root/'parent.json'),
                  'parent_sha256': parent['sha256'], 'output_root': str(self.root/'new-runs')}
        prepared = {'data': str(data), 'report': str(report), 'parent_checkpoint': str(checkpoint),
                    'parent_sha256': parent['sha256']}
        queue.write_json(directory/'prepared.json', prepared)
        queue.write_json(directory/'resolved-config.json', config)
        queue.write_json(directory/'queue-status.json', {'state': 'comparing' if training_complete else 'ready', 'output': str(output)})
        if training_complete:
            weights = output/'training/weights'
            weights.mkdir(parents=True)
            (weights/'best.pt').write_bytes(b'test child checkpoint; never loaded')
            queue.write_json(output/'final-status.json', {'state': 'complete'})
            queue.write_json(output/'overwatch-red-blue.json', {})
        return config, directory, parent, output, prepared

    def test_real_yaml_and_obb_readme_exports_discover_by_metadata(self):
        for obb in (False, True):
            with self.subTest(obb=obb):
                path = self.archive(f'non-obvious-name-{obb}.zip', obb=obb)
                first, stable = self.stable_scan()
                self.assertNotIn('bodies', first['archives'])
                self.assertEqual(stable['archives']['bodies'], str(path.resolve()))
                self.assertEqual({item['id'] for item in stable['missing']}, {'teams', 'players'})
                path.unlink()

    def test_shared_archive_identity_dict_schema_is_used(self):
        source = self.config['sources'][0]
        identity = {key: source[key] for key in ('workspace', 'project', 'version')}
        with patch('batch_data.get_archive_identity', return_value=identity) as shared:
            self.assertEqual(queue.archive_identity(self.downloads/'anything.zip'), ('ow2', 'bodies', 4))
        shared.assert_called_once()

    def test_duplicate_project_versions_are_rejected_even_with_different_ids(self):
        config = {**self.config, 'sources': [dict(source) for source in self.config['sources']]}
        config['sources'][1]['project'] = config['sources'][0]['project']
        with self.assertRaisesRegex(ValueError, 'identities must be distinct'):
            queue.DownloadScanner().scan(config)

    def test_wrong_project_or_version_cannot_be_selected_by_filename(self):
        for key, value in (('workspace', 'different'), ('project', 'different'), ('version', 3)):
            with self.subTest(key=key):
                source = {**self.config['sources'][0], key: value}
                path = self.archive('bodies.v4.yolov8.zip', source)
                _, stable = self.stable_scan()
                self.assertFalse(stable['archives'])
                path.unlink()

    def test_changed_file_must_finish_another_stable_period(self):
        path = self.archive('source.zip')
        scanner = queue.DownloadScanner(stable_seconds=20)
        scanner.scan(self.config, now=0)
        stat = path.stat()
        os.utime(path, ns=(stat.st_atime_ns, stat.st_mtime_ns+1_000_000))
        self.assertFalse(scanner.scan(self.config, now=21)['archives'])
        self.assertFalse(scanner.scan(self.config, now=40)['archives'])
        self.assertIn('bodies', scanner.scan(self.config, now=42)['archives'])

    def test_partial_download_suffixes_and_incomplete_zip_are_not_ready(self):
        partial = self.archive('bodies.zip.crdownload')
        self.archive('bodies.zip.part')
        incomplete = self.downloads/'bodies.zip'
        incomplete.write_bytes(partial.read_bytes()[:30])
        scanner = queue.DownloadScanner(20)
        scanner.scan(self.config, now=0)
        self.assertFalse(scanner.scan(self.config, now=21)['archives'])
        incomplete.write_bytes(partial.read_bytes())
        self.assertFalse(scanner.scan(self.config, now=22)['archives'])
        self.assertIn('bodies', scanner.scan(self.config, now=43)['archives'])

    def test_one_export_per_project_prefers_boxes_and_never_combines_copies(self):
        boxes = self.archive('bodies.v4.yolov8.zip')
        obb = self.archive('bodies.v4.yolov8-obb.zip', obb=True)
        newer = obb.stat().st_mtime_ns+1_000_000
        os.utime(obb, ns=(newer, newer))
        _, stable = self.stable_scan()
        self.assertEqual(stable['archives'], {'bodies': str(boxes.resolve())})

    def test_training_command_preserves_color_gpu_resource_and_lineage_options(self):
        config = {**self.config, 'epochs': 100, 'patience': 0}
        prepared = {'data': str(self.root/'data with spaces/data.yaml'),
                    'parent_checkpoint': str(self.root/'parent with spaces/best.pt'),
                    'report': str(self.root/'reviewed combination.json')}
        output = self.root/'output with spaces'
        cancel = self.root/'cancel.request'
        command = queue.training_command(config, prepared, output, cancel)
        self.assertEqual(command[0], sys.executable)
        self.assertEqual(command[1], '-u')
        self.assertEqual(Path(command[2]).name, 'train.py')
        expected = {'--data': prepared['data'], '--weights': prepared['parent_checkpoint'],
                    '--combination': prepared['report'], '--target-class': 'enemy', '--epochs': '100',
                    '--patience': '0', '--batch': '16', '--workers': '2', '--size': '640',
                    '--mosaic': '0', '--preprocessing': 'stretch', '--optimizer': 'AdamW',
                    '--learning-rate': '0.0005', '--cancel': str(cancel), '--output': str(output)}
        for flag, value in expected.items():
            self.assertEqual(command[command.index(flag)+1], value, flag)
        self.assertIn('--preserve-team-colors', command)
        self.assertNotIn('--reset-classifier', command)

    def test_cancelled_wait_never_prepares_or_launches_training(self):
        directory = self.root/'queue'
        directory.mkdir()
        missing = {'archives': {}, 'missing': [{'id': 'bodies'}], 'read_errors': []}
        def cancel_after_first_wait(_):
            (directory/'cancel.request').touch()
        with patch.object(queue.DownloadScanner, 'scan', return_value=missing) as scanner, \
             patch.object(queue.time, 'sleep', side_effect=cancel_after_first_wait), \
             patch.object(queue.subprocess, 'Popen', side_effect=AssertionError('No child may start')), \
             patch.object(queue.subprocess, 'run', side_effect=AssertionError('No app command may run')):
            result = queue.run_queue(self.config, directory)
        self.assertEqual(scanner.call_count, 1)
        self.assertEqual(result['state'], 'cancelled')
        self.assertFalse((directory/'prepared.json').exists())
        self.assertEqual(json.loads((directory/'queue-status.json').read_text())['state'], 'cancelled')

    def test_existing_cancel_request_is_respected_before_scanning(self):
        directory = self.root/'queue'
        directory.mkdir()
        (directory/'cancel.request').touch()
        with patch.object(queue.DownloadScanner, 'scan', side_effect=AssertionError('No scan after cancellation')), \
             patch.object(queue.subprocess, 'Popen', side_effect=AssertionError('No GPU job')):
            result = queue.run_queue(self.config, directory)
        self.assertEqual(result['state'], 'cancelled')

    def test_queue_lock_rejects_duplicate_runner_and_releases_after_exit(self):
        path = self.root/'queue.lock'
        with queue.QueueLock(path):
            with self.assertRaisesRegex(RuntimeError, 'already running'):
                with queue.QueueLock(path):
                    self.fail('Second queue lock acquired')
        with queue.QueueLock(path):
            pass

    def test_read_only_check_finds_all_sources_without_starting_queue_or_gpu(self):
        for source in self.config['sources']:
            self.archive(source['id']+'.zip', source)
        config_path = self.root/'config.json'
        config_path.write_text(json.dumps(self.config))
        directory = self.root/'never-created-queue'
        captured = io.StringIO()
        argv = ['training_queue.py', '--config', str(config_path), '--queue-dir', str(directory), '--check']
        with patch.object(sys, 'argv', argv), redirect_stdout(captured), \
             patch.object(queue, 'run_queue', side_effect=AssertionError('Check must not run queue')), \
             patch.object(queue.subprocess, 'Popen', side_effect=AssertionError('Check must not launch GPU')), \
             patch.object(queue.subprocess, 'run', side_effect=AssertionError('Check must not change Apollo')):
            self.assertEqual(queue.main(), 0)
        scan = json.loads(captured.getvalue())
        self.assertEqual(set(scan['archives']), {'bodies', 'teams', 'players'})
        self.assertFalse(scan['missing'])
        self.assertFalse(directory.exists())

    def test_completed_queue_does_not_launch_training_again(self):
        directory = self.root/'queue'
        directory.mkdir()
        queue.write_json(directory/'resolved-config.json', self.config)
        queue.write_json(directory/'queue-status.json', {'state': 'complete', 'manifest': 'saved-model.json'})
        with patch.object(queue.subprocess, 'Popen', side_effect=AssertionError('Do not retrain completed queue')):
            self.assertEqual(queue.run_queue(self.config, directory)['state'], 'complete')

    def test_completed_queue_rejects_changed_frozen_config_before_returning(self):
        directory = self.root/'queue'
        directory.mkdir()
        queue.write_json(directory/'resolved-config.json', self.config)
        queue.write_json(directory/'queue-status.json', {'state': 'complete'})
        with self.assertRaisesRegex(ValueError, 'configuration changed'):
            queue.run_queue({**self.config, 'epochs': 101}, directory)

    def test_resume_skips_downloads_and_rechecks_both_existing_comparison_reports(self):
        config, directory, parent, output, prepared = self.resumed_queue(training_complete=True)
        for label in ('combined', 'previous_baseline'):
            queue.write_json(output/(label+'-comparison.json'), {'stale': True})
        commands = []
        def comparison_process(command, **_):
            self.assertEqual(Path(command[2]).name, 'compare_team_models.py')
            self.assertEqual(command[command.index('--parent')+1], parent['checkpoint'])
            self.assertEqual(command[command.index('--run')+1], str(output))
            self.assertEqual(command[command.index('--confidence')+1], '.29')
            self.assertEqual(command[command.index('--cancel')+1], str(directory/'cancel.request'))
            commands.append(command)
            destination = Path(command[command.index('--output')+1])
            queue.write_json(destination, {'comparison_test_complete': True})
            return SimpleNamespace(pid=34567, returncode=0, poll=lambda: 0)
        with patch('lineage.inspect_model', return_value=parent), \
             patch('batch_data.prepare_additions', side_effect=AssertionError('Do not reprepare on resume')), \
             patch.object(queue.DownloadScanner, 'scan', side_effect=AssertionError('Downloads may have moved')), \
             patch.object(queue.subprocess, 'Popen', side_effect=comparison_process), \
             patch.object(queue.subprocess, 'run', side_effect=AssertionError('No app mutation in test')):
            result = queue.run_queue(config, directory)
        self.assertEqual(result['state'], 'complete')
        self.assertEqual(len(commands), 2)
        self.assertEqual({command[command.index('--data')+1] for command in commands},
                         {prepared['data'], parent['original']['data']})
        for path in result['comparisons'].values():
            self.assertEqual(json.loads(Path(path).read_text()), {'comparison_test_complete': True})

    def test_ctrl_c_cooperatively_cancels_child_and_keeps_pid_until_confirmed_exit(self):
        config, directory, parent, _, _ = self.resumed_queue(training_complete=False)
        polls, sleeps, observed = [], [], []
        process = SimpleNamespace(pid=45678, returncode=None)
        def poll():
            polls.append(True)
            if len(polls) == 3:
                process.returncode = 130
                return 130
            return None
        process.poll = poll
        def sleep(_):
            sleeps.append(True)
            if len(sleeps) == 1:
                raise KeyboardInterrupt()
            observed.append(json.loads((directory/'queue-status.json').read_text()))
        with patch('lineage.inspect_model', return_value=parent), \
             patch.object(queue.DownloadScanner, 'scan', side_effect=AssertionError('Resume must not scan')), \
             patch.object(queue.subprocess, 'Popen', return_value=process) as launch, \
             patch.object(queue.time, 'sleep', side_effect=sleep):
            result = queue.run_queue(config, directory)
        self.assertEqual(launch.call_count, 1)
        self.assertTrue((directory/'cancel.request').exists())
        self.assertEqual(observed[0]['state'], 'cancelling')
        self.assertEqual(observed[0]['child_pid'], 45678)
        self.assertEqual(result['state'], 'cancelled')
        self.assertIsNone(result['child_pid'])

    def test_cancel_timeout_keeps_live_child_pid_and_blocks_restart(self):
        config, directory, parent, _, _ = self.resumed_queue(training_complete=False)
        process = SimpleNamespace(pid=56789, returncode=None, poll=lambda: None)
        with patch('lineage.inspect_model', return_value=parent), \
             patch.object(queue.DownloadScanner, 'scan', side_effect=AssertionError('Resume must not scan')), \
             patch.object(queue.subprocess, 'Popen', return_value=process), \
             patch.object(queue.time, 'sleep', side_effect=KeyboardInterrupt()), \
             patch.object(queue.time, 'monotonic', side_effect=[0., 31.]):
            result = queue.run_queue(config, directory)
        self.assertEqual(result['state'], 'cancelling')
        self.assertEqual(result['child_pid'], 56789)
        self.assertTrue((directory/'cancel.request').exists())
        with patch.object(queue, 'process_alive', return_value=True), \
             patch.object(queue.subprocess, 'Popen', side_effect=AssertionError('Live child must block new work')):
            with self.assertRaisesRegex(RuntimeError, 'child is still running'):
                queue.run_queue(config, directory)

    def test_orphaned_live_child_prevents_duplicate_training_after_restart(self):
        directory = self.root/'queue'
        directory.mkdir()
        queue.write_json(directory/'queue-status.json', {'state': 'training', 'child_pid': 12345})
        with patch.object(queue, 'process_alive', return_value=True), \
             patch.object(queue.subprocess, 'Popen', side_effect=AssertionError('Do not duplicate live child')):
            with self.assertRaisesRegex(RuntimeError, 'child is still running'):
                queue.run_queue(self.config, directory)


if __name__ == '__main__':
    unittest.main()
