"""Pinned disposable PostgreSQL for hosted CI, with registry fallback and evidence."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import time

DIGEST = 'sha256:639ab7ceb90e13123085b741fb31ef493fba25463002f6da665352e7b534b652'
IMAGES = tuple(repository + ':17.11-bookworm@' + DIGEST for repository in (
    'public.ecr.aws/docker/library/postgres', 'docker.io/library/postgres'))
CONNECTION = 'Host=127.0.0.1;Port=5432;Database=postgres;Username=postgres;Password=disposable-ci-only'
EVIDENCE = Path('artifacts/verification/backend')


def identity(env):
    required = dict(GITHUB_ACTIONS='true', RUNNER_OS='Linux', RUNNER_ENVIRONMENT='github-hosted',
                    GITHUB_JOB='backend', APOLLO_TEST_DATABASE_IS_DISPOSABLE='true',
                    APOLLO_TEST_PG_CONNECTION=CONNECTION)
    if any(env.get(key) != value for key, value in required.items()):
        raise ValueError('This helper only operates on the hosted, disposable backend CI database.')
    run, attempt = env.get('GITHUB_RUN_ID', ''), env.get('GITHUB_RUN_ATTEMPT', '')
    if not all(re.fullmatch(r'[1-9][0-9]{0,19}', item) for item in (run, attempt)):
        raise ValueError('Missing or invalid CI run identity.')
    name = f'apollo-ci-postgres-{run}-{attempt}'
    return name, {'apollo.ci.postgres': name}


class Docker:
    def __init__(self, evidence):
        self.evidence = evidence

    def __call__(self, *args, timeout=30, allow_failure=False):
        try:
            result = subprocess.run(['docker', *args], capture_output=True, text=True,
                                    encoding='utf-8', errors='replace', timeout=timeout)
        except subprocess.TimeoutExpired:
            result = subprocess.CompletedProcess(args, 124, '', 'Docker command timed out.\n')
        with (self.evidence / 'postgres-setup.log').open('a', encoding='utf-8') as log:
            log.write(f'$ docker {" ".join(args)}\n{result.stdout}{result.stderr}\n')
        if result.returncode and not allow_failure:
            raise ValueError(f'Docker {args[0]} failed; see postgres-setup.log.')
        return result


def pull(docker, report):
    report['pulls'] = []
    for image in IMAGES:
        result = docker('pull', '--platform', 'linux/amd64', image, timeout=180, allow_failure=True)
        report['pulls'].append({'image': image, 'exitCode': result.returncode})
        if result.returncode:
            print(f'Pinned PostgreSQL pull failed from {image.split("/")[0]}; trying next registry.', flush=True)
            continue
        digests = json.loads(docker('image', 'inspect', image, '--format', '{{json .RepoDigests}}').stdout)
        if not isinstance(digests, list) or not any(isinstance(item, str) and item.endswith('@' + DIGEST) for item in digests):
            raise ValueError('Downloaded PostgreSQL image does not match the required digest.')
        report['image'] = image
        return image
    raise ValueError('Both pinned PostgreSQL registries failed. No database tests ran; see postgres-setup.log.')


def owned_container(docker, name, labels):
    value = docker('ps', '--all', '--filter', f'name=^/{name}$', '--format', '{{.ID}}', '--no-trunc').stdout.strip()
    if not value:
        return None
    if not re.fullmatch(r'[a-f0-9]{64}', value):
        raise ValueError('Ambiguous CI database container identity.')
    actual = json.loads(docker('inspect', value, '--format', '{{json .Config.Labels}}').stdout)
    if not isinstance(actual, dict) or any(actual.get(key) != val for key, val in labels.items()):
        raise ValueError('Refusing to operate on a container without this CI run ownership label.')
    return value


def start(docker, name, labels, report, output, sleep=time.sleep):
    if owned_container(docker, name, labels):
        raise ValueError('This CI database already exists; refusing to reuse potentially dirty data.')
    image = pull(docker, report)
    label_args = [arg for key, value in labels.items() for arg in ('--label', f'{key}={value}')]
    result = docker('run', '--detach', '--name', name, *label_args,
                    '--pull=never', '--platform', 'linux/amd64',
                    '--publish', '127.0.0.1:5432:5432', '--env', 'POSTGRES_PASSWORD=disposable-ci-only',
                    '--health-cmd', 'pg_isready -h 127.0.0.1 -U postgres -d postgres',
                    '--health-interval', '2s', '--health-timeout', '3s', '--health-retries', '30', image)
    container = result.stdout.strip()
    if not re.fullmatch(r'[a-f0-9]{64}', container) or owned_container(docker, name, labels) != container:
        raise ValueError('Started CI database has an unexpected identity.')
    report['container'] = container
    for _ in range(60):
        state = json.loads(docker('inspect', container, '--format', '{{json .State}}').stdout)
        if not state.get('Running') or state.get('Health', {}).get('Status') == 'unhealthy':
            raise ValueError('Disposable PostgreSQL exited or failed its health check.')
        if state.get('Health', {}).get('Status') == 'healthy':
            version = docker('exec', container, 'psql', '-U', 'postgres', '-d', 'postgres',
                             '--no-psqlrc', '--tuples-only', '--no-align',
                             '--command', 'SHOW server_version;').stdout.strip()
            if not version or version.split()[0] != '17.11':
                raise ValueError('Disposable PostgreSQL version differs from 17.11.')
            report.update(ready=True, version=version)
            with output.open('a', encoding='utf-8') as stream:
                stream.write(f'container_id={container}\n')
            print('Disposable PostgreSQL 17.11 is ready on loopback.', flush=True)
            return
        sleep(2)
    raise ValueError('Disposable PostgreSQL did not become healthy within 120 seconds.')


def stop(docker, name, labels, report):
    container = owned_container(docker, name, labels)
    if container:
        # Only this run's labeled container and its anonymous data volume.
        docker('logs', '--tail', '200', container, allow_failure=True)
        docker('rm', '--force', '--volumes', container)
    report['removed'] = True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('start', 'stop'))
    args = parser.parse_args()
    name, labels = identity(os.environ)
    output = Path(os.environ['GITHUB_OUTPUT'])
    EVIDENCE.mkdir(parents=True, exist_ok=True)
    report = {'action': args.action, 'name': name, 'digest': DIGEST, 'success': False}
    try:
        docker = Docker(EVIDENCE)
        if args.action == 'start':
            start(docker, name, labels, report, output)
        else:
            stop(docker, name, labels, report)
        report['success'] = True
        return 0
    except (ValueError, OSError) as error:
        report['error'] = str(error)
        print(f'::error::{error}', flush=True)
        return 1
    finally:
        (EVIDENCE / f'postgres-{args.action}.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    raise SystemExit(main())
