"""Importer integrity tests; fixtures never become user training data."""
from pathlib import Path
import sys
import tempfile
import unittest
import warnings
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools/aim'))
import studio
import train


class ImportTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.dataset = self.root / 'data with spaces'
        for split in ('train', 'valid'):
            (self.dataset / split / 'images').mkdir(parents=True)
            (self.dataset / split / 'labels').mkdir()
            (self.dataset / split / 'images/frame.jpg').write_bytes(b'import validation fixture')
            (self.dataset / split / 'labels/frame.txt').write_text('0 .5 .5 .2 .3\n')
        (self.dataset / 'data.yaml').write_text('names: [enemies, allies]\ndownload: never_execute_me\n')

    def archive(self):
        path = self.root / 'roboflow.zip'
        with zipfile.ZipFile(path, 'w') as archive:
            for file in self.dataset.rglob('*'):
                if file.is_file():
                    archive.write(file, Path('nested') / file.relative_to(self.dataset))
        return path

    def test_folder_and_yaml_preserve_original_labels_and_hooks_are_ignored(self):
        before = {str(p): p.read_bytes() for p in self.dataset.rglob('*') if p.is_file()}
        for source in (self.dataset, self.dataset / 'data.yaml'):
            result = studio.import_dataset(source, self.root / 'cache')
            self.assertEqual(result['classes'], ['enemy', 'ally'])
            self.assertEqual(result['images'], {'train': 1, 'val': 1})
            output = self.root / ('inspection-' + source.name)
            output.mkdir()
            sanitized, _, _ = train.prepare_dataset(Path(result['data']), output, ['enemy'])
            self.assertNotIn('never_execute_me', sanitized.read_text())
        self.assertEqual(before, {str(p): p.read_bytes() for p in self.dataset.rglob('*') if p.is_file()})

    def test_zip_import_returns_a_durable_trainable_dataset(self):
        result = studio.import_dataset(self.archive(), self.root / 'cache')
        self.assertTrue(Path(result['data']).is_file())
        self.assertEqual(train.inspect_dataset(result['data'])[2], {'train': 1, 'val': 1})
        self.assertEqual(len(list((self.root / 'cache').iterdir())), 1)

    def test_train_only_export_explains_missing_validation(self):
        (self.dataset / 'valid/images/frame.jpg').unlink()
        with self.assertRaisesRegex(ValueError, 'No validation images.*separately reviewed clip'):
            studio.import_dataset(self.dataset / 'data.yaml', self.root / 'cache')
        self.assertTrue((self.dataset / 'train/images/frame.jpg').is_file())

    def test_train_only_addition_is_explicit_and_does_not_weaken_training(self):
        (self.dataset / 'valid/images/frame.jpg').unlink()
        for source in (self.dataset / 'data.yaml', self.archive()):
            imported=studio.import_dataset(source,self.root/'cache',require_validation=False)
            self.assertEqual(imported['images'],{'train':1})
            with self.assertRaisesRegex(ValueError,'No validation images|Missing val images'):
                train.inspect_dataset(imported['data'])
        # Allowing absent validation never skips label checks for validation
        # that is actually supplied with the addition.
        (self.dataset/'valid/images/frame.jpg').write_bytes(b'fixture')
        (self.dataset/'valid/labels/frame.txt').write_text('invalid label')
        with self.assertRaises(ValueError):
            studio.import_dataset(self.dataset,self.root/'cache',require_validation=False)

    def test_roboflow_repeated_identical_yaml_is_imported_once(self):
        archive_path = self.archive()
        original = (self.dataset / 'data.yaml').read_bytes()
        with warnings.catch_warnings():
            warnings.simplefilter('ignore', UserWarning)
            with zipfile.ZipFile(archive_path, 'a') as archive:
                archive.writestr('nested/data.yaml', original)
                archive.writestr('nested/data.yaml', original)
                archive.writestr('nested/train/', '')
                archive.writestr('nested/train/', '')
                archive.writestr('nested/TRAIN/LABELS/FRAME.TXT', (self.dataset / 'train/labels/frame.txt').read_bytes())
        result = studio.import_dataset(archive_path, self.root / 'cache')
        self.assertEqual(Path(result['data']).read_bytes(), original)
        self.assertEqual(result['images'], {'train': 1, 'val': 1})
        self.assertEqual(train.inspect_dataset(result['data'])[0]['names'], ['enemy', 'ally'])
        self.assertEqual(len(list(Path(result['data']).parent.rglob('*.yaml'))), 1)

    def test_conflicting_duplicate_yaml_reports_the_path_and_preserves_cache(self):
        archive_path = self.archive()
        original = (self.dataset / 'data.yaml').read_bytes()
        with warnings.catch_warnings():
            warnings.simplefilter('ignore', UserWarning)
            with zipfile.ZipFile(archive_path, 'a') as archive:
                archive.writestr('nested/data.yaml', original.replace(b'enemies', b'friends'))
        cache = self.root / 'cache';cache.mkdir()
        (cache / 'keep.txt').write_text('existing dataset')
        with self.assertRaisesRegex(ValueError, 'conflicting entries.*data.yaml'):
            studio.import_dataset(archive_path, cache)
        self.assertEqual([p.name for p in cache.iterdir()], ['keep.txt'])

    def test_file_directory_collision_is_not_a_harmless_duplicate(self):
        archive_path = self.archive()
        with zipfile.ZipFile(archive_path, 'a') as archive:
            archive.writestr('nested/data.yaml/', '')
        with self.assertRaisesRegex(ValueError, 'conflicting entries.*data.yaml'):
            studio.import_dataset(archive_path, self.root / 'cache')

    def test_duplicate_comparison_honors_cancellation(self):
        archive_path = self.archive()
        with zipfile.ZipFile(archive_path) as archive:
            entry = archive.getinfo('nested/data.yaml')
            with self.assertRaises(InterruptedError):
                studio.same_zip_contents(archive, entry, entry, lambda: True)

    def test_val_directory_and_empty_negative_labels_are_valid(self):
        (self.dataset / 'valid').rename(self.dataset / 'val')
        (self.dataset / 'train/labels/frame.txt').write_text('')
        self.assertEqual(studio.import_dataset(self.dataset, self.root / 'cache')['images']['val'], 1)

    def test_segmentation_nan_missing_labels_and_missing_validation_are_rejected(self):
        target = self.dataset / 'train/labels/frame.txt'
        for bad in ('0 .1 .1 .2 .2 .3 .3', '0 nan .5 .2 .2', '2 .5 .5 .2 .2'):
            target.write_text(bad)
            with self.assertRaises(ValueError):
                studio.import_dataset(self.dataset, self.root / 'cache')
        target.unlink()
        with self.assertRaises(ValueError):
            studio.import_dataset(self.dataset, self.root / 'cache')

    def test_cancel_cleans_only_its_temporary_import(self):
        cache = self.root / 'cache'
        cache.mkdir()
        (cache / 'keep.txt').write_text('existing user data')
        with self.assertRaises(InterruptedError):
            studio.import_dataset(self.archive(), cache, lambda: True)
        self.assertEqual([p.name for p in cache.iterdir()], ['keep.txt'])

    def test_zip_traversal_absolute_paths_symlinks_and_duplicates_are_rejected(self):
        for index, member in enumerate(('../escape.txt', '/absolute.txt', 'C:/escape.txt', 'folder/file.txt:stream')):
            path = self.root / f'unsafe{index}.zip'
            with zipfile.ZipFile(path, 'w') as archive:
                archive.writestr(member, 'bad')
            with self.assertRaises(ValueError):
                studio.import_dataset(path, self.root / 'cache')
        path = self.root / 'link.zip'
        with zipfile.ZipFile(path, 'w') as archive:
            link = zipfile.ZipInfo('link.txt');link.external_attr = 0o120777 << 16
            archive.writestr(link, '../escape.txt')
        with self.assertRaises(ValueError):
            studio.import_dataset(path, self.root / 'cache')
        path = self.root / 'duplicate.zip'
        with zipfile.ZipFile(path, 'w') as archive:
            archive.writestr('duplicate.txt', 'one');archive.writestr('DUPLICATE.txt', 'two')
        with self.assertRaises(ValueError):
            studio.import_dataset(path, self.root / 'cache')
        self.assertFalse((self.root / 'escape.txt').exists())

    def test_multiple_yamls_require_explicit_selection(self):
        (self.dataset / 'dataset.yaml').write_text('names: [enemy]')
        with self.assertRaises(ValueError):
            studio.import_dataset(self.dataset, self.root / 'cache')
        self.assertEqual(studio.import_dataset(self.dataset / 'data.yaml', self.root / 'cache')['classes'], ['enemy', 'ally'])

    def test_target_classes_require_explicit_valid_selection(self):
        for targets in ([], ['unknown']):
            with self.assertRaises(ValueError):
                train.prepare_dataset(self.dataset / 'data.yaml', self.root, targets)


if __name__ == '__main__':
    unittest.main()
