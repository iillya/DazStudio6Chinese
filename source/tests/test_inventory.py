"""An installation mismatch must not overwrite the previous extraction."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import inventory


class InventoryTests(unittest.TestCase):
    def test_changed_host_preserves_outputs(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            host, output = root / 'host', root / 'output'
            host.mkdir()
            output.mkdir()
            names = ['DAZStudio.exe', 'DzCore.dll'] + [
                f'Qt6{name}.dll' for name in
                ('Core', 'Gui', 'Widgets', 'Qml', 'Quick', 'QuickWidgets')]
            for name in names:
                (host / name).write_bytes(b'changed host fixture')
            baseline = output / 'host_hashes.json'
            baseline.write_text(json.dumps({name: 'old digest' for name in names}))
            saved = output / 'display_inventory.json'
            saved.write_text('{"previous extraction": ["fixture"]}')
            before = {p.name: p.read_bytes() for p in output.iterdir()}
            with patch.object(inventory, 'HOST', host), patch.object(inventory, 'OUTPUT', output):
                with self.assertRaisesRegex(RuntimeError, 'original baseline'):
                    inventory.main()
            self.assertEqual(before, {p.name: p.read_bytes() for p in output.iterdir()})


if __name__ == '__main__':
    unittest.main()
