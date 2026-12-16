// DB1200 build, step 2: chop by ear. No waveforms: the chop loops and the knobs move its start and
// end while you listen. Compiles to nothing in the main firmware (no DB1200_BUILD).
//
// Where: the INST page's SLICE row (UP / DOWN, or ADD + INST; Db1200Rows.cpp). Knobs 5-8:
//   5 START   6 END   7 SLIDE (both, the length stays)   8 LOOP (right = on, left = off)
//   hold ADD while turning 5-7 for the finest steps (one SP tick); faster turns take bigger steps.
// (ear_knob counts them 0-3. The older tape-loop page, PAGE_EAR, used knobs 1-4; it is not opened now.)
//
// The chop is kept per drum and per pad bank (Layer / Sound::dbChopA / dbChopB), saved with the
// project or kit (bank A in the extension area, banks B-D at the end of the banks file). A hit
// plays inside the chop; INST page 2 START / END (and their LFOs) then trim inside it.
#ifdef DB1200_BUILD

#include "Controller.h"
#include "Db1200.h"

static uint32_t earSize(const Layer& L_, const SampleSector* lib_) {
    /// @brief Samples in the drum's sound (0: no sound to chop).
    if (!L_.samplePlay || (L_.playSampleSector < 0) || (L_.playSampleSector >= kSampleSectorLibrarySize)) return 0;
    const SampleSector& s = lib_[L_.playSampleSector];
    if (!s.playMode) return 0;
    return s.size;
}

static void earChopSamples(const Layer& L_, uint32_t size_, uint32_t& a_, uint32_t& e_) {
    /// @brief The chop in samples, always a sane window inside the sound.
    a_ = db::chopToSamples(L_.dbChopA, size_);
    e_ = (L_.dbChopB >= db::kChopFull) ? size_ : db::chopToSamples(L_.dbChopB, size_);
    if (e_ > size_) e_ = size_;
    if (a_ + 1 >= e_) { a_ = 0; e_ = size_; }
}

static void earMs(char* out_, size_t n_, uint32_t samples_) {
    /// @brief "1234.56 MS" (no float printf here).
    const uint64_t c = ((uint64_t)samples_ * 100000ull + 22050ull) / 44100ull;   // hundredths of a ms
    snprintf(out_, n_, "%lu.%02lu MS", (unsigned long)(c / 100), (unsigned long)(c % 100));
}

void Controller::db_chopReset(uint8_t l_) {
    /// @brief A new sound on the drum: the chop is the whole sound again.
    layerLibrary[l_].dbChopA = 0;
    layerLibrary[l_].dbChopB = db::kChopFull;
    page_markDirty(PAGE_EAR);
}

void Controller::db_chopApply(uint8_t l_, BeatPlayData& b_) {
    /// @brief A hit being set up (interrupts off): play inside the drum's chop. counterStart / counterEnd
    /// arrive as the stock START / END window over the whole sound; they are mapped into the chop.
    const Layer& L = layerLibrary[l_];
    const uint32_t size = b_.counterMax;
    if (size < 2) return;
    uint32_t a, e;
    earChopSamples(L, size, a, e);
    const float ra = (float)b_.counterStart / (float)size, rb = (float)b_.counterEnd / (float)size;
    b_.db.relA = ra;
    b_.db.relB = rb;
    const float len = (float)(e - a);
    uint32_t s = a + (uint32_t)(ra * len), t = a + (uint32_t)(rb * len);
    if (t > e) t = e;
    if (s >= t) s = (t > a) ? (t - 1) : a;
    if (s >= t) t = s + 1;
    b_.counterStart = s;
    b_.counterEnd = t;
    b_.counter = ((b_.directionMode == 0) || (b_.directionMode == 2)) ? (float)s : (float)(t - 1);
    // the chop loops while the page's LOOP is on (main voice of the drum, the bank on the pads)
    b_.db.loop = !playVoice && (earLoop == (int8_t)l_) && ((playBankTag < 0) || (playBankTag == layerLive[l_]));
}

void Controller::ear_follow(uint8_t l_) {
    /// @brief The chop moved: the voice that plays it now follows at once (the engine re-reads the
    /// window every block). Only the drum's main voice, while it plays the bank on the pads.
    LayerPlayData& lD = layerPlayData[l_];
    BeatPlayData& b = lD.activeBeatPlayData;
    const uint32_t pm = __get_PRIMASK();
    __disable_irq();
    if (b.active && b.db.loop && (b.bankTag == layerLive[l_]) && (b.counterMax >= 2)) {
        uint32_t a, e;
        earChopSamples(layerLibrary[l_], b.counterMax, a, e);
        const float len = (float)(e - a);
        uint32_t s = a + (uint32_t)(b.db.relA * len), t = a + (uint32_t)(b.db.relB * len);
        if (t > e) t = e;
        if (s >= t) s = (t > a) ? (t - 1) : a;
        if (s >= t) t = s + 1;
        b.counterStart = s;
        b.counterEnd = t;
    }
    __set_PRIMASK(pm);
}

