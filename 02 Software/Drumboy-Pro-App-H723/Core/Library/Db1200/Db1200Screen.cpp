// DB1200 build, step 5: HOME, the DB1200's main screen. Compiles to nothing in the main firmware.
//
// Inside the frame (Db1200Frame.cpp: status line, knob boxes, tabs):
//   - LCD     two lines of 20 characters on a backlit-green dot-matrix panel, like the SP's 2 x 16.
//             Line 1: transport, segment, BAR.BEAT / bars, tempo. Line 2: the last pad you played,
//             its name, DECAY and output channel.
//   - beside it: the REPT key (TAP / REPEAT) on the left, NEXT (INST: pick sounds) on the right.
//   - PADS    a column per pad in its character's colour: an LED meter (after the pad's output
//             filter, with peak hold) and the pad's character standing in front of it. It hops
//             when the pad plays (higher for a harder hit), squashes when it lands and blinks now
//             and then; a muted pad's sleeps.
//   - RULER   the bar's sixteenths, the playhead's lit.
// Everything is drawn in pieces: only what changed, so a frame stays short. State: db::scr, in
// RAM_D2 (RAM_D1 is full). Static locals would land in RAM_D1, so there are none here.
#ifdef DB1200_BUILD

#include "Db1200Draw.h"

static_assert(db::kPads == kLayerLibrarySize, "one DB1200 meter and character per pad");

using namespace db;

namespace {

// LCD: panel, glass, 20 x 2 characters of 5 x 7 dots (3 px dots on a 4 px pitch)
constexpr int16_t kLcdX = 130, kLcdY = kMidY, kLcdW = 700, kLcdH = 72;
constexpr int16_t kGlassX = kLcdX + 8, kGlassY = kLcdY + 6, kGlassW = kLcdW - 16, kGlassH = kLcdH - 12;
constexpr uint8_t kDot = 3, kPitch = 4;
constexpr int16_t kTextW = kLcdCols * kPitch * 6 - kPitch;
constexpr int16_t kTextX = kGlassX + (kGlassW - kTextW) / 2;
constexpr int16_t kTextY[2] = {kGlassY + 4, kGlassY + 32};
// pads: a column each
constexpr int16_t kColX0 = 22, kColPitch = 91;
constexpr int16_t kColY = 184, kColH = 244;
constexpr uint8_t kSegs = 15;
constexpr int16_t kSegTop = 196, kSegPitch = 13, kSegH = 9, kSegX = 16, kSegW = 59;
constexpr int16_t kGround = 400;
constexpr float kScale = 0.55f;                              // the characters are about 44 px across
constexpr int16_t kBoxHalf = 31, kBoxTop = 303;             // the part a character can be in (hops included)
constexpr int16_t kNumY = 404, kNameY = 415;
constexpr float kHopMax = 24.0f;                             // px
constexpr float kGravity = 1800.0f;                          // px / s^2
constexpr float kFloorDb = -45.0f;                           // the lowest LED lights from here (3 dB an LED)
// ruler
constexpr int16_t kRulerX = 22, kRulerW = 916, kRulerY = 436, kRulerH = 7;

inline int16_t colX(uint8_t l_) { return kColX0 + l_ * kColPitch; }
inline int16_t segY(uint8_t s_) { return kSegTop + (kSegs - 1 - s_) * kSegPitch; }

}  // namespace

// =============================================================================================

void Controller::db_screenInit() {
    memset((void*)&scr, 0, sizeof(scr));
    for (uint8_t i = 0; i < kPads; i++) { scr.meterDb[i] = -90.0f; scr.holdDb[i] = -90.0f; }
    scr.rand = 0x1200DB;
    scr.mode = 0xFF;
    scr.hotKnob = -1;
    for (uint8_t i = 0; i < kPads; i++) {
        scr.rand = scr.rand * 1664525u + 1013904223u;
        scr.blinkTick[i] = 1500 + ((scr.rand >> 8) % 4000);
    }
}

bool Controller::db_mainShown() const {
    /// @brief The DB1200 screen, unless ADD + FILL picked the lanes or the HITS menu is on (it edits on them).
    return (scr.view == 0) && (menu != LAYER_SONG_MENU);
}

void Controller::db_mainCycle() {
    /// @brief ADD + FILL: DB1200 -> lanes, grid -> lanes, decay -> DB1200.
    if (scr.view == 0) { scr.view = 1; mainStyle = 1; }
    else if (mainStyle == 1) mainStyle = 0;
    else scr.view = 0;
    pageFullRedraw = true;
    page_markDirty(PAGE_MAIN);
}

