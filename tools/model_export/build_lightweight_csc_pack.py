#!/usr/bin/env python3
"""Build offline RBT3/ALBERT/CSC ONNX packs; only this development tool downloads."""
from __future__ import annotations
import argparse
import hashlib
import json
import os
from pathlib import Path
import random
from collections import Counter, defaultdict

PRESETS = {"rbt3": "hfl/rbt3", "albert-tiny": "voidful/albert_chinese_tiny",
           "macbert4csc": "shibing624/macbert4csc-base-chinese"}

def sha256_file(path):
    digest = hashlib.sha256()
    with Path(path).open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()

def load_pairs(path):
    text = Path(path).read_text(encoding="utf-8-sig")
    rows = json.loads(text) if text.lstrip().startswith("[") else [json.loads(line) for line in text.splitlines() if line.strip()]
    pairs = []
    for index, row in enumerate(rows, 1):
        source, target = row.get("source", row.get("original_text")), row.get("target", row.get("correct_text"))
        if not isinstance(source, str) or not isinstance(target, str) or not source:
            raise ValueError(f"{path}:{index}: expected nonempty source/target strings")
        if len(source) != len(target):
            raise ValueError(f"{path}:{index}: CSC needs equal-length pairs; insertion/deletion requires an edit model")
        pairs.append((source, target))
    if not pairs:
        raise ValueError("No training/evaluation pairs")
    return list(dict.fromkeys(pairs))

def write_training_confusions(output, pairs, min_count=3):
    """Directed candidates seen at least min_count times in training, never held-out data."""
    counts = Counter((a, b) for source, target in pairs for a, b in zip(source, target) if a != b)
    candidates = defaultdict(list)
    for (source, target), count in sorted(counts.items()):
        if count >= min_count:
            candidates[source].append(target)
    path = Path(output) / "confusion_set.txt"
    path.write_text(f"# Directed confusions observed >={min_count} times in the training split only\n" +
        "".join(f"{source} {''.join(targets)}\n" for source, targets in sorted(candidates.items())), encoding="utf-8")
    return sha256_file(path)

def resolve_checkpoint(source, revision, offline):
    from huggingface_hub import HfApi, snapshot_download
    if Path(source).is_dir():
        return Path(source), "local"
    weights = ["model.safetensors", "pytorch_model.bin"]
    if not offline:
        info = HfApi().model_info(source, revision=revision)
        revision = info.sha
        files = {file.rfilename for file in info.siblings}
        weights = ["model.safetensors" if "model.safetensors" in files else "pytorch_model.bin"]
    location = snapshot_download(source, revision=revision, local_files_only=offline,
        allow_patterns=["config.json", "*token*.json", "vocab.txt", "README.md", "LICENSE*"] + weights)
    return Path(location), Path(location).name

def load_model(location):
    import torch
    from transformers import AutoConfig, AutoModelForMaskedLM
    if (location / "model.safetensors").exists():
        return AutoModelForMaskedLM.from_pretrained(str(location), local_files_only=True, use_safetensors=True)
    # Legacy RBT3 has tensor-only .bin weights. Do not unpickle custom objects.
    model = AutoModelForMaskedLM.from_config(AutoConfig.from_pretrained(str(location), local_files_only=True))
    state = torch.load(location / "pytorch_model.bin", map_location="cpu", weights_only=True)
    missing, unexpected = model.load_state_dict(state, strict=False)
    parameters = dict(model.named_parameters(remove_duplicate=False))
    loaded = {id(parameters[key]) for key in state if key in parameters}
    incomplete = [key for key in missing if key not in parameters or id(parameters[key]) not in loaded]
    if incomplete:
        raise ValueError(f"Incomplete checkpoint: {incomplete}")
    if unexpected:
        print(f"Unused upstream heads: {unexpected[:6]}", flush=True)
    model.tie_weights()
    return model

