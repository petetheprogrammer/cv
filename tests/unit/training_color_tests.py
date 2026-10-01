"""Color preset reaches YOLO training and the receipt without changing defaults.

The fake YOLO writes tiny local test artifacts; no GPU, model download, or actual
training is used. Defaults are deliberately different from today's Ultralytics
defaults to check that receipts report resolved values rather than assumptions.
"""
from contextlib import redirect_stdout
import hashlib
import io
import json
import os
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools/aim'))
import train


class ColorTrainingTests(unittest.TestCase):
    def run_training(self, preserve=False, mosaic=.35, inspect_only=False):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            data = root / 'data.yaml'
            data.write_text('names: [ally, enemy]\n', encoding='utf-8')
            weights = root / 'parent.pt'
            weights.write_bytes(b'test parent checkpoint')
            output = root / 'run'
            calls = []
            defaults = {'hsv_h': .027, 'hsv_s': .6, 'hsv_v': .3, 'bgr': .1,
                        'degrees': 0., 'translate': .1, 'scale': .5,
                        'shear': 0., 'perspective': 0., 'flipud': 0.,
                        'fliplr': .5, 'mosaic': 1., 'close_mosaic': 10,
                        'mixup': 0., 'cutmix': 0., 'copy_paste': 0.,
                        'copy_paste_mode': 'flip'}

            class FakeYOLO:
                def __init__(self, _weights):
                    self.names = {0: 'ally', 1: 'enemy'}
                    self.model = SimpleNamespace(yaml={'yaml_file': 'test-model.yaml'})

                def add_callback(self, *_):
                    pass

                def train(self, **options):
                    calls.append(options)
                    self.trainer = SimpleNamespace(args=SimpleNamespace(**{**defaults, **options}))
                    checkpoint = output / 'training/weights/best.pt'
                    checkpoint.parent.mkdir(parents=True)
                    checkpoint.write_bytes(b'test result checkpoint')

                def val(self, **_):
                    return SimpleNamespace(results_dict={'test_metric': .5})

                def export(self, **_):
                    onnx = output / 'training/weights/best.onnx'
                    onnx.write_bytes(b'test ONNX artifact, never used for inference')
                    return str(onnx)

            argv = ['train.py', '--data', str(data), '--output', str(output),
                    '--target-class', 'enemy', '--weights', str(weights),
                    '--model-name', 'team-test', '--mosaic', str(mosaic)]
            if preserve:
                argv.append('--preserve-team-colors')
            if inspect_only:
                argv.append('--inspect-only')
            fake_torch = SimpleNamespace(__version__='test', cuda=SimpleNamespace(
                is_available=lambda: True, get_device_name=lambda _: 'test GPU'))
            fake_ultralytics = SimpleNamespace(__version__='test', YOLO=FakeYOLO,
                                              settings=SimpleNamespace(update=lambda _: None))
            fake_lineage = SimpleNamespace(
                record_training_data=lambda *_: {'parent': {'manifest': 'test'}, 'version': 4},
                digest=lambda path: hashlib.sha256(Path(path).read_bytes()).hexdigest())
            fake_formats = SimpleNamespace(output_contract=lambda _: 'yolov8',
                                           validate_export=lambda *_: [1, 6, 8400])
            with patch.object(sys, 'argv', argv), patch.object(sys, 'excepthook'), \
                 patch.dict(os.environ, {'YOLO_CONFIG_DIR': str(root / 'settings')}), \
                 patch.dict(sys.modules, {'torch': fake_torch, 'ultralytics': fake_ultralytics,
                                          'lineage': fake_lineage, 'model_formats': fake_formats}), \
                 patch.object(train, 'prepare_dataset', return_value=(data, ['ally', 'enemy'],
                              {'train': 10, 'val': 3, 'test': 2})), redirect_stdout(io.StringIO()):
                train.main()
            inspection = json.loads((output / 'dataset-inspection.json').read_text())
            receipt = None if inspect_only else json.loads((output / 'training-receipt.json').read_text())
            return calls, inspection, receipt, defaults

    def test_default_does_not_override_library_color_settings(self):
        calls, inspection, receipt, defaults = self.run_training()
        self.assertEqual(len(calls), 1)
        for key in ('hsv_h', 'hsv_s', 'hsv_v', 'bgr'):
            self.assertNotIn(key, calls[0])
            self.assertEqual(receipt['augmentation_settings'][key], defaults[key])
        self.assertFalse(receipt['preserve_team_colors'])
        self.assertEqual(receipt['color_augmentation_overrides'], {})
        self.assertEqual(receipt['augmentation_settings'], inspection['augmentation_settings'])

    def test_color_preset_is_passed_and_receipt_matches_resolved_training(self):
        calls, inspection, receipt, _ = self.run_training(preserve=True)
        expected = {'hsv_h': 0., 'hsv_s': .2, 'hsv_v': .2, 'bgr': 0.}
        self.assertTrue(receipt['preserve_team_colors'])
        self.assertEqual(receipt['color_augmentation_overrides'], expected)
        for key, value in expected.items():
            self.assertEqual(calls[0][key], value)
            self.assertEqual(receipt['augmentation_settings'][key], value)
        self.assertEqual(receipt['augmentation_settings'], inspection['augmentation_settings'])
        self.assertEqual(receipt['target_classes'], ['enemy'])
        self.assertEqual(receipt['classes'], ['ally', 'enemy'])

    def test_mosaic_remains_caller_controlled_with_color_preset(self):
        for mosaic in (0., .7, 1.):
            with self.subTest(mosaic=mosaic):
                calls, _, receipt, _ = self.run_training(preserve=True, mosaic=mosaic)
                self.assertEqual(calls[0]['mosaic'], mosaic)
                self.assertEqual(receipt['mosaic'], mosaic)
                self.assertEqual(receipt['augmentation_settings']['mosaic'], mosaic)
                self.assertEqual(receipt['augmentation_settings']['close_mosaic'], 10)

    def test_inspect_only_records_requested_preset_without_claiming_actual_training(self):
        calls, inspection, receipt, _ = self.run_training(preserve=True, inspect_only=True)
        self.assertFalse(calls)
        self.assertIsNone(receipt)
        self.assertTrue(inspection['preserve_team_colors'])
        self.assertEqual(inspection['color_augmentation_overrides']['hsv_h'], 0.)
        self.assertNotIn('augmentation_settings', inspection)


if __name__ == '__main__':
    unittest.main()