void Controller::db_drawMain() {
    /// @brief Called by page_drawMain (protection off) about every 15 ms.
    db_frameSync();
    if (!scr.own) return;
    scr.shown = 1;
    const bool full = db_drawFrame(0);
    Pass pass(lcd);
    const uint32_t now = HAL_GetTick();
    if (full) {
        fillRRect(lcd, kLcdX, kLcdY, kLcdW, kLcdH, 8, kPanel);
        fillRRect(lcd, kGlassX, kGlassY, kGlassW, kGlassH, 4, kGlass);
        scr.frameTick = now;
        scr.meterTick = 0;
        scr.sideKey = 0;
        scr.rulerKey = 0;
    }
    db_drawLcd(full);
    db_drawSide(full);
    if (full || (now - scr.meterTick >= 33)) {
        scr.meterTick = now;
        db_stepMeters();
    }
    db_stepCritters();
    db_drawPads(full);
    db_drawRuler(full);
}

// ---- LCD ----------------------------------------------------------------------------------

void Controller::db_drawLcd(bool full_) {
    char t[2][kLcdCols + 8];

    // line 1: transport, segment (SNG in song mode), BAR.BEAT / bars, tempo
    const char tr = recordActive ? kGlyphRec : (playActive ? kGlyphPlay : kGlyphStop);
    const uint32_t bi = barInterval ? barInterval : kMeasureInterval;
    const unsigned bar = (unsigned)(playInterval / bi) + 1, beat = (unsigned)((playInterval % bi) / kMeasureInterval) + 1;
    snprintf(t[0], sizeof(t[0]), "%c%s%u %02u.%u/%02u %3uBPM", tr, songMode ? "SNG" : "SEG", (unsigned)(activeSongBank + 1) % 10,
             bar % 100, beat % 10, (unsigned)rhythm.bar % 100, (unsigned)rhythm.tempo);

    // line 2: the focused pad: number, name, DECAY, output channel
    const uint8_t l = db_focusPad();
    const Layer& L = layerLibrary[l];
    char name[24];
    db_padName(l, name, sizeof(name));
    const uint8_t ch = (L.spFilter < kSpFilterCount) ? L.spFilter : kSpFilterDefault;
    static const char* const kCh[3] = {"12", "36", "78"};
    snprintf(t[1], sizeof(t[1]), "%02u %-8.8s D%02u CH%s", (unsigned)(l + 1), name[0] ? name : "--------", (unsigned)db_decay(l), kCh[ch]);

    for (uint8_t r = 0; r < 2; r++) {
        bool ended = false;
        for (uint8_t c = 0; c < kLcdCols; c++) {
            if (!ended && (t[r][c] == 0)) ended = true;
            const char ch2 = ended ? ' ' : t[r][c];
            if (!full_ && (scr.lcd[r][c] == ch2)) continue;
            scr.lcd[r][c] = ch2;
            const char one[2] = {ch2, 0};
            dots(lcd, one, kTextX + c * kPitch * 6, kTextY[r], kPitch, kDot, kInk, kGhost);
        }
    }
}

// ---- beside the LCD: REPT key, NEXT ------------------------------------------------------------

void Controller::db_drawSide(bool full_) {
    const uint32_t key = fnv(kFnv0, db::seq.tap + 1);
    if (!full_ && (key == scr.sideKey)) return;
    scr.sideKey = key;
    // left: what the REPT key does (ADD + REPT flips it)
    fillRRect(lcd, kTabLX, kMidY, kTabW, 72, 6, kPanel);
    text(lcd, "REPT KEY", kTabLX + kTabW / 2, kMidY + 6, FONT_07x09, kLabel, kPanel, CENTER);
    dots(lcd, db::seq.tap ? "TAP" : "RPT", kTabLX + kTabW / 2, kMidY + 22, 3, 2, db::seq.tap ? kAmber : kGood, mix(kPanel, kGood, 0.1f), 1);
    text(lcd, "ADD+REPT FLIPS", kTabLX + kTabW / 2, kMidY + 54, FONT_05x07, kDim, kPanel, CENTER);
    if (!full_) return;
    // right: where to go next
    fillRRect(lcd, kTabRX, kMidY, kTabW, 72, 6, kPanel);
    text(lcd, "NEXT", kTabRX + kTabW / 2, kMidY + 6, FONT_07x09, kLabel, kPanel, CENTER);
    dots(lcd, "INST", kTabRX + kTabW / 2, kMidY + 22, 2, 2, kHot, mix(kPanel, kHot, 0.12f), 1);
    text(lcd, "PICK SOUNDS", kTabRX + kTabW / 2, kMidY + 48, FONT_07x09, kText, kPanel, CENTER);
}

