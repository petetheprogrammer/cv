"""Deterministic team metrics and dataset guards; no model or GPU is loaded."""
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'tools/aim'))
from compare_team_models import (atomic_json, audit_test_images, canonical_names,
                                check_cancel, exposure_keys, match_predictions,
                                parse_labels, prediction_canvas, prediction_names, read_contract)


class MatchingTests(unittest.TestCase):
    def test_rectangular_source_and_square_inference_have_consistent_normalized_truth(self):
        text = '1 .25 .5 .2 .4\n0 .75 .5 .1 .2'
        source, _ = parse_labels(text, ['ally', 'enemy'], 1920, 1080)
        canvas, _ = parse_labels(text, ['ally', 'enemy'], 640, 640)
        self.assertEqual(source[0], ('enemy', (288., 324., 672., 756.)))
        self.assertEqual(canvas[0], ('enemy', (96., 192., 224., 448.)))
        rows = [[*canvas[0][1], .9, 1], [*canvas[1][1], .8, 1]]
        result = match_predictions(rows, canvas, ['ally', 'enemy'])
        self.assertEqual(result['unique_enemies_found'], 1)
        self.assertEqual(result['unique_allies_called_enemy'], 1)

    def test_reversed_model_ids_do_not_reverse_enemy_and_ally_metrics(self):
        truth, _ = parse_labels('0 .25 .5 .2 .4\n1 .75 .5 .1 .2', ['enemy', 'ally'], 100, 100)
        rows = [[*truth[0][1], .9, 0], [*truth[1][1], .9, 1]]
        result = match_predictions(rows, truth, {0: 'Enemy', 1: 'Teammate'})
        self.assertEqual(result['unique_enemies_found'], 1)
        self.assertEqual(result['unique_allies_called_enemy'], 0)
        self.assertEqual(result['enemy_predictions'], 1)
        self.assertEqual(result['ally_predictions'], 1)

    def test_duplicate_predictions_cannot_inflate_recall_or_unique_allies(self):
        truth = [('enemy', (10, 10, 30, 30)), ('ally', (50, 50, 70, 70))]
        rows = [[10, 10, 30, 30, .9, 1], [10, 10, 30, 30, .8, 1],
                [50, 50, 70, 70, .9, 1], [50, 50, 70, 70, .7, 1],
                [80, 80, 90, 90, .9, 1]]
        result = match_predictions(rows, truth, ['ally', 'enemy'])
        self.assertEqual(result['unique_enemies_found'], 1)
        self.assertEqual(result['unique_allies_called_enemy'], 1)
        self.assertEqual(result['duplicate_predictions'], 2)
        self.assertEqual(result['unmatched'], 1)
        self.assertEqual(result['false_positive_enemy_predictions'], 4)
        self.assertEqual(result['enemy_predictions'], 5)

    def test_confidence_and_iou_thresholds_apply_to_enemy_predictions(self):
        truth = [('enemy', (10, 10, 30, 30))]
        rows = [[10, 10, 30, 30, .28, 1], [29, 29, 35, 35, .8, 1]]
        result = match_predictions(rows, truth, ['ally', 'enemy'], confidence=.29)
        self.assertEqual(result['enemy_predictions'], 1)
        self.assertEqual(result['unique_enemies_found'], 0)
        self.assertEqual(result['unmatched'], 1)

    def test_legacy_target_class_requires_explicit_exact_mapping_and_ignores_pickups(self):
        truth = [('enemy', (10, 10, 30, 30)), ('ally', (50, 50, 70, 70))]
        rows = [[10, 10, 30, 30, .9, 0], [50, 50, 70, 70, .9, 0],
                [10, 10, 30, 30, .8, 1], [50, 50, 70, 70, .8, 2]]
        names = ['Hero', 'Mega', 'Pack']
        with self.assertRaises(ValueError):
            match_predictions(rows, truth, names)
        with self.assertRaisesRegex(ValueError, 'absent'):
            prediction_names(names, 'hero')
        actual = match_predictions(rows, truth, names, target_class='Hero')
        self.assertEqual(actual['enemy_predictions'], 2)
        self.assertEqual(actual['unique_enemies_found'], 1)
        self.assertEqual(actual['unique_allies_called_enemy'], 1)
        self.assertEqual(actual['false_positive_enemy_predictions'], 1)
        self.assertEqual(actual['ally_predictions'], 0)
        self.assertEqual(actual['ignored_predictions'], 2)

    def test_target_only_baseline_uses_the_identical_matcher_and_thresholds(self):
        truth = [('enemy', (10, 10, 30, 30)), ('ally', (50, 50, 70, 70))]
        rows = [[10, 10, 30, 30, .9, 0], [10, 10, 30, 30, .8, 0],
                [50, 50, 70, 70, .9, 0], [10, 10, 30, 30, .28, 0],
                [29, 29, 35, 35, .8, 0]]
        legacy = match_predictions(rows, truth, ['Hero', 'Mega', 'Pack'], target_class='Hero')
        team = match_predictions(rows, truth, ['enemy', 'ally'])
        self.assertEqual(legacy, team)

    def test_letterbox_canvas_preserves_original_coordinates_while_stretch_is_square(self):
        import cv2
        import numpy as np
        frame = np.zeros((108, 192, 3), np.uint8)
        original = prediction_canvas(frame, {'preprocessing': 'letterbox', 'input_size': 640}, cv2)
        stretched = prediction_canvas(frame, {'preprocessing': 'stretch', 'input_size': 640}, cv2)
        self.assertIs(original, frame)
        self.assertEqual(stretched.shape, (640, 640, 3))
        for canvas in (original, stretched):
            truth, _ = parse_labels('1 .5 .5 .2 .2', ['ally', 'enemy'], canvas.shape[1], canvas.shape[0])
            counts = match_predictions([[*truth[0][1], .9, 0]], truth, ['Hero', 'Mega', 'Pack'], target_class='Hero')
            self.assertEqual(counts['unique_enemies_found'], 1)

    def test_duplicate_labels_removed_but_conflicting_teams_rejected(self):
        labels, duplicates = parse_labels('0 .5 .5 .2 .2\n0 .5 .5 .2 .2', ['ally', 'enemy'], 640, 640)
        self.assertEqual(len(labels), 1)
        self.assertEqual(duplicates, 1)
        with self.assertRaisesRegex(ValueError, 'Conflicting'):
            parse_labels('0 .5 .5 .2 .2\n1 .5 .5 .2 .2', ['ally', 'enemy'], 640, 640)

    def test_unknown_classes_or_malformed_rows_never_become_team_hits(self):
        for names in (['hero', 'enemy'], ['enemy', 'enemy_nameplate'], ['ally', 'enemy', 'body'], {1: 'ally', 2: 'enemy'}):
            with self.subTest(names=names), self.assertRaises(ValueError):
                canonical_names(names)
        for text in ('1 .5 .5 1 1 nan', 'nan .5 .5 .2 .2', '2 .5 .5 .2 .2',
                     '0 .5 .5 -.2 .2', '0 .01 .5 .5 .5', '.5 .5 .5 .2 .2'):
            with self.subTest(text=text), self.assertRaises(ValueError):
                parse_labels(text, ['ally', 'enemy'], 640, 640)
        for row in ([1, 1, 2, 2, .9, 2], [1, 1, 2, 2, float('nan'), 1], [2, 2, 1, 1, .9, 1]):
            with self.subTest(row=row), self.assertRaises(ValueError):
                match_predictions([row], [], ['ally', 'enemy'])


class GuardTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def test_receipt_and_exposure_hashes_protect_checkpoint_contract(self):
        checkpoint = self.root/'training/weights/best.pt'
        checkpoint.parent.mkdir(parents=True)
        checkpoint.write_bytes(b'test checkpoint')
        exposure = self.root/'training-exposure.jsonl'
        exposure.write_text('')
        receipt = {'checkpoint_hashes': {'best.pt': hashlib.sha256(checkpoint.read_bytes()).hexdigest()},
                   'classes': ['ally', 'enemy'], 'model_name': 'test', 'input_size': 640,
                   'preprocessing': 'stretch', 'target_classes': ['enemy'], 'model_sha256': 'test-onnx',
                   'model_data': {'exposure_sha256': hashlib.sha256(b'').hexdigest()}}
        manifest = {'schema': 'apollo.aim-model/1', 'classes': ['ally', 'enemy'],
                    'input_size': 640, 'preprocessing': 'stretch', 'target_classes': ['enemy'], 'sha256': 'test-onnx'}
        atomic_json(self.root/'training-receipt.json', receipt)
        atomic_json(self.root/'test.json', manifest)
        self.assertEqual(read_contract(checkpoint)['classes'], ['ally', 'enemy'])
        exposure.write_text('changed')
        with self.assertRaisesRegex(ValueError, 'exposure inventory'):
            read_contract(checkpoint)
        exposure.write_text('')
        manifest['preprocessing'] = 'letterbox'
        atomic_json(self.root/'test.json', manifest)
        with self.assertRaisesRegex(ValueError, 'stretch preprocessing'):
            read_contract(checkpoint)
        checkpoint.write_bytes(b'different checkpoint')
        with self.assertRaisesRegex(ValueError, 'training receipt'):
            read_contract(checkpoint)

    def test_legacy_receipt_requires_target_and_letterbox_opt_ins_and_exact_binding(self):
        checkpoint = self.root/'training/weights/best.pt'
        checkpoint.parent.mkdir(parents=True)
        checkpoint.write_bytes(b'legacy checkpoint')
        (self.root/'training-exposure.jsonl').write_text('')
        receipt = {'checkpoint_hashes': {'best.pt': hashlib.sha256(checkpoint.read_bytes()).hexdigest()},
                   'classes': ['Hero', 'Mega', 'Pack'], 'model_name': 'legacy', 'input_size': 640,
                   'preprocessing': 'letterbox', 'target_classes': ['Hero'], 'model_sha256': 'legacy-onnx',
                   'model_data': {'exposure_sha256': hashlib.sha256(b'').hexdigest()}}
        manifest = {'schema': 'apollo.aim-model/1', 'classes': ['Hero', 'Mega', 'Pack'],
                    'input_size': 640, 'preprocessing': 'letterbox', 'target_classes': ['Hero'], 'sha256': 'legacy-onnx'}
        atomic_json(self.root/'training-receipt.json', receipt)
        atomic_json(self.root/'legacy.json', manifest)
        with self.assertRaises(ValueError):
            read_contract(checkpoint)
        with self.assertRaisesRegex(ValueError, 'stretch preprocessing'):
            read_contract(checkpoint, baseline_target_class='Hero')
        contract = read_contract(checkpoint, baseline_target_class='Hero', allow_letterbox=True)
        self.assertEqual(contract['classes'], ['Hero', 'Mega', 'Pack'])
        self.assertFalse(contract['team_classification_supported'])
        self.assertEqual(contract['target_mapping'], {'Hero': 'enemy_target_attempt', 'Mega': 'ignored', 'Pack': 'ignored'})
        self.assertEqual(contract['preprocessing'], 'letterbox')
        with self.assertRaisesRegex(ValueError, 'sole target'):
            read_contract(checkpoint, baseline_target_class='Mega', allow_letterbox=True)
        manifest['classes'] = ['Mega', 'Hero', 'Pack']
        atomic_json(self.root/'legacy.json', manifest)
        with self.assertRaisesRegex(ValueError, 'disagree'):
            read_contract(checkpoint, baseline_target_class='Hero', allow_letterbox=True)

    def test_verified_team_letterbox_is_allowed_only_with_opt_in(self):
        checkpoint = self.root/'training/weights/best.pt'
        checkpoint.parent.mkdir(parents=True)
        checkpoint.write_bytes(b'team checkpoint')
        (self.root/'training-exposure.jsonl').write_text('')
        receipt = {'checkpoint_hashes': {'best.pt': hashlib.sha256(checkpoint.read_bytes()).hexdigest()},
                   'classes': ['ally', 'enemy'], 'model_name': 'team', 'input_size': 640,
                   'preprocessing': 'letterbox', 'target_classes': ['enemy'], 'model_sha256': 'team-onnx',
                   'model_data': {'exposure_sha256': hashlib.sha256(b'').hexdigest()}}
        manifest = {'schema': 'apollo.aim-model/1', 'classes': ['ally', 'enemy'],
                    'input_size': 640, 'preprocessing': 'letterbox', 'target_classes': ['enemy'], 'sha256': 'team-onnx'}
        atomic_json(self.root/'training-receipt.json', receipt)
        atomic_json(self.root/'team.json', manifest)
        with self.assertRaisesRegex(ValueError, 'stretch preprocessing'):
            read_contract(checkpoint)
        self.assertEqual(read_contract(checkpoint, allow_letterbox=True)['classes'], ['ally', 'enemy'])
        manifest['preprocessing'] = 'stretch'
        atomic_json(self.root/'team.json', manifest)
        with self.assertRaises(ValueError):
            read_contract(checkpoint, allow_letterbox=True)

    def test_exposure_protects_train_and_validation_but_not_prior_test(self):
        path = self.root/'exposure.jsonl'
        records = [{'split': split, 'sha256': split+'-hash', 'pixels_sha256': split+'-pixels',
                    'roboflow_frame': split+'-frame'} for split in ('train', 'val', 'test')]
        path.write_text('\n'.join(json.dumps(record) for record in records))
        keys = exposure_keys([{'exposure': str(path)}])
        self.assertEqual(keys['sha256'], {'train-hash', 'val-hash'})
        self.assertEqual(keys['roboflow_frame'], {'train-frame', 'val-frame'})

    def test_cancel_checked_and_atomic_report_replaces_whole_document(self):
        path = self.root/'result.json'
        atomic_json(path, {'state': 'preparing'})
        atomic_json(path, {'state': 'complete', 'images': 3})
        self.assertEqual(json.loads(path.read_text()), {'state': 'complete', 'images': 3})
        self.assertFalse(list(self.root.glob('*.tmp')))
        check_cancel(self.root/'cancel')
        (self.root/'cancel').touch()
        with self.assertRaises(InterruptedError):
            check_cancel(self.root/'cancel')

    def test_test_audit_separates_bad_labels_duplicates_and_training_overlap(self):
        import cv2
        import numpy as np
        images = self.root/'test/images'
        labels = self.root/'test/labels'
        images.mkdir(parents=True)
        labels.mkdir()
        for index, name in enumerate(('good', 'bad', 'used', 'copy')):
            pixels = np.full((24, 40, 3), 10 if name == 'copy' else 10+index, np.uint8)
            cv2.imwrite(str(images/(name+'.png')), pixels)
            text = '0 .25 .5 .2 .4\n1 .75 .5 .2 .4' if name != 'bad' else '0 broken'
            (labels/(name+'.txt')).write_text(text)
        data = self.root/'data.yaml'
        data.write_text('names: [ally, enemy]\ntest: test/images\n')
        protected = {'sha256': {hashlib.sha256((images/'used.png').read_bytes()).hexdigest()},
                     'pixels_sha256': set(), 'roboflow_frame': set()}
        names, valid, totals, audit = audit_test_images(data, protected, cv2, np, None, lambda *_args, **_kwargs: None)
        self.assertEqual(names, ['ally', 'enemy'])
        self.assertEqual(len(valid), 1)
        self.assertEqual(dict(totals), {'ally': 1, 'enemy': 1})
        self.assertEqual(audit['source_images'], 4)
        self.assertEqual({entry['kind'] for entry in audit['exclusions']},
                         {'invalid_image_or_labels', 'training_overlap', 'duplicate_test_image'})
        data.write_text('names: [ally, enemy]\ntrain: test/images\ntest: test/images\n')
        with self.assertRaisesRegex(ValueError, 'cannot be the training'):
            audit_test_images(data, protected, cv2, np, None, lambda *_args, **_kwargs: None)


if __name__ == '__main__':
    unittest.main()
