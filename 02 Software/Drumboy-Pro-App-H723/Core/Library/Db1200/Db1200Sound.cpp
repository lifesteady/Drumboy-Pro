// DB1200 build: SOUND, sound assign. Compiles to nothing in the main firmware.
//
// INST on HOME opens it for the last pad you played (the stock sound browser underneath: the same
// lists, the same "hear it as you move" preview). Inside the frame:
//   - left    the pad you're assigning: its character in front of an LED meter (you see it play),
//             the sound ON the pad and the one you're TRYING.
//   - middle  FOLDER and SOUND lists on green glass. LEFT / RIGHT (or the INST knob) picks the folder,
//             UP / DOWN (or the SAMPLE knob) the sound; each move plays it.
//   - right   what to press: ADD (or CENTER) keeps the sound on the pad, CLEAR goes back to what's on
//             it, INST goes back HOME. The pad you're assigning plays the sound you're trying; other
//             pads play their own (hear them together). INST + pad assigns that pad; each pad keeps
//             the sound it's trying until INST takes you HOME.
//   - bottom  the 10 pads and what's on them now.
// The bottom knobs are the INST menu's: level, pitch ... of the pad, while you listen.
#ifdef DB1200_BUILD

#include "Db1200Draw.h"

using namespace db;

namespace {

constexpr uint8_t kRows = 9;                                 // = the stock browser's name buffers
// left: the pad
constexpr int16_t kPadX = 22, kPadY = kMidY, kPadW = 200, kPadH = 292;
constexpr int16_t kPadCx = kPadX + kPadW / 2;
constexpr uint8_t kPanelSegs = 12;
constexpr int16_t kPSegX = 52, kPSegW = 140, kPSegTop = 170, kPSegPitch = 14, kPSegH = 10;
constexpr int16_t kPGround = 342;
constexpr float kPScale = 0.34f;                             // about 70 px across
constexpr int16_t kPBoxHalf = 46, kPBoxTop = 232;
// lists
constexpr int16_t kFolderX = 232, kFolderW = 236, kSoundX = 478, kSoundW = 350, kListY = kMidY, kListH = 292;
constexpr int16_t kRowH = 28, kListGlassY = kListY + 22;
// right
constexpr int16_t kNextY = kMidY, kNextH = 140, kTipY = 252, kTipH = 144;
// bottom: the pads
constexpr int16_t kChipY = 404, kChipH = 42;

inline int16_t pSegY(uint8_t s_) { return kPSegTop + (kPanelSegs - 1 - s_) * kPSegPitch; }
inline int16_t chipX(uint8_t l_) { return 22 + (l_ * 916) / 10; }

void cutExt(char* s_) {
    char* dot = strrchr(s_, '.');
    if (dot) *dot = 0;
    for (char* p = s_; *p; p++)
        if ((*p >= 'a') && (*p <= 'z')) *p = (char)(*p - 32);
}

// a rectangle, less the part inside a box (x0..x1, y0..y1): the box is drawn by drawCritter
void fillMinus(Lcd& l_, int16_t x_, int16_t y_, int16_t w_, int16_t h_, int16_t bx0_, int16_t by0_, int16_t bx1_, int16_t by1_) {
    const int16_t x1 = x_ + w_ - 1, y1 = y_ + h_ - 1;
    if ((x1 < bx0_) || (x_ > bx1_) || (y1 < by0_) || (y_ > by1_)) { l_.fillRect(x_, y_, w_, h_); return; }
    if (y_ < by0_) l_.fillRect(x_, y_, w_, by0_ - y_);                                  // above
    if (y1 > by1_) l_.fillRect(x_, by1_ + 1, w_, y1 - by1_);                            // below
    const int16_t my0 = (y_ > by0_) ? y_ : by0_, my1 = (y1 < by1_) ? y1 : by1_;
    if (my1 < my0) return;
    if (x_ < bx0_) l_.fillRect(x_, my0, bx0_ - x_, my1 - my0 + 1);                      // left
    if (x1 > bx1_) l_.fillRect(bx1_ + 1, my0, x1 - bx1_, my1 - my0 + 1);                // right
}

}  // namespace

// ---- opening, keys, pads ------------------------------------------------------------------------

