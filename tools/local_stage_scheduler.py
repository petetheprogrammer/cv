"""Resource-aware orchestration for the local Windows verifier, not Actions.

Reservations govern admission, not OS affinity or hard memory limits. Each
stage still runs its real tests. Shared desktop/build outputs remain exclusive.
"""
from concurrent.futures import ThreadPoolExecutor
import ctypes
from datetime import datetime, timezone
import os
from queue import Empty, Queue
from threading import Event
import time


NAMES = {
    'tools': 'Install pinned test/build tools and Qt',
    'display': 'Verify native test display (local display is never changed)',
    'discord': 'Discord setup safety checks (no credentials or network)',
    'staging': 'Staging service preflight safety (inert fixtures only)',
    'tunnel': 'Tunnel and staging provisioning safety (inert fixtures only)',
    'python': 'Python regression suite',
    'backup': 'Encrypted backup roundtrip (inert fixtures only)',
    'origin': 'Isolated loopback update origin and restart',
    'compiler': 'Prepare verified compiler cache',
    'cpp': 'Build desktop (C++ with compiler cache)',
    'stats': 'Report compiler cache hits and misses',
    'ctest': 'Run complete CTest suite (2 independent tests at a time)',
    'bundle': 'Assemble tested desktop bundle',
    'models': 'Equip reviewed encrypted MLB model and verify fresh customer defaults',
    'update': 'Real isolated Windows update and restart',
    'backend': 'Complete backend, native sign-in, migrations and database recovery tests',
    'boundary': 'Private update staging build boundary (no login credentials)',
    'desktop_package': 'Package allowlisted desktop and run bundle smoke test',
    'contract_package': 'Package freshly built desktop contract test runner',
    'schema': 'Compile setup tool and check database migration model',
    'contracts': 'Verify real backend leases and menu permissions in the C++ client',
    'backend_package': 'Package exact tested Windows backend and record its inventory',
}
# Dependencies absent from a focused development plan are omitted. Never infer
# independence for an unknown new workflow stage: its mapping requires review.
RULES = {
    'tools': ([], ['tools'], 'tools'),
    'display': (['tools'], ['desktop'], 'light'),
    'compiler': (['tools'], ['compiler-cache'], 'light'),
    'cpp': (['compiler'], ['cpp-tree'], 'compile'),
    'discord': (['tools'], ['fixtures', 'dotnet'], 'light'),
    'staging': (['discord'], ['fixtures', 'dotnet'], 'light'),
    'tunnel': (['staging'], ['fixtures', 'dotnet'], 'light'),
    'python': (['tools', 'tunnel'], ['fixtures', 'desktop', 'dotnet'], 'python'),
    'backup': (['python'], ['fixtures', 'dotnet'], 'light'),
    'origin': (['backup'], ['fixtures', 'desktop', 'dotnet'], 'light'),
    'stats': (['cpp', 'python'], ['compiler-cache'], 'light'),
    'ctest': (['cpp', 'python', 'display', 'origin'], ['desktop', 'fixtures', 'cpp-tree'], 'ctest'),
    # Bundle assembly compiles embedded modules and performs headless import /
    # crypto checks. It does not launch Apollo or mutate backend build outputs.
    'bundle': (['cpp', 'ctest', 'python', 'stats'], ['cpp-tree', 'bundle'], 'compile'),
    'backend': (['cpp', 'ctest', 'python', 'display', 'origin'], ['desktop', 'fixtures', 'dotnet'], 'backend'),
    'models': (['bundle'], ['bundle', 'desktop'], 'light'),
    'update': (['cpp', 'ctest', 'origin', 'display', 'backend'], ['desktop', 'fixtures', 'dotnet'], 'light'),
    'boundary': (['cpp'], ['cpp-tree'], 'light'),
    'contract_package': (['cpp'], ['cpp-tree'], 'light'),
    'schema': (['backend'], ['dotnet'], 'light'),
    'contracts': (['backend', 'contract_package'], ['desktop'], 'light'),
    'desktop_package': (['bundle', 'models', 'update'], ['desktop', 'bundle', 'archive'], 'light'),
    'backend_package': (['backend', 'schema', 'contracts'], ['dotnet', 'archive'], 'light'),
}
# (maximum workers, base MiB, MiB per worker). These are conservative admission
# estimates, recorded with actual free memory; they are not measured RSS limits.
RESOURCES = {'compile': (16, 768, 384), 'python': (16, 512, 512),
             'backend': (16, 1024, 256), 'ctest': (16, 512, 384),
             'tools': (8, 512, 128), 'light': (2, 512, 128)}


