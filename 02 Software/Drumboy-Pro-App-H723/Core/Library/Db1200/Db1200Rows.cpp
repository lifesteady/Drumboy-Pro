// DB1200 build: the INST page's four rows (approved mock-ups rows-1 .. rows-4) and ENV's SUSTAIN /
// RELEASE. Compiles to nothing in the main firmware.
//
// On the INST page UP / DOWN pick the row (INST + the pad again steps on, round):
//   VOICE  knobs 5-8 LEVEL PITCH PLAY DECAY (the stock INST menu's; Db1200Inst.cpp draws its cards)
//   EDIT   knobs 1-4 START END SLIDE LOOP: the chop, by ear, over THE SLICE (Db1200Chop.cpp; ADD = one SP tick)
//          knobs 5-8 ATTACK DECAY SUSTAIN RELEASE: the envelope, in one window with a playhead
//   FEEL   knobs 5-8 TIMING CHANCE - -
// ADD + INST jumps to EDIT (and back to VOICE). On VOICE / FEEL knobs 1-4 are FOLDER SOUND CHANNEL SPEED.
// The knob boxes a row uses carry its name in orange. State: db::env (RAM_D2), no static locals.
#ifdef DB1200_BUILD

#include "Db1200Draw.h"

namespace db {
__attribute__((section(".RAM_D2"))) Env env;
}  // namespace db

using namespace db;

static_assert(sizeof(db::Voice) == 28, "SUSTAIN / RELEASE fill Voice's padding: BeatPlayData keeps its size (RAM_D1 is full)");

namespace {

constexpr int16_t kCardX0 = 232, kCardPitch = 151, kCardY = 224, kCardW = 143, kCardH = 172;

uint32_t soundSize(const Layer& L_, const SampleSector* lib_) {
    if (!L_.samplePlay || (L_.playSampleSector < 0) || (L_.playSampleSector >= kSampleSectorLibrarySize)) return 0;
    const SampleSector& s = lib_[L_.playSampleSector];
    return s.playMode ? s.size : 0;
}

void chopOf(const Layer& L_, uint32_t size_, uint32_t& a_, uint32_t& e_) {
    a_ = chopToSamples(L_.dbChopA, size_);
    e_ = (L_.dbChopB >= kChopFull) ? size_ : chopToSamples(L_.dbChopB, size_);
    if (e_ > size_) e_ = size_;
    if (a_ + 1 >= e_) { a_ = 0; e_ = size_; }
}

void secs3(char* o_, size_t n_, uint32_t samples_) {
    /// @brief "0.030S" (no float printf here).
    const uint32_t ms = (uint32_t)(((uint64_t)samples_ * 1000ull + 22050ull) / 44100ull);
    snprintf(o_, n_, "%lu.%03luS", (unsigned long)(ms / 1000), (unsigned long)(ms % 1000));
}

void msText(char* o_, size_t n_, float ms_) {
    /// @brief "2 MS" / "180 MS" / "1.2S".
    const uint32_t ms = (uint32_t)(ms_ + 0.5f);
    if (ms < 1000) snprintf(o_, n_, "%lu MS", (unsigned long)ms);
    else snprintf(o_, n_, "%lu.%luS", (unsigned long)(ms / 1000), (unsigned long)((ms % 1000) / 100));
}

void timingText(char* o_, size_t n_, uint8_t t_) {
    /// @brief TIMING n is 8 n samples late (stock: n / 100 x 800): "+4.4 MS".
    const uint32_t t10 = ((uint32_t)t_ * 8000u + 2205u) / 4410u;   // tenths of a ms
    snprintf(o_, n_, "+%lu.%lu MS", (unsigned long)(t10 / 10), (unsigned long)(t10 % 10));
}

void putKnob(Knob& k_, const char* label_, const char* value_) {
    snprintf(k_.label, sizeof(k_.label), "%s", label_);
    snprintf(k_.value, sizeof(k_.value), "%s", value_);
    k_.tag[0] = 0;
    k_.unit[0] = 0;
}

void centredIn(char* o_, size_t n_, const char* s_, uint8_t w_) {
    if (w_ >= n_) w_ = (uint8_t)(n_ - 1);
    size_t len = strlen(s_);
    if (len > w_) len = w_;
    memset(o_, ' ', w_);
    memcpy(o_ + (w_ - len) / 2, s_, len);
    o_[w_] = 0;
}

}  // namespace

