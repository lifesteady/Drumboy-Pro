// DB1200 build: the INST page's four rows (approved mock-ups rows-1 .. rows-4) and ENV's SUSTAIN /
// RELEASE. Compiles to nothing in the main firmware.
//
// On the INST page UP / DOWN pick what knobs 5-8 do (INST + the pad again steps on, round):
//   VOICE  LEVEL  PITCH  PLAY  DECAY        the stock INST menu's knobs (Db1200Inst.cpp draws its cards)
//   SLICE  START  END    SLIDE LOOP         the chop, by ear (Db1200Chop.cpp moves it): ADD = one SP tick
//   ENV    ATTACK DECAY  SUSTAIN RELEASE    the drum's envelope; DECAY is VOICE's DECAY
//   FEEL   TIMING CHANCE  -     -           how late it plays, how often
// ADD + INST jumps to SLICE (and back to VOICE). Knobs 1-4 stay FOLDER / SOUND / CHANNEL / SPEED.
// THE SLICE window, the pad and the chips stay put on every row; only the four cards and knobs 5-8
// change. Their boxes carry the row's name in orange. State: db::env (RAM_D2), no static locals.
#ifdef DB1200_BUILD

#include "Db1200Draw.h"

namespace db {
__attribute__((section(".RAM_D2"))) Env env;
}  // namespace db

using namespace db;

static_assert(sizeof(db::Voice) == 28, "SUSTAIN / RELEASE fill Voice's padding: BeatPlayData keeps its size (RAM_D1 is full)");

