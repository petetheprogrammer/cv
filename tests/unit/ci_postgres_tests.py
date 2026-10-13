"""Exercise registry failures, readiness, cleanup ownership and workflow wiring."""
import importlib.util
import io
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import yaml

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('ci_postgres', ROOT / 'tools/ci_postgres.py')
pg = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pg)
ENV = dict(GITHUB_ACTIONS='true', RUNNER_OS='Linux', RUNNER_ENVIRONMENT='github-hosted',
           GITHUB_JOB='backend', GITHUB_RUN_ID='123', GITHUB_RUN_ATTEMPT='2',
           APOLLO_TEST_DATABASE_IS_DISPOSABLE='true', APOLLO_TEST_PG_CONNECTION=pg.CONNECTION)
NAME, LABELS = pg.identity(ENV)
CID = 'a' * 64


class FakeDocker:
    def __init__(self, failures=()):
        self.calls = []
        self.failures = set(failures)
        self.exists = False
        self.labels = LABELS.copy()
        self.digest = pg.DIGEST
        self.state = {'Running': True, 'Health': {'Status': 'healthy'}}
        self.version = '17.11 (Debian 17.11-1.pgdg12+1)\n'

    def __call__(self, *args, **options):
        self.calls.append((args, options))
        result, code = '', 0
        if args[0] == 'ps':
            result = CID if self.exists else ''
        elif args[:2] == ('image', 'inspect'):
            result = json.dumps(['library/postgres@' + self.digest])
        elif args[0] == 'inspect':
            result = json.dumps(self.labels if args[-1] == '{{json .Config.Labels}}' else self.state)
        elif args[0] == 'pull':
            code = 1 if args[-1] in self.failures else 0
        elif args[0] == 'run':
            self.exists = True
            result = CID + '\n'
        elif args[0] == 'exec':
            result = self.version
        elif args[0] == 'rm':
            self.exists = False
        elif args[0] != 'logs':
            raise AssertionError(args)
        return subprocess.CompletedProcess(args, code, result, 'toomanyrequests' if code else '')


