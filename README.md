# Philips Hue BLE OpenRGB

Control a Bluetooth-capable Philips Hue bulb from OpenRGB without a Hue Bridge.
The native plugin adds the bulb as its own OpenRGB device. An optional Python
bridge instead mirrors another OpenRGB device or zone to the bulb.

**Status:** The plugin was tested on one Linux system with OpenRGB 1.1, Qt6,
plugin API 5 and one bulb (model 440400982842): colours, all modes, power cuts,
sleep and resume, and a three-hour run. Out-of-range behaviour was tested only
with a simulated bulb. The first colour after a computer restart has not been
checked. Windows is not supported, and there is no pre-built download yet.
The Python bridge worked with a real bulb on Linux before OpenRGB 1.1; it has
not been retested with 1.1.

## Native OpenRGB plugin

### Requirements

- Linux, a Bluetooth LE adapter, BlueZ with its Bluetooth service running, and
  a powered Bluetooth-capable Hue bulb within range.
- OpenRGB 1.1 and exactly one Hue bulb paired in BlueZ. With none or more than
  one, the plugin registers no bulb and logs the reason.
- Git, a C++17 toolchain, and Qt6 development files including qmake6 and the
  DBus module.

### Pair the bulb

The plugin cannot pair bulbs. If necessary, make the bulb discoverable through
the Hue app's voice-assistant “Make Discoverable” flow, or factory-reset it.
A reset can change its Bluetooth address. Pair and trust it in BlueZ, replacing
the placeholder with the address shown by the scan:

```text
bluetoothctl
scan on
pair AA:BB:CC:DD:EE:FF
trust AA:BB:CC:DD:EE:FF
scan off
exit
```

Only one program should control the bulb at a time: close the Hue app and the
Python bridge before using the plugin. The plugin checks pairing, not trust.

### Build and install

Build in a separate directory, because the Makefile in the repository root is
for the Python bridge, not the plugin.

```bash
git clone https://github.com/BLADR-ONE/PhillipsHueBLEOpenrgb.git
cd PhillipsHueBLEOpenrgb
git submodule update --init
mkdir -p build
cd build
qmake6 ../plugin/OpenRGBHueBLEPlugin.pro
make
```

The plugin has no install target. Close OpenRGB, then install the built library:

```bash
mkdir -p ~/.config/OpenRGB/plugins
cp libOpenRGBHueBLEPlugin.so ~/.config/OpenRGB/plugins/
```

Start OpenRGB and look for the bulb as a device. Always close OpenRGB before
replacing the library. If the bulb is missing, see troubleshooting below.

### Modes

| Mode | Controls and behaviour |
| --- | --- |
| Direct | Changes colour instantly. |
| Direct (fade) | Speed: left is 10 seconds, right is instant; most of the slider covers 0 to 3 seconds. |
| White (Speed = Warmth) | Speed: left is cool (about 6500 K), right is warm (about 2200 K); also has Brightness. The slider stops there because the bulb gets dimmer at warmer settings. |
| Breathing | Repeatedly dims and brightens the selected colour; Speed sets the pace. |
| Color Cycle | Fades through the colours; has Speed and Brightness. |
| Candle (Speed = Warmth) | Bulb effect with warmth and brightness controls. |
| Fireplace (Speed = Warmth) | Bulb effect with warmth and brightness controls. |
| Prism | Bulb effect; the bulb picks the colours. Has Speed and Brightness. |

OpenRGB cannot rename the Speed slider. The tested bulb rejected the other
known Hue effects.

### Behaviour and limits

- At startup the plugin sends nothing until you pick a colour or mode, or a
  profile loads. After a power loss, the bulb comes back on by itself; the
  plugin waits for the next change.
- A suspend profile works only if the bulb is connected and a colour or mode
  has already been used since OpenRGB started or last resumed. An exit profile cannot reach
  the bulb because OpenRGB 1.1 unloads plugins first.
- `openrgb --server` does not load plugins. SDK apps see the light only when
  “Serve All Controllers” is enabled in the SDK Server tab. The OpenRGB Effects
  plugin may list it only after “Rescan Devices”.
- Bluetooth is slow: use colour changes and slow effects, not fast synchronized
  effects.

### Troubleshooting

Look for `[HueBLE]` lines in OpenRGB's log. They identify the bulb with a
shortened ID, not its Bluetooth address. If no bulb appears, check that BlueZ
is running and exactly one Hue bulb is paired; the log reports discovery and
device-creation failures. Restart OpenRGB if the log says the device creation limit is reached.

## Python bridge (optional)

The bridge requires Python 3.11 or later, Git, and OpenRGB with its SDK server
enabled, as well as the Linux Bluetooth and bulb requirements above. Disable the
native plugin and close other programs controlling the bulb before using the bridge.