namespace {

constexpr int16_t kCardX0 = 232, kCardPitch = 151, kCardY = 224, kCardW = 143, kCardH = 172;
const char* const kRowName[kRowCount] = {"VOICE", "SLICE", "ENV", "FEEL"};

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

void arrowPair(Lcd& l_, int16_t cx_, int16_t y_, RGB16Color c_, int16_t gap_) {
    /// @brief  < >  under a strip: this edge moves.
    l_.setForeColor(c_);
    l_.fillTriangle(cx_ - gap_, y_ + 4, cx_ - gap_ + 6, y_, cx_ - gap_ + 6, y_ + 8);
    l_.fillTriangle(cx_ + gap_, y_ + 4, cx_ + gap_ - 6, y_, cx_ + gap_ - 6, y_ + 8);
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
    if ((env.row == kRowSlice) && (earLoop >= 0)) ear_loop(false);   // leaving SLICE: the loop stops
    env.row = row_;
    if (row_ == kRowSlice) earDrum = selectedLayerNum;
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
    /// @brief ADD + INST: the SLICE row (chop by ear) on the pad's INST page; again: back to VOICE.
    if (page != PAGE_SP) {
        if ((env.row == kRowSlice) && (earLoop >= 0)) ear_loop(false);
        env.row = kRowVoice;
        spKnobsDrawn = false;
        page_open(PAGE_SP);
        if (page != PAGE_SP) return;
        db_rowSet(kRowSlice);
        return;
    }
    db_rowSet((env.row == kRowSlice) ? kRowVoice : kRowSlice);
}

void Controller::db_rowKnob(uint8_t k_, int8_t dir_) {
    /// @brief Knobs 5-8 (k_ 0-3) on SLICE / ENV / FEEL.
    if ((selectedLayerNum < 0) || (selectedLayerNum >= kLayerLibrarySize) || alertFlag) return;
    const uint8_t l = (uint8_t)selectedLayerNum;
    Layer& L = layerLibrary[l];
    switch (env.row) {
        case kRowSlice:
            earDrum = (int8_t)l;
            ear_knob(k_, dir_);   // 0 START  1 END  2 SLIDE  3 LOOP (ADD: one SP tick)
            break;
        case kRowEnv:
            if (k_ == 0) {
                int16_t n = (int16_t)db_attack(l) + dir_;
                if (n < 0) n = 0;
                if (n > kAtkMax) n = kAtkMax;
                float v = 0.0f;
                if (n > 0) v = (float)kEnvFull * sqrtf(attackMs((uint8_t)n) / kEnvAttackMaxMs);
                uint16_t a = (uint16_t)(v + 0.5f);
                if (a > kEnvFull) a = kEnvFull;
                L.envAttack = a;
            } else if (k_ == 1) {
                db_decayStep(l, dir_);
            } else if (k_ == 2) {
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
            break;
        case kRowFeel:
            if (k_ == 0) {
                int16_t n = (int16_t)L.timing + dir_;
                if (n < kMinLayerTiming) n = kMinLayerTiming;
                if (n > kMaxLayerTiming) n = kMaxLayerTiming;
                layerInst_setTiming(l, (uint8_t)n);
            } else if (k_ == 1) {
                int16_t n = (int16_t)L.probability + dir_ * (keyboard.shiftKeyPress ? 1 : 5);
                if (n < kMinLayerProbability) n = kMinLayerProbability;
                if (n > kMaxLayerProbability) n = kMaxLayerProbability;
                layerInst_setProbability(l, (uint8_t)n);
            }
            break;
        default:
            return;
    }
    db_rowFillKnobs();
    page_markDirty(PAGE_SP);
}

void Controller::db_rowFillKnobs() {
    /// @brief Knob boxes 5-8 on SLICE / ENV / FEEL (VOICE's are the stock menu's, caught as drawn).
    if ((page != PAGE_SP) || (env.row == kRowVoice) || (selectedLayerNum < 0) || (selectedLayerNum >= kLayerLibrarySize)) return;
    const uint8_t l = (uint8_t)selectedLayerNum;
    const Layer& L = layerLibrary[l];
    Knob* k = &scr.knob[4];
    char v[12];
    switch (env.row) {
        case kRowSlice: {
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
            break;
        }
        case kRowEnv: {
            msText(v, sizeof(v), attackMs(db_attack(l))); putKnob(k[0], "ATTACK", v);
            const uint8_t d = db_decay(l);
            if (d >= kDecayMax) snprintf(v, sizeof(v), "FULL"); else msText(v, sizeof(v), decayMs(d));
            putKnob(k[1], "DECAY", v);
            snprintf(v, sizeof(v), "%u%%", (unsigned)(env.sus[l] * 5)); putKnob(k[2], "SUSTAIN", v);
            if (env.rel[l] >= kRelOff) snprintf(v, sizeof(v), "OFF"); else msText(v, sizeof(v), releaseMs(env.rel[l]));
            putKnob(k[3], "RELEASE", v);
            break;
        }
        default: {
            timingText(v, sizeof(v), L.timing); putKnob(k[0], "TIMING", v);
            snprintf(v, sizeof(v), "%u%%", (unsigned)L.probability); putKnob(k[1], "CHANCE", v);
            putKnob(k[2], "FREE", "--");
            putKnob(k[3], "FREE", "--");
            break;
        }
    }
}

// ---- the cards on SLICE / ENV / FEEL ---------------------------------------------------------------

void Controller::db_drawRowCard(uint8_t i_, bool full_) {
    const uint8_t l = (uint8_t)selectedLayerNum;
    const Layer& L = layerLibrary[l];
    const uint8_t row = env.row;
    const uint32_t size = soundSize(L, sampleSectorLibrary);
    uint32_t a = 0, e = 0;
    if (size >= 4) chopOf(L, size, a, e);
    const uint8_t atk = db_attack(l), dec = db_decay(l), sus = env.sus[l], rel = env.rel[l];
    const bool looping = (earLoop == (int8_t)l);

    uint32_t key = fnv(fnv(kFnv0, 0x100u + row * 8u + i_), l);
    if (row == kRowSlice) key = fnv(fnv(fnv(fnv(key, size), a), e), looping);
    else if (row == kRowEnv) key = fnv(fnv(fnv(fnv(key, atk), dec), sus), rel);
    else key = fnv(fnv(key, L.timing), L.probability);
    if (!full_ && (key == scr.cardKey[i_])) return;
    const bool whole = full_ || (scr.cardKey[i_] == 0);
    scr.cardKey[i_] = key;

    const int16_t x = kCardX0 + i_ * kCardPitch, y = kCardY, cx = x + kCardW / 2;
    const RGB16Color col = kKnobColor[i_];
    const bool free = (row == kRowFeel) && (i_ >= 2);
    const RGB16Color bg = free ? rgb(26, 27, 25) : mix(kPanel, col, 0.12f);
    static constexpr const char* kTitle[3][4] = {
        {"5 START", "6 END", "7 SLIDE", "8 LOOP"},
        {"5 ATTACK", "6 DECAY", "7 SUSTAIN", "8 RELEASE"},
        {"5 TIMING", "6 CHANCE", "7  FREE", "8  FREE"}};
    if (whole) {
        fillRRect(lcd, x, y, kCardW, kCardH, 8, bg);
        if (free) {
            text(lcd, kTitle[2][i_], cx, y + 7, FONT_07x09, kLine, bg, CENTER);
            text(lcd, "NOT USED YET", cx, y + 76, FONT_07x09, kLine, bg, CENTER);
            text(lcd, "IDEAS WELCOME", cx, y + 92, FONT_07x09, kLine, bg, CENTER);
            return;
        }
        lcd.setForeColor(col);
        lcd.fillRect(x + 10, y + 11, 18, 4);
        text(lcd, kTitle[row - 1][i_], x + 34, y + 7, FONT_07x09, kLabel, bg);
    } else {
        if (free) return;
        lcd.setForeColor(bg);
        lcd.fillRect(x + 6, y + 28, kCardW - 12, kCardH - 34);
    }

    char t[24], c[24];
    const char* sub = "";
    // the big value
    switch (row) {
        case kRowSlice:
            if (i_ == 3) snprintf(t, sizeof(t), "%s", looping ? "ON" : "OFF");
            else if (size < 4) snprintf(t, sizeof(t), "-");
            else secs3(t, sizeof(t), (i_ == 0) ? a : ((i_ == 1) ? e : (e - a)));
            break;
        case kRowEnv:
            if (i_ == 0) msText(t, sizeof(t), attackMs(atk));
            else if (i_ == 1) { if (dec >= kDecayMax) snprintf(t, sizeof(t), "FULL"); else msText(t, sizeof(t), decayMs(dec)); }
            else if (i_ == 2) snprintf(t, sizeof(t), "%u%%", (unsigned)(sus * 5));
            else { if (rel >= kRelOff) snprintf(t, sizeof(t), "OFF"); else msText(t, sizeof(t), releaseMs(rel)); }
            break;
        default:
            if (i_ == 0) {
                const uint32_t t10 = ((uint32_t)L.timing * 8000u + 2205u) / 4410u;
                snprintf(t, sizeof(t), "+%lu.%lu", (unsigned long)(t10 / 10), (unsigned long)(t10 % 10));
            } else snprintf(t, sizeof(t), "%u%%", (unsigned)L.probability);
            break;
    }
    if (!((row == kRowSlice) && (i_ == 3))) {
        centredIn(c, sizeof(c), t, 7);
        dots(lcd, c, cx, y + 36, 3, 2, kText, bg, 1);
    }

    // the picture
    const RGB16Color dark = rgb(18, 19, 17);
    if (row == kRowSlice) {
        if (i_ < 3) {
            const int16_t bx = x + 14, bw = 115, by = y + 78;
            const int16_t pa = size ? (int16_t)(((uint64_t)a * bw) / size) : 0;
            int16_t pe = size ? (int16_t)(((uint64_t)e * bw) / size) : bw;
            if (pe <= pa) pe = pa + 1;
            for (int16_t k = 0; k < bw; k += 3) {
                lcd.setForeColor(((k >= pa) && (k < pe)) ? kText : kLine);
                lcd.fillRect(bx + k, by, 2, 12);
            }
            lcd.setForeColor(col);
            if (i_ != 1) lcd.fillRect(bx + pa - 1, by - 6, 3, 24);
            if (i_ != 0) lcd.fillRect(bx + pe - 1, by - 6, 3, 24);
            if (i_ == 0) arrowPair(lcd, bx + pa, by + 24, col, 9);
            else if (i_ == 1) arrowPair(lcd, bx + pe, by + 24, col, 9);
            else arrowPair(lcd, bx + (pa + pe) / 2, by + 24, col, 16);
            sub = (i_ == 0) ? "WHERE IT CUTS IN" : ((i_ == 1) ? "WHERE IT CUTS OUT" : "MOVES BOTH, SAME LENGTH");
        } else {
            for (uint8_t r = 0; r < 2; r++) {   // two reels and the tape between them
                const int16_t rx = x + 42 + r * 59, ry = y + 76;
                lcd.setForeColor(rgb(40, 38, 34));
                lcd.fillCircle(rx, ry, 28);
                lcd.setForeColor(dark);
                lcd.fillCircle(rx, ry, 24);
                lcd.setForeColor(looping ? rgb(200, 196, 184) : rgb(110, 108, 100));
                lcd.fillCircle(rx, ry, 12);
                lcd.setForeColor(dark);
                lcd.fillCircle(rx, ry, 3);
            }
            lcd.setForeColor(rgb(120, 90, 60));
            lcd.fillRect(x + 42, y + 46, 59, 3);
            lcd.fillRect(x + 42, y + 103, 59, 3);
            dots(lcd, looping ? " ON" : "OFF", cx, y + 114, 3, 2, looping ? kGood : kDim, bg, 1);
            sub = "PLAYS OVER AND OVER";
        }
    } else if (row == kRowEnv) {
        // the whole envelope (a sketch), this card's part lit
        const int16_t bx = x + 12, by = y + 64, bw = 119, bh = 64;
        fillRRect(lcd, bx, by, bw, bh, 4, dark);
        const int16_t yb = by + bh - 8, yt = by + 8;
        const float s = (dec >= kDecayMax) ? 1.0f : (float)sus * (1.0f / (float)kSusMax);
        const int16_t sy = (int16_t)((float)yb - (float)(yb - yt) * s);
        const int16_t wa = 10, wd = 26, wh = 40, wr = 36;
        for (int16_t px = 0; px < wa + wd + wh + wr; px++) {
            uint8_t part;
            float yy;
            if (px < wa) { part = 0; yy = (float)yb - (float)(yb - yt) * (float)px / (float)wa; }
            else if (px < wa + wd) { part = 1; yy = (float)sy + (float)(yt - sy) * expf(-4.0f * (float)(px - wa) / (float)wd); }
            else if (px < wa + wd + wh) { part = 2; yy = (float)sy; }
            else { part = 3; yy = (float)yb - (float)(yb - sy) * expf(-4.0f * (float)(px - wa - wd - wh) / (float)wr); }
            if ((rel >= kRelOff) && (part == 3)) yy = (float)sy;   // OFF: it plays on at SUSTAIN
            const int16_t iy = (int16_t)yy;
            const bool lit = (part == i_);
            if (lit && (yb - iy > 3)) { lcd.setForeColor(mix(dark, col, 0.25f)); lcd.fillRect(bx + 4 + px, iy + 2, 1, yb - iy - 2); }
            lcd.setForeColor(lit ? col : kLine);
            lcd.fillRect(bx + 4 + px, iy - 1, 1, 3);
        }
        static constexpr const char* kSub[4] = {"HOW FAST IT HITS", "FALL TO SUSTAIN", "WHILE PAD IS HELD", "TAIL AFTER LET GO"};
        sub = kSub[i_];
    } else {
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
    }
    text(lcd, sub, cx, y + 150, FONT_05x07, kDim, bg, CENTER);
}

#endif  // DB1200_BUILD
