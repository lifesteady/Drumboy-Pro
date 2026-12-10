// DB1200 build: the 12-bit / 26.04 kHz voice engine and the SD folder. See Db1200.h.
// Compiles to nothing in the main firmware (no DB1200_BUILD).
#ifdef DB1200_BUILD

#include "Controller.h"
#include "Db1200.h"

static_assert(AUDIO_SAMPLE_RATE == db::kOutHz, "the SP engine assumes a 44.1 kHz codec");

SdResult Controller::db_enterSdFolder() {
    /// @brief After mounting: work inside /DB1200, so every path the firmware uses ("System/...",
    /// "Sample/...") lands in the DB1200's own folder. A card without one gets it made, empty:
    /// start-up then says the System folder is missing, which is the hint to copy one in.
    if (f_chdir(db::kSdFolder) == FR_OK) return SD_OK;
    if ((f_mkdir(db::kSdFolder) == FR_OK) && (f_chdir(db::kSdFolder) == FR_OK)) return SD_OK;
    return SD_ERROR;
}

static inline float db_envNext(BeatPlayData& b, bool& ended) {
    /// @brief The drum's envelope (attack, hold, squared decay), the same curve as the main firmware's.
    /// Step 3 swaps this for the SP-style per-pad decay.
    const uint32_t pos = b.envPos++;
    if (pos < b.envAttack) return (float)pos / (float)b.envAttack;
    uint32_t q = pos - b.envAttack;
    if ((b.envHold == 0xFFFFFFFFu) || (q < b.envHold)) return 1.0f;
    q -= b.envHold;
    if (q < b.envDecay) {
        const float x = 1.0f - ((float)q / (float)b.envDecay);
        return x * x;
    }
    ended = true;
    return 0.0f;
}

void Controller::processVoiceDb(uint8_t i, LayerPlayData& lD, float* out_) {
    /// @brief One block of one voice through the SP engine. The voice is active; out_ is zeroed.
    BeatPlayData& b = lD.activeBeatPlayData;
    db::Voice& v = b.db;

    auto finish = [&]() {
        lD.beatStartFlag = false;
        lD.beatEndFlag = true;
        b.active = false;
        b.counter = 0.0f;
        io.midi.txTriggerNoteOff[i] = true;
    };

    // Step 2: the chop loops while its page has LOOP on for this drum (only the drum's main voice:
    // a hit handed on to a ring-out voice, or LOOP turned off, plays to its end and stops).
    const bool loop = v.loop && (i < kLayerLibrarySize) && (earLoop == (int8_t)i);

    // The slice, read every block (chop by ear moves start / end while it loops).
    uint32_t start = b.counterStart, end = b.counterEnd;
    if (end > b.counterMax) end = b.counterMax;
    if (end <= start) { if (!loop) finish(); return; }   // looping: a knob is half way through a move
    const uint32_t perTick = v.rpm45 ? db::kSrcPerTick45Q16 : db::kSrcPerTickQ16;   // 45 RPM: bigger steps through the sound...
    const uint32_t pass = db::ticksIn(end - start, perTick);                  // SP ticks, one way through the slice
    const uint8_t dir = (b.directionMode <= 3) ? b.directionMode : 0;
    const uint32_t cycle = (dir >= 2) ? pass * 2 : pass;             // PING / PONG: there and back

    float pitch = b.increment;
    // PITCH follows the drum's knob live (the hit's note / LFO offset stays on top). Only while the
    // drum still shows the bank the hit came from: another bank's sound keeps the pitch it was hit at.
    if (v.live && (i < kLayerLibrarySize) && (b.bankTag == layerLive[i])) {
        const uint8_t now = layerLibrary[i].pitch;
        if ((now != v.pitchAtHit) && (now <= kMaxLayerPitch) && (v.pitchAtHit <= kMaxLayerPitch)) {
            pitch *= kLayerPitchDataLibrary[now].data / kLayerPitchDataLibrary[v.pitchAtHit].data;
        }
    }
    if (!(pitch >= db::kPitchMin)) pitch = db::kPitchMin;
    if (pitch > db::kPitchMax) pitch = db::kPitchMax;
    const float step = db::kTicksPerOut * pitch * (v.rpm45 ? (1.0f / db::kRpm45) : 1.0f);   // ...at a slower clock: same pitch                     // the voice's clock: 26.04 kHz x pitch

    if (!v.started) {
        v.started = true;
        v.phase = 1.0f;   // the first tick is due on the first output sample
        v.tick = 0;
        v.held = 0.0f;
        io.midi.txTriggerNoteOn[i] = true;
    }
    if (loop && (v.tick >= cycle)) v.tick %= cycle;                  // the slice got shorter under the loop

    const uint32_t stride = b.pcm16 ? 2 : 4;
    float phase = v.phase, held = v.held;
    uint32_t tick = v.tick;
    // The fade the main firmware puts on the end of a cut sound (and on a choke): the last 50
    // output samples. Here it is counted in output samples left, so it holds at any pitch.
    const float fadeTicks = 50.0f * step;

    for (uint16_t k = 0; k < I2S_BLOCK_SIZE; k++) {
        bool endFlag = false, envEnded = false;

        // 1. SP CLOCK: zero, one or (pitched up) several ticks this output sample. Drop-sample:
        // only the last one reaches the DAC.
        if (phase >= 1.0f) {
            const uint32_t n = (uint32_t)phase;
            phase -= (float)n;
            uint32_t t = tick + n - 1;                                 // the tick that lands on the DAC
            tick += n;
            if (t >= cycle) {
                if (!loop) { finish(); break; }
                t %= cycle;
                tick %= cycle;
            }
            // tick t -> place in the slice, by direction
            bool fwd;
            uint32_t m;
            if (dir == 0) { fwd = true; m = t; }
            else if (dir == 1) { fwd = false; m = t; }
            else if (t < pass) { fwd = (dir == 2); m = t; }
            else { fwd = (dir == 3); m = t - pass; }
            uint32_t off = db::srcOffset(m, perTick);
            if (off >= end - start) off = end - start - 1;
            const uint32_t pos = fwd ? (start + off) : (end - 1 - off);
            b.counter = (float)pos;                                    // where the voice is (for the screen)

            const uint32_t addr = b.ramAddress + pos * stride;
            float x = b.pcm16 ? ((float)*(volatile int16_t*)addr * (1.0f / 32768.0f)) : *(volatile float*)addr;
            if (!(x > -4.0f && x < 4.0f)) x = 0.0f;                    // NaN / garbage guard
            held = db::quantize(x);
        }
        phase += step;

        // 2. AFTER THE DAC: fades, envelope, level (the SP's VCAs)
        float s = held;
        if (b.newBeatFlag && !b.fadeAction) b.fadeAction = true;      // a new hit is waiting: fade this one out
        if (!b.fadeAction && b.fadeFlag && !loop && ((float)(cycle - ((tick < cycle) ? tick : cycle)) <= fadeTicks)) b.fadeAction = true;
        if (b.fadeAction) {
            s *= kFadeVolumeMultiplier[b.counterFade];
            if (b.counterFade < 49) b.counterFade++;
            else if (!b.newBeatFlag) endFlag = true;
        }
        if (b.envActive) {
            s *= db_envNext(b, envEnded);
            if (envEnded && !b.newBeatFlag) endFlag = true;
        }
        out_[k] = s * b.volumeMultiplier;

        if (endFlag) { finish(); break; }
    }

    v.phase = phase;
    v.held = held;
    v.tick = tick;
}

#endif  // DB1200_BUILD
