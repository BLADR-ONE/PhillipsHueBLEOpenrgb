# Philips Hue BLE OpenRGB

This project is developing direct Bluetooth Low Energy control of
Bluetooth-capable Philips Hue lights for OpenRGB. It does not use a Hue Bridge.

The current milestone includes a Python hardware probe and a one-way
OpenRGB-to-Hue sync service. The longer-term direction is a native OpenRGB
plugin or controller; see `docs/PLAN.md`.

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
- The sync service masks Bluetooth and MAC addresses as `<address>` in its log
  output and error messages, so logs and debug output can be shared without
  exposing a bulb's address.

## OpenRGB-To-Hue Sync

The sync service reads one OpenRGB source, averages its LED colors, and applies
the result to one direct-BLE Hue bulb. A black average switches the bulb off.
For other colors, the service converts sRGB to CIE 1931 xy and uses the largest
RGB channel as the Hue brightness.

OpenRGB must be running with its SDK server enabled:

```bash
openrgb --server
```

**Linux workaround (confirmed):** if `openrgb --server` crashes during startup
or prints a failed local connection attempt, use `openrgb --server --noautoconnect`
instead. This starts the SDK server without first trying to connect as an SDK
client. **Confirmed:** the workaround started successfully, listened on port 6742,
and remained stable for at least 150 seconds.

Create a local configuration from the safe placeholder file. Do not commit the
copy: it contains the local Bluetooth address of your bulb.

```bash
cp config.example.json config.json
```

Set `hue.address` in `config.json` to the address printed by `hue-ble-probe
discover`.

Then list every source OpenRGB reports, with what each one currently
averages:

```bash
.venv/bin/hue-openrgb-sync --config config.json --list-devices
```

Example output:

```
device 0: 'Sapphire Radeon RX 7900 XTX Nitro+' leds=1 zones=1 mode='Static' average=(255, 0, 0)
  zone 0: 'GPU Zone' leds=1 average=(255, 0, 0)
device 1: 'ROYUAN Gaming Keyboard' leds=1 zones=1 mode='Direct' average=(0, 0, 0)
  zone 0: 'Keyboard' leds=1 average=(0, 0, 0)
device 2: 'G502 LIGHTSPEED Wireless Gaming Mouse' leds=1 zones=1 mode='Static' average=(0, 255, 255)
  zone 0: 'Primary Zone' leds=1 average=(0, 255, 255)
```

`mode='...'` is the device's active OpenRGB mode. If it is not `Static` or
`Direct`, a warning line follows the device line, before its zone lines:

```
  ! mode 'Rainbow Wave' is not a direct-colour mode; the reported colour may not match what the device displays
```

A device that reports no modes at all renders `mode='unknown'` and also warns.

`average=none` means the device or zone reports no LED colors at all, while
`average=(0, 0, 0)` means it reports black — which the service correctly
translates to switching the bulb off. Keeping those two apart matters: a bulb
that "stays off after a successful command" is usually an OpenRGB source
reporting black, not a Bluetooth failure.

If the bulb is instead stuck on one colour, check the source device's mode in
`--list-devices`. An effect mode reports a fixed colour regardless of what the
device actually displays, and OpenRGB silently discards colour writes to a
device in an effect mode. Set the device to `Static` or `Direct` in OpenRGB.

Choose the device to mirror by putting its name into
`openrgb.device_name`, copied verbatim from `--list-devices`. Set
`openrgb.zone_name` the same way to average only one zone, or leave it as
`null` to average all LEDs in the device. When a name is set, it takes
precedence over the corresponding index key, which is ignored; matching is
exact and case-sensitive, and a name that matches no device, or more than one,
is an error that names the available devices. Names are preferred for a
durable configuration, because OpenRGB controller indices shift whenever
devices are added, removed, or re-detected — an index-pinned config can
silently start mirroring the wrong device. The `device_index` and
`zone_index` keys remain as the alternative. `brightness_scale` is a value
greater than zero and at most one.

Confirm the source reads the way you expect, without touching the bulb:

```bash
.venv/bin/hue-openrgb-sync --config config.json --once --dry-run
```

This connects to the OpenRGB SDK server, reads the configured source, and logs
the averaged source RGB and the Hue target it would apply, at INFO level. It
never connects to or writes to the bulb. Without `--once` it reports on every
poll, including when the target has not changed.

Then run one real update. This changes the bulb if the OpenRGB source is not
black:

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

## Linux Validation

Before running the service on Linux, verify that BlueZ is active, an adapter is
available, and the desktop session has a D-Bus session bus:

```bash
systemctl is-active bluetooth
bluetoothctl show
test -n "$DBUS_SESSION_BUS_ADDRESS"
```

These commands are read-only. A usable OpenRGB source must expose at least one
LED color through its SDK device or selected zone. Otherwise the sync command
exits with `OpenRGB source has no LED colors` without sending a bulb update.

A sustained continuous run against a real source has been done: roughly 100 s at
the default one-second interval, during which the bulb followed three live
colour changes with no errors. That is a successful smoke test, not proof of
long-running stability. Still unverified: reliability over hours, and reconnect
behaviour after the bulb goes out of range. The service deliberately uses only
cross-platform Python, OpenRGB SDK, and BLE library interfaces so the Windows
validation can use the same code path.