class PostgresTests(unittest.TestCase):
    def test_registries_share_the_original_immutable_pin(self):
        self.assertEqual(pg.DIGEST, 'sha256:639ab7ceb90e13123085b741fb31ef493fba25463002f6da665352e7b534b652')
        self.assertEqual(pg.IMAGES, tuple(repo + ':17.11-bookworm@' + pg.DIGEST for repo in
                                        ('public.ecr.aws/docker/library/postgres', 'docker.io/library/postgres')))

    def test_success_does_not_download_from_the_second_registry(self):
        docker, report = FakeDocker(), {}
        self.assertEqual(pg.pull(docker, report), pg.IMAGES[0])
        self.assertEqual(len(report['pulls']), 1)

    def test_ecr_limit_falls_back_without_changing_the_image_version_or_digest(self):
        docker, report = FakeDocker([pg.IMAGES[0]]), {}
        self.assertEqual(pg.pull(docker, report), pg.IMAGES[1])
        self.assertEqual([p['exitCode'] for p in report['pulls']], [1, 0])
        self.assertTrue(all('--platform' in args and options['timeout'] == 180 for args, options in docker.calls if args[0] == 'pull'))

    def test_both_registries_failing_never_starts_a_container(self):
        docker = FakeDocker(pg.IMAGES)
        with self.assertRaisesRegex(ValueError, 'Both pinned PostgreSQL registries failed'):
            pg.start(docker, NAME, LABELS, {}, Path('unused'))
        self.assertFalse(any(args[0] == 'run' for args, _ in docker.calls))

    def test_a_wrong_digest_is_fatal_and_does_not_try_to_hide_the_mismatch(self):
        docker = FakeDocker()
        docker.digest = 'sha256:' + 'b' * 64
        with self.assertRaisesRegex(ValueError, 'required digest'):
            pg.start(docker, NAME, LABELS, {}, Path('unused'))
        self.assertEqual(sum(args[0] == 'pull' for args, _ in docker.calls), 1)
        self.assertFalse(docker.exists)

    def test_ready_database_exposes_only_loopback_and_publishes_its_id(self):
        docker, report = FakeDocker(), {}
        with tempfile.TemporaryDirectory() as folder:
            output = Path(folder) / 'output'
            pg.start(docker, NAME, LABELS, report, output)
            self.assertEqual(output.read_text(), f'container_id={CID}\n')
        args = next(args for args, _ in docker.calls if args[0] == 'run')
        self.assertIn('127.0.0.1:5432:5432', args)
        self.assertIn('--pull=never', args)
        self.assertEqual(args[-1], pg.IMAGES[0])
        self.assertTrue(report['ready'])
        self.assertFalse(any(flag in args for flag in ('--privileged', '--network=host', '--volume', '-v')))

    def test_unhealthy_exited_wrong_version_and_timeout_do_not_publish_ready_output(self):
        cases = [('unhealthy', {'Running': True, 'Health': {'Status': 'unhealthy'}}, '17.11'),
                 ('exited', {'Running': False}, '17.11'),
                 ('version', {'Running': True, 'Health': {'Status': 'healthy'}}, '18.0'),
                 ('timeout', {'Running': True, 'Health': {'Status': 'starting'}}, '17.11')]
        for name, state, version in cases:
            with self.subTest(case=name), tempfile.TemporaryDirectory() as folder:
                docker = FakeDocker()
                docker.state, docker.version = state, version
                output = Path(folder) / 'output'
                with self.assertRaises(ValueError):
                    pg.start(docker, NAME, LABELS, {}, output, sleep=lambda _: None)
                self.assertFalse(output.exists())
                report = {}
                pg.stop(docker, NAME, LABELS, report)
                self.assertTrue(report['removed'])
                self.assertFalse(docker.exists)

    def test_existing_database_is_not_reused(self):
        docker = FakeDocker()
        docker.exists = True
        with self.assertRaisesRegex(ValueError, 'refusing to reuse'):
            pg.start(docker, NAME, LABELS, {}, Path('unused'))
        self.assertFalse(any(args[0] in ('run', 'pull', 'rm') for args, _ in docker.calls))

    def test_cleanup_requires_matching_run_ownership_and_removes_anonymous_volume(self):
        docker = FakeDocker()
        docker.exists = True
        docker.labels = {'apollo.ci.postgres': 'another-run'}
        with self.assertRaisesRegex(ValueError, 'ownership label'):
            pg.stop(docker, NAME, LABELS, {})
        self.assertFalse(any(args[0] in ('logs', 'rm') for args, _ in docker.calls))
        docker.labels = LABELS
        pg.stop(docker, NAME, LABELS, {})
        self.assertIn((('rm', '--force', '--volumes', CID), {}), docker.calls)

    def test_cleanup_is_noop_when_pull_failed_before_container_creation(self):
        docker, report = FakeDocker(), {}
        pg.stop(docker, NAME, LABELS, report)
        self.assertTrue(report['removed'])
        self.assertEqual(len(docker.calls), 1)

    def test_guard_refuses_local_live_or_unidentified_database_environments(self):
        for key in ENV:
            with self.subTest(key=key), self.assertRaises(ValueError):
                pg.identity(dict(ENV, **{key: 'unexpected'}))

    def test_timeout_is_a_recorded_failure_that_can_trigger_registry_fallback(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(pg.subprocess, 'run', side_effect=subprocess.TimeoutExpired('docker', 180)):
            result = pg.Docker(Path(folder))('pull', pg.IMAGES[0], timeout=180, allow_failure=True)
            self.assertEqual(result.returncode, 124)
            self.assertIn('timed out', (Path(folder) / 'postgres-setup.log').read_text())

    def test_start_failure_still_writes_uploadable_evidence_and_returns_failure(self):
        with tempfile.TemporaryDirectory() as folder, patch.dict(os.environ, dict(ENV, GITHUB_OUTPUT=str(Path(folder) / 'output')), clear=True), \
                patch.object(pg, 'EVIDENCE', Path(folder)), patch.object(pg, 'Docker', return_value=FakeDocker(pg.IMAGES)), \
                patch('sys.argv', ['ci_postgres.py', 'start']), patch('sys.stdout', new_callable=io.StringIO):
            self.assertEqual(pg.main(), 1)
            report = json.loads((Path(folder) / 'postgres-start.json').read_text())
            self.assertFalse(report['success'])
            self.assertEqual(len(report['pulls']), 2)
            self.assertIn('Both pinned', report['error'])

    def test_workflow_starts_database_before_tests_and_cleans_before_evidence_upload(self):
        workflow = yaml.load((ROOT / '.github/workflows/verify.yml').read_text(), Loader=yaml.BaseLoader)
        job = workflow['jobs']['backend']
        self.assertNotIn('services', job)
        steps = job['steps']
        start = next(i for i, step in enumerate(steps) if step.get('id') == 'postgres')
        stop = next(i for i, step in enumerate(steps) if step.get('run') == 'python tools/ci_postgres.py stop')
        upload = next(i for i, step in enumerate(steps) if step.get('name') == 'Upload backend evidence')
        self.assertLess(start, next(i for i, step in enumerate(steps) if 'dotnet test ' in step.get('run', '')))
        self.assertLess(stop, upload)
        self.assertEqual(steps[stop]['if'], 'always()')
        self.assertNotIn('if', steps[start])
        self.assertNotIn('continue-on-error', steps[start])
        backup = next(step for step in steps if step.get('name') == 'Backup and restore disposable database')
        self.assertEqual(backup['env']['APOLLO_TEST_PG_CONTAINER'], '${{ steps.postgres.outputs.container_id }}')
        self.assertIn('-Container $env:APOLLO_TEST_PG_CONTAINER', backup['run'])
        self.assertEqual(job['env']['APOLLO_TEST_PG_CONNECTION'], pg.CONNECTION)


if __name__ == '__main__':
    unittest.main()