// ---- SUSTAIN / RELEASE: state and files ----------------------------------------------------------

void Controller::db_envInit() {
    memset((void*)&env, 0, sizeof(env));
    for (uint8_t l = 0; l < kPads; l++) env.rel[l] = kRelOff;
    env.row = kRowVoice;
}

void Controller::db_envReset(uint8_t l_) {
    if (l_ >= kPads) return;
    env.sus[l_] = 0;
    env.rel[l_] = kRelOff;
}

void Controller::db_envEncode(uint8_t* d_) {
    /// @brief After the stock bytes are written: SUSTAIN / RELEASE into their spare bits.
    d_[extAddr(kExtVinyl + 10)] = kEnvFileMark;
    for (uint8_t l = 0; l < kPads; l++) {
        const uint8_t s = (env.sus[l] <= kSusMax) ? env.sus[l] : 0, r = (env.rel[l] <= kRelOff) ? env.rel[l] : kRelOff;
        d_[extAddr(kExtRevSend + l)] = (uint8_t)((d_[extAddr(kExtRevSend + l)] & 0xF0) | (s & 0x0F));
        d_[extAddr(kExtVoice + l)] = (uint8_t)((d_[extAddr(kExtVoice + l)] & 0x0F) | (r << 4));
        d_[extAddr(kExtSweep + l)] = (uint8_t)((d_[extAddr(kExtSweep + l)] & 0x7F) | ((s & 0x10) ? 0x80 : 0));
    }
}

void Controller::db_envDecode(const uint8_t* d_, bool ext_) {
    /// @brief A file being loaded: its SUSTAIN / RELEASE (files without them: none, the old one-shots).
    const bool has = ext_ && (d_[extAddr(kExtVinyl + 10)] == kEnvFileMark);
    for (uint8_t l = 0; l < kPads; l++) {
        if (!has) { env.sus[l] = 0; env.rel[l] = kRelOff; continue; }
        uint8_t s = (uint8_t)((d_[extAddr(kExtRevSend + l)] & 0x0F) | ((d_[extAddr(kExtSweep + l)] & 0x80) ? 0x10 : 0));
        env.sus[l] = (s <= kSusMax) ? s : 0;
        env.rel[l] = (uint8_t)(d_[extAddr(kExtVoice + l)] >> 4);
    }
}

uint8_t Controller::db_attack(uint8_t l_) const {
    /// @brief The ATTACK step nearest the drum's envelope attack (0-1000, squared to 0..1 s).
    const float f = (float)layerLibrary[l_].envAttack / (float)kEnvFull;
    const float ms = f * f * kEnvAttackMaxMs;
    if (ms < 0.5f) return 0;
    const float n = 1.0f + 29.0f * logf((ms < 1.0f) ? 1.0f : ms) / logf(1000.0f) + 0.5f;
    return (n >= (float)kAtkMax) ? kAtkMax : (uint8_t)n;
}

// ---- rows -----------------------------------------------------------------------------------------

void Controller::db_rowSet(uint8_t row_) {
    if (row_ >= kRowCount) return;
    if ((page == PAGE_SP) && (menu != LAYER_INST_0_MENU) && (selectedLayerNum >= 0) && (selectedLayerNum < kLayerLibrarySize)) {
        preMenu = menu;   // the rows sit on the INST menu's first page (VOICE is its knobs)
        menu = LAYER_INST_0_MENU;
        lcd_drawLayerInst0Menu(selectedLayerNum, false);
        encoder_update();
    }
    if (row_ == env.row) return;
    if (env.row == kRowEdit) {
        if (earLoop >= 0) ear_loop(false);   // leaving EDIT: the loop stops
        scr.clearMid = 1;                    // and its envelope window goes before the cards
    }
    env.row = row_;
    if (row_ == kRowEdit) earDrum = selectedLayerNum;
    scr.envKey = 0;
    scr.refill = 1;
    scr.sliceKey = 0;
    scr.sideKey = 0;
    for (uint8_t i = 0; i < 4; i++) scr.cardKey[i] = 0;
    page_markDirty(PAGE_SP);
}

void Controller::db_rowStep(int8_t dir_, bool wrap_) {
    int16_t n = (int16_t)env.row + dir_;
    if (wrap_) n = (int16_t)((n + kRowCount) % kRowCount);
    else if ((n < 0) || (n >= kRowCount)) return;
    db_rowSet((uint8_t)n);
}

