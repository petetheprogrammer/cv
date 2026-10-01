"""Merge local YOLO detection exports with explicit team labels and split auditing.

Original exports are read-only. Cross-split source/identical-pixel groups and
conflicting annotations are excluded, never moved into an evaluation split.
"""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
import math
from pathlib import Path
import re
import shutil

CLASSES = ["enemy", "ally"]
ALIASES = {"enemy": "enemy", "enemies": "enemy", "ally": "ally", "allies": "ally",
           "friend": "ally", "friends": "ally", "friendly": "ally", "friendlies": "ally"}
SPLITS = ("train", "valid", "test")


def class_mapping(names):
    if isinstance(names, dict):
        if set(names) != set(range(len(names))):
            raise ValueError("Class IDs must be contiguous")
        names = [names[i] for i in range(len(names))]
    if not isinstance(names, list) or not names:
        raise ValueError("Expected an explicit class list")
    canonical = []
    for name in names:
        key = name.strip().casefold() if isinstance(name, str) else ""
        if key not in ALIASES:
            raise ValueError(f"Unknown class {name!r}; do not guess a team mapping")
        canonical.append(CLASSES.index(ALIASES[key]))
    return names, canonical


def read_labels(path, mapping):
    rows = []
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        if not line.strip():
            continue
        parts = line.split()
        if len(parts) != 5:
            raise ValueError(f"Expected YOLO detection boxes: {path}")
        c = int(parts[0])
        values = tuple(map(float, parts[1:]))
        x, y, w, h = values
        if not 0 <= c < len(mapping) or not all(math.isfinite(v) for v in values) or not (
                0 <= x <= 1 and 0 <= y <= 1 and 0 < w <= 1 and 0 < h <= 1):
            raise ValueError(f"Invalid box: {path}")
        if min(x-w/2, y-h/2) < -0.001 or max(x+w/2, y+h/2) > 1.001:
            raise ValueError(f"Box extends beyond its image: {path}")
        rows.append((mapping[c], *values))
    return sorted(set(rows))


