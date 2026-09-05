# OpenRGB And HueBLE Integration Notes

## Purpose

This note records how the two libraries used by the Python proof of concept
behave, why a successful SDK connection can still leave the Hue bulb off, and
how to diagnose that state without changing the bulb.

## Sources And Versions

- Installed project dependency: `openrgb-python` 0.3.6.
- Installed project dependency: HueBLE 2.2.2. PyPI currently lists HueBLE
  2.2.3; do not assume its implementation is identical to the installed one.
- [openrgb-python basic usage](https://openrgb-python.readthedocs.io/en/latest/pages/usage.html)
- [openrgb-python API](https://openrgb-python.readthedocs.io/en/latest/pages/api.html)
- [OpenRGB SDK overview](https://openrgb.org/sdk.html)
- [HueBLE repository](https://github.com/flip-dots/HueBLE)
- [HueBLE PyPI page](https://pypi.org/project/HueBLE/)

The installed source is the authority for the current environment:

- `openrgb/orgb.py`: `OpenRGBClient.update()` requests controller data from
  the SDK server. The `Device._update()` method assigns the returned
  controller color list to `device.colors`.
- `HueBLE.py`: `HueBleLight.set_power()` and
  `HueBleLight.set_colour_effect()` issue GATT writes with a response.

## Current Bridge Call Path

`src/hue_openrgb/sync.py` follows this sequence on every update:

1. `OpenRGBClient` connects to the configured SDK host and port.
2. `source_colors()` calls `client.update()`, selects the configured device
   and optional zone, then reads `.colors`.
3. The bridge averages those RGB values.
4. `(0, 0, 0)` becomes `TargetState()` with brightness zero and calls
   `HueBleLight.set_power(False)`.
5. Any non-black value is converted to CIE xy plus a 1--254 brightness, then
   calls `HueBleLight.set_colour_effect(x, y, brightness,
   HueBLE.EffectType.NONE, 0)`.

The command exits with an error if discovery, connection, or the HueBLE GATT
write raises an exception. A successful exit therefore proves the bridge was
able to query OpenRGB and complete its selected HueBLE write; it does not by
itself prove the selected OpenRGB source was non-black.

## OpenRGB SDK Behavior

### `update()` is polling, not a subscription

`OpenRGBClient` calls `update()` during construction. Its `update()` method
requests the controller count and data for each controller from the SDK server.
The service calls it once per polling iteration, so it can see GUI or other
SDK-client changes on the next cycle. It does not receive a pushed color-change
event from OpenRGB.

### `.colors` is reported controller state

`device.colors` and `zone.colors` are the color arrays returned in OpenRGB
controller data. They are not a capture of the LEDs' visible output. A visual
effect, a device driver, a disabled controller, or stale controller data can
leave the reported array black even when the hardware looks blue.

This distinction matters for the configured keyboard. It previously appeared
as one SDK color with average `(0, 0, 0)`. The bridge correctly interprets that
as off. Changing the keyboard in OpenRGB must be followed by a fresh SDK read
that reports a non-black value before the Hue bulb can be expected to turn on.

### Modes affect how OpenRGB writes colors

The openrgb-python `Device.set_color()` implementation distinguishes two
controller mode types:

- A mode-specific controller updates the active mode's color data and sends a
  mode update.
- A per-LED controller sends a direct LED color update.

The bridge does neither: it is read-only with respect to the OpenRGB source.
It must not force Direct, Static, or another mode because that would change the
user's keyboard behavior. For reliable mirroring, choose an OpenRGB mode whose
controller data reports the color intended as the source.

### Device indices are not stable identities

The openrgb-python usage documentation warns that controller indices can change
when devices are added or removed. The current configuration intentionally uses
an index for the proof of concept, so re-check it after OpenRGB redetects
devices, restarts, or changes controller availability.

## HueBLE Behavior

### Connection

`HueBleLight` is created from a `BleakScanner.find_device_by_address()` result.
`connect()` connects, pairs where needed, discovers supported characteristics,
and subscribes to state notifications. It does not automatically poll all state
values, but that is not required before issuing the combined color command.

### Writes Used By The Bridge

- `set_power(False)` writes the Hue power characteristic with byte zero.
- `set_colour_effect(x, y, brightness, EffectType.NONE, 0)` writes HueBLE's
  effects characteristic. With `EffectType.NONE`, its packet includes power on,
  brightness, and CIE xy. HueBLE clamps brightness to 1--254 and performs the
  write with `response=True`.

Therefore a non-black bridge target should both turn the bulb on and set its
xy color in a single acknowledged GATT operation. A failed write should raise
from HueBLE and make `hue-openrgb-sync --once` exit non-zero.

## Why The Bulb Can Stay Off After A Successful Command

Most likely, in order:

1. **OpenRGB still reports black.** The bridge then successfully calls
   `set_power(False)`. This exactly matches a clean command exit and an off
   bulb.
2. **The configured device or zone is not the color changed in the GUI.**
   Indices are zero-based and can change after device detection.
3. **The selected OpenRGB mode shows a visual color without exposing that value
   through controller `.colors`.** The bridge cannot infer the displayed color
   from an effect that the SDK reports as black.
4. **Less likely: a device-specific controller state mismatch.** A non-black
   SDK read plus a clean HueBLE write should turn this validated bulb on. If it
   does not, capture debug output and read the bulb state immediately after the
   write.

The successful SDK client entry shown in OpenRGB only proves step 1 connected.
It says nothing about which RGB values were returned.

## Safe Diagnostics

Keep the OpenRGB GUI's SDK Server enabled. The normal GUI workflow is valid;
the `openrgb --server --noautoconnect` command is only a Linux workaround when
the GUI is unavailable or command-line startup is being investigated.

Read the selected source state without connecting to the Hue bulb:

```bash
.venv/bin/python -c 'import json; from openrgb import OpenRGBClient; c=json.load(open("config.json")); s=c["openrgb"]; client=OpenRGBClient(s["host"], s["port"]); client.update(); device=client.devices[s["device_index"]]; colors=device.colors if s["zone_index"] is None else device.zones[s["zone_index"]].colors; values=[(x.red,x.green,x.blue) for x in colors]; average=tuple(sum(x[i] for x in values)//len(values) for i in range(3)) if values else None; print(device.name, len(values), average)'
```

Expected result for a blue source is a non-black average with blue as the
largest channel. If the output is `(0, 0, 0)`, correct the OpenRGB device,
zone, or mode before running the bridge again.

Then run the intentional bulb-changing test with debug logs:

```bash
.venv/bin/hue-openrgb-sync --config config.json --once --debug
```

If OpenRGB reports non-black but the bulb remains off after a zero-exit command,
inspect the bulb with the existing read-only probe command and retain the debug
output. Do not run another program that controls the same bulb concurrently.

## Implementation Implications

The next code change should improve observability before changing color logic:

- Log the selected OpenRGB device/zone and averaged RGB at debug level, without
  logging the bulb address.
- Log whether the chosen target is `off` or the xy/brightness write path.
- Add a non-writing `--dry-run` option that prints the source RGB and target.
- Add tests for a device that visibly uses a mode but reports black colors; the
  service must preserve the documented black-to-off behavior while clearly
  diagnosing it.
- Add an optional post-write `poll_state()` verification only after deciding
  how much extra BLE traffic is acceptable for the low-frequency bridge.

Do not automatically force the OpenRGB source into Direct or Static mode. That
would be an unexpected write to the user's source device and may not be
appropriate for every controller or future Windows backend.