def memory_snapshot():
    class MemoryStatus(ctypes.Structure):
        _fields_ = [('length', ctypes.c_ulong), ('load', ctypes.c_ulong)] + [
            (name, ctypes.c_ulonglong) for name in
            ('total', 'available', 'pageTotal', 'pageAvailable', 'virtualTotal', 'virtualAvailable', 'extended')]
    status = MemoryStatus()
    status.length = ctypes.sizeof(status)
    if os.name != 'nt' or not ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status)):
        raise OSError('Cannot read physical memory; resource admission cannot proceed.')
    return {'totalMiB': status.total // 1024**2, 'availableMiB': status.available // 1024**2}


def graph(stages):
    aliases = {name: key for key, name in NAMES.items()}
    aliases.update({'Prepare cached tools and Qt (install only on cache miss)': 'tools',
                    'Run complete CTest suite (up to 16 independent tests)': 'ctest',
                    'Selected CTest regression tests (up to 16 independent tests)': 'ctest',
                    'Selected Python regression tests': 'python',
                    'Selected CTest regression tests (up to 2 at a time)': 'ctest'})
    keys = [aliases.get(s['name']) for s in stages]
    if None in keys or len(set(keys)) != len(keys):
        raise ValueError('New or duplicate workflow stage: review local concurrency mapping before running.')
    if 'tools' not in keys:
        raise ValueError('Local verification requires its pinned tool preparation stage.')
    result = []
    for i, key in enumerate(keys):
        needs, locks, kind = RULES[key]
        deps = {keys.index(n) for n in needs if n in keys}
        if key != 'tools':
            deps.add(keys.index('tools'))
        result.append(dict(key=key, dependencies=deps, locks=set(locks), kind=kind))
    remaining, done = set(range(len(result))), set()
    while remaining:
        ready = {i for i in remaining if result[i]['dependencies'] <= done}
        if not ready:
            raise ValueError('Local verification dependency cycle; no checks were started.')
        done.update(ready)
        remaining.difference_update(ready)
    return result


def allocation(kind, policy, used_cpu, used_memory, free_memory):
    maximum, base, per_worker = RESOURCES[kind]
    if policy['profile'] == 'serial':
        maximum = min(maximum, 2 if kind in ('backend', 'ctest', 'tools') else 8)
    memory = min(policy['memoryBudgetMiB'] - used_memory, free_memory - policy['reserveMiB'])
    workers = min(maximum, policy['cpuBudget'] - used_cpu, int((memory - base) // per_worker))
    # Small operational/.NET build commands still reserve two processors.
    if workers < (1 if kind in ('compile', 'python', 'ctest', 'tools') else 2):
        return None
    return dict(workers=workers, memoryMiB=base + per_worker * workers)


def run(stages, execute, notify, profile='fast', memory=memory_snapshot, cpus=None,
        interval=.2, stall_timeout=600):
    """execute(index, allocation, update, cancel) runs in a worker thread.

    notify(records, scheduler) runs ONLY in the coordinator. Failure cancels and
    drains every active worker before returning, and never starts more stages.
    """
    if profile not in ('fast', 'serial'):
        raise ValueError('Unknown local performance profile.')
    nodes = graph(stages)
    if profile == 'serial':
        # Retain the original reviewed workflow order for comparisons/fallback.
        for i, node in enumerate(nodes):
            node['dependencies'] = set(range(i))
    snapshot = memory()
    logical = cpus or os.cpu_count() or 2
    policy = dict(profile=profile, logicalProcessors=logical,
                  cpuBudget=min(20, max(2, logical - 2)), reserveMiB=4096,
                  memoryBudgetMiB=max(0, snapshot['availableMiB'] - 4096),
                  maximumParallelStages=3 if profile == 'fast' else 1)
    records = [dict(name=s['name'], status='pending') for s in stages]
    pending, done, active = set(range(len(stages))), set(), {}
    updates, cancel = Queue(), Event()
    exports = {}
    last_progress = time.monotonic()
    last_report = 0
    with ThreadPoolExecutor(max_workers=policy['maximumParallelStages']) as pool:
        try:
            while pending or active:
                changed = False
                while True:
                    try:
                        i, output, seconds = updates.get_nowait()
                        records[i].update(output=output, seconds=seconds)
                    except Empty:
                        break
                # Observe all completed failures before admitting more work.
                for i, (future, reservation) in list(active.items()):
                    if not future.done():
                        continue
                    try:
                        result = future.result()
                    except BaseException:
                        records[i]['status'] = 'failed'
                        raise
                    exports.update(result or {})
                    records[i]['status'] = 'passed'
                    records[i]['finishedAt'] = datetime.now(timezone.utc).isoformat()
                    del active[i]
                    done.add(i)
                    last_progress = time.monotonic()
                    changed = True
                snapshot = memory()
                if not active:
                    # Allow recovery after other applications release RAM.
                    policy['memoryBudgetMiB'] = max(policy['memoryBudgetMiB'], snapshot['availableMiB'] - policy['reserveMiB'])
                free = snapshot['availableMiB']
                # Start critical compilation/backend work first. Other stages
                # receive the remaining CPU and memory reservations.
                order = sorted(pending, key=lambda i: (nodes[i]['key'] not in ('compiler', 'cpp', 'backend'), i))
                for i in order:
                    node = nodes[i]
                    if not node['dependencies'] <= done:
                        continue
                    if profile == 'serial' and i != min(pending):
                        continue
                    if len(active) >= policy['maximumParallelStages']:
                        break
                    locks = set().union(*(nodes[j]['locks'] for j in active))
                    if node['locks'] & locks:
                        continue
                    used_cpu = sum(a['workers'] for _, a in active.values())
                    used_memory = sum(a['memoryMiB'] for _, a in active.values())
                    chosen = allocation(node['kind'], policy, used_cpu, used_memory, free)
                    if chosen is None:
                        continue
                    chosen.update(kind=node['kind'], exports=dict(exports))
                    records[i].update(status='running', workers=chosen['workers'],
                                      memoryReservationMiB=chosen['memoryMiB'], seconds=0,
                                      startedAt=datetime.now(timezone.utc).isoformat())
                    def update(output, seconds, index=i):
                        updates.put((index, output, seconds))
                    future = pool.submit(execute, i, chosen, update, cancel)
                    active[i] = future, chosen
                    pending.remove(i)
                    # Reserve new admissions before the subprocess has had time
                    # to allocate memory, avoiding a launch-time sampling race.
                    free -= chosen['memoryMiB']
                    last_progress = time.monotonic()
                    changed = True
                info = dict(policy, **snapshot,
                            reservedCpu=sum(a['workers'] for _, a in active.values()),
                            reservedMemoryMiB=sum(a['memoryMiB'] for _, a in active.values()),
                            message=('Running independent stages within CPU/memory reservations.' if active else
                                     'Waiting for free RAM; close memory-heavy apps to continue.' if pending else 'All stages finished.'))
                if changed or time.monotonic() - last_report >= 1:
                    notify(records, info)
                    last_report = time.monotonic()
                if pending and not active and time.monotonic() - last_progress > stall_timeout:
                    raise TimeoutError('Insufficient free RAM for ten minutes; no tests were skipped or approved.')
                if pending or active:
                    cancel.wait(interval)
        finally:
            cancel.set()
            # execute must terminate its own subprocess tree on cancellation.
            # Drain before releasing the run lock or touching caches/evidence.
            while any(not future.done() for future, _ in active.values()):
                while True:
                    try:
                        i, output, seconds = updates.get_nowait()
                        records[i].update(output=output, seconds=seconds)
                    except Empty:
                        break
                notify(records, dict(policy, **memory(), message='A stage failed; waiting for active test wrappers to finish cleanup.'))
                time.sleep(1)
            for i, (future, _) in active.items():
                try:
                    future.result()
                    if records[i]['status'] == 'running':
                        records[i]['status'] = 'finished after failure'
                except BaseException:
                    if records[i]['status'] == 'running':
                        records[i]['status'] = 'cancelled'
                records[i]['finishedAt'] = datetime.now(timezone.utc).isoformat()
            for i in pending:
                records[i]['status'] = 'not run'
            notify(records, dict(policy, **snapshot, message='Stages finished; see individual results.'))
    return exports
