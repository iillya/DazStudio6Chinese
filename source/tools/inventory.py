"""Read DAZ installation resources without loading host code or changing assets."""
from __future__ import annotations

import hashlib
import json
import re
import struct
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HOST = Path(r'C:\Program Files\DAZ 3D\DAZStudio6')
OUTPUT = ROOT / 'build/extraction'


def pe_sections(data: bytes) -> list[tuple[str, int, int, int, int]]:
    nt = struct.unpack_from('<I', data, 0x3C)[0]
    if data[nt:nt + 4] != b'PE\0\0':
        raise ValueError('Not a PE image')
    count = struct.unpack_from('<H', data, nt + 6)[0]
    offset = nt + 24 + struct.unpack_from('<H', data, nt + 20)[0]
    sections = []
    for i in range(count):
        entry = offset + 40 * i
        name = data[entry:entry + 8].rstrip(b'\0').decode('ascii')
        virtual_size, rva, size, raw = struct.unpack_from('<IIII', data, entry + 8)
        sections.append((name, rva, virtual_size, raw, size))
    return sections


def main() -> None:
    OUTPUT.mkdir(parents=True, exist_ok=True)
    files = [HOST / name for name in ('DAZStudio.exe', 'DzCore.dll', 'Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll', 'Qt6Qml.dll', 'Qt6Quick.dll', 'Qt6QuickWidgets.dll')]
    baseline = OUTPUT / 'host_hashes.json'
    hashes = {path.name: hashlib.sha256(path.read_bytes()).hexdigest() for path in files}
    if baseline.exists() and json.loads(baseline.read_text(encoding='utf-8')) != hashes:
        raise RuntimeError('Host files differ from the original baseline; review the installation before using this inventory.')
    inventory: dict[str, set[str]] = {}

    def add(text: str, origin: str) -> None:
        text = text.strip()
        if not text or len(text) > 2400 or not re.search('[A-Za-z]', text):
            return
        inventory.setdefault(text, set()).add(origin)

    for path in HOST.rglob('*'):
        if 'ChineseLauncher' in path.relative_to(HOST).parts:
            continue
        if path.suffix.lower() not in ('.ui', '.dsx', '.dsa'):
            continue
        origin = str(path.relative_to(HOST))
        if path.suffix.lower() == '.dsa':
            source = path.read_text(encoding='utf-8-sig', errors='replace')
            for match in re.finditer(r'\b(?:text|qsTr)\s*\(\s*"((?:[^"\\]|\\.)*)"\s*\)', source):
                try:
                    add(json.loads('"' + match.group(1) + '"'), origin)
                except json.JSONDecodeError:
                    pass
            continue
        try:
            tree = ET.parse(path)
        except ET.ParseError:
            continue
        for node in tree.iter():
            if node.tag == 'string' and node.get('notr') != 'true':
                add(node.text or '', origin)
            for key in ('Label', 'label', 'Title', 'title', 'Text', 'text', 'ToolTip'):
                if key in node.attrib:
                    add(node.attrib[key], origin)

    for path in [HOST / 'DAZStudio.exe', HOST / 'DzCore.dll', *sorted((HOST / 'plugins').rglob('*.dll'))]:
        data = path.read_bytes()
        for name, _, _, raw, size in pe_sections(data):
            if name not in ('.rdata', '.data'):
                continue
            section = data[raw:raw + size]
            strings = [match.group().decode('ascii') for match in re.finditer(rb'[\x20-\x7e]{2,2400}\x00', section)]
            strings += [match.group().decode('utf-16-le').rstrip('\0') for match in re.finditer(rb'(?:[\x20-\x7e]\x00){2,2400}\x00\x00', section)]
            for text in strings:
                text = text.rstrip('\0')
                if not re.fullmatch(r'[A-Za-z &][A-Za-z0-9 &.,:;!?%+*/()\[\]{}<>_\-\n\r\t\'"=|\\]*', text):
                    continue
                if text.startswith(('?', '.', 'http', ':/', '@', 'Dz', 'dz', 'qt_', 'std::')):
                    continue
                # Reject Qt class identifiers, not UI words such as Quit or Quality.
                if re.fullmatch(r'Q[A-Z][A-Za-z0-9_]*', text):
                    continue
                add(text, str(path.relative_to(HOST)))

    (OUTPUT / 'display_inventory.json').write_text(json.dumps({key: sorted(value) for key, value in sorted(inventory.items())}, ensure_ascii=False, indent=2), encoding='utf-8')
    if not baseline.exists():
        baseline.write_text(json.dumps(hashes, indent=2), encoding='utf-8')
    print(f'Inventoried {len(inventory)} candidate strings; includes internal identifiers requiring review.')


if __name__ == '__main__':
    main()
