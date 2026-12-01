#!/usr/bin/env python3
"""Reproduce the synthetic TXT audit benchmark; Python is a development-only dependency."""
import argparse
import json
import platform
import statistics
import subprocess
import tempfile
import time
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cli', type=Path, default=Path('build/release/proofreader-cli'))
    parser.add_argument('--iterations', type=int, default=3)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    if not 1 <= args.iterations <= 1000:
        parser.error('--iterations must be 1..1000')
    cli = args.cli.resolve()
    if not cli.is_file():
        parser.error(f'CLI not found: {cli}')
    result = {'platform': platform.machine(), 'iterations': args.iterations, 'single_paragraph': []}
    with tempfile.TemporaryDirectory(prefix='proof-bench-') as directory:
        root = Path(directory)
        seed = '为了进一步加强机关公文处理工作规范化建设，全面提升办文质量和效率。'
        for n in (3000, 12000, 50000):
            source = root / f'long-{n}.txt'
            text = (seed * ((n + len(seed) - 1) // len(seed)))[:n]
            source.write_text(text, encoding='utf-8')
            samples = []
            rss = root / 'rss.txt'
            for _ in range(args.iterations):
                start = time.perf_counter()
                run = subprocess.run(['/usr/bin/time', '-f', '%M', '-o', str(rss),
                                      str(cli), 'check', str(source)], capture_output=True, check=True)
                samples.append((time.perf_counter() - start) * 1000)
            report = json.loads(run.stdout)
            result['single_paragraph'].append({
                'chars': len(text), 'median_ms': round(statistics.median(samples), 2),
                'min_ms': round(min(samples), 2), 'peak_rss_kb_last_run': int(rss.read_text()),
                'issues': len(report['issues'])})
        source = root / 'many.txt'
        source.write_text('\n\n'.join(['为进一步加强机关公文处理工作规范化建设，全面提升办文质量和效率。'] * 1000), encoding='utf-8')
        run = subprocess.run([str(cli), 'bench', str(source), '--iterations', str(args.iterations)],
                             capture_output=True, check=True)
        many = json.loads(run.stdout)
        many.pop('document', None)
        result['many_paragraphs'] = many
        source = root / 'numeric-dense.txt'
        source.write_text('\n\n'.join(f'2026年，国家电网公司营业收入为{i}.5万元。' for i in range(1000)), encoding='utf-8')
        run = subprocess.run([str(cli), 'bench', str(source), '--iterations', str(args.iterations)],
                             capture_output=True, check=True)
        dense = json.loads(run.stdout)
        dense.pop('document', None)
        result['dense_consistency'] = dense
    args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(result, ensure_ascii=False, indent=2))


if __name__ == '__main__':
    main()
