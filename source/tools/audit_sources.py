"""Report coverage by installed source, without treating binary IDs as UI."""
import json
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    inventory = json.loads((ROOT / 'build/extraction/display_inventory.json').read_text(encoding='utf-8'))
    translations = {}
    for name in ('dictionary_qm_zh.json', 'dictionary_ui_zh.json'):
        translations.update(json.loads((ROOT / 'source/translations' / name).read_text(encoding='utf-8'))['translations'])
    sources = defaultdict(lambda: {'translated_literals': 0, 'unclassified_candidates': 0})
    for text, origins in inventory.items():
        for origin in origins:
            sources[origin]['translated_literals' if text in translations else 'unclassified_candidates'] += 1
    report = {
        'scope': 'All inventory origins, including nested plugin DLLs. Remaining binary candidates include API names, code, diagnostics, product names and untranslated UI; they are not a count of missing UI labels.',
        'sources': dict(sorted(sources.items()))
    }
    (ROOT / 'source/review/source_coverage.json').write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(f'Audited {len(sources)} source files; nested plugins: ' + ', '.join(
        name for name in sources if name.startswith('plugins') and name.count('\\') > 1 and name.endswith('.dll')))


if __name__ == '__main__':
    main()
