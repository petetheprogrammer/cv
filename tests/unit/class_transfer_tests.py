"""Schema changes must not reinterpret an old class channel as a new class."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'tools/aim'))
from class_transfer import validate_class_transfer, load_features_with_fresh_classes


class SchemaTests(unittest.TestCase):
    def test_same_size_class_change_remains_blocked_by_default(self):
        with self.assertRaisesRegex(ValueError, 'class order'):
            validate_class_transfer(['enemy_nameplate', 'enemy'], ['ally', 'enemy'], False, True, None)

    def test_explicit_reviewed_class_change_is_allowed(self):
        validate_class_transfer(['enemy_nameplate', 'enemy'], ['ally', 'enemy'], True, True, 'reset-classifier')

    def test_reset_cannot_bypass_review_or_disappear_from_command(self):
        for reset, parent, policy in [(True,False,'reset-classifier'),(True,True,None),(False,True,'reset-classifier')]:
            with self.subTest(reset=reset,parent=parent,policy=policy), self.assertRaises(ValueError):
                validate_class_transfer(['enemy_nameplate','enemy'],['ally','enemy'],reset,parent,policy)

    def test_unchanged_schema_keeps_normal_training(self):
        validate_class_transfer(['ally','enemy'],['ally','enemy'],False,True,None)
        with self.assertRaisesRegex(ValueError,'unchanged'):
            validate_class_transfer(['ally','enemy'],['ally','enemy'],True,True,'reset-classifier')


class WeightTests(unittest.TestCase):
    def test_yolo11_keeps_features_and_boxes_but_not_old_class_outputs(self):
        import torch
        from ultralytics.nn.tasks import DetectionModel
        torch.set_num_threads(2)
        torch.manual_seed(17)
        parent=DetectionModel('yolo11n.yaml',nc=2,verbose=False)
        # Make both weights and priors distinguishable from fresh initialization.
        with torch.no_grad():
            for scale in parent.model[-1].cv3:
                scale[-1].weight.fill_(.25)
                scale[-1].bias.fill_(3.)
        torch.manual_seed(23)
        child=DetectionModel('yolo11n.yaml',nc=2,verbose=False)
        before={k:v.clone() for k,v in child.state_dict().items()}
        reset=load_features_with_fresh_classes(child,parent)
        self.assertEqual(len(reset),6)
        for key,value in child.state_dict().items():
            expected=before[key] if key in reset else parent.state_dict()[key]
            self.assertTrue(torch.equal(value,expected),key)
        for key in reset:
            self.assertFalse(torch.equal(child.state_dict()[key],parent.state_dict()[key]),key)
        child.eval()
        with torch.no_grad():
            predictions=child(torch.zeros(1,3,64,64))[0]
        self.assertEqual(predictions.shape[1],6)
        self.assertTrue(torch.isfinite(predictions).all())


if __name__=='__main__':unittest.main()
