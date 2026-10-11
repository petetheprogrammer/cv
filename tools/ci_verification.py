"""Reuse completed same-repository PR verification only for an identical Git tree.

This is evidence promotion, not a dependency cache. No production credentials,
write API calls, deployment actions, or recursive reuse of main runs are allowed.
Missing/unavailable evidence falls back to full verification in the affected job.
"""
from __future__ import annotations

import argparse
from datetime import datetime, timedelta, timezone
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import subprocess
import tempfile
import urllib.error
import urllib.parse
import urllib.request
import zipfile

WORKFLOW = '.github/workflows/verify.yml'
JOBS = {'Check for identical tested source', 'Windows desktop and Python',
        'Backend and PostgreSQL migrations', 'Desktop and backend compatibility', 'Release gate'}
ARTIFACTS = ('desktop', 'desktop-contract-runner', 'desktop-tests', 'backend-tests', 'backend')
MAX_ARCHIVE = 2 * 1024**3
MAX_EXPANDED = 4 * 1024**3


def require(condition, message):
    if not condition:
        raise ValueError(message)


def sha(value):
    require(isinstance(value, str) and re.fullmatch('[a-f0-9]{40}', value), 'Invalid source identity.')
    return value


def number(value):
    require(type(value) is int and value > 0, 'Invalid GitHub identifier.')
    return value


def stamp(value):
    result = datetime.fromisoformat(value.replace('Z', '+00:00'))
    require(result.tzinfo is not None, 'Timestamp has no timezone.')
    return result


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None


def storage_url(location):
    url = urllib.parse.urlsplit(location)
    require(url.scheme == 'https' and not url.username and not url.password and not url.fragment
            and url.port in (None, 443) and
            any((url.hostname or '').endswith(suffix) for suffix in
                ('.blob.core.windows.net', '.actions.githubusercontent.com')),
            'Unrecognized artifact storage origin.')
    return location


class GitHub:
    def __init__(self, repository, token):
        require(re.fullmatch(r'[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+', repository), 'Invalid repository.')
        self.repository, self.token = repository, token
        self.opener = urllib.request.build_opener(NoRedirect)

    def request(self, resource):
        require(re.fullmatch(r'[A-Za-z0-9/_?=&.%-]+', resource), 'Invalid API resource.')
        return urllib.request.Request(f'https://api.github.com/repos/{self.repository}/{resource}', headers={
            'Authorization': 'Bearer ' + self.token, 'Accept': 'application/vnd.github+json',
            'X-GitHub-Api-Version': '2022-11-28', 'User-Agent': 'ApolloVerification'})

    def get(self, resource):
        with self.opener.open(self.request(resource), timeout=30) as response:
            data = response.read(4 * 1024**2 + 1)
        require(len(data) <= 4 * 1024**2, 'API response too large.')
        return json.loads(data)

    def download(self, artifact, destination):
        try:
            self.opener.open(self.request(f"actions/artifacts/{number(artifact['id'])}/zip"), timeout=30).close()
            raise ValueError('Expected a signed artifact download redirect.')
        except urllib.error.HTTPError as response:
            require(response.code == 302, 'Artifact unavailable.')
            location = storage_url(response.headers.get('Location', ''))
        # The repository credential must never follow the storage redirect.
        with self.opener.open(urllib.request.Request(location), timeout=60) as response:
            copy_verified(response, destination, artifact['digest'])


def copy_verified(response, destination, digest):
    require(re.fullmatch('sha256:[a-f0-9]{64}', digest or ''), 'Artifact has no SHA-256 digest.')
    hashed, size = hashlib.sha256(), 0
    with destination.open('xb') as output:
        while block := response.read(1024**2):
            size += len(block)
            require(size <= MAX_ARCHIVE, 'Artifact too large.')
            hashed.update(block)
            output.write(block)
    require('sha256:' + hashed.hexdigest() == digest, 'Artifact digest mismatch.')