void Controller::db_soundOpen() {
    /// @brief INST on HOME: sound assign for the focused pad.
    if (alertFlag || (sampState != 0)) return;
    const uint8_t f = db_focusPad();
    const bool inInst = (menu == LAYER_INST_0_MENU) || (menu == LAYER_INST_1_MENU) || (menu == LAYER_INST_2_MENU);
    if (!inInst || (selectedLayerNum != (int8_t)f)) layerInst_select(f);
    lastPadLayer = f;
    scr.keptTick = 0;
    scr.tryMask = 0;
    browse_open();
}

bool Controller::db_soundKey(uint8_t key_) {
    /// @brief Keys on SOUND. ADD / CENTER keep the sound (and stay), CLEAR goes back to what's on the pad.
    if ((selectedLayerNum < 0) || (selectedLayerNum >= kLayerLibrarySize)) return false;
    const uint8_t l = (uint8_t)selectedLayerNum;
    Layer& L = layerLibrary[l];
    switch (key_) {
        case KEY_CENTER:
        case KEY_ADD:
            if (!((strcmp(L.instSelectedData.fileName, L.instLoadedData.fileName) == 0) && (strcmp(L.sampleSelectedData.fileName, L.sampleLoadedData.fileName) == 0))) {
                layerInst_setInstLoaded(l);
                layerInst_setSampleLoaded(l);
            }
            scr.keptTick = HAL_GetTick() | 1;
            page_markDirty(PAGE_BROWSE);
            return true;
        case KEY_CLEAR:
            layerInst_setInstSelected(l, L.instLoaded);
            layerInst_setSampleSelected(l, L.sampleLoaded);
            scr.keptTick = 0;
            page_markDirty(PAGE_BROWSE);
            return true;
        default:
            scr.keptTick = 0;
            return browse_key(key_);   // the arrows: the stock browser's
    }
}

void Controller::db_soundPad(uint8_t l_) {
    /// @brief A pad on SOUND. The pad you're assigning plays the sound you're trying; any other pad
    /// plays its own sound, so you can hear them together. Nothing moves in the lists.
    if (selectedLayerNum == (int8_t)l_) { db_soundTry(l_); return; }
    if ((!liveSilent(l_)) && padPlayable(l_)) layer_playBeat(l_, vel_gain(vel_pad()));
}

void Controller::db_soundTry(uint8_t l_) {
    const Layer& L = layerLibrary[l_];
    const bool same = (L.instSelected == L.instLoaded) && (L.sampleSelected == L.sampleLoaded);
    if (same) {   // trying what's on it: the pad as it is
        if ((!liveSilent(l_)) && padPlayable(l_)) layer_playBeat(l_, vel_gain(vel_pad()));
        return;
    }
    previewPending = false;
    if ((scr.pvCount != 0) && (scr.pvLayer == l_) && (scr.pvInst == L.instSelected) && (scr.pvSample == L.sampleSelected)) db_previewAgain(l_);
    else preview_play(l_);   // (reads it from the card the first time)
}

void Controller::db_previewAgain(uint8_t l_) {
    /// @brief The preview buffer still holds this pad's tried sound: play it again now (as preview_play starts it).
    const Layer& layer = layerLibrary[l_];
    const uint32_t outCount = scr.pvCount;
    if ((outCount < 200) || perfBusy || keyboard.fillKeyPress) return;
    BeatPlayData b;
    memset(&b, 0x00, sizeof(BeatPlayData));
    b.active = true;
    b.ramAddress = RAM_PREVIEW_ADDRESS;
    b.volumeMultiplier = kLayerVolumeCoef * kNumberDataLibrary[layer.level].powMultiplier * scr.pvNorm * mixer.masterVolumeFloat * vel_gain(vel_pad());
    b.resolutionCoef = kLayerResolutionDataLibrary[kMaxLayerResolution].data;
    b.counterMax = outCount;
    b.counterEnd = outCount;
    b.fadeFlag = true;
    b.counterFadeStart = (outCount >= kPreviewMaxSamples) ? (outCount - 2000) : (outCount - 50);
    b.increment = 1.0f;
    b.mixerInMode = layer.mixerInMode;
    LayerPlayData& lD = layerPlayData[l_];
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    lD.tempBeatTimingFlag = false;
    if (lD.activeBeatPlayData.active) {
        memcpy(&lD.tempBeatPlayData, &b, sizeof(BeatPlayData));
        lD.activeBeatPlayData.fadeAction = true;
        lD.activeBeatPlayData.counterFade = 0;
        lD.activeBeatPlayData.newBeatFlag = true;
    } else {
        memcpy(&lD.activeBeatPlayData, &b, sizeof(BeatPlayData));
    }
    __set_PRIMASK(primask);
    scr.hits[l_]++;   // its character hops
    scr.hitLevel[l_] = 200;
}

