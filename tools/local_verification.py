"""Run Apollo verification on this Windows PC, without an Actions job or upload.

Run only committed source in a new detached worktree. Reuse the workflow's real
Windows commands; replace the focused backend pass with its complete isolated
suite, then check migrations and fresh desktop/backend contracts locally.
"""
from __future__ import annotations

import argparse
from contextlib import contextmanager
import csv
from datetime import datetime, timezone
import hashlib
import html
import importlib.util
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time
import uuid
import webbrowser

import yaml

_scheduler_spec = importlib.util.spec_from_file_location('local_stage_scheduler', Path(__file__).with_name('local_stage_scheduler.py'))
scheduler = importlib.util.module_from_spec(_scheduler_spec)
_scheduler_spec.loader.exec_module(scheduler)

DEFAULT_HOME = Path(os.environ.get('LOCALAPPDATA', str(Path.home()))) / 'ApolloProject' / 'LocalVerification'
CI_HOME = Path(r'C:\ApolloCI')
WORK_HOME = CI_HOME / 'runner/_local'
SKIP_WINDOWS = {
    'Check local runner identity and separate checkout',
    'Restore verified PR evidence or select full verification',
    'Restore local dependency and compiler caches',
    'Save local dependency caches',
}
NATIVE_STEP = 'Actual Qt browser PKCE and device registration (disposable PostgreSQL)'
BACKEND_STAGES = {
    'Restore verified PR evidence or select full verification',
    'Start disposable PostgreSQL (pinned registry fallback)',
    'Restore pinned backend dependencies', 'Compile backend and test code',
    'Install Chromium for browser sign-in tests',
    'Test sign-in, licensing, account security and database behavior',
    'Issue fresh licensing contracts after reusing the full PR suite',
    'Verify backend produced desktop sign-in contract files',
    'Compile backend setup tool', 'Restore database migration tools',
    'Check database schema matches committed migrations',
    'Backup and restore disposable database', 'Publish versioned server',
    'Inventory the exact published backend',
    'Collect PostgreSQL diagnostics and remove disposable container',
}


def require(value, message):
    if not value:
        raise ValueError(message)


def now():
    return datetime.now(timezone.utc).isoformat()


def ordinary(path):
    for part in (path, *path.parents):
        require(not part.is_symlink() and not part.is_junction(), 'Linked verification paths are not supported: ' + str(part))


def replace_report_file(temporary, path):
    # Dashboard readers and antivirus can briefly deny delete-sharing on Windows.
    # Keep the previous complete report visible and retry only the atomic rename.
    for attempt in range(21):
        try:
            os.replace(temporary, path)
            return
        except PermissionError:
            if attempt == 20:
                raise
            time.sleep(min(.05 * (attempt + 1), .1))


def atomic_json(path, value):
    temporary = path.with_suffix('.pending')
    temporary.write_text(json.dumps(value, indent=2), encoding='utf-8')
    replace_report_file(temporary, path)


def git(root, *args):
    return subprocess.check_output(['git', '-C', str(root), *args], text=True, encoding='utf-8').strip()


