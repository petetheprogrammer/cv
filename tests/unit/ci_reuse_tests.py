"""Behavioral fixtures for CI evidence selection, downloads and promotion."""
from copy import deepcopy
from datetime import datetime, timezone
import hashlib
import importlib.util
import io
import json
import os
from pathlib import Path
import stat
import sys
import tempfile
import unittest
from unittest.mock import patch
import urllib.error
import zipfile

import yaml

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('ci_verification', ROOT / 'tools/ci_verification.py')
ci = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ci)
NOW = datetime(2026, 10, 12, tzinfo=timezone.utc)
MAIN, TESTED, HEAD, TREE, BASE = (letter * 40 for letter in 'abcde')
REPO = 'owner/repo'


def zipped(files):
    result = io.BytesIO()
    with zipfile.ZipFile(result, 'w') as archive:
        for name, content in files.items():
            entry = zipfile.ZipInfo(name)
            # Keep hostile wire names intact even on Windows, where ZipInfo
            # normally converts a backslash to a slash while creating a ZIP.
            entry.filename = name
            archive.writestr(entry, content)
    return result.getvalue()


class FakeGitHub:
    repository = REPO

    def __init__(self):
        self.requests = []
        self.run = dict(id=10, workflow_id=50, path=ci.WORKFLOW, event='pull_request', status='completed',
                        conclusion='success', head_sha=HEAD, head_repository={'full_name': REPO},
                        repository={'full_name': REPO}, run_attempt=1, run_started_at='2026-10-11T23:00:00Z')
        self.pr = dict(number=3, merged=True, merge_commit_sha=MAIN,
                       base=dict(ref='main', repo={'full_name': REPO}),
                       head=dict(sha=HEAD, repo={'full_name': REPO}))
        self.jobs = [dict(name=name, status='completed', conclusion='success') for name in ci.JOBS]
        self.source = dict(sha=TESTED, tree={'sha': TREE}, parents=[{'sha': BASE}, {'sha': HEAD}])
        self.merged = dict(sha=MAIN, tree={'sha': TREE})
        self.latest = [dict(id=10)]
        payload = zipped({'Apollo/Apollo.exe': b'tested executable'})
        digest = hashlib.sha256(payload).hexdigest()
        name = f'Apollo-{TESTED}.zip'
        manifest = dict(commit=TESTED, sha256=digest, artifact=name, customerReleaseReady=False,
                        commercialEngineAvailable=True, gpuVerified=False, physicalTitanVerified=False)
        desktop = zipped({name: payload, name + '.sha256': f'{digest}  {name}\n',
                          f'Apollo-{TESTED}.json': json.dumps(manifest)})
        self.payloads = dict(enumerate((desktop, zipped({'licensing_tests.exe': b'native contract test', 'Qt6Core.dll': b'Qt'}),
                                        zipped({'windows.xml': '<testsuite tests="42"/>'}),
                                        zipped({'backend.trx': '<TestRun/>', 'lease-contract.json': '{"old":true}',
                                                'menu-contract.json': '{"old":true}'}), zipped({'server.zip': b'backend'})), 1))
        self.artifacts = [dict(id=index, name=f'{prefix}-{TESTED}', expired=False, size_in_bytes=len(self.payloads[index]),
                               digest='sha256:' + hashlib.sha256(self.payloads[index]).hexdigest(),
                               workflow_run=dict(id=10, head_sha=HEAD), created_at='2026-10-11T23:10:00Z')
                          for index, prefix in enumerate(ci.ARTIFACTS, 1)]

    def get(self, path):
        self.requests.append(path)
        routes = {
            f'commits/{MAIN}/pulls?per_page=100': [self.pr], 'pulls/3': self.pr,
            f'actions/workflows/verify.yml/runs?event=pull_request&head_sha={HEAD}&per_page=100': {'workflow_runs': self.latest},
            'actions/runs/10': self.run, 'actions/workflows/verify.yml': {'id': 50},
            'actions/runs/10/attempts/1/jobs?per_page=100': {'total_count': len(self.jobs), 'jobs': self.jobs},
            'actions/runs/10/artifacts?per_page=100': {'total_count': len(self.artifacts), 'artifacts': self.artifacts},
            f'git/commits/{TESTED}': self.source, f'git/commits/{MAIN}': self.merged,
        }
        if path not in routes:
            raise ValueError('Unexpected API request: ' + path)
        return deepcopy(routes[path])

    def download(self, artifact, destination):
        ci.copy_verified(io.BytesIO(self.payloads[artifact['id']]), destination, artifact['digest'])

    def plan(self):
        return ci.choose(self, MAIN, TREE, 'push', 'refs/heads/main', NOW)