void Controller::db_soundSwitch(uint8_t l_) {
    /// @brief INST + pad on SOUND: assign that pad now. The pad you leave keeps the sound it is trying
    /// (until INST takes you HOME), so coming back finds the lists where you were.
    lastPadLayer = l_;
    if (selectedLayerNum == (int8_t)l_) return;
    if ((selectedLayerNum >= 0) && (selectedLayerNum < kLayerLibrarySize)) {
        const uint8_t o = (uint8_t)selectedLayerNum;
        const Layer& O = layerLibrary[o];
        if ((O.instSelected != O.instLoaded) || (O.sampleSelected != O.sampleLoaded)) scr.tryMask |= (uint16_t)(1u << o);
        else scr.tryMask &= (uint16_t)~(1u << o);
        db_resetGraph(o);   // (its cache lives in Controller.cpp)
    }
    Layer& layer = layerLibrary[l_];
    if (!(scr.tryMask & (1u << l_))) {   // as layerInst_select does, without leaving the page
        layer.instSelected = layer.instLoaded;
        layer.sampleSelected = layer.sampleLoaded;
        layer.instSelectedData = layer.instLoadedData;
        layer.sampleSelectedData = layer.sampleLoadedData;
        layer.wavSelectedData = layer.wavLoadedData;
    }
    scr.tryMask &= (uint16_t)~(1u << l_);
    selectedLayerNum = (int8_t)l_;
    if ((menu != LAYER_INST_0_MENU) && (menu != LAYER_INST_1_MENU) && (menu != LAYER_INST_2_MENU)) menu = LAYER_INST_0_MENU;
    page_restoreInstMenu();   // (caught: the knob boxes now show this pad's)
    encoder_update();
    ledLayerPlayMode = false;
    ledLayerSelectFlag = true;
    ledLayerSelectData = 0x01 << selectedLayerNum;
    browseInstTop = 0xFFFF;
    browseSmpTop = 0xFFFF;
    browseListInst = -2;
    memset(browseDrawn, 0xFF, sizeof(browseDrawn));
    scr.keptTick = 0;
    scr.panelKey = 0;
    page_markDirty(PAGE_BROWSE);
}

void Controller::db_soundClose() {
    /// @brief INST on SOUND: back HOME (or to the INST page, if it opened from there). Sounds tried
    /// and not kept are let go, on every pad.
    for (uint8_t o = 0; o < kLayerLibrarySize; o++) {
        if (!(scr.tryMask & (1u << o)) || (o == (uint8_t)selectedLayerNum)) continue;
        layerInst_setInstSelected(o, layerLibrary[o].instLoaded);
        layerInst_setSampleSelected(o, layerLibrary[o].sampleLoaded);
    }
    scr.tryMask = 0;
    if ((browsePrev == PAGE_SP) && (selectedLayerNum >= 0) && (selectedLayerNum < kLayerLibrarySize)) {
        // straight back to the INST page (no HOME in between): as browse_close(false), then the page
        const uint8_t l = (uint8_t)selectedLayerNum;
        layerInst_setInstSelected(l, layerLibrary[l].instLoaded);
        layerInst_setSampleSelected(l, layerLibrary[l].sampleLoaded);
        spKnobsDrawn = false;
        page_open(PAGE_SP);
        return;
    }
    browse_close(false);
}

// ---- drawing --------------------------------------------------------------------------------------

