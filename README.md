<div align="center">

# Philips Hue Bluetooth for OpenRGB

Control a Bluetooth Philips Hue bulb from [OpenRGB](https://openrgb.org). No Hue Bridge needed.

![OpenRGB 1.1](https://img.shields.io/badge/OpenRGB-1.1-blue) ![Linux](https://img.shields.io/badge/platform-Linux-blue) ![Licence GPL-2.0-or-later](https://img.shields.io/badge/licence-GPL--2.0--or--later-blue) ![Status tested with one bulb](https://img.shields.io/badge/status-tested%20with%20one%20bulb-blue)

[Install](#install) · [Modes](#modes) · [Ambient light](#ambient-light-behind-your-monitor) · [Problems](#problems-and-answers)

</div>

<!-- demo clip goes here -->
<p align="center">
  <img src="assets/openrgb-device.png" width="760" alt="OpenRGB showing a Philips Hue bulb as a device, with colour and mode controls">
</p>

## What it does

- Adds the bulb as a normal OpenRGB device.
- Offers eight modes, including adjustable warm and cool white.
- Works with the OpenRGB Effects plugin, including screen ambient light.
- Follows quick colour changes, up to about 20 per second on the tested setup.
- Recovers after a power cut and after sleep.
- Talks directly to the bulb over Bluetooth: no Bridge, cloud or Hue account is needed while in use.

## Will it work for me?

| Status | Setup |
| --- | --- |
| Tested | One Arch-based Linux system, OpenRGB 1.1 and one bulb, model 440400982842. One bulb at a time. |
| Might work, not tested | Other Bluetooth Hue bulbs, other Linux distributions, and Flatpak or AppImage OpenRGB (Flatpak keeps its plugins in a different folder). |
| Not supported | Windows, OpenRGB before 1.1, bulbs without Bluetooth, or more than one paired Hue bulb. |

You need a Bluetooth Low Energy adapter, a powered bulb within range, and BlueZ (Linux's Bluetooth service) running. Two things are not fully tested yet: the first colour after a computer restart, and going out of range, which was tried only with a simulated bulb.

> [!NOTE]
> There is no ready-made download yet. Build the plugin using the copy-paste steps below.

## Install

Open a terminal to enter the commands. You need OpenRGB 1.1 installed first.

1. **Install the build tools.** Choose your Linux family:

   <details>
   <summary>Arch-based (tested)</summary>

   ```bash
   sudo pacman -S --needed base-devel git qt6-base
   ```

   </details>

   <details>
   <summary>Debian or Ubuntu (untested)</summary>

   ```bash
   sudo apt install build-essential git qt6-base-dev
   ```

   </details>

   <details>
   <summary>Fedora (untested)</summary>

   ```bash
   sudo dnf install gcc-c++ make git qt6-qtbase-devel
   ```

   </details>

   Check that the command finishes without an error before continuing.

2. **Pair the bulb.** If needed, make it discoverable using the Hue app's voice-assistant “Make Discoverable” flow, or factory-reset it. A reset can change its Bluetooth address. Enter the lines below in order. Replace the example address with the bulb's address from the scan.

   ```text
   bluetoothctl
   scan on
   pair AA:BB:CC:DD:EE:FF
   trust AA:BB:CC:DD:EE:FF
   scan off
   exit
   ```

   Check that pairing succeeds. Pair exactly one Hue bulb; the plugin cannot pair it for you. Close the Hue app and any other program controlling the bulb. The plugin checks pairing, not trust.

3. **Build the plugin.** Run these commands in the terminal. The separate build folder matters: the root Makefile is for the older Python bridge.

   ```bash
   git clone https://github.com/BLADR-ONE/PhillipsHueBLEOpenrgb.git
   cd PhillipsHueBLEOpenrgb
   git submodule update --init
   mkdir -p build
   cd build
   qmake6 ../plugin/OpenRGBHueBLEPlugin.pro
   make
   ```

   Check that `make` finishes without an error and creates `libOpenRGBHueBLEPlugin.so` in the build folder.

4. **Close OpenRGB and copy the plugin.** From the same build folder, run:

   ```bash
   mkdir -p ~/.config/OpenRGB/plugins
   cp libOpenRGBHueBLEPlugin.so ~/.config/OpenRGB/plugins/
   ```

   Check that the copy command finishes without an error. Always close OpenRGB before replacing the file.

5. **Open OpenRGB and try a colour.** The bulb should appear as a device. If it does not, see [Problems and answers](#problems-and-answers).

### Update

In a terminal, go to the `PhillipsHueBLEOpenrgb` folder, then run:

```bash
git pull
git submodule update --init
mkdir -p build
cd build
qmake6 ../plugin/OpenRGBHueBLEPlugin.pro
make
```

If the build succeeds, close OpenRGB and copy the new file from the build folder:

```bash
mkdir -p ~/.config/OpenRGB/plugins
cp libOpenRGBHueBLEPlugin.so ~/.config/OpenRGB/plugins/
```

Open OpenRGB again and try a colour. If the build fails, fix the error before copying; the existing plugin remains in place.

### Uninstall

Close OpenRGB, then delete only the plugin file:

```bash
rm ~/.config/OpenRGB/plugins/libOpenRGBHueBLEPlugin.so
```

## Modes

| Mode | What it does | Speed slider |
| --- | --- | --- |
| Direct | Changes colour instantly; best for effects. | Not used. |
| Direct (fade) | Fades to the selected colour. | Far left: 10 seconds; far right: instant. Most of the slider covers 0 to 3 seconds. |
| White (Speed = Warmth) | Adjustable white with brightness. | Cool (about 6500 K) on the left to warm (about 2200 K) on the right. |
| Breathing | Dims and brightens the chosen colour repeatedly. | Sets the pace. |
| Color Cycle | Fades through colours; also has brightness. | Sets the pace. |
| Candle (Speed = Warmth) | The bulb's candle effect; also has brightness. | Sets warmth. |
| Fireplace (Speed = Warmth) | The bulb's fireplace effect; also has brightness. | Sets warmth. |
| Prism | The bulb chooses the colours; also has brightness. | Sets the pace. |

OpenRGB cannot rename the Speed slider. White stops at about 2200 K because the bulb gets dimmer at warmer settings. The tested bulb rejected the other known Hue effects.

## Ambient light behind your monitor

The bulb can follow the colours on your screen and spread them onto the wall behind it. Install the [OpenRGB Effects plugin](https://gitlab.com/OpenRGBDevelopers/OpenRGBEffectsPlugin), then:

1. Choose the **Ambient** effect and tick the bulb. Set the bulb to **Direct** mode.
2. Set **FPS** and **Framerate** to 60 and **Smoothness** to 0. If the light is too nervous, try Smoothness 20 to 30.
3. On Wayland, use **Select screen** to choose the monitor.
4. To use only the middle of the screen, turn on **Crop stream** and use these example values:

   | Screen size | Left | Top | Width | Height |
   | --- | ---: | ---: | ---: | ---: |
   | 2560 × 1440 | 640 | 360 | 1280 | 720 |
   | 1920 × 1080 | 480 | 270 | 960 | 540 |

The bulb shows one colour at a time. It always trails the picture slightly.

## How it works

```mermaid
flowchart LR
    A["OpenRGB or an effect"] --> B["Plugin keeps the newest colour"]
    B --> C["BlueZ"] --> D["Hue bulb"]
```

Quick changes go out without waiting for an answer. The last colour is confirmed. Bluetooth limits how often the bulb can receive changes.

<details>
<summary>How fast is it?</summary>

Measured with slow-motion video on the tested setup, the light switched within about 4 ms and, on average, about 20 ms after the monitor (usually 0 to 50 ms). Up to 20 changes per second all arrived; at 30 per second about a third were lost, because the Bluetooth link exchanged data only about every 45 ms. Your results may differ.

</details>

## Problems and answers

| Symptom | What to do |
| --- | --- |
| Bulb not listed | Check power, range, BlueZ and that exactly one Hue bulb is paired. Check the log for discovery or device-creation failures. If it says the device creation limit is reached, restart OpenRGB. |
| Pairing fails | Check power, range and BlueZ; make the bulb discoverable and retry [pairing](#install). A factory reset can change its address. |
| Colours do not change | Close other apps connected to the bulb, such as the Hue app or Python bridge. |
| Bulb missing from Effects | In the Effects plugin, choose **Rescan Devices**. |
| Bulb stays on when OpenRGB closes | OpenRGB 1.1 unloads plugins before the exit profile. Set the bulb to black before closing. |
| Light does nothing at startup | It waits until you choose a colour or mode, or load a profile. |
| Bulb comes on after a power cut | The bulb does this by itself. The plugin waits for the next change. |
| SDK apps cannot see it | Enable **Serve All Controllers** in the SDK Server tab. The SDK lets other apps talk to OpenRGB. |
| Server-only mode has no bulb | `openrgb --server` does not load plugins. Use the OpenRGB GUI and its SDK Server tab instead. |

For a suspend profile, the bulb must be connected and you must have used a colour or mode since OpenRGB started or last resumed. OpenRGB loads the suspend profile before sleep.

Look for `[HueBLE]` lines in OpenRGB's log. They use a shortened bulb ID, not its Bluetooth address. Check logs for private data before sharing them.

## Python bridge (optional, older)

<details>
<summary>Use the older Python bridge</summary>

The bridge worked with a real bulb on Linux before OpenRGB 1.1; it has not been retested with 1.1. It mirrors another OpenRGB device or zone instead of adding the bulb as a device.

The bridge requires Python 3.11 or later, Git, and OpenRGB with its SDK server
enabled, as well as the Linux Bluetooth and bulb requirements above. Disable the
native plugin and close other programs controlling the bulb before using the bridge.

**Install the Python bridge**

In a Linux shell, run:

```bash
git clone https://github.com/BLADR-ONE/PhillipsHueBLEOpenrgb.git
cd PhillipsHueBLEOpenrgb
python3 -m venv .venv
.venv/bin/python -m pip install -e .
```

The examples below use the virtual environment directly and run from the
repository directory.

**Find and inspect the bulb**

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

**Configure and run the bridge**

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

**Troubleshooting**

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

**Bridge limits**

The Python bridge controls one bulb and does not read bulb state back. Bluetooth
is better suited to static colours and slow changes than fast, frame-synchronised
effects. Long-duration operation and recovery after going out of range have not
been validated for the bridge.

</details>

## For developers

<details>
<summary>Repository layout and tests</summary>

`plugin/` contains the native plugin, `src/` the Python bridge, and `tests/` the Python tests.

Run the native worker tests:

```bash
cd plugin/tools/worker-test && make -f build.mk worker-test && ./worker-test
```

From the repository root, install pytest into the virtual environment and run the Python tests:

```bash
.venv/bin/python -m pip install pytest
.venv/bin/python -m pytest -q
```

</details>

## Help improve it

It is especially useful to hear whether another bulb model or Linux distribution works. Open an issue with the bulb model, distribution, OpenRGB version and `[HueBLE]` log lines. Check the logs for private data before sharing them.

## Licence

This project is licensed under [GPL-2.0-or-later](LICENSE).

Not affiliated with Philips/Signify or the OpenRGB project.

Built with the help of several AI models: Claude (Anthropic) coordinated the work and did most of the planning, and GPT models (OpenAI) helped with the code, tests and documentation.
