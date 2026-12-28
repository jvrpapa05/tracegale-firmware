#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""The sizes that a board survey reads from a build's log: the application's own, in whatever unit the linker prints."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import survey_report  # noqa: E402

TABLE = """Memory region         Used Size  Region Size  %age Used
           FLASH:  {flash}        64 KB     39.79%
             RAM:  {ram}       256 KB      8.95%
"""


def link(flash, ram, name="zephyr/zephyr.elf"):
    return f"[9/9] Linking C executable {name}\n" + TABLE.format(flash=flash, ram=ram)


class Sizes(unittest.TestCase):
    def test_one_image(self):
        self.assertEqual(survey_report.sizes(link("21316 B", "4352 B"), "hello"), (21316, 4352))

    def test_the_secure_firmware_comes_first(self):
        log = "[5/8] Performing build step for 'hello'\n[14/189] Performing build step for 'tfm'\n" + link("26080 B", "23456 B", "bin/bl2.axf") \
            + link("129336 B", "53104 B", "bin/tfm_s.axf") + link("21316 B", "4352 B")
        self.assertEqual(survey_report.sizes(log, "hello"), (21316, 4352))

    def test_a_bootloader_before_or_after(self):
        boot = "[6/16] Performing build step for 'mcuboot'\n" + link("30324 B", "9000 B")
        app = "[11/16] Performing build step for 'connect'\n" + link("311160 B", "80000 B")
        self.assertEqual(survey_report.sizes(boot + app, "connect"), (311160, 80000))
        self.assertEqual(survey_report.sizes(app + boot, "connect"), (311160, 80000))

    def test_round_sizes(self):
        self.assertEqual(survey_report.sizes(link("192 KB", "1 MB"), "hello"), (192 * 1024, 1024 * 1024))

    def test_code_that_runs_from_ram(self):
        self.assertEqual(survey_report.sizes("[9/9] Linking C executable zephyr/zephyr.elf\nMemory region  Used Size\n  RAM:  24564 B  96 KB  24.99%\n", "hello"),
                         (None, 24564))


if __name__ == "__main__":
    unittest.main()