void Controller::db_drawSound() {
    /// @brief From page_drawBrowse (and the main loop, every frame, while it is up). Protection off.
    db_frameSync();
    if (!scr.own || (selectedLayerNum < 0) || (selectedLayerNum >= kLayerLibrarySize)) return;
    const bool full = db_drawFrame(1);
    Pass pass(lcd);
    const uint32_t now = HAL_GetTick();
    if (full) {
        scr.panelKey = 0;
        scr.frameTick = now;
        browseInstTop = 0xFFFF;
        browseSmpTop = 0xFFFF;
        browseListInst = -2;
        memset(browseDrawn, 0xFF, sizeof(browseDrawn));
        // right: what to press
        fillRRect(lcd, kTabRX, kNextY, kTabW, kNextH, 6, kPanel);
        const int16_t cx = kTabRX + kTabW / 2;
        text(lcd, "NEXT", cx, kNextY + 6, FONT_07x09, kLabel, kPanel, CENTER);
        dots(lcd, "ADD", cx, kNextY + 22, 2, 2, kHot, mix(kPanel, kHot, 0.12f), 1);
        text(lcd, "KEEP SOUND", cx, kNextY + 40, FONT_07x09, kText, kPanel, CENTER);
        dots(lcd, "CLEAR", cx, kNextY + 60, 2, 2, kText, mix(kPanel, kText, 0.1f), 1);
        text(lcd, "UNDO", cx, kNextY + 78, FONT_07x09, kText, kPanel, CENTER);
        dots(lcd, "INST", cx, kNextY + 98, 2, 2, kGood, mix(kPanel, kGood, 0.1f), 1);
        text(lcd, (browsePrev == PAGE_SP) ? "BACK TO INST" : "BACK HOME", cx, kNextY + 116, FONT_07x09, kText, kPanel, CENTER);
        fillRRect(lcd, kTabRX, kTipY, kTabW, kTipH, 6, kPanel);
        text(lcd, "PADS PLAY:", cx, kTipY + 10, FONT_07x09, kLabel, kPanel, CENTER);
        text(lcd, "THIS ONE THE", cx, kTipY + 24, FONT_07x09, kLabel, kPanel, CENTER);
        text(lcd, "SOUND TRIED", cx, kTipY + 38, FONT_07x09, kLabel, kPanel, CENTER);
        text(lcd, "INST + PAD", cx, kTipY + 54, FONT_07x09, kHot, kPanel, CENTER);
        text(lcd, "ASSIGNS THAT PAD", cx, kTipY + 66, FONT_05x07, kDim, kPanel, CENTER);
        text(lcd, "ARROWS OR", cx, kTipY + 84, FONT_07x09, kDim, kPanel, CENTER);
        text(lcd, "KNOBS 1-2", cx, kTipY + 98, FONT_07x09, kDim, kPanel, CENTER);
        text(lcd, "PLAY EACH", cx, kTipY + 112, FONT_07x09, kDim, kPanel, CENTER);
    }
    if (perfBusy) scr.pvCount = 0;   // PERFORM took the preview buffer
    if (full || (now - scr.meterTick >= 33)) {
        scr.meterTick = now;
        db_stepMeters();
    }
    db_stepCritters();
    db_drawSoundPanel(full);
    db_drawSoundLists(full);
    db_drawSoundChips(full);
}

