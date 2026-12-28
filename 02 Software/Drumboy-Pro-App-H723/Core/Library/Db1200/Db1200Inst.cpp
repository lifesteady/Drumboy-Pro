// DB1200 build: INST, a pad's own page (approved mock-up inst-A). Compiles to nothing in the main firmware.
//
// INST + pad (on HOME) opens it for that pad; it is the stock SP page (PAGE_SP) drawn the DB1200 way.
// Inside the frame (Db1200Frame.cpp):
//   - left    the pad: its character over its LED meter, the sound and its folder (as on SOUND)
//   - top     THE SLICE: the whole sound as dots on the green glass (look C), the chop as the inverted band, a playhead while it
//             plays, where it starts and ends and how long it plays (PITCH and its cents counted)
//   - cards   PITCH (a dial of semitones), DECAY (the fall to silence), CHANNEL (the SP output
//             filter), SPEED (33 / 45 RPM and the play direction)
//   - right   the row (VOICE / EDIT / FEEL, UP / DOWN: Db1200Rows.cpp), and NEXT
//   - bottom  the 10 pads (as on SOUND)
// On EDIT the cards are one envelope window, on FEEL its own cards (Db1200Rows.cpp draws them).
// Knobs: 1 FOLDER  2 SOUND  3 CHANNEL  4 SPEED (45 RPM) on VOICE and FEEL (EDIT: the chop).
// Keys: INST = SOUND (pick sounds), ADD + INST = the EDIT row (chop by ear + envelope).
// Everything is drawn in pieces, only what changed. State: db::scr (RAM_D2); no static locals.
#ifdef DB1200_BUILD

#include "Db1200Draw.h"

using namespace db;

namespace {

constexpr int16_t kSliceX = 232, kSliceY = kMidY, kSliceW = 596, kSliceH = 112;
constexpr int16_t kGlassX = kSliceX + 8, kGlassY = kSliceY + 22, kGlassW = kSliceW - 16, kGlassH = 82;
constexpr int16_t kTrackX = kGlassX + 14, kTrackW = kGlassW - 28;
constexpr int16_t kSlot = 4;                                   // the picture: a dot column every 4 px
constexpr int16_t kSlots = kTrackW / kSlot;
constexpr int16_t kBadgeY = kGlassY + 8;                       // EDIT: knob 1 / 2 badges on the chop's edges
constexpr int16_t kWaveY = kGlassY + 16, kWaveH = 46, kWaveDy = 1;   // the dot columns (and the playhead)
constexpr uint8_t kWaveDots = 11, kWaveMid = 5;                // 11 dots high, the middle one always lit
constexpr int16_t kTextY = kGlassY + 66;
constexpr RGB16Color kBandOff = rgb(50, 65, 23);             // an unlit dot inside the chop (ink 82% + glass)
static_assert(kSlots <= (int16_t)sizeof(db::Screen::sliceAmp), "one loudness per dot column");
constexpr int16_t kCardX0 = 232, kCardPitch = 151, kCardY = 224, kCardW = 143, kCardH = 172;
constexpr int16_t kRowsY = kMidY, kRowsH = 184, kNextY = 296, kNextH = 100;
constexpr float kSrcRate = 44100.0f;

inline int16_t cardX(uint8_t i_) { return kCardX0 + i_ * kCardPitch; }

void centred(char* o_, size_t n_, const char* s_, uint8_t w_) {
    /// @brief s_ in the middle of w_ spaces: written over in place, a shorter text leaves nothing behind.
    if (w_ >= n_) w_ = (uint8_t)(n_ - 1);
    size_t len = strlen(s_);
    if (len > w_) len = w_;
    const size_t left = (w_ - len) / 2;
    memset(o_, ' ', w_);
    memcpy(o_ + left, s_, len);
    o_[w_] = 0;
}

void secs(char* o_, size_t n_, uint32_t ms_) {
    /// @brief "0.38S" / "12.4S" (no float printf here).
    if (ms_ < 10000) snprintf(o_, n_, "%lu.%02luS", (unsigned long)(ms_ / 1000), (unsigned long)((ms_ % 1000) / 10));
    else snprintf(o_, n_, "%lu.%luS", (unsigned long)(ms_ / 1000), (unsigned long)((ms_ % 1000) / 100));
}

// the part of the sound a hit plays: the chop (chop by ear), then START / END (row SLICE) inside it
struct Window {
    uint32_t size, a, e;                                       // samples; size 0: no sound
};

Window windowOf(const Layer& L_, const SampleSector* lib_) {
    Window w{0, 0, 0};
    if (!L_.samplePlay || (L_.playSampleSector < 0) || (L_.playSampleSector >= kSampleSectorLibrarySize)) return w;
    const SampleSector& s = lib_[L_.playSampleSector];
    if (!s.playMode || (s.size < 2)) return w;
    w.size = s.size;
    uint32_t a = chopToSamples(L_.dbChopA, w.size);
    uint32_t e = (L_.dbChopB >= kChopFull) ? w.size : chopToSamples(L_.dbChopB, w.size);
    if (e > w.size) e = w.size;
    if (a + 1 >= e) { a = 0; e = w.size; }
    const uint32_t len = e - a;
    const uint32_t st = (L_.start > 100) ? 100 : L_.start, en = (L_.end > 100) ? 100 : L_.end;
    uint32_t s0 = a + (uint32_t)(((uint64_t)len * st) / 100), s1 = a + (uint32_t)(((uint64_t)len * en) / 100);
    if (s1 > e) s1 = e;
    if (s0 >= s1) s0 = (s1 > a) ? (s1 - 1) : a;
    if (s0 >= s1) s1 = s0 + 1;
    w.a = s0;
    w.e = s1;
    return w;
}

}  // namespace

