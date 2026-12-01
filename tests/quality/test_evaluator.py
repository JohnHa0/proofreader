"""Exercise the evaluator against deliberately wrong annotations."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--cli', required=True)
args = parser.parse_args()
root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as temporary:
    directory = Path(temporary)
    dataset = {'name': 'evaluator-contract', 'provenance': 'synthetic test',
               'rules_path': str(root / 'resources/rules/builtin_rules.json'),
               'cases': [{'id': 'missing-label', 'rules': ['PUNCT.DUPLICATE'],
                          'blocks': ['研究，，决定。'], 'expected': []}]}
    path, output = directory / 'cases.json', directory / 'report.json'
    def evaluate(expected_exit=1):
        path.write_text(json.dumps(dataset, ensure_ascii=False), encoding='utf-8')
        run = subprocess.run([sys.executable, str(root / 'scripts/evaluate_quality.py'),
                              '--cli', args.cli, '--dataset', str(path), '--output', str(output)], capture_output=True)
        assert run.returncode == expected_exit, (run.stdout, run.stderr)
        return json.loads(output.read_text())['overall']
    assert evaluate()['fp'] == 1
    dataset['cases'][0]['blocks'] = ['研究决定。']
    dataset['cases'][0]['expected'] = [{'source_id': 'PUNCT.DUPLICATE',
        'anchor': {'block_id': 'para-1', 'start_cp': 2, 'end_cp': 4}, 'original': '，，', 'suggestion': '，'}]
    result = evaluate()
    assert result['fn'] == 1 and result['fp'] == 0
    (directory / 'annotated.txt').write_text('研究，，决定。', encoding='utf-8')
    dataset['cases'][0].pop('blocks')
    dataset['cases'][0]['file'] = 'annotated.txt'
    assert evaluate(0)['tp'] == 1
print('Evaluator correctly reports false positives and false negatives.')
