"""Alias compatibility and fail-closed path identity. Native USB is never called."""
import os
from pathlib import Path
import stat
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/titan'))
from assembler import CompileError
from compiler import compile_file
from source import SourceReader
from path_security import unredirected
import gpc2_compiler_tests as fixtures
from windows_paths import short_path
import import_gpc


class PathSecurityTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='apollo-path-security-')
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()
        self.source_root = self.root / 'long source directory'
        self.source_root.mkdir()
        self.source = self.source_root / 'long source file.gpc'
        self.source.write_text(fixtures.META + '#include "long include file.gph"\nmain{set_val(BUTTON_1,VALUE);}')
        (self.source_root / 'long include file.gph').write_text('#define VALUE 0')

    @unittest.skipUnless(os.name == 'nt', 'Windows 8.3 alias test')
    def test_real_short_source_and_include_aliases_preserve_compiled_bytes(self):
        alias = short_path(self.source)
        self.assertNotEqual(alias, self.source, '8.3 fixture must actually have an alias')
        self.assertEqual(unredirected(alias, file=True), self.source)
        self.assertEqual(compile_file(alias)[0], compile_file(self.source)[0])
        reader = SourceReader(short_path(self.source_root))
        reader.read(short_path(self.source_root / 'long include file.gph'))
        self.assertEqual(list(reader.files), ['long include file.gph'])

    @unittest.skipUnless(os.name == 'nt', 'Windows 8.3 alias test')
    def test_prepare_and_compile_accept_programmer_alias_without_calling_native(self):
        fixture = fixtures.ImportTests()
        fixture.root = self.root
        args = fixture.args('Prepare', short_path(self.source))
        args.ProgrammerPath = short_path(args.ProgrammerPath)
        self.assertNotEqual(args.ProgrammerPath.name, 'apollo_titan_program.exe')
        with patch.object(import_gpc, 'native', side_effect=AssertionError('No physical programmer calls')):
            prepared = import_gpc.execute(args)
            self.assertTrue(prepared['success'])
            compiled = import_gpc.execute(fixture.args('Compile', Path(prepared['preparedSourcePath']), ProgrammerPath=args.ProgrammerPath))
            self.assertTrue(compiled['compileConfirmed'])

    def test_real_directory_redirects_rejected_even_when_target_is_inside_source(self):
        target = self.source_root / 'real directory'
        target.mkdir()
        (target / 'part.gph').write_text('#define VALUE 1')
        redirect = self.source_root / 'redirect'
        if os.name == 'nt':
            import _winapi
            _winapi.CreateJunction(str(target), str(redirect))
        else:
            redirect.symlink_to(target, target_is_directory=True)
        try:
            with self.assertRaisesRegex(CompileError, 'redirected'):
                SourceReader(self.source_root).read(redirect / 'part.gph')
            with self.assertRaisesRegex(CompileError, 'redirected'):
                SourceReader(redirect)
            fixture = fixtures.ImportTests(); fixture.root = self.root
            with patch.object(import_gpc, 'native', side_effect=AssertionError('No native execution')):
                with self.assertRaisesRegex(CompileError, 'redirected'):
                    import_gpc.execute(fixture.args('InspectSlots', ProgrammerPath=redirect / 'part.gph'))
        finally:
            # Remove only the new link itself, never recurse into its target.
            if os.name == 'nt':
                os.rmdir(redirect)
            else:
                redirect.unlink()
        self.assertTrue((target / 'part.gph').is_file())

    def test_symlink_and_other_reparse_metadata_cannot_pass_as_regular_paths(self):
        original = Path.lstat
        for mode, attributes in ((stat.S_IFLNK, 0), (stat.S_IFREG, stat.FILE_ATTRIBUTE_REPARSE_POINT)):
            def metadata(path):
                return SimpleNamespace(st_mode=mode, st_file_attributes=attributes) if path == self.source else original(path)
            with self.subTest(mode=mode), patch.object(Path, 'lstat', metadata), self.assertRaisesRegex(CompileError, 'redirected'):
                unredirected(self.source, file=True)

    def test_traversal_and_outside_regular_files_remain_rejected(self):
        outside = self.root / 'outside.gph'; outside.write_text('#define VALUE 1')
        for path in (outside, self.source_root / '..' / outside.name):
            with self.subTest(path=path), self.assertRaises(CompileError):
                SourceReader(self.source_root).read(path)
        with self.assertRaisesRegex(CompileError, 'traversal'):
            unredirected(self.source_root / '..' / self.source_root.name / self.source.name)


if __name__ == '__main__':
    unittest.main()
