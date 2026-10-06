import gzip
import struct
import sys
import tempfile
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from pak_dictionary import read_pack, HOST_PAK


class LocalePackTests(unittest.TestCase):
    def read(self, data):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'test.pak'
            path.write_bytes(data)
            return read_pack(path)

    def test_alias_and_utf8(self):
        payload = '保存'.encode('utf-8')
        data = struct.pack('<IB3xHH', 5, 1, 1, 1)
        data += struct.pack('<HIHIHH', 7, 28, 0, 28 + len(payload), 19, 0) + payload
        words, meta = self.read(data)
        self.assertEqual(words, {7: '保存', 19: '保存'})
        self.assertEqual(meta['aliases'], 1)

    def test_compressed_resource(self):
        payload = gzip.compress(b'Example')
        data = struct.pack('<IB3xHHHIHI', 5, 1, 1, 0, 7, 24, 0, 24 + len(payload)) + payload
        words, meta = self.read(data)
        self.assertEqual(words[7], 'Example')
        self.assertEqual(meta['gzip_resources'], [7])

    def test_invalid_alias(self):
        data = struct.pack('<IB3xHHHIHIHH', 5, 1, 1, 1, 7, 28, 0, 29, 19, 1) + b'x'
        with self.assertRaisesRegex(ValueError, 'alias'):
            self.read(data)

    def test_out_of_bounds(self):
        data = struct.pack('<IB3xHHHIHI', 5, 1, 1, 0, 7, 24, 0, 9000) + b'x'
        with self.assertRaisesRegex(ValueError, 'offset'):
            self.read(data)

    def test_real_pack(self):
        words, meta = read_pack(HOST_PAK)
        self.assertEqual(meta['total_ids'], 12592)
        self.assertEqual(words[410], 'Back')
        self.assertEqual(words[418], 'Reload')
        self.assertIn('<!DOCTYPE html>', words[35120])


if __name__ == '__main__':
    unittest.main()
