# SP-1200 firmware (second build target)

A separate firmware built from the same project. Everything only it has lives in this folder
and behind `SP1200_BUILD`; without that define these files compile to nothing, so the main
firmware's `.bin` is byte-for-byte the same.

## Build

In STM32CubeIDE: refresh the project (F5) after pulling, then pick the **SP1200** build
configuration (hammer drop-down, or Project > Build Configurations > Set Active > SP1200).
Output: `SP1200/Drumboy-Pro-App-H723-SP1200.bin` (the main firmware stays in `Debug/`).

To make an SD update package:

    Drumboy-Pro-Firmware-Builder Drumboy-Pro-App-H723-SP1200.bin Drumboy_Pro_Fw_SP1200.bin

and put it at the root of the card as usual. Going back is the same with the main package.

## SD card

The SP-1200 firmware works inside `/SP1200` on the card, so its projects, kits, presets and
samples never touch the main firmware's. Set it up once by copying the card's `System` and
`Sample` folders into `/SP1200/` (start with the reference `02 Software/Sd Card` contents).
A card without the folder gets an empty one made, and start-up reports the missing System folder.

## What is left out (flash)

SYNTH pads, SENDS routing and the MASTER page (the limiter still runs). That frees about 53 KB.

## Engine

See `Sp1200.h`: per-voice 26.04 kHz clock times pitch, drop-sample reads, 12-bit truncation,
zero-order hold to the 44.1 kHz output, level after the DAC. No interpolation or smoothing.
