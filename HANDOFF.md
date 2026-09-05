# Engineering Handoff — Session End

## Project Goal

Bridge Philips Hue BLE bulbs to OpenRGB via a Python service: read LED colors from OpenRGB's SDK Server, map them to Hue bulb states over Bluetooth Low Energy, and drive the bulbs with averaged, deduplicated color updates.

---

## Read First — OpenRGB Effect Modes Report A Frozen Colour

If the bulb is stuck on one colour, check the source device's OpenRGB mode
before suspecting the bridge or Bluetooth.

While a device is in an effect mode (observed with a GPU in `Rainbow Wave`),
OpenRGB accepts a colour write and silently discards it: the CLI exits 0 and no
error is raised. The SDK keeps reporting a single unchanging colour while the
device visibly animates. During the 2026-09-05 hardware session this cost
significant debugging time and initially looked like a bridge failure.

Setting the device to `Static` or `Direct` makes writes take effect. Devices
differ: the GPU and the mouse became writable in `Static`; a keyboard accepted a
mode change but never reported a colour change under any method tried.

This confirms the note in `LIBRARY_RESEARCH.md` that `.colors` is *reported
controller state*, not visible output.

---

## Completed Work

### Phase 1 — HueBLE Probe & Validation

- Linux BlueZ discovery, pairing, read/write validation pipeline built and verified.
- Bulb summary confirmed:
  - **Model:** Philips 440400982842
  - **Firmware:** 1.104.2
  - **Supported features:** power, brightness, color temperature, CIE xy, light effects
- **Omitted:** Bluetooth addresses and Zigbee addresses are excluded from this document.

### Phase 2 — OpenRGB-to-Hue Python Service

- One-way source mapping: OpenRGB → Hue BLE bulbs.
- Color averaging window applied before sending to bulbs.
- sRGB → CIE xy conversion implemented.
- Black-to-off behavior: pure black sends `off` rather than minimum brightness.
- Deduplication and retry logic for BLE write stability.
- Configuration example provided (`config.example.json`).

### Phase 2b — Diagnosability & Source Selection (this session, untested on hardware)

- `--dry-run`: reads OpenRGB and logs the averaged RGB and the Hue target it
  would apply, without connecting to or writing to the bulb. Reports on every
  poll, including unchanged targets.
- `--list-devices`: prints every OpenRGB device and zone with its LED count and
  averaged color, then exits. Never touches Bluetooth.
- Source selection by name: new optional `openrgb.device_name` and
  `openrgb.zone_name` config keys. A name takes precedence over the
  corresponding index; matching is exact and case-sensitive. Added because
  OpenRGB controller indices shift when devices are re-detected.
- Debug observability: the selected device/zone and color count, the averaged
  RGB, and the chosen off-vs-xy write path are all logged.
- Address redaction: Bluetooth and MAC addresses are masked as `<address>` in
  every log record and error message. A code review found the configured
  address previously leaked to logs and stderr on the common
  bulb-not-found path; that path is now covered by tests.
- Test suite grew from 13 to 44 tests, all passing.

### Phase 2c — Active Mode In `--list-devices` (verified on hardware)

- `--list-devices` now prints each device's active OpenRGB mode as a `mode='...'`
  field on the device line, and prints a warning line under any device whose
  mode is not `Static` or `Direct`. A device that reports no modes renders
  `mode='unknown'` and also warns.
- Real output from the validated build:

  ```
  device 0: 'Sapphire Radeon RX 7900 XTX Nitro+' leds=1 zones=1 mode='Static' average=(255, 0, 0)
    zone 0: 'GPU Zone' leds=1 average=(255, 0, 0)
  device 1: 'ROYUAN Gaming Keyboard' leds=1 zones=1 mode='Direct' average=(0, 0, 0)
    zone 0: 'Keyboard' leds=1 average=(0, 0, 0)
  device 2: 'G502 LIGHTSPEED Wireless Gaming Mouse' leds=1 zones=1 mode='Static' average=(0, 255, 255)
    zone 0: 'Primary Zone' leds=1 average=(0, 255, 255)
  ```

- The warning line is printed after the device line and before its zone lines:

  ```
    ! mode 'Rainbow Wave' is not a direct-colour mode; the reported colour may not match what the device displays
  ```

- Test suite grew from 44 to 49 tests, all passing. The 5 new tests cover the
  mode rendering and the warning condition.

### Hardware Validation Session — 2026-09-05 (PASSED, end to end)

Tested against a real Philips Hue BLE bulb and a real OpenRGB server on Linux
(CachyOS), with `openrgb --server --noautoconnect` running throughout.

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

### User-Confirmed Status

- OpenRGB SDK Server is online.
- Service connected using the `openrgb-python` protocol version 4.

---

## Configuration & Setup Locations

| Item | Path |
|------|------|
| Example config | `config.example.json` |
| Private user config (git-ignored) | `config.json` |
| Virtual environment | `.venv/` |
| Project metadata | `pyproject.toml` |

---

## Validation Commands & Outcomes

| Command | Outcome |
|---------|---------|
| `python -m pytest tests/ -v` (49 tests) | All 49 passed |
| `python -m compileall src/` | Compiled successfully |
| `hue-openrgb-sync --help` | Help text displayed |
| `pip install -e .` (editable install) | Package installed |

---

## Known Limitations

1. **Coarse OpenRGB color granularity** — three devices are visible (a Sapphire Radeon RX 7900 XTX Nitro+, a ROYUAN Gaming Keyboard, and a G502 LIGHTSPEED Wireless Gaming Mouse) and all three report a color, but each exposes only 1 LED in 1 zone. Zone-level and per-LED averaging is therefore untested.
2. **No multi-bulb support** yet — service targets one bulb.
3. **No bidirectional feedback** — bulb state is never read back.
4. **No native OpenRGB plugin** — the bridge runs as a standalone service.
5. **Only a short stress test** — a roughly 100 s continuous run passed cleanly on hardware. Reliability over hours, and reconnect behavior after the bulb goes out of range, remain unverified.

---

## Current Blocker

**None.** The Linux end-to-end validation that was previously blocked is done;
see the Hardware Validation Session above.

**Standing workaround (still required):** normal `openrgb --server` currently
SIGSEGVs on Linux. Running `openrgb --server --noautoconnect` instead prevents
its initial local SDK-client connection; it started successfully, listened on
port 6742, and remained stable for 150 seconds. The exact OpenRGB crash
location is unconfirmed.

---

## Next Steps (Ordered)

1. Finish the remaining Linux proof-of-concept validation: reconnect behavior after the bulb goes out of range, and a long-duration run. Discovery, color accuracy, and short sustained updates are already done.
2. Validate the same Python proof of concept on Windows with Bleak's WinRT backend.
3. Choose the final distribution before native work: separately installed OpenRGB plugin or upstream OpenRGB controller.
4. Implement the selected native OpenRGB integration using Qt Bluetooth.

---

## Relevant Project Files

| File | Purpose |
|------|---------|
| `src/` | Service source code |
| `tests/` | Test suite (49 tests) |
| `config.example.json` | Example configuration |
| `config.json` | Private user config (git-ignored) |
| `pyproject.toml` | Package metadata & build config |
| `Plan.MD` | Project plan |
| `ACTIVE_DELEGATION_PROBLEMS.md` | Active delegation reliability log |
| `README.md` | Project readme |

---

## Git Status

**No git commit was created during this session.** All work remains uncommitted in the working tree.

---

*Handoff generated at end of session. Source, tests, configuration example, and
documentation were modified across these sessions; run `git status` for the
current working-tree state.*