// ---- meters and characters ------------------------------------------------------------------------

void Controller::db_stepMeters() {
    const uint32_t now = HAL_GetTick();
    const float dt = 0.033f;
    for (uint8_t i = 0; i < kPads; i++) {
        const float p = scr.padPeak[i];
        scr.padPeak[i] = 0.0f;
        const float d = (p > 1.0e-5f) ? 20.0f * log10f(p) : -100.0f;
        float m = scr.meterDb[i] - 26.0f * dt;                  // falls 26 dB a second
        if (d > m) m = d;
        scr.meterDb[i] = m;
        if (d >= scr.holdDb[i]) { scr.holdDb[i] = d; scr.holdTick[i] = now; }
        else if (now - scr.holdTick[i] > 900) scr.holdDb[i] -= 40.0f * dt;
    }
}

void Controller::db_stepCritters() {
    const uint32_t now = HAL_GetTick();
    float dt = (float)(now - scr.frameTick) * 0.001f;
    scr.frameTick = now;
    if (dt > 0.05f) dt = 0.05f;
    for (uint8_t l = 0; l < kPads; l++) {
        // a new hit: jump (a harder hit jumps higher), up to kHopMax
        const uint8_t h = scr.hits[l];
        if (h != scr.seenHits[l]) {
            scr.seenHits[l] = h;
            const float lv = (float)scr.hitLevel[l] * (1.0f / 255.0f);
            const float height = 6.0f + (kHopMax - 6.0f) * ((lv > 1.0f) ? 1.0f : lv);
            const float v = sqrtf(2.0f * kGravity * height);
            if (scr.hop[l] < 1.0f) scr.hopV[l] = v;
            else if (scr.hopV[l] < v * 0.6f) scr.hopV[l] = v * 0.6f;   // already up: a little kick
        }
        if ((scr.hop[l] > 0.0f) || (scr.hopV[l] > 0.0f)) {
            scr.hop[l] += scr.hopV[l] * dt;
            scr.hopV[l] -= kGravity * dt;
            if (scr.hop[l] > kHopMax) { scr.hop[l] = kHopMax; if (scr.hopV[l] > 0.0f) scr.hopV[l] = 0.0f; }
            if (scr.hop[l] <= 0.0f) { scr.hop[l] = 0.0f; scr.hopV[l] = 0.0f; scr.landTick[l] = now; }
        }
    }
}

