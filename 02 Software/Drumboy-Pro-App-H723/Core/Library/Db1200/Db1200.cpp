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

// The DECAY's fall inside one block: its level now and the factor per output sample. Worked out
// at the first decaying sample of each block (two expf per voice per block, nothing kept between
// blocks: RAM is full), then just multiplied.
struct DbFall {
    float level = -1.0f;   // < 0: not worked out yet this block
    float mul = 1.0f;
};

static inline float db_envNext(BeatPlayData& b, bool& ended, DbFall& f) {
    /// @brief The drum's envelope: attack, hold, then the SP-style DECAY (step 3), an analog VCA's
    /// exponential fall, -60 dB at the end of the decay time and then silence.
    const uint32_t pos = b.envPos++;
    if (pos < b.envAttack) return (float)pos / (float)b.envAttack;
    uint32_t q = pos - b.envAttack;
    if ((b.envHold == 0xFFFFFFFFu) || (q < b.envHold)) return 1.0f;
    q -= b.envHold;
    const float sus = (float)b.db.sus * (1.0f / (float)db::kSusMax);   // ENV: the level it decays to (0: silence)
    if (q < b.envDecay) {
        if (f.level < 0.0f) {
            const float k = db::kDecayCurve / (float)b.envDecay;
            f.level = expf(-k * (float)q);
            f.mul = expf(-k);
        }
        const float g = f.level;
        f.level = g * f.mul;
        const float d = (g > 0.001f) ? ((g - 0.001f) * (1.0f / 0.999f)) : 0.0f;   // lands on 0 at the end, no step
        return sus + (1.0f - sus) * d;
    }
    if (sus > 0.0f) return sus;   // ENV: holds at SUSTAIN (RELEASE ends it once the pad is let go)
    ended = true;
    return 0.0f;
}

// ---- Step 3: per-pad DECAY (INST page 1, knob 8, where RESOLUTION is in the main firmware)

uint8_t Controller::db_decay(uint8_t l_) const {
    const Layer& L = layerLibrary[l_];
    return db::decayFromEnv(L.envHold, L.envDecay, kEnvDecayMaxMs, kEnvFull);
}

void Controller::db_decayStep(uint8_t l_, int8_t dir_) {
    /// @brief One DECAY step for drum l_: 31 plays the sound to its end; below that it fades from
    /// the hit. Hits already playing keep the decay they started with.
    if (l_ >= kLayerLibrarySize) return;
    Layer& L = layerLibrary[l_];
    int16_t n = (int16_t)db_decay(l_) + dir_;
    if (n < 0) n = 0;
    if (n > db::kDecayMax) n = db::kDecayMax;
    if (n == db::kDecayMax) {
        if (L.envHold >= kEnvFull) return;
        L.envHold = kEnvFull;
    } else {
        const uint16_t v = db::decayToEnv((uint8_t)n, kEnvDecayMaxMs, kEnvFull);
        if ((L.envHold == 0) && (L.envDecay == v)) return;
        L.envHold = 0;
        L.envDecay = v;
    }
    if ((menu == LAYER_INST_0_MENU) && (selectedLayerNum == (int8_t)l_)) db_drawDecay(l_);
    if (page == PAGE_SP) page_markDirty(PAGE_SP);
}