void Controller::db_drawSoundPanel(bool full_, bool inst_) {
    /// @brief The pad's panel: SOUND (what's on it, what's tried) or INST (inst_: its sound and folder).
    const uint8_t l = (uint8_t)selectedLayerNum;
    const Layer& L = layerLibrary[l];
    const uint32_t now = HAL_GetTick();
    const bool same = (L.instSelected == L.instLoaded) && (L.sampleSelected == L.sampleLoaded);
    const bool kept = (scr.keptTick != 0) && (now - scr.keptTick < 1500);
    const RGB16Color tint = mix(kBg, kCritterColor[l], 0.22f);
    uint32_t key = fnv(fnv(fnv(fnv(fnv(kFnv0, l), L.instSelected), L.sampleSelected), L.instLoaded), L.sampleLoaded);
    key = fnv(fnv(fnv(key, kept), same), inst_);
    key = (key & 0x00FFFFFFu) | ((uint32_t)(l + 1) << 24);   // (the top byte: the pad, as panelKey keeps it)
    const bool texts = full_ || (key != scr.panelKey);
    const bool whole = full_ || (scr.panelKey == 0) || ((scr.panelKey >> 24) != (uint32_t)(l + 1));
    if (texts) {
        if (whole) {
            fillRRect(lcd, kPadX, kPadY, kPadW, kPadH, 8, tint);
            text(lcd, inst_ ? "PAD" : "ASSIGNING", kPadCx, kPadY + 8, FONT_07x09, kLabel, tint, CENTER);
            char n[4];
            snprintf(n, sizeof(n), "%02u", (unsigned)(l + 1));
            dots(lcd, n, kPadCx, kPadY + 24, 3, 3, kCritterColor[l], mix(tint, kCritterColor[l], 0.15f), 1);
            scr.meterSeg[l] = 0xFF;
            scr.critterKey[l] = 0;
        }
        scr.panelKey = key;
        char on[40], nm[24], t[48];
        if (inst_) {   // INST: the pad's sound, big, and its folder
            lcd.setForeColor(tint);
            lcd.fillRect(kPadX + 4, kPGround + 6, kPadW - 8, 44);
            db_padName(l, nm, sizeof(nm));
            text(lcd, nm[0] ? nm : "NO SOUND", kPadCx, kPGround + 8, FONT_10x14, nm[0] ? kHot : kDim, tint, CENTER, 16);
            snprintf(on, sizeof(on), "%.20s", L.instLoadedData.nameLong);
            cutExt(on);
            snprintf(t, sizeof(t), "IN %s", (L.instLoaded >= 0) ? on : "-");
            text(lcd, t, kPadCx, kPGround + 30, FONT_07x09, kDim, tint, CENTER, 23);
        }
        if (!inst_) {
        snprintf(nm, sizeof(nm), "%.20s", L.sampleLoadedData.nameLong);
        cutExt(nm);
        snprintf(on, sizeof(on), "%s", (L.instLoaded >= 0) ? nm : "NOTHING");
        lcd.setForeColor(tint);
        lcd.fillRect(kPadX + 4, kPGround + 6, kPadW - 8, 44);
        snprintf(t, sizeof(t), "ON PAD  %s", on);
        text(lcd, t, kPadCx, kPGround + 8, FONT_07x09, kDim, tint, CENTER, 23);
        snprintf(nm, sizeof(nm), "%.20s", L.sampleSelectedData.nameLong);
        cutExt(nm);
        snprintf(t, sizeof(t), "TRYING  %s", (L.instSelected >= 0) ? nm : "-");
        text(lcd, t, kPadCx, kPGround + 22, FONT_07x09, same ? kDim : kHot, tint, CENTER, 23);
        const char* st = kept ? "KEPT ON THE PAD" : (same ? "THIS IS ON THE PAD" : "ADD KEEPS IT");
        text(lcd, st, kPadCx, kPGround + 36, FONT_07x09, kept ? kGood : (same ? kDim : kAmber), tint, CENTER);
        }
    }
    if (kept && (now - scr.keptTick >= 1500)) { scr.keptTick = 0; scr.panelKey ^= 1; }   // the KEPT word goes

    // the meter (the sound you hear) behind the character
    auto segOf = [](float db_) -> uint8_t {
        if (db_ <= -36.0f) return 0;
        const int n = (int)((db_ + 36.0f) / 3.0f) + 1;
        return (uint8_t)((n > kPanelSegs) ? kPanelSegs : n);
    };
    const uint8_t n = segOf(scr.meterDb[l]);
    auto segColor = [&](uint8_t s_) -> RGB16Color {
        const RGB16Color on = (s_ >= 10) ? kHot : ((s_ >= 7) ? kAmber : kGood);
        return (s_ < n) ? on : mix(tint, on, 0.14f);
    };
    const int16_t bx0 = kPadCx - kPBoxHalf, bx1 = kPadCx + kPBoxHalf, by0 = kPBoxTop, by1 = kPGround - 1;
    if (n != scr.meterSeg[l]) {
        for (uint8_t s = 0; s < kPanelSegs; s++) {
            lcd.setForeColor(segColor(s));
            fillMinus(lcd, kPSegX, pSegY(s), kPSegW, kPSegH, bx0, by0, bx1, by1);
        }
    }
    Pose p = padPose(l, now, liveSilent(l));
    p.cx = kPadCx;
    p.ground = kPGround;
    p.scale = kPScale;
    const int16_t hopPx = (int16_t)(p.hop + 0.5f);
    p.hop = (float)hopPx;
    uint32_t ck = fnv(fnv(fnv(kFnv0, (uint32_t)hopPx), (uint32_t)(p.sy * 32.0f)), (uint32_t)p.shut | ((uint32_t)p.sleep << 1));
    ck = fnv(ck, n);
    if (ck != scr.critterKey[l]) {
        scr.critterKey[l] = ck;
        Bg bg{};
        bg.base = tint;
        for (uint8_t s = 0; s < kPanelSegs; s++)
            if (pSegY(s) + kPSegH > by0) bg.add(kPSegX, pSegY(s), kPSegW, kPSegH, segColor(s));
        drawCritter(lcd, p, bx0, bx1, by0, by1, bg);
    }
    scr.meterSeg[l] = n;
}

