# Philips Hue BLE OpenRGB

This project is developing direct Bluetooth Low Energy control of
Bluetooth-capable Philips Hue lights for OpenRGB. It does not use a Hue Bridge.

The current milestone includes a Python hardware probe and a one-way
OpenRGB-to-Hue sync service. The longer-term direction is a native OpenRGB
plugin or controller; see `Plan.MD`.

## Requirements

- Python 3.11 or later.
- A Bluetooth LE adapter. The laptop's onboard adapter is sufficient if it can
  detect and connect to the bulb.
- A Bluetooth-capable Philips Hue light in range.
- Linux with BlueZ, or Windows with a working Bluetooth driver.

HueBLE pairs during the first connection. Before first use, put the bulb in
pairing mode through the Hue app's voice-assistant "Make Discoverable" flow, or
factory-reset the bulb. A factory reset can change the bulb's Bluetooth address.

## Install

Create an isolated environment, then install the project and its BLE
dependencies:

```bash
python -m venv .venv
```

### Activate the environment

**Bash (Linux):**

```bash
source .venv/bin/activate
```

**Fish (Linux):**

```fish
source .venv/bin/activate.fish
```

**PowerShell (Windows):**

```powershell
.venv\Scripts\Activate.ps1
```

Then install the project:

```bash
python -m pip install --upgrade pip
python -m pip install -e .
```

### Activation-independent commands (any Linux shell)

If you prefer not to activate the environment, use the venv's Python and
installed binaries directly. These commands work in Bash, Fish, or any other
POSIX shell:

```bash
.venv/bin/python -m pip install --upgrade pip
.venv/bin/python -m pip install -e .
.venv/bin/hue-ble-probe discover --timeout 10
.venv/bin/hue-ble-probe scan --timeout 10
.venv/bin/hue-ble-probe inspect AA:BB:CC:DD:EE:FF
.venv/bin/hue-ble-probe set-power AA:BB:CC:DD:EE:FF on
.venv/bin/hue-ble-probe set-brightness AA:BB:CC:DD:EE:FF 128
.venv/bin/hue-ble-probe set-xy AA:BB:CC:DD:EE:FF 0.3127 0.3290
```

Add `--json` for machine-readable output or `--debug` to inspect BLE and HueBLE
logs:

```bash
.venv/bin/hue-ble-probe --json inspect AA:BB:CC:DD:EE:FF
.venv/bin/hue-ble-probe --debug discover
```

## Probe A Bulb

List only devices that HueBLE recognizes as Hue lights:

```bash
hue-ble-probe discover --timeout 10
```

HueBLE's filtered discovery can vary by bulb model and firmware. If it returns
no results, use a general BLE scan, identify the bulb, and use its address:

```bash
hue-ble-probe scan --timeout 10
```

Inspect a bulb before controlling it:

```bash
hue-ble-probe inspect AA:BB:CC:DD:EE:FF
```

Explicit controls are intentionally separate commands:

```bash
hue-ble-probe set-power AA:BB:CC:DD:EE:FF on
hue-ble-probe set-brightness AA:BB:CC:DD:EE:FF 128
hue-ble-probe set-xy AA:BB:CC:DD:EE:FF 0.3127 0.3290
```

`set-brightness` accepts `1` through `254`; use `set-power ... off` to switch a
bulb off. `set-xy` uses CIE 1931 xy coordinates, not RGB values.

Add `--json` for machine-readable output or `--debug` to inspect BLE and HueBLE
logs:

```bash
hue-ble-probe --json inspect AA:BB:CC:DD:EE:FF
hue-ble-probe --debug discover
```

## Safety And Limitations

- Test with one bulb before connecting more lights.
- BLE is suitable for static colors and low-frequency updates, not
  frame-synchronized lighting effects.
- Do not run multiple programs that control the same bulb simultaneously.
- A connection or pairing failure is expected if the bulb is out of range or
  not in pairing mode. Retry only after correcting that condition.

## OpenRGB-To-Hue Sync

The sync service reads one OpenRGB source, averages its LED colors, and applies
the result to one direct-BLE Hue bulb. A black average switches the bulb off.
For other colors, the service converts sRGB to CIE 1931 xy and uses the largest
RGB channel as the Hue brightness.

OpenRGB must be running with its SDK server enabled. Start it with the server
flag, then use its Devices page to identify the zero-based device and optional
zone index you want to mirror:

```bash
openrgb --server
```

Create a local configuration from the safe placeholder file. Do not commit the
copy: it contains the local Bluetooth address of your bulb.

```bash
cp config.example.json config.json
```

Set `hue.address` in `config.json` to the address printed by `hue-ble-probe
discover`. Set `openrgb.device_index` to the source device. Leave
`openrgb.zone_index` as `null` to average all LEDs in that device, or choose a
zero-based zone index to average only that zone. `brightness_scale` is a value
greater than zero and at most one.

Run one update first. This changes the bulb if the OpenRGB source is not black:

```bash
.venv/bin/hue-openrgb-sync --config config.json --once
```

After confirming the result, run it continuously:

```bash
.venv/bin/hue-openrgb-sync --config config.json
```

The service polls OpenRGB once per `interval_seconds` and skips consecutive
identical Hue targets, so it does not send redundant BLE writes. Start with the
default one-second interval. This is intentionally not a high-frame-rate
ambient-lighting system.