void Controller::db_drawDecay(uint8_t l_) {
    /// @brief Knob 8's value: the step and its time ("31 FULL" = no decay).
    if (l_ >= kLayerLibrarySize) return;
    const uint8_t n = db_decay(l_);
    char t[24], v[12];
    if (n >= db::kDecayMax) snprintf(v, sizeof(v), "FULL");
    else {
        const uint32_t ms = (uint32_t)(db::decayMs(n) + 0.5f);
        if (ms < 1000) snprintf(v, sizeof(v), "%luMS", (unsigned long)ms);
        else snprintf(v, sizeof(v), "%lu.%luS", (unsigned long)(ms / 1000), (unsigned long)((ms % 1000 + 50) / 100 > 9 ? 9 : (ms % 1000 + 50) / 100));
    }
    snprintf(t, sizeof(t), "%02u%8s", n, v);
    lcd_setMenuDataState(WHITE);
    lcd.drawText(t, kMenuDataTextSize, kMenuDataX[7], kMenuDataY[7]);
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

    // ENV: the pad let go (a hit from the sequencer: at once) and the attack and DECAY done -> RELEASE.
    // The fade itself runs where the stock note-off fade does (db_releaseBlock).
    if ((v.rel != 0) && !lD.relActive && !v.envRel && !loop) {
        const bool held = (i < kLayerLibrarySize) && (&lD == &layerPlayData[i]) && (noteRepeatPads & (1u << i));
        if (!held) {
            uint32_t gate = 0;
            if (b.envActive) gate = b.envAttack + ((b.envHold == 0xFFFFFFFFu) ? 0u : (b.envHold + b.envDecay));
            if (!b.envActive || (b.envPos >= gate)) { lD.relActive = true; lD.relGain = 1.0f; v.envRel = true; }
        }
    }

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
    if (i < 2 * kLayerLibrarySize) pitch *= db::tune.ratio[i % kLayerLibrarySize];   // the drum's fine tune (cents), live
    if (!(pitch >= db::kPitchMin)) pitch = db::kPitchMin;
    if (pitch > db::kPitchMax) pitch = db::kPitchMax;
    const float step = db::kTicksPerOut * pitch * (v.rpm45 ? (1.0f / db::kRpm45) : 1.0f);   // ...at a slower clock: same pitch                     // the voice's clock: 26.04 kHz x pitch

    if (!v.started) {
        v.started = true;
        v.phase = 1.0f;   // the first tick is due on the first output sample
        v.tick = 0;
        v.held = 0.0f;
        io.midi.txTriggerNoteOn[i] = true;
        if (i < db::kPads) {   // step 5: the screen's character for this pad hops (higher for a harder hit)
            const float mv = (mixer.masterVolumeFloat > 0.01f) ? mixer.masterVolumeFloat : 0.01f;
            float lv = b.volumeMultiplier / (kLayerVolumeCoef * mv);
            if (!(lv > 0.0f)) lv = 0.0f;
            db::scr.hitLevel[i] = (uint8_t)((lv >= 1.0f) ? 255 : (lv * 255.0f));
            db::scr.hits[i] = (uint8_t)(db::scr.hits[i] + 1);
        }
    }
    if (loop && (v.tick >= cycle)) v.tick %= cycle;                  // the slice got shorter under the loop

    const uint32_t stride = b.pcm16 ? 2 : 4;
    float phase = v.phase, held = v.held;
    uint32_t tick = v.tick;
    // The fade the main firmware puts on the end of a cut sound (and on a choke): the last 50
    // output samples. Here it is counted in output samples left, so it holds at any pitch.
    const float fadeTicks = 50.0f * step;
    DbFall fall;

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
            s *= db_envNext(b, envEnded, fall);
            if (envEnded && !b.newBeatFlag) endFlag = true;
        }
        out_[k] = s * b.volumeMultiplier;

        if (endFlag) { finish(); break; }
    }

    v.phase = phase;
    v.held = held;
    v.tick = tick;
}

bool Controller::db_releaseBlock(uint8_t i, LayerPlayData& lD, float* out_) {
    /// @brief ENV: one block of a voice's RELEASE (instead of the stock 16 ms note-off fade). An analog
    /// fall like DECAY's, -60 dB at the end of the time. false: not an ENV release (the stock fade runs).
    BeatPlayData& b = lD.activeBeatPlayData;
    if (!b.db.envRel) return false;
    const uint8_t r = (b.db.rel > 0) ? (uint8_t)(b.db.rel - 1) : 0;
    if (r >= db::kRelOff) return false;
    const float n = db::releaseMs(r) * (AUDIO_SAMPLE_RATE / 1000.0f);
    const float mul = expf(-db::kDecayCurve / n);
    float g = lD.relGain;
    for (uint16_t j = 0; j < I2S_BLOCK_SIZE; j++) {
        if (g <= 0.001f) {
            for (uint16_t k = j; k < I2S_BLOCK_SIZE; k++) out_[k] = 0.0f;
            lD.relActive = false;
            lD.relGain = 1.0f;
            if (b.active) {
                lD.beatStartFlag = false;
                lD.beatEndFlag = true;
                b.active = false;
                b.counter = 0.0f;
                io.midi.txTriggerNoteOff[i] = true;
            }
            return true;
        }
        out_[j] *= (g - 0.001f) * (1.0f / 0.999f);
        g *= mul;
    }
    lD.relGain = g;
    if (!b.active) lD.relActive = false;
    return true;
}

#endif  // DB1200_BUILD
