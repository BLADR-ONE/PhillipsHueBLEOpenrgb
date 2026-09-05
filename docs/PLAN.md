# Philips Hue BLE OpenRGB Plan

## Goal

Control Bluetooth-capable Philips Hue lights from OpenRGB on Linux and Windows.

The initial deliverable is one-way OpenRGB-to-Hue control. The final goal is a
native OpenRGB plugin or controller that exposes each Hue bulb as an OpenRGB
light device.

## Recommended Architecture

Use a staged approach:

```text
Stage 1: Python proof of concept
OpenRGB SDK -> Python service -> HueBLE -> BLE Hue bulb

Stage 2: Native OpenRGB plugin
OpenRGB plugin API -> virtual RGB controller(s) -> Qt Bluetooth -> BLE Hue bulb
```

Each discovered Hue bulb should be represented as one OpenRGB `Light` device
with one controllable LED.

## Technology Choices

- **Proof of concept:** Python 3.11+, HueBLE, and the OpenRGB SDK.
- **Native BLE layer:** Qt Bluetooth, which supports BLE central mode on Linux
  through BlueZ and Windows through WinRT.
- **Native integration:** OpenRGB Plugin API version 5, which can create and
  register virtual RGB controllers dynamically.
- **Avoid for the native implementation:** SimpleBLE. Its current BUSL-1.1
  license is unsuitable for an unrestricted OpenRGB integration.

HueBLE is appropriate for validating the hardware and protocol, but it is not
the final dependency because the native OpenRGB integration will be C++.

## Validated Hardware

Verified facts from the BLE debug probe capture:

- **OS / stack:** Linux with BlueZ; onboard Bluetooth adapter.
- **Bulb:** Philips Hue bulb named **Birou**, model **440400982842**, firmware
  **1.104.2**.
- **BLE address:** Direct BLE address uses a **random** address type.
- **Pairing:** Initial pairing and authenticated connection both succeeded.
- **RSSI:** **-56 dBm** at discovery time.
- **Supported controls:** power, brightness, color temperature, CIE xy color,
  and effects.
- **Write test result:** Approved write test succeeded — power on, brightness
  set to 64, xy requested `0.3127 / 0.3290` and read back
  `0.31286 / 0.32912` (expected device quantization).
- **Untested:** Write controls beyond the approved test remain untested.

## Hardware Validation

End-to-end run against a real Philips Hue BLE bulb and a real OpenRGB server
on Linux (CachyOS), with `openrgb --server --noautoconnect` running
throughout. The OpenRGB SDK Server was confirmed online and the service
connected using the `openrgb-python` protocol version 4.

- `--list-devices` worked; it correctly showed a device reporting black.
- `--once --dry-run` on a black source produced target `off` with no Bluetooth
  traffic.
- `--once` on a white source drove the bulb to white, visually confirmed by the
  user.
- Continuous run, roughly 100 s at a 1 s poll interval: the bulb followed three
  live colour changes (green, blue, red), visually confirmed by the user.
  Exactly 4 applied writes and 90 `Target unchanged` dedup suppressions across
  94 poll cycles. Zero errors, warnings, or tracebacks; clean exit.
- The applied targets were `xy=(0.64, 0.33)` red, `xy=(0.3, 0.6)` green, and
  `xy=(0.15, 0.06)` blue. These match the published CIE 1931 chromaticities of
  the sRGB primaries, which is independent evidence that `rgb_to_target` is
  correct.

This is a successful smoke test, not proof of long-running stability.

Validation commands and their outcomes:

| Command | Outcome |
|---------|---------|
| `python -m pytest tests/ -v` (54 tests) | All 54 passed |
| `python -m compileall src/` | Compiled successfully |
| `hue-openrgb-sync --help` | Help text displayed |
| `pip install -e .` (editable install) | Package installed |

## Phases

### 1. BLE Capability Probe (done)

Create a Python CLI that:

- Lists HueBLE-compatible advertisements.
- Connects to a selected light and performs first-time pairing when necessary.
- Reads its model, name, and state.
- Safely tests power, brightness, and color control.