void Controller::ear_loop(bool on_) {
    /// @brief LOOP on: the drum plays its chop over and over. Off: it fades out now (a few ms).
    if (on_) {
        if ((earDrum < 0) || (earDrum >= kLayerLibrarySize)) return;
        const uint8_t l = (uint8_t)earDrum;
        earLoop = (int8_t)l;
        if (!layerLibrary[l].mute && padPlayable(l)) layer_playBeat(l, 1.0f);
        return;
    }
    const int8_t was = earLoop;
    earLoop = -1;
    if ((was < 0) || (was >= kLayerLibrarySize)) return;
    BeatPlayData& b = layerPlayData[was].activeBeatPlayData;
    const uint32_t pm = __get_PRIMASK();
    __disable_irq();
    if (b.active && b.db.loop && !b.fadeAction) { b.fadeAction = true; b.counterFade = 0; }
    __set_PRIMASK(pm);
}

void Controller::ear_knob(uint8_t enc_, int8_t dir_) {
    /// @brief Top knobs on the page: 1 START, 2 END, 3 SLIDE, 4 LOOP. ADD = finest steps.
    if ((earDrum < 0) || (earDrum >= kLayerLibrarySize)) return;
    const uint8_t l = (uint8_t)earDrum;
    Layer& L = layerLibrary[l];
    if (enc_ == 3) {
        const bool on = (dir_ > 0);
        if (on == (earLoop == (int8_t)l)) return;
        ear_loop(on);
        ear_drawKnobs();
        page_markDirty(PAGE_EAR);
        return;
    }
    const uint32_t size = earSize(L, sampleSectorLibrary);
    if (size < 4) return;
    const uint32_t minLen = (size > 2 * db::kChopMinLen) ? db::kChopMinLen : 1;

    // step: faster turns take bigger steps
    const uint32_t now = HAL_GetTick();
    const uint32_t dt = now - earTurnTick[enc_];
    earTurnTick[enc_] = now;
    const uint32_t mul = (dt < 30) ? 8 : ((dt < 80) ? 3 : 1);
    uint32_t step;
    if (keyboard.shiftKeyPress) step = 2 * ((mul > 2) ? 2 : 1);   // one SP tick (1.7 samples) a click
    else {
        uint32_t base = size / 400;                               // 400 clicks over the whole sound...
        if (base < 44) base = 44;                                 // ...but at least 1 ms a click
        step = base * mul;
    }

    uint32_t a, e;
    earChopSamples(L, size, a, e);
    const int64_t d = (int64_t)dir_ * (int64_t)step;
    auto clampI = [](int64_t v, int64_t lo, int64_t hi) -> uint32_t { return (uint32_t)((v < lo) ? lo : ((v > hi) ? hi : v)); };
    if (enc_ == 0) {
        a = clampI((int64_t)a + d, 0, (int64_t)e - minLen);
    } else if (enc_ == 1) {
        e = clampI((int64_t)e + d, (int64_t)a + minLen, size);
    } else {
        const uint32_t len = e - a;
        a = clampI((int64_t)a + d, 0, (int64_t)(size - len));
        e = a + len;
    }
    const uint32_t qa = db::chopFromSamples(a, size);
    const uint32_t qb = (e >= size) ? db::kChopFull : db::chopFromSamples(e, size);
    if ((qa == L.dbChopA) && (qb == L.dbChopB)) return;
    L.dbChopA = qa;
    L.dbChopB = qb;
    ear_follow(l);
    ear_drawKnobs();
    page_markDirty(PAGE_EAR);
}