void Controller::db_rowChop() {
    /// @brief ADD + INST: the EDIT row (chop by ear + envelope) on the pad's INST page; again: back to VOICE.
    if (page != PAGE_SP) {
        if ((env.row == kRowEdit) && (earLoop >= 0)) ear_loop(false);
        env.row = kRowVoice;
        spKnobsDrawn = false;
        page_open(PAGE_SP);
        if (page != PAGE_SP) return;
        db_rowSet(kRowEdit);
        return;
    }
    db_rowSet((env.row == kRowEdit) ? kRowVoice : kRowEdit);
}

void Controller::db_rowKnob(uint8_t k_, int8_t dir_) {
    /// @brief A knob (0-7) on EDIT (1-4 the chop, 5-8 the envelope) or FEEL (5-8).
    if ((selectedLayerNum < 0) || (selectedLayerNum >= kLayerLibrarySize) || alertFlag) return;
    const uint8_t l = (uint8_t)selectedLayerNum;
    Layer& L = layerLibrary[l];
    if (env.row == kRowEdit) {
        if (k_ < 4) {
            earDrum = (int8_t)l;
            ear_knob(k_, dir_);   // 1 START  2 END  3 SLIDE  4 LOOP (ADD: one SP tick)
        } else if (k_ == 4) {
            int16_t n = (int16_t)db_attack(l) + dir_;
            if (n < 0) n = 0;
            if (n > kAtkMax) n = kAtkMax;
            float v = 0.0f;
            if (n > 0) v = (float)kEnvFull * sqrtf(attackMs((uint8_t)n) / kEnvAttackMaxMs);
            uint16_t a = (uint16_t)(v + 0.5f);
            if (a > kEnvFull) a = kEnvFull;
            L.envAttack = a;
        } else if (k_ == 5) {
            db_decayStep(l, dir_);
        } else if (k_ == 6) {
            int16_t n = (int16_t)env.sus[l] + dir_;
            if (n < 0) n = 0;
            if (n > kSusMax) n = kSusMax;
            env.sus[l] = (uint8_t)n;
        } else {
            int16_t n = (int16_t)env.rel[l] + dir_;
            if (n < 0) n = 0;
            if (n > kRelOff) n = kRelOff;
            env.rel[l] = (uint8_t)n;
        }
    } else if (env.row == kRowFeel) {
        if (k_ == 4) {
            int16_t n = (int16_t)L.timing + dir_;
            if (n < kMinLayerTiming) n = kMinLayerTiming;
            if (n > kMaxLayerTiming) n = kMaxLayerTiming;
            layerInst_setTiming(l, (uint8_t)n);
        } else if (k_ == 5) {
            int16_t n = (int16_t)L.probability + dir_ * (keyboard.shiftKeyPress ? 1 : 5);
            if (n < kMinLayerProbability) n = kMinLayerProbability;
            if (n > kMaxLayerProbability) n = kMaxLayerProbability;
            layerInst_setProbability(l, (uint8_t)n);
        } else return;
    } else return;
    db_rowFillKnobs();
    page_markDirty(PAGE_SP);
}