def merge(data_paths, output):
    import cv2
    import numpy as np
    import yaml
    output = Path(output).resolve()
    if output.exists():
        raise FileExistsError("Use a new merged dataset directory")
    records, sources = [], []
    for index, config in enumerate(data_paths):
        config = Path(config).resolve(strict=True)
        root = config.parent
        metadata = yaml.safe_load(config.read_text(encoding="utf-8-sig"))
        names, mapping = class_mapping(metadata.get("names"))
        source = {"index": index, "root": str(root), "config_sha256": hashlib.sha256(config.read_bytes()).hexdigest(),
                  "class_map": [{"id": i, "source": name, "canonical_id": mapping[i], "canonical": CLASSES[mapping[i]]}
                                for i, name in enumerate(names)], "declared_roboflow": metadata.get("roboflow", {}), "splits": {}}
        receipt = root / "archive-receipt.json"
        if receipt.exists():
            source["archive"] = json.loads(receipt.read_text())
        sources.append(source)
        for split in SPLITS:
            folder = root / split
            images = sorted(p for p in (folder / "images").iterdir() if p.suffix.lower() in (".jpg", ".jpeg", ".png"))
            if not images:
                raise ValueError(f"Empty split: {folder}")
            source["splits"][split] = len(images)
            for path in images:
                rows = read_labels(folder / "labels" / (path.stem + ".txt"), mapping)
                encoded = path.read_bytes()
                frame = cv2.imdecode(np.frombuffer(encoded, np.uint8), cv2.IMREAD_COLOR)
                if frame is None:
                    raise ValueError(f"Cannot decode {path}")
                digest = hashlib.sha256(str(frame.shape).encode()+frame.tobytes()).hexdigest()
                source_id = re.sub(r"_(jpg|jpeg|png)$", "", path.name.split(".rf.")[0], flags=re.I).casefold()
                records.append({"source": index, "split": split, "path": str(path), "source_id": source_id,
                                "sha256": hashlib.sha256(encoded).hexdigest(), "pixels_sha256": digest,
                                "shape": list(frame.shape[:2]), "labels": rows})
            print(f"Validated source {index+1} {split}: {len(images)} images", flush=True)

    # Union augmentation siblings and identical decoded images, across all exports.
    parents = list(range(len(records)))
    def find(i):
        while parents[i] != i:
            parents[i] = parents[parents[i]]
            i = parents[i]
        return i
    seen = {}
    pixels = defaultdict(list)
    for i, record in enumerate(records):
        pixels[record["pixels_sha256"]].append(i)
        for key in (("source", record["source_id"]), ("pixels", record["pixels_sha256"])):
            if key in seen:
                parents[find(i)] = find(seen[key])
            else:
                seen[key] = i
    groups = defaultdict(list)
    for i in range(len(records)):
        groups[find(i)].append(i)
    conflicts = set()
    for indices in pixels.values():
        labels = {tuple(tuple(round(v, 7) for v in row) for row in records[i]["labels"]) for i in indices}
        if len(labels) > 1:
            conflicts.add(find(indices[0]))
    reasons = {}
    for root, indices in groups.items():
        if len({records[i]["split"] for i in indices}) > 1:
            reasons[root] = "source_or_identical_pixels_across_splits"
        if root in conflicts:
            reasons[root] = "conflicting_annotations_on_identical_pixels"

    output.mkdir(parents=True)
    for split in SPLITS:
        (output / split / "images").mkdir(parents=True)
        (output / split / "labels").mkdir()
    counts = {split: Counter(images=0, enemy=0, ally=0, negatives=0) for split in SPLITS}
    kept_hashes, duplicates, excluded = set(), [], []
    with (output / "samples.jsonl").open("x", encoding="utf-8") as manifest:
        for i, record in enumerate(records):
            reason = reasons.get(find(i))
            if reason:
                excluded.append({"path": record["path"], "reason": reason})
                continue
            if record["pixels_sha256"] in kept_hashes:
                duplicates.append(record["path"])
                continue
            kept_hashes.add(record["pixels_sha256"])
            original = Path(record["path"])
            name = f"d{record['source']}_{original.stem}"
            target = output / record["split"]
            shutil.copy2(original, target / "images" / (name+original.suffix.lower()))
            labels = "".join(f"{row[0]} " + " ".join(f"{v:.9f}" for v in row[1:])+"\n" for row in record["labels"])
            (target / "labels" / (name+".txt")).write_text(labels, encoding="utf-8")
            tally = counts[record["split"]]
            tally["images"] += 1
            tally["negatives"] += int(not record["labels"])
            for row in record["labels"]:
                tally[CLASSES[row[0]]] += 1
            manifest.write(json.dumps(record, separators=(",", ":"))+"\n")
    if any(counts[split]["images"] == 0 for split in SPLITS):
        raise ValueError("An evaluation split became empty after leakage exclusions")
    report = {"schema": "apollo.merged-dataset/1", "classes": CLASSES, "sources": sources,
              "splits": counts, "input_images": len(records), "duplicates_removed": duplicates,
              "excluded": excluded, "cross_split_groups_excluded": len(reasons),
              "policy": "Keep original splits; exclude whole source/pixel groups crossing splits or containing contradictory annotations. Deduplicate identical pixels within splits.",
              "limitation": "Different nearby video frames can still be correlated; source-name and pixel checks are not a scene-level or perceptual deduplication audit."}
    (output / "merge-report.json").write_text(json.dumps(report, indent=2)+"\n", encoding="utf-8")
    config = {"path": str(output), "train": "train/images", "val": "valid/images", "test": "test/images", "names": CLASSES,
              "apollo_sources": [source["declared_roboflow"] for source in sources]}
    (output / "data.yaml").write_text(yaml.safe_dump(config, sort_keys=False), encoding="utf-8")
    print(json.dumps({"splits": counts, "duplicates_removed": len(duplicates), "excluded": len(excluded)}, indent=2), flush=True)
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", type=Path, action="append", required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    merge(args.data, args.output)
