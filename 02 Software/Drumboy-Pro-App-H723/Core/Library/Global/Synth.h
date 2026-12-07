#ifndef __SYNTH_H
#define __SYNTH_H

// Custom: SYNTH pads, ported from Randomwaves Drumboy Pro firmware V1.10 (MIT licence): the 10 engines
// (ControllerAudio.cpp audio_synthVoice / synth_trigger, Global.h kSynthEngineLibrary) on this firmware.
//
// Every pad bank (A-D of each of the 10 pads) is a SAMPLE or one of the 10 SYNTH engines (SynthSet::engine,
// 0 = SAMPLE). One synth voice per pad (mono: a new note of the pad ends the last one). Everything lives in
// spare SDRAM (RAM_SYNTH_ADDRESS): the settings, the 10 voices and the PLUCK string lines. The audio interrupt
// copies a sounding voice into its stack for the block and back, so no internal RAM is used.
// Settings are saved in File_XXX.rws / Drumkit_XXX.rws next to the project / drumkit (stock firmware ignores it).

#include "Dsp.h"

/* Engines -------------------------------------------------------------------*/

const uint8_t kSynthEngineTotal                     = 10;   // KICK SNARE TOM HAT CLAP | ANALOG FM AM/RING FOLD PLUCK
// V4.19: only the 808 KICK is offered (the others weren't good enough); a project saved with another engine still
// plays it. Raise this to offer more engines again (knob 1 steps through engines 1 .. kSynthEnginesOffered).
const uint8_t kSynthEnginesOffered                  = 1;
const uint8_t kSynthDrumEngines                     = 5;    // engines 0-4 are drums, 5-9 melodic

// A-D value types: PCT 0..100 %, BIPCT 0..100 shown -50..+50 %, WAVE list, RATIO table, CENT 0..50
enum SynthParamType : uint8_t { SPT_PCT = 0, SPT_BIPCT = 1, SPT_WAVE = 2, SPT_RATIO = 3, SPT_CENT = 4 };

struct SynthParamDef {
    char header[13];        // 12 chars, the knob header
    uint8_t type;           // SynthParamType
    uint8_t max;
    uint8_t def;
};

struct SynthEngineDef {
    char name[11];
    SynthParamDef param[4]; // knobs 5-8
};

const char kSynthWaveName[4][9]                     = {"SAW", "SQUARE", "TRIANGLE", "SINE"};
const uint8_t kSynthRatioMax                        = 30;   // RATIO = 0.50 + 0.25 * index (0.50 .. 8.00)
const uint8_t kSynthPitchMax                        = 60;   // C2 .. C7
const uint8_t kSynthDefaultPitch                    = 24;   // C4

