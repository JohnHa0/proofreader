#!/usr/bin/env python3
"""文档级分组切分（implement.md §P4.2）。

把中文 CSC 标注样本按 **doc_id 分组**切分为 train/valid/test，
保证同一文档的所有样本落在同一 split（禁止跨集泄漏）。

完全离线：只读写本地文件，不联网。
用法：
  python split_documents.py --input samples.jsonl \
      --outdir splits --train 0.8 --valid 0.1 --test 0.1 --seed 42

诚实原则：输入为空 / 文档数过少时直接报错退出，不伪造切分结果。
"""
import argparse
import hashlib
import json
import os
import sys
from collections import OrderedDict


def load_samples(path):
    samples = []
    with open(path, "r", encoding="utf-8") as f:
        for i, line in enumerate(f, 1):
            line = line.strip()
            if not line:
                continue
            try:
                obj = json.loads(line)
            except json.JSONDecodeError as e:
                raise SystemExit(f"第 {i} 行 JSON 解析失败：{e}")
            if "doc_id" not in obj:
                raise SystemExit(f"第 {i} 行缺少 doc_id（分组切分必需）")
            samples.append(obj)
    return samples


def group_by_doc(samples):
    groups = OrderedDict()
    for s in samples:
        groups.setdefault(s["doc_id"], []).append(s)
    return groups


def stable_split_key(doc_id, seed):
    """按 doc_id+seed 的哈希归一化到 [0,1)，保证可复现且不依赖顺序。"""
    h = hashlib.sha256(f"{seed}:{doc_id}".encode("utf-8")).hexdigest()
    return int(h[:8], 16) / 0xFFFFFFFF


def assign_split(key, train, valid):
    if key < train:
        return "train"
    if key < train + valid:
        return "valid"
    return "test"


def main():
    ap = argparse.ArgumentParser(description="文档级分组切分")
    ap.add_argument("--input", required=True, help="样本 JSONL 路径")
    ap.add_argument("--outdir", required=True, help="输出目录")
    ap.add_argument("--train", type=float, default=0.8)
    ap.add_argument("--valid", type=float, default=0.1)
    ap.add_argument("--test", type=float, default=0.1)
    ap.add_argument("--seed", type=int, default=42)
    args = ap.parse_args()

    if abs((args.train + args.valid + args.test) - 1.0) > 1e-6:
        raise SystemExit("train/valid/test 比例之和必须为 1.0")

    samples = load_samples(args.input)
    if not samples:
        raise SystemExit("输入为空：无可切分样本（不伪造结果）")

    groups = group_by_doc(samples)
    if len(groups) < 3:
        raise SystemExit(
            f"文档数过少（{len(groups)} < 3）：无法形成有意义的三集合，拒绝切分"
        )

    os.makedirs(args.outdir, exist_ok=True)
    counts = {"train": 0, "valid": 0, "test": 0}
    writers = {}
    for name in ("train", "valid", "test"):
        path = os.path.join(args.outdir, f"{name}.jsonl")
        writers[name] = open(path, "w", encoding="utf-8")

    for doc_id, doc_samples in groups.items():
        split = assign_split(stable_split_key(doc_id, args.seed),
                             args.train, args.valid)
        for s in doc_samples:
            writers[split].write(json.dumps(s, ensure_ascii=False) + "\n")
            counts[split] += 1

    for w in writers.values():
        w.close()

    total = sum(counts.values())
    print(f"切分完成（doc-level，seed={args.seed}）：")
    for name in ("train", "valid", "test"):
        print(f"  {name:5s}: {counts[name]:6d} 样本 "
              f"({100.0 * counts[name] / total:.1f}%)")
    print(f"  文档数: {len(groups)}，样本总数: {total}")


if __name__ == "__main__":
    main()
