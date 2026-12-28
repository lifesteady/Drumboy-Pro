#pragma once
// =============================================================================================
// DB1200 build (DB1200_BUILD) - shared definitions.
//
// This folder holds everything that is only in the DB1200 firmware. In the main firmware the
// define is absent, so these files compile to nothing and the main .bin is unchanged.
//
// Engine model (step 1): every voice runs its own 12-bit "DAC" clocked at 26.04 kHz x pitch.
//   - The sound in RAM is 44.1 kHz. The SP clock picks one source sample per tick, with no filter
//     and no interpolation (drop-sample), which puts the sound on the SP's 26.04 kHz grid.
//   - Pitch changes the clock, not the step through the sound: pitched down, the voice really
//     plays at a lower sample rate (fewer, longer steps); pitched up, a higher one.
//   - Each value is truncated to 12 bits and held (zero-order hold) until the next tick, then
//     written to the 44.1 kHz output as it is. No smoothing anywhere.
//   - Level (volume, envelope) comes after the DAC, like the SP's analog VCAs, so a quiet pad
//     keeps the full 12-bit grain of its own sound.
//
// Hooks left for the next steps:
//   - Voice::loop   step 2, chop by ear (done): the slice (counterStart..counterEnd) loops while the
//                   knobs move start / end; the engine re-reads both every block. See Db1200Chop.cpp.
//   - DECAY         step 3 (done): per-pad DECAY 00-31 on knob 8 of INST page 1 (stored in the drum's
//                   envelope); db_envNext gives the envelope an analog, exponential fall.
//   - output stage  step 3 (done): the three SP output filters, per drum, after the voices
//                   (Db1200Filter.cpp, called from processAudioLayer).
// =============================================================================================
#ifdef DB1200_BUILD

#include <stdint.h>
#include <math.h>