const SynthEngineDef kSynthEngineLibrary[kSynthEngineTotal] = {
    // DRUM
    {"KICK",     {{"SWEEP       ", SPT_PCT, 100, 60}, {"SWEEP TIME  ", SPT_PCT, 100, 30}, {"CLICK       ", SPT_PCT, 100, 20}, {"DRIVE       ", SPT_PCT, 100, 0}}},
    {"SNARE",    {{"TONE        ", SPT_PCT, 100, 50}, {"SNAP        ", SPT_PCT, 100, 60}, {"COLOR       ", SPT_PCT, 100, 60}, {"SWEEP       ", SPT_PCT, 100, 20}}},
    {"TOM",      {{"SWEEP       ", SPT_PCT, 100, 40}, {"SWEEP TIME  ", SPT_PCT, 100, 40}, {"NOISE       ", SPT_PCT, 100, 10}, {"DRIVE       ", SPT_PCT, 100, 0}}},
    {"HAT",      {{"METAL       ", SPT_PCT, 100, 60}, {"COLOR       ", SPT_PCT, 100, 70}, {"RESONANCE   ", SPT_PCT, 100, 30}, {"DRIVE       ", SPT_PCT, 100, 0}}},
    {"CLAP",     {{"SPREAD      ", SPT_PCT, 100, 40}, {"COLOR       ", SPT_PCT, 100, 60}, {"TAIL        ", SPT_PCT, 100, 40}, {"DRIVE       ", SPT_PCT, 100, 0}}},
    // MELODIC
    {"ANALOG",   {{"WAVE        ", SPT_WAVE, 3, 0}, {"SHAPE       ", SPT_PCT, 100, 0}, {"SUB         ", SPT_PCT, 100, 0}, {"DETUNE      ", SPT_CENT, 50, 10}}},
    {"FM",       {{"RATIO       ", SPT_RATIO, kSynthRatioMax, 2}, {"INDEX       ", SPT_PCT, 100, 40}, {"FEEDBACK    ", SPT_PCT, 100, 0}, {"INDEX ENV   ", SPT_PCT, 100, 50}}},
    {"AM/RING",  {{"RATIO       ", SPT_RATIO, kSynthRatioMax, 6}, {"DEPTH       ", SPT_PCT, 100, 50}, {"WAVE        ", SPT_WAVE, 3, 3}, {"SUB         ", SPT_PCT, 100, 0}}},
    {"FOLD",     {{"FOLD        ", SPT_PCT, 100, 40}, {"SYMMETRY    ", SPT_BIPCT, 100, 50}, {"SUB         ", SPT_PCT, 100, 0}, {"FOLD ENV    ", SPT_PCT, 100, 50}}},
    {"PLUCK",    {{"DAMPING     ", SPT_PCT, 100, 40}, {"BRIGHT      ", SPT_PCT, 100, 60}, {"BODY        ", SPT_PCT, 100, 20}, {"NOISE       ", SPT_PCT, 100, 20}}}};

// A-D that follow the knob while a note sounds (bit k = param k); the others are read at the hit
const uint8_t kSynthContinuousMask[kSynthEngineTotal] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x0E, 0x0E, 0x0A, 0x0F, 0x05};

// ATTACK / DECAY (ms, round values)
const uint16_t kSynthTimeMs[]                       = {0, 1, 2, 3, 5, 7, 10, 15, 20, 25, 30, 40, 50, 60, 70, 80, 90, 100, 120, 150, 170, 200,
                                                       250, 300, 350, 400, 450, 500, 600, 700, 800, 900, 1000, 1200, 1500, 1700, 2000, 2500, 3000, 3500, 4000, 5000};
const uint8_t kSynthMaxAttack                       = 36;   // 2000 ms (0 = OFF)
const uint8_t kSynthMinDecay                        = 1;    // 1 ms
const uint8_t kSynthMaxDecay                        = 41;   // 5000 ms
const uint8_t kSynthDefaultAttack                   = 0;
const uint8_t kSynthDefaultDecay                    = 23;   // 300 ms
const float kSynthLevelCoef                         = 0.70f;    // synth level next to the samples
const float kSynthSlideMs                           = 60.0f;    // SLIDE: glide into the next note

/* Settings of one pad bank (SDRAM) ------------------------------------------*/

// alignas(4): these live in SDRAM, which this firmware leaves as Device memory (the default memory map), where an
// unaligned access faults. A byte-only struct lets the compiler merge neighbouring byte writes into unaligned
// halfword / word writes (V4.11-4.13 crashed at boot in synthSetDefaults); a known 4-byte alignment rules that out.
struct alignas(4) SynthSet {
    uint8_t engine;                                 // 0 = SAMPLE (the pad bank plays its sample), 1..10 = engine + 1
    uint8_t pitch;                                  // 0..60 = C2..C7
    uint8_t attack;                                 // kSynthTimeMs index
    uint8_t decay;
    uint8_t param[kSynthEngineTotal][4];            // A-D of every engine (each keeps its own)
    uint8_t spare[4];                               // [0] factory preset + 1 while unedited (lane name), 0 = none
};
static_assert(sizeof(SynthSet) == 48, "SynthSet is a file record");

