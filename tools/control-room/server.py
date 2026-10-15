"""Local Apollo CI dashboard with explicit owner controls. No agent/LLM calls."""
from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone
import hashlib
import hmac
import io
import importlib.util
import json
import os
from pathlib import Path
import re
import secrets
import shutil
import subprocess
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import urllib.error
import urllib.parse
import urllib.request
import webbrowser
import zipfile

REPOSITORY = 'petetheprogrammer/cv'
GITHUB = f'https://github.com/{REPOSITORY}'
API = f'https://api.github.com/repos/{REPOSITORY}/'
HERE = Path(__file__).resolve().parent
LIMIT = 2 * 1024 * 1024
VERSION = hashlib.sha256(b''.join((HERE / name).read_bytes() for name in ('server.py', 'host_operations.py', 'desktop_operations.py', 'app.js', 'operations.js', 'desktop.js', 'local.js', 'style.css', 'index.html'))).hexdigest()[:16]
_spec = importlib.util.spec_from_file_location('apollo_host_operations', HERE / 'host_operations.py')
_operations = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_operations)
sys.modules['host_operations']=_operations
_desktop_spec=importlib.util.spec_from_file_location('apollo_desktop_operations',HERE/'desktop_operations.py')
_desktop=importlib.util.module_from_spec(_desktop_spec)
_desktop_spec.loader.exec_module(_desktop)


def utc_now():
    return datetime.now(timezone.utc).isoformat()


class DashboardError(Exception):
    """Only safe, user-facing messages may be passed here."""


def local_verification_status():
    # Fixed local path, not a browser-supplied file reader. No GitHub API call.
    path = Path(os.environ.get('LOCALAPPDATA', str(Path.home()))) / 'ApolloProject/LocalVerification/latest.json'
    for part in (path, *path.parents):
        if part.is_symlink() or (hasattr(part, 'is_junction') and part.is_junction()):
            raise DashboardError('Local verification state must not be redirected.')
    if not path.is_file():
        return {'status': 'not_started', 'steps': []}
    if path.stat().st_size > 256000:
        raise DashboardError('Local verification state is too large.')
    value = json.loads(path.read_text(encoding='utf-8'))
    if value.get('schema') != 1 or value.get('status') not in ('running', 'failed', 'passed') or not isinstance(value.get('steps'), list):
        raise DashboardError('Local verification state is invalid.')
    return value


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None


def read_response(response, limit=LIMIT):
    data = response.read(limit + 1)
    if len(data) > limit:
        raise DashboardError('The response was too large. Open this run on GitHub.')
    return data