void Controller::db_drawInst() {
    /// @brief From page_drawSp (and the main loop, every frame, while it is up). Protection off.
    db_frameSync();
    if (!scr.own || (selectedLayerNum < 0) || (selectedLayerNum >= kLayerLibrarySize)) return;
    db_rowFillKnobs();   // knobs 5-8 on SLICE / ENV / FEEL (Db1200Rows.cpp)
    const bool full = db_drawFrame(2);
    Pass pass(lcd);
    const uint32_t now = HAL_GetTick();
    if (full) {
        scr.panelKey = 0;
        scr.sliceKey = 0;
        for (uint8_t i = 0; i < 4; i++) scr.cardKey[i] = 0;
        scr.playSlot = -1;
        scr.envKey = 0;
        scr.frameTick = now;
        scr.meterTick = 0;
        for (uint8_t l = 0; l < kPads; l++) scr.chipKey[l] = 0;
    }
    if (full || (now - scr.meterTick >= 33)) {
        scr.meterTick = now;
        db_stepMeters();
    }
    db_stepCritters();
    db_drawSoundPanel(full, true);
    db_drawInstSlice(full);
    if (scr.clearMid) {   // left the ENV window: its panel goes before the cards (the gaps between them)
        scr.clearMid = 0;
        lcd.setForeColor(kBg);
        lcd.fillRect(232, 224, 596, 172);
    }
    for (uint8_t i = 0; i < 4; i++) db_drawInstCard(i, full);
    db_drawInstSide(full);
    db_drawSoundChips(full);
}

// ---- THE SLICE: the sound as dots on the glass (look C), the chop as the inverted band --------------

