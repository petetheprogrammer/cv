"""Exercise cache invalidation, test scheduling and fail-closed build stages."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[2]


def environment(**overrides):
    env = {k: v for k, v in os.environ.items()
           if k.upper() != 'PSMODULEPATH' and not k.upper().startswith('CCACHE_')}
    env.update(overrides)
    return env


def powershell(script, *args, **kwargs):
    return subprocess.run(['powershell.exe', '-NoProfile', '-ExecutionPolicy', 'Bypass',
                           '-File', str(script), *args], capture_output=True, text=True,
                          timeout=60, env=environment(), **kwargs)


@unittest.skipUnless(os.name == 'nt', 'Windows compiler and build scripts')
class CompilerCacheTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        result = powershell(ROOT / 'tools/Get-CompilerCache.ps1')
        if result.returncode:
            raise AssertionError(result.stdout + result.stderr)
        cls.cache = Path(result.stdout.strip())
        cls.compiler = ROOT / '.deps/Qt/Tools/mingw1310_64/bin/g++.exe'

    def test_repeat_compile_hits_but_source_header_and_flags_invalidate(self):
        with tempfile.TemporaryDirectory(prefix='apollo-ccache-') as scratch:
            folder = Path(scratch)
            env = environment(CCACHE_DIR=str(folder / 'cache'),
                              CCACHE_CONFIGPATH=str(ROOT / 'tools/ccache.conf'))
            env['PATH'] = str(self.compiler.parent) + os.pathsep + env['PATH']

            def run(*args):
                result = subprocess.run(list(map(str, args)), cwd=folder, env=env,
                                        capture_output=True, text=True, timeout=30)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                return result.stdout

            def write(name, text):
                (folder / name).write_text(text)
                # Avoid ccache's intentional same-second input race safeguard.
                os.utime(folder / name, (time.time() - 10, time.time() - 10))

            def compile_and_check(expected, flag=2):
                run(self.cache, self.compiler, '-c', 'main.cpp', '-o', 'main.o', f'-DVALUE={flag}')
                run(self.compiler, 'main.o', '-o', 'fixture.exe')
                result = subprocess.run([str(folder / 'fixture.exe')], env=env, timeout=10)
                self.assertEqual(result.returncode, expected)
                return json.loads(run(self.cache, '--print-stats', '--format', 'json'))

            write('value.h', '#define HEADER 1\n')
            write('main.cpp', '#include "value.h"\nint main(){return HEADER+VALUE;}\n')
            self.assertEqual(compile_and_check(3)['cache_miss'], 1)
            (folder / 'main.o').unlink()
            warm = compile_and_check(3)
            self.assertEqual(warm['cache_miss'], 1)
            self.assertEqual(warm['direct_cache_hit'] + warm['preprocessed_cache_hit'], 1)
            write('value.h', '#define HEADER 4\n')
            self.assertEqual(compile_and_check(6)['cache_miss'], 2)
            self.assertEqual(compile_and_check(9, flag=5)['cache_miss'], 3)
            write('main.cpp', '#include "value.h"\nint main(){return HEADER+VALUE+1;}\n')
            self.assertEqual(compile_and_check(10, flag=5)['cache_miss'], 4)

    def test_corrupt_download_and_extracted_tool_are_rejected(self):
        for corruption in ('archive', 'executable'):
            with self.subTest(corruption=corruption), tempfile.TemporaryDirectory() as scratch:
                root = Path(scratch)
                (root / 'tools').mkdir()
                (root / '.tools').mkdir()
                script = root / 'tools/Get-CompilerCache.ps1'
                shutil.copy2(ROOT / 'tools/Get-CompilerCache.ps1', script)
                archive = root / '.tools/ccache-4.14.1-windows-x86_64.zip'
                if corruption == 'archive':
                    archive.write_bytes(b'not the pinned archive')
                else:
                    shutil.copy2(ROOT / '.tools' / archive.name, archive)
                    target = root / '.tools/ccache' / self.cache.parent.name / self.cache.name
                    target.parent.mkdir(parents=True)
                    target.write_bytes(b'not the pinned executable')
                result = powershell(script)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('checksum mismatch', result.stderr)
                if corruption == 'archive':
                    self.assertFalse((root / '.tools/ccache').exists())


@unittest.skipUnless(os.name == 'nt', 'Windows PowerShell stage failure contract')
class BuildStageTests(unittest.TestCase):
    def test_failure_never_reaches_later_stages_or_bundle(self):
        for failure, calls in (('configure', 1), ('build', 2), ('test', 3)):
            with self.subTest(failure=failure), tempfile.TemporaryDirectory() as scratch:
                root = Path(scratch)
                (root / 'tools').mkdir()
                shutil.copy2(ROOT / 'tools/build.ps1', root / 'tools/build.ps1')
                harness = root / 'harness.ps1'
                harness.write_text('''param([string]$Failure)
$ErrorActionPreference = 'Stop'
function cmake {
    Add-Content -LiteralPath "$PSScriptRoot/calls.txt" -Value ('cmake ' + ($args -join ' '))
    $global:LASTEXITCODE = 0
    if (($Failure -eq 'configure' -and $args[0] -eq '--preset') -or
        ($Failure -eq 'build' -and $args[0] -eq '--build')) { $global:LASTEXITCODE = 1 }
}
function ctest {
    Add-Content -LiteralPath "$PSScriptRoot/calls.txt" -Value ('ctest ' + ($args -join ' '))
    $global:LASTEXITCODE = 1
}
& "$PSScriptRoot/tools/build.ps1" -Deploy
''')
                result = powershell(harness, '-Failure', failure)
                self.assertNotEqual(result.returncode, 0)
                recorded = (root / 'calls.txt').read_text().splitlines()
                self.assertEqual(len(recorded), calls)
                self.assertFalse(any('--install' in call for call in recorded))
                self.assertFalse((root / 'dist').exists())


class TestSchedulingTests(unittest.TestCase):
    def test_parallel_tests_share_no_settings_and_desktop_tests_hold_a_lock(self):
        env = dict(os.environ, PATH=str(ROOT / '.tools/bootstrap/Scripts') + os.pathsep + os.environ['PATH'])
        cmake = shutil.which('cmake', path=env['PATH'])
        ctest = shutil.which('ctest', path=env['PATH'])
        self.assertIsNotNone(cmake, 'CMake is required to test CI scheduling')
        self.assertIsNotNone(ctest, 'CTest is required to test CI scheduling')
        with tempfile.TemporaryDirectory(prefix='apollo-test-scheduling-') as scratch:
            root = Path(scratch)
            # Exercise the actual scheduling module using inert processes. The
            # first desktop test waits for an independent test, proving overlap.
            (root / 'probe.py').write_text('''import os, pathlib, sys, time
root = pathlib.Path(__file__).parent
name = sys.argv[1]
def wait(path):
    deadline = time.monotonic() + 10
    while not path.exists():
        assert time.monotonic() < deadline, 'independent tests did not overlap'
        time.sleep(0.02)
settings = pathlib.Path(os.environ['YOLO_CONFIG_DIR'])
assert settings.name == name
assert not (settings / 'sentinel').exists(), 'tests share writable settings'
(settings / 'sentinel').write_text(name)
if name == 'cv_window':
    assert os.environ['QT_QPA_PLATFORM'] == 'offscreen'
    wait(root / 'first-entered')
    (root / 'other-running').touch()
else:
    lock = root / 'desktop-lock'
    lock.mkdir()  # A concurrent desktop test fails here.
    try:
        if name == 'desktop_smoke':
            (root / 'first-entered').touch()
            wait(root / 'other-running')
        time.sleep(0.1)
    finally:
        lock.rmdir()
''')
            (root / 'CMakeLists.txt').write_text(f'''cmake_minimum_required(VERSION 3.24)
project(Scheduling NONE)
enable_testing()
foreach(name desktop_smoke workspace_layout_native cv_window)
  add_test(NAME ${{name}} COMMAND "{Path(sys.executable).as_posix()}" "{(root / 'probe.py').as_posix()}" ${{name}})
endforeach()
include("{(ROOT / 'cmake/TestScheduling.cmake').as_posix()}")
''')
            for command in ([cmake, '-S', str(root), '-B', str(root / 'build'), '-G', 'Ninja'],
                            [ctest, '--test-dir', str(root / 'build'), '--parallel', '16', '--output-on-failure']):
                result = subprocess.run(command, capture_output=True, text=True, timeout=30, env=env)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == '__main__':
    unittest.main()