def credential():
    git = shutil.which('git') or r'C:\Program Files\Git\cmd\git.exe'
    env = dict(os.environ, GIT_TERMINAL_PROMPT='0', GCM_INTERACTIVE='never')
    try:
        result = subprocess.run([git, 'credential', 'fill'], input='protocol=https\nhost=github.com\n\n',
                                capture_output=True, text=True, timeout=12, env=env,
                                creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        values = dict(line.split('=', 1) for line in result.stdout.splitlines() if '=' in line)
        if result.returncode == 0 and values.get('password'):
            return values['password']
    except (OSError, subprocess.TimeoutExpired):
        pass
    raise DashboardError('GitHub sign-in is unavailable. Sign in with Git Credential Manager on this PC, then refresh. No token belongs in this page.')


class GitHubClient:
    def __init__(self):
        self.token = None
        self.token_at = 0
        self.lock = threading.Lock()
        self.opener = urllib.request.build_opener(NoRedirect)

    def request(self, resource):
        # All callers supply repository-relative, allowlisted GET resources.
        if not re.fullmatch(r'[A-Za-z0-9/_?=&.%-]+', resource):
            raise DashboardError('Invalid GitHub request.')
        with self.lock:
            if not self.token or time.monotonic() - self.token_at > 900:
                self.token = credential()
                self.token_at = time.monotonic()
            token = self.token
        return urllib.request.Request(API + resource, headers={
            'Authorization': 'Bearer ' + token, 'Accept': 'application/vnd.github+json',
            'X-GitHub-Api-Version': '2022-11-28', 'User-Agent': 'ApolloControlRoom'})

    def get(self, resource):
        try:
            with self.opener.open(self.request(resource), timeout=12) as response:
                return json.loads(read_response(response))
        except urllib.error.HTTPError as error:
            if error.code == 401:
                self.token = None
            if error.code in (401, 403):
                raise DashboardError('GitHub access is unavailable or rate limited. Check your sign-in and try again later.') from None
            if error.code == 404:
                raise DashboardError('This GitHub run or repository is unavailable to your signed-in account.') from None
            raise DashboardError('GitHub is temporarily unavailable. The last observed result is shown.') from None
        except (OSError, ValueError):
            raise DashboardError('Cannot reach GitHub. The last observed result is shown; checking will retry automatically.') from None

    def dispatch_host(self, operation):
        self.dispatch_approval('host-operations.yml',operation)

    def dispatch_desktop(self, operation):
        self.dispatch_approval('desktop-releases.yml',operation)

    def dispatch_approval(self, workflow, operation):
        if workflow not in ('host-operations.yml','desktop-releases.yml'):
            raise DashboardError('Unsupported approval workflow.')
        request = self.request('actions/workflows/'+workflow+'/dispatches')
        request.method = 'POST'
        request.add_header('Content-Type', 'application/json')
        request.data = json.dumps({'ref':'main','inputs':{'request':json.dumps(operation,separators=(',',':'))}}).encode()
        try:
            with self.opener.open(request, timeout=20) as response:
                if response.status != 204:
                    raise DashboardError('Unexpected approval response. Check workflow activity before trying again.')
        except (OSError, ValueError):
            # Never retry a dispatch automatically: GitHub may already have accepted it.
            raise DashboardError('Approval could not be confirmed. Check the approval workflow on GitHub before submitting again.') from None

    def small_artifact(self, artifact):
        if artifact.get('expired') or not 0 < artifact.get('size_in_bytes', 0) <= 65536:
            raise DashboardError('The deployment summary is expired or unavailable.')
        digest = artifact.get('digest', '')
        if not re.fullmatch(r'sha256:[a-f0-9]{64}', digest):
            raise DashboardError('The deployment summary has no verified digest.')
        resource = f"actions/artifacts/{int(artifact['id'])}/zip"
        try:
            self.opener.open(self.request(resource), timeout=12).close()
            raise DashboardError('The deployment summary download was unavailable.')
        except urllib.error.HTTPError as redirect:
            if redirect.code != 302:
                raise DashboardError('The deployment summary could not be downloaded.') from None
            location = redirect.headers.get('Location', '')
        url = urllib.parse.urlsplit(location)
        if url.scheme != 'https' or url.username or url.password or url.fragment or url.port not in (None, 443) or not (
                (url.hostname or '').endswith('.blob.core.windows.net') or (url.hostname or '').endswith('.actions.githubusercontent.com')):
            raise DashboardError('The deployment summary download origin was not recognized.')
        try:
            # Never send the GitHub credential to an artifact storage origin.
            with self.opener.open(urllib.request.Request(location), timeout=12) as response:
                data = read_response(response, 65536)
            if hashlib.sha256(data).hexdigest() != digest[7:]:
                raise DashboardError('The deployment summary digest did not match.')
            with zipfile.ZipFile(io.BytesIO(data)) as archive:
                names = archive.namelist()
                if names != ['request.json'] or archive.getinfo('request.json').file_size > 65536:
                    raise DashboardError('The deployment summary format was not recognized.')
                return json.loads(archive.read('request.json'))
        except (OSError, ValueError, zipfile.BadZipFile):
            raise DashboardError('The deployment summary could not be read.') from None

    def job_log(self, job_id):
        try:
            self.opener.open(self.request(f'actions/jobs/{int(job_id)}/logs'), timeout=12).close()
            raise DashboardError('The failed job log is not available yet. Open the job on GitHub.')
        except urllib.error.HTTPError as redirect:
            if redirect.code != 302:
                raise DashboardError('The failed job log is not available. Open the job on GitHub.') from None
            location = redirect.headers.get('Location', '')
        except OSError:
            raise DashboardError('The failed job log could not be reached. Open the job on GitHub.') from None
        url = urllib.parse.urlsplit(location)
        if url.scheme != 'https' or url.username or url.password or url.fragment or url.port not in (None, 443) or not (
                (url.hostname or '').endswith('.blob.core.windows.net') or (url.hostname or '').endswith('.actions.githubusercontent.com')):
            raise DashboardError('The job log download origin was not recognized.')
        try:
            with self.opener.open(urllib.request.Request(location), timeout=12) as response:
                return read_response(response, 16 * 1024 * 1024).decode('utf-8', errors='replace')
        except OSError:
            raise DashboardError('The failed job log could not be downloaded. Open the job on GitHub.') from None


def run_view(run):
    result = {key: run.get(key) for key in ('id', 'name', 'display_title', 'head_sha', 'head_branch', 'event',
              'status', 'conclusion', 'created_at', 'updated_at', 'run_started_at', 'run_number', 'run_attempt', 'path')}
    result['url'] = f"{GITHUB}/actions/runs/{int(run['id'])}"
    result['message'] = str((run.get('head_commit') or {}).get('message', '')).split('\n')[0][:250]
    return result


def job_view(job, run_id):
    result = {key: job.get(key) for key in ('id', 'name', 'status', 'conclusion', 'started_at', 'completed_at')}
    result['steps'] = [{key: step.get(key) for key in ('number', 'name', 'status', 'conclusion', 'started_at', 'completed_at')}
                       for step in job.get('steps', [])]
    result['url'] = f"{GITHUB}/actions/runs/{run_id}/job/{int(job['id'])}"
    return result


def explain_failure(log, steps):
    """Extract evidence, not a guessed root cause. Never needs an AI service."""
    lines = [re.sub(r'^\d{4}-\d\d-\d\dT\S+\s?', '', line) for line in log.splitlines()]
    lines = [re.sub(r'\x1b\[[0-9;]*m', '', line) for line in lines]
    text = '\n'.join(lines)
    failed_steps = [s for s in steps if s.get('conclusion') in ('failure', 'timed_out', 'action_required')]
    tests = []
    excerpt = []
    for i, line in enumerate(lines):
        match = re.match(r'\s*Failed\s+(\S.+?)\s+\[[^\]]+\]\s*$', line)
        if match and len(tests) < 5:
            name = match[1][:500]
            if name not in tests:
                tests.append(name)
                excerpt.extend(lines[i:i+17])
    counts_match = re.search(r'Failed:\s*(\d+),\s*Passed:\s*(\d+),\s*Skipped:\s*(\d+),\s*Total:\s*(\d+)', text)
    counts = dict(zip(('failed', 'passed', 'skipped', 'total'), map(int, counts_match.groups()))) if counts_match else None
    errors = [line.strip()[:1000] for line in lines if re.search(r'\berror (?:CS|NU|MSB)\d+\b', line)]
    title = 'A verification step failed'
    explanation = 'The step did not finish successfully. The error excerpt below is the evidence available; the root cause still needs investigation.'
    if tests:
        title = 'An automated test failed' if len(tests) == 1 else 'Automated tests failed'
        explanation = 'The named test below failed. Other checks may be skipped because they depend on this job.'
        if any('NativeBrowserTests.' in name for name in tests) and 'Timeout' in '\n'.join(excerpt):
            title = 'A browser sign-in check timed out'
            explanation = 'The test browser did not reach its expected page or state before its deadline. A timeout alone does not establish whether the app or the test needs a fix.'
    elif errors:
        title = 'Backend code did not compile'
        explanation = 'The compiler reported an error before tests could complete.'
        if any(re.search(r'\berror NU\d+', error) for error in errors):
            title = 'Backend dependencies could not be restored'
            explanation = 'The dependency restore failed. This is not evidence that the application tests ran and failed.'
        excerpt = errors[:8]
    if not excerpt:
        candidates = [i for i, line in enumerate(lines) if '##[error]' in line or re.search(r'^\s*(FAILED |Error:|.+Exception\s*:)', line)]
        for i in candidates[:3]:
            excerpt.extend(lines[max(0, i-2):i+5])
    return {'title': title, 'explanation': explanation, 'tests': tests, 'counts': counts,
            'steps': [{'name': s.get('name'), 'number': s.get('number')} for s in failed_steps],
            'excerpt': '\n'.join(excerpt)[:6500],
            'nextAction': 'Keep this commit out of deployment. Open the failed step or copy this report to investigate and fix the code or test, then run verification again.'}


def safe_request(value):
    if isinstance(value,dict) and value.get('schema') == 2:
        action=value.get('action')
        if action not in ('deploy','register','pause','resume','cancel','status') or not re.fullmatch('[a-z][a-z0-9-]{0,31}',str(value.get('hostId',''))):
            raise DashboardError('Unrecognized host operation.')
        normalized=dict(value,schema=1,action='deploy' if action=='register' else 'pause' if action=='status' else action)
        result=safe_request(normalized)
        result.update(schema=2,action=action,hostId=value['hostId'])
        if action in ('deploy','register'):
            if type(value.get('allowAdditiveSchema')) is not bool or not isinstance(value.get('packages'),list) or len(value['packages'])>3:
                raise DashboardError('Invalid maintenance approval.')
            result.update(allowAdditiveSchema=value['allowAdditiveSchema'],packageCount=len(value['packages']))
        return result
    if not isinstance(value, dict) or value.get('schema') != 1 or value.get('action') not in ('deploy', 'pause', 'resume', 'cancel'):
        raise DashboardError('Unrecognized deployment request.')
    result = {key: value.get(key) for key in ('schema', 'action', 'approvalRun')}
    if not re.fullmatch(r'[1-9][0-9]{0,19}', str(result['approvalRun'])):
        raise DashboardError('Invalid approval reference.')
    if result['action'] == 'deploy':
        if not re.fullmatch(r'[a-f0-9]{40}', str(value.get('commit', ''))) or value.get('timing') not in ('window', 'at', 'now'):
            raise DashboardError('Invalid deployment source or schedule.')
        for key in ('commit', 'verificationRun', 'timing', 'notBefore', 'windowStart', 'windowEnd', 'timeZone', 'days'):
            result[key] = value.get(key)
        if not re.fullmatch(r'[1-9][0-9]{0,19}', str(result['verificationRun'])):
            raise DashboardError('Invalid verification reference.')
        for key in ('notBefore', 'windowStart', 'windowEnd', 'timeZone'):
            if not isinstance(result[key], str) or len(result[key]) > 100:
                raise DashboardError('Invalid schedule fields.')
        days = result['days']
        if not isinstance(days, list) or not 1 <= len(days) <= 7 or any(day not in ('Sunday', 'Monday', 'Tuesday', 'Wednesday', 'Thursday', 'Friday', 'Saturday') for day in days):
            raise DashboardError('Invalid maintenance days.')
    return result


def safe_host_status(value):
    if not isinstance(value, dict) or value.get('schema') != 1 or type(value.get('paused')) is not bool:
        raise DashboardError('Choose the JSON from the host agent’s -Status command.')
    result = {key: value.get(key) for key in ('paused', 'lastRun', 'lastPoll', 'lastFailure', 'lastStatus')}
    if not isinstance(result['lastStatus'], str) or len(result['lastStatus']) > 500:
        raise DashboardError('The host status format was not recognized.')
    for key in ('lastPoll', 'lastFailure'):
        if result[key] is not None and (not isinstance(result[key], str) or len(result[key]) > 64):
            raise DashboardError('The host observation time was not recognized.')
    result['pending'] = safe_request(value['pending']['request']) if value.get('pending') else None
    installed = value.get('installed')
    result['installed'] = None
    if installed:
        if installed.get('status') != 'deployed' or not re.fullmatch(r'[a-f0-9]{40}', str(installed.get('commit', ''))):
            raise DashboardError('The installed-commit receipt was not recognized.')
        result['installed'] = {key: installed.get(key) for key in ('commit', 'approvalRun', 'deployedAt')}
    # Never return backup paths, host configuration, credentials, or extra fields.
    return result


class Dashboard:
    def __init__(self, home, github=None):
        self.home = Path(home)
        self.github = github or GitHubClient()
        self.cache = {}
        self.lock = threading.Lock()
        self.operations = _operations.HostOperations(self.github, REPOSITORY, DashboardError)
        self.desktop = _desktop.DesktopOperations(self.github, REPOSITORY, DashboardError)

    def cached(self, key, getter, ttl=20):
        with self.lock:
            previous = self.cache.get(key)
            if previous and time.monotonic() - previous[0] < ttl:
                return previous[1]
        try:
            result = {'data': getter(), 'observedAt': utc_now(), 'error': None, 'stale': False}
        except DashboardError as error:
            result = dict(previous[1]) if previous else {'data': None, 'observedAt': None}
            result.update(error=str(error), stale=True)
        with self.lock:
            self.cache[key] = (time.monotonic(), result)
        return result

    def health(self):
        try:
            opener = urllib.request.build_opener(NoRedirect)
            started = time.monotonic()
            request = urllib.request.Request('https://api.sleetvision.com/.well-known/openid-configuration',
                                             headers={'User-Agent': 'ApolloControlRoom', 'Accept': 'application/json'})
            with opener.open(request, timeout=6) as response:
                value = json.loads(read_response(response, 65536))
                if value.get('issuer') != 'https://api.sleetvision.com/':
                    raise DashboardError('The public sign-in service could not be confirmed.')
            return {'online': True, 'milliseconds': round((time.monotonic() - started) * 1000)}
        except (OSError, ValueError):
            raise DashboardError('The public sign-in service could not be reached from PROX.') from None

    def host_status(self):
        path = self.home / 'host-status.json'
        if not path.exists():
            return None
        try:
            wrapper = json.loads(path.read_text(encoding='utf-8'))
            # Revalidate cached content too; the JSON is an imported observation.
            return {'importedAt': wrapper['importedAt'], 'status': safe_host_status(wrapper['source'])}
        except (OSError, ValueError, KeyError, TypeError, DashboardError):
            return {'error': 'The saved host receipt could not be read. Import a new -Status JSON file.'}

    def import_host(self, value):
        safe = safe_host_status(value)
        self.home.mkdir(parents=True, exist_ok=True)
        # Persist only whitelisted fields in the original envelope shape.
        source = dict(safe, schema=1, pending={'request': safe['pending']} if safe['pending'] else None,
                      installed=dict(safe['installed'], status='deployed') if safe['installed'] else None)
        wrapper = {'importedAt': utc_now(), 'source': source}
        temporary = self.home / 'host-status.tmp'
        temporary.write_text(json.dumps(wrapper), encoding='utf-8')
        temporary.replace(self.home / 'host-status.json')
        return self.host_status()

    def overview(self):
        tasks = {
            'activity': lambda: self.cached('activity', lambda: [run_view(x) for x in self.github.get('actions/runs?per_page=25')['workflow_runs']]),
            'main': lambda: self.cached('main', lambda: self.github.get('branches/main')['commit']['sha']),
            'mainRuns': lambda: self.cached('mainRuns', lambda: [run_view(x) for x in self.github.get('actions/workflows/verify.yml/runs?branch=main&event=push&per_page=5')['workflow_runs']]),
            'deployments': lambda: self.cached('deployments', lambda: [run_view(x) for x in self.github.get('actions/workflows/backend-deployment.yml/runs?branch=main&per_page=8')['workflow_runs']]),
            'health': lambda: self.cached('health', self.health, 30),
            'hostReport': lambda: self.cached('hostReport', self.operations.report, 20),
            'desktopReport': lambda: self.cached('desktopReport', self.desktop.report, 20),
            'hostOperations': lambda: self.cached('hostOperations', lambda: [run_view(x) for x in self.github.get('actions/workflows/host-operations.yml/runs?branch=main&per_page=8')['workflow_runs']]),
        }
        with ThreadPoolExecutor(max_workers=7) as pool:
            futures = {name: pool.submit(action) for name, action in tasks.items()}
            result = {name: future.result() for name, future in futures.items()}
        return dict(result, repository=REPOSITORY, host=self.host_status(), serverTime=utc_now())

    def details(self, run_id):
        def fetch():
            raw = self.github.get(f'actions/runs/{run_id}')
            # Pin jobs to this attempt so a rerun cannot combine old and new jobs.
            attempt = max(1, int(raw.get('run_attempt', 1)))
            jobs = self.github.get(f'actions/runs/{run_id}/attempts/{attempt}/jobs?per_page=100')['jobs']
            result = {'run': run_view(raw), 'jobs': [job_view(job, run_id) for job in jobs], 'request': None}
            for job in result['jobs']:
                if job['conclusion'] in ('failure', 'timed_out', 'action_required'):
                    # Job IDs came from this exact run attempt; there is no
                    # browser-supplied arbitrary log/proxy endpoint.
                    job['failure'] = self.cached('failure:' + str(job['id']),
                        lambda job=job: explain_failure(self.github.job_log(job['id']), job['steps']), 300)
            if raw.get('path') in ('.github/workflows/backend-deployment.yml','.github/workflows/host-operations.yml') and raw.get('conclusion') == 'success':
                def request_summary():
                    owner = REPOSITORY.split('/')[0]
                    if raw.get('event') != 'workflow_dispatch' or raw.get('head_branch') != 'main' or raw.get('actor', {}).get('login') != owner or raw.get('triggering_actor', {}).get('login') != owner:
                        raise DashboardError('This run is not an owner approval on main.')
                    artifacts = self.github.get(f'actions/runs/{run_id}/artifacts?per_page=100')['artifacts']
                    prefix='host' if raw.get('path') == '.github/workflows/host-operations.yml' else 'backend'
                    small = next((x for x in artifacts if x.get('name') == f'{prefix}-control-{run_id}'), None)
                    # Legacy pause/resume/cancel archives are tiny; never download server packages just to read status.
                    if small is None:
                        small = next((x for x in artifacts if x.get('name') == f'backend-request-{run_id}' and x.get('size_in_bytes', LIMIT) <= 65536), None)
                    if small is None:
                        return None
                    request = safe_request(self.github.small_artifact(small))
                    if str(request['approvalRun']) != str(run_id):
                        raise DashboardError('The deployment summary belongs to a different approval.')
                    if request['action'] in ('deploy','register') and request['commit'] != raw.get('head_sha'):
                        raise DashboardError('The deployment summary source does not match its approval.')
                    return request
                result['request'] = self.cached('request:' + str(run_id), request_summary, 300)
            return result
        return self.cached('run:' + str(run_id), fetch)


class Handler(BaseHTTPRequestHandler):
    server_version = 'ApolloControlRoom'

    def log_message(self, *args):
        pass # Never log tokens, request headers, or private run data.

    def reply(self, code, data, content_type='application/json; charset=utf-8'):
        if not isinstance(data, bytes):
            data = json.dumps(data).encode()
        self.send_response(code)
        self.send_header('Content-Type', content_type)
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        self.send_header('X-Content-Type-Options', 'nosniff')
        self.send_header('Referrer-Policy', 'no-referrer')
        self.send_header('Cross-Origin-Resource-Policy', 'same-origin')
        self.send_header('Content-Security-Policy', "default-src 'self'; connect-src 'self'; script-src 'self'; style-src 'self'; img-src 'self' data:; base-uri 'none'; frame-ancestors 'none'; form-action 'none'")
        self.end_headers()
        self.wfile.write(data)

    def allowed(self, authenticated=False):
        expected = f'127.0.0.1:{self.server.server_port}'
        if self.headers.get('Host') != expected:
            self.reply(403, {'error': 'Use the dashboard desktop shortcut.'})
            return False
        origin = self.headers.get('Origin')
        if origin and origin != f'http://{expected}':
            self.reply(403, {'error': 'Cross-origin requests are not allowed.'})
            return False
        if authenticated and not hmac.compare_digest(self.headers.get('X-Apollo-Dashboard', ''), self.server.secret):
            self.reply(401, {'error': 'Open Apollo Control Room from its desktop shortcut to reconnect.'})
            return False
        return True

    def do_GET(self):
        if not self.allowed(self.path.startswith('/api/')):
            return
        files = {'/': ('index.html', 'text/html; charset=utf-8'), '/app.js': ('app.js', 'text/javascript; charset=utf-8'),
                 '/operations.js': ('operations.js', 'text/javascript; charset=utf-8'),
                 '/desktop.js': ('desktop.js', 'text/javascript; charset=utf-8'),
                 '/local.js': ('local.js', 'text/javascript; charset=utf-8'),
                 '/style.css': ('style.css', 'text/css; charset=utf-8'), '/icon.svg': ('icon.svg', 'image/svg+xml')}
        try:
            if self.path in files:
                name, kind = files[self.path]
                return self.reply(200, (HERE / name).read_bytes(), kind)
            if self.path == '/api/ping':
                return self.reply(200, {'app': 'ApolloControlRoom', 'pid': os.getpid(), 'version': VERSION})
            if self.path == '/api/overview':
                return self.reply(200, self.server.dashboard.overview())
            if self.path == '/api/local-verification':
                return self.reply(200, local_verification_status())
            match = re.fullmatch(r'/api/runs/([1-9][0-9]{0,19})', self.path)
            if match:
                return self.reply(200, self.server.dashboard.details(int(match[1])))
            self.reply(404, {'error': 'Not found.'})
        except (DashboardError, ValueError, KeyError, TypeError, OSError):
            self.reply(502, {'error': 'This result could not be loaded. Refresh or open the run on GitHub.'})

    def do_POST(self):
        if not self.allowed(True):
            return
        if self.path not in ('/api/host-receipt','/api/operations/preview','/api/operations/approve','/api/desktop/preview','/api/desktop/approve'):
            return self.reply(404, {'error': 'No such operation.'})
        try:
            length = int(self.headers.get('Content-Length', '0'))
            limit = 32768 if self.path == '/api/host-receipt' else 60000
            if not 0 < length <= limit or self.headers.get_content_type() != 'application/json':
                return self.reply(400, {'error': 'Invalid JSON request size or content type.'})
            value = json.loads(self.rfile.read(length).decode('utf-8-sig'))
            if self.path == '/api/host-receipt':
                result = self.server.dashboard.import_host(value)
            elif self.path.startswith('/api/desktop/'):
                result = self.server.dashboard.desktop.preview(value) if self.path.endswith('/preview') else self.server.dashboard.desktop.dispatch(value)
                if self.path.endswith('/approve'):
                    with self.server.dashboard.lock:self.server.dashboard.cache.clear()
            elif self.path.endswith('/preview'):
                result = self.server.dashboard.operations.preview(value)
            else:
                result = self.server.dashboard.operations.dispatch(value)
                with self.server.dashboard.lock:
                    self.server.dashboard.cache.clear()
            self.reply(200, result)
        except DashboardError as error:
            self.reply(400, {'error': str(error)})
        except (ValueError, KeyError, TypeError, OSError):
            self.reply(400, {'error': 'This is not a valid host status file.'})


def make_server(home, port=0, dashboard=None):
    server = ThreadingHTTPServer(('127.0.0.1', port), Handler)
    server.daemon_threads = True
    server.secret = secrets.token_urlsafe(32)
    server.dashboard = dashboard or Dashboard(home)
    return server


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--home', type=Path, default=Path(os.environ.get('LOCALAPPDATA', str(Path.home()))) / 'ApolloProject' / 'ControlRoom')
    parser.add_argument('--no-browser', action='store_true')
    args = parser.parse_args()
    args.home.mkdir(parents=True, exist_ok=True)
    record = args.home / 'instance.json'
    # Reuse a healthy local instance. The record contains a local session secret,
    # never a GitHub token, and the installer restricts this directory's ACL.
    try:
        old = json.loads(record.read_text())
        port = int(old['port'])
        if not 1024 <= port <= 65535:
            raise ValueError()
        request = urllib.request.Request(f'http://127.0.0.1:{port}/api/ping', headers={'X-Apollo-Dashboard': old['secret']})
        with urllib.request.build_opener(NoRedirect).open(request, timeout=2) as response:
            observed = json.loads(read_response(response, 4096))
            valid = observed.get('app') == 'ApolloControlRoom' and observed.get('version') == VERSION
        if valid:
            if not args.no_browser:
                webbrowser.open(f"http://127.0.0.1:{port}/#session={old['secret']}")
            return
    except (OSError, ValueError, KeyError, TypeError):
        pass
    server = make_server(args.home)
    record.write_text(json.dumps({'port': server.server_port, 'secret': server.secret, 'pid': os.getpid()}))
    if not args.no_browser:
        webbrowser.open(f'http://127.0.0.1:{server.server_port}/#session={server.secret}')
    try:
        server.serve_forever(poll_interval=1)
    finally:
        server.server_close()
        try:
            if json.loads(record.read_text()).get('pid') == os.getpid():
                record.unlink(missing_ok=True)
        except (OSError, ValueError):
            pass


if __name__ == '__main__':
    main()