def extract(archive, destination):
    """Validate the complete ZIP before writing; no links or Windows aliases."""
    with zipfile.ZipFile(archive) as source:
        seen, total = set(), 0
        for item in source.infolist():
            require(item.orig_filename == item.filename, 'ZIP filename was normalized or truncated.')
            name = item.filename.rstrip('/')
            parts = PurePosixPath(name).parts
            require(name and not name.startswith('/') and '\\' not in name and ':' not in name
                    and all(part not in ('', '.', '..') and not part.endswith(('.', ' '))
                            and not re.fullmatch(r'(?i)(con|prn|aux|nul|com[0-9]|lpt[0-9])(\..*)?', part)
                            for part in name.split('/')) and parts,
                    'Unsafe artifact path.')
            require(name.casefold() not in seen and not item.flag_bits & 1
                    and not stat.S_ISLNK(item.external_attr >> 16), 'Unsafe or duplicate ZIP entry.')
            seen.add(name.casefold())
            total += item.file_size
            require(total <= MAX_EXPANDED and len(seen) <= 20000, 'Expanded artifact too large.')
        source.extractall(destination)


def successful_run(api, run_id, head, now):
    run = api.get(f'actions/runs/{number(run_id)}')
    workflow = api.get('actions/workflows/verify.yml')
    require(run['id'] == run_id and run['workflow_id'] == workflow['id'] and run['path'] == WORKFLOW
            and run['event'] == 'pull_request' and run['status'] == 'completed' and run['conclusion'] == 'success'
            and run['head_sha'] == sha(head) and run['head_repository']['full_name'] == api.repository
            and run['repository']['full_name'] == api.repository, 'PR verification is not eligible.')
    require(now - timedelta(days=7) <= stamp(run['run_started_at']) <= now, 'PR verification is too old.')
    attempt = number(run['run_attempt'])
    jobs = api.get(f'actions/runs/{run_id}/attempts/{attempt}/jobs?per_page=100')
    require(jobs['total_count'] == len(JOBS) and len(jobs['jobs']) == len(JOBS)
            and {job['name'] for job in jobs['jobs']} == JOBS
            and all(job['status'] == 'completed' and job['conclusion'] == 'success' for job in jobs['jobs']),
            'The latest PR attempt did not pass all required jobs.')
    return run


def eligible_artifacts(api, run):
    response = api.get(f"actions/runs/{run['id']}/artifacts?per_page=100")
    require(response['total_count'] == len(response['artifacts']) <= 100, 'Incomplete artifact list.')
    artifacts = response['artifacts']
    desktop = [a for a in artifacts if re.fullmatch('desktop-[a-f0-9]{40}', a['name'])]
    require(len(desktop) == 1, 'Ambiguous tested desktop identity.')
    tested = sha(desktop[0]['name'].removeprefix('desktop-'))
    chosen = {}
    for prefix in ARTIFACTS:
        matches = [a for a in artifacts if a['name'] == f'{prefix}-{tested}']
        require(len(matches) == 1, 'Required PR artifact missing or ambiguous.')
        item = matches[0]
        require(item['expired'] is False and 0 < item['size_in_bytes'] <= MAX_ARCHIVE
                and re.fullmatch('sha256:[a-f0-9]{64}', item.get('digest', ''))
                and item['workflow_run']['id'] == run['id']
                and item['workflow_run']['head_sha'] == run['head_sha']
                and stamp(item['created_at']) >= stamp(run['run_started_at']),
                'PR artifact expired, unverified, or from an earlier attempt.')
        chosen[prefix] = {key: item[key] for key in ('id', 'name', 'digest')}
    return tested, chosen