void Controller::ear_drawKnobs() {
    /// @brief The four top knob boxes while the page is up. The bottom row stays the INST menu's.
    if ((page != PAGE_EAR) || (earDrum < 0) || (earDrum >= kLayerLibrarySize)) return;
    const Layer& L = layerLibrary[earDrum];
    const uint32_t size = earSize(L, sampleSectorLibrary);
    char t[24], v[24];
    lcd.setBackColor(BLACK);
    lcd.clearRect(kMenuLineX[0] + 2, kMenuLineY[0], (kMenuDataX[3] + 20) - (kMenuLineX[0] + 2), kMenuLineHeight);
    lcd.setForeColor(kThemeLine);
    for (uint8_t k = 1; k < 4; k++) lcd.drawVLine(kMenuLineX[k], kMenuLineY[k], kMenuLineHeight);
    static const char* const kH[4] = {"START       ", "END         ", "SLIDE       ", "LOOP        "};
    lcd_setMenuHeaderState(CYAN);
    for (uint8_t k = 0; k < 4; k++) lcd.drawText(kH[k], 12, kMenuHeaderX[k], kMenuHeaderY[k]);
    lcd_setMenuDataState(WHITE);
    auto put = [&](uint8_t k, const char* s_) { snprintf(t, sizeof(t), "%13s", s_); lcd.drawText(t, 13, kMenuDataX[k], kMenuDataY[k]); };
    if (size < 4) {
        put(0, "-"); put(1, "-"); put(2, "-");
    } else {
        uint32_t a, e;
        earChopSamples(L, size, a, e);
        earMs(v, sizeof(v), a); put(0, v);
        earMs(v, sizeof(v), e); put(1, v);
        earMs(v, sizeof(v), e - a); put(2, v);
    }
    put(3, (earLoop == earDrum) ? "ON" : "OFF");
}

void Controller::ear_restoreKnobs() {
    /// @brief The page closed: the INST menu's own top boxes back.
    lcd.setBackColor(BLACK);
    lcd.clearRect(kMenuLineX[0] + 2, kMenuLineY[0], (kMenuDataX[3] + 20) - (kMenuLineX[0] + 2), kMenuLineHeight);
    page_restoreInstMenu();
}

void Controller::ear_watch() {
    /// @brief Main loop: the page follows the selected drum, closes when the INST menu (page 1) goes,
    /// stops the loop when the page goes, and moves the play marker while it loops.
    const int8_t s = selectedLayerNum;
    const bool inst = ((menu == LAYER_INST_0_MENU) || (menu == LAYER_INST_1_MENU) || (menu == LAYER_INST_2_MENU)) && (s >= 0) && (s < kLayerLibrarySize);
    if ((page == PAGE_EAR) && !inst) page_close();
    const bool up = (page == PAGE_EAR) || ((page == PAGE_SP) && (db::env.row == db::kRowSlice) && inst);   // (the INST page's SLICE row is chop by ear too)
    if (!up) {
        if (earLoop >= 0) ear_loop(false);
        earDrum = -1;
        return;
    }
    if (s != earDrum) {
        if (earLoop >= 0) ear_loop(false);
        earDrum = s;
        pageFullRedraw = true;
        earKnobsDrawn = false;
        page_markDirty(page);
    }
    // a new sound or a pitch change: redraw
    static uint32_t sig = 0;
    const Layer& L = layerLibrary[s];
    const uint32_t g = (uint32_t)(uint8_t)L.playSampleSector ^ (earSize(L, sampleSectorLibrary) << 8) ^ ((uint32_t)L.pitch << 1) ^ (L.dbChopA * 7u) ^ (L.dbChopB * 13u);
    if (g != sig) { sig = g; earKnobsDrawn = false; page_markDirty(page); }
    if (earLoop >= 0) {
        const uint32_t now = HAL_GetTick();
        if ((now - earLastDraw) >= kPageRedrawIntervalMs) { earLastDraw = now; page_markDirty(page); }
    }
}