void Controller::db_drawInstSlice(bool full_) {
    const uint8_t l = (uint8_t)selectedLayerNum;
    const Layer& L = layerLibrary[l];
    const Window w = windowOf(L, sampleSectorLibrary);
    const int16_t s0 = w.size ? (int16_t)(((uint64_t)w.a * kSlots) / w.size) : 0;
    int16_t s1 = w.size ? (int16_t)(((uint64_t)w.e * kSlots + w.size - 1) / w.size) : 0;
    if (w.size && (s1 <= s0)) s1 = s0 + 1;

    // the picture: how loud each dot column is (measured once per sound, 16-bit pad sector)
    if (w.size) {
        const SampleSector& sec = sampleSectorLibrary[L.playSampleSector];
        const uint32_t ak = fnv(fnv(fnv(kFnv0, (uint32_t)L.playSampleSector + 1), sec.startBlock), w.size);
        if (ak != scr.ampKey) {
            scr.ampKey = ak;
            const volatile int16_t* d = (const volatile int16_t*)sectorAddr((uint8_t)L.playSampleSector);
            int32_t top = 1;   // (the peaks / 256 first, in sliceAmp itself: no big buffer on the stack)
            for (int16_t k = 0; k < kSlots; k++) {
                const uint32_t a = (uint32_t)(((uint64_t)w.size * k) / kSlots), e = (uint32_t)(((uint64_t)w.size * (k + 1)) / kSlots);
                const uint32_t step = ((e - a) > 64) ? ((e - a) / 64) : 1;   // a long sound: 64 looks per column
                int32_t m = 0;
                for (uint32_t n = a; n < e; n += step) { int32_t v = d[n]; if (v < 0) v = -v; if (v > m) m = v; }
                m >>= 8;
                scr.sliceAmp[k] = (uint8_t)m;
                if (m > top) top = m;
            }
            for (int16_t k = 0; k < kSlots; k++) {
                int32_t lv = (int32_t)(((float)scr.sliceAmp[k] * 5.5f) / (float)top + 0.5f);
                scr.sliceAmp[k] = (uint8_t)((lv > kWaveMid) ? kWaveMid : lv);
            }
        }
    }

    // the playhead: where the pad's voice is now (while it plays this bank's sound)
    int16_t ph = -1;
    {
        const BeatPlayData& b = layerPlayData[l].activeBeatPlayData;
        if (w.size && b.active && (b.bankTag == layerLive[l]) && (b.counterMax == w.size) && (b.counter >= 0.0f)) {
            ph = (int16_t)((b.counter * (float)kSlots) / (float)w.size);
            if (ph >= kSlots) ph = kSlots - 1;
        }
    }
    const bool editRow = (env.row == kRowEdit);
    auto slot = [&](int16_t k_, bool play_) {
        const int16_t x = kTrackX + k_ * kSlot;
        const bool in = w.size && (k_ >= s0) && (k_ < s1);
        const RGB16Color bg = in ? kInk : kGlass;
        if (play_) {
            lcd.setForeColor(kHot);
            lcd.fillRect(x, kWaveY, kSlot - 1, kWaveH);
            lcd.setForeColor(bg);
            lcd.fillRect(x + kSlot - 1, kWaveY, 1, kWaveH);
            return;
        }
        RGB16Color dot[kWaveDots];
        const uint8_t lv = w.size ? scr.sliceAmp[k_] : 0;
        for (uint8_t r = 0; r < kWaveDots; r++) {
            const uint8_t dist = (r > kWaveMid) ? (r - kWaveMid) : (kWaveMid - r);
            const bool lit = w.size && (dist <= lv);
            dot[r] = in ? (lit ? kGlass : kBandOff) : (lit ? kInk : kGhost);
        }
        dotColumn(lcd, x, kWaveY, kWaveH, bg, dot, kWaveDots, kWaveDy);
    };

    uint32_t key = fnv(fnv(fnv(fnv(fnv(kFnv0, l + 1), w.size), w.a), w.e), scr.ampKey);
    key = fnv(fnv(fnv(key, (uint32_t)(db_cents(l) + 5000)), menu), env.row);
    if (full_ || (key != scr.sliceKey)) {
        const bool whole = full_ || (scr.sliceKey == 0);
        scr.sliceKey = key;
        if (whole) {
            fillRRect(lcd, kSliceX, kSliceY, kSliceW, kSliceH, 8, kPanel);
            text(lcd, "THE SLICE", kSliceX + 12, kSliceY + 6, FONT_07x09, kLabel, kPanel);
            fillRRect(lcd, kGlassX, kGlassY, kGlassW, kGlassH, 4, kGlass);
        }
        for (int16_t k = 0; k < kSlots; k++) slot(k, k == ph);
        scr.playSlot = ph;
        // EDIT: knob 1 sits on the start, knob 2 on the end
        lcd.setForeColor(kGlass);
        lcd.fillRect(kGlassX + 2, kGlassY + 1, kGlassW - 4, kWaveY - kGlassY - 1);
        if (editRow && w.size) {
            for (uint8_t n = 0; n < 2; n++) {
                int16_t cx = kTrackX + ((n == 0) ? s0 : s1) * kSlot;
                if (cx < kGlassX + 10) cx = kGlassX + 10;
                if (cx > kGlassX + kGlassW - 10) cx = kGlassX + kGlassW - 10;
                const char num[2] = {(char)('1' + n), 0};
                lcd.setForeColor(kKnobColor[n]);
                lcd.fillCircle(cx, kBadgeY, 7);
                text(lcd, num, cx + 1, kBadgeY - 4, FONT_07x09, kEye, kKnobColor[n], CENTER);
            }
        }
        // where it starts, how long it plays (PITCH and its cents count), where it ends
        char t[32], v[16], c[32];
        if (w.size) {
            secs(v, sizeof(v), (uint32_t)((float)w.a * 1000.0f / kSrcRate + 0.5f));
            snprintf(t, sizeof(t), "START %-7s", v);
        } else snprintf(t, sizeof(t), "%13s", "");
        dots(lcd, t, kTrackX, kTextY, 2, 2, kInk, kGlass);
        if (w.size) {
            const float ratio = exp2f((float)db_cents(l) * (1.0f / 1200.0f));   // (45 RPM: the same pitch, so the same length)
            secs(v, sizeof(v), (uint32_t)((float)(w.e - w.a) * 1000.0f / (kSrcRate * ratio) + 0.5f));
            snprintf(t, sizeof(t), "PLAYS %s", v);
        } else snprintf(t, sizeof(t), "NO SOUND");
        centred(c, sizeof(c), t, 13);
        dots(lcd, c, kGlassX + kGlassW / 2, kTextY, 2, 2, kInk, kGlass, 1);
        if (w.size) {
            secs(v, sizeof(v), (uint32_t)((float)w.e * 1000.0f / kSrcRate + 0.5f));
            snprintf(t, sizeof(t), "  END %s", v);
        } else snprintf(t, sizeof(t), "%13s", "");
        char r[16];
        snprintf(r, sizeof(r), "%13.13s", t);
        dots(lcd, r, kTrackX + kTrackW, kTextY, 2, 2, kInk, kGlass, 2);
        // which row the knobs are on
        static constexpr const char* kOn[kRowCount] = {"KNOBS 5-8 ON VOICE", "  KNOBS 1-4 = CHOP", " KNOBS 5-8 ON FEEL"};
        text(lcd, kOn[(env.row < kRowCount) ? env.row : 0], kSliceX + kSliceW - 12, kSliceY + 6, FONT_07x09, editRow ? kHot : kDim, kPanel, RIGHT);
        return;
    }
    if (ph != scr.playSlot) {   // only the playhead moved: two columns
        const int16_t old = scr.playSlot;
        scr.playSlot = ph;
        if (old >= 0) slot(old, false);
        if (ph >= 0) slot(ph, true);
    }
}

