# SPDX-License-Identifier: GPL-2.0-or-later
"""One-way OpenRGB-to-Hue BLE sync service."""

from __future__ import annotations

import argparse
import asyncio
import json
import logging
import re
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
        "device_name": None,
        "zone_name": None,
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
    device_name: str | None = None
    zone_name: str | None = None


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


_ADDRESS_PATTERN = re.compile(
    r"\b[0-9A-Fa-f]{2}(?::[0-9A-Fa-f]{2}){5}\b"
    r"|\b[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}\b"
)


def _redact(text: str) -> str:
    """Mask Bluetooth and MAC addresses so they never reach a log or the console."""
    return _ADDRESS_PATTERN.sub("<address>", text)


class _RedactingFilter(logging.Filter):
    """Redact address-like strings from every record, including third-party ones."""

    def filter(self, record: logging.LogRecord) -> bool:
        record.msg = _redact(str(record.msg))
        if record.args:
            record.args = tuple(_redact(str(a)) for a in record.args)
        return True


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

    device_name = openrgb["device_name"]
    if device_name is not None and (not isinstance(device_name, str) or not device_name.strip()):
        raise ValueError("'openrgb.device_name' must be null or a non-empty string")

    zone_name = openrgb["zone_name"]
    if zone_name is not None and (not isinstance(zone_name, str) or not zone_name.strip()):
        raise ValueError("'openrgb.zone_name' must be null or a non-empty string")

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
        device_name=device_name.strip() if device_name else None,
        zone_name=zone_name.strip() if zone_name else None,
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


def _select_named(items: list[Any], name: str, kind: str) -> Any:
    """Return the single item whose name matches, or raise a clear ValueError."""
    matches = [item for item in items if item.name == name]
    if not matches:
        available = ", ".join(repr(item.name) for item in items)
        raise ValueError(f"OpenRGB {kind} named {name!r} was not found; available: {available}")
    if len(matches) > 1:
        raise ValueError(
            f"OpenRGB {kind} name {name!r} matched {len(matches)} entries; "
            f"clear {kind}_name and use an index instead"
        )
    return matches[0]


def source_colors(client: Any, config: SyncConfig) -> list[tuple[int, int, int]]:
    """Refresh and read configured OpenRGB device or zone colors."""
    client.update()
    devices = client.devices
    if config.device_name is not None:
        device = _select_named(devices, config.device_name, "device")
    else:
        if config.device_index >= len(devices):
            raise ValueError(
                f"OpenRGB device index {config.device_index} is unavailable; found {len(devices)} devices"
            )
        device = devices[config.device_index]
    if config.zone_name is not None:
        colors = _select_named(device.zones, config.zone_name, "zone").colors
    elif config.zone_index is not None:
        if config.zone_index >= len(device.zones):
            raise ValueError(
                f"OpenRGB zone index {config.zone_index} is unavailable for device {device.name!r}"
            )
        colors = device.zones[config.zone_index].colors
    else:
        colors = device.colors
    result = []
    for color in colors:
        result.append((color.red, color.green, color.blue))
    if not result:
        raise ValueError("OpenRGB source has no LED colors")
    if config.zone_name is not None:
        zone_label = config.zone_name
    elif config.zone_index is not None:
        zone_label = str(config.zone_index)
    else:
        zone_label = "all"
    LOGGER.debug(
        "OpenRGB source device %r zone %s reported %d colors",
        device.name,
        zone_label,
        len(result),
    )
    return result


def _active_mode_name(device: Any) -> str:
    """Return the name of the device's active OpenRGB mode."""
    if not device.modes:
        return "unknown"
    if not 0 <= device.active_mode < len(device.modes):
        return "unknown"
    return device.modes[device.active_mode].name