def plan(root, customer_models=False):
    data = yaml.load((root / '.github/workflows/verify.yml').read_text(encoding='utf-8'), Loader=yaml.BaseLoader)
    require({s['name'] for s in data['jobs']['backend']['steps'] if 'run' in s} == BACKEND_STAGES,
            'Backend workflow stages changed; review full local coverage before running.')
    steps = []
    seen = set()
    for item in data['jobs']['windows']['steps']:
        if 'run' not in item:
            # These provision hosted tools, manage caches, or upload artifacts.
            require(any(item.get('uses', '').startswith('actions/' + name + '@')
                        for name in ('checkout', 'setup-python', 'setup-dotnet', 'cache', 'upload-artifact')),
                    'Review the new workflow action for local verification coverage.')
            continue
        name = item['name']
        seen.add(name)
        if name in SKIP_WINDOWS:
            continue
        command = item['run']
        if name == 'Verify native test display (local display is never changed)':
            command = './tools/prepare-ci-display.ps1 -CheckOnly'
        elif name == NATIVE_STEP:
            focused = " -Filter 'FullyQualifiedName~Actual_Qt_client|FullyQualifiedName~Maintenance'"
            require(command.count(focused) == 1, 'Review the backend suite selection before running locally.')
            command = command.replace(focused, '')
            name = 'Complete backend, native sign-in, migrations and database recovery tests'
        elif name == 'Package allowlisted desktop and run bundle smoke test':
            command = command.replace('$env:GITHUB_SHA', '$env:APOLLO_TESTED_COMMIT')
        steps.append({'name': name, 'shell': item.get('shell', 'pwsh'), 'command': command})
        if customer_models and name == 'Assemble tested desktop bundle':
            steps.append({'name': 'Equip reviewed encrypted MLB model and verify fresh customer defaults', 'shell': 'pwsh', 'command': '''
python tools/stage-customer-models.py --source $env:APOLLO_CUSTOMER_MODELS --bundle dist/Apollo
if ($LASTEXITCODE) { throw 'Customer model staging failed.' }
$env:PATH = "$PWD/.deps/Qt/6.11.3/mingw_64/bin;$PWD/.deps/Qt/Tools/mingw1310_64/bin;$env:PATH"
$policy = Get-Content dist/Apollo/distribution-policy.json -Raw | ConvertFrom-Json
if ($policy.managedModels) {
    & ./build/model_delivery_tests.exe --customer-bundle "$PWD/dist/Apollo"
} else {
    & ./build/swing_controls_tests.exe --customer-bundle "$PWD/dist/Apollo"
}
if ($LASTEXITCODE) { throw 'Fresh customer model/calibration acceptance failed.' }
'''.strip()})
    require(SKIP_WINDOWS.issubset(seen) and NATIVE_STEP in seen, 'Verification workflow changed; review local stage mapping.')
    steps.extend([
        {'name': 'Compile setup tool and check database migration model', 'shell': 'pwsh', 'command': '''
dotnet build server/Apollo.Server.Setup -c Release -maxcpucount:2 -p:RestoreLockedMode=true
if ($LASTEXITCODE) { throw 'Backend setup build failed.' }
Push-Location server
try {
    dotnet tool restore
    if ($LASTEXITCODE) { throw 'Migration tool restore failed.' }
    dotnet ef migrations has-pending-model-changes --project Apollo.Server --configuration Release --no-build
    if ($LASTEXITCODE) { throw 'Committed database migrations do not match the model.' }
} finally { Pop-Location }
'''.strip()},
        {'name': 'Verify real backend leases and menu permissions in the C++ client', 'shell': 'pwsh', 'command': '''
$contracts = 'artifacts/verification/native-signin'
foreach ($name in @('lease-contract.json','menu-contract.json','model-contract.json')) {
    if (!(Test-Path -LiteralPath "$contracts/$name" -PathType Leaf)) { throw "Missing backend contract: $name" }
}
& ./artifacts/contract-runner/licensing_tests.exe --contract "$contracts/lease-contract.json"
if ($LASTEXITCODE) { throw 'Backend / desktop licensing compatibility failed.' }
& ./artifacts/contract-runner/model_delivery_tests.exe --contract "$contracts/model-contract.json"
if ($LASTEXITCODE) { throw 'Backend / desktop model assignment compatibility failed.' }
'''.strip()},
        {'name': 'Package exact tested Windows backend and record its inventory', 'shell': 'pwsh', 'command': '''
$commit = $env:APOLLO_TESTED_COMMIT
$directory = "artifacts/server-$commit"
dotnet publish server/Apollo.Server -c Release -r win-x64 --self-contained true -maxcpucount:2 -o $directory -p:RestoreLockedMode=true "-p:SourceRevisionId=$commit" -p:DebugType=None
if ($LASTEXITCODE) { throw 'Backend packaging failed.' }
Compress-Archive -LiteralPath $directory -DestinationPath "$directory.zip"
$hash = (Get-FileHash -LiteralPath "$directory.zip" -Algorithm SHA256).Hash.ToLowerInvariant()
[IO.File]::WriteAllText("$PWD/$directory.sha256", "$hash  server-$commit.zip`n")
./server/scripts/deployment/New-BackendManifest.ps1 -Commit $commit -Directory $directory -Archive "$directory.zip" -Output "$directory.json"
'''.strip()},
    ])
    return steps


