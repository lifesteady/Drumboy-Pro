// DB1200 build: CHOP BY EAR, drawn as a tape loop (approved mock-up chop-B). Compiles to nothing in
// the main firmware. The page and its knobs are Db1200Chop.cpp's (PAGE_EAR); this is how it looks:
//   - left    the pad (as on INST)
//   - middle  TAPE LOOP: two reels that turn while LOOP is on, the pad's character riding the tape
//             (it hops when the pad plays), and under the reels where the loop is now
//   - ruler   the whole sound on green glass: the chop lit between two splice marks, the playhead,
//             IN, the length and OUT
//   - right   LOOP (knob 4) and NEXT (INST: back to the pad's page)
// Drawn in pieces: the reels' windows are written over in place as they turn (no repaint).
#ifdef DB1200_BUILD

#include "Db1200Draw.h"

using namespace db;

namespace {

constexpr int16_t kDeckX = 232, kDeckY = kMidY, kDeckW = 596, kDeckH = 292;
constexpr RGB16Color kDeck = rgb(34, 32, 30);
constexpr RGB16Color kRim = rgb(40, 38, 34), kWell = rgb(24, 23, 21), kHub = rgb(200, 196, 184), kTape = rgb(120, 90, 60);
constexpr int16_t kReelL = 350, kReelR = 710, kReelY = 200, kReelR0 = 54, kHubR = 23;
constexpr int16_t kTapeTop = kReelY - kReelR0 - 2, kTapeBot = kReelY + kReelR0 - 2;
constexpr int16_t kRideX = 530, kRideGround = kTapeTop, kRideTop = kDeckY + 4, kRideHalf = 22;
constexpr float kRideScale = 0.92f;                            // about 26 px across
constexpr int16_t kHeadX = 470, kHeadY = 262, kHeadW = 120, kHeadH = 22;
constexpr int16_t kRulerX = 246, kRulerY = 294, kRulerW = 568, kRulerH = 92;
constexpr int16_t kStripX = kRulerX + 10, kStripY = kRulerY + 40, kStripW = kRulerW - 20, kStripH = 18, kSlot = 4;
constexpr int16_t kSlots = kStripW / kSlot;
constexpr int16_t kLoopY = kMidY, kLoopH = 184, kNextY = 296, kNextH = 100;
constexpr float kSrcRate = 44100.0f;

void secs3(char* o_, size_t n_, uint32_t samples_) {
    /// @brief "0.030S" (thousandths), no float printf.
    const uint32_t ms = (uint32_t)(((uint64_t)samples_ * 1000ull + 22050ull) / 44100ull);
    snprintf(o_, n_, "%lu.%03luS", (unsigned long)(ms / 1000), (unsigned long)(ms % 1000));
}

void reelWindows(Lcd& l_, int16_t cx_, int16_t cy_, int16_t ang_, RGB16Color c_) {
    /// @brief The hub's three windows at angle ang_ (degrees), in c_ (the hub colour rubs them out).
    l_.setForeColor(c_);
    for (uint8_t k = 0; k < 3; k++) {
        const float t = (float)(ang_ + k * 120) * 0.0174533f;
        const float r0 = 10.0f, r1 = (float)kHubR - 3.0f;
        const float a0 = t - 0.45f, a1 = t + 0.45f, b0 = t - 0.28f, b1 = t + 0.28f;
        const int16_t x0 = (int16_t)(cx_ + r0 * cosf(a0)), y0 = (int16_t)(cy_ - r0 * sinf(a0));
        const int16_t x1 = (int16_t)(cx_ + r1 * cosf(b0)), y1 = (int16_t)(cy_ - r1 * sinf(b0));
        const int16_t x2 = (int16_t)(cx_ + r1 * cosf(b1)), y2 = (int16_t)(cy_ - r1 * sinf(b1));
        const int16_t x3 = (int16_t)(cx_ + r0 * cosf(a1)), y3 = (int16_t)(cy_ - r0 * sinf(a1));
        l_.fillTriangle(x0, y0, x1, y1, x2, y2);
        l_.fillTriangle(x0, y0, x2, y2, x3, y3);
    }
}

void reel(Lcd& l_, int16_t cx_, int16_t ang_) {
    l_.setForeColor(kRim);
    l_.fillCircle(cx_, kReelY, kReelR0);
    l_.setForeColor(kWell);
    l_.fillCircle(cx_, kReelY, kReelR0 - 6);
    l_.setForeColor(kHub);
    l_.fillCircle(cx_, kReelY, kHubR);
    reelWindows(l_, cx_, kReelY, ang_, kWell);
    l_.setForeColor(kWell);
    l_.fillCircle(cx_, kReelY, 6);
}

}  // namespace

