<div align="center">

# Philips Hue Bluetooth for OpenRGB

Control a Bluetooth Philips Hue bulb from [OpenRGB](https://openrgb.org). No Hue Bridge needed.

![OpenRGB 1.1](https://img.shields.io/badge/OpenRGB-1.1-blue) ![Linux](https://img.shields.io/badge/platform-Linux-blue) ![Licence GPL-2.0-or-later](https://img.shields.io/badge/licence-GPL--2.0--or--later-blue) ![Status 1.0 release candidate](https://img.shields.io/badge/status-1.0%20release%20candidate-blue)

<img src="assets/ambient-light.svg" width="820" alt="Animation: the light behind a monitor follows the colours on the screen">

<img src="assets/openrgb-device.png" width="620" alt="OpenRGB showing a Philips Hue bulb as a device, with colour and mode controls">

</div>

## What it does

- Adds one bulb as an OpenRGB device, with eight modes including adjustable white.
- Works with the OpenRGB Effects plugin, including screen ambient light.
- Follows quick colour changes, up to about 20 per second on the tested setup.
- Recovers after a power cut and after sleep.
- Connects over Bluetooth: no Bridge, cloud or Hue account is needed while in use.

## Will it work for me?

| Status | Setup |
| --- | --- |
| Tested | One Arch-based Linux system, OpenRGB 1.1 and one bulb, model 440400982842. One bulb at a time. |
| Might work | Other Bluetooth Hue bulbs, other Linux distributions, and OpenRGB as an AppImage or Flatpak. The official AppImage worked with a simulated bulb; Flatpak is untested and may lack Bluetooth permission. |
| Will not work | Windows, OpenRGB before 1.1, bulbs without Bluetooth, or more than one paired Hue bulb. |

You need a Bluetooth Low Energy adapter, a powered bulb within range, and BlueZ (Linux's Bluetooth service) running. The download is for 64-bit PCs (x86_64) and needs Qt 6.4 or newer. This covers Debian 12 and newer, Ubuntu 24.04 and newer, and current Fedora and Arch. Other systems can [build from source](guide/build-from-source.md).

Not fully tested yet: the first colour after a computer restart, and moving out of Bluetooth range.

## Install

You need OpenRGB 1.1. Open a terminal for the first step.

1. **Pair the bulb.** Pair exactly one Hue bulb, and close the Hue app and other programs controlling it. Replace the example address with the bulb's address from the scan:

   ```text
   bluetoothctl
   scan on
   pair AA:BB:CC:DD:EE:FF
   trust AA:BB:CC:DD:EE:FF
   scan off
   exit
   ```

   Check that pairing succeeds. If the bulb does not show up, see [pairing help](guide/troubleshooting.md#bulb-does-not-show-up-or-pairing-fails). The plugin checks pairing, not trust, and cannot pair the bulb for you.
2. **Download** `libOpenRGBHueBLEPlugin.so` from the [releases page](https://github.com/BLADR-ONE/PhillipsHueBLEOpenrgb/releases).
3. **Install in OpenRGB.** Go to **Settings > Plugins > Install Plugin** and choose the file. The bulb appears under **Devices**; choose **Direct** and a colour. If it does not appear, see [troubleshooting](guide/troubleshooting.md#the-plugin-is-listed-but-there-is-no-bulb).

### Update

In **Settings > Plugins**, select **Hue BLE**, choose **Remove Plugin**, and restart OpenRGB. Then install the new file as above. Do not install over the running version: OpenRGB 1.1 crashes.

## Uninstall

In **Settings > Plugins**, select **Hue BLE**, choose **Remove Plugin**, and restart OpenRGB.

## Have a different Hue bulb?

I only own model 440400982842, so I can't test any others. If you try another bulb, whether it works or not, please [get in touch through an issue](https://github.com/BLADR-ONE/PhillipsHueBLEOpenrgb/issues/new?template=bulb-report.yml) so I can change the plugin to support it. Pull requests are welcome.

## More help

- [Guide index](guide/README.md) — find help by task.
- [Troubleshooting](guide/troubleshooting.md) — solve common problems.
- [Modes](guide/modes.md) — choose a colour or effect.
- [Ambient light](guide/ambient-light.md) — match the light to your screen.
- [Build from source](guide/build-from-source.md) — build, install and test the plugin.
- [How it works](guide/how-it-works.md) — learn about colour updates and speed.
- [Older Python bridge](old/python-bridge/README.md) — kept for reference.

## Licence

This project is licensed under [GPL-2.0-or-later](LICENSE).

Not affiliated with Philips/Signify or the OpenRGB project.

Built with the help of several AI models: Claude (Anthropic) coordinated the work and did most of the planning, and GPT models (OpenAI) helped with the code, tests and documentation.