class SelectionTests(unittest.TestCase):
    def test_identical_merge_tree_reuses_even_when_commit_id_changed(self):
        api = FakeGitHub()
        plan = api.plan()
        self.assertTrue(plan['reuse'])
        self.assertNotEqual(plan['tested_commit'], plan['commit'])
        self.assertEqual(plan['tree'], TREE)
        self.assertEqual(set(plan['artifacts']), set(ci.ARTIFACTS))

    def test_pr_manual_and_non_main_events_do_not_even_query_for_reuse(self):
        api = FakeGitHub()
        for event, ref in [('pull_request', 'refs/pull/3/merge'), ('workflow_dispatch', 'refs/heads/main'),
                           ('push', 'refs/heads/feature')]:
            self.assertFalse(ci.choose(api, MAIN, TREE, event, ref, NOW)['reuse'])
        self.assertEqual(api.requests, [])

    def test_source_and_run_boundaries(self):
        mutations = [
            lambda a: a.merged['tree'].update(sha='f' * 40),
            lambda a: a.source['tree'].update(sha='f' * 40),
            lambda a: a.source['parents'][1].update(sha=BASE),
            lambda a: a.run.update(head_sha=BASE),
            lambda a: a.run.update(path='.github/workflows/other.yml'),
            lambda a: a.run.update(workflow_id=99),
            lambda a: a.run.update(event='push'),
            lambda a: a.run.update(status='in_progress'),
            lambda a: a.run.update(conclusion='failure'),
            lambda a: a.run.update(conclusion='cancelled'),
            lambda a: a.run['head_repository'].update(full_name='fork/repo'),
            lambda a: a.run['repository'].update(full_name='other/repo'),
            lambda a: a.pr['head']['repo'].update(full_name='fork/repo'),
            lambda a: a.pr['base']['repo'].update(full_name='other/repo'),
            lambda a: a.pr.update(merged=False),
            lambda a: a.run.update(run_started_at='2026-10-01T00:00:00Z'),
            lambda a: a.run.update(run_started_at='2026-10-20T00:00:00Z'),
        ]
        for index, mutation in enumerate(mutations):
            with self.subTest(boundary=index):
                api = FakeGitHub(); mutation(api)
                with self.assertRaises((ValueError, KeyError)):
                    api.plan()

    def test_each_required_job_must_succeed_in_latest_attempt(self):
        for name in ci.JOBS:
            for status in ('failure', 'cancelled', 'skipped', None):
                with self.subTest(name=name, status=status):
                    api = FakeGitHub()
                    next(j for j in api.jobs if j['name'] == name)['conclusion'] = status
                    with self.assertRaises(ValueError): api.plan()
        api = FakeGitHub(); api.jobs.pop()
        with self.assertRaises(ValueError): api.plan()
        api = FakeGitHub(); api.jobs.append(deepcopy(api.jobs[0]))
        with self.assertRaises(ValueError): api.plan()
        api = FakeGitHub(); plan = api.plan(); api.run['run_attempt'] = 2
        with self.assertRaises(ValueError): ci.validate_plan(api, plan, NOW)
        api = FakeGitHub(); plan = api.plan(); api.latest.append(dict(id=11))
        with self.assertRaises(ValueError): ci.validate_plan(api, plan, NOW)

    def test_each_required_artifact_must_be_current_unique_and_digest_bound(self):
        for prefix in ci.ARTIFACTS:
            for field, value in [('expired', True), ('digest', None), ('digest', 'bad'),
                                 ('size_in_bytes', 0), ('created_at', '2026-10-10T23:00:00Z'),
                                 ('workflow_run', {'id': 999, 'head_sha': HEAD})]:
                with self.subTest(prefix=prefix, field=field):
                    api = FakeGitHub()
                    next(a for a in api.artifacts if a['name'] == f'{prefix}-{TESTED}')[field] = value
                    with self.assertRaises((ValueError, TypeError)): api.plan()
            api = FakeGitHub()
            api.artifacts = [a for a in api.artifacts if a['name'] != f'{prefix}-{TESTED}']
            with self.assertRaises(ValueError): api.plan()
        api = FakeGitHub(); api.artifacts.append(deepcopy(api.artifacts[0]))
        with self.assertRaises(ValueError): api.plan()

    def test_no_matching_pr_or_run_falls_back(self):
        api = FakeGitHub(); api.pr['merge_commit_sha'] = BASE
        self.assertFalse(api.plan()['reuse'])
        api = FakeGitHub(); api.latest = []
        self.assertFalse(api.plan()['reuse'])