void Controller::db_drawSoundLists(bool full_) {
    /// @brief The folder and sound lists (names read from the card only when a list scrolls).
    const uint8_t l = (uint8_t)selectedLayerNum;
    const Layer& L = layerLibrary[l];
    char t[64];
    const int16_t si = L.instSelected;
    uint16_t it = (browseInstTop == 0xFFFF) ? 0 : browseInstTop;
    if (si >= 0) { if (si < (int16_t)it) it = (uint16_t)si; if (si >= (int16_t)(it + kRows)) it = (uint16_t)(si - kRows + 1); }
    const int16_t ss = L.sampleSelected;
    const uint16_t nS = (si >= 0) ? sampleLibrarySize[si] : 0;
    uint16_t st = (browseSmpTop == 0xFFFF || browseListInst != si) ? 0 : browseSmpTop;
    if (ss >= 0) { if (ss < (int16_t)st) st = (uint16_t)ss; if (ss >= (int16_t)(st + kRows)) st = (uint16_t)(ss - kRows + 1); }

    auto panel = [&](int16_t x_, int16_t w_, const char* title_, const char* hint_) {
        fillRRect(lcd, x_, kListY, w_, kListH, 8, kPanel);
        text(lcd, title_, x_ + 12, kListY + 7, FONT_07x09, kLabel, kPanel);
        text(lcd, hint_, x_ + w_ - 12, kListY + 7, FONT_07x09, kDim, kPanel, RIGHT);
        fillRRect(lcd, x_ + 8, kListGlassY, w_ - 24, kListH - 30, 4, kGlass);
    };
    auto scroll = [&](int16_t x_, int16_t w_, uint16_t top_, uint16_t count_) {
        const int16_t sx = x_ + w_ - 13, sy = kListGlassY, sh = kListH - 30;
        lcd.setForeColor(mix(kPanel, kText, 0.15f));
        lcd.fillRect(sx, sy, 5, sh);
        if (count_ <= kRows) return;
        const int16_t th = (int16_t)((sh * kRows) / count_);
        const int16_t ty = sy + (int16_t)(((uint32_t)(sh - th) * top_) / (count_ - kRows));
        lcd.setForeColor(kText);
        lcd.fillRect(sx, ty, 5, (th < 8) ? 8 : th);
    };

    keyboard_disable();
    if (full_ || (it != browseInstTop)) {   // folder names for the visible rows
        for (uint8_t r = 0; r < kRows; r++) {
            const uint16_t k = (uint16_t)(it + r);
            if (k < instLibrarySize) browse_readName("System/Data/Inst.lib", k, browseInstName[r]); else browseInstName[r][0] = 0;
            cutExt(browseInstName[r]);
        }
        browseInstTop = it;
        memset(browseDrawn, 0xFF, kRows);
        if (full_) panel(kFolderX, kFolderW, "FOLDER", "LEFT / RIGHT");   // (scrolling repaints just the rows)
        scroll(kFolderX, kFolderW, it, instLibrarySize);
    }
    if (full_ || (st != browseSmpTop) || (browseListInst != si)) {   // sound names for the visible rows
        for (uint8_t r = 0; r < kRows; r++) {
            const uint16_t k = (uint16_t)(st + r);
            if ((si >= 0) && (k < nS)) browse_readName(L.instSelectedData.fileName, k, browseSmpName[r]); else browseSmpName[r][0] = 0;
            cutExt(browseSmpName[r]);
        }
        browseSmpTop = st;
        browseListInst = si;
        memset(browseDrawn + kRows, 0xFF, kRows);
        if (full_) panel(kSoundX, kSoundW, "", "UP / DOWN");
        scroll(kSoundX, kSoundW, st, nS);
    }
    if (full_ || (scr.sideKey != fnv(fnv(kFnv0, (uint32_t)ss), nS))) {   // the title, with where you are in the folder (written over in place)
        scr.sideKey = fnv(fnv(kFnv0, (uint32_t)ss), nS);
        if (ss >= 0) snprintf(t, sizeof(t), "SOUND  %u OF %u", (unsigned)(ss + 1), (unsigned)nS);
        else snprintf(t, sizeof(t), "SOUND");
        char padT[32];
        snprintf(padT, sizeof(padT), "%-22.22s", t);
        text(lcd, padT, kSoundX + 12, kListY + 7, FONT_07x09, kLabel, kPanel, LEFT, 22);
    }
    keyboard_enable();

    // rows: drawn only when what they show changes
    for (uint8_t c = 0; c < 2; c++) {
        const int16_t x = (c == 0) ? kFolderX : kSoundX, w = (c == 0) ? kFolderW : kSoundW;
        const int16_t gx = x + 8, gw = w - 24;
        const uint8_t cols = (uint8_t)((gw - 20) / 12);
        for (uint8_t r = 0; r < kRows; r++) {
            const uint16_t k = (uint16_t)(((c == 0) ? it : st) + r);
            const char* nm = (c == 0) ? browseInstName[r] : browseSmpName[r];
            const bool sel = (c == 0) ? ((int16_t)k == si) : ((int16_t)k == ss);
            const bool cur = (c == 0) ? ((int16_t)k == L.instLoaded) : ((si == L.instLoaded) && ((int16_t)k == L.sampleLoaded));
            const uint8_t dk = (uint8_t)((nm[0] ? 1 : 0) | (sel ? 2 : 0) | (cur ? 4 : 0) | ((k & 0x1F) << 3));
            uint8_t& dd = browseDrawn[c * kRows + r];
            if (dd == dk) continue;
            const bool repaint = (dd == 0xFF) || ((dd & 2) != (dk & 2)) || !nm[0];   // the bar comes or goes
            dd = dk;
            const int16_t ry = kListGlassY + 4 + r * kRowH;
            if (repaint) {
                lcd.setForeColor(kGlass);
                lcd.fillRect(gx + 2, ry - 1, gw - 4, kRowH - 2);
                if (!nm[0]) continue;
                if (sel) fillRRect(lcd, gx + 4, ry, gw - 8, 24, 3, kInk);
            }
            // the whole row's dots, unlit ones in the background colour: it writes over the old name in place
            char row[48];
            snprintf(row, sizeof(row), "%c%-40s", cur ? kGlyphPlay : ' ', nm);
            const RGB16Color bgc = sel ? kInk : kGlass;
            dots(lcd, row, gx + 6, ry + 5, 2, 2, sel ? kGlass : kInk, bgc, 0, cols);
        }
    }
}

