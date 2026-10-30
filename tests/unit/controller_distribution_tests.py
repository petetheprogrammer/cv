"""Offline build/package boundaries; no USB, GPU, network or user settings."""
import importlib.util
from pathlib import Path
import re
import sys
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('embed_controllers', ROOT / 'tools/embed-controllers.py')
embed = importlib.util.module_from_spec(spec)
spec.loader.exec_module(embed)
from compiler import compile_file


class ControllerDistributionTests(unittest.TestCase):
    def test_embedded_images_are_exact_current_compiler_output(self):
        header = embed.render(ROOT)
        records = re.findall(r'\{"([a-z-]+)", "([0-9a-f]+)"\}', header)
        self.assertEqual(len(records), 6)
        for (identity, hex_image), (expected_id, filename) in zip(records, embed.CONTROLLERS):
            self.assertEqual(identity, expected_id)
            self.assertEqual(bytes.fromhex(hex_image), compile_file(ROOT / 'gpc' / filename)[0])
        self.assertEqual(header, embed.render(ROOT))

    def test_generator_does_not_contain_source_or_assembly(self):
        header = embed.render(ROOT)
        for suffix in ('*.gpc', '*.gph'):
            for path in (ROOT / 'gpc').rglob(suffix):
                self.assertNotIn(path.read_text(encoding='utf-8-sig').strip(), header)
        self.assertNotIn('#pragma METAINFO', header)
        self.assertNotIn('#include', header)
        self.assertNotIn('gcv_read', header)

    def test_missing_private_input_fails_build_not_empty_catalog(self):
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaises((OSError, ValueError)):
                embed.render(Path(directory))

    def test_sources_remain_private_and_are_not_installed(self):
        cmake = (ROOT / 'CMakeLists.txt').read_text()
        self.assertNotRegex(cmake, r'install\(DIRECTORY\s+gpc/')
        self.assertNotIn('copy_directory ${CMAKE_SOURCE_DIR}/gpc', cmake)
        for _, filename in embed.CONTROLLERS:
            self.assertTrue((ROOT / 'gpc' / filename).is_file())

    def test_packaging_rejects_stale_sources_headers_listings_bytecode(self):
        policy = (ROOT / 'tools/package-verified.ps1').read_text()
        for suffix in ('.gpc', '.gph', '.gps', '.gbc'):
            self.assertIn("'" + suffix + "'", policy)

    def test_no_customer_source_export_api(self):
        for name in ('resource_library.cpp', 'resource_library.h'):
            source = (ROOT / 'src/app' / name).read_text()
            self.assertNotIn('exportGpcBundle', source)
            self.assertNotIn('Get GPC', source)
            self.assertNotIn('DownloadLocation', source)

    def test_real_packaging_guard_accepts_clean_bundle(self):
        with tempfile.TemporaryDirectory() as directory:
            (Path(directory) / 'Apollo.exe').write_bytes(b'non-executed fixture')
            result = self.run_guard(directory)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    @staticmethod
    def run_guard(directory):
        return subprocess.run(['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
                               str(ROOT / 'tools/Assert-ControllerDistribution.ps1'), '-BundleRoot', directory],
                              capture_output=True, text=True, timeout=20)

    def test_real_packaging_guard_rejects_each_loose_format(self):
        for suffix in ('.gpc', '.GPH', '.gps', '.gbc'):
            with self.subTest(suffix=suffix), tempfile.TemporaryDirectory() as directory:
                folder = Path(directory) / 'nested'
                folder.mkdir()
                (folder / ('private' + suffix)).write_bytes(b'private fixture')
                result = self.run_guard(directory)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('loose controller files', result.stderr)
                self.assertTrue((folder / ('private' + suffix)).exists(), 'checker must never delete user files')

    def test_real_packaging_guard_rejects_stale_directory_even_if_renamed(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory) / 'gpc'
            folder.mkdir()
            (folder / 'renamed.txt').write_text('private source')
            self.assertNotEqual(self.run_guard(directory).returncode, 0)

    def test_real_packaging_guard_rejects_missing_bundle(self):
        with tempfile.TemporaryDirectory() as directory:
            self.assertNotEqual(self.run_guard(str(Path(directory) / 'missing')).returncode, 0)


if __name__ == '__main__':
    unittest.main()
