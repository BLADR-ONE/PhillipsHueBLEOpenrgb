# SPDX-License-Identifier: GPL-2.0-or-later
import asyncio
import json
import logging
import tempfile
import unittest
from pathlib import Path

from unittest import mock

from hue_openrgb.sync import (
    SyncConfig,
    TargetState,
    _RedactingFilter,
    _active_mode_name,
    _create_hue_light,
    _redact,
    describe_sources,
    describe_target,
    run,
    source_colors,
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
    name = "Fake Device"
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


class Zone:
    def __init__(self, colors: list[Color]) -> None:
        self.colors = colors


class BlackDevice:
    name = "Black Device"
    colors = [Color(0, 0, 0), Color(0, 0, 0)]
    zones = []


class BlackClient:
    def __init__(self) -> None:
        self.devices = [BlackDevice()]

    def update(self) -> None:
        pass


class ZonedDevice:
    name = "Zoned Device"
    colors = [Color(255, 255, 255)]
    zones = [Zone([Color(255, 0, 0)])]


class ZonedClient:
    devices = [ZonedDevice()]

    def update(self) -> None:
        pass


class SyncTests(unittest.TestCase):
    def test_duplicate_target_does_not_write_twice(self) -> None:
        config = SyncConfig("127.0.0.1", 6742, 0, None, "example-address", 1.0, 1.0)
        light = Light()
        first_light, target = asyncio.run(sync_once(Client(), config, light, None))
        second_light, _ = asyncio.run(sync_once(Client(), config, first_light, target))
        self.assertIs(second_light, light)
        self.assertEqual(len(light.calls), 1)

    def test_dry_run_performs_no_hue_write(self) -> None:
        config = SyncConfig("127.0.0.1", 6742, 0, None, "example-address", 1.0, 1.0)
        light = Light()
        returned_light, target = asyncio.run(sync_once(Client(), config, light, None, True))
        self.assertEqual(light.calls, [])
        self.assertFalse(target.is_off)

    def test_dry_run_does_not_connect_when_no_light_exists(self) -> None:
        config = SyncConfig("127.0.0.1", 6742, 0, None, "example-address", 1.0, 1.0)
        light, _ = asyncio.run(sync_once(Client(), config, None, None, True))
        self.assertIsNone(light)

    def test_dry_run_reports_even_when_target_unchanged(self) -> None:
        config = SyncConfig("127.0.0.1", 6742, 0, None, "example-address", 1.0, 1.0)
        _, target = asyncio.run(sync_once(Client(), config, None, None, True))
        with self.assertLogs("hue_openrgb.sync", level="INFO") as captured:
            asyncio.run(sync_once(Client(), config, None, target, True))
        self.assertTrue(any("dry-run:" in message for message in captured.output))

    def test_black_source_turns_bulb_off(self) -> None:
        config = SyncConfig("127.0.0.1", 6742, 0, None, "example-address", 1.0, 1.0)
        light = Light()
        _, target = asyncio.run(sync_once(BlackClient(), config, light, None))
        self.assertEqual(light.calls, [("power", False)])
        self.assertTrue(target.is_off)

    def test_bluetooth_address_is_never_logged(self) -> None:
        sentinel = "AA:BB:CC:DD:EE:FF"
        config = SyncConfig("127.0.0.1", 6742, 0, None, sentinel, 1.0, 1.0)
        with self.assertLogs("hue_openrgb.sync", level="DEBUG") as captured:
            asyncio.run(sync_once(Client(), config, Light(), None))
        for message in captured.records:
            self.assertNotIn(sentinel, message.getMessage())

    def test_zone_selection_is_logged_as_the_index(self) -> None:
        config = SyncConfig("127.0.0.1", 6742, 0, 0, "example-address", 1.0, 1.0)
        with self.assertLogs("hue_openrgb.sync", level="DEBUG") as captured:
            source_colors(ZonedClient(), config)
        self.assertTrue(any("zone 0" in message for message in captured.output))
        config_all = SyncConfig("127.0.0.1", 6742, 0, None, "example-address", 1.0, 1.0)
        with self.assertLogs("hue_openrgb.sync", level="DEBUG") as captured:
            source_colors(ZonedClient(), config_all)
        self.assertTrue(any("zone all" in message for message in captured.output))


class DescribeTargetTests(unittest.TestCase):
    def test_off_target_is_described_as_off(self) -> None:
        self.assertEqual(describe_target(TargetState()), "off")

    def test_color_target_is_described_with_xy_and_brightness(self) -> None:
        self.assertEqual(describe_target(TargetState(0.1, 0.2, 5)), "xy=(0.1, 0.2) brightness=5")


class TwoDeviceClient:
    def __init__(self) -> None:
        first = Device()
        first.name = "First Device"
        first.colors = [Color(255, 0, 0)]
        second = Device()
        second.name = "Second Device"
        second.colors = [Color(0, 0, 255)]
        self.devices = [first, second]

    def update(self) -> None:
        pass


class TwoDeviceTwoNameClient:
    def __init__(self) -> None:
        first = Device()
        first.name = "Twin"
        first.colors = [Color(255, 0, 0)]
        second = Device()
        second.name = "Twin"
        second.colors = [Color(0, 0, 255)]
        self.devices = [first, second]

    def update(self) -> None:
        pass


class TwoZoneClient:
    def __init__(self) -> None:
        device = Device()
        device.name = "Zoned Source"
        zone_a = Zone([Color(0, 255, 0)])
        zone_a.name = "Alpha"
        zone_b = Zone([Color(0, 0, 255)])
        zone_b.name = "Beta"
        device.colors = []
        device.zones = [zone_a, zone_b]
        self.devices = [device]

    def update(self) -> None:
        pass


class CaseNameClient:
    def __init__(self) -> None:
        device = Device()
        device.name = "Keyboard"
        device.colors = [Color(255, 0, 0)]
        self.devices = [device]

    def update(self) -> None:
        pass


class Mode:
    def __init__(self, name: str) -> None:
        self.name = name


class DescribeDevice:
    name = "Keyboard"
    colors = [Color(255, 0, 0)]
    modes = [Mode("Direct")]
    active_mode = 0
    zones = [
        (lambda zone: (setattr(zone, "name", "Main"), zone)[1])(Zone([Color(255, 0, 0)]))
    ]


class DescribeClient:
    def __init__(self) -> None:
        self.devices = [DescribeDevice()]
        self.update_calls = 0

    def update(self) -> None:
        self.update_calls += 1


class EmptyDevice:
    name = "Empty"
    colors = []
    modes = [Mode("Direct")]
    active_mode = 0
    zones = []


class EmptyClient:
    def __init__(self) -> None:
        self.devices = [EmptyDevice()]

    def update(self) -> None:
        pass


class TwoColorDevice:
    name = "Gradient"
    colors = [Color(0, 0, 0), Color(255, 255, 255)]
    modes = [Mode("Direct")]
    active_mode = 0
    zones = []


class RainbowDevice:
    name = "Keyboard"
    colors = [Color(255, 0, 0)]
    modes = [Mode("Rainbow Wave")]
    active_mode = 0
    zones = [
        (lambda zone: (setattr(zone, "name", "Main"), zone)[1])(Zone([Color(255, 0, 0)]))
    ]


class RainbowClient:
    def __init__(self) -> None:
        self.devices = [RainbowDevice()]

    def update(self) -> None:
        pass


class StaticDevice:
    name = "Strip"
    colors = [Color(255, 0, 0)]
    modes = [Mode("Static")]
    active_mode = 0
    zones = []


class StaticClient:
    def __init__(self) -> None:
        self.devices = [StaticDevice()]

    def update(self) -> None:
        pass


class LowercaseDirectDevice:
    name = "Strip"
    colors = [Color(255, 0, 0)]
    modes = [Mode("direct")]
    active_mode = 0
    zones = []


class LowercaseDirectClient:
    def __init__(self) -> None:
        self.devices = [LowercaseDirectDevice()]

    def update(self) -> None:
        pass


class NoModesDevice:
    name = "Strip"
    colors = [Color(255, 0, 0)]
    modes = []
    active_mode = 0
    zones = []


class NoModesClient:
    def __init__(self) -> None:
        self.devices = [NoModesDevice()]

    def update(self) -> None:
        pass


class MultiModeDevice:
    name = "Strip"
    colors = [Color(255, 0, 0)]
    modes = [Mode("Direct"), Mode("Breathing"), Mode("Rainbow Wave")]
    active_mode = 2
    zones = []


class MultiModeClient:
    def __init__(self) -> None:
        self.devices = [MultiModeDevice()]

    def update(self) -> None:
        pass


class TwoColorClient:
    def __init__(self) -> None:
        self.devices = [TwoColorDevice()]

    def update(self) -> None:
        pass


def _config(**overrides: object) -> SyncConfig:
    kwargs: dict[str, object] = {
        "openrgb_host": "127.0.0.1",
        "openrgb_port": 6742,
        "device_index": 0,
        "zone_index": None,
        "hue_address": "example-address",
        "interval_seconds": 1.0,
        "brightness_scale": 1.0,
        "device_name": None,
        "zone_name": None,
    }
    kwargs.update(overrides)
    return SyncConfig(**kwargs)  # type: ignore[arg-type]


class NameSelectionTests(unittest.TestCase):
    def test_device_name_beats_device_index(self) -> None:
        client = TwoDeviceClient()
        config = _config(device_index=0, device_name="Second Device")
        self.assertEqual(source_colors(client, config), [(0, 0, 255)])

    def test_zone_name_beats_zone_index(self) -> None:
        client = TwoZoneClient()
        config = _config(zone_index=0, zone_name="Beta")
        self.assertEqual(source_colors(client, config), [(0, 0, 255)])

    def test_unmatched_device_name_lists_available_names(self) -> None:
        client = TwoDeviceClient()
        config = _config(device_name="Missing")
        with self.assertRaisesRegex(ValueError, "was not found") as context:
            source_colors(client, config)
        self.assertIn("First Device", str(context.exception))
        self.assertIn("Second Device", str(context.exception))

    def test_unmatched_zone_name_raises(self) -> None:
        client = TwoZoneClient()
        config = _config(zone_name="Missing")
        with self.assertRaisesRegex(ValueError, "was not found"):
            source_colors(client, config)

    def test_duplicate_device_name_raises(self) -> None:
        client = TwoDeviceTwoNameClient()
        config = _config(device_name="Twin")
        with self.assertRaisesRegex(ValueError, "use an index instead"):
            source_colors(client, config)

    def test_out_of_range_device_index_keeps_original_message(self) -> None:
        client = TwoDeviceClient()
        config = _config(device_index=5)
        with self.assertRaisesRegex(ValueError, "is unavailable"):
            source_colors(client, config)

    def test_name_matching_is_case_sensitive(self) -> None:
        client = CaseNameClient()
        config = _config(device_name="keyboard")
        with self.assertRaisesRegex(ValueError, "was not found"):
            source_colors(client, config)


class NameConfigValidationTests(unittest.TestCase):
    def test_device_name_is_stripped(self) -> None:
        config = validate_config(
            {"hue": {"address": "x"}, "openrgb": {"device_name": "  Keyboard  "}}
        )
        self.assertEqual(config.device_name, "Keyboard")

    def test_names_default_to_none(self) -> None:
        config = validate_config({"hue": {"address": "x"}})
        self.assertIsNone(config.device_name)
        self.assertIsNone(config.zone_name)

    def test_blank_device_name_is_rejected(self) -> None:
        with self.assertRaisesRegex(ValueError, "device_name"):
            validate_config({"hue": {"address": "x"}, "openrgb": {"device_name": "  "}})
        with self.assertRaisesRegex(ValueError, "device_name"):
            validate_config({"hue": {"address": "x"}, "openrgb": {"device_name": 123}})

    def test_blank_zone_name_is_rejected(self) -> None:
        with self.assertRaisesRegex(ValueError, "zone_name"):
            validate_config({"hue": {"address": "x"}, "openrgb": {"zone_name": ""}})


class DescribeSourcesTests(unittest.TestCase):
    def test_device_and_zone_lines(self) -> None:
        self.assertEqual(
            describe_sources(DescribeClient()),
            [
                "device 0: 'Keyboard' leds=1 zones=1 mode='Direct' average=(255, 0, 0)",
                "  zone 0: 'Main' leds=1 average=(255, 0, 0)",
            ],
        )

    def test_empty_device_renders_none_average(self) -> None:
        self.assertEqual(describe_sources(EmptyClient()), ["device 0: 'Empty' leds=0 zones=0 mode='Direct' average=none"])

    def test_does_not_call_update(self) -> None:
        client = DescribeClient()
        describe_sources(client)
        self.assertEqual(client.update_calls, 0)

    def test_average_is_across_all_leds(self) -> None:
        self.assertEqual(
            describe_sources(TwoColorClient()),
            ["device 0: 'Gradient' leds=2 zones=0 mode='Direct' average=(127, 127, 127)"],
        )

    def test_non_direct_mode_warns_before_zone_lines(self) -> None:
        self.assertEqual(
            describe_sources(RainbowClient()),
            [
                "device 0: 'Keyboard' leds=1 zones=1 mode='Rainbow Wave' average=(255, 0, 0)",
                "  ! mode 'Rainbow Wave' is not a direct-colour mode; the reported colour may not match what the device displays",
                "  zone 0: 'Main' leds=1 average=(255, 0, 0)",
            ],
        )

    def test_static_mode_does_not_warn(self) -> None:
        self.assertEqual(
            describe_sources(StaticClient()),
            ["device 0: 'Strip' leds=1 zones=0 mode='Static' average=(255, 0, 0)"],
        )

    def test_lowercase_direct_mode_does_not_warn(self) -> None:
        self.assertEqual(
            describe_sources(LowercaseDirectClient()),
            ["device 0: 'Strip' leds=1 zones=0 mode='direct' average=(255, 0, 0)"],
        )

    def test_missing_modes_renders_unknown_and_warns(self) -> None:
        self.assertEqual(
            describe_sources(NoModesClient()),
            [
                "device 0: 'Strip' leds=1 zones=0 mode='unknown' average=(255, 0, 0)",
                "  ! mode 'unknown' is not a direct-colour mode; the reported colour may not match what the device displays",
            ],
        )

    def test_active_mode_indexes_into_modes(self) -> None:
        self.assertEqual(
            describe_sources(MultiModeClient()),
            [
                "device 0: 'Strip' leds=1 zones=0 mode='Rainbow Wave' average=(255, 0, 0)",
                "  ! mode 'Rainbow Wave' is not a direct-colour mode; the reported colour may not match what the device displays",
            ],
        )

    def test_negative_active_mode_is_unknown(self) -> None:
        device = DescribeDevice()
        device.modes = [Mode("Direct"), Mode("Breathing")]
        device.active_mode = -1
        self.assertEqual(_active_mode_name(device), "unknown")

    def test_out_of_range_active_mode_is_unknown(self) -> None:
        device = DescribeDevice()
        device.modes = [Mode("Direct"), Mode("Breathing")]
        device.active_mode = 5
        self.assertEqual(_active_mode_name(device), "unknown")



from unittest import mock

from hue_openrgb.sync import _create_hue_light, _redact, run


class RedactionTests(unittest.TestCase):
    def test_mac_address_is_redacted(self) -> None:
        self.assertEqual(
            _redact("Hue bulb 'Aa:bb:cC:Dd:eE:ff' was not found"),
            "Hue bulb '<address>' was not found",
        )

    def test_uuid_form_address_is_redacted(self) -> None:
        self.assertEqual(
            _redact("failed for 12345678-1234-5678-1234-567812345678"),
            "failed for <address>",
        )

    def test_lowercase_and_mixed_case_addresses_are_redacted(self) -> None:
        self.assertEqual(
            _redact("aa:bb:cc:dd:ee:ff and Aa:bb:cc:Dd:ee:ff"),
            "<address> and <address>",
        )

    def test_text_without_an_address_passes_through(self) -> None:
        text = "Connection to 127.0.0.1:6742 refused for device 'Keyboard'"
        self.assertEqual(_redact(text), text)

    def test_multiple_addresses_are_all_redacted(self) -> None:
        self.assertEqual(
            _redact("Aa:bb:cC:Dd:eE:ff lost then 12345678-1234-5678-1234-567812345678 lost"),
            "<address> lost then <address> lost",
        )


class RedactingFilterTests(unittest.TestCase):
    def _make_record(self, msg: object, args: object = None) -> logging.LogRecord:
        return logging.LogRecord("bleak", logging.INFO, "bleak.py", 1, msg, args, None)

    def test_filter_redacts_address_in_message(self) -> None:
        record = self._make_record("Hue bulb 'AA:BB:CC:DD:EE:FF' was not found")
        self.assertTrue(_RedactingFilter().filter(record))
        self.assertNotIn("AA:BB:CC:DD:EE:FF", record.msg)
        self.assertIn("<address>", record.msg)

    def test_filter_redacts_lazy_percent_s_argument(self) -> None:
        record = self._make_record("Connecting to device @ %s", ("AA:BB:CC:DD:EE:FF",))
        self.assertTrue(_RedactingFilter().filter(record))
        self.assertNotIn("AA:BB:CC:DD:EE:FF", record.getMessage())
        self.assertIn("<address>", record.getMessage())

    def test_filter_returns_true_and_leaves_clean_record_unchanged(self) -> None:
        record = self._make_record("Sync iteration failed: no LED colors", ("Keyboard",))
        self.assertTrue(_RedactingFilter().filter(record))
        self.assertEqual(record.msg, "Sync iteration failed: no LED colors")
        self.assertEqual(record.args, ("Keyboard",))


class FailingOpenRGBClient:
    def __init__(self, host: str, port: int) -> None:
        pass

    def update(self) -> None:
        raise RuntimeError("Hue bulb 'AA:BB:CC:DD:EE:FF' was not found")


class RunFailureRedactionTests(unittest.TestCase):
    def _run_once(self) -> None:
        config = SyncConfig("127.0.0.1", 6742, 0, None, "AA:BB:CC:DD:EE:FF", 1.0, 1.0)
        with mock.patch("openrgb.OpenRGBClient", FailingOpenRGBClient):
            with self.assertRaises(RuntimeError):
                asyncio.run(run(config, True))

    def test_run_failure_log_contains_no_address(self) -> None:
        sentinel = "AA:BB:CC:DD:EE:FF"
        with self.assertLogs("hue_openrgb.sync", level="DEBUG") as captured:
            self._run_once()
        messages = [record.getMessage() for record in captured.records]
        for message in messages:
            self.assertNotIn(sentinel, message)
        self.assertTrue(any("<address>" in message for message in messages))

    def test_run_failure_log_keeps_diagnosable_text(self) -> None:
        with self.assertLogs("hue_openrgb.sync", level="DEBUG") as captured:
            self._run_once()
        messages = [record.getMessage() for record in captured.records]
        self.assertTrue(any("was not found" in message for message in messages))


class HueLightNotFoundTests(unittest.TestCase):
    def test_not_found_message_contains_no_address(self) -> None:
        sentinel = "AA:BB:CC:DD:EE:FF"
        with mock.patch(
            "bleak.BleakScanner.find_device_by_address",
            new=mock.AsyncMock(return_value=None),
        ):
            with self.assertRaises(RuntimeError) as context:
                asyncio.run(_create_hue_light(sentinel))
        self.assertNotIn(sentinel, str(context.exception))
        self.assertIn("not found", str(context.exception))

if __name__ == "__main__":
    unittest.main()
