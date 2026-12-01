#!/usr/bin/env python3
"""Training data contracts; no torch/ONNX/network required."""
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


def module(name):
    spec = importlib.util.spec_from_file_location(name, ROOT / "tools/model_export" / (name + ".py"))
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


builder = module("build_lightweight_csc_pack")
preparer = module("prepare_public_csc")


class ModelToolsTest(unittest.TestCase):
    def test_rejects_edits_that_cannot_align_with_csc(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "data.json"
            path.write_text(json.dumps([{"source": "贯彻落", "target": "贯彻落实"}]))
            with self.assertRaisesRegex(ValueError, "equal-length"):
                builder.load_pairs(path)
            path.write_text(json.dumps([{"original_text": "以经", "correct_text": "已经"}]))
            self.assertEqual(builder.load_pairs(path), [("以经", "已经")])

    def test_protects_dev_answers_and_test_subset_from_training_overlap(self):
        train = [{"original_text": "以经", "correct_text": "已经"}, {"original_text": "已经", "correct_text": "已经"},
                 {"original_text": "在次", "correct_text": "再次"}]
        dev = [{"original_text": "己经", "correct_text": "已经"}]
        test = [{"original_text": "在次", "correct_text": "再次"}]
        prepared = preparer.prepare(train, dev, test)
        self.assertEqual(prepared["train.json"], [{"source": "在次", "target": "再次"}])
        self.assertEqual(prepared["test-evaluation.json"], [])

    def test_confusion_candidates_only_use_repeated_directed_training_edits(self):
        with tempfile.TemporaryDirectory() as directory:
            pairs = [("以经" + str(i), "已经" + str(i)) for i in range(3)] + [("在次", "再次")]
            builder.write_training_confusions(directory, pairs)
            text = (Path(directory) / "confusion_set.txt").read_text()
            self.assertIn("以 已\n", text)
            self.assertNotIn("已 以", text)
            self.assertNotIn("在 再", text)

    def test_training_requires_explicit_data(self):
        script = ROOT / "tools/model_export/build_lightweight_csc_pack.py"
        completed = subprocess.run([sys.executable, str(script), "--finetune-steps", "10"], capture_output=True, text=True)
        self.assertEqual(completed.returncode, 2)
        self.assertIn("requires --train-file", completed.stderr)


if __name__ == "__main__":
    unittest.main()