// ---- the cards ------------------------------------------------------------------------------------

void Controller::db_drawInstCard(uint8_t i_, bool full_) {
    if (env.row != kRowVoice) { db_drawRowCard(i_, full_); return; }   // EDIT / FEEL (Db1200Rows.cpp)
    const uint8_t l = (uint8_t)selectedLayerNum;
    const Layer& L = layerLibrary[l];
    const uint8_t dec = db_decay(l);
    const uint8_t ch = (L.spFilter < kSpFilterCount) ? L.spFilter : kSpFilterDefault;
    const uint8_t dir = (L.direction < 4) ? L.direction : 0;
    uint32_t key = fnv(kFnv0, i_ + 1);
    switch (i_) {
        case 0: key = fnv(key, (uint32_t)(db_cents(l) + 5000)); break;
        case 1: key = fnv(fnv(key, dec), env.sus[l]); break;
        case 2: key = fnv(key, ch); break;
        default: key = fnv(fnv(key, L.rpm45), dir); break;
    }
    if (!full_ && (key == scr.cardKey[i_])) return;
    const bool whole = full_ || (scr.cardKey[i_] == 0);
    scr.cardKey[i_] = key;
    const int16_t x = cardX(i_), y = kCardY, cx = x + kCardW / 2;
    static constexpr const char* kTitle[4] = {"PITCH", "DECAY", "CHANNEL", "SPEED"};
    if (whole) {
        fillRRect(lcd, x, y, kCardW, kCardH, 8, kPanel);
        text(lcd, kTitle[i_], cx, y + 7, FONT_07x09, kLabel, kPanel, CENTER);
    }
    char t[40];
    switch (i_) {
        case 0: {   // PITCH: a dial of semitones, -24 .. +12 (the needle), and the speed it plays at
            const int16_t st = db_cents(l);
            const int16_t dcx = cx, dcy = y + 88;
            lcd.setForeColor(kPanel);
            lcd.fillRect(x + 6, y + 28, kCardW - 12, 82);
            auto ang = [](float s_) { return (200.0f - (s_ + 24.0f) * (220.0f / 36.0f)) * 0.0174533f; };
            for (int8_t s = -24; s <= 12; s += 2) {
                const bool major = (s % 12) == 0;
                const float a = ang((float)s);
                const float ca = cosf(a), sa = sinf(a);
                lcd.setForeColor(major ? kText : kLine);
                for (int16_t r = 46; r < (major ? 56 : 52); r += 2) lcd.fillRect((int16_t)(dcx + r * ca), (int16_t)(dcy - r * sa), 2, 2);
            }
            const float a = ang((float)st * 0.01f);
            const float ca = cosf(a), sa = sinf(a);
            lcd.setForeColor(kHot);
            for (int16_t r = 0; r < 44; r += 2) lcd.fillRect((int16_t)(dcx + r * ca) - 1, (int16_t)(dcy - r * sa) - 1, 3, 3);
            lcd.fillCircle(dcx, dcy, 5);
            const int16_t m = (st < 0) ? -st : st;
            snprintf(t, sizeof(t), "%c%d.%02d", (st < 0) ? '-' : '+', m / 100, m % 100);
            char v[40];
            snprintf(v, sizeof(v), "%6s", t);
            dots(lcd, v, cx, y + 118, 3, 2, kHot, kPanel, 1);
            const float ratio = exp2f((float)st * (1.0f / 1200.0f));
            const uint16_t r100 = (uint16_t)(ratio * 100.0f + 0.5f);
            snprintf(t, sizeof(t), "SEMITONES  %u.%02uX ", r100 / 100, r100 % 100);
            text(lcd, t, cx, y + 150, FONT_05x07, kDim, kPanel, CENTER);
            break;
        }
        case 1: {   // DECAY: the fall to silence over 2.5 s (31 = it holds)
            const int16_t bx = x + 14, by = y + 30, bw = kCardW - 28, bh = 76;
            const RGB16Color fillC = mix(kPanel, kGood, 0.35f);
            const float ms = (dec >= kDecayMax) ? 0.0f : decayMs(dec);
            for (int16_t c = 0; c < bw; c++) {
                const float tms = (float)c * (2600.0f / (float)bw);
                const float v = (dec >= kDecayMax) ? 1.0f : expf(-kDecayCurve * tms / ms);
                int16_t h = (int16_t)(v * (float)(bh - 4));
                if (h < 0) h = 0;
                lcd.setForeColor(kPanel);
                if (bh - h - 2 > 0) lcd.fillRect(bx + c, by, 1, bh - h - 2);
                lcd.setForeColor(kGood);
                lcd.fillRect(bx + c, by + bh - h - 2, 1, 2);
                lcd.setForeColor(fillC);
                if (h > 0) lcd.fillRect(bx + c, by + bh - h, 1, h);
            }
            lcd.setForeColor(kLine);
            lcd.fillRect(bx, by + bh, bw, 1);
            if (dec >= kDecayMax) snprintf(t, sizeof(t), "FULL");
            else snprintf(t, sizeof(t), " %02u ", (unsigned)dec);
            dots(lcd, t, cx, y + 118, 3, 2, kGood, kPanel, 1);
            char v[24], c[32];
            if (dec >= kDecayMax) snprintf(v, sizeof(v), "PLAYS TO THE END");
            else {
                char s[12];
                secs(s, sizeof(s), (uint32_t)(ms + 0.5f));
                snprintf(v, sizeof(v), env.sus[l] ? "%s TO SUSTAIN" : "%s TO SILENT", s);
            }
            centred(c, sizeof(c), v, 20);
            text(lcd, c, cx, y + 150, FONT_05x07, kDim, kPanel, CENTER);
            break;
        }
        case 2: {   // CHANNEL: the SP output it goes through
            static constexpr const char* kCh[3] = {"CH 1-2", "CH 3-6", "CH 7-8"};
            for (uint8_t j = 0; j < 3; j++) {
                const bool on = (j == ch);
                const int16_t yy = y + 32 + j * 36;
                const RGB16Color bgc = on ? kGlass : mix(kPanel, kGlass, 0.18f);
                fillRRect(lcd, x + 14, yy, kCardW - 28, 28, 4, bgc);
                dots(lcd, kCh[j], cx, yy + 7, 2, 2, on ? kInk : mix(kPanel, kGlass, 0.45f), bgc, 1);
            }
            static constexpr const char* kTip[3] = {"CLOSES AS IT FADES", "FIXED, DARKER", "NO FILTER, BRIGHT"};
            char c[32];
            centred(c, sizeof(c), kTip[ch], 18);
            text(lcd, c, cx, y + 140, FONT_05x07, kText, kPanel, CENTER);
            if (whole) text(lcd, "SP OUTPUT FILTER", cx, y + 154, FONT_05x07, kDim, kPanel, CENTER);
            break;
        }
        default: {   // SPEED: 33 / 45 RPM, and which way it plays
            for (uint8_t j = 0; j < 2; j++) {
                const bool on = (j == 1) == L.rpm45;
                const int16_t yy = y + 30 + j * 44;
                const RGB16Color bgc = on ? kAmber : mix(kPanel, kAmber, 0.18f);
                fillRRect(lcd, x + 24, yy, kCardW - 48, 36, 4, bgc);
                dots(lcd, j ? "45" : "33", cx, yy + 8, 3, 3, on ? kBg : mix(kPanel, kAmber, 0.45f), bgc, 1);
            }
            static constexpr const char* kDir[4] = {"FORWARD", "BACKWARD", "PING", "PONG"};
            centred(t, sizeof(t), kDir[dir], 10);
            text(lcd, t, cx, y + 128, FONT_07x09, kText, kPanel, CENTER);
            if (whole) text(lcd, "PLAY DIRECTION", cx, y + 150, FONT_05x07, kDim, kPanel, CENTER);
            break;
        }
    }
}

