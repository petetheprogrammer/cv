"""Detection preset availability and export contract tests."""
import json
from pathlib import Path
import sys
import tempfile
import unittest

import onnx
from onnx import helper, TensorProto

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/aim'))
from model_formats import validate_export


class FormatTests(unittest.TestCase):
    def test_all_catalog_weights_exist_in_installed_ultralytics_asset_registry(self):
        from ultralytics.utils.downloads import GITHUB_ASSETS_NAMES
        families = json.loads((ROOT / 'tools/aim/models.json').read_text())['families']
        weights = [v['weights'] for f in families for v in f['variants']]
        self.assertEqual(len(weights), 31)
        self.assertEqual(len(set(weights)), 31)
        self.assertTrue(set(weights) <= GITHUB_ASSETS_NAMES)
        self.assertEqual({f['id'] for f in families}, {'v5u', 'v8', 'v9', 'v10', '11', '12'})

    def export(self, root, shape, input_shape=(1, 3, 320, 320)):
        incoming = helper.make_tensor_value_info('images', TensorProto.FLOAT, input_shape)
        outgoing = helper.make_tensor_value_info('output0', TensorProto.FLOAT, shape)
        model = helper.make_model(helper.make_graph([], 'interface fixture', [incoming], [outgoing],
            [helper.make_tensor('output0', TensorProto.FLOAT, shape, [0.] * __import__('math').prod(shape))]))
        path = root / 'fixture.onnx';onnx.save(model, path);return path

    def test_explicit_raw_and_end2end_shapes(self):
        with tempfile.TemporaryDirectory() as root:
            path = self.export(Path(root), (1, 6, 2100))
            self.assertEqual(validate_export(path, 'yolov8', 2, 320), [1, 6, 2100])
            with self.assertRaises(ValueError):validate_export(path, 'yolo-end2end', 2, 320)
            path = self.export(Path(root), (1, 300, 6))
            self.assertEqual(validate_export(path, 'yolo-end2end', 2, 320), [1, 300, 6])
            with self.assertRaises(ValueError):validate_export(path, 'yolov8', 2, 320)
            with self.assertRaises(ValueError):validate_export(path, 'unknown', 2, 320)

    def test_wrong_classes_and_input_resolution_fail_before_publication(self):
        with tempfile.TemporaryDirectory() as root:
            path = self.export(Path(root), (1, 7, 2100))
            with self.assertRaises(ValueError):validate_export(path, 'yolov8', 2, 320)
            with self.assertRaises(ValueError):validate_export(path, 'yolov8', 3, 640)


if __name__ == '__main__':
    unittest.main()