void Controller::db_rowFillKnobs() {
    /// @brief The knob boxes EDIT / FEEL use (VOICE's are the stock menu's, caught as drawn).
    if ((page != PAGE_SP) || (env.row == kRowVoice) || (selectedLayerNum < 0) || (selectedLayerNum >= kLayerLibrarySize)) return;
    const uint8_t l = (uint8_t)selectedLayerNum;
    const Layer& L = layerLibrary[l];
    Knob* k = scr.knob;
    char v[12];
    if (env.row == kRowEdit) {
        const uint32_t size = soundSize(L, sampleSectorLibrary);
        if (size < 4) {
            putKnob(k[0], "START", "-"); putKnob(k[1], "END", "-"); putKnob(k[2], "SLIDE", "-");
        } else {
            uint32_t a, e;
            chopOf(L, size, a, e);
            secs3(v, sizeof(v), a); putKnob(k[0], "START", v);
            secs3(v, sizeof(v), e); putKnob(k[1], "END", v);
            secs3(v, sizeof(v), e - a); putKnob(k[2], "SLIDE", v);
        }
        putKnob(k[3], "LOOP", (earLoop == (int8_t)l) ? "ON" : "OFF");
        msText(v, sizeof(v), attackMs(db_attack(l))); putKnob(k[4], "ATTACK", v);
        const uint8_t d = db_decay(l);
        if (d >= kDecayMax) snprintf(v, sizeof(v), "FULL"); else msText(v, sizeof(v), decayMs(d));
        putKnob(k[5], "DECAY", v);
        snprintf(v, sizeof(v), "%u%%", (unsigned)(env.sus[l] * 5)); putKnob(k[6], "SUSTAIN", v);
        if (env.rel[l] >= kRelOff) snprintf(v, sizeof(v), "OFF"); else msText(v, sizeof(v), releaseMs(env.rel[l]));
        putKnob(k[7], "RELEASE", v);
        return;
    }
    timingText(v, sizeof(v), L.timing); putKnob(k[4], "TIMING", v);
    snprintf(v, sizeof(v), "%u%%", (unsigned)L.probability); putKnob(k[5], "CHANCE", v);
    putKnob(k[6], "FREE", "--");
    putKnob(k[7], "FREE", "--");
}

// ---- the cards on FEEL (EDIT has the envelope window instead) -----------------------------------------

void Controller::db_drawRowCard(uint8_t i_, bool full_) {
    if (env.row == kRowEdit) { if (i_ == 0) db_drawEnvWindow(full_); return; }
    const uint8_t l = (uint8_t)selectedLayerNum;
    const Layer& L = layerLibrary[l];
    uint32_t key = fnv(fnv(fnv(fnv(kFnv0, 0x200u + i_), l), L.timing), L.probability);
    if (!full_ && (key == scr.cardKey[i_])) return;
    const bool whole = full_ || (scr.cardKey[i_] == 0);
    scr.cardKey[i_] = key;

    const int16_t x = kCardX0 + i_ * kCardPitch, y = kCardY, cx = x + kCardW / 2;
    const RGB16Color col = kKnobColor[i_];
    const bool free = (i_ >= 2);
    const RGB16Color bg = free ? rgb(26, 27, 25) : mix(kPanel, col, 0.12f);
    static constexpr const char* kTitle[4] = {"5 TIMING", "6 CHANCE", "7  FREE", "8  FREE"};
    if (whole) {
        fillRRect(lcd, x, y, kCardW, kCardH, 8, bg);
        if (free) {
            text(lcd, kTitle[i_], cx, y + 7, FONT_07x09, kLine, bg, CENTER);
            text(lcd, "NOT USED YET", cx, y + 76, FONT_07x09, kLine, bg, CENTER);
            text(lcd, "IDEAS WELCOME", cx, y + 92, FONT_07x09, kLine, bg, CENTER);
            return;
        }
        lcd.setForeColor(col);
        lcd.fillRect(x + 10, y + 11, 18, 4);
        text(lcd, kTitle[i_], x + 34, y + 7, FONT_07x09, kLabel, bg);
    } else {
        if (free) return;
        lcd.setForeColor(bg);
        lcd.fillRect(x + 6, y + 28, kCardW - 12, kCardH - 34);
    }
    char t[24], c[24];
    if (i_ == 0) {
        const uint32_t t10 = ((uint32_t)L.timing * 8000u + 2205u) / 4410u;
        snprintf(t, sizeof(t), "+%lu.%lu", (unsigned long)(t10 / 10), (unsigned long)(t10 % 10));
    } else snprintf(t, sizeof(t), "%u%%", (unsigned)L.probability);
    centredIn(c, sizeof(c), t, 7);
    dots(lcd, c, cx, y + 36, 3, 2, kText, bg, 1);
    const char* sub;
    if (i_ == 0) {   // the grid, and the hits pushed late
        const int16_t off = (int16_t)((L.timing * 10 + 50) / 100);
        for (uint8_t k = 0; k < 5; k++) {
            const int16_t gx = x + 16 + k * 24;
            lcd.setForeColor(kLine);
            lcd.fillRect(gx, y + 76, 2, 40);
            lcd.setForeColor(col);
            lcd.fillRect(gx + 2 + off, y + 82, 6, 28);
        }
        text(lcd, "GRID", x + 16, y + 120, FONT_05x07, kDim, bg);
        sub = "MS LATE, EVERY HIT";
    } else {   // eight hits, as many lit as it plays
        const uint8_t lit = (uint8_t)((L.probability * 8u + 50u) / 100u);
        for (uint8_t k = 0; k < 8; k++) {
            lcd.setForeColor((k < lit) ? col : kLine);
            lcd.fillCircle(x + 19 + k * 15, y + 96, 5);
        }
        sub = "HOW OFTEN IT PLAYS";
    }
    text(lcd, sub, cx, y + 150, FONT_05x07, kDim, bg, CENTER);
}

