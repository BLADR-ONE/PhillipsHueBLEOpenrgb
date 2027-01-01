This is the older Python bridge, kept for reference. The [plugin](../../README.md) replaces it; new users should use the plugin.

[Main page](../../README.md) · [Guide index](../../guide/README.md)

# Python bridge (optional, older)

The bridge worked with a real bulb on Linux before OpenRGB 1.1; it has not been retested with 1.1. It mirrors another OpenRGB device or zone instead of adding the bulb as a device.

The bridge requires Python 3.11 or later, Git, and OpenRGB with its SDK server enabled, as well as the [Linux Bluetooth and bulb requirements](../../README.md#will-it-work-for-me). Disable the native plugin and close other programs controlling the bulb before using the bridge.

## Install the Python bridge

In a Linux shell, run:

```bash
git clone https://github.com/BLADR-ONE/PhillipsHueBLEOpenrgb.git
cd PhillipsHueBLEOpenrgb/old/python-bridge
python3 -m venv .venv
.venv/bin/python -m pip install -e .
```

The examples below use the virtual environment directly and run from the `old/python-bridge` directory.

## Find and inspect the bulb

```bash
.venv/bin/hue-ble-probe discover --timeout 10
```

If Hue discovery finds nothing, try `.venv/bin/hue-ble-probe scan --timeout 10` and identify the bulb in the general BLE results. Replace the example address below with the bulb's address:

```bash
.venv/bin/hue-ble-probe inspect AA:BB:CC:DD:EE:FF
```

The probe can also change the bulb directly; these commands affect its state:

```bash
.venv/bin/hue-ble-probe set-power AA:BB:CC:DD:EE:FF on
.venv/bin/hue-ble-probe set-brightness AA:BB:CC:DD:EE:FF 128
.venv/bin/hue-ble-probe set-xy AA:BB:CC:DD:EE:FF 0.3127 0.3290
```

Brightness accepts 1–254; use `set-power` with `off` to turn the bulb off. The coordinates are CIE 1931 xy, each from 0 to 1. Put `--json` or `--debug` before the probe subcommand for JSON output or diagnostic logs. Probe output and logs can contain Bluetooth addresses: review them before sharing. Do not run multiple programs controlling the same bulb at once.

## Configure and run the bridge

1. Start OpenRGB and enable its SDK server in the GUI. Copy the example config:

   ```bash
   cp config.example.json config.json
   ```

2. Edit `config.json`: set `hue.address` to the discovered Bluetooth address. Keep this file private. The default SDK address is `127.0.0.1`, port `6742`; change `openrgb.host` and `openrgb.port` if needed.
3. List the available sources and their reported colours, without connecting to the bulb:

   ```bash
   .venv/bin/hue-openrgb-sync --config config.json --list-devices
   ```

4. Set `openrgb.device_name` to the exact, case-sensitive device name. Optionally set `openrgb.zone_name` to a zone name; leave it `null` to average the whole device. Names take precedence over their respective index keys. Alternatively, leave names `null` and use `device_index` (default 0) and `zone_index` (default `null`). Indices can change when devices are redetected; use an index if names are duplicated. `sync.interval_seconds` defaults to 1.0 and must be positive; `sync.brightness_scale` defaults to 1.0 and must be greater than 0 and at most 1.
5. Preview one update without connecting to the bulb:

   ```bash
   .venv/bin/hue-openrgb-sync --config config.json --once --dry-run
   ```

   The output reports the averaged source RGB and target colour or `off`. It still connects to the OpenRGB SDK server. If the result is unexpected, adjust the source or configuration and repeat this step.
6. Apply one update, then, if it looks right, start continuous sync:

   ```bash
   .venv/bin/hue-openrgb-sync --config config.json --once
   .venv/bin/hue-openrgb-sync --config config.json
   ```

   Stop continuous sync with Ctrl+C. The bridge converts the average RGB to xy, derives brightness from the largest RGB channel, and skips unchanged targets. Black turns the bulb off.

## Troubleshooting

- **Server startup crashes:** Before 1.1, `openrgb --server` crashed on one Linux system; `openrgb --server --noautoconnect` worked there. Neither has been rechecked on 1.1. The GUI SDK Server tab is another way to start the server.
- **Bulb stays off or shows the wrong colour:** Check `--list-devices`. An OpenRGB source can report black even when it visibly shows another colour; the bridge treats reported black as off. `average=none` instead means no LED colours are reported. Select a source with colours and try Static or Direct mode; effect modes may report a colour different from the visible effect.
- **Bulb not found or pairing fails:** Check power, range, the Bluetooth service, pairing, and the saved address. Rediscover after a reset. If filtered discovery fails, try the general scan above.
- **No LED colours:** The selected device or zone must expose at least one LED colour through the SDK. Choose another source and retry the dry run.

## Bridge limits

The Python bridge controls one bulb and does not read bulb state back. Bluetooth is better suited to static colours and slow changes than fast, frame-synchronised effects. Long-duration operation and recovery after going out of range have not been validated for the bridge.