DEVELOPMENT_STEPS = {
    'Install pinned test/build tools and Qt': {'python', 'desktop', 'backend'},
    'Verify native test display (local display is never changed)': {'desktop', 'backend'},
    'Python regression suite': {'python'},
    'Prepare verified compiler cache': {'desktop', 'backend'},
    'Build desktop (C++ with compiler cache)': {'desktop', 'backend'},
    'Report compiler cache hits and misses': {'desktop', 'backend'},
    'Run complete CTest suite (2 independent tests at a time)': {'desktop'},
    'Complete backend, native sign-in, migrations and database recovery tests': {'backend'},
    'Compile setup tool and check database migration model': {'backend'},
    'Package freshly built desktop contract test runner': {'backend'},
    'Verify real backend leases and menu permissions in the C++ client': {'backend'},
}
RELEASE_ONLY = {
    'Discord setup safety checks (no credentials or network)',
    'Staging service preflight safety (inert fixtures only)',
    'Tunnel and staging provisioning safety (inert fixtures only)',
    'Encrypted backup roundtrip (inert fixtures only)',
    'Isolated loopback update origin and restart',
    'Assemble tested desktop bundle',
    'Real isolated Windows update and restart',
    'Private update staging build boundary (no login credentials)',
    'Package allowlisted desktop and run bundle smoke test',
    'Package exact tested Windows backend and record its inventory',
}


def ps_quote(value):
    return "'" + value.replace("'", "''") + "'"


def selected_plan(root, mode='development', scope='all', python_tests=None, ctest_regex=None, customer_models=False):
    require(mode in ('development', 'release') and scope in ('all', 'python', 'desktop', 'backend'),
            'Unknown verification mode or scope.')
    require(mode == 'development' or (scope == 'all' and not python_tests and not ctest_regex),
            'Release verification cannot use focused scopes or test filters.')
    require(not customer_models or mode == 'release', 'Customer model staging requires release verification.')
    require(not python_tests or scope in ('python', 'all'), 'Python selection needs the python or all scope.')
    require(not ctest_regex or scope in ('desktop', 'all'), 'CTest selection needs the desktop or all scope.')
    if python_tests:
        # The runner validates again inside the exact tested checkout.
        require(len(set(python_tests)) == len(python_tests) and all(
            re.fullmatch(r'[A-Za-z0-9_]+_tests\.py', n) and (root / 'tests/unit' / n).is_file()
            for n in python_tests), 'Select existing unique Python test filenames from tests/unit.')
    if ctest_regex:
        require('\n' not in ctest_regex and '\r' not in ctest_regex, 'CTest selection must be one line.')
    stages = plan(root, customer_models)
    if mode == 'development':
        require(all(s['name'] in DEVELOPMENT_STEPS or s['name'] in RELEASE_ONLY for s in stages),
                'New workflow stage: review development coverage before selecting checks.')
        stages = [s for s in stages if s['name'] in DEVELOPMENT_STEPS
                  and (scope == 'all' or scope in DEVELOPMENT_STEPS[s['name']])]
    for step in stages:
        if step['name'] == 'Install pinned test/build tools and Qt':
            # Some Python tests exercise the real compiler/CMake boundaries.
            # Provision tools even for Python-only checks, without building Apollo.
            kinds = ['bootstrap', 'tests']
            if mode == 'release':
                kinds.append('protected')
            command = ('python tools/local_test_environments.py --cache ' + ps_quote(str(CI_HOME / 'cache/environments'))
                       + ''.join(' --kind ' + k for k in kinds)
                       + "\nif ($LASTEXITCODE) { throw 'Local test environment preparation failed.' }")
            if 'bootstrap' in kinds:
                command += '\n$env:PATH = "$PWD/.tools/bootstrap/Scripts;$env:PATH"\n./tools/bootstrap.ps1 -PreparedBootstrap'
            if mode == 'release':
                command += ' -PackTool'
            step['command'] = command
            step['name'] = 'Prepare cached tools and Qt (install only on cache miss)'
        elif step['name'] == 'Python regression suite':
            step['command'] = step['command'].rstrip() + ' --jobs 8' + ''.join(' --test ' + ps_quote(n) for n in python_tests or [])
            if python_tests:
                step['name'] = 'Selected Python regression tests'
        elif step['name'].startswith('Run complete CTest'):
            step['name'] = 'Run complete CTest suite (up to 16 independent tests)'
            if ctest_regex:
                step['command'] = step['command'].rstrip() + ' -CTestRegex ' + ps_quote(ctest_regex)
                step['name'] = 'Selected CTest regression tests (up to 16 independent tests)'
    scheduler.graph(stages)  # New stages need explicit concurrency/coverage review.
    return stages


