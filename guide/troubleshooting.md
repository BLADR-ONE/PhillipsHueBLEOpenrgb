[Main page](../README.md) · [Guide index](README.md)

# Troubleshooting

## Contents

- Pairing and connection: [bulb does not show up or pairing fails](#bulb-does-not-show-up-or-pairing-fails); [colours do not change](#colours-do-not-change).
- In OpenRGB: [plugin listed but no bulb](#the-plugin-is-listed-but-there-is-no-bulb); [nothing happens at startup](#nothing-happens-at-startup); [SDK apps cannot see the bulb](#sdk-apps-cannot-see-the-bulb); [server-only mode has no bulb](#server-only-mode-has-no-bulb).
- Effects and ambient light: [bulb missing from Effects](#bulb-missing-from-effects); [ambient light looks wrong](#ambient-light-looks-wrong).
- Sleep, closing and power cuts: [suspend profile does not work](#suspend-profile-does-not-work); [bulb stays on when OpenRGB closes](#bulb-stays-on-when-openrgb-closes); [bulb comes on after a power cut](#bulb-comes-on-after-a-power-cut).
- Installing and updating: [plugin does not load](#the-plugin-does-not-load); [OpenRGB crashed while replacing the plugin](#openrgb-crashed-while-replacing-the-plugin).

Look for `[HueBLE]` lines in OpenRGB's log when diagnosing a problem. They use a shortened bulb ID, not its Bluetooth address. Check logs for private data before sharing them.

## Pairing and connection

### Bulb does not show up or pairing fails

The bulb may be out of range, unpowered or not discoverable, or BlueZ may not be running. Check power, range and BlueZ. Make the bulb discoverable using the Hue app's voice-assistant “Make Discoverable” flow, or factory-reset it, then retry [pairing](../README.md#install). A reset can change its Bluetooth address. Pair exactly one Hue bulb.

### Colours do not change

Another app may be connected to the bulb. Close other programs controlling it, such as the Hue app or Python bridge, then try a colour again.

## In OpenRGB

### The plugin is listed but there is no bulb

Discovery or device creation may have failed. Check power, range, BlueZ and that exactly one Hue bulb is paired. Check the log for discovery or device-creation failures. If it says the device creation limit is reached, restart OpenRGB.

### Nothing happens at startup

The light waits until you choose a colour or mode, or load a profile. Choose one in OpenRGB.

### SDK apps cannot see the bulb

The SDK lets other apps talk to OpenRGB. Enable **Serve All Controllers** in the **SDK Server** tab so those apps can see the bulb.

### Server-only mode has no bulb

`openrgb --server` does not load plugins. Use the OpenRGB GUI and its **SDK Server** tab instead.

## Effects and ambient light

### Bulb missing from Effects

Effects may need to refresh its device list. In the Effects plugin, choose **Rescan Devices**.

### Ambient light looks wrong

The screen, crop or smoothness settings may need adjusting. See the [ambient light recipe](ambient-light.md).

## Sleep, closing and power cuts

### Suspend profile does not work

OpenRGB loads the suspend profile before sleep. The bulb must be connected and you must have used a colour or mode since OpenRGB started or last resumed. Connect the bulb and use a colour or mode before sleep.

### Bulb stays on when OpenRGB closes

OpenRGB 1.1 unloads plugins before the exit profile. Set the bulb to black before closing.

### Bulb comes on after a power cut

The bulb does this by itself. The plugin waits for the next change; choose a colour or mode to change it.

## Installing and updating

### The plugin does not load

The download needs Qt 6.4 or newer, an x86_64 processor and OpenRGB 1.1. Check these against your setup. On other systems, try [building from source](build-from-source.md). Flatpak is untested and may lack permission to reach Bluetooth; it also keeps plugins in a different folder.

### OpenRGB crashed while replacing the plugin

Installing over the running version crashes OpenRGB 1.1. Restart OpenRGB, remove **Hue BLE** under **Settings > Plugins**, restart again, then install the new file. See [Update](../README.md#update).