inline void synthSetDefaults(SynthSet& s_) {
    memset(&s_, 0, sizeof(s_));
    s_.pitch = kSynthDefaultPitch;
    s_.attack = kSynthDefaultAttack;
    s_.decay = kSynthDefaultDecay;
    for (uint8_t e = 0; e < kSynthEngineTotal; e++)
        for (uint8_t k = 0; k < 4; k++) s_.param[e][k] = kSynthEngineLibrary[e].param[k].def;
}

/* One note request: built by synth_trigger (sequencer, pads, MIDI), taken by the audio interrupt ------*/

struct SynthNote {
    uint8_t engine;                                 // 0 .. 9
    uint8_t bank;                                   // pad bank the note came from (continuous knobs)
    float p[4];
    float level;                                    // linear
    float attackMs;
    float decayMs;
    float noteLog2Hz;                               // log2 of the note in Hz
    uint32_t gateSamples;                           // 0 = the AD envelope alone
    // custom stage 2: the hit's SLIDE / ARP (ACCENT is folded into level and p[] by synth_trigger)
    bool slide;                                     // glide into the next note, holding until it comes
    uint8_t arpMode;                                // 0 off, 1 UP, 2 DOWN, 3 UP-DOWN, 4 RANDOM
    uint8_t arpPoolSize;
    uint8_t arpSteps;                               // notes in the hit
    int8_t arpPool[10];                             // semitones above the note, low to high
    uint32_t stepSamples;                           // one ARP note
    uint32_t holdSamples;                           // SLIDE: hold at most this long
    uint32_t delaySamples;                          // STRUM: wait this long before starting (counted down by the audio)
};
const char kSynthArpName[15][11]                    = {"OFF", "UP", "UP 32", "DOWN", "DOWN 32", "UP-DOWN", "U-D 32", "RANDOM", "RAND 32",
                                                       "UP 2OCT", "UP 2O 32", "DOWN 2OCT", "DOWN 2O 32", "U-D 2OCT", "U-D 2O 32"};
const uint8_t kSynthArpIndexMax                     = 14;
const char kSynthAccentName[4][11]                  = {"-", "ACCENT", "SLIDE", "ACC+SLIDE"};

/* Voice ---------------------------------------------------------------------*/

constexpr uint8_t kOs2N = 8;
static const float kOs2C[kOs2N] = {0.040633461f, 0.150505129f, 0.300757056f, 0.460774505f,
                                   0.609524315f, 0.738503841f, 0.849223810f, 0.949742784f};
struct Os2 {
    float ux[kOs2N], uy[kOs2N];
    float dx[kOs2N], dy[kOs2N];
    void clear() { memset(this, 0, sizeof(*this)); }
};
ALWAYSINLINE void os2Stages(float& a_, float& b_, float* x_, float* y_) {
    for (uint8_t i = 0; i < kOs2N; i += 2) {
        const float t0 = ((a_ - y_[i]) * kOs2C[i]) + x_[i];
        x_[i] = a_;
        y_[i] = t0;
        a_ = t0;
        const float t1 = ((b_ - y_[i + 1]) * kOs2C[i + 1]) + x_[i + 1];
        x_[i + 1] = b_;
        y_[i + 1] = t1;
        b_ = t1;
    }
}
ALWAYSINLINE void os2Up(Os2& o_, float in_, float& u0_, float& u1_) {
    u0_ = in_;
    u1_ = in_;
    os2Stages(u0_, u1_, o_.ux, o_.uy);
}
ALWAYSINLINE float os2Down(Os2& o_, float u0_, float u1_) {
    float a = u1_;
    float b = u0_;
    os2Stages(a, b, o_.dx, o_.dy);
    return 0.5f * (a + b);
}

constexpr uint16_t kPluckLine = 2048;               // floats per voice: down to 21.5 Hz
constexpr uint16_t kPluckMask = kPluckLine - 1;

