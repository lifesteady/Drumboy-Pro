// DB1200 build, step 3: the SP output filters, one per drum (its SP page, knob 3).
// Compiles to nothing in the main firmware (no DB1200_BUILD).
//
// The voices already come out of the 12-bit / 26.04 kHz engine (Db1200.cpp), so there is no
// sample-and-hold here: only what the SP's output channels did to that signal.
//   CH 1-2  SSM2044-style 4-pole low-pass with a little resonance. Its cutoff follows the sound's
//           own level: wide open on the hit, closing as it dies away (or as DECAY pulls it down).
//           SWEEP (ADD + knob 4) sets how far it closes.
//   CH 3-6  fixed, steep low-pass (4-pole Butterworth, about 10 kHz): the top above it goes, the
//           body and the grit below it stay.
//   CH 7-8  nothing: the brightest, aliasing and all.
#ifdef DB1200_BUILD

#include "Controller.h"
#include "Db1200.h"

namespace {

struct Biquad {
    float b0, b1, b2, a1, a2;
};

Biquad lowPass(float fc_, float q_) {
    /// @brief RBJ low-pass at the codec rate.
    const float w = 6.2831853f * fc_ / db::kOutHz;
    const float c = cosf(w), al = sinf(w) / (2.0f * q_);
    const float a0 = 1.0f + al;
    Biquad f;
    f.b0 = ((1.0f - c) * 0.5f) / a0;
    f.b1 = (1.0f - c) / a0;
    f.b2 = f.b0;
    f.a1 = (-2.0f * c) / a0;
    f.a2 = (1.0f - al) / a0;
    return f;
}

constexpr float kCh36Hz = 10000.0f;
constexpr float kCh12TopHz = 13000.0f;
constexpr float kCh12Res = 1.3f;

struct Lane {
    float z[4];          // CH 1-2 ladder, or CH 3-6 two biquads (two states each)
    float env, peak;     // CH 1-2 level follower
    uint8_t mode;        // the filter the state belongs to (a change starts it clean)
};
// In RAM_D2 (RAM_D1 is full). NOLOAD: not zeroed at start-up, so the first block clears it.
__attribute__((section(".RAM_D2"))) Lane lane[kLayerLibrarySize];
__attribute__((section(".RAM_D2"))) Biquad s1, s2;

}  // namespace

void Controller::db_outputFilters() {
    /// @brief After the voices (and ring-outs) are in each drum's lane: its output filter.
    static bool init = false;
    if (!init) {
        init = true;
        s1 = lowPass(kCh36Hz, 0.5412f);   // 4th-order Butterworth: Q 0.541 and 1.307
        s2 = lowPass(kCh36Hz, 1.3066f);
        for (uint8_t i = 0; i < kLayerLibrarySize; i++) lane[i].mode = 0xFF;
    }

    for (uint8_t i = 0; i < kLayerLibrarySize; i++) {
        uint8_t mode = layerLibrary[i].spFilter;
        if (mode >= kSpFilterCount) mode = kSpFilterDefault;
        Lane& L = lane[i];
        float* b = audioLayer[i];
        if (mode != L.mode) {
            L.mode = mode;
            L.z[0] = L.z[1] = L.z[2] = L.z[3] = 0.0f;
            L.env = L.peak = 0.0f;
        }
        if (mode == SP_CH78) continue;

        // a silent lane with a settled filter: nothing to do
        bool silent = true;
        for (uint16_t k = 0; k < I2S_BLOCK_SIZE; k++) if (b[k] != 0.0f) { silent = false; break; }
        if (silent && (fabsf(L.z[0]) + fabsf(L.z[1]) + fabsf(L.z[2]) + fabsf(L.z[3]) < 1.0e-7f)) {
            L.z[0] = L.z[1] = L.z[2] = L.z[3] = 0.0f;
            L.env = L.peak = 0.0f;
            continue;
        }

        float z0 = L.z[0], z1 = L.z[1], z2 = L.z[2], z3 = L.z[3];
        if (mode == SP_CH12) {
            // the cutoff for this block (0.7 ms) from the level follower
            const float ratio = (L.peak > 1.0e-5f) ? (L.env / L.peak) : 1.0f;
            const float sweep = (float)layerLibrary[i].spSweep * 0.01f;
            const float floorR = expf(sweep * -3.9f);   // SWEEP 100: down to 2% of the top
            const float fc = kCh12TopHz * (floorR + (1.0f - floorR) * ((ratio > 1.0f) ? 1.0f : ratio));
            const float g = 1.0f - expf(-6.2831853f * fc / db::kOutHz);
            float env = L.env, peak = L.peak;
            for (uint16_t k = 0; k < I2S_BLOCK_SIZE; k++) {
                const float in = b[k];
                const float a = fabsf(in);
                env = (a > env) ? a : env * 0.9994f;            // about 40 ms
                peak = (env > peak) ? env : peak * 0.99996f;    // about 0.6 s
                const float x = in - kCh12Res * z3;
                z0 += g * (x - z0);
                z1 += g * (z0 - z1);
                z2 += g * (z1 - z2);
                z3 += g * (z2 - z3);
                b[k] = z3 * (1.0f + kCh12Res);                  // unity at low frequencies
            }
            L.env = env;
            L.peak = peak;
        } else {   // SP_CH36: two biquads (transposed direct form II)
            for (uint16_t k = 0; k < I2S_BLOCK_SIZE; k++) {
                const float x = b[k];
                const float y1 = s1.b0 * x + z0;
                z0 = s1.b1 * x - s1.a1 * y1 + z1;
                z1 = s1.b2 * x - s1.a2 * y1;
                const float y2 = s2.b0 * y1 + z2;
                z2 = s2.b1 * y1 - s2.a1 * y2 + z3;
                z3 = s2.b2 * y1 - s2.a2 * y2;
                b[k] = y2;
            }
        }
        if (!(z0 > -8.0f && z0 < 8.0f) || !(z3 > -8.0f && z3 < 8.0f)) z0 = z1 = z2 = z3 = 0.0f;   // never let it run away
        L.z[0] = z0; L.z[1] = z1; L.z[2] = z2; L.z[3] = z3;
    }

    // step 5: each drum's level for its meter on the screen (the screen reads and clears it)
    for (uint8_t i = 0; i < kLayerLibrarySize; i++) {
        const float* b = audioLayer[i];
        float p = 0.0f;
        for (uint16_t k = 0; k < I2S_BLOCK_SIZE; k++) { const float a = fabsf(b[k]); if (a > p) p = a; }
        if (p > db::scr.padPeak[i]) db::scr.padPeak[i] = p;
    }
}

#endif  // DB1200_BUILD
