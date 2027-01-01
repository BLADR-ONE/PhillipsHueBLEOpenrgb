[Main page](../README.md) · [Guide index](README.md)

# Build from source

You need OpenRGB 1.1 and the Bluetooth setup described on the [main page](../README.md#will-it-work-for-me). Pair the bulb using the [install steps](../README.md#install).

## Install build tools

Choose your Linux family. Check that the command finishes without an error before continuing.

Arch-based (tested):

```bash
sudo pacman -S --needed base-devel git qt6-base
```

Debian or Ubuntu (untested):

```bash
sudo apt install build-essential git qt6-base-dev
```

Fedora (untested):

```bash
sudo dnf install gcc-c++ make git qt6-qtbase-devel
```

## Build

```bash
git clone https://github.com/BLADR-ONE/PhillipsHueBLEOpenrgb.git
cd PhillipsHueBLEOpenrgb
git submodule update --init
mkdir -p build
cd build
qmake6 ../plugin/OpenRGBHueBLEPlugin.pro
make
```

A separate build folder keeps generated files out of the source tree. Check that `make` finishes without an error and creates `libOpenRGBHueBLEPlugin.so` in the build folder.

## Install manually

Close OpenRGB, then run these commands from the build folder:

```bash
mkdir -p ~/.config/OpenRGB/plugins
cp libOpenRGBHueBLEPlugin.so ~/.config/OpenRGB/plugins/
```

Check that the copy finishes without an error. Open OpenRGB and try a colour. If the bulb does not appear, see [troubleshooting](troubleshooting.md#the-plugin-is-listed-but-there-is-no-bulb). Always close OpenRGB before replacing the file. Flatpak keeps its plugins in a different folder and is untested.

## Update a source build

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

## Uninstall a manually copied plugin

Close OpenRGB, then delete only the plugin file:

```bash
rm ~/.config/OpenRGB/plugins/libOpenRGBHueBLEPlugin.so
```

For a plugin installed through OpenRGB, use the [main page uninstall steps](../README.md#uninstall).

## Repository layout and tests

`plugin/` contains the native plugin; `old/python-bridge/` contains the older Python bridge and its tests.

Run the native worker tests:

```bash
cd plugin/tools/worker-test && make -f build.mk worker-test && ./worker-test
```

From the repository root, enter the older bridge directory, install pytest into its virtual environment and run the Python tests. See [Python bridge installation](../old/python-bridge/README.md#install-the-python-bridge) to create the virtual environment.

```bash
cd old/python-bridge
.venv/bin/python -m pip install pytest
PYTHONPATH=src .venv/bin/python -m pytest -q
```