enum SynthEnvStage : uint8_t { SENV_OFF = 0, SENV_ATTACK, SENV_DECAY, SENV_RELEASE, SENV_HOLD };   // HOLD: a SLIDE note waits at full level

struct SynthVoice {
    bool active;
    bool melodic;
    bool declick;           // fading out (~1 ms) before a waiting note starts
    bool driveOs;
    uint8_t engine;
    uint8_t bank;
    uint8_t stage;
    float p[4];
    float level;
    float lvl;              // smoothed pad LEVEL x level
    float hz;
    // envelope (linear attack, then e^(-4.6u) (1 - u^3) over DECAY)
    float env, attInc, attackSamples, decaySamples, decExp, decMul, decU, decDu, decPeak, relMul;
    uint32_t gateLeft;
    // SLIDE / ARP (stage 2)
    bool slideOut;          // this note glides into the next one
    uint32_t holdLeft;
    float baseHz, hzTarget, glideK;
    uint8_t arpMode, arpPoolSize, arpSteps, arpStep;
    int8_t arpPool[10];
    uint32_t stepLen, stepLeft, stepGate, arpRnd;
    // engines
    float ph[8];
    float fbPrev;
    float sweep, sweepMul, sweepDepth;
    float click, clickMul;
    float burst, burstMul, tail;
    uint32_t t, nextBurst, gap;
    uint8_t burstsLeft;
    float n1, n2, nCoef, nHp;
    dsp::BiquadCoef nc;
    dsp::BiquadState ns;
    float detune;
    float driveG, driveInv, driveMix;
    Os2 os;
    dsp::Adaa adFold;
    float dcX, dcY;
    dsp::Rng rng;
    // PLUCK (Karplus-Strong), line in SDRAM
    uint16_t lw;
    float lPrev, lDamp, lLoss, lNoise;
};

// One pad's synth slot in SDRAM: the waiting note request and the voice
struct SynthSlot {
    SynthNote note;
    volatile uint8_t pending;   // a note waits (written by synth_trigger, taken by the audio interrupt)
    volatile uint8_t release;   // GATE end / pad let go: release the sounding note
    uint8_t spare[2];
    SynthVoice v;
};

/* SDRAM ---------------------------------------------------------------------*/
// After the pad banks (RAM_BANKSOUND_ADDRESS, static_assert in Controller.cpp), before the images (0xC0FB9640).
#define RAM_SYNTH_ADDRESS                           0xC0FA0000
#define RAM_SYNTH_SET_ADDRESS                       RAM_SYNTH_ADDRESS                                // 10 pads x 4 banks x 48
#define RAM_SYNTH_SLOT_ADDRESS                      (RAM_SYNTH_ADDRESS + 0x800)                     // 10 slots (to + 0x1E00)
#define RAM_SYNTH_PLUCK_ADDRESS                     (RAM_SYNTH_ADDRESS + 0x2000)                    // 10 x 2048 floats = 80 KB
const uint32_t kSynthRegionEnd                      = RAM_SYNTH_PLUCK_ADDRESS + (10u * kPluckLine * 4u);
// CHORD voices: a shared pool for the other notes of a synth chord (the pad's own voice plays the root), in the free
// SDRAM after the screen images (0xC0FF2EA4 - 0xC0FFFFF0, Global.h): a header, the slots, then their PLUCK lines.
const uint8_t kSynthChordVoices                     = 6;
#define RAM_SYNTH_POOL_ADDRESS                      0xC0FF2EB0                                      // just after the images (0xC0FF2EA4)
#define RAM_SYNTH_POOL_SLOT_ADDRESS                 (RAM_SYNTH_POOL_ADDRESS + 0x20)                 // header: owners, next
#define RAM_SYNTH_POOL_PLUCK_ADDRESS                0xC0FF3C00                                      // 6 x 2048 floats = 48 KB, to 0xC0FFFC00
static_assert(kSynthRegionEnd <= 0xC0FB9640, "synth SDRAM overlaps the images");

#endif
