[Main page](../README.md) · [Guide index](README.md)

# Ambient light behind your monitor

The bulb can follow the colours on your screen and spread them onto the wall behind it. Install the [OpenRGB Effects plugin](https://gitlab.com/OpenRGBDevelopers/OpenRGBEffectsPlugin), then:

1. Choose the **Ambient** effect and tick the bulb. Set the bulb to **Direct** mode.
2. Set **FPS** and **Framerate** to 60 and **Smoothness** to 0.
3. On Wayland, use **Select screen** to choose the monitor.
4. To use only the middle of the screen, turn on **Crop stream** and use these example values:

   | Screen size | Left | Top | Width | Height |
   | --- | ---: | ---: | ---: | ---: |
   | 2560 × 1440 | 640 | 360 | 1280 | 720 |
   | 1920 × 1080 | 480 | 270 | 960 | 540 |

The bulb shows one colour at a time and always trails the picture slightly. If the light is too nervous, try Smoothness 20 to 30. If it is late, try reducing Smoothness towards 0; some delay remains. If it follows the wrong part of the screen, check the selected screen and crop values, or turn off **Crop stream** to use the whole screen.
