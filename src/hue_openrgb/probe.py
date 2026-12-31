# SPDX-License-Identifier: GPL-2.0-or-later
"""Command-line probe for direct Bluetooth Philips Hue control."""

from __future__ import annotations

import argparse
import asyncio
import json
import logging
import sys
from typing import Any


def _brightness(value: str) -> int:
    brightness = int(value)
    if not 1 <= brightness <= 254:
        raise argparse.ArgumentTypeError("brightness must be between 1 and 254")
    return brightness


def _coordinate(value: str) -> float:
    coordinate = float(value)
    if not 0.0 <= coordinate <= 1.0:
        raise argparse.ArgumentTypeError("coordinates must be between 0.0 and 1.0")
    return coordinate


def _add_target_argument(parser: argparse.ArgumentParser) -> None:
    parser.add_argument("address", help="Bluetooth address reported by discover or scan")
    parser.add_argument(
        "--timeout",
        type=float,
        default=10.0,
        help="seconds to scan for the bulb before connecting (default: 10)",
    )


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Probe Bluetooth-capable Philips Hue lights through HueBLE."
    )
    parser.add_argument("--debug", action="store_true", help="show BLE and HueBLE logs")
    parser.add_argument("--json", action="store_true", help="emit command results as JSON")
    subparsers = parser.add_subparsers(dest="command", required=True)

    scan = subparsers.add_parser("scan", help="list all nearby Bluetooth LE devices")
    scan.add_argument(
        "--timeout", type=float, default=5.0, help="seconds to scan (default: 5)"
    )

    discover = subparsers.add_parser("discover", help="list nearby Hue BLE lights")
    discover.add_argument(
        "--timeout", type=float, default=5.0, help="seconds to scan (default: 5)"
    )

    inspect = subparsers.add_parser("inspect", help="connect to a Hue bulb and read its state")
    _add_target_argument(inspect)

    power = subparsers.add_parser("set-power", help="set a bulb power state")
    _add_target_argument(power)
    power.add_argument("state", choices=("on", "off"))

    brightness = subparsers.add_parser("set-brightness", help="set bulb brightness")
    _add_target_argument(brightness)
    brightness.add_argument("value", type=_brightness, help="brightness from 1 to 254")

    colour = subparsers.add_parser("set-xy", help="set a bulb CIE 1931 xy color")
    _add_target_argument(colour)
    colour.add_argument("x", type=_coordinate, help="x coordinate from 0.0 to 1.0")
    colour.add_argument("y", type=_coordinate, help="y coordinate from 0.0 to 1.0")

    return parser


def _device_data(device: Any) -> dict[str, str | None]:
    return {"address": device.address, "name": device.name}


def _light_state(light: Any) -> dict[str, Any]:
    return {
        "address": light.address,
        "bluetooth_name": light.name,
        "hue_name": light.name_in_app,
        "manufacturer": light.manufacturer,
        "model": light.model,
        "firmware": light.firmware,
        "zigbee_address": light.zigbee_address,
        "power": light.power_state,
        "brightness": light.brightness,
        "colour_temperature_mired": light.colour_temp,
        "colour_xy": light.colour_xy,
        "supports": {
            "power": light.supports_on_off,
            "brightness": light.supports_brightness,
            "colour_temperature": light.supports_colour_temp,
            "colour_xy": light.supports_colour_xy,
            "effects": light.supports_effects,
        },
    }


def _write_result(value: Any, as_json: bool) -> None:
    if as_json:
        print(json.dumps(value, indent=2, sort_keys=True))
        return

    if isinstance(value, list):
        if not value:
            print("No devices found.")
            return
        for item in value:
            print(f"{item['address']}  {item['name'] or '<unnamed>'}")
        return

    for key, item in value.items():
        if key == "supports":
            print("supports:")
            for capability, supported in item.items():
                print(f"  {capability}: {supported}")
        else:
            print(f"{key}: {item}")


async def _find_device(address: str, timeout: float) -> Any:
    from bleak import BleakScanner

    device = await BleakScanner.find_device_by_address(address, timeout=timeout)
    if device is None:
        raise RuntimeError(
            f"Could not find {address}. Ensure the bulb is powered and in range, then retry."
        )
    return device


async def _with_light(address: str, timeout: float, operation: Any) -> dict[str, Any]:
    import HueBLE

    device = await _find_device(address, timeout)
    light = HueBLE.HueBleLight(device)
    try:
        await light.connect()
        return await operation(light)
    finally:
        await light.disconnect()


async def run(args: argparse.Namespace) -> None:
    if args.command == "scan":
        from bleak import BleakScanner

        devices = await BleakScanner.discover(timeout=args.timeout)
        _write_result([_device_data(device) for device in devices], args.json)
        return

    if args.command == "discover":
        import HueBLE

        devices = await HueBLE.discover_lights(timeout=args.timeout)
        _write_result([_device_data(device) for device in devices], args.json)
        return

    async def inspect(light: Any) -> dict[str, Any]:
        await light.poll_state()
        return _light_state(light)

    async def set_power(light: Any) -> dict[str, Any]:
        await light.set_power(args.state == "on")
        return {"address": light.address, "power": args.state}

    async def set_brightness(light: Any) -> dict[str, Any]:
        await light.set_brightness(args.value)
        return {"address": light.address, "brightness": args.value}

    async def set_xy(light: Any) -> dict[str, Any]:
        await light.set_colour_xy(args.x, args.y)
        return {"address": light.address, "colour_xy": [args.x, args.y]}

    operations = {
        "inspect": inspect,
        "set-power": set_power,
        "set-brightness": set_brightness,
        "set-xy": set_xy,
    }
    result = await _with_light(args.address, args.timeout, operations[args.command])
    _write_result(result, args.json)


def main() -> None:
    args = build_parser().parse_args()
    logging.basicConfig(level=logging.DEBUG if args.debug else logging.WARNING)
    try:
        asyncio.run(run(args))
    except KeyboardInterrupt:
        raise SystemExit(130) from None
    except Exception as error:
        print(f"error: {error}", file=sys.stderr)
        raise SystemExit(1) from error


if __name__ == "__main__":
    main()