def validate_plan(api, plan, now):
    require(plan['schema'] == 1 and plan['reuse'] is True, 'No reuse plan.')
    commit, tree = sha(plan['commit']), sha(plan['tree'])
    pr = api.get(f"pulls/{number(plan['pr'])}")
    require(pr['merged'] is True and pr['merge_commit_sha'] == commit and pr['base']['ref'] == 'main'
            and pr['base']['repo']['full_name'] == api.repository
            and pr['head']['repo']['full_name'] == api.repository, 'Not an exact same-repository PR merge.')
    run = successful_run(api, plan['run'], pr['head']['sha'], now)
    latest = api.get(f"actions/workflows/verify.yml/runs?event=pull_request&head_sha={sha(pr['head']['sha'])}&per_page=100")
    # A newer failed/in-progress run cannot be hidden by choosing an older green run.
    require(latest['workflow_runs'] and max(r['id'] for r in latest['workflow_runs']) == run['id'],
            'A newer PR verification exists.')
    require(run['run_attempt'] == plan['attempt'], 'PR verification was rerun.')
    tested, artifacts = eligible_artifacts(api, run)
    require(tested == plan['tested_commit'] and artifacts == plan['artifacts'], 'PR artifacts changed.')
    source = api.get(f'git/commits/{tested}')
    merged = api.get(f'git/commits/{commit}')
    require(source['sha'] == tested and merged['sha'] == commit
            and source['tree']['sha'] == merged['tree']['sha'] == tree
            and len(source['parents']) == 2 and source['parents'][1]['sha'] == pr['head']['sha'],
            'Merged source differs from the tested PR merge tree.')
    return plan


def choose(api, commit, tree, event, ref, now):
    fallback = dict(schema=1, reuse=False, commit=sha(commit), tree=sha(tree))
    if event != 'push' or ref != 'refs/heads/main':
        return fallback
    # Bounded search; ambiguity/missing/old evidence simply means full verification.
    prs = api.get(f'commits/{commit}/pulls?per_page=100')
    matches = [p for p in prs if p.get('merge_commit_sha') == commit and p['base']['ref'] == 'main']
    if len(matches) != 1:
        return fallback
    pr = api.get(f"pulls/{number(matches[0]['number'])}")
    runs = api.get(f"actions/workflows/verify.yml/runs?event=pull_request&head_sha={sha(pr['head']['sha'])}&per_page=100")
    if not runs['workflow_runs']:
        return fallback
    run_id = max(r['id'] for r in runs['workflow_runs'])
    run = successful_run(api, run_id, pr['head']['sha'], now)
    tested, artifacts = eligible_artifacts(api, run)
    plan = dict(fallback, reuse=True, pr=pr['number'], run=run_id, attempt=run['run_attempt'],
                tested_commit=tested, artifacts=artifacts)
    return validate_plan(api, plan, now)


