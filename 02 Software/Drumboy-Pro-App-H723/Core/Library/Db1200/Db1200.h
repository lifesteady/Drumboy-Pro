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
