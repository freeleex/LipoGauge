"""Tests for tools/discharge_header.py: the header the replay test reads.

Run with: python3 -m unittest discover -s tools -p 'test_*.py'
"""
import tempfile
import unittest
from pathlib import Path

import discharge_header


class SamplesTest(unittest.TestCase):
    def test_reads_the_four_fields_and_skips_comments(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "d.csv"
            path.write_text("# a header\n\n0,4059,0,0\n60,4031,1,0\n")
            self.assertEqual(
                discharge_header.samples(path), [(0, 4059, 0, 0), (60, 4031, 1, 0)]
            )

    def test_rejects_a_line_that_is_not_a_sample(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "d.csv"
            path.write_text("battery 4823 mV corrected 4823 mV 100% usb\n")
            with self.assertRaises(ValueError):
                discharge_header.samples(path)


class HeaderTest(unittest.TestCase):
    def test_checked_in_header_is_what_the_fixtures_produce(self):
        self.assertEqual(discharge_header.OUT.read_text(), discharge_header.header())

    def test_the_five_second_discharge_is_in_the_header(self):
        rows = discharge_header.samples(
            discharge_header.DATA / "discharge-2026-12-08-5s.csv"
        )
        self.assertEqual(1483, len(rows))
        self.assertEqual(5, rows[1][0] - rows[0][0])  # one reading every 5 s
        self.assertIn(
            ("DISCHARGE_2026_12_08_5S", "discharge-2026-12-08-5s.csv"),
            discharge_header.FIXTURES,
        )
        header = discharge_header.header()
        start = header.index("constexpr Sample DISCHARGE_2026_12_08_5S[] = {")
        end = header.index("};", start)
        self.assertEqual(1483, header[start:end].count("    {"))
        self.assertIn(
            "constexpr int DISCHARGE_2026_12_08_5S_COUNT = "
            "sizeof(DISCHARGE_2026_12_08_5S) / sizeof(DISCHARGE_2026_12_08_5S[0]);",
            header,
        )


if __name__ == "__main__":
    unittest.main()