namespace db {

constexpr float kClockHz = 26040.0f;                         // SP-1200 sample clock
constexpr float kOutHz = 44100.0f;                           // codec rate (AUDIO_SAMPLE_RATE, checked in Db1200.cpp)
constexpr float kTicksPerOut = kClockHz / kOutHz;            // SP ticks per output sample at unity pitch (0.5905)
constexpr uint32_t kSrcPerTickQ16 = (uint32_t)(kOutHz / kClockHz * 65536.0f + 0.5f);   // 44.1 kHz source samples per SP tick (1.6935), Q16
// The 45 RPM trick: a 33 1/3 record sampled at 45 (more sampling time), then tuned back down.
// Same pitch and length, but the SP clock runs 1.35x slower: 19.29 kHz instead of 26.04.
constexpr float kRpm45 = 45.0f / (100.0f / 3.0f);
constexpr uint32_t kSrcPerTick45Q16 = (uint32_t)(kOutHz / kClockHz * kRpm45 * 65536.0f + 0.5f);
constexpr float kPitchMin = 0.0625f;                         // -4 octaves
constexpr float kPitchMax = 8.0f;                            // +3 octaves
constexpr uint8_t kBits = 12;
constexpr float kSteps = (float)(1 << (kBits - 1));          // 2048 steps per polarity

// The DB1200 firmware keeps its own SD folder: projects, kits, presets and samples never mix
// with the main firmware's. On the card: /DB1200/System/... and /DB1200/Sample/...
constexpr char kSdFolder[] = "/DB1200";

// Per-voice state, inside BeatPlayData (zeroed with it when a hit is set up).
struct Voice {
    float phase;        // SP clock since the last tick (a tick is due at 1.0)
    float held;         // the value on the 12-bit DAC now
    uint32_t tick;      // SP ticks played since the hit (or since the loop wrapped)
    bool started;
    bool loop;          // step 2: loop the slice until the voice is let go
    bool live;          // a pad hit: PITCH follows the drum's knob while it plays
    uint8_t pitchAtHit; // the drum's PITCH (index) when it was hit
    bool rpm45;         // the 45 RPM trick: read as if sampled at 45 and played at 33 1/3
    uint8_t sus;        // ENV: the drum's SUSTAIN (0..kSusMax) when it was hit
    uint8_t rel;        // ENV: its RELEASE step + 1; 0 = OFF, so a voice set up from zeros (preview,
                        //   metronome ...) never releases. These three fill the padding after rpm45.
    bool envRel;        // ENV: the voice is in its RELEASE (the pad was let go)
    float relA, relB;   // step 2: where the hit's START / END (INST page 2, LFO) sit inside the chop, 0..1
};

// Step 2, chop by ear. Each drum (each pad bank) keeps its chop as two points in its sample, stored as
// fractions of the sample's length with 20 bits (exact to the sample for sounds up to 23 s): the
// same chop stays on the same moment when the sound is swapped for a longer or shorter take.
constexpr uint32_t kChopFull = 1u << 20;
constexpr uint32_t kChopMinLen = 64;                          // samples (1.5 ms): the shortest chop
constexpr uint8_t kChopFileMark = 0xC5;                      // the project / kit has chops (kExtMaster, unused here)

static inline uint32_t chopToSamples(uint32_t q_, uint32_t size_) {
    return (uint32_t)(((uint64_t)q_ * size_) >> 20);
}
static inline uint32_t chopFromSamples(uint32_t pos_, uint32_t size_) {
    /// @brief The fraction that maps back to exactly pos_ (rounded up, so chopToSamples gives pos_ again).
    if (size_ == 0) return 0;
    if (pos_ >= size_) return kChopFull;
    return (uint32_t)((((uint64_t)pos_ << 20) + size_ - 1) / size_);
}
static inline void chopPack(uint8_t* d_, uint32_t a_, uint32_t b_) {
    /// @brief Five bytes: start (0..2^20-1) and end - 1 (0..2^20-1), 20 bits each.
    if (a_ >= kChopFull) a_ = kChopFull - 1;
    b_ = (b_ == 0) ? 0 : (b_ - 1);
    if (b_ >= kChopFull) b_ = kChopFull - 1;
    const uint64_t v = (uint64_t)a_ | ((uint64_t)b_ << 20);
    for (uint8_t k = 0; k < 5; k++) d_[k] = (uint8_t)(v >> (8 * k));
}
static inline void chopUnpack(const uint8_t* d_, uint32_t& a_, uint32_t& b_) {
    uint64_t v = 0;
    for (uint8_t k = 0; k < 5; k++) v |= (uint64_t)d_[k] << (8 * k);
    a_ = (uint32_t)(v & (kChopFull - 1));
    b_ = (uint32_t)((v >> 20) & (kChopFull - 1)) + 1;
    if (a_ >= b_) { a_ = 0; b_ = kChopFull; }
}

// Step 3, per-pad DECAY, like the SP's 00-31. It is stored in the drum's own envelope (the same
// HOLD / DECAY the Sample page and KIT table set), so projects and kits keep it with no new bytes:
//   31     HOLD FULL: the sound plays to its end (the default)
//   0-30   HOLD 0 and a decay from the hit, 20 ms .. 2.5 s (each step about x1.17), shaped like an
//          analog VCA: exponential, falling to -60 dB at the end of the time.
constexpr uint8_t kDecayMax = 31;
constexpr float kDecayShortMs = 20.0f;
constexpr float kDecayLongMs = 2500.0f;
constexpr float kDecayCurve = 6.9078f;                       // ln(1000): -60 dB at the end

static inline float decayMs(uint8_t n_) {
    /// @brief The decay time of DECAY n_ (0-30).
    return kDecayShortMs * powf(kDecayLongMs / kDecayShortMs, (float)n_ / 30.0f);
}
static inline uint16_t decayToEnv(uint8_t n_, float envMaxMs_, uint16_t envFull_) {
    /// @brief The envelope's DECAY value (0..envFull_, squared to time) for DECAY n_ (0-30).
    const float v = (float)envFull_ * sqrtf(decayMs(n_) / envMaxMs_);
    return (uint16_t)((v > (float)envFull_) ? envFull_ : (v + 0.5f));
}
static inline uint8_t decayFromEnv(uint16_t hold_, uint16_t decay_, float envMaxMs_, uint16_t envFull_) {
    /// @brief The DECAY step (0-31) nearest to an envelope: HOLD FULL is 31, otherwise the decay time.
    if (hold_ >= envFull_) return kDecayMax;
    const float f = (float)decay_ / (float)envFull_;
    const float ms = f * f * envMaxMs_;
    if (ms <= kDecayShortMs) return 0;
    const float n = 30.0f * logf(ms / kDecayShortMs) / logf(kDecayLongMs / kDecayShortMs) + 0.5f;
    return (n >= 30.0f) ? 30 : (uint8_t)n;
}

static inline float quantize(float x_) {
    /// @brief 12-bit two's complement, truncated like a plain DAC load: -2048 .. 2047 steps, no dither.
    int32_t q = (int32_t)floorf(x_ * kSteps);
    if (q > (int32_t)kSteps - 1) q = (int32_t)kSteps - 1;
    else if (q < -(int32_t)kSteps) q = -(int32_t)kSteps;
    return (float)q * (1.0f / kSteps);
}

static inline uint32_t ticksIn(uint32_t srcLen_, uint32_t perTickQ16_ = kSrcPerTickQ16) {
    /// @brief SP ticks in a stretch of srcLen_ 44.1 kHz samples (at least 1).
    const uint32_t t = (uint32_t)(((uint64_t)srcLen_ << 16) / perTickQ16_);
    return t ? t : 1;
}

static inline uint32_t srcOffset(uint32_t tick_, uint32_t perTickQ16_ = kSrcPerTickQ16) {
    /// @brief Source sample (from the slice start) that SP tick tick_ reads. Fixed point, so a long
    /// sound stays exactly on the 26.04 kHz grid (a float counter drifts past ~250k samples).
    return (uint32_t)(((uint64_t)tick_ * perTickQ16_) >> 16);
}

// Step 4, the sequencer (Db1200Seq.cpp). The SP's feel on the Drumboy's own sequencer:
//   SWING     the SP's six settings, on 1/8 or 1/16 notes only.
//   AUTO-CORRECT (QUANTIZE)  the SP's list: 1/8, 1/8T, 1/16, 1/16T, 1/32, 1/32T, HI-RES (off).
//   SEGMENTS  the 5 sequences are SP segments: each has its own length in bars (the time signature,
//             MEASURE, is shared). A song chains them and each plays at its own length.
//   TAP / REPEAT  the SP's button: ADD + REPT key flips it. TAP: each press of the key plays the
//             last pad (recorded when REC is on). REPEAT: hold the key and pads roll (as before).
constexpr uint8_t kSegCount = 5;                             // = kBankLibrarySize (checked in Db1200Seq.cpp)
constexpr uint8_t kSwingCount = 6;
constexpr uint8_t kSwingSteps[kSwingCount] = {50, 54, 58, 63, 67, 71};
constexpr uint8_t kQuantCount = 7;
constexpr uint8_t kQuantOrder[kQuantCount] = {3, 9, 2, 8, 1, 7, 11};   // kQuantizeInterval indexes: 1/8 .. 1/32T, then OFF
constexpr uint8_t kSegFileMark = 0x5E;                       // project file: kExtMaster + 1 (unused here), bars at + 2 .. + 6

struct Seq {
    uint8_t bars[kSegCount];                                 // each segment's length (1..kMaxBar)
    uint8_t tap;                                             // TAP / REPEAT key: 1 = TAP
    uint8_t toggled;                                         // ADD + REPT just flipped it: its word stays on screen
};
extern Seq seq;                                              // RAM_D2 (RAM_D1 is full), set up in Controller::initialize

// Step 5, the display. The DB1200 screens own the whole display (960 x 540): a status line, the
// eight knob boxes (top and bottom rows, under the real knobs) and side tabs (PAGE, SEGMENT, PAD,
// BANK) round a middle that is each screen's own (Db1200Frame.cpp draws the frame).
//   HOME   (Db1200Screen.cpp) a 2 x 20 dot-matrix LCD, one LED meter per pad with its character in
//          front of it (it hops when the pad plays), and a ruler of the bar's sixteenths.
//   SOUND  (Db1200Sound.cpp) sound assign: INST on HOME opens it for the last pad played.
// The knob boxes show what the current menu would draw in them: while a DB1200 screen owns the
// display, the stock drawing is dropped and its knob texts are caught (Lcd::dbText). ADD + FILL
// steps HOME -> lanes (grid) -> lanes (decay) -> HOME; the HITS menu always shows the lanes.
constexpr uint8_t kLcdCols = 20;
constexpr uint8_t kPads = 10;                                // = kLayerLibrarySize (checked in Db1200Screen.cpp)
constexpr uint8_t kKnobs = 8;

struct Knob {                                                // what the menu drew in one knob box
    char label[12], tag[12], unit[4], value[12];
};

struct Screen {
    // written by the audio interrupt, read (and cleared) by the screen
    volatile float padPeak[kPads];                           // each drum after its output filter, since the last read
    volatile float outPeak[2];                               // the output, after master volume
    volatile uint8_t hits[kPads];                            // counts up on every hit that starts
    volatile uint8_t hitLevel[kPads];                        // the last hit's level, 0..255
    // the screens' own
    uint8_t view;                                            // 0 = DB1200 HOME, 1 = lanes
    uint8_t shown;                                           // HOME is what is on the page now
    uint8_t own;                                             // a DB1200 screen owns the display
    uint8_t mode;                                            // the one drawn: 0 HOME, 1 SOUND (0xFF: none yet)
    uint8_t full;                                            // the frame is to be drawn whole
    uint8_t refill;                                          // the knob texts are to be caught again
    uint8_t seenHits[kPads];
    char lcd[2][kLcdCols];                                   // what the LCD shows now
    Knob knob[kKnobs];
    char menuWord[12];                                       // the menu's name (INST3, RHYTHM ...)
    uint32_t menuKey;                                        // menu + drum + LFO: a change catches the texts again
    uint32_t knobKey[kKnobs], tabKey[4], statusKey, sideKey, rulerKey, panelKey, chipKey[kPads];
    int16_t rulerStep;
    float meterDb[kPads], holdDb[kPads];
    uint32_t holdTick[kPads];
    uint8_t meterSeg[kPads], holdSeg[kPads];
    uint8_t focusMark[kPads];                                // HOME: how each pad's number was drawn (1 plain, 2 focus)
    float hop[kPads], hopV[kPads];                           // each character's height above the ground, px and px/s
    uint32_t landTick[kPads], blinkTick[kPads];
    uint32_t critterKey[kPads];
    uint32_t encSeen[kKnobs];                                // each knob's last move (Encoder::millisCurrent) seen
    int8_t hotKnob;                                          // the knob turned last (its box lights a while)
    uint32_t hotTick;
    uint32_t frameTick, meterTick, rand, keptTick, cpuTick;
    uint16_t tryMask;                                        // SOUND: pads left with a sound tried but not kept (it stays, for when you come back)
    int16_t pvInst, pvSample;                                // the sound in the preview buffer, on pad pvLayer
    uint8_t pvLayer;
    uint32_t pvCount;                                        // its length (0: none)
    float pvNorm;
    uint8_t cpuPct;
    uint32_t sliceKey, cardKey[4];                           // INST: what its slice strip and cards show
    int16_t playSlot;                                        // INST / CHOP: the strip's slot the playhead is on (-1: none)
    int16_t reelAng;                                         // CHOP: the reels' angle (degrees)
    uint32_t envKey, envReadKey;                             // INST EDIT row: the envelope's shape, the readout
    int16_t envPh;                                           // ENV: the playhead's column (-1: none)
    uint32_t ampKey;                                         // INST: the sound sliceAmp was measured from
    uint8_t sliceAmp[140];                                   // INST: THE SLICE's picture, loudness per dot column (0..5)
    uint8_t clearMid;                                        // INST: the cards' area is to be cleared (left the ENV window)
};
extern Screen scr;                                           // RAM_D2, set up by db_screenInit

// PITCH: the knob moves whole semitones, -24 .. +12 (steps 26 .. 62, 50 = 0: Db1200Pitch.h). ADD +
// PITCH fine-tunes the drum by a cent a click and carries into the next semitone (Db1200Tune.cpp).
// The fine tune is the drum's (not each bank's), saved where the main firmware keeps VINYL SIM
// (there are no effects here): 10 bytes from kExtVinyl, then kTuneFileMark at kExtVinyl + 11.
// Files without the mark have the older PITCH steps; they are turned into semitones + cents on load.
constexpr uint8_t kSemiZero = 50;
constexpr uint8_t kTuneFileMark = 0x7E;
struct Tune {
    int8_t fine[kPads];                                      // cents, -50 .. +49
    float ratio[kPads];                                      // 2^(fine / 1200), for the engine
    uint8_t fmt;                                             // the file being loaded: 0 main firmware's steps, 1 older DB1200 steps, 2 semitones
};
extern Tune tune;                                            // RAM_D2, set up by db_tuneInit

static inline int16_t oldCents(uint8_t raw_, uint8_t fmt_) {
    /// @brief An older file's PITCH step in cents: main firmware 0.24 semitone a step down, older
    /// DB1200 0.48; both 0.12 up.
    const int16_t d = (int16_t)raw_ - 50;
    if (d >= 0) return (int16_t)(d * 12);
    return (int16_t)(d * ((fmt_ == 1) ? 48 : 24));
}

// The INST page's rows: UP / DOWN pick them (Db1200Rows.cpp).
//   VOICE  knobs 5-8 LEVEL PITCH PLAY DECAY           (the stock INST menu's knobs)
//   EDIT   knobs 1-4 START END SLIDE LOOP             the chop (chop by ear, Db1200Chop.cpp)
//          knobs 5-8 ATTACK DECAY SUSTAIN RELEASE     the envelope (DECAY is the same as VOICE's)
//   FEEL   knobs 5-8 TIMING CHANCE  -  -
constexpr uint8_t kRowVoice = 0, kRowEdit = 1, kRowFeel = 2, kRowCount = 3;

// ENV. ATTACK is the drum's envelope attack (Layer::envAttack, in every file already) in 31 steps.
// SUSTAIN and RELEASE are new: after the attack and DECAY the sound stays at SUSTAIN while the pad
// is held, and RELEASE fades it once the pad is let go (a hit from the sequencer is let go at once:
// attack, decay to SUSTAIN, then the release). RELEASE OFF (the default) keeps the old one-shot
// behaviour: letting go does nothing. Saved per drum in spare bits of the extension area:
//   SUSTAIN bits 0-3 in kExtRevSend's low nibble (no sends here), bit 4 in kExtSweep bit 7;
//   RELEASE in kExtVoice bits 4-7; kEnvFileMark at kExtVinyl + 10 says they are there.
constexpr uint8_t kAtkMax = 30;                              // 00 none, 01-30 = 1 ms .. 1 s
constexpr uint8_t kSusMax = 20;                              // x 5 %
constexpr uint8_t kRelOff = 15;                              // 00-14 = 20 ms .. 4 s, 15 = OFF
constexpr uint8_t kEnvFileMark = 0xE5;
static inline float attackMs(uint8_t n_) { return n_ ? powf(1000.0f, (float)(n_ - 1) / 29.0f) : 0.0f; }
static inline float releaseMs(uint8_t n_) { return 20.0f * powf(200.0f, (float)n_ / 14.0f); }

struct Env {
    uint8_t sus[kPads];
    uint8_t rel[kPads];
    uint8_t row;                                             // the INST page's row (kRowVoice ..)
};
extern Env env;                                              // RAM_D2, set up by db_envInit

}  // namespace db

#endif  // DB1200_BUILD
