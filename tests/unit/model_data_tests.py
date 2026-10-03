"""History, split integrity and immutable refinement tests (disposable fixtures)."""
from pathlib import Path
import json
import os
import sys
import tempfile
import unittest

import cv2
import numpy as np
import yaml

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools/aim'))
import lineage
from windows_paths import short_path


class ModelDataTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.original = self.dataset('original', ['enemy', 'ally'], 10)
        self.extra = self.dataset('extra', ['friends', 'enemies'], 40)
        self.run = self.root / 'model-v1'
        self.checkpoint = self.run / 'training/weights/best.pt'
        self.checkpoint.parent.mkdir(parents=True)
        self.checkpoint.write_bytes(b'checkpoint fixture - never loaded')
        self.receipt = {'dataset': str(self.original), 'classes': ['enemy', 'ally'],
            'target_classes': ['enemy'], 'images': {'train': 2, 'val': 1}, 'model_name': 'bo2',
            'dataset_sources': [{'project': 'bo2-fixture', 'version': 7}]}
        lineage.write_json(self.run / 'training-receipt.json', self.receipt)

    def dataset(self, name, classes, value):
        root = self.root / name
        for split, count in [('train', 2), ('val', 1)]:
            (root / split / 'images').mkdir(parents=True)
            (root / split / 'labels').mkdir()
            for i in range(count):
                value += 1
                cv2.imwrite(str(root / split / 'images' / f'frame{i}.png'), np.full((12, 16, 3), value, np.uint8))
                (root / split / 'labels' / f'frame{i}.txt').write_text('0 .5 .5 .2 .3\n')
        data = root / 'data.yaml'
        data.write_text(yaml.safe_dump({'names': classes}))
        return data

    def request(self):
        return {'parent': lineage.inspect_model(self.checkpoint), 'sources': [
            {'data': str(self.original), 'role': 'original'}, {'data': str(self.extra), 'role': 'added'}]}

    def seal_parent(self):
        recorded = lineage.record_training_data(self.original, self.run, 'base.pt')
        self.receipt.update(model_data=recorded, checkpoint_hashes={'best.pt': lineage.digest(self.checkpoint)})
        lineage.write_json(self.run / 'training-receipt.json', self.receipt)

    def test_legacy_history_is_recovered_without_claiming_image_hashes(self):
        model = lineage.inspect_model(self.run)
        self.assertEqual(model['history'], 'legacy')
        self.assertEqual(model['images']['train'], 2)
        self.assertEqual(model['sources'][0]['version'], 7)
        # inspect_model returns canonical paths, including Windows 8.3 aliases.
        self.assertEqual(model['original']['data'], str(self.original.resolve(strict=True)))
        self.assertTrue(Path(model['original']['data']).samefile(self.original))
        self.assertFalse(model['inventory'])

    def test_unknown_checkpoint_and_missing_original_are_explicit(self):
        external = self.root / 'external.pt';external.write_bytes(b'unknown')
        model = lineage.inspect_model(external)
        self.assertEqual(model['history'], 'unknown')
        self.assertFalse(model['images'])
        self.assertIsNone(model['original'])
        self.original.unlink()
        model = lineage.inspect_model(self.checkpoint)
        self.assertEqual(model['history'], 'legacy')
        self.assertEqual(model['missing_data'], str(self.original))

    @unittest.skipUnless(os.name == 'nt', 'Windows 8.3 alias test')
    def test_model_history_accepts_aliases_without_losing_dataset_identity(self):
        alias = short_path(self.original)
        self.assertNotEqual(alias, self.original.resolve())
        self.receipt['dataset'] = str(alias)
        lineage.write_json(self.run / 'training-receipt.json', self.receipt)
        model = lineage.inspect_model(short_path(self.run))
        self.assertEqual(model['history'], 'legacy')
        self.assertEqual(model['original']['data'], str(self.original.resolve()))
        self.assertTrue(Path(model['original']['data']).samefile(self.original))
        self.assertEqual(model['images']['train'], 2)

    def test_combine_remaps_aliases_and_preserves_every_original_file(self):
        before = {str(p): lineage.digest(p) for p in self.root.rglob('*') if p.is_file()}
        result = lineage.prepare_combination(self.request(), self.root / 'cache')
        self.assertEqual(result['images'], {'train': 4, 'val': 2})
        self.assertEqual(result['classes'], ['enemy', 'ally'])
        records = lineage.read_inventory(Path(result['report']).parent / 'dataset-inventory.jsonl')
        self.assertTrue(all(r['labels'][0][0] == 1 for r in records if r['source'] == 1))
        self.assertEqual(before, {p: lineage.digest(p) for p in before})
        self.assertNotIn('test', lineage.inspect_dataset(result['data'])[0])

    def test_reimported_images_are_deduplicated(self):
        request = self.request();request['sources'][1]['data'] = str(self.original)
        result = lineage.prepare_combination(request, self.root / 'cache')
        self.assertEqual(result['duplicates_removed'], 3)
        self.assertEqual(result['images'], {'train': 2, 'val': 1})

    def test_train_only_addition_keeps_parent_validation_held_out(self):
        (self.extra.parent/'val/images/frame0.png').unlink()
        self.seal_parent()
        result=lineage.prepare_combination(self.request(),self.root/'cache')
        self.assertEqual(result['images'],{'train':4,'val':1})
        records=lineage.read_inventory(Path(result['report']).parent/'dataset-inventory.jsonl')
        self.assertTrue(all(r['split']=='train' for r in records if r['source']==1))
        original_validation=lineage.inventory_dataset(self.original)[-1]
        self.assertEqual([r['pixels_sha256'] for r in records if r['split']=='val'],[original_validation['pixels_sha256']])
        run=self.root/'next-run';run.mkdir()
        lineage.record_training_data(result['data'],run,self.checkpoint,result['report'])
        with self.assertRaisesRegex(ValueError,'No validation images'):
            lineage.prepare_combination({'sources':[{'data':str(self.extra),'role':'added'}]},self.root/'new-cache')

    def test_training_receipt_keeps_reviewed_source_frame_after_hashed_rename(self):
        image = self.extra.parent / 'train/images/frame0.png'
        label = self.extra.parent / 'train/labels/frame0.txt'
        image.rename(image.with_name('match27_frame8.rf.abc.png'))
        label.rename(label.with_name('match27_frame8.rf.abc.txt'))
        self.seal_parent()
        result = lineage.prepare_combination(self.request(), self.root / 'cache')
        next_run = self.root / 'model-v2'
        next_run.mkdir()
        lineage.record_training_data(result['data'], next_run, self.checkpoint, result['report'])
        current = lineage.read_inventory(next_run / 'dataset-inventory.jsonl')
        exposure = lineage.read_inventory(next_run / 'training-exposure.jsonl')
        matching = [r for r in current if r.get('roboflow_frame') == 'match27_frame8']
        self.assertEqual(len(matching), 1)
        self.assertNotIn('.rf.', Path(matching[0]['path']).name)
        self.assertEqual(matching[0]['source'], 1)
        self.assertTrue(any(r.get('roboflow_frame') == 'match27_frame8' for r in exposure))

    def test_cross_split_duplicates_are_excluded_even_when_labels_conflict(self):
        target = self.extra.parent / 'val/images/frame0.png'
        target.write_bytes((self.original.parent / 'train/images/frame0.png').read_bytes())
        result = lineage.prepare_combination(self.request(), self.root / 'cache')
        self.assertEqual(result['overlap_removed'], 2)
        self.assertEqual(result['images'], {'train': 3, 'val': 1})

    def test_conflicting_annotations_fail_before_publishing(self):
        target = self.extra.parent / 'train/images/frame0.png'
        target.write_bytes((self.original.parent / 'train/images/frame0.png').read_bytes())
        with self.assertRaisesRegex(ValueError, 'conflicting labels'):
            lineage.prepare_combination(self.request(), self.root / 'cache')
        self.assertFalse((self.root / 'cache').exists())

    def test_added_classes_are_listed_without_reordering_existing_ids(self):
        self.extra.write_text('names: [weapon, enemy]\n')
        result = lineage.prepare_combination(self.request(), self.root / 'cache')
        self.assertEqual(result['classes'], ['enemy', 'ally', 'weapon'])
        self.assertEqual(result['new_classes'], ['weapon'])

    def test_unchanged_original_and_parent_checkpoint_are_required(self):
        self.seal_parent()
        request = self.request()
        label = self.original.parent / 'train/labels/frame0.txt'
        label.write_text('0 .5 .5 .3 .3\n')
        with self.assertRaisesRegex(ValueError, 'original dataset differs'):
            lineage.prepare_combination(request, self.root / 'cache')
        self.checkpoint.write_bytes(b'changed')
        with self.assertRaisesRegex(ValueError, 'checkpoint changed'):
            lineage.prepare_combination(request, self.root / 'cache')
        self.assertEqual(lineage.inspect_model(self.checkpoint)['history'], 'unknown')

    def test_relocated_original_is_verified_by_content_not_location(self):
        self.seal_parent()
        request = self.request()
        moved = self.root / 'relocated';self.original.parent.rename(moved)
        request['sources'][0]['data'] = str(moved / 'data.yaml')
        result = lineage.prepare_combination(request, self.root / 'cache')
        self.assertEqual(result['images']['train'], 4)

    def test_new_version_records_parent_sources_and_checkpoint_identity(self):
        self.seal_parent()
        result = lineage.prepare_combination(self.request(), self.root / 'cache')
        next_run = self.root / 'model-v2';next_run.mkdir()
        recorded = lineage.record_training_data(result['data'], next_run, self.checkpoint, result['report'])
        self.assertEqual(recorded['version'], 2)
        self.assertEqual(recorded['parent']['sha256'], lineage.digest(self.checkpoint))
        self.assertEqual(len(recorded['sources']), 2)
        self.assertEqual(len(recorded['ancestors']), 1)
        self.assertTrue((next_run / 'dataset-inventory.jsonl').is_file())
        checkpoint = next_run / 'training/weights/best.pt';checkpoint.parent.mkdir(parents=True);checkpoint.write_bytes(b'new model')
        lineage.write_json(next_run / 'training-receipt.json', dict(self.receipt, dataset=result['data'],
            model_data=recorded, images=result['images'], checkpoint_hashes={'best.pt': lineage.digest(checkpoint)}))
        model = lineage.inspect_model(checkpoint)
        self.assertEqual(model['history'], 'verified')
        self.assertEqual(model['version'], 2)
        self.assertEqual(model['images']['train'], 4)
        self.assertEqual(len(model['ancestors']), 1)

    def test_post_review_edits_and_wrong_checkpoint_block_training(self):
        result = lineage.prepare_combination(self.request(), self.root / 'cache')
        output = self.root / 'next';output.mkdir()
        with self.assertRaisesRegex(ValueError, 'reviewed parent'):
            lineage.record_training_data(result['data'], output, self.original, result['report'])
        label = next((Path(result['data']).parent / 'train/labels').glob('*.txt'))
        label.write_text('0 .2 .3 .1 .2\n')
        with self.assertRaisesRegex(ValueError, 'changed after review'):
            lineage.record_training_data(result['data'], output, self.checkpoint, result['report'])

    def test_cancellation_and_missing_original_do_not_publish(self):
        with self.assertRaises(InterruptedError):
            lineage.prepare_combination(self.request(), self.root / 'cache', lambda: True)
        request = self.request();request['sources'] = request['sources'][1:]
        with self.assertRaisesRegex(ValueError, 'original training data'):
            lineage.prepare_combination(request, self.root / 'cache')
        self.assertFalse((self.root / 'cache').exists())

    def test_earlier_training_images_cannot_return_as_new_validation_data(self):
        self.seal_parent()
        # v2 drops this formerly learned image because an addition places it in
        # validation. v3 must still remember its exposure in the grandparent.
        old_pixels = (self.original.parent / 'train/images/frame0.png').read_bytes()
        (self.extra.parent / 'val/images/frame0.png').write_bytes(old_pixels)
        combined = lineage.prepare_combination(self.request(), self.root / 'cache')
        run = self.root / 'v2';run.mkdir()
        recorded = lineage.record_training_data(combined['data'], run, self.checkpoint, combined['report'])
        checkpoint = run / 'training/weights/best.pt';checkpoint.parent.mkdir(parents=True);checkpoint.write_bytes(b'v2')
        lineage.write_json(run / 'training-receipt.json', dict(self.receipt, dataset=combined['data'],
            model_data=recorded, images=combined['images'], checkpoint_hashes={'best.pt': lineage.digest(checkpoint)}))
        later = self.dataset('third', ['enemy', 'ally'], 80)
        (later.parent / 'val/images/frame0.png').write_bytes(old_pixels)
        final = lineage.prepare_combination({'parent': lineage.inspect_model(run), 'sources': [
            {'data': combined['data'], 'role': 'original'}, {'data': str(later), 'role': 'added'}]}, self.root / 'cache')
        self.assertEqual(final['overlap_removed'], 1)
        self.assertEqual(final['images']['val'], 1)

    def test_cancel_during_copy_cleans_staging_and_preserves_other_cache_entries(self):
        cache = self.root / 'cache';cache.mkdir();(cache / 'keep.txt').write_text('keep')
        def cancelled():
            return any(p.is_file() for folder in cache.glob('.combine-*') for p in folder.rglob('*.png'))
        with self.assertRaises(InterruptedError):
            lineage.prepare_combination(self.request(), cache, cancelled)
        self.assertEqual([p.name for p in cache.iterdir()], ['keep.txt'])

    def test_class_metadata_changes_cannot_bypass_image_inventory_checks(self):
        self.seal_parent()
        request = self.request()
        self.original.write_text('names: [ally, enemy]\n')
        with self.assertRaisesRegex(ValueError, 'class names or ID order'):
            lineage.prepare_combination(request, self.root / 'cache')
        self.original.write_text('names: [enemy, ally]\n')
        prepared = lineage.prepare_combination(self.request(), self.root / 'cache')
        Path(prepared['data']).write_text('names: [enemy, ally, new-class]\n')
        with self.assertRaisesRegex(ValueError, 'classes changed after review'):
            lineage.record_training_data(prepared['data'], self.root, self.checkpoint, prepared['report'])


if __name__ == '__main__':
    unittest.main()
