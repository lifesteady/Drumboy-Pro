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
//   - Voice::loop   step 2, chop by ear: the slice (counterStart..counterEnd) loops while the
//                   knobs move start / end; the engine re-reads both every block.
//   - db::Decay     step 3, per-pad decay: replaces the envelope in processVoiceDb.
//   - output stage  step 3, SP output filters: processAudioLayer, after the voices (Controller.cpp,
//                   see "DB1200 build: output filters").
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
};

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

}  // namespace db

#endif  // DB1200_BUILD