void Controller::db_drawSoundChips(bool full_) {
    /// @brief The 10 pads along the bottom: each one's character, number and what's on it.
    const uint8_t f = (uint8_t)selectedLayerNum;
    for (uint8_t l = 0; l < kPads; l++) {
        char name[24];
        db_padName(l, name, sizeof(name));
        const bool sleeping = liveSilent(l);
        const uint32_t key = fnvs(fnv(fnv(kFnv0, l == f), sleeping), name);
        if (!full_ && (key == scr.chipKey[l])) continue;
        scr.chipKey[l] = key;
        const int16_t x = chipX(l);
        const RGB16Color tint = mix(kBg, kCritterColor[l], (l == f) ? 0.30f : 0.10f);
        fillRRect(lcd, x + 1, kChipY, 89, kChipH, 6, tint);
        Pose p{};
        p.shape = l;
        p.cx = x + 18;
        p.ground = kChipY + 34;
        p.scale = 1.3f;
        p.sx = p.sy = 1.0f;
        p.sleep = sleeping || !name[0];
        p.shut = p.sleep;
        Bg bg{};
        bg.base = tint;
        drawCritter(lcd, p, x + 6, x + 30, kChipY + 12, kChipY + 33, bg);
        char n[4];
        snprintf(n, sizeof(n), "%02u", (unsigned)(l + 1));
        text(lcd, n, x + 34, kChipY + 6, FONT_07x09, (l == f) ? kHot : kLabel, tint);
        text(lcd, name[0] ? name : "EMPTY", x + 34, kChipY + 22, FONT_05x07, name[0] ? kText : kDim, tint, LEFT, 9);
    }
}

#endif  // DB1200_BUILD
