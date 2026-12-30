import struct
import tempfile
import unittest
from pathlib import Path

from jlg2log import MAGIC, REC, convert


class ConvertTest(unittest.TestCase):
    def test_convert(self):
        def rec(t, can_id, kind, data):
            return REC.pack(t, can_id, kind, len(data), data.ljust(8, b"\0"))

        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "L0000001.JLG"
            path.write_bytes(
                MAGIC
                + rec(10000, 0x118, 0, b"\x01\x02")
                + rec(20000, 0, 1, struct.pack("<IH", 1_800_000_000, 500))
                + rec(30000, (1 << 31) | 0x1ABCDE, 0, b"\xff")
                + rec(30000, 0, 2, struct.pack("<ii", 525200000, 134050000))
                + b"rest"
            )
            log, csv = convert(path)
            self.assertEqual(
                log.read_text().splitlines(),
                ["(1799999999.500000) can0 118#0102",
                 "(1800000001.500000) can0 001ABCDE#FF"],
            )
            self.assertIn("52.5200000,13.4050000", csv.read_text())


if __name__ == "__main__":
    unittest.main()