void Controller::db_drawTape() {
    /// @brief From page_drawEar (and the main loop, every frame, while it is up). Protection off.
    db_frameSync();
    if (!scr.own || (earDrum < 0) || (earDrum >= kLayerLibrarySize)) return;
    const bool full = db_drawFrame(3);
    Pass pass(lcd);
    const uint32_t now = HAL_GetTick();
    const uint8_t l = (uint8_t)earDrum;
    const Layer& L = layerLibrary[l];
    const bool looping = (earLoop == (int8_t)l);
    if (full) {
        scr.panelKey = 0;
        scr.sliceKey = 0;
        scr.sideKey = 0;
        scr.cardKey[0] = 0;
        scr.playSlot = -1;
        scr.critterKey[l] = 0;
        scr.frameTick = now;
        scr.meterTick = 0;
        for (uint8_t k = 0; k < kPads; k++) scr.chipKey[k] = 0;
        fillRRect(lcd, kDeckX, kDeckY, kDeckW, kDeckH, 10, kDeck);
        text(lcd, "TAPE LOOP", kDeckX + 14, kDeckY + 8, FONT_07x09, kLabel, kDeck);
        text(lcd, "KNOBS 1-3 MOVE THE CHOP", kDeckX + kDeckW - 14, kDeckY + 8, FONT_07x09, kDim, kDeck, RIGHT);
        reel(lcd, kReelL, scr.reelAng);
        reel(lcd, kReelR, (int16_t)(scr.reelAng + 60));
        lcd.setForeColor(kTape);
        for (int16_t x = kReelL; x < kReelR; x += 3) {
            lcd.fillRect(x, kTapeTop, 2, 4);
            lcd.fillRect(x, kTapeBot, 2, 4);
        }
        fillRRect(lcd, kRulerX, kRulerY, kRulerW, kRulerH, 6, kGlass);
        dots(lcd, "WHOLE SOUND", kRulerX + 10, kRulerY + 8, 2, 2, kInk, kGlass);
        fillRRect(lcd, kHeadX, kHeadY, kHeadW, kHeadH, 4, kGlass);
    }
    if (full || (now - scr.meterTick >= 33)) {
        scr.meterTick = now;
        db_stepMeters();
    }
    db_stepCritters();
    db_drawSoundPanel(full, true);

    // the reels turn while it loops (their windows written over in place)
    if (looping && !full) {
        const int16_t a = (int16_t)(((now / 40) * 9) % 360);
        if (a != scr.reelAng) {
            reelWindows(lcd, kReelL, kReelY, scr.reelAng, kHub);
            reelWindows(lcd, kReelR, kReelY, (int16_t)(scr.reelAng + 60), kHub);
            scr.reelAng = a;
            reelWindows(lcd, kReelL, kReelY, a, kWell);
            reelWindows(lcd, kReelR, kReelY, (int16_t)(a + 60), kWell);
            lcd.setForeColor(kWell);
            lcd.fillCircle(kReelL, kReelY, 6);
            lcd.fillCircle(kReelR, kReelY, 6);
        }
    }

    // the character riding the tape (a little hop when the pad plays)
    {
        Pose p = padPose(l, now, liveSilent(l));
        p.cx = kRideX;
        p.ground = kRideGround;
        p.scale = kRideScale;
        if (p.hop > 8.0f) p.hop = 8.0f;
        const int16_t hopPx = (int16_t)(p.hop + 0.5f);
        p.hop = (float)hopPx;
        const uint32_t key = fnv(fnv(fnv(kFnv0, (uint32_t)hopPx), (uint32_t)(p.sy * 32.0f)), (uint32_t)p.shut | ((uint32_t)p.sleep << 1)) ^ 0x7A9Eu;
        if (full || (key != scr.critterKey[l])) {
            scr.critterKey[l] = key;
            Bg bg{};
            bg.base = kDeck;
            drawCritter(lcd, p, kRideX - kRideHalf, kRideX + kRideHalf, kRideTop, kRideGround - 1, bg);
        }
    }

    // the chop in the whole sound, and where the loop is now
    uint32_t size = 0, a = 0, e = 0;
    if (L.samplePlay && (L.playSampleSector >= 0) && (L.playSampleSector < kSampleSectorLibrarySize)) {
        const SampleSector& s = sampleSectorLibrary[L.playSampleSector];
        if (s.playMode && (s.size >= 2)) size = s.size;
    }
    if (size) {
        a = chopToSamples(L.dbChopA, size);
        e = (L.dbChopB >= kChopFull) ? size : chopToSamples(L.dbChopB, size);
        if (e > size) e = size;
        if (a + 1 >= e) { a = 0; e = size; }
    }
    int16_t ph = -1;
    uint32_t at = 0;
    {
        const BeatPlayData& b = layerPlayData[l].activeBeatPlayData;
        if (size && b.active && (b.counterMax == size) && (b.counter >= 0.0f)) {
            const uint32_t c = (uint32_t)b.counter;
            ph = (int16_t)(((uint64_t)c * kSlots) / size);
            if (ph >= kSlots) ph = kSlots - 1;
            at = (c > a) ? (c - a) : 0;
        }
    }
    const int16_t s0 = size ? (int16_t)(((uint64_t)a * kSlots) / size) : 0;
    int16_t s1 = size ? (int16_t)(((uint64_t)e * kSlots + size - 1) / size) : 0;
    if (size && (s1 <= s0)) s1 = s0 + 1;
    auto slot = [&](int16_t k_, bool play_) {
        const int16_t x = kStripX + k_ * kSlot;
        lcd.setForeColor(kGlass);
        lcd.fillRect(x, kStripY - 8, kSlot, kStripH + 16);
        if (!size) return;
        const bool in = (k_ >= s0) && (k_ < s1);
        lcd.setForeColor(play_ ? kHot : (in ? kInk : kGhost));
        if (play_) lcd.fillRect(x, kStripY - 4, kSlot - 1, kStripH + 8);
        else lcd.fillRect(x, kStripY, kSlot - 1, kStripH);
        if (!play_ && ((k_ == s0) || (k_ == s1 - 1))) {   // the splice: a tall edge and an orange cross over it
            const int16_t ex = (k_ == s0) ? x : (x + kSlot - 3);
            lcd.setForeColor(kInk);
            lcd.fillRect(ex, kStripY - 8, 2, kStripH + 16);
        }
    };
    auto cross = [&](int16_t k_) {
        const int16_t ex = kStripX + k_ * kSlot;
        lcd.setForeColor(kHot);
        lcd.drawLine(ex - 5, kStripY - 17, ex + 5, kStripY - 11);
        lcd.drawLine(ex - 5, kStripY - 11, ex + 5, kStripY - 17);
        lcd.drawLine(ex - 5, kStripY - 16, ex + 5, kStripY - 10);
        lcd.drawLine(ex - 5, kStripY - 10, ex + 5, kStripY - 16);
    };
    const uint32_t rk = fnv(fnv(fnv(fnv(kFnv0, l + 1), size), a), e);
    if (full || (rk != scr.sliceKey)) {
        scr.sliceKey = rk;
        lcd.setForeColor(kGlass);
        lcd.fillRect(kStripX - 8, kStripY - 18, kStripW + 16, 10);   // the crosses' row
        for (int16_t k = 0; k < kSlots; k++) slot(k, k == ph);
        scr.playSlot = ph;
        if (size) { cross(s0); cross((int16_t)(s1 - 1)); }
        char t[24], v[16];
        if (size) { secs3(v, sizeof(v), a); snprintf(t, sizeof(t), "IN %-8s", v); }
        else snprintf(t, sizeof(t), "NO SOUND   ");
        dots(lcd, t, kStripX, kRulerY + 70, 2, 2, kInk, kGlass);
        if (size) { secs3(v, sizeof(v), e - a); snprintf(t, sizeof(t), " %s ", v); }
        else snprintf(t, sizeof(t), "          ");
        dots(lcd, t, kStripX + kStripW / 2, kRulerY + 70, 2, 2, kInk, kGlass, 1);
        if (size) { secs3(v, sizeof(v), e); snprintf(t, sizeof(t), "OUT %s", v); }
        else t[0] = 0;
        char r[16];
        snprintf(r, sizeof(r), "%12.12s", t);
        dots(lcd, r, kStripX + kStripW, kRulerY + 70, 2, 2, kInk, kGlass, 2);
    } else if (ph != scr.playSlot) {
        const int16_t old = scr.playSlot;
        scr.playSlot = ph;
        if (old >= 0) slot(old, false);
        if (ph >= 0) slot(ph, true);
    }

    // under the reels: where the loop is now
    {
        char t[24], v[16];
        if (looping && (ph >= 0)) { secs3(v, sizeof(v), at); snprintf(t, sizeof(t), "%c %-7s", kGlyphPlay, v); }
        else snprintf(t, sizeof(t), "%c STOPPED", kGlyphStop);
        const uint32_t hk = fnvs(kFnv0, t);
        if (full || (hk != scr.cardKey[0])) {
            scr.cardKey[0] = hk;
            dots(lcd, t, kHeadX + kHeadW / 2, kHeadY + 5, 2, 2, kInk, kGlass, 1);
        }
    }

    // right: LOOP, NEXT
    if (full || (scr.sideKey != (uint32_t)(looping + 1))) {
        scr.sideKey = (uint32_t)(looping + 1);
        const int16_t cx = kTabRX + kTabW / 2, cy = kLoopY + 66, r = 34;
        const RGB16Color c = looping ? kGood : kLine;
        fillRRect(lcd, kTabRX, kLoopY, kTabW, kLoopH, 6, kPanel);
        text(lcd, "LOOP", cx, kLoopY + 6, FONT_07x09, kLabel, kPanel, CENTER);
        lcd.setForeColor(c);
        for (int16_t d = 30; d < 330; d += 6) {
            const float t = (float)d * 0.0174533f;
            lcd.fillRect((int16_t)(cx + r * cosf(t)) - 2, (int16_t)(cy - r * sinf(t)) - 2, 5, 5);
        }
        const float t = 30.0f * 0.0174533f;
        const int16_t ax = (int16_t)(cx + r * cosf(t)), ay = (int16_t)(cy - r * sinf(t));
        lcd.fillTriangle(ax - 8, ay - 10, ax + 10, ay - 6, ax - 2, ay + 8);
        dots(lcd, looping ? "ON" : "OFF", cx, cy - 6, 3, 2, c, kPanel, 1);
        text(lcd, "KNOB 4", cx, kLoopY + 114, FONT_07x09, kHot, kPanel, CENTER);
        text(lcd, "RIGHT ON", cx, kLoopY + 128, FONT_07x09, kText, kPanel, CENTER);
        text(lcd, "LEFT OFF", cx, kLoopY + 142, FONT_07x09, kText, kPanel, CENTER);
        text(lcd, "ADD + TURN:", cx, kLoopY + 160, FONT_05x07, kDim, kPanel, CENTER);
        text(lcd, "ONE SP TICK", cx, kLoopY + 170, FONT_05x07, kDim, kPanel, CENTER);
    }
    if (full) {
        const int16_t cx = kTabRX + kTabW / 2;
        fillRRect(lcd, kTabRX, kNextY, kTabW, kNextH, 6, kPanel);
        text(lcd, "NEXT", cx, kNextY + 6, FONT_07x09, kLabel, kPanel, CENTER);
        dots(lcd, "INST", cx, kNextY + 24, 2, 2, kGood, kGood, 1);
        text(lcd, "BACK TO", cx, kNextY + 42, FONT_07x09, kText, kPanel, CENTER);
        text(lcd, "THE PAD", cx, kNextY + 56, FONT_07x09, kText, kPanel, CENTER);
        text(lcd, "PAD = HEAR IT", cx, kNextY + 80, FONT_05x07, kDim, kPanel, CENTER);
    }
    db_drawSoundChips(full);
}

#endif  // DB1200_BUILD