def describe_sources(client: Any) -> list[str]:
    """Return one text line per OpenRGB device, with an indented line per zone."""
    lines: list[str] = []
    for i, device in enumerate(client.devices):
        device_colors = [(c.red, c.green, c.blue) for c in device.colors]
        device_average = average_rgb(device_colors) if device_colors else None
        average = f"average={device_average}" if device_colors else "average=none"
        mode = _active_mode_name(device)
        lines.append(
            f"device {i}: {device.name!r} leds={len(device_colors)} zones={len(device.zones)} mode={mode!r} {average}"
        )
        if mode.lower() not in {"static", "direct"}:
            lines.append(
                f"  ! mode {mode!r} is not a direct-colour mode; "
                f"the reported colour may not match what the device displays"
            )
        for j, zone in enumerate(device.zones):
            zone_colors = [(c.red, c.green, c.blue) for c in zone.colors]
            zone_average = average_rgb(zone_colors) if zone_colors else None
            zone_average_text = f"average={zone_average}" if zone_colors else "average=none"
            lines.append(f"  zone {j}: {zone.name!r} leds={len(zone_colors)} {zone_average_text}")
    return lines


def run_list_devices(config: SyncConfig) -> None:
    """Print every OpenRGB source without touching Bluetooth."""
    from openrgb import OpenRGBClient

    client = OpenRGBClient(config.openrgb_host, config.openrgb_port)
    client.update()
    for line in describe_sources(client):
        print(line)


async def _create_hue_light(address: str) -> Any:
    from bleak import BleakScanner
    import HueBLE

    device = await BleakScanner.find_device_by_address(address, timeout=10.0)
    if device is None:
        raise RuntimeError("The configured Hue bulb was not found")
    light = HueBLE.HueBleLight(device)
    await light.connect()
    return light


def describe_target(target: TargetState) -> str:
    """Return a short human-readable description of a Hue target state."""
    if target.is_off:
        return "off"
    return f"xy=({target.x}, {target.y}) brightness={target.brightness}"


async def sync_once(
    client: Any,
    config: SyncConfig,
    light: Any | None,
    previous: TargetState | None,
    dry_run: bool = False,
) -> tuple[Any | None, TargetState]:
    """Read one OpenRGB target and update Hue only when it changed."""
    rgb = average_rgb(source_colors(client, config))
    target = rgb_to_target(rgb, config.brightness_scale)
    LOGGER.debug("Averaged source RGB %s -> %s", rgb, describe_target(target))
    if dry_run:
        LOGGER.info("dry-run: source RGB %s -> %s", rgb, describe_target(target))
        return light, target
    if target == previous:
        LOGGER.debug("Target unchanged; skipping Hue write")
        return light, target

    LOGGER.info("Applying Hue target: %s", describe_target(target))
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


async def run(config: SyncConfig, once: bool, dry_run: bool = False) -> None:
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
            light, previous = await sync_once(client, config, light, previous, dry_run)
            if once:
                return
        except Exception as error:
            LOGGER.error("Sync iteration failed: %s", _redact(str(error)))
            if light is not None:
                try:
                    await light.disconnect()
                except Exception as disconnect_error:
                    LOGGER.debug("Hue disconnect after error failed: %s", _redact(str(disconnect_error)))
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
    parser.add_argument("--dry-run", action="store_true", help="report the source color and Hue target without connecting to the bulb")
    parser.add_argument("--list-devices", action="store_true", help="print every OpenRGB device and zone with its reported color, then exit")
    args = parser.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.debug else logging.INFO)
    for handler in logging.getLogger().handlers:
        handler.addFilter(_RedactingFilter())
    try:
        config = load_config(args.config)
        if args.list_devices:
            run_list_devices(config)
            return
        asyncio.run(run(config, args.once, args.dry_run))
    except KeyboardInterrupt:
        raise SystemExit(130) from None
    except Exception as error:
        print(f"error: {_redact(str(error))}", file=sys.stderr)
        raise SystemExit(1) from error


if __name__ == "__main__":
    main()
