"""Validate dictionary integrity and resource coverage without running DAZ."""
import json
import re
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOKENS = re.compile(r'%(?:L?[1-9][0-9]*|n|(?:\d+\$)?[sdf])|\$[1-9][0-9]*|\{\{[A-Za-z_][A-Za-z0-9_]*\}\}')


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f'Duplicate JSON key: {key!r}')
        result[key] = value
    return result


def read(path):
    return json.loads(path.read_text(encoding='utf-8'), object_pairs_hook=unique_object)


def main():
    directory = ROOT / 'source/translations'
    for path in directory.glob('supplement_*.json'):
        for source, target in read(path).items():
            # One shipped DAZ tip contains a replacement character in its
            # English source. Preserve it only in the lookup key.
            assert '\ufffd' not in target, (path.name, source)
            assert '\ufffd' not in source or path.name == 'supplement_tip_pages_zh.json', (path.name, source)
            assert isinstance(target, str) and target.strip(), (path.name, source)
    ui = read(directory / 'dictionary_ui_zh.json')['translations']
    qt = read(directory / 'dictionary_qm_zh.json')['translations']
    merged = {**qt, **ui}
    rich_count = 0
    for source, target in merged.items():
        assert Counter(TOKENS.findall(source)) == Counter(TOKENS.findall(target)), source
        assert target.strip() and '\ufffd' not in target, source
        if re.search(r'<(?:html|b|p|span|br)\b', source, re.I):
            rich_count += 1
            assert re.findall(r'<[^>]*>', source) == re.findall(r'<[^>]*>', target), source
            for code in re.findall(r'<(?:style|script)\b[^>]*>.*?</(?:style|script)\s*>', source, re.I | re.S):
                assert code in target, source
    # Rich tips observed in earlier sessions must survive a rebuild even when
    # the current live UI inventory happens to show a different pane.
    for name in ('supplement_tip_pages_zh.json', 'supplement_observed_rich_markup.json'):
        for source, target in read(directory / name).items():
            if source.startswith('<') and source != '<None>':
                assert ui.get(source) == target, source
    assert ui['&File'] == '文件', 'Base menu label acquired an ellipsis'
    assert ui['Frame'] == '帧', 'Camera heading leaked into animation frame label'
    assert ui['Reset'] == '重置', 'Help heading punctuation leaked into button'
    assert ui['Node Selection Tool Settings'] == '节点选择工具设置'
    assert ui['Enable Opacity Map'] == '启用不透明度贴图'
    for source, target in read(directory / 'supplement_content_directory_hardware_zh.json').items():
        assert ui.get(source) == target, source
    for name in ('supplement_live_settings_20260929.json', 'supplement_live_content_20260929.json',
                 'supplement_settings_paths_20260929.json', 'supplement_filament_settings_20260929.json',
                 'supplement_render_property_paths_20260929.json', 'supplement_iray_settings_20260929.json'):
        for source, target in read(directory / name).items():
            assert ui.get(source) == target, source
    warning = '%1 4.9.1.30 or newer is required to continue.\nCurrent version: %2.'
    assert '%1' in ui[warning] and '%2' in ui[warning]
    inventory = read(ROOT / 'build/extraction/display_inventory.json')
    settings_roots = {'Color Grading', 'Display', 'Environment', 'Filtering', 'General',
                      'Geometry', 'Progressive Rendering', 'Simulation', 'Tone Mapping',
                      'Base', 'Metallic Flakes', 'NVIDIA Iray', 'Top Coat',
                      'UV Template Settings', 'Volume'}
    internal_paths = {'NVIDIA Iray/Iray/Resources', 'NVIDIA Iray/Irt/Resources', 'Volume/'}
    setting_paths = {
        source for source in inventory
        if '/' in source and source.split('/', 1)[0] in settings_roots
        and re.fullmatch(r'[A-Za-z0-9 /()+.,-]+', source)
        and len(source) <= 130
    }
    assert setting_paths - internal_paths <= ui.keys(), sorted(setting_paths - internal_paths - ui.keys())
    resource_texts = {
        text for text, origins in inventory.items()
        if any(origin.endswith(('.ui', '.dsx', '.dsa')) for origin in origins)
        and not text.startswith(('http', 'background'))
        and text not in {'DAZ Studio', 'Daz 3D'}
    }
    pending = sorted(resource_texts - merged.keys())
    assert not pending, f'Resource UI literals missing: {pending[:5]!r}'
    tip_dir = Path(r'C:\Program Files\DAZ 3D\DAZStudio6\resources\tip pages')
    tip_bodies = set()
    if tip_dir.is_dir():
        tip_bodies = {
            path.read_text(encoding='utf-8-sig', errors='replace').strip()
            for path in tip_dir.rglob('*.txt')
        }
        missing_tips = sorted(tip_bodies - merged.keys())
        assert not missing_tips, f'Tip-page text missing: {missing_tips[:3]!r}'
    report = {
        'ui_entries': len(ui), 'qt_entries': len(qt), 'merged_entries': len(merged),
        'rich_texts_validated': rich_count,
        'extracted_resource_ui_literals': len(resource_texts),
        'uncovered_resource_ui_literals': len(pending),
        'tip_page_bodies': len(tip_bodies),
        'scope': 'Extracted .ui/.dsx/.dsa display strings plus installed .txt tip-page bodies; excludes URLs, CSS and two product names. Not a guarantee for every runtime or plugin UI.'
    }
    (ROOT / 'source/review/dictionary_audit.json').write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(report, ensure_ascii=True))


if __name__ == '__main__':
    main()