void Controller::page_drawEar() {
    /// @brief CHOP BY EAR: the chop as numbers and a plain strip (where it sits in the whole sound,
    /// and where the loop is now). No waveform: you hear it.
    db_drawTape();   // the DB1200's own screen: a tape loop (Db1200Tape.cpp)
    return;
    if ((earDrum < 0) || (earDrum >= kLayerLibrarySize)) return;
    const Layer& L = layerLibrary[earDrum];
    const bool full = pageFullRedraw;
    const uint16_t sx = 40, sw = 880, sy = 300, sh = 22;   // the strip
    static int16_t headX = -1;
    char text[96], a1[24], a2[24], a3[24];
    if (full) {
        pageFullRedraw = false;
        lcd.setBackColor(BLACK);
        lcd.clearRect(kPageX, kPageY, kPageWidth, kPageHeight);
        lcd.setFont(FONT_14x18);
        lcd.setAlignment(LEFT);
        lcd.setForeColor(kThemeAccent);
        lcd.drawText("CHOP BY EAR", 11, 30, 133);
        lcd.setForeColor(kThemeLine);
        lcd.drawHLine(30, 177, 900);
        static const char* const tips[] = {"KNOB 1 START  2 END  3 SLIDE  4 LOOP", "ADD + TURN: FINEST", "KNOB 6: PITCH", "INST: CLOSE"};
        page_drawTips(tips, 4);
        earKnobsDrawn = false;
        headX = -1;
    }
    if (!earKnobsDrawn) { ear_drawKnobs(); earKnobsDrawn = true; }

    const uint32_t size = earSize(L, sampleSectorLibrary);
    const bool looping = (earLoop == earDrum);
    static int32_t bodySig = -1;
    uint32_t a = 0, e = 0;
    if (size >= 4) earChopSamples(L, size, a, e);
    const int32_t bs = (int32_t)((a * 31u) ^ (e * 17u) ^ size ^ ((uint32_t)earDrum << 28) ^ (looping ? 0x40000000u : 0));
    if (full || (bs != bodySig)) {
        bodySig = bs;
        // ---- summary line
        if (size < 4) snprintf(text, sizeof(text), "%02u NO SOUND ON THIS DRUM", earDrum + 1);
        else {
            earMs(a1, sizeof(a1), e - a);
            snprintf(text, sizeof(text), "%02u %s   CHOP %s   PLAYS AT 26.04 KHZ, 12-BIT", earDrum + 1, looping ? "LOOPING" : "STOPPED", a1);
        }
        page_drawSummary(text, looping ? 10 : 10, looping ? kThemeAccent : kThemeAmber);

        // ---- the numbers, big
        lcd.setBackColor(BLACK);
        lcd.clearRect(30, 196, 900, 90);
        lcd.setFont(FONT_07x09);
        lcd.setAlignment(LEFT);
        lcd.setForeColor(kThemeHeader);
        lcd.drawText("START", 5, 40, 204);
        lcd.drawText("END", 3, 330, 204);
        lcd.drawText("LENGTH", 6, 620, 204);
        if (size >= 4) {
            earMs(a1, sizeof(a1), a); earMs(a2, sizeof(a2), e); earMs(a3, sizeof(a3), e - a);
            lcd.setFont(FONT_14x18);
            lcd.setForeColor(kThemeInk);
            lcd.drawText(a1, strlen(a1), 40, 222);
            lcd.drawText(a2, strlen(a2), 330, 222);
            lcd.setForeColor(kThemeAccent);
            lcd.drawText(a3, strlen(a3), 620, 222);
            lcd.setFont(FONT_07x09);
            lcd.setForeColor(kThemeHeader);
            earMs(a1, sizeof(a1), size);
            snprintf(text, sizeof(text), "WHOLE SOUND %s", a1);
            lcd.drawText(text, strlen(text), 40, 256);
        }

        // ---- the strip: the whole sound (dim) and the chop (bright)
        lcd.clearRect(sx - 4, sy - 4, sw + 8, sh + 8);
        lcd.setForeColor(kThemeLine);
        lcd.drawHLine(sx, sy + sh / 2, sw);
        if (size >= 4) {
            const uint16_t x0 = (uint16_t)(sx + (uint64_t)a * sw / size), x1 = (uint16_t)(sx + (uint64_t)e * sw / size);
            lcd.setForeColor(looping ? kThemeAccent : kThemeAmber);
            lcd.fillRect(x0, sy + 4, (x1 > x0 + 2) ? (uint32_t)(x1 - x0) : 2u, sh - 8);
            lcd.fillRect(x0, sy, 2, sh);
            lcd.fillRect((x1 >= 2) ? (uint16_t)(x1 - 2) : x1, sy, 2, sh);
        }
        headX = -1;
    }

    // ---- the play marker (only while it loops)
    int16_t hx = -1;
    if (looping && (size >= 4)) {
        const BeatPlayData& b = layerPlayData[earDrum].activeBeatPlayData;
        if (b.active) {
            uint32_t pos = (uint32_t)b.counter;
            if (pos > size) pos = size;
            hx = (int16_t)(sx + (uint64_t)pos * sw / size);
        }
    }
    if (hx != headX) {
        lcd.setBackColor(BLACK);
        if (headX >= 0) lcd.clearRect((uint16_t)headX, sy + sh + 4, 3, 8);
        if (hx >= 0) { lcd.setForeColor(kThemeInk); lcd.fillRect((uint16_t)hx, sy + sh + 4, 3, 8); }
        headX = hx;
    }
}

#endif  // DB1200_BUILD
