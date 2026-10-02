import importlib.util
import importlib.metadata
from pathlib import Path
import unittest

path = Path(__file__).resolve().parents[2] / 'tools/support/runtime-profile.py'
spec = importlib.util.spec_from_file_location('support_runtime_profile', path)
profile = importlib.util.module_from_spec(spec)
spec.loader.exec_module(profile)


class ProfileTests(unittest.TestCase):
    def test_only_named_dependencies_are_queried(self):
        seen = []
        result = profile.collect(lambda name: seen.append(name) or '1.2.3')
        self.assertEqual(tuple(seen), profile.ALLOWLIST)
        self.assertEqual(set(result), set(profile.ALLOWLIST) | {'python'})

    def test_missing_dependency_is_unknown(self):
        def missing(name):
            raise importlib.metadata.PackageNotFoundError(name)
        result = profile.collect(missing)
        self.assertTrue(all(result[name] == 'unknown' for name in profile.ALLOWLIST))

    def test_versions_are_bounded(self):
        result = profile.collect(lambda _: 'v' * 500)
        self.assertTrue(all(len(result[name]) == 64 for name in profile.ALLOWLIST))


if __name__ == '__main__':
    unittest.main()
