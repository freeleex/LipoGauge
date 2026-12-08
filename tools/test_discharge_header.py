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


if __name__ == "__main__":
    unittest.main()