// ---- right: the knob rows, NEXT -------------------------------------------------------------------

void Controller::db_drawInstSide(bool full_) {
    const uint8_t row = (env.row < kRowCount) ? env.row : kRowVoice;
    const uint32_t key = fnv(kFnv0, row + 1);
    if (!full_ && (key == scr.sideKey)) return;
    scr.sideKey = key;
    const int16_t cx = kTabRX + kTabW / 2;
    // which row knobs 5-8 are on: the one in use solid orange, with an arrow
    lcd.setForeColor(kBg);
    lcd.fillRect(kTabRX - 10, kRowsY, 10, kRowsH);
    fillRRect(lcd, kTabRX, kRowsY, kTabW, kRowsH, 6, kPanel);
    text(lcd, "ROW", cx, kRowsY + 6, FONT_07x09, kLabel, kPanel, CENTER);
    static constexpr const char* kRow[kRowCount] = {"VOICE", "EDIT", "FEEL"};
    for (uint8_t j = 0; j < kRowCount; j++) {
        const bool on = (j == row);
        const int16_t yy = kRowsY + 20 + j * 32;
        if (on) {
            fillRRect(lcd, kTabRX + 4, yy, kTabW - 8, 28, 5, kHot);
            text(lcd, kRow[j], cx, yy + 7, FONT_10x14, kBg, kHot, CENTER);
            lcd.setForeColor(kHot);
            lcd.fillTriangle(kTabRX - 2, yy + 7, kTabRX - 2, yy + 21, kTabRX - 10, yy + 14);
        } else {
            const RGB16Color bgc = rgb(18, 19, 17);
            fillRRect(lcd, kTabRX + 8, yy + 2, kTabW - 16, 24, 4, bgc);
            text(lcd, kRow[j], cx, yy + 7, FONT_10x14, rgb(80, 88, 74), bgc, CENTER);
        }
    }
    lcd.setForeColor(kHot);   // the arrow keys
    lcd.fillTriangle(kTabRX + 14, kRowsY + 160, kTabRX + 20, kRowsY + 152, kTabRX + 26, kRowsY + 160);
    lcd.fillTriangle(kTabRX + 28, kRowsY + 152, kTabRX + 34, kRowsY + 160, kTabRX + 40, kRowsY + 152);
    text(lcd, "ARROWS", kTabRX + 46, kRowsY + 152, FONT_07x09, kHot, kPanel);
    text(lcd, "CHANGE ROW", cx, kRowsY + 168, FONT_05x07, kText, kPanel, CENTER);
    // NEXT: where to go from here
    fillRRect(lcd, kTabRX, kNextY, kTabW, kNextH, 6, kPanel);
    text(lcd, "NEXT", cx, kNextY + 6, FONT_07x09, kLabel, kPanel, CENTER);
    dots(lcd, "INST", cx, kNextY + 22, 2, 2, kGood, kGood, 1);
    text(lcd, "SOUNDS", cx, kNextY + 40, FONT_07x09, kText, kPanel, CENTER);
    if (row == kRowEdit) {
        text(lcd, "HOLD THE PAD", cx, kNextY + 62, FONT_07x09, kHot, kPanel, CENTER);
        text(lcd, "= SUSTAIN", cx, kNextY + 78, FONT_07x09, kText, kPanel, CENTER);
    } else if (row == kRowVoice) {
        text(lcd, "ADD+INST", cx, kNextY + 62, FONT_07x09, kHot, kPanel, CENTER);
        text(lcd, "CHOP BY EAR", cx, kNextY + 78, FONT_07x09, kText, kPanel, CENTER);
    } else {
        text(lcd, "HIT THE PAD", cx, kNextY + 62, FONT_07x09, kHot, kPanel, CENTER);
        text(lcd, "TO HEAR IT", cx, kNextY + 78, FONT_07x09, kText, kPanel, CENTER);
    }
}

#endif  // DB1200_BUILD
