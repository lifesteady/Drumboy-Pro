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
    if (env.row == kRowEnv) scr.clearMid = 1;                        // leaving the ENV window: the cards go on black
    env.row = row_;
    scr.envKey = 0;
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
    if (env.row == kRowEnv) { if (i_ == 0) db_drawEnvWindow(full_); return; }   // ENV: one window, not four cards
    const uint8_t l = (uint8_t)selectedLayerNum;
    const Layer& L = layerLibrary[l];
    const uint8_t row = env.row;
    const uint32_t size = soundSize(L, sampleSectorLibrary);
    uint32_t a = 0, e = 0;
    if (size >= 4) chopOf(L, size, a, e);
    const bool looping = (earLoop == (int8_t)l);

    uint32_t key = fnv(fnv(kFnv0, 0x100u + row * 8u + i_), l);
    if (row == kRowSlice) key = fnv(fnv(fnv(fnv(key, size), a), e), looping);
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

// ---- ENV: one window, the envelope as it is set and where the sound is in it now ------------------

namespace {

constexpr int16_t kEnvX = 232, kEnvY = kMidY + 120, kEnvW = 596, kEnvH = 172;
constexpr int16_t kGraphX = kEnvX + 10, kGraphY = kEnvY + 24, kGraphW = kEnvW - 20, kGraphH = 96;
constexpr int16_t kCurveX = kGraphX + 14, kCurveW = kGraphW - 28;         // the shape's columns
constexpr int16_t kCurveBot = kGraphY + kGraphH - 10, kCurveTop = kGraphY + 10;
constexpr RGB16Color kDark = rgb(18, 19, 17), kGrid = rgb(32, 34, 30);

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

int16_t curveY(float v_) { return (int16_t)((float)kCurveBot - (float)(kCurveBot - kCurveTop) * v_); }

void envColumn(Lcd& l_, const Shape& h_, int16_t px_, bool played_, bool head_) {
    /// @brief One column of the graph, drawn whole (background, grid, the fill, the line, the playhead).
    const int16_t x = kCurveX + px_;
    l_.setForeColor(kDark);
    l_.fillRect(x, kGraphY + 4, 1, kGraphH - 8);
    l_.setForeColor(kGrid);
    if (((px_ + 14) % 48) == 0) l_.fillRect(x, kGraphY + 4, 1, kGraphH - 8);
    for (uint8_t k = 1; k < 4; k++) l_.fillRect(x, kGraphY + k * kGraphH / 4, 1, 1);
    uint8_t part;
    const float v = curveAt(h_, px_, part);
    if (part < 4) {
        const RGB16Color c = kKnobColor[part];
        const int16_t y = curveY(v);
        if (kCurveBot - y > 2) { l_.setForeColor(mix(kDark, c, played_ ? 0.40f : 0.16f)); l_.fillRect(x, y + 2, 1, kCurveBot - y - 2); }
        l_.setForeColor(c);
        l_.fillRect(x, y - 1, 1, 3);
    }
    if (head_) { l_.setForeColor(kHot); l_.fillRect(x, kCurveTop - 4, 2, kCurveBot - kCurveTop + 8); }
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

    auto joints = [&]() {   // a dot in each knob's colour where its part starts / sits
        for (uint8_t k = 0; k < 4; k++) {
            const int16_t jx = (k == 0) ? start[1] : ((k == 1) ? start[2] : ((k == 2) ? (int16_t)(start[2] + h.w[2] / 2) : start[3]));
            uint8_t pp;
            const float v = (k == 0) ? 1.0f : curveAt(h, (int16_t)((k == 2) ? jx : (jx - 1)), pp);
            const int16_t cx = kCurveX + jx, cy = curveY(v);
            lcd.setForeColor(kKnobColor[k]);
            lcd.fillCircle(cx, cy, 6);
            lcd.setForeColor(kDark);
            lcd.fillCircle(cx, cy, 2);
        }
    };
    const uint32_t key = fnv(fnv(fnv(fnv(fnv(kFnv0, l + 1), atk), dec), sus), rel);
    const bool whole = full_ || (scr.envKey == 0);
    if (whole || (key != scr.envKey)) {
        if (whole) {
            fillRRect(lcd, kEnvX, kEnvY, kEnvW, kEnvH, 8, kPanel);
            text(lcd, "ENVELOPE", kEnvX + 12, kEnvY + 7, FONT_07x09, kLabel, kPanel);
            fillRRect(lcd, kGraphX, kGraphY, kGraphW, kGraphH, 4, kDark);
        }
        scr.envKey = key;
        for (int16_t px = 0; px < kCurveW; px++) envColumn(lcd, h, px, (ph >= 0) && (px <= ph), px == ph);
        joints();
        // the four values along the bottom, in the knobs' colours
        static constexpr const char* kName[4] = {"5 ATTACK", "6 DECAY", "7 SUSTAIN", "8 RELEASE"};
        char v[12], t[32];
        for (uint8_t k = 0; k < 4; k++) {
            if (k == 0) msText(v, sizeof(v), attackMs(atk));
            else if (k == 1) { if (dec >= kDecayMax) snprintf(v, sizeof(v), "FULL"); else msText(v, sizeof(v), decayMs(dec)); }
            else if (k == 2) snprintf(v, sizeof(v), "%u%%", (unsigned)(sus * 5));
            else { if (rel >= kRelOff) snprintf(v, sizeof(v), "OFF"); else msText(v, sizeof(v), releaseMs(rel)); }
            snprintf(t, sizeof(t), "%s %-7s", kName[k], v);
            const int16_t xx = kEnvX + 12 + k * 146;
            lcd.setForeColor(kKnobColor[k]);
            lcd.fillRect(xx, kEnvY + kEnvH - 14, 10, 4);
            text(lcd, t, xx + 14, kEnvY + kEnvH - 18, FONT_07x09, kText, kPanel, LEFT, 17);
        }
        scr.envGateKey = 0;
        scr.envReadKey = 0;
        scr.envPh = ph;
    } else if (ph != scr.envPh) {
        // only the playhead moved: from where it was (or the start, for a new hit / when it stops) to where it is
        const int16_t old = scr.envPh;
        scr.envPh = ph;
        const int16_t lo = ((old >= 0) && (ph >= old)) ? old : 0;
        int16_t hi = ((old > ph) ? old : ph) + 1;
        if (hi >= kCurveW) hi = kCurveW - 1;
        for (int16_t px = lo; px <= hi; px++) envColumn(lcd, h, px, (ph >= 0) && (px <= ph), px == ph);
        joints();
    }

    // the gate: pad held, then let go
    const bool held = (noteRepeatPads & (1u << l)) != 0;
    const uint32_t gk = fnv(fnv(key, held), part == 3);
    if (gk != scr.envGateKey) {
        scr.envGateKey = gk;
        const int16_t gy = kGraphY + kGraphH + 6, rel0 = start[3];
        lcd.setForeColor(kPanel);
        lcd.fillRect(kCurveX, gy, kCurveW, 22);
        lcd.setForeColor(held ? kGood : mix(kPanel, kGood, 0.45f));
        lcd.fillRect(kCurveX, gy, rel0, 6);
        lcd.setForeColor((part == 3) ? mix(kPanel, kHot, 0.6f) : rgb(60, 64, 56));
        lcd.fillRect(kCurveX + rel0, gy, h.w[3], 6);
        text(lcd, "PAD HELD", kCurveX + rel0 / 2, gy + 9, FONT_05x07, held ? kGood : kDim, kPanel, CENTER);
        text(lcd, "LET GO", kCurveX + rel0 + h.w[3] / 2, gy + 9, FONT_05x07, (part == 3) ? kHot : kDim, kPanel, CENTER);
    }

    // the readout (top right): which part it is in, and how loud
    static constexpr const char* kStage[5] = {"ATTACK ", "DECAY  ", "SUSTAIN", "RELEASE", "       "};
    const uint8_t st = (part < 4) ? part : 4;
    const uint8_t pct = (uint8_t)((level <= 0.0f) ? 0 : ((level >= 1.0f) ? 100 : (level * 100.0f + 0.5f)));
    const uint32_t rk = fnv(fnv(kFnv0, st + 1), pct);
    if (rk != scr.envReadKey) {
        scr.envReadKey = rk;
        char t[24];
        if (st < 4) snprintf(t, sizeof(t), "LEVEL %3u%%", (unsigned)pct); else snprintf(t, sizeof(t), "%10s", "");
        text(lcd, t, kEnvX + kEnvW - 12, kEnvY + 7, FONT_07x09, kText, kPanel, RIGHT);
        text(lcd, kStage[st], kEnvX + kEnvW - 104, kEnvY + 7, FONT_07x09, (st < 4) ? kKnobColor[st] : kPanel, kPanel, RIGHT);
    }
}

#endif  // DB1200_BUILD