### Install the Python bridge

In a Linux shell, run:

```bash
git clone https://github.com/BLADR-ONE/PhillipsHueBLEOpenrgb.git
cd PhillipsHueBLEOpenrgb
python3 -m venv .venv
.venv/bin/python -m pip install -e .
```

The examples below use the virtual environment directly and run from the
repository directory.

### Find and inspect the bulb

```bash
.venv/bin/hue-ble-probe discover --timeout 10
```

If Hue discovery finds nothing, try `.venv/bin/hue-ble-probe scan --timeout 10`
and identify the bulb in the general BLE results. Replace the example address
below with the bulb's address:

```bash
.venv/bin/hue-ble-probe inspect AA:BB:CC:DD:EE:FF
```

The probe can also change the bulb directly; these commands affect its state:

```bash
.venv/bin/hue-ble-probe set-power AA:BB:CC:DD:EE:FF on
.venv/bin/hue-ble-probe set-brightness AA:BB:CC:DD:EE:FF 128
.venv/bin/hue-ble-probe set-xy AA:BB:CC:DD:EE:FF 0.3127 0.3290
```

Brightness accepts 1–254; use `set-power` with `off` to turn the bulb off.
The coordinates are CIE 1931 xy, each from 0 to 1. Put `--json` or `--debug`
before the probe subcommand for JSON output or diagnostic logs. Probe output
and logs can contain Bluetooth addresses: review them before sharing. Do not
run multiple programs controlling the same bulb at once.

### Configure and run the bridge

1. Start OpenRGB and enable its SDK server in the GUI. Copy the example config:

   ```bash
   cp config.example.json config.json
   ```

2. Edit `config.json`: set `hue.address` to the discovered Bluetooth address.
   Keep this file private. The default SDK address is `127.0.0.1`, port `6742`;
   change `openrgb.host` and `openrgb.port` if needed.
3. List the available sources and their reported colours, without connecting to
   the bulb:

   ```bash
   .venv/bin/hue-openrgb-sync --config config.json --list-devices
   ```

4. Set `openrgb.device_name` to the exact, case-sensitive device name. Optionally
   set `openrgb.zone_name` to a zone name; leave it `null` to average the whole
   device. Names take precedence over their respective index keys. Alternatively,
   leave names `null` and use `device_index` (default 0) and `zone_index`
   (default `null`). Indices can change when devices are redetected; use an
   index if names are duplicated. `sync.interval_seconds` defaults to 1.0 and
   must be positive; `sync.brightness_scale` defaults to 1.0 and must be greater
   than 0 and at most 1.
5. Preview one update without connecting to the bulb:

   ```bash
   .venv/bin/hue-openrgb-sync --config config.json --once --dry-run
   ```

   The output reports the averaged source RGB and target colour or `off`. It
   still connects to the OpenRGB SDK server. If the result is unexpected, adjust
   the source or configuration and repeat this step.
6. Apply one update, then, if it looks right, start continuous sync:

   ```bash
   .venv/bin/hue-openrgb-sync --config config.json --once
   .venv/bin/hue-openrgb-sync --config config.json
   ```

   Stop continuous sync with Ctrl+C. The bridge converts the average RGB to xy,
   derives brightness from the largest RGB channel, and skips unchanged targets.
   Black turns the bulb off.

### Troubleshooting

- **Server startup crashes:** Before 1.1, `openrgb --server` crashed on one Linux
  system; `openrgb --server --noautoconnect` worked there. Neither has been
  rechecked on 1.1. The GUI SDK Server tab is another way to start the server.
- **Bulb stays off or shows the wrong colour:** Check `--list-devices`. An
  OpenRGB source can report black even when it visibly shows another colour;
  the bridge treats reported black as off. `average=none` instead means no LED
  colours are reported. Select a source with colours and try Static or Direct
  mode; effect modes may report a colour different from the visible effect.
- **Bulb not found or pairing fails:** Check power, range, the Bluetooth service,
  pairing, and the saved address. Rediscover after a reset. If filtered discovery
  fails, try the general scan above.
- **No LED colours:** The selected device or zone must expose at least one LED
  colour through the SDK. Choose another source and retry the dry run.

### Bridge limits

The Python bridge controls one bulb and does not read bulb state back. Bluetooth
is better suited to static colours and slow changes than fast, frame-synchronised
effects. Long-duration operation and recovery after going out of range have not
been validated for the bridge.

## Tests

To run the Python tests, install pytest into the virtual environment and run:

```bash
.venv/bin/python -m pip install pytest
.venv/bin/python -m pytest -q
```

## Licence

This project is licensed under [GPL-2.0-or-later](LICENSE).