// ---- ENV: one window, the envelope as it is set and where the sound is in it now ------------------

namespace {

constexpr int16_t kEnvX = 232, kEnvY = kMidY + 120, kEnvW = 596, kEnvH = 172;
constexpr int16_t kGlassEX = kEnvX + 8, kGlassEY = kEnvY + 22, kGlassEW = kEnvW - 16, kGlassEH = kEnvH - 30;
constexpr int16_t kCurveX = kGlassEX + 16, kCols = (kGlassEW - 32) / 4, kCurveW = kCols * 4;   // a dot column every 4 px
constexpr int16_t kColY = kEnvY + 44, kColH = 90;                     // the columns (and the playhead)
constexpr int16_t kRowDy = 6;                                          // the top dot (level 100%) below kColY
constexpr uint8_t kRows = 20;                                          // dots high: 100% .. 0
constexpr RGB16Color kUnder = rgb(83, 102, 36);                        // under the line, already played (glass + 55% ink)
struct Shape {
    int16_t w[4];                                             // ATTACK, DECAY, SUSTAIN (held), RELEASE: columns
    float s;                                                  // the level it holds at, 0..1
    bool decFull, relOff;
};

Shape shapeOf(uint8_t atk_, uint8_t dec_, uint8_t sus_, uint8_t rel_) {
    /// @brief The parts' widths from their real times (square root: a 2 ms attack still shows).
    Shape h{};
    h.decFull = (dec_ >= kDecayMax);
    h.relOff = (rel_ >= kRelOff);
    h.s = h.decFull ? 1.0f : (float)sus_ * (1.0f / (float)kSusMax);
    float w[4];
    w[0] = 6.0f + 4.0f * sqrtf(attackMs(atk_));
    w[1] = h.decFull ? 40.0f : (10.0f + 4.0f * sqrtf(decayMs(dec_)));
    w[2] = 110.0f;
    w[3] = h.relOff ? 90.0f : (10.0f + 4.0f * sqrtf(releaseMs(rel_)));
    const float sum = w[0] + w[1] + w[2] + w[3];
    const float k = (sum > (float)kCurveW) ? ((float)kCurveW / sum) : 1.0f;
    for (uint8_t i = 0; i < 4; i++) h.w[i] = (int16_t)(w[i] * k + 0.5f) ? (int16_t)(w[i] * k + 0.5f) : 1;
    return h;
}

float curveAt(const Shape& h_, int16_t px_, uint8_t& part_) {
    /// @brief The shape's height (0..1) at column px_, and which part it is in (4: past the end).
    const float sy = h_.s;
    int16_t p = px_;
    if (p < h_.w[0]) { part_ = 0; return (float)p / (float)h_.w[0]; }
    p -= h_.w[0];
    if (p < h_.w[1]) { part_ = 1; return h_.decFull ? 1.0f : (sy + (1.0f - sy) * expf(-4.0f * (float)p / (float)h_.w[1])); }
    p -= h_.w[1];
    if (p < h_.w[2]) { part_ = 2; return sy; }
    p -= h_.w[2];
    if (p < h_.w[3]) { part_ = 3; return h_.relOff ? sy : sy * expf(-4.0f * (float)p / (float)h_.w[3]); }
    part_ = 4;
    return 0.0f;
}

uint8_t curveRow(float v_) {
    int16_t r = (int16_t)((1.0f - v_) * (float)(kRows - 1) + 0.5f);
    return (uint8_t)((r < 0) ? 0 : ((r >= kRows) ? (kRows - 1) : r));
}
int16_t rowY(uint8_t r_) { return kColY + kRowDy + 4 * r_ + 1; }

void envColumn(Lcd& l_, const Shape& h_, int16_t c_, bool played_, bool head_) {
    /// @brief One dot column, drawn whole: the line 2 dots thick in ink, under it played / not yet.
    const int16_t x = kCurveX + c_ * 4;
    if (head_) {
        l_.setForeColor(kHot);
        l_.fillRect(x, kColY, 3, kColH);
        l_.setForeColor(kGlass);
        l_.fillRect(x + 3, kColY, 1, kColH);
        return;
    }
    uint8_t part;
    const float v = curveAt(h_, (int16_t)(c_ * 4 + 1), part);
    const uint8_t cr = (part < 4) ? curveRow(v) : (kRows - 1);
    RGB16Color dot[kRows];
    for (uint8_t r = 0; r < kRows; r++) {
        if (part >= 4) dot[r] = (r == cr) ? kGhost : kGlass;
        else if ((r == cr) || (r == cr + 1)) dot[r] = kInk;
        else if (r > cr) dot[r] = played_ ? kUnder : kGhost;
        else dot[r] = kGlass;
    }
    dotColumn(l_, x, kColY, kColH, kGlass, dot, kRows, kRowDy);
}

}  // namespace