def environment(root, run, commit):
    # Inherit only ordinary Windows process essentials. No GitHub token,
    # production connection string, Python overrides or signing configuration.
    keep = {'SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'COMSPEC', 'PATHEXT', 'TEMP', 'TMP',
            'USERPROFILE', 'LOCALAPPDATA', 'APPDATA', 'PROGRAMFILES', 'PROGRAMFILES(X86)',
            'PROGRAMDATA', 'COMMONPROGRAMFILES', 'COMMONPROGRAMFILES(X86)', 'COMPUTERNAME',
            'USERNAME', 'USERDOMAIN', 'USERDOMAIN_ROAMINGPROFILE', 'HOMEDRIVE', 'HOMEPATH',
            'NUMBER_OF_PROCESSORS', 'PROCESSOR_ARCHITECTURE', 'OS', 'SESSIONNAME'}
    env = {k: v for k, v in os.environ.items() if k.upper() in keep}
    system = Path(env['SystemRoot'] if 'SystemRoot' in env else env['SYSTEMROOT'])
    paths = [CI_HOME / 'python/Scripts', CI_HOME / 'dotnet', CI_HOME / 'pwsh',
             Path(r'C:\Program Files\Git\cmd'), system / 'System32', system,
             system / 'System32/WindowsPowerShell/v1.0']
    env.update(PATH=os.pathsep.join(map(str, paths)), APOLLO_TEST_NO_HARDWARE='1',
               CUDA_VISIBLE_DEVICES='', QT_QPA_PLATFORM='windows', APOLLO_BUILD_JOBS='8',
               APOLLO_TESTED_COMMIT=commit, DOTNET_ROOT=str(CI_HOME / 'dotnet'),
               DOTNET_CLI_TELEMETRY_OPTOUT='1', DOTNET_NOLOGO='1', DOTNET_PROCESSOR_COUNT='2',
               NUGET_PACKAGES=str(CI_HOME / 'cache/nuget'),
               PLAYWRIGHT_BROWSERS_PATH=str(root / '.tools/playwright'),
               PIP_CACHE_DIR=str(CI_HOME / 'cache/pip'),
               CCACHE_CONFIGPATH=str(root / 'tools/ccache.conf'), CCACHE_MAXSIZE='4G',
               YOLO_OFFLINE='true', YOLO_AUTOINSTALL='false',
               PYTHONUTF8='1', PYTHONIOENCODING='utf-8', PYTHONDONTWRITEBYTECODE='1',
               YOLO_CONFIG_DIR=str(run / 'test-settings'), GIT_TERMINAL_PROMPT='0', GCM_INTERACTIVE='never',
               # Compatibility output files consumed by the existing workflow
               # commands; there is deliberately no GITHUB_ACTIONS/run/token.
               GITHUB_ENV=str(run / 'stage-environment.txt'),
               GITHUB_STEP_SUMMARY=str(run / 'summary.md'))
    return env


@contextmanager
def run_lock(home):
    import msvcrt
    with (home / 'running.lock').open('a+b') as handle:
        handle.seek(0, 2)
        if handle.tell() == 0:
            handle.write(b'0')
            handle.flush()
        handle.seek(0)
        try:
            msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError:
            raise ValueError('A local verification run is already active. Open its progress page.') from None
        try:
            yield
        finally:
            handle.seek(0)
            msvcrt.locking(handle.fileno(), msvcrt.LK_UNLCK, 1)


