"""Import statically linked Apollo modules; no extraction or external module index."""
import importlib
import importlib.machinery
import os
from pathlib import Path
import sys


class EmbeddedFinder:
    def find_spec(self, fullname, path=None, target=None):
        relative = sys._apollo_embedded_names.get(fullname)
        if relative is None:
            return None
        spec = importlib.machinery.ModuleSpec(
            fullname, importlib.machinery.BuiltinImporter,
            origin=str(Path(sys._apollo_bundle) / relative),
            is_package=fullname == 'apollo_cv')
        # Cython modules use __file__ for sibling data (e.g. Titan opcodes).
        # The filename is a logical resource identity, not an extracted source.
        spec.has_location = True
        return spec


def install():
    sys._apollo_embedded_names = {name: path for path, name in sys._apollo_embedded_modules.items()}
    sys.meta_path.insert(0, EmbeddedFinder())


def module_for_path(path):
    candidate = Path(path)
    if not candidate.is_absolute() or '..' in candidate.parts or candidate.suffix.lower() not in ('.py', '.pyd'):
        return None
    candidate = candidate.with_suffix('.py')
    # Never accept another installation, traversal, or a redirected directory.
    normalized = os.path.normcase(os.path.abspath(candidate))
    if normalized != os.path.normcase(str(candidate.resolve())):
        return None
    for relative, name in sys._apollo_embedded_modules.items():
        if normalized == os.path.normcase(str(Path(sys._apollo_bundle) / relative)):
            return name
    return None


def run_entry():
    # The C launcher substitutes a fixed -c entry; caller data remains argv.
    if len(sys.argv) < 2:
        raise SystemExit('An embedded Apollo entry is required')
    relative = sys.argv.pop(1)
    name = sys._apollo_embedded_modules.get(relative)
    if name not in ('worker', 'runtime_profile', 'import_gpc', 'compiler', 'apollo_cv.pitch_preview'):
        raise SystemExit('Unknown embedded Apollo entry')
    sys.argv[0] = str(Path(sys._apollo_bundle) / relative)
    raise SystemExit(importlib.import_module(name).main())