This verifies that the laptop adapter, OS Bluetooth stack, bulb model, and
firmware work together before OpenRGB integration is added.

### 2. OpenRGB-to-Hue Proof of Concept (done)

Create a Python process that:

- Connects to the OpenRGB SDK server, normally on TCP port `6742`.
- Maps one OpenRGB controller or zone to one configured Hue bulb.
- Receives or samples OpenRGB color changes.
- Converts sRGB to CIE xy and derives Hue brightness from the source color.
- Sends deduplicated, rate-limited updates through HueBLE.
- Reconnects to OpenRGB and bulbs after connection loss.

Start near two updates per second per bulb and tune only after testing.

### 3. Cross-Platform Validation

Validate the proof of concept on both supported platforms:

- **Linux:** BlueZ must be installed and usable through the user D-Bus session.
- **Windows:** use Bleak's WinRT backend and keep BLE work on an
  MTA-compatible asynchronous thread.

Test discovery, first-time pairing, reconnect behavior, color accuracy, and
sustained color updates.

### 4. Native OpenRGB Plugin

Implement a Qt plugin that:

- Provides a configuration and rescan UI for discovery and pairing.
- Creates one OpenRGB virtual `DEVICE_TYPE_LIGHT` controller per paired bulb
  with `CreateVirtualRGBController` and `RegisterVirtualRGBController`.
- Uses Qt Bluetooth GATT APIs in a dedicated worker thread.
- Does not block the OpenRGB UI or device-update thread during scanning,
  pairing, connecting, or writing.
- Coalesces color changes and applies a per-bulb update rate limit before GATT
  writes.

### 5. Optional Upstream OpenRGB Controller

If the project should become an official OpenRGB device implementation, port
the validated controller into OpenRGB's `Controllers/` tree with a generic
detector.

This provides a first-class physical controller rather than a plugin-created
virtual controller, but has a higher maintenance cost and requires upstream
acceptance.

## Constraints and Risks

- HueBLE discovery is documented as model and firmware sensitive. Include a
  standard BLE scan and manual selection fallback.
- First-time pairing requires the bulb to be in pairing mode. The Hue app's
  "Make Discoverable" flow or a factory reset can enable it.
- A factory reset may change a bulb's BLE address. Persist a stable identity
  where possible and rediscover by name or Hue manufacturer service if the
  saved address no longer works.
- BLE is suitable for static colors and low-frequency effects, not
  frame-synchronized ambient lighting.
- Several connected bulbs share one laptop Bluetooth radio. Only increase
  concurrent update frequency after reliability testing.
- Hue bulbs have different color gamuts. Initially allow bulbs to clamp
  out-of-gamut xy values; add per-model gamut handling after the initial
  end-to-end path is reliable.
- **Coarse OpenRGB color granularity** — the three validated sources (a
  Sapphire Radeon RX 7900 XTX Nitro+, a ROYUAN Gaming Keyboard, and a G502
  LIGHTSPEED Wireless Gaming Mouse) each expose only 1 LED in 1 zone, so
  zone-level and per-LED averaging are untested.
- **No multi-bulb support** — the service targets one bulb.
- **No bidirectional feedback** — bulb state is never read back.
- **No native OpenRGB integration** — the bridge runs as a standalone service.

## Open Decision

Choose the intended final distribution:

1. A separately installed OpenRGB plugin that exposes Hue bulbs as virtual
   controllers.
2. An upstream OpenRGB controller for first-class device support.

## Next Steps

1. Finish the remaining Linux proof-of-concept validation: reconnect behavior
   after the bulb goes out of range, and a long-duration run. Discovery, color
   accuracy, and short sustained updates are already done.
2. Validate the same Python proof of concept on Windows with Bleak's WinRT
   backend.
3. Choose the final distribution before native work: separately installed
   OpenRGB plugin or upstream OpenRGB controller.
4. Implement the selected native OpenRGB integration using Qt Bluetooth.
