# DB1200 firmware (second build target)

A separate firmware built from the same project. Everything only it has lives in this folder
and behind `DB1200_BUILD`; without that define these files compile to nothing, so the main
firmware's `.bin` is byte-for-byte the same.

## Build

In STM32CubeIDE: refresh the project (F5) after pulling, then pick the **DB1200** build
configuration (hammer drop-down, or Project > Build Configurations > Set Active > DB1200).
Output: `DB1200/Drumboy-Pro-App-H723-DB1200.bin` (the main firmware stays in `Debug/`).

To make an SD update package:

    Drumboy-Pro-Firmware-Builder Drumboy-Pro-App-H723-DB1200.bin Drumboy_Pro_Fw_DB1200.bin

and put it at the root of the card as usual. Going back is the same with the main package.

## SD card

The DB1200 firmware works inside `/DB1200` on the card, so its projects, kits, presets and
samples never touch the main firmware's. Set it up once by copying the card's `System` and
`Sample` folders into `/DB1200/` (start with the reference `02 Software/Sd Card` contents).
A card without the folder gets an empty one made, and start-up reports the missing System folder.

## What is left out (flash)

SYNTH pads, SENDS routing and the MASTER page (the limiter still runs). That frees about 53 KB.

## Engine

See `Db1200.h`: per-voice 26.04 kHz clock times pitch, drop-sample reads, 12-bit truncation,
zero-order hold to the 44.1 kHz output, level after the DAC. No interpolation or smoothing.

## Chop by ear (step 2)

No waveforms: the chop loops and the knobs move its start and end while you listen.

1. Hold INST and press a pad: the drum's SP page opens.
2. Tap INST: the CHOP BY EAR page opens.
3. Turn knob 4 right: LOOP ON, the chop plays over and over (left: off, it stops).
4. Knob 1 = START, knob 2 = END, knob 3 = SLIDE (moves both, same length). Turn fast for big
   steps; hold ADD while turning for the finest (one SP tick, about 0.04 ms).
5. Knob 6 (PITCH) still works while it loops. Tap INST to close (the loop stops).

Each drum keeps its chop per pad bank, saved with the project / kit (bank A in the file's
extension area where the main firmware keeps SENDS, banks B-D at the end of the banks file).
Hits play inside the chop; INST page 2 START / END then trim inside it. Recording a new take or
placing a chop from the Chop editor resets the drum's chop to the whole sound.
