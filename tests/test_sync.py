import asyncio
import json
import tempfile
import unittest
from pathlib import Path

from hue_openrgb.sync import (
    SyncConfig,
    TargetState,
    average_rgb,
    load_config,
    rgb_to_target,
    sync_once,
    validate_config,
)


class ColorTests(unittest.TestCase):
    def test_average_rgb(self) -> None:
        self.assertEqual(average_rgb([(0, 0, 0), (255, 255, 255)]), (127, 127, 127))

    def test_empty_source_is_rejected(self) -> None:
        with self.assertRaisesRegex(ValueError, "no LED colors"):
            average_rgb([])

    def test_black_becomes_off(self) -> None:
        self.assertEqual(rgb_to_target((0, 0, 0), 1.0), TargetState())

    def test_white_maps_near_d65_and_max_brightness(self) -> None:
        target = rgb_to_target((255, 255, 255), 1.0)
        self.assertAlmostEqual(target.x, 0.3127, places=3)
        self.assertAlmostEqual(target.y, 0.3290, places=3)
        self.assertEqual(target.brightness, 254)

    def test_scale_changes_brightness(self) -> None:
        self.assertEqual(rgb_to_target((255, 0, 0), 0.5).brightness, 127)


class ConfigTests(unittest.TestCase):
    def test_valid_config(self) -> None:
        config = validate_config({"hue": {"address": "example-address"}})
        self.assertEqual(config.openrgb_port, 6742)
        self.assertIsNone(config.zone_index)

    def test_invalid_config(self) -> None:
        with self.assertRaisesRegex(ValueError, "hue.address"):
            validate_config({"hue": {"address": " "}})
        with self.assertRaisesRegex(ValueError, "device_index"):
            validate_config({"hue": {"address": "x"}, "openrgb": {"device_index": -1}})
        with self.assertRaisesRegex(ValueError, "brightness_scale"):
            validate_config({"hue": {"address": "x"}, "sync": {"brightness_scale": 0}})

    def test_load_config(self) -> None:
        with tempfile.NamedTemporaryFile(mode="w", suffix=".json", delete=False) as file:
            json.dump({"hue": {"address": "example-address"}}, file)
            path = Path(file.name)
        try:
            self.assertEqual(load_config(path).hue_address, "example-address")
        finally:
            path.unlink()


class Color:
    def __init__(self, r: int, g: int, b: int) -> None:
        self.red = r
        self.green = g
        self.blue = b


class Device:
    colors = [Color(255, 255, 255)]
    zones = []


class Client:
    devices = [Device()]

    def update(self) -> None:
        pass


class Light:
    def __init__(self) -> None:
        self.calls: list[tuple[object, ...]] = []

    async def set_power(self, value: bool) -> None:
        self.calls.append(("power", value))

    async def set_colour_effect(self, *args: object) -> None:
        self.calls.append(("colour", *args))


class SyncTests(unittest.TestCase):
    def test_duplicate_target_does_not_write_twice(self) -> None:
        config = SyncConfig("127.0.0.1", 6742, 0, None, "example-address", 1.0, 1.0)
        light = Light()
        first_light, target = asyncio.run(sync_once(Client(), config, light, None))
        second_light, _ = asyncio.run(sync_once(Client(), config, first_light, target))
        self.assertIs(second_light, light)
        self.assertEqual(len(light.calls), 1)


if __name__ == "__main__":
    unittest.main()
