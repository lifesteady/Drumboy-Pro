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

1. Hold INST and press a pad: the pad's INST page opens.
2. Press DOWN to the EDIT row (or hold ADD and tap INST): knobs 1-4 are the chop, 5-8 the envelope.
3. Turn knob 4 right: LOOP ON, the chop plays over and over (left: off, it stops).
4. Knob 1 = START, knob 2 = END, knob 3 = SLIDE (moves both, same length). Turn fast for big
   steps; hold ADD while turning for the finest (one SP tick, about 0.04 ms).
5. Knobs 5-8 shape it while it loops. Leaving the row (UP / DOWN) or the page stops the loop.

Each drum keeps its chop per pad bank, saved with the project / kit (bank A in the file's
extension area where the main firmware keeps SENDS, banks B-D at the end of the banks file).
Hits play inside the chop; INST page 2 START / END then trim inside it. Recording a new take or
placing a chop from the Chop editor resets the drum's chop to the whole sound.

## Output filters and DECAY (step 3)

Each drum goes through one of the SP's three output channels after the 12-bit engine:

- **CH 1-2**: 4-pole low-pass with a little resonance that closes as the sound dies away
  (SWEEP sets how far). The classic "SP kick/bass" channels.
- **CH 3-6**: fixed, steep low-pass at about 10 kHz (4-pole). The default.
- **CH 7-8**: no filter, brightest, aliasing and all.

On the drum's DB1200 page (hold INST and press a pad): knob 3 = OUTPUT FILTER,
ADD + knob 4 = SWEEP (CH 1-2). Code: `Db1200Filter.cpp`.