void Controller::db_drawEnvWindow(bool full_) {
    const uint8_t l = (uint8_t)selectedLayerNum;
    const uint8_t atk = db_attack(l), dec = db_decay(l), sus = env.sus[l], rel = env.rel[l];
    const Shape h = shapeOf(atk, dec, sus, rel);
    const int16_t total = h.w[0] + h.w[1] + h.w[2] + h.w[3];
    const int16_t start[4] = {0, h.w[0], (int16_t)(h.w[0] + h.w[1]), (int16_t)(h.w[0] + h.w[1] + h.w[2])};

    // where the pad's sound is in it now: column, part and level (part 0xFF: not playing)
    uint8_t part = 0xFF;
    float level = 0.0f;
    int16_t ph = -1;
    {
        const LayerPlayData& lD = layerPlayData[l];
        const BeatPlayData& b = lD.activeBeatPlayData;
        if (b.active && (b.bankTag == layerLive[l]) && (b.ramAddress != RAM_PREVIEW_ADDRESS)) {
            const float sEff = h.s;
            float f = 0.0f;
            if (b.db.envRel && lD.relActive) {
                const float g = (lD.relGain > 0.001f) ? lD.relGain : 0.001f;
                f = logf(g) * (1.0f / -6.9078f);
                part = 3;
                level = sEff * (g - 0.001f) * (1.0f / 0.999f);
            } else if (b.envActive && (b.envPos < b.envAttack)) {
                f = (float)b.envPos / (float)b.envAttack;
                part = 0;
                level = f;
            } else if (b.envActive && (b.envHold != 0xFFFFFFFFu) && (b.envPos < b.envAttack + b.envHold + b.envDecay)) {
                const uint32_t q = b.envPos - b.envAttack;
                f = (q > b.envHold) ? (float)(q - b.envHold) / (float)b.envDecay : 0.0f;
                part = 1;
                level = sEff + (1.0f - sEff) * expf(-kDecayCurve * f);
            } else {
                const float span = b.counterEnd - b.counterStart;
                const float c = (b.directionMode == 1) ? (b.counterEnd - b.counter) : (b.counter - b.counterStart);
                f = (span > 1.0f) ? (c / span) : 0.0f;
                part = 2;
                level = sEff;
            }
            if (f < 0.0f) f = 0.0f;
            if (f > 1.0f) f = 1.0f;
            ph = (int16_t)(start[part] + f * (float)(h.w[part] - 1));
            if (ph >= total) ph = total - 1;
        }
    }

    // numbered badges in the knobs' colours where each knob's part is: 5 the peak, 6 the decay's end,
    // 7 the sustain, 8 where the release starts
    auto badges = [&]() {
        const uint8_t sr = curveRow(h.s);
        for (uint8_t k = 0; k < 4; k++) {
            const int16_t jx = (k == 0) ? start[1] : ((k == 1) ? start[2] : ((k == 2) ? (int16_t)(start[2] + h.w[2] / 2) : start[3]));
            int16_t cx = kCurveX + jx + ((k == 0) ? 16 : 0);
            int16_t cy = (k == 0) ? rowY(0) : (int16_t)(rowY(sr) - 14);
            if (cx < kCurveX + 9) cx = kCurveX + 9;
            if (cx > kCurveX + kCurveW - 10) cx = kCurveX + kCurveW - 10;
            if (cy < kColY + 9) cy = kColY + 9;
            if (cy > kColY + kColH - 10) cy = kColY + kColH - 10;
            const char num[2] = {(char)('5' + k), 0};
            lcd.setForeColor(kKnobColor[k]);
            lcd.fillCircle(cx, cy, 8);
            text(lcd, num, cx + 1, cy - 4, FONT_07x09, kEye, kKnobColor[k], CENTER);
        }
    };
    const int16_t phc = (ph >= 0) ? (int16_t)(ph / 4) : -1;   // the playhead's dot column
    const uint32_t key = fnv(fnv(fnv(fnv(fnv(kFnv0, l + 1), atk), dec), sus), rel);
    const bool whole = full_ || (scr.envKey == 0);
    if (whole || (key != scr.envKey)) {
        if (whole) {
            fillRRect(lcd, kEnvX, kEnvY, kEnvW, kEnvH, 8, kPanel);
            text(lcd, "ENVELOPE", kEnvX + 12, kEnvY + 7, FONT_07x09, kLabel, kPanel);
            text(lcd, "KNOBS 5-8", kEnvX + kEnvW - 12, kEnvY + 7, FONT_07x09, kHot, kPanel, RIGHT);
            fillRRect(lcd, kGlassEX, kGlassEY, kGlassEW, kGlassEH, 4, kGlass);
        }
        scr.envKey = key;
        for (int16_t c = 0; c < kCols; c++) envColumn(lcd, h, c, (phc >= 0) && (c <= phc), c == phc);
        badges();
        // the four values along the bottom, as dots
        char v[4][12], t[64], c[48];
        for (uint8_t k = 0; k < 4; k++) {
            if (k == 0) msText(v[k], sizeof(v[k]), attackMs(atk));
            else if (k == 1) { if (dec >= kDecayMax) snprintf(v[k], sizeof(v[k]), "FULL"); else msText(v[k], sizeof(v[k]), decayMs(dec)); }
            else if (k == 2) snprintf(v[k], sizeof(v[k]), "%u%%", (unsigned)(sus * 5));
            else { if (rel >= kRelOff) snprintf(v[k], sizeof(v[k]), "OFF"); else msText(v[k], sizeof(v[k]), releaseMs(rel)); }
            char* o = v[k];   // "2 MS" -> "2MS"
            for (const char* q = v[k]; *q; q++) if (*q != ' ') *o++ = *q;
            *o = 0;
        }
        snprintf(t, sizeof(t), "A %s  D %s  S %s  R %s", v[0], v[1], v[2], v[3]);
        centredIn(c, sizeof(c), t, 42);
        dots(lcd, c, kGlassEX + kGlassEW / 2, kEnvY + kEnvH - 30, 2, 2, kInk, kGlass, 1);
        scr.envReadKey = 0;
        scr.envPh = phc;
    } else if (phc != scr.envPh) {
        // only the playhead moved: from where it was (or the start, for a new hit / when it stops) to where it is
        const int16_t old = scr.envPh;
        scr.envPh = phc;
        const int16_t lo = ((old >= 0) && (phc >= old)) ? old : 0;
        int16_t hi = ((old > phc) ? old : phc);
        if (hi >= kCols) hi = kCols - 1;
        for (int16_t c = lo; c <= hi; c++) envColumn(lcd, h, c, (phc >= 0) && (c <= phc), c == phc);
        badges();
    }

    // the readout (top right of the glass): which part it is in, and how loud
    static constexpr const char* kStage[4] = {"ATK", "DEC", "SUS", "REL"};
    const uint8_t st = (part < 4) ? part : 4;
    const uint8_t pct = (uint8_t)((level <= 0.0f) ? 0 : ((level >= 1.0f) ? 100 : (level * 100.0f + 0.5f)));
    const uint32_t rk = fnv(fnv(kFnv0, st + 1), pct);
    if (rk != scr.envReadKey) {
        scr.envReadKey = rk;
        char t[16];
        if (st < 4) snprintf(t, sizeof(t), "%s %3u%%", kStage[st], (unsigned)pct); else snprintf(t, sizeof(t), "%8s", "");
        dots(lcd, t, kGlassEX + kGlassEW - 12, kEnvY + 28, 2, 2, kInk, kGlass, 2);
    }
}

#endif  // DB1200_BUILD