def file_hash(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def promote_desktop(folder, commit, plan):
    tested = plan['tested_commit']
    archive = folder / f'Apollo-{tested}.zip'
    manifest_path = folder / f'Apollo-{tested}.json'
    sidecar = folder / f'Apollo-{tested}.zip.sha256'
    require({p.name for p in folder.iterdir()} == {archive.name, manifest_path.name, sidecar.name},
            'Unexpected desktop artifact contents.')
    manifest = json.loads(manifest_path.read_text(encoding='utf-8-sig'))
    digest = file_hash(archive)
    require(manifest['commit'] == tested and manifest['artifact'] == archive.name and manifest['sha256'] == digest
            and sidecar.read_text().strip().split() == [digest, archive.name]
            and manifest['customerReleaseReady'] is False and manifest['commercialEngineAvailable'] is True
            and manifest['gpuVerified'] is False and manifest['physicalTitanVerified'] is False,
            'Desktop manifest or readiness boundary changed.')
    # Preserve the tested ZIP byte-for-byte. Source metadata explains the main alias.
    name = f'Apollo-{sha(commit)}.zip'
    archive.rename(folder / name)
    manifest.update(commit=commit, artifact=name, verificationSource=plan)
    manifest_path.unlink()
    sidecar.unlink()
    (folder / f'Apollo-{commit}.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
    (folder / f'{name}.sha256').write_text(f'{digest}  {name}\n', encoding='utf-8')


def restore(api, plan, kind, root, now):
    validate_plan(api, plan, now)
    prefixes = ('desktop', 'desktop-contract-runner', 'desktop-tests') if kind == 'windows' else ('backend-tests',)
    targets = {'desktop': root / 'artifacts/release', 'desktop-contract-runner': root / 'artifacts/contract-runner',
               'desktop-tests': root / 'artifacts/verification/reused-desktop',
               'backend-tests': root / 'artifacts/verification/backend/pr-evidence'}
    with tempfile.TemporaryDirectory(prefix='apollo-ci-reuse-') as temporary:
        staging = Path(temporary)
        for prefix in prefixes:
            archive = staging / (prefix + '.zip')
            api.download(plan['artifacts'][prefix], archive)
            extract(archive, staging / prefix)
            require(not targets[prefix].exists(), 'Reuse destination already exists.')
        if kind == 'windows':
            promote_desktop(staging / 'desktop', plan['commit'], plan)
            require((staging / 'desktop-contract-runner/licensing_tests.exe').is_file(), 'Native contract runner missing.')
        # Check again after transfers, before publishing any reusable outputs.
        validate_plan(api, plan, now)
        evidence = staging / ('desktop-tests' if kind == 'windows' else 'backend-tests')
        (evidence / 'reuse.json').write_text(json.dumps(plan, indent=2) + '\n', encoding='utf-8')
        try:
            for prefix in prefixes:
                targets[prefix].parent.mkdir(parents=True, exist_ok=True)
                shutil.move(str(staging / prefix), targets[prefix])
        except OSError as error:
            # Do not mix a partial publication with a later full build.
            raise RuntimeError('Cannot publish verified evidence; job must fail.') from error


def output(name, value):
    with open(os.environ['GITHUB_OUTPUT'], 'a', encoding='utf-8') as stream:
        stream.write(name + '=' + value + '\n')


def summary(text):
    print(text)
    with open(os.environ['GITHUB_STEP_SUMMARY'], 'a', encoding='utf-8') as stream:
        stream.write(text + '\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', choices=('plan', 'windows', 'backend'))
    args = parser.parse_args()
    api = GitHub(os.environ['GITHUB_REPOSITORY'], os.environ['GH_TOKEN'])
    commit = sha(os.environ['GITHUB_SHA'])
    actual = subprocess.check_output(['git', 'rev-parse', 'HEAD'], text=True).strip()
    require(actual == commit, 'Checkout does not match the workflow commit.')
    tree = sha(subprocess.check_output(['git', 'rev-parse', 'HEAD^{tree}'], text=True).strip())
    now = datetime.now(timezone.utc)
    if args.command == 'plan':
        try:
            plan = choose(api, commit, tree, os.environ['GITHUB_EVENT_NAME'], os.environ['GITHUB_REF'], now)
        except (OSError, ValueError, KeyError, TypeError, zipfile.BadZipFile):
            # Never echo credentials, API bodies or signed download URLs.
            plan = dict(schema=1, reuse=False, commit=commit, tree=tree)
        output('plan', json.dumps(plan, separators=(',', ':')))
        summary(f"Reuse eligible: [passed PR run](https://github.com/{api.repository}/actions/runs/{plan['run']}) (identical source)."
                if plan['reuse'] else 'Full verification: no eligible identical-source PR evidence (PR/manual runs always test fully).')
    else:
        reused = False
        try:
            plan = json.loads(os.environ['REUSE_PLAN'])
            require(plan['commit'] == commit and plan['tree'] == tree, 'Plan does not match checkout.')
            if plan['reuse']:
                restore(api, plan, args.command, Path.cwd(), now)
                reused = True
        except (OSError, ValueError, KeyError, TypeError, zipfile.BadZipFile):
            # Restore validates all downloads before making outputs visible;
            # publication errors are fatal, rather than falling back mid-copy.
            pass
        output('reused', str(reused).lower())
        summary(f"{args.command}: reused [PR verification](https://github.com/{api.repository}/actions/runs/{plan['run']}); fresh main packaging/compatibility still required."
                if reused else f'{args.command}: running full verification; no usable reuse evidence.')


if __name__ == '__main__':
    main()
