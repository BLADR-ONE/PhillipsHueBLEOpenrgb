# SPDX-License-Identifier: GPL-2.0-or-later
import argparse
import unittest

from hue_openrgb.probe import _brightness, _coordinate, build_parser


class ProbeArgumentTests(unittest.TestCase):
    def test_brightness_accepts_hueble_range(self) -> None:
        self.assertEqual(_brightness("1"), 1)
        self.assertEqual(_brightness("254"), 254)

    def test_brightness_rejects_power_off_value(self) -> None:
        with self.assertRaises(argparse.ArgumentTypeError):
            _brightness("0")

    def test_xy_rejects_coordinates_outside_unit_range(self) -> None:
        with self.assertRaises(argparse.ArgumentTypeError):
            _coordinate("1.1")

    def test_power_command_parses(self) -> None:
        args = build_parser().parse_args(["set-power", "AA:BB", "on"])
        self.assertEqual(args.command, "set-power")
        self.assertEqual(args.state, "on")


if __name__ == "__main__":
    unittest.main()