void Controller::db_drawPads(bool full_) {
    const uint32_t now = HAL_GetTick();
    const uint8_t focus = db_focusPad();
    auto segOf = [](float db_) -> uint8_t {
        if (db_ <= kFloorDb) return 0;
        const int n = (int)((db_ - kFloorDb) / 3.0f) + 1;
        return (uint8_t)((n > kSegs) ? kSegs : n);
    };
    for (uint8_t l = 0; l < kPads; l++) {
        const int16_t x = colX(l), cx = x + 45;
        const bool sleeping = liveSilent(l);
        const bool isFocus = (l == focus);
        const RGB16Color tint = mix(kBg, kCritterColor[l], 0.13f);   // (the same for the focus: a hit repaints only its labels)
        char name[24];
        db_padName(l, name, sizeof(name));
        // the column itself (when a mute or the sound changes)
        const uint32_t ck = fnvs(fnv(fnv(kFnv0, sleeping), liveBank), name);
        const bool col = full_ || (ck != scr.chipKey[l]);
        if (col) {
            scr.chipKey[l] = ck;
            fillRRect(lcd, x + 2, kColY, 87, kColH, 8, tint);
            text(lcd, name[0] ? name : "---", cx, kNameY, FONT_07x09, (!name[0] || sleeping) ? kDim : kText, tint, CENTER, 8);
            scr.meterSeg[l] = 0xFF;
            scr.critterKey[l] = 0;
        }
        // the number, lit (with a bar over the column) on the focused pad
        const uint8_t fk = (uint8_t)(1 + isFocus);
        if (col || (scr.focusMark[l] != fk)) {
            scr.focusMark[l] = fk;
            char num[4];
            snprintf(num, sizeof(num), "%02u", (unsigned)(l + 1));
            text(lcd, num, cx, kNumY, FONT_07x09, isFocus ? kHot : kLabel, tint, CENTER);
            lcd.setForeColor(isFocus ? kHot : tint);
            lcd.fillRect(x + kSegX, kColY + 4, kSegW, 4);
        }
        // the LEDs above the character's box
        const uint8_t n = segOf(scr.meterDb[l]);
        uint8_t h = segOf(scr.holdDb[l]);
        if (h <= n) h = 0;
        auto segColor = [&](uint8_t s_) -> RGB16Color {
            const RGB16Color on = ledColor(s_);
            if (s_ < n) return sleeping ? mix(tint, on, 0.45f) : on;
            if (s_ + 1 == h) return mix(on, (RGB16Color)0xFFDF, 0.3f);
            return mix(tint, on, 0.14f);
        };
        if ((n != scr.meterSeg[l]) || (h != scr.holdSeg[l])) {
            for (uint8_t s = 0; s < kSegs; s++) {
                const int16_t y = segY(s);
                if (y >= kBoxTop) continue;
                const int16_t hh = (y + kSegH > kBoxTop) ? (kBoxTop - y) : kSegH;
                lcd.setForeColor(segColor(s));
                lcd.fillRect(x + kSegX, y, kSegW, hh);
            }
        }
        // the character's box: redrawn when its pose or the LEDs behind it change
        Pose p = padPose(l, now, sleeping);
        p.cx = cx;
        p.ground = kGround;
        p.scale = kScale;
        const int16_t hopPx = (int16_t)(p.hop + 0.5f);
        p.hop = (float)hopPx;
        uint32_t key = fnv(fnv(fnv(kFnv0, (uint32_t)hopPx), (uint32_t)(p.sy * 32.0f)), (uint32_t)p.shut | ((uint32_t)sleeping << 1));
        uint8_t lowN = n, lowH = h;
        uint8_t inBox = 0;
        for (uint8_t s = 0; s < kSegs; s++) if (segY(s) + kSegH > kBoxTop) inBox = s + 1;
        if (lowN > inBox) lowN = inBox;
        if (lowH > inBox) lowH = 0;
        key = fnv(fnv(key, lowN), lowH);
        if (col || (key != scr.critterKey[l])) {
            scr.critterKey[l] = key;
            Bg bg{};
            bg.base = tint;
            for (uint8_t s = 0; s < inBox; s++) bg.add(x + kSegX, segY(s), kSegW, kSegH, segColor(s));
            drawCritter(lcd, p, cx - kBoxHalf, cx + kBoxHalf, kBoxTop, kGround - 1, bg);
        }
        scr.meterSeg[l] = n;
        scr.holdSeg[l] = h;
    }
}

// ---- the ruler --------------------------------------------------------------------------------------

void Controller::db_drawRuler(bool full_) {
    /// @brief Under the pads: one LED per sixteenth of the bar, the playhead's lit.
    const uint32_t six = kMeasureInterval / 4;
    const uint32_t bi = barInterval ? barInterval : kMeasureInterval;
    uint16_t steps = (uint16_t)(bi / six);
    if (steps < 1) steps = 1;
    if (steps > 32) steps = 32;
    const int16_t cur = (int16_t)(((playInterval % bi) / six) % steps);
    const uint32_t key = fnv(fnv(kFnv0, steps), playActive);
    const bool all = full_ || (key != scr.rulerKey);
    if (all) {
        scr.rulerKey = key;
        lcd.setBackColor(BLACK);
        lcd.clearRect(kRulerX, kRulerY, kRulerW, kRulerH);
    } else if (cur == scr.rulerStep) return;
    const int16_t old = scr.rulerStep;
    scr.rulerStep = cur;
    const int16_t w = kRulerW / steps;
    const int16_t lw = (w - 6 > 18) ? 18 : ((w > 8) ? (w - 6) : 2);
    auto led = [&](int16_t k_) {
        if ((k_ < 0) || (k_ >= (int16_t)steps)) return;
        const bool beat = (k_ % 4) == 0, on = (k_ == cur) && playActive;
        const RGB16Color c = on ? kHot : (beat ? kGood : mix(kBg, kGood, 0.18f));
        fillRRect(lcd, kRulerX + k_ * w + (w - lw) / 2, kRulerY, lw, kRulerH, 2, c);
    };
    if (all) { for (int16_t k = 0; k < (int16_t)steps; k++) led(k); }
    else { led(old); led(cur); }
}

#endif  // DB1200_BUILD
