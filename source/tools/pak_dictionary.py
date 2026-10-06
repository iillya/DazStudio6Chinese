"""Extract Chromium DataPack v4/v5 locale text, including aliased IDs.

Format reference: Chromium tools/grit/grit/format/data_pack.py.
The input locale pack is read-only; translations are matched by source text,
never by IDs belonging to a different Chromium build.
"""
from __future__ import annotations

import gzip
import json
import re
import struct
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HOST_PAK = Path(r'C:\Program Files\DAZ 3D\DAZStudio6\translations\qtwebengine_locales\en-US.pak')


def read_pack(path: Path) -> tuple[dict[int, str], dict]:
    data = path.read_bytes()
    if len(data) < 9:
        raise ValueError('Truncated pack header')
    version = struct.unpack_from('<I', data)[0]
    if version == 4:
        count, encoding = struct.unpack_from('<IB', data, 4)
        aliases, header = 0, 9
        entry_format, alias_format = '<HI', '<HH'
    elif version == 5 and len(data) >= 12:
        encoding, count, aliases = struct.unpack_from('<B3xHH', data, 4)
        header = 12
        entry_format, alias_format = '<HI', '<HH'
        expected = header + (count + 1) * 6 + aliases * 4
        # Recent local Edge packs retain version 5 but use 32-bit IDs/counts.
        # Recognize that variant only when its first data offset proves the
        # index layout; never reuse IDs between different browser builds.
        if len(data) >= 24 and struct.unpack_from('<I', data, 14)[0] != expected:
            wide_count, wide_aliases = struct.unpack_from('<II', data, 8)
            wide_boundary = 16 + (wide_count + 1) * 8 + wide_aliases * 8
            if wide_boundary <= len(data) and struct.unpack_from('<I', data, 20)[0] == wide_boundary:
                count, aliases, header = wide_count, wide_aliases, 16
                entry_format, alias_format = '<II', '<II'
    else:
        raise ValueError(f'Unsupported DataPack version {version}')
    codec = {1: 'utf-8', 2: 'utf-16-le'}.get(encoding)
    if codec is None:
        raise ValueError('Pack contains binary data, not a text locale')
    entry_size, alias_size = struct.calcsize(entry_format), struct.calcsize(alias_format)
    boundary = header + (count + 1) * entry_size + aliases * alias_size
    if boundary > len(data):
        raise ValueError('Truncated resource index')
    entries = [struct.unpack_from(entry_format, data, header + i * entry_size) for i in range(count + 1)]
    texts = {}
    compressed = []
    for i, (identifier, offset) in enumerate(entries[:-1]):
        end = entries[i + 1][1]
        if identifier in texts or not boundary <= offset <= end <= len(data):
            raise ValueError('Invalid resource offset or duplicate ID')
        payload = data[offset:end]
        if payload.startswith(b'\x1f\x8b'):
            payload = gzip.decompress(payload)
            compressed.append(identifier)
        texts[identifier] = payload.decode(codec)
    for i in range(aliases):
        identifier, index = struct.unpack_from(alias_format, data, header + (count + 1) * entry_size + i * alias_size)
        if index >= count or identifier in texts:
            raise ValueError('Invalid alias')
        texts[identifier] = texts[entries[index][0]]
    return texts, {'version': version, 'index_bits': 32 if header == 16 else 16,
                   'encoding': codec, 'canonical_resources': count, 'aliases': aliases,
                   'gzip_resources': compressed,
                   'total_ids': len(texts), 'unique_texts': len(set(texts.values()))}


def main() -> None:
    texts, metadata = read_pack(HOST_PAK)
    destination = ROOT / 'source/review'
    destination.mkdir(parents=True, exist_ok=True)
    (destination / 'webengine_en_US_resources.json').write_text(json.dumps({
        'source': str(HOST_PAK), **metadata, 'resources': texts}, ensure_ascii=False, indent=2), encoding='utf-8')
    bilingual: dict[str, set[str]] = {}
    edge = Path(r'C:\Program Files (x86)\Microsoft\Edge\Application')
    for folder in sorted(edge.glob('*/Locales')):
        en, zh = folder / 'en-US.pak', folder / 'zh-CN.pak'
        if not en.is_file() or not zh.is_file():
            continue
        english, _ = read_pack(en)
        chinese, _ = read_pack(zh)
        for identifier, source in english.items():
            target = chinese.get(identifier, '')
            if target and re.search('[\u3400-\u9fff]', target):
                # Positional placeholders must survive source-text reuse.
                if Counter(re.findall(r'\$\d+|%\d+', source)) == Counter(re.findall(r'\$\d+|%\d+', target)):
                    bilingual.setdefault(source, set()).add(target)
    translations = {source: next(iter(bilingual[source])) for source in set(texts.values())
                    if source in bilingual and len(bilingual[source]) == 1}
    pending = {source: '' for source in sorted(set(texts.values())) if source not in translations and re.search('[A-Za-z]', source)}
    (destination / 'webengine_reused_zh.json').write_text(json.dumps({
        'schema': 'sp-translation-v1', 'language': 'zh-CN',
        'description': 'Same-build bilingual locale pairs, reused only on exact English text with unique Chinese values.',
        'translations': dict(sorted(translations.items()))}, ensure_ascii=False, indent=2), encoding='utf-8')
    (destination / 'webengine_pending_zh.json').write_text(json.dumps(pending, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps({**metadata, 'reused_translations': len(translations), 'pending_english_texts': len(pending)}, ensure_ascii=False))
    print('Examples:', [(identifier, value) for identifier, value in texts.items() if value in ('Back', 'Reload', 'Save image as...', 'Copy', 'Paste')][:8])


if __name__ == '__main__':
    main()
