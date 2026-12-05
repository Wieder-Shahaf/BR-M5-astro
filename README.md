# BR-M5 Astro

I made a small astrophotography adaptation to an existing open-source Canon Bluetooth remote. My changes focus on setting up a finite exposure sequence and seeing its progress on the M5StickC Plus. The remote and Canon Bluetooth support come from the upstream projects. [BR-M5 Custom](https://github.com/combatistor/BR-M5-custom) · [Original BR-M5](https://github.com/ArthurFDLR/BR-M5)

## What changed for a night shoot

Set a target of 300 frames, start the sequence, and the display shows progress such as `137 / 300` alongside the interval and time to the next shot. After the final shutter command the sequence stops. Rapid clicks accelerate large adjustments, and individual clicks still move one step.

The adaptation also updates battery reporting and keeps the controls in landscape orientation. Tested with a Canon EOS M50 Mark I.

## Build

From the repository root, run `pio run -e M5StickCPlus` to build the firmware with PlatformIO. The `M5StickCPlus-demo` target lets you explore the interface without triggering a camera. [Build targets](platformio.ini) · [Firmware source](src/main.cpp) · [License](LICENSE.md)