**DECAY 00-31** is knob 8 of INST page 1 (RESOLUTION in the main firmware, which the 12-bit
engine doesn't use). 31 = FULL (plays to the end, the default); 30 down to 00 fade from the hit,
2.5 s down to 20 ms, with an analog-style exponential fall. It is stored in the drum's own
envelope (HOLD / DECAY), so projects and kits keep it with no new bytes, and the Sample page and
the KIT table's DECAY show the same thing. Code: `db_decay*` and `db_envNext` in `Db1200.cpp`.

## Sequencer (step 4)

The Drumboy's own sequencer (live recording, overdub, note repeat, song mode, undo) with the
SP-1200's ways on top. Code: `Db1200Seq.cpp`.

- **Segments.** The 5 sequences (SONG + pads 1-2 ... 9-10) are SP segments, each with its **own
  length**. On the RHYTHM menu, knob 3 is now **SEG BARS**: the length of the segment on screen
  (1-12 bars). MEASURE (the time signature) is shared. Shortening a segment drops its hits past
  the new end, only in that segment. Switching segments (SONG + pad, or song mode) plays the next
  one at its own length. All five lengths are saved with the project (older projects: every
  segment gets the project's bar count).
- **Songs.** The Song page (SONG key) chains segments with repeats, as before; it says SEGMENT
  now, and its bar count and clock add up each segment at its own length.
- **SP swing.** The SWING knob steps 50 / 54 / 58 / 63 / 67 / 71 %, the SP's six settings, and
  SWING-GRID is 1/8 or 1/16 only.
- **SP auto-correct.** The QUANTIZE knob steps 1/8, 1/8T, 1/16, 1/16T, 1/32, 1/32T, HI-RES
  (no correction). Turning right is finer. New hits are corrected as you play them in.
- **TAP / REPEAT.** The REPT key (METRONOME) is the SP's TAP / REPEAT button. Hold ADD and press
  it to flip modes (the screen says TAP or REPT). REPEAT, the default: hold it and hold pads, they
  roll at the auto-correct rate (as before). TAP: each press of the key plays the last pad you
  hit, and records it when REC is on, so you can tap a part in on one button.

Tap-in recording itself is as before: press REC (with or without the metronome count-in), play
pads while the segment loops, and each pass adds to it.

## Display (step 5)

HOME (the main screen), SOUND (sound assign) and INST (a pad's page) are the DB1200's own and own the whole display
(960 x 540): while one is up, everything the stock firmware draws is dropped (`Lcd::dbOwn`), so none
of the old look shows through. The stock menus still "draw" their knob boxes as always; their texts
(name, value, unit) are caught (`Lcd::dbText`) and shown in the DB1200's knob boxes, so every
menu's knobs read right. Any other page gives the display back and the stock screen is drawn whole.
Code: `Db1200Frame.cpp` (owning the display, the frame), `Db1200Screen.cpp` (HOME),
`Db1200Sound.cpp` (SOUND), `Db1200Inst.cpp` (INST), `Db1200Tape.cpp` (CHOP), `Db1200Draw.h` (shared
drawing). Mock-ups: `doc/db1200-home.png`, `doc/db1200-sound.png`, `doc/db1200-inst.png`,
`doc/db1200-chop.png`.

- **Frame.** Status line (DB1200, the focused pad, segment and transport, project, CPU). The eight
  knob boxes under the real knobs: number in the knob's colour, name, value on green glass; the
  box of the knob you just turned lights up. Tabs: PAGE (HOME / SOUND / INST and whose knobs these are),
  SEGMENT, BANK (in the bank's colour), PAD (the focused pad).
- **HOME.** A 2 x 20 dot-matrix LCD (line 1: transport, segment, BAR.BEAT / bars, tempo; line 2:
  the last pad you played, its name, DECAY and output channel). Left of it what the REPT key does
  (TAP / RPT), right of it NEXT: INST picks sounds. A column per pad in its character's colour: an
  LED meter (after the output filter, 3 dB an LED, peak hold) with the pad's character standing in
  front of it. It hops when the pad plays, squashes when it lands, blinks; a muted pad's sleeps.
  Under the pads, an LED per sixteenth of the bar, the playhead's lit.
- **SOUND.** INST on HOME opens it for the last pad you played. Left: that pad, its character in
  front of an LED meter, the sound ON the pad and the one you're TRYING. FOLDER and SOUND lists:
  LEFT / RIGHT (or the INST knob) picks the folder, UP / DOWN (or the SAMPLE knob) the sound, and
  each move plays it. ADD or CENTER keeps it on the pad (you stay), CLEAR goes back to what's on the
  pad, INST goes back (HOME, or the INST page if you came from there). The pad you're assigning plays the sound you're trying; the other pads
  play their own, so you can hear them together. INST + pad assigns that pad instead; each pad keeps
  the sound it's trying (and the lists their place) until INST takes you HOME. Along the bottom: the
  10 pads and what's on them.
- **INST.** INST + pad opens the pad's page (it is the stock SP page, drawn the DB1200 way). Left:
  the pad (character, LED meter, its sound and folder). THE SLICE: the whole sound as a strip, the
  part that plays lit (the chop, then START / END inside it), a playhead while it plays, and how
  long it plays with PITCH counted. Cards: PITCH (a dial of semitones and the speed),
  DECAY (the fall to silence), CHANNEL (the SP output filter), SPEED (33 / 45 RPM, play direction).
  UP / DOWN pick the row (INST + the pad again steps on); the row in use is solid orange in the
  box on the right and on the knob boxes it uses, and THE SLICE stays where it is on every row:
  - VOICE: knobs 1-4 FOLDER, SOUND, CHANNEL, SPEED; 5-8 LEVEL, PITCH, PLAY, DECAY (the cards above).
  - EDIT: all the editing on one screen. Knobs 1-4 START, END, SLIDE, LOOP: the chop by ear (step 2
    above), over THE SLICE, whose edges take the knobs' colours. Knobs 5-8 ATTACK, DECAY (the same
    as VOICE's), SUSTAIN, RELEASE: one envelope window, the envelope as set (each part in its
    knob's colour) with a playhead that runs along it while the pad sounds, the part and level it
    is at, and a PAD HELD / LET GO bar. After the attack and DECAY the sound stays at SUSTAIN while
    you hold the pad, and RELEASE fades it when you let go. A hit from the sequencer is let go at
    once: attack, decay to SUSTAIN, release. RELEASE OFF (the default) is the old one-shot. Saved
    per drum in spare bits of the extension area (code: `Db1200Rows.cpp`, `db_envNext` /
    `db_releaseBlock` in `Db1200.cpp`).
  - FEEL: knobs 1-4 as VOICE; 5 TIMING (how late each hit plays, up to 18 ms), 6 CHANCE; 7-8 free.
  The main firmware's third row (the effect sends) is gone, as the effects are. INST opens SOUND
  for the pad; ADD + INST jumps to the EDIT row (and back). Mock-ups: `doc/db1200-edit.png`.
- **CHOP** (the tape-loop page, `Db1200Tape.cpp`) is no longer opened: the EDIT row took its place.

**ADD + FILL** on the main screen steps through: DB1200 HOME, lanes (grid), lanes (decay), back to
HOME. The HITS menu always shows the lanes, since you edit hits on them.
