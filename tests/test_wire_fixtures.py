"""Verify fixed golden header literals against the Python DL02 implementation."""
import json, hashlib, sys, unittest
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'desktop'))
import secure_lab as lab
class Golden(unittest.TestCase):
    def test_headers(self):
        f = json.loads((ROOT/'protocol/fixtures/dl02-headers.json').read_text())
        self.assertEqual(lab.HEADER.size, f['header_bytes'])
        self.assertEqual(lab.ALPN, f['alpn'])
        for item in f['frames']:
            raw = bytes.fromhex(item['header_hex'])
            self.assertEqual(lab.HEADER.pack(lab.MAGIC, item['op'], 0,
                item['seq'], item['payload_bytes'], bytes(range(32))), raw)
            self.assertEqual(lab.HEADER.unpack(raw), (lab.MAGIC, item['op'], 0,
                item['seq'], item['payload_bytes'], bytes(range(32))))
        self.assertEqual(hashlib.sha256(b''.join(lab.pattern(i) for i in range(3))).hexdigest(), f['probe_sha256'])
