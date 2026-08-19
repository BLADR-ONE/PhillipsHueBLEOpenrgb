"""One-way OpenRGB-to-Hue BLE sync service."""

from __future__ import annotations

import argparse
import asyncio
import json
import logging
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Any

LOGGER = logging.getLogger(__name__)

DEFAULT_CONFIG: dict[str, dict[str, Any]] = {
    "openrgb": {
        "host": "127.0.0.1",
        "port": 6742,
        "device_index": 0,
        "zone_index": None,
    },
    "sync": {"interval_seconds": 1.0, "brightness_scale": 1.0},
}


@dataclass(frozen=True)
class SyncConfig:
    openrgb_host: str
    openrgb_port: int
    device_index: int
    zone_index: int | None
    hue_address: str
    interval_seconds: float
    brightness_scale: float


@dataclass(frozen=True)
class TargetState:
    x: float = 0.0
    y: float = 0.0
    brightness: int = 0

    @property
    def is_off(self) -> bool:
        return self.brightness == 0


def _is_integer(value: Any) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def _section(data: dict[str, Any], name: str, defaults: dict[str, Any]) -> dict[str, Any]:
    value = data.get(name, {})
    if not isinstance(value, dict):
        raise ValueError(f"{name!r} must be a JSON object")
    unexpected = set(value) - set(defaults)
    if unexpected:
        raise ValueError(f"Unexpected {name!r} config key: {sorted(unexpected)[0]!r}")
    return {**defaults, **value}


def validate_config(data: Any) -> SyncConfig:
    """Validate JSON configuration with clear, dependency-free errors."""
    if not isinstance(data, dict):
        raise ValueError("Config must be a JSON object")

    unexpected = set(data) - {"openrgb", "hue", "sync"}
    if unexpected:
        raise ValueError(f"Unexpected config key: {sorted(unexpected)[0]!r}")

    openrgb = _section(data, "openrgb", DEFAULT_CONFIG["openrgb"])
    sync = _section(data, "sync", DEFAULT_CONFIG["sync"])
    hue = data.get("hue")
    if not isinstance(hue, dict):
        raise ValueError("'hue' must be a JSON object")
    unexpected_hue = set(hue) - {"address"}
    if unexpected_hue:
        raise ValueError(f"Unexpected 'hue' config key: {sorted(unexpected_hue)[0]!r}")

    host = openrgb["host"]
    if not isinstance(host, str) or not host.strip():
        raise ValueError("'openrgb.host' must be a non-empty string")

    port = openrgb["port"]
    if not _is_integer(port) or not 1 <= port <= 65535:
        raise ValueError("'openrgb.port' must be an integer from 1 to 65535")

    device_index = openrgb["device_index"]
    if not _is_integer(device_index) or device_index < 0:
        raise ValueError("'openrgb.device_index' must be a non-negative integer")

    zone_index = openrgb["zone_index"]
    if zone_index is not None and (not _is_integer(zone_index) or zone_index < 0):
        raise ValueError("'openrgb.zone_index' must be null or a non-negative integer")

    address = hue.get("address")
    if not isinstance(address, str) or not address.strip():
        raise ValueError("'hue.address' must be a non-empty string")

    interval = sync["interval_seconds"]
    if isinstance(interval, bool) or not isinstance(interval, (int, float)) or interval <= 0:
        raise ValueError("'sync.interval_seconds' must be a positive number")

    brightness_scale = sync["brightness_scale"]
    if (
        isinstance(brightness_scale, bool)
        or not isinstance(brightness_scale, (int, float))
        or not 0 < brightness_scale <= 1
    ):
        raise ValueError("'sync.brightness_scale' must be greater than 0 and at most 1")

    return SyncConfig(
        openrgb_host=host.strip(),
        openrgb_port=port,
        device_index=device_index,
        zone_index=zone_index,
        hue_address=address.strip(),
        interval_seconds=float(interval),
        brightness_scale=float(brightness_scale),
    )


def load_config(path: Path) -> SyncConfig:
    """Load and validate a sync configuration file."""
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError as error:
        raise ValueError(f"Configuration file not found: {path}") from error
    except json.JSONDecodeError as error:
        raise ValueError(f"Invalid JSON in {path}: {error.msg}") from error
    return validate_config(data)