def preflight(source, home):
    require(os.name == 'nt', 'This local suite requires Windows and an unlocked desktop.')
    import ctypes
    require(not ctypes.windll.shell32.IsUserAnAdmin(), 'Run local tests as your normal user, not administrator.')
    session = ctypes.c_uint()
    require(ctypes.windll.kernel32.ProcessIdToSessionId(os.getpid(), ctypes.byref(session)) and session.value,
            'Native UI verification needs an interactive Windows session.')
    ordinary(source)
    ordinary(home)
    ordinary(WORK_HOME)
    require(not git(source, 'status', '--porcelain', '--untracked-files=normal'),
            'Commit the intended source first. Local verification tests an exact committed snapshot.')
    settings = json.loads((CI_HOME / 'bootstrap/runner-settings.json').read_text(encoding='utf-8-sig'))
    identity = subprocess.check_output(['whoami', '/user', '/fo', 'csv', '/nh'], text=True)
    require(settings.get('schema') == 1 and next(csv.reader(identity.splitlines()))[1] == settings.get('ownerSid'),
            'Use the Windows account selected during Apollo CI setup.')
    require((CI_HOME / 'python/Scripts/python.exe').is_file() and (CI_HOME / 'pwsh/pwsh.exe').is_file()
            and (CI_HOME / 'dotnet/dotnet.exe').is_file(), 'The existing Apollo CI tool installation is incomplete.')
    require(shutil.disk_usage(home).free >= 35 * 1024**3, 'Keep at least 35 GiB free for an isolated full build.')
    return git(source, 'rev-parse', 'HEAD'), git(source, 'rev-parse', 'HEAD^{tree}')


def report_html(state):
    esc = html.escape
    rows = ''.join('<tr><td>' + esc(s['status']) + '</td><td>' + esc(s['name']) + '</td><td>'
                   + str(s.get('workers', '')) + '</td><td>' + str(s.get('seconds', '')) + '</td></tr>' for s in state['steps'])
    completed = sum(s['status'] == 'passed' for s in state['steps'])
    refresh = '<meta http-equiv="refresh" content="5">' if state['status'] == 'running' else ''
    coverage = ('Release verification: complete Windows suite and tested packages.'
                if state.get('mode', 'release') == 'release' else
                'Development checks: ' + state.get('scope', 'all') + '. Not full release verification; no release packages.')
    resources = state.get('scheduler', {})
    resource_text = (f"{resources.get('profile', '')} profile · CPU reservations {resources.get('reservedCpu', 0)}/{resources.get('cpuBudget', 0)} · "
                     f"Free RAM {resources.get('availableMiB', 0) / 1024:.1f} GiB · "
                     f"Keep {resources.get('reserveMiB', 0) / 1024:.0f} GiB free. "
                     + resources.get('message', '')) if resources else ''
    return f'''<!doctype html><html lang="en"><meta charset="utf-8">{refresh}
<meta name="viewport" content="width=device-width, initial-scale=1"><title>Apollo local tests</title>
<style>body{{font:16px system-ui;background:#10151d;color:#edf0f4;max-width:1000px;margin:40px auto;padding:0 24px}}
h1{{font-size:32px}}p,small{{color:#b9c5d6}}progress{{width:100%;height:20px;accent-color:#66d8ae}}
table{{width:100%;border-collapse:collapse}}td,th{{text-align:left;padding:12px;border-bottom:1px solid #293340}}
pre{{white-space:pre-wrap;overflow-wrap:anywhere;background:#19212d;padding:16px}}code{{overflow-wrap:anywhere}}
</style><h1>Apollo local tests · {esc(state['status'])}</h1>
<p>Commit <code>{esc(state['commit'])}</code> · Windows · {completed}/{len(state['steps'])} stages passed</p>
<progress value="{completed}" max="{len(state['steps']) or 1}"></progress>
<p>{esc(coverage)}</p><p>{esc(resource_text)}</p><p>{esc(state.get('message',''))}</p><p>Updated {esc(state['updatedAt'])}. This page refreshes while tests run.
Closing it does not stop verification. No GitHub Actions job or artifact upload.</p>
<p>Worker budgets apply to parallel builds, tests and cache checks. Operational stages reserve CPU capacity but may execute sequential commands.</p>
<table><thead><tr><th>Status</th><th>Stage</th><th>Worker budget</th><th>Seconds</th></tr></thead><tbody>{rows}</tbody></table>
<h2>Current output</h2><pre>{esc(state.get('output',''))}</pre>
<p>Logs and tested files: <code>{esc(state['directory'])}</code></p>
<p>Checks run on Windows. Linux compatibility and physical gameplay are separate.
Passing this run does not publish an update or replace the host's existing release approval.</p></html>'''


def save_state(home, run, state):
    state['updatedAt'] = now()
    atomic_json(run / 'status.json', state)
    atomic_json(home / 'latest.json', state)
    for path in (run / 'progress.html', home / 'progress.html'):
        temporary = path.with_suffix('.pending')
        temporary.write_text(report_html(state), encoding='utf-8')
        replace_report_file(temporary, path)


