"""Synthetic dataset integrity checks, never used as training images."""
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
import cv2
import numpy as np
import yaml
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/aim"))
import merge_datasets as merge


class DatasetTests(unittest.TestCase):
    def image(self, root, split, name, value, label="0 .5 .5 .25 .25\n"):
        directory = root / split
        (directory / "images").mkdir(parents=True, exist_ok=True)
        (directory / "labels").mkdir(exist_ok=True)
        cv2.imwrite(str(directory / "images" / (name+".png")), np.full((8, 8, 3), value, np.uint8))
        (directory / "labels" / (name+".txt")).write_text(label)

    def dataset(self, root):
        for i, split in enumerate(merge.SPLITS):
            self.image(root, split, split, i+10)
        (root / "data.yaml").write_text(yaml.safe_dump({"names": ["Friendly", "Enemy"]}))
        return root / "data.yaml"

    def test_aliases_remap_numeric_ids_and_reject_unknown(self):
        self.assertEqual(merge.class_mapping(["Friendly", "Enemy"])[1], [1, 0])
        self.assertEqual(merge.class_mapping(["enemy", "friends"])[1], [0, 1])
        with self.assertRaises(ValueError):
            merge.class_mapping(["player"])

    def test_duplicate_and_cross_split_groups_are_excluded(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp) / "input"
            config = self.dataset(root)
            self.image(root, "train", "duplicate", 10)
            self.image(root, "train", "shot_jpg.rf.a", 40)
            self.image(root, "valid", "shot_jpg.rf.b", 41)
            self.image(root, "train", "pixel_train", 50)
            self.image(root, "test", "pixel_test", 50)
            output = Path(tmp) / "merged"
            report = merge.merge([config], output)
            self.assertEqual(len(report["excluded"]), 4)
            self.assertEqual(len(report["duplicates_removed"]), 1)
            self.assertEqual([report["splits"][s]["images"] for s in merge.SPLITS], [1, 1, 1])
            self.assertTrue(next((output / "train/labels").glob("*.txt")).read_text().startswith("1 "))
            self.assertTrue((root / "train/labels/train.txt").read_text().startswith("0 "))

    def test_conflicting_labels_on_same_pixels_are_not_silently_selected(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp) / "input"
            config = self.dataset(root)
            self.image(root, "train", "conflict_a", 80)
            self.image(root, "train", "conflict_b", 80, "1 .5 .5 .25 .25\n")
            report = merge.merge([config], Path(tmp) / "merged")
            self.assertEqual(len(report["excluded"]), 2)
            self.assertEqual(report["excluded"][0]["reason"], "conflicting_annotations_on_identical_pixels")

    def test_bad_boxes_fail_before_writing_a_merged_dataset(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp) / "input"
            config = self.dataset(root)
            self.image(root, "train", "bad", 90, "0 nan .5 .2 .2\n")
            output = Path(tmp) / "merged"
            with self.assertRaises(ValueError):
                merge.merge([config], output)
            self.assertFalse(output.exists())

if __name__ == "__main__":
    unittest.main()
