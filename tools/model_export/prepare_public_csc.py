#!/usr/bin/env python3
"""Explicit developer download/preparation of a pinned public CSC dataset.

The application never imports this script or accesses the network.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import urllib.request

REVISION = "40f6a4b1a42c0bcb74aaf1ea3c8bba5ce140b021"


def prepare(train, validation, test=None):
    raw_train, raw_validation = train, validation
    held = {row[key] for row in validation for key in ["original_text", "correct_text"]}
    def aligned(row):
        source, target = row["original_text"], row["correct_text"]
        return source and len(source) == len(target) and all(a == b or
            "\u4e00" <= a <= "\u9fff" and "\u4e00" <= b <= "\u9fff" for a, b in zip(source, target))
    training = [{"source": row["original_text"], "target": row["correct_text"]} for row in train
                if aligned(row) and row["original_text"] not in held and row["correct_text"] not in held]
    validation = [{"source": row["original_text"], "target": row["correct_text"]} for row in validation if aligned(row)]
    shuffled = list(validation)
    random.Random(20261201).shuffle(shuffled)
    evaluation = shuffled[:200] + [{"source": row["target"], "target": row["target"]} for row in shuffled[200:400]]
    result = {"train.json": training, "validation.json": validation, "evaluation.json": evaluation}
    learner_sources = {row["original_text"] for row in raw_train if str(row.get("id", ""))[:1] in ["A", "B", "C"]}
    result["learner-adapt.json"] = [row for row in training if row["source"] in learner_sources]
    learner_dev = [row for row in raw_validation if str(row.get("id", ""))[:1] in ["A", "B", "C"]
        and row["original_text"] != row["correct_text"] and len(row["original_text"]) == len(row["correct_text"])]
    random.Random(42).shuffle(learner_dev)
    result["learner-dev.json"] = [{"source": row["original_text"], "target": row["correct_text"]} for row in learner_dev[:100]] + [
        {"source": row["correct_text"], "target": row["correct_text"]} for row in learner_dev[100:200]]
    if test:
        final = [{"source": row["original_text"], "target": row["correct_text"]} for row in test if aligned(row)]
        random.Random(20261202).shuffle(final)
        seen = {row[key] for row in training for key in ["source", "target"]}
        subset = final[:200] + [{"source": row["target"], "target": row["target"]} for row in final[200:400]]
        result["test-evaluation.json"] = [row for row in subset if row["source"] not in seen and row["target"] not in seen]
        # Separate the final evaluation from earlier diagnostic examples as well.
        held_final = {row[key] for row in training + validation + result["test-evaluation.json"] for key in ["source", "target"]}
        pool = [{"source": row["original_text"], "target": row["correct_text"]} for row in test
            if len(row["original_text"]) == len(row["correct_text"]) and
            row["original_text"] not in held_final and row["correct_text"] not in held_final]
        random.Random(20261203).shuffle(pool)
        positives, negatives, used = [], [], set()
        for row in pool:
            if row["source"] != row["target"] and len(positives) < 200 and row["source"] not in used and row["target"] not in used:
                positives.append(row)
                used.update([row["source"], row["target"]])
        for row in pool:
            if len(negatives) < 200 and row["target"] not in used:
                negatives.append({"source": row["target"], "target": row["target"]})
                used.add(row["target"])
        result["final-evaluation.json"] = positives + negatives
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", default="build/model-data")
    parser.add_argument("--revision", default=REVISION)
    args = parser.parse_args()
    output = Path(args.output)
    output.mkdir(parents=True, exist_ok=True)
    upstream = {}
    hashes = {}
    for name in ["train", "dev", "test"]:
        url = f"https://huggingface.co/datasets/shibing624/CSC/resolve/{args.revision}/{name}.json"
        path = output / f"{name}.upstream.json"
        with urllib.request.urlopen(url, timeout=60) as response, path.open("wb") as stream:
            while chunk := response.read(1024 * 1024):
                stream.write(chunk)
        raw = path.read_bytes()
        hashes[name] = hashlib.sha256(raw).hexdigest()
        upstream[name] = json.loads(raw)
    prepared = prepare(upstream["train"], upstream["dev"], upstream["test"])
    for name, rows in prepared.items():
        (output / name).write_text(json.dumps(rows, ensure_ascii=False), encoding="utf-8")
    metadata = {"dataset": "shibing624/CSC", "revision": args.revision, "upstream_sha256": hashes,
        "model_card": "https://huggingface.co/datasets/shibing624/CSC", "evaluation_seed": 20261201,
        "diagnostic_seed": 20261202, "final_evaluation_seed": 20261203,
        "counts": {name: len(rows) for name, rows in prepared.items()},
        "prepared_sha256": {name: hashlib.sha256((output / name).read_bytes()).hexdigest() for name in prepared},
        "scope": "public spelling corpus; not a public-document production accuracy estimate"}
    (output / "dataset-provenance.json").write_text(json.dumps(metadata, ensure_ascii=False, indent=2), encoding="utf-8")
    print(json.dumps(metadata, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