class ArtifactTests(unittest.TestCase):
    def test_promotion_preserves_tested_zip_and_release_readiness(self):
        api = FakeGitHub(); plan = api.plan()
        with tempfile.TemporaryDirectory() as scratch:
            root = Path(scratch)
            ci.restore(api, plan, 'windows', root, NOW)
            manifest = json.loads((root / f'artifacts/release/Apollo-{MAIN}.json').read_text())
            self.assertEqual(manifest['commit'], MAIN)
            self.assertFalse(manifest['customerReleaseReady'])
            self.assertEqual(manifest['verificationSource'], plan)
            with zipfile.ZipFile(io.BytesIO(api.payloads[1])) as original:
                self.assertEqual((root / f'artifacts/release/Apollo-{MAIN}.zip').read_bytes(), original.read(f'Apollo-{TESTED}.zip'))
            self.assertTrue((root / 'artifacts/contract-runner/licensing_tests.exe').is_file())
            self.assertTrue((root / 'artifacts/verification/reused-desktop/windows.xml').is_file())

    def test_old_backend_contracts_never_satisfy_fresh_contract_requirement(self):
        api = FakeGitHub()
        with tempfile.TemporaryDirectory() as scratch:
            root = Path(scratch)
            ci.restore(api, api.plan(), 'backend', root, NOW)
            for name in ('lease-contract.json', 'menu-contract.json'):
                self.assertFalse((root / 'artifacts/verification/backend' / name).exists())
                self.assertTrue((root / 'artifacts/verification/backend/pr-evidence' / name).is_file())

    def test_tampered_download_or_changed_evidence_leaves_no_published_outputs(self):
        for item in (1, 2, 3):
            with self.subTest(artifact=item), tempfile.TemporaryDirectory() as scratch:
                api = FakeGitHub(); plan = api.plan(); api.payloads[item] += b'tampered'
                with self.assertRaises(ValueError): ci.restore(api, plan, 'windows', Path(scratch), NOW)
                self.assertEqual(list(Path(scratch).iterdir()), [])
        api = FakeGitHub(); plan = api.plan(); api.artifacts[0]['id'] = 20
        with tempfile.TemporaryDirectory() as scratch:
            with self.assertRaises(ValueError): ci.restore(api, plan, 'windows', Path(scratch), NOW)

    def test_manifest_and_sidecar_cannot_override_the_tested_archive(self):
        for field, value in [('commit', BASE), ('sha256', '0' * 64), ('customerReleaseReady', True),
                             ('physicalTitanVerified', True), ('artifact', '../other.zip')]:
            with self.subTest(field=field), tempfile.TemporaryDirectory() as scratch:
                root = Path(scratch); archive = root / 'artifact.zip'
                archive.write_bytes(FakeGitHub().payloads[1]); ci.extract(archive, root / 'payload')
                path = root / 'payload' / f'Apollo-{TESTED}.json'
                manifest = json.loads(path.read_text()); manifest[field] = value
                path.write_text(json.dumps(manifest))
                with self.assertRaises(ValueError): ci.promote_desktop(root / 'payload', MAIN, FakeGitHub().plan())

    def test_unsafe_archive_entries_are_rejected_before_any_extraction(self):
        for name in ('../escape', '/absolute', 'C:/absolute', 'folder\\escape', 'file:ads',
                     'CON', 'folder/file.', 'folder/file ', 'a/./b', 'a//b'):
            with self.subTest(name=name), tempfile.TemporaryDirectory() as scratch:
                root = Path(scratch); archive = root / 'bad.zip'
                archive.write_bytes(zipped({'safe.txt': 'ok', name: 'bad'}))
                with self.assertRaises(ValueError): ci.extract(archive, root / 'out')
                self.assertFalse((root / 'out').exists())
        with tempfile.TemporaryDirectory() as scratch:
            root = Path(scratch); archive = root / 'link.zip'
            with zipfile.ZipFile(archive, 'w') as z:
                entry = zipfile.ZipInfo('link'); entry.external_attr = (stat.S_IFLNK | 0o777) << 16
                z.writestr(entry, '../escape')
            with self.assertRaises(ValueError): ci.extract(archive, root / 'out')

    def test_storage_redirect_never_receives_the_github_credential(self):
        api = ci.GitHub(REPO, 'fixture-only-token')
        payload = b'fixture'; digest = 'sha256:' + hashlib.sha256(payload).hexdigest()
        calls = []
        def open_request(request, **kwargs):
            calls.append(request)
            if len(calls) == 1:
                raise urllib.error.HTTPError(request.full_url, 302, '', {'Location': 'https://test.blob.core.windows.net/artifact'}, None)
            return io.BytesIO(payload)
        with tempfile.TemporaryDirectory() as scratch, patch.object(api.opener, 'open', side_effect=open_request):
            ci.GitHub.download(api, {'id': 1, 'digest': digest}, Path(scratch) / 'artifact')
        self.assertEqual(calls[0].get_header('Authorization'), 'Bearer fixture-only-token')
        self.assertIsNone(calls[1].get_header('Authorization'))
        for url in ('http://test.blob.core.windows.net/x', 'https://evil.com/x',
                    'https://test.blob.core.windows.net.evil.com/x', 'https://token@test.blob.core.windows.net/x',
                    'https://test.blob.core.windows.net:444/x', 'https://test.blob.core.windows.net/x#secret'):
            with self.subTest(url=url), self.assertRaises(ValueError): ci.storage_url(url)


