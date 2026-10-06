"""Build display dictionaries from observed DAZ text and local Qt catalogs.

Never modifies installed application resources. Manual DAZ translations win
over exact-source reuse; placeholders are checked before accepting a pair.
"""
from __future__ import annotations
import json
import html
import re
import subprocess
import xml.etree.ElementTree as ET
from collections import Counter
from pathlib import Path
from panel_templates import panel_terms
from plugin_templates import plugin_terms

ROOT = Path(__file__).resolve().parents[2]
SDK = ROOT.parent / '_ThirdParty/Qt/6.8.3/msvc2022_64'
PLACEHOLDER = re.compile(r'%(?:L?[1-9][0-9]*|n|(?:\d+\$)?[sdf])|\$[1-9][0-9]*|\{\{[A-Za-z_][A-Za-z0-9_]*\}\}')


def placeholders(text: str) -> Counter:
    return Counter(PLACEHOLDER.findall(text))


def write(path: Path, value: object) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')


def main() -> None:
    inventory = json.loads((ROOT / 'build/extraction/display_inventory.json').read_text(encoding='utf-8'))
    live_file = ROOT / 'build/extraction/live_ui.json'
    if live_file.is_file():
        for word, info in json.loads(live_file.read_text(encoding='utf-8'))['words'].items():
            inventory.setdefault(word, ['live:' + info['class']])
    translations: dict[str, str] = {}
    provenance: dict[str, str] = {}
    # Earlier projects have precedence for the same literal. Retain the exact
    # source path per accepted entry so terminology can be reviewed later.
    for project in ['TopoGun3', 'CharacterCreator', 'ToolbagChinese', 'WrapChinese',
                    'MariChinese', 'HoudiniChinese', 'substance3d_chinese_translator']:
        for path in sorted((ROOT.parent / project).rglob('dictionary*zh.json')):
            if any(part in {'build', 'dist', 'review', '.git', 'tests'} for part in path.parts):
                continue
            data = json.loads(path.read_text(encoding='utf-8-sig')).get('translations', {})
            for source, target in data.items():
                if not isinstance(target, str) or not re.search('[\u3400-\u9fff]', target):
                    continue
                if '\ufffd' in target or placeholders(source) != placeholders(target):
                    continue
                translations.setdefault(source, target)
                provenance.setdefault(source, str(path.relative_to(ROOT.parent)))
    accepted, origins = {}, {}
    for source in inventory:
        normalized = re.sub(r'\.{3}$|…$', '', source.strip().replace('&', '')).strip()
        key = source if source in translations else normalized
        target = translations.get(key, '')
        if target and placeholders(source) == placeholders(target):
            accepted[source] = target
            origins[source] = provenance[key]
    manual = json.loads((ROOT / 'source/translations/daz_terms.json').read_text(encoding='utf-8'))
    for line in (ROOT / 'source/translations/panel_terms.txt').read_text(encoding='utf-8').splitlines():
        if not line or line.startswith('#'): continue
        source, target = line.split(' = ', 1)
        manual[source] = target
    rich_only = {}
    for path in sorted((ROOT / 'source/translations').glob('supplement_*.json')):
        entries = json.loads(path.read_text(encoding='utf-8'))
        if path.name == 'supplement_rich_help.json':
            rich_only.update(entries)
        else:
            manual.update(entries)
    for source, target in plugin_terms(inventory).items():
        manual.setdefault(source, target)
    reviewed = panel_terms(inventory, manual)
    manual.update(reviewed)
    # Product names have been individually reviewed. Keep them ahead of
    # compositional translations generated from asset file stems.
    manual.update(json.loads((ROOT / 'source/translations/supplement_cms_products.json').read_text(encoding='utf-8')))
    rich_manual = {**manual, **rich_only}
    for source in inventory:
        if not source.startswith('<') or '>' not in source: continue
        complete = True
        nontext_spans = [match.span() for match in re.finditer(
            r'<(style|script)\b[^>]*>.*?</\1\s*>', source, re.I | re.S)]
        def rich_chunk(match):
            nonlocal complete
            raw = match.group(1)
            if any(start <= match.start() < end for start, end in nontext_spans):
                return '>' + raw
            text = html.unescape(raw).strip()
            if not re.search('[a-zA-Z]', text): return '>' + raw
            target = rich_manual.get(text)
            if re.fullmatch(r'Tip \d+ -', text): target = text.replace('Tip ', '提示 ')
            if target is None:
                complete = False
                return '>' + raw
            return '>' + html.escape(target, quote=False)
        converted = re.sub(r'>([^<]*)(?=<|$)', rich_chunk, source)
        if complete and converted != source: manual[source] = converted
    manual['Click\nfor\nPreview'] = '点击\n预览'
    warning = ('A valid PostgreSQL CMS connection could not be established.  Several Daz Studio features that require a valid PostgreSQL CMS connection, such as context aware content views and loading content installed using the Daz Connect service, will not be available.\nCheck any network, anti-virus, anti-malware, anti-ransomware, and/or firewall settings for potential conflicts.')
    manual[warning] = '无法建立有效的 PostgreSQL 内容管理服务连接。依赖该连接的部分 Daz Studio 功能将不可用，包括根据上下文显示内容，以及加载通过 Daz Connect 安装的内容。\n请检查网络、防病毒、防恶意软件、防勒索软件及防火墙设置是否存在冲突。'
    for source in inventory:
        normalized = re.sub(r'\.{3}$|…$', '', source.strip().replace('&', '')).strip()
        if normalized in manual:
            accepted[source] = manual[normalized]
            origins[source] = 'DAZ terminology review'
    for source, target in manual.items():
        if not re.search('[A-Za-z]', source): continue
        if placeholders(source) != placeholders(target):
            raise ValueError(f'Placeholder mismatch: {source}')
        accepted[source] = target
        origins[source] = 'DAZ terminology review'
    write(ROOT / 'source/translations/dictionary_ui_zh.json', {
        'schema': 'sp-translation-v1', 'language': 'zh-CN', 'id': 'daz-studio-ui',
        'translations': dict(sorted(accepted.items()))})
    write(ROOT / 'source/review/ui_provenance.json', origins)
    qt_pairs: dict[str, set[str]] = {}
    for name in ['qtbase', 'qtdeclarative', 'qtwebengine']:
        source = SDK / f'translations/{name}_zh_CN.qm'
        ts = ROOT / f'build/extraction/{name}_zh_CN.ts'
        subprocess.run([str(SDK / 'bin/lconvert.exe'), '-i', str(source), '-o', str(ts)], check=True)
        for message in ET.parse(ts).iter('message'):
            en, zh = message.find('source'), message.find('translation')
            if en is None or zh is None or list(zh) or zh.get('type') in {'unfinished', 'vanished', 'obsolete'}:
                continue
            a, b = en.text or '', zh.text or ''
            if a and b and placeholders(a) == placeholders(b):
                qt_pairs.setdefault(a, set()).add(b)
    qt = {source: next(iter(targets)) for source, targets in qt_pairs.items() if len(targets) == 1}
    write(ROOT / 'source/translations/dictionary_qm_zh.json', {
        'schema': 'sp-translation-v1', 'language': 'zh-CN', 'id': 'qt6-official',
        'translations': dict(sorted(qt.items()))})
    pending = {key: value for key, value in inventory.items()
               if key not in accepted and key not in qt and re.search('[a-zA-Z]{3}', key)}
    write(ROOT / 'source/review/uncovered_candidates.json', pending)
    print(json.dumps({'daz_entries': len(accepted), 'manual_entries': len(manual),
                      'qt_qm_entries': len(qt), 'unreviewed_candidates': len(pending)}))


if __name__ == '__main__':
    main()
