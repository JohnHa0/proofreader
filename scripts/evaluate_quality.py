#!/usr/bin/env python3
"""Offline exact-span quality evaluation. Dataset labels are independent of CLI output."""
import argparse
from collections import Counter
import json
import hashlib
from pathlib import Path
import subprocess
import tempfile


def identity(issue):
    anchor = issue['anchor']
    return (issue['source_id'], anchor['block_id'], anchor['start_cp'], anchor['end_cp'],
            issue['original'], issue.get('suggestion', ''))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cli', type=Path, default=Path('build/release/proofreader-cli'))
    parser.add_argument('--dataset', type=Path, default=Path('tests/quality/seed.json'))
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    dataset = json.loads(args.dataset.read_text(encoding='utf-8'))
    totals = Counter(tp=0, fp=0, fn=0)
    per_rule = {}
    failures = []
    software_versions, rule_versions = set(), set()
    input_hashes = {}
    with tempfile.TemporaryDirectory(prefix='proof-quality-') as temporary:
        for case in dataset['cases']:
            if case.get('file'):
                path = (args.dataset.parent / case['file']).resolve()
            else:
                path = Path(temporary) / 'case.txt'
                path.write_text('\n\n'.join(case['blocks']), encoding='utf-8')
            command = [str(args.cli.resolve()), 'check', str(path), '--format', 'json']
            if dataset.get('rules_path'):
                command += ['--rules', str((args.dataset.parent / dataset['rules_path']).resolve())]
            # A fixed clean config makes evaluation independent of user settings.
            config = Path(temporary) / 'config.json'
            config.write_text(json.dumps({'hunspell_enabled': True, 'doc_type': 'all'}))
            run = subprocess.run(command + ['--config', str(config)], check=True, capture_output=True)
            report = json.loads(run.stdout)
            software_versions.add(report['report']['software_version'])
            rule_versions.add(report['report']['rules_pack_version'])
            input_hashes[case['id']] = report['report']['file_sha256']
            targets = set(case['rules'])
            actual = Counter(identity(issue) for issue in report['issues'] if issue['source_id'] in targets)
            expected = Counter(identity(issue) for issue in case['expected'])
            counts = Counter(tp=sum((actual & expected).values()), fp=sum((actual - expected).values()), fn=sum((expected - actual).values()))
            totals.update(counts)
            for rule in targets:
                a = Counter({key: value for key, value in actual.items() if key[0] == rule})
                e = Counter({key: value for key, value in expected.items() if key[0] == rule})
                group = per_rule.setdefault(rule, Counter(tp=0, fp=0, fn=0, cases=0))
                group.update(tp=sum((a & e).values()), fp=sum((a - e).values()), fn=sum((e - a).values()), cases=1)
            if counts['fp'] or counts['fn']:
                failures.append({'case': case['id'], 'unexpected': list((actual - expected).elements()), 'missing': list((expected - actual).elements())})
    def metrics(counts):
        tp, fp, fn = counts['tp'], counts['fp'], counts['fn']
        return dict(counts, precision=tp/(tp+fp) if tp+fp else None, recall=tp/(tp+fn) if tp+fn else None,
                    f1=2*tp/(2*tp+fp+fn) if 2*tp+fp+fn else None)
    result = {'schema': 'proofreader-quality-v1', 'dataset': dataset['name'], 'provenance': dataset['provenance'],
              'cases': len(dataset['cases']), 'dataset_sha256': hashlib.sha256(args.dataset.read_bytes()).hexdigest(),
              'software_versions': sorted(software_versions), 'rule_pack_versions': sorted(rule_versions),
              'input_hashes': input_hashes, 'overall': metrics(totals),
              'by_rule': {rule: metrics(counts) for rule, counts in sorted(per_rule.items())}, 'failures': failures}
    args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(result['overall'], ensure_ascii=False))
    return 1 if failures else 0


if __name__ == '__main__':
    raise SystemExit(main())