class WorkflowTests(unittest.TestCase):
    def test_full_jobs_are_only_skipped_after_verified_restore(self):
        data = yaml.load((ROOT / ci.WORKFLOW).read_text(), Loader=yaml.BaseLoader)
        self.assertEqual({j['name'] for j in data['jobs'].values()}, ci.JOBS)
        for kind in ('windows', 'backend'):
            steps = data['jobs'][kind]['steps']
            restore = next(s for s in steps if s.get('id') == 'reuse')
            self.assertEqual(restore['env']['REUSE_PLAN'], '${{ needs.plan.outputs.plan }}')
            self.assertNotIn('if', restore)
            self.assertNotIn('continue-on-error', restore)
        backend = data['jobs']['backend']['steps']
        for name in ('Restore pinned backend dependencies', 'Compile backend and test code',
                     'Verify backend produced desktop sign-in contract files', 'Publish versioned server',
                     'Inventory the exact published backend'):
            self.assertNotIn('if', next(s for s in backend if s.get('name') == name))
        fresh = next(s for s in backend if s.get('name', '').startswith('Issue fresh licensing'))
        self.assertEqual(fresh['if'], "steps.reuse.outputs.reused == 'true'")
        self.assertIn('Menu_is_signed_short_lived', fresh['run'])
        self.assertIn('Lease_is_signed_package_bound', fresh['run'])
        self.assertEqual(data['permissions'], {'contents': 'read', 'actions': 'read', 'pull-requests': 'read'})

    def test_cli_falls_back_on_api_or_download_failure_without_exposing_error(self):
        with tempfile.TemporaryDirectory() as scratch:
            root = Path(scratch)
            env = dict(GITHUB_REPOSITORY=REPO, GH_TOKEN='fixture', GITHUB_SHA=MAIN,
                       GITHUB_EVENT_NAME='push', GITHUB_REF='refs/heads/main',
                       GITHUB_OUTPUT=str(root / 'output'), GITHUB_STEP_SUMMARY=str(root / 'summary'))
            for command in ('plan', 'windows', 'backend'):
                with self.subTest(command=command):
                    (root / 'output').write_text(''); (root / 'summary').write_text('')
                    env['REUSE_PLAN'] = json.dumps(FakeGitHub().plan())
                    with patch.dict(os.environ, env), patch.object(sys, 'argv', ['ci', command]), \
                         patch.object(ci.subprocess, 'check_output', side_effect=[MAIN, TREE]), \
                         patch.object(ci.GitHub, 'get', side_effect=OSError('PRIVATE-URL-MUST-NOT-APPEAR')):
                        ci.main()
                    if command == 'plan':
                        self.assertFalse(json.loads((root / 'output').read_text().split('=', 1)[1])['reuse'])
                    else:
                        self.assertEqual((root / 'output').read_text(), 'reused=false\n')
                    self.assertNotIn('PRIVATE', (root / 'summary').read_text())


if __name__ == '__main__':
    unittest.main()
