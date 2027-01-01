[Main page](../README.md) · [Guide index](README.md)

# How it works

```mermaid
flowchart LR
    A["OpenRGB or an effect"] --> B["Plugin keeps the newest colour"]
    B --> C["BlueZ"] --> D["Hue bulb"]
```

Quick changes go out without waiting for an answer. The last colour is confirmed. Bluetooth limits how often the bulb can receive changes.

## How fast is it?

Measured with slow-motion video on the tested setup, the light switched within about 4 ms and, on average, about 20 ms after the monitor (usually 0 to 50 ms). Up to 20 changes per second all arrived; at 30 per second about a third were lost, because the Bluetooth link exchanged data only about every 45 ms. Your results may differ.