def average_rgb(colors: list[tuple[int, int, int]]) -> tuple[int, int, int]:
    """Return the integer average of one or more RGB colors."""
    if not colors:
        raise ValueError("OpenRGB source has no LED colors")
    count = len(colors)
    return tuple(sum(color[channel] for color in colors) // count for channel in range(3))  # type: ignore[return-value]


def _linear_channel(value: int) -> float:
    normalized = value / 255.0
    if normalized <= 0.04045:
        return normalized / 12.92
    return ((normalized + 0.055) / 1.055) ** 2.4


def rgb_to_target(rgb: tuple[int, int, int], brightness_scale: float) -> TargetState:
    """Convert sRGB bytes to a Hue xy target using the D65 sRGB matrix."""
    red, green, blue = rgb
    if not all(_is_integer(channel) and 0 <= channel <= 255 for channel in rgb):
        raise ValueError("RGB channels must be integers from 0 to 255")
    if rgb == (0, 0, 0):
        return TargetState()

    red_linear = _linear_channel(red)
    green_linear = _linear_channel(green)
    blue_linear = _linear_channel(blue)
    x = 0.4124564 * red_linear + 0.3575761 * green_linear + 0.1804375 * blue_linear
    y = 0.2126729 * red_linear + 0.7151522 * green_linear + 0.0721750 * blue_linear
    z = 0.0193339 * red_linear + 0.1191920 * green_linear + 0.9503041 * blue_linear
    total = x + y + z
    brightness = max(1, min(254, int(max(rgb) * brightness_scale)))
    return TargetState(x=round(x / total, 6), y=round(y / total, 6), brightness=brightness)


def source_colors(client: Any, config: SyncConfig) -> list[tuple[int, int, int]]:
    """Refresh and read configured OpenRGB device or zone colors."""
    client.update()
    devices = client.devices
    if config.device_index >= len(devices):
        raise ValueError(
            f"OpenRGB device index {config.device_index} is unavailable; found {len(devices)} devices"
        )
    device = devices[config.device_index]
    colors = device.colors
    if config.zone_index is not None:
        if config.zone_index >= len(device.zones):
            raise ValueError(
                f"OpenRGB zone index {config.zone_index} is unavailable for device {device.name!r}"
            )
        colors = device.zones[config.zone_index].colors
    result = []
    for color in colors:
        result.append((color.red, color.green, color.blue))
    if not result:
        raise ValueError("OpenRGB source has no LED colors")
    return result


async def _create_hue_light(address: str) -> Any:
    from bleak import BleakScanner
    import HueBLE

    device = await BleakScanner.find_device_by_address(address, timeout=10.0)
    if device is None:
        raise RuntimeError(f"Hue bulb {address!r} was not found")
    light = HueBLE.HueBleLight(device)
    await light.connect()
    return light


async def sync_once(client: Any, config: SyncConfig, light: Any | None, previous: TargetState | None) -> tuple[Any | None, TargetState]:
    """Read one OpenRGB target and update Hue only when it changed."""
    target = rgb_to_target(average_rgb(source_colors(client, config)), config.brightness_scale)
    if target == previous:
        return light, target

    if light is None:
        light = await _create_hue_light(config.hue_address)
    if target.is_off:
        await light.set_power(False)
    else:
        import HueBLE

        await light.set_colour_effect(
            target.x, target.y, target.brightness, HueBLE.EffectType.NONE, 0
        )
    return light, target


async def run(config: SyncConfig, once: bool) -> None:
    """Run the sync service until interrupted, or once when requested."""
    from openrgb import OpenRGBClient

    client: Any | None = None
    light: Any | None = None
    previous: TargetState | None = None
    while True:
        try:
            if client is None:
                client = OpenRGBClient(config.openrgb_host, config.openrgb_port)
                LOGGER.info("Connected to OpenRGB at %s:%d", config.openrgb_host, config.openrgb_port)
            light, previous = await sync_once(client, config, light, previous)
            if once:
                return
        except Exception as error:
            LOGGER.error("Sync iteration failed: %s", error)
            if light is not None:
                try:
                    await light.disconnect()
                except Exception:
                    LOGGER.debug("Hue disconnect after error failed", exc_info=True)
            client = None
            light = None
            previous = None
            if once:
                raise
        await asyncio.sleep(config.interval_seconds)


def main() -> None:
    parser = argparse.ArgumentParser(description="Sync one OpenRGB source to one Hue BLE bulb")
    parser.add_argument("--config", required=True, type=Path, help="path to a JSON configuration file")
    parser.add_argument("--once", action="store_true", help="process one source state and exit")
    parser.add_argument("--debug", action="store_true", help="enable verbose logs")
    args = parser.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.debug else logging.INFO)
    try:
        asyncio.run(run(load_config(args.config), args.once))
    except KeyboardInterrupt:
        raise SystemExit(130) from None
    except Exception as error:
        print(f"error: {error}", file=sys.stderr)
        raise SystemExit(1) from error


if __name__ == "__main__":
    main()