def tail(path):
    if not path.exists():
        return ''
    with path.open('rb') as stream:
        stream.seek(max(0, path.stat().st_size - 6000))
        return stream.read(6000).decode('utf-8', errors='replace')


def execute_step(index, step, root, run, env, update, cancel=None):
    require(step['shell'] in ('powershell', 'pwsh'), 'Unexpected local stage shell.')
    script = run / f'{index:02d}.ps1'
    script.write_text("$ErrorActionPreference='Stop'\n" + step['command'] +
                      "\nif (Test-Path variable:\\LASTEXITCODE) { exit $LASTEXITCODE }\n", encoding='utf-8-sig')
    executable = str(CI_HOME / 'pwsh/pwsh.exe') if step['shell'] == 'pwsh' else 'powershell.exe'
    log = run / f'{index:02d}.log'
    output_env = Path(env['GITHUB_ENV'])
    output_env.write_text('', encoding='utf-8')
    started = time.monotonic()
    if cancel is not None and cancel.is_set():
        raise InterruptedError('Verification cancelled before stage launch.')
    with log.open('wb') as output:
        process = subprocess.Popen([executable, '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', str(script)],
                                   cwd=root, env=env, stdout=output, stderr=subprocess.STDOUT,
                                   creationflags=subprocess.CREATE_NO_WINDOW)
        try:
            while process.poll() is None:
                update(tail(log), round(time.monotonic() - started))
                if cancel is not None and cancel.is_set():
                    raise InterruptedError('Verification cancelled after another stage failed.')
                if time.monotonic() - started > 3600:
                    raise TimeoutError('Stage exceeded one hour; see its retained log.')
                if cancel is None:
                    time.sleep(2)
                else:
                    cancel.wait(2)
        finally:
            if process.poll() is None:
                # Only the process tree created for this stage, never by name.
                subprocess.run(['taskkill', '/PID', str(process.pid), '/T', '/F'],
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
                process.wait(timeout=30)
    update(tail(log), round(time.monotonic() - started))
    require(process.returncode == 0, f"{step['name']} failed (exit {process.returncode}). Open {log}")
    exports = {}
    for line in output_env.read_text(encoding='utf-8-sig').splitlines():
        if not line.strip():
            continue
        key, value = line.split('=', 1)
        require(key == 'CMAKE_CXX_COMPILER_LAUNCHER', 'Unexpected stage environment output.')
        exports[key] = value
    return exports


def execute_stages(stages, root, run_dir, env, state, home, performance):
    def execute(i, allocation, update, cancel):
        stage_env = dict(env, **allocation['exports'])
        # Independent files avoid one process clearing another's exported tools.
        stage_env.update(GITHUB_ENV=str(run_dir / f'{i + 1:02d}-environment.txt'),
                         GITHUB_STEP_SUMMARY=str(run_dir / f'{i + 1:02d}-summary.md'))
        workers = str(allocation['workers'])
        stage = dict(stages[i])
        if allocation['kind'] == 'compile':
            stage_env['APOLLO_BUILD_JOBS'] = workers
        elif allocation['kind'] == 'backend':
            stage_env['DOTNET_PROCESSOR_COUNT'] = workers
            if 'Test-Backend.ps1' in stage['command']:
                require(stage['command'].count('-MaxBuildJobs 2') == 1, 'Review the backend build-worker argument.')
                stage['command'] = stage['command'].replace('-MaxBuildJobs 2', '-MaxBuildJobs ' + workers)
        elif allocation['kind'] == 'python':
            require(stage['command'].count('--jobs 8') == 1, 'Review the Python worker argument.')
            stage['command'] = stage['command'].replace('--jobs 8', '--jobs ' + workers)
        elif allocation['kind'] == 'ctest':
            require(stage['command'].count('-MaxTestJobs 2') == 1, 'Review the CTest worker argument.')
            stage['command'] = stage['command'].replace('-MaxTestJobs 2', '-MaxTestJobs ' + workers)
        elif allocation['kind'] == 'tools':
            stage_env['APOLLO_CACHE_HASH_WORKERS'] = workers
        # Native math libraries must not start a second all-core pool in each
        # Python worker. These are functional checks, not GPU/throughput tests.
        stage_env.update(OMP_NUM_THREADS='1', OPENBLAS_NUM_THREADS='1', MKL_NUM_THREADS='1',
                         NUMEXPR_NUM_THREADS='1')
        # Only compiler subprocess trees have no independent service lifecycle.
        # Test wrappers own PostgreSQL/update processes and must reach finally
        # cleanup; on another stage's failure, drain them without accepting a pass.
        stage_cancel = cancel if allocation['kind'] == 'compile' else None
        return execute_step(i + 1, stage, root, run_dir, stage_env, update, stage_cancel)

    def notify(records, resources):
        state['steps'] = [dict(item) for item in records]
        state['scheduler'] = resources
        running = [s for s in records if s['status'] == 'running']
        state['message'] = ' | '.join(s['name'] for s in running) or resources['message']
        visible = running or [s for s in records if s['status'] == 'failed']
        state['output'] = '\n\n'.join(s['name'] + '\n' + s.get('output', '') for s in visible)
        save_state(home, run_dir, state)
    scheduler.run(stages, execute, notify, profile=performance)


def check_evidence(root, mode='release', scope='all', python_tests=None):
    import xml.etree.ElementTree as ET
    result = {}
    if mode == 'release' or scope in ('all', 'python'):
        python = json.loads((root / 'artifacts/verification/python/summary.json').read_text())
        require(python['files'] and all(x['exit'] == 0 for x in python['files']) and python['totals']['passed'] > 0,
                'Python suite evidence is incomplete or failed.')
        if python_tests:
            require(sorted(x['file'] for x in python['files']) == sorted(python_tests), 'Selected Python evidence mismatch.')
        result['python'] = python['totals']
    if mode == 'release' or scope in ('all', 'desktop'):
        ctest = ET.parse(root / 'build/test-results.xml').getroot()
        require(int(ctest.get('tests', '0')) > 0 and all(int(ctest.get(k, '0')) == 0 for k in ('failures', 'errors')),
                'C++ suite evidence is incomplete or failed.')
        result['ctest'] = dict(ctest.attrib)
    if mode == 'development' and scope not in ('all', 'backend'):
        return result
    backend = ET.parse(root / 'artifacts/verification/native-signin/backend.trx').getroot()
    ns = {'t': 'http://microsoft.com/schemas/VisualStudio/TeamTest/2010'}
    counts = backend.find('t:ResultSummary/t:Counters', ns)
    require(counts is not None and int(counts.get('passed', '0')) > 0
            and all(int(counts.get(k, '0')) == 0 for k in ('failed', 'error', 'notExecuted')),
            'Full backend suite failed, skipped a required fixture, or produced no evidence.')
    result['backend'] = dict(counts.attrib)
    return result


def run(source, home, open_browser, customer_models=None, mode='development', scope='all', python_tests=None, ctest_regex=None,
        performance='fast'):
    selected_plan(source, mode, scope, python_tests, ctest_regex, customer_models is not None)
    ordinary(home)
    home.mkdir(parents=True, exist_ok=True)
    commit, tree = preflight(source, home)
    with run_lock(home):
        # Keep the source path short for Windows toolchains with MAX_PATH limits.
        name = datetime.now(timezone.utc).strftime('%y%m%d%H%M%S-') + uuid.uuid4().hex[:6]
        run_dir = WORK_HOME / name
        run_dir.mkdir(parents=True)
        root = run_dir / 'src'
        state = {'schema': 1, 'id': name, 'pid': os.getpid(), 'source': str(source), 'commit': commit,
                 'tree': tree, 'directory': str(run_dir), 'startedAt': now(), 'status': 'running',
                 'platform': 'windows', 'linuxVerified': False, 'publicationApproved': False,
                 'mode': mode, 'scope': scope, 'releaseVerified': False,
                 'selection': {'python': python_tests or [], 'ctest': ctest_regex},
                 'message': 'Creating an isolated checkout of the exact commit.', 'steps': []}
        save_state(home, run_dir, state)
        if open_browser:
            webbrowser.open((home / 'progress.html').as_uri())
        try:
            subprocess.run(['git', '-C', str(source), 'worktree', 'add', '--detach', str(root), commit], check=True)
            stages = selected_plan(root, mode, scope, python_tests, ctest_regex, customer_models is not None)
            state['steps'] = [{'name': s['name'], 'status': 'pending'} for s in stages]
            env = environment(root, run_dir, commit)
            if customer_models is not None:
                spec = importlib.util.spec_from_file_location('customer_models', root / 'tools/stage-customer-models.py')
                model_tool = importlib.util.module_from_spec(spec)
                spec.loader.exec_module(model_tool)
                snapshot = run_dir / 'customer-models'
                state['customerModels'] = model_tool.copy_verified(customer_models, snapshot, root)
                env['APOLLO_CUSTOMER_MODELS'] = str(snapshot)
            spec = importlib.util.spec_from_file_location('local_cache', root / 'tools/local_ci_cache.py')
            cache = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(cache)
            state['message'] = 'Restoring checked local dependency caches.'
            save_state(home, run_dir, state)
            cache_names = None if mode == 'release' else (
                          ['qt', 'browser'] if scope in ('all', 'backend') else ['qt'])
            cache.transfer('restore', root, CI_HOME / 'cache', cache_names)
            compiler = CI_HOME / 'cache/compiler' / cache.key(root, cache.COMPILER_PINS)
            cache.ordinary(compiler)
            compiler.mkdir(parents=True, exist_ok=True)
            env['CCACHE_DIR'] = str(compiler)
            execute_stages(stages, root, run_dir, env, state, home, performance)
            state['message'] = 'Checking test evidence and exact source; saving reusable dependency caches.'
            save_state(home, run_dir, state)
            state['tests'] = check_evidence(root, mode, scope, python_tests)
            require(git(root, 'rev-parse', 'HEAD') == commit and git(root, 'rev-parse', 'HEAD^{tree}') == tree
                    and not git(root, 'status', '--porcelain', '--untracked-files=normal'),
                    'Source changed during verification; this run cannot pass.')
            artifacts = {}
            for path in sorted((root / 'artifacts/release').glob('*')) + sorted((root / 'artifacts').glob('server-*.*')):
                if path.is_file():
                    with path.open('rb') as stream:
                        artifacts[path.relative_to(root).as_posix()] = {
                            'sha256': hashlib.file_digest(stream, 'sha256').hexdigest(), 'bytes': path.stat().st_size}
            require(mode != 'release' or (any(n.endswith('.zip') and n.startswith('artifacts/release/') for n in artifacts)
                    and any(n.endswith('.zip') and n.startswith('artifacts/server-') for n in artifacts)),
                    'Tested desktop or backend archive is missing.')
            state['artifacts'] = artifacts
            cache.transfer('save', root, CI_HOME / 'cache', cache_names)
            state.update(status='passed', releaseVerified=mode == 'release', message=(
                'Full local release verification passed. Publish the retained tested packages; do not rebuild them.'
                if mode == 'release' else 'Selected development checks passed. No release package was built or approved.'))
        except BaseException as error:
            state.update(status='failed', message=str(error) or type(error).__name__)
            for item in state['steps']:
                if item['status'] == 'pending':
                    item['status'] = 'not run'
        state['finishedAt'] = now()
        save_state(home, run_dir, state)
        print(state['message'], flush=True)
        print('Progress and logs: ' + str(run_dir / 'progress.html'), flush=True)
        return 0 if state['status'] == 'passed' else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument('--home', type=Path, default=DEFAULT_HOME)
    parser.add_argument('--open', action='store_true')
    parser.add_argument('--plan', action='store_true')
    parser.add_argument('--mode', choices=('development', 'release'), default='development')
    parser.add_argument('--scope', choices=('all', 'python', 'desktop', 'backend'), default='all')
    parser.add_argument('--python-test', action='append')
    parser.add_argument('--ctest-regex')
    parser.add_argument('--customer-models', type=Path, help='Reviewed external encrypted models; snapshot and test them before packaging.')
    parser.add_argument('--performance', choices=('fast', 'serial'), default='fast')
    args = parser.parse_args()
    source = args.source.absolute()
    if args.plan:
        print(json.dumps(selected_plan(source, args.mode, args.scope, args.python_test, args.ctest_regex,
                                       args.customer_models is not None), indent=2))
        return 0
    try:
        return run(source, args.home.absolute(), args.open, args.customer_models.absolute() if args.customer_models else None,
                   args.mode, args.scope, args.python_test, args.ctest_regex, args.performance)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print('Local verification could not start: ' + str(error), file=sys.stderr)
        return 1


if __name__ == '__main__':
    raise SystemExit(main())