def train(model, tokenizer, pairs, args):
    import torch
    import torch.nn.functional as F
    from transformers import AutoTokenizer
    teacher, teacher_revision = None, None
    if args.teacher:
        directory, teacher_revision = resolve_checkpoint(args.teacher, args.teacher_revision, args.local_files_only)
        if AutoTokenizer.from_pretrained(str(directory), local_files_only=True).get_vocab() != tokenizer.get_vocab():
            raise ValueError("Teacher/student vocabularies must have identical token IDs")
        teacher = load_model(directory).to(args.device).eval().requires_grad_(False)
    model.to(args.device).train()
    optimizer = torch.optim.AdamW(model.parameters(), lr=args.learning_rate)
    rng = random.Random(args.seed)
    clean_pool = []
    if getattr(args, "clean_extra_file", None):
        raw_clean = Path(args.clean_extra_file).read_text(encoding="utf-8-sig")
        clean_pool = [line.strip() for line in raw_clean.splitlines() if line.strip() and not line.lstrip().startswith("#")]
    indices = list(range(len(pairs)))
    rng.shuffle(indices)
    cursor = 0
    for step in range(args.finetune_steps):
        if cursor + args.batch_size > len(indices):
            rng.shuffle(indices)
            cursor = 0
        batch = [pairs[i] for i in indices[cursor:cursor + args.batch_size]]
        cursor += args.batch_size
        batch += [(t, t) for _, t in batch[:max(1, len(batch) // 4)]]
        if clean_pool:
            extra_n = max(2, len(batch) // 5)
            batch += [(s, s) for s in (clean_pool[(step * extra_n + k) % len(clean_pool)] for k in range(extra_n))]
        source = tokenizer([s for s, _ in batch], padding=True, truncation=True, max_length=args.max_length, return_tensors="pt").to(args.device)
        target = tokenizer([t for _, t in batch], padding=True, truncation=True, max_length=args.max_length, return_tensors="pt").to(args.device)
        if source.input_ids.shape != target.input_ids.shape:
            raise ValueError("Token alignment differs; use character-aligned substitutions")
        special = torch.zeros_like(source.attention_mask, dtype=torch.bool)
        for token in tokenizer.all_special_ids:
            special |= (source.input_ids == token) | (target.input_ids == token)
        valid = source.attention_mask.bool() & ~special
        weights = valid.float() * torch.where(source.input_ids != target.input_ids, 1.0, args.keep_weight)
        logits = model(**source).logits
        ce = F.cross_entropy(logits.transpose(1, 2), target.input_ids, reduction="none")
        loss = (ce * weights).sum() / weights.sum().clamp_min(1)
        if teacher is not None:
            with torch.no_grad():
                teacher_logits = teacher(**source).logits
            temperature = 2.0
            reliable = valid & (teacher_logits.argmax(-1) == target.input_ids)
            if reliable.any():
                kl = F.kl_div(F.log_softmax(logits[reliable] / temperature, dim=-1),
                    F.softmax(teacher_logits[reliable] / temperature, dim=-1), reduction="none").sum(-1) * temperature ** 2
                selected_weights = weights[reliable]
                loss = loss + args.distill_weight * (kl * selected_weights).sum() / selected_weights.sum()
        optimizer.zero_grad(set_to_none=True)
        loss.backward()
        torch.nn.utils.clip_grad_norm_(model.parameters(), 1.0)
        optimizer.step()
        if step == 0 or (step + 1) % 50 == 0:
            print(f"CSC step {step + 1}/{args.finetune_steps}, loss={loss.item():.4f}", flush=True)
    return teacher_revision

def build(args):
    builder_sha256 = sha256_file(__file__)
    os.environ.setdefault("HF_HUB_DISABLE_XET", "1")
    if args.endpoint:
        os.environ["HF_ENDPOINT"] = args.endpoint
    import torch
    import numpy as np
    import onnx
    import onnxruntime as ort
    from onnxruntime.quantization import QuantType, quantize_dynamic
    from transformers import AutoTokenizer
    import transformers
    torch.set_num_threads(args.threads)
    torch.manual_seed(args.seed)
    output = Path(args.outdir or f"models/{args.preset}-csc-int8")
    if (output / "manifest.json").exists() and not args.overwrite:
        raise ValueError("Pack exists; use a new --outdir or explicitly --overwrite")
    source = args.checkpoint or PRESETS[args.preset]
    directory, revision = resolve_checkpoint(source, args.revision, args.local_files_only)
    tokenizer = AutoTokenizer.from_pretrained(str(directory), local_files_only=True)
    model = load_model(directory)
    inherited = directory / "training-provenance.json"
    base_training = json.loads(inherited.read_text(encoding="utf-8")) if inherited.exists() else None
    teacher_revision = None
    if args.finetune_steps:
        pairs = load_pairs(args.train_file)
        if args.validation_file and {s for s, _ in pairs} & {s for s, _ in load_pairs(args.validation_file)}:
            raise ValueError("Training/validation source sentences overlap")
        teacher_revision = train(model, tokenizer, pairs, args)
    strategy = "direct_csc" if args.finetune_steps or args.csc_checkpoint or args.preset == "macbert4csc" else "mlm_mask_verify"
    output.mkdir(parents=True, exist_ok=True)
    confusion_sha = write_training_confusions(output, pairs, args.min_confusion_count) if args.finetune_steps else None
    if not confusion_sha and (directory / "confusion_set.txt").exists():
        (output / "confusion_set.txt").write_bytes((directory / "confusion_set.txt").read_bytes())
        confusion_sha = sha256_file(output / "confusion_set.txt")
    model.cpu().eval()
    if args.save_checkpoint:
        model.save_pretrained(args.save_checkpoint, safe_serialization=True)
        tokenizer.save_pretrained(args.save_checkpoint)
    class LogitsOnly(torch.nn.Module):
        def __init__(self, inner):
            super().__init__()
            self.inner = inner
        def forward(self, input_ids, attention_mask, token_type_ids):
            return self.inner(input_ids=input_ids, attention_mask=attention_mask, token_type_ids=token_type_ids).logits
    sample = tokenizer("各单位要认真贯彻落实部署。", return_tensors="pt")
    names = ["input_ids", "attention_mask", "token_type_ids"]
    inputs = tuple(sample.get(name, torch.zeros_like(sample.input_ids)) for name in names)
    fp32 = output / "model.fp32.onnx"
    torch.onnx.export(LogitsOnly(model), inputs, str(fp32), input_names=names, output_names=["logits"],
        dynamic_axes={name: {0: "batch", 1: "sequence"} for name in names + ["logits"]},
        opset_version=14, do_constant_folding=True, dynamo=False)
    onnx.checker.check_model(str(fp32))
    excluded_nodes = []
    if args.keep_lm_head_fp32:
        fp32_proto = onnx.load(str(fp32), load_external_data=False)
        vocab_dim = len(tokenizer)
        vocab_inits = {init.name for init in fp32_proto.graph.initializer if vocab_dim in list(init.dims)}
        for node in fp32_proto.graph.node:
            if node.op_type in ("MatMul", "Gemm") and any(inp in vocab_inits for inp in node.input):
                excluded_nodes.append(node.name)
    q_weight = QuantType.QInt8 if args.per_channel else QuantType.QUInt8
    quantize_dynamic(
        str(fp32),
        str(output / "model.onnx"),
        weight_type=q_weight,
        per_channel=args.per_channel,
        nodes_to_exclude=excluded_nodes,
    )
    onnx.checker.check_model(str(output / "model.onnx"))
    options = ort.SessionOptions()
    options.intra_op_num_threads = args.threads
    sessions = [ort.InferenceSession(str(p), options, providers=["CPUExecutionProvider"]) for p in [fp32, output / "model.onnx"]]
    texts = ["各单位要认真贯彻落实部署。", "今天天气很好。", "我们应当遵守交通规则，维护公共秩序。"]
    if args.validation_file:
        texts += [s for s, _ in load_pairs(args.validation_file)[:32]]
    agreements = []
    for text in texts:
        encoded = tokenizer(text, return_tensors="np", truncation=True, max_length=args.max_length)
        feed = {n: encoded.get(n, np.zeros_like(encoded["input_ids"])).astype(np.int64) for n in names}
        a, b = [s.run(None, {i.name: feed[i.name] for i in s.get_inputs()})[0] for s in sessions]
        if a.shape != b.shape or b.shape[-1] != len(tokenizer) or not np.isfinite(b).all():
            raise ValueError("Exported logits shape/values incompatible")
        agreements.append(float((a.argmax(-1) == b.argmax(-1)).mean()))
    tokenizer.save_pretrained(output)
    manifest = dict(id=output.name, version="1.1.0", runtime="onnx", format="onnx", model_file="model.onnx",
        opset=14, max_tokens=args.max_length, input_names=[i.name for i in sessions[1].get_inputs()],
        output_names=["logits"], tokenizer_type="bert_wordpiece", normalization=strategy, source_model=source,
        sha256=sha256_file(output / "model.onnx"), vocab_sha256=sha256_file(output / "vocab.txt"),
        release_status="reference" if args.preset == "macbert4csc" and not args.finetune_steps else "experimental")
    if strategy == "direct_csc" and args.preset != "macbert4csc":
        manifest["context_pack"] = args.context_pack
    provenance = dict(source_model=source, revision=revision, teacher=args.teacher, teacher_revision=teacher_revision,
        train_sha256=sha256_file(args.train_file) if args.train_file else None,
        validation_sha256=sha256_file(args.validation_file) if args.validation_file else None,
        steps=args.finetune_steps, seed=args.seed, batch_size=args.batch_size, max_length=args.max_length,
        learning_rate=args.learning_rate, keep_weight=args.keep_weight, distill_weight=args.distill_weight,
        training_recipe="weighted-csc-ce+gold-agreeing-teacher-kl-v2",
        confusion_sha256=confusion_sha, builder_sha256=builder_sha256,
        transformers=transformers.__version__,
        quantization=("ORT dynamic per-channel QInt8" if args.per_channel else "ORT dynamic QUInt8")
                     + (" + FP32 LM head" if excluded_nodes else ""), torch=torch.__version__, onnx=onnx.__version__, ort=ort.__version__,
        export_argmax_agreement=float(np.mean(agreements)), export_sample_count=len(agreements),
        model_bytes=(output / "model.onnx").stat().st_size,
        base_training=base_training,
        qualification="export checks do not establish proofreading accuracy")
    for name, value in [("manifest.json", manifest), ("provenance.json", provenance)]:
        (output / name).write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    if args.save_checkpoint:
        (Path(args.save_checkpoint) / "training-provenance.json").write_text(json.dumps(provenance, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    if (directory / "README.md").exists():
        (output / "UPSTREAM_MODEL_CARD.md").write_bytes((directory / "README.md").read_bytes())
    for license_file in directory.glob("LICENSE*"):
        (output / ("UPSTREAM_" + license_file.name)).write_bytes(license_file.read_bytes())
    (output / "model_card.md").write_text(f"# {output.name}\n\nSource: {source} @ {revision}\n\nStrategy: {strategy}\n\nExperimental pack. See provenance.json; evaluate independently before deployment.\n\nUpstream model/data retain their licenses. This tool does not assert a replacement license.\n", encoding="utf-8")
    checked = ["model.onnx", "vocab.txt", "manifest.json", "provenance.json"]
    if confusion_sha:
        checked.append("confusion_set.txt")
    (output / "SHA256SUMS").write_text("".join(f"{sha256_file(output / n)}  {n}\n" for n in checked), encoding="ascii")
    if not args.keep_fp32:
        fp32.unlink()
    print(json.dumps({"pack": str(output), **provenance}, ensure_ascii=False, indent=2), flush=True)

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--preset", choices=PRESETS, default="rbt3")
    for name in ["checkpoint", "outdir", "endpoint", "train-file", "validation-file", "teacher", "save-checkpoint", "clean-extra-file"]:
        p.add_argument("--" + name)
    p.add_argument("--min-confusion-count", type=int, default=3)
    p.add_argument("--revision", default="main")
    p.add_argument("--context-pack", default="albert-tiny-context-int8", help="Sibling general MLM pack used to rank expression candidates")
    p.add_argument("--teacher-revision", default="main")
    p.add_argument("--finetune-steps", type=int, default=0)
    p.add_argument("--batch-size", type=int, default=24)
    p.add_argument("--max-length", type=int, default=160)
    p.add_argument("--threads", type=int, default=2)
    p.add_argument("--learning-rate", type=float, default=3e-5)
    p.add_argument("--keep-weight", type=float, default=0.2)
    p.add_argument("--distill-weight", type=float, default=0.3)
    p.add_argument("--device", default="cpu")
    p.add_argument("--seed", type=int, default=42)
    for flag in ["local-files-only", "csc-checkpoint", "keep-fp32", "overwrite", "per-channel", "keep-lm-head-fp32"]:
        p.add_argument("--" + flag, action="store_true")
    a = p.parse_args()
    if a.finetune_steps < 0 or a.batch_size < 1 or a.threads < 1 or not 8 <= a.max_length <= 512:
        p.error("Invalid steps, batch size, threads or max length")
    if a.finetune_steps and not a.train_file:
        p.error("--finetune-steps requires --train-file; demonstration sentences are not training data")
    if a.teacher and not a.finetune_steps:
        p.error("--teacher requires --finetune-steps and --train-file")
    if a.csc_checkpoint and not a.checkpoint:
        p.error("--csc-checkpoint requires --checkpoint")
    build(a)

if __name__ == "__main__":
    main()
