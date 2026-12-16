// DB1200 build: the frame every DB1200 screen shares, and how a DB1200 screen owns the display.
// Compiles to nothing in the main firmware (no DB1200_BUILD).
//
// While HOME (the main screen), SOUND (sound assign), INST (a pad's page) or CHOP (chop by ear) is up, the DB1200 screen owns all 960 x 540
// pixels (Lcd::dbOwn): everything the stock firmware draws is dropped, so nothing of the old look
// shows through or overlaps. The stock menus still "draw" their knob boxes as they always do; their
// texts (name, value, unit) are caught here and shown in the DB1200's own knob boxes, so every menu's
// knobs read right without a per-menu redraw. Leaving for any other page puts the stock screen back.
//
//   y   0..25   status line: DB1200, the focused pad, segment + transport, project, CPU
//   y  30..95   PAGE tab | knob boxes 1-4 | SEGMENT tab
//   y 104..447  the screen's own (HOME / SOUND / INST)
//   y 452..517  BANK tab | knob boxes 5-8 | PAD tab
#ifdef DB1200_BUILD

#include "Db1200Draw.h"

namespace db {
__attribute__((section(".RAM_D2"))) Screen scr;
}  // namespace db

namespace db {

// ---- 5 x 7 characters ---------------------------------------------------------------------------

namespace {
const uint8_t kOwnGlyph[3][7] = {
    {0b01000, 0b01100, 0b01110, 0b01111, 0b01110, 0b01100, 0b01000},
    {0b00000, 0b01110, 0b11111, 0b11111, 0b11111, 0b01110, 0b00000},
    {0b00000, 0b11111, 0b11111, 0b11111, 0b11111, 0b11111, 0b00000}};
const uint8_t kFontMap[128] = {
    52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52, 52,
    52, 52, 52, 51, 52, 50, 52, 39, 52, 52, 52, 52, 52, 38, 41, 37, 40, 36, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 42, 52,
    43, 52, 44, 49, 52, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34,
    35, 45, 52, 46, 52, 47, 52, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32,
    33, 34, 35, 52, 48, 52, 52, 52};
}  // namespace

uint8_t glyphRow(char c_, uint8_t r_) {
    if ((c_ >= kGlyphPlay) && (c_ <= kGlyphStop)) return kOwnGlyph[c_ - kGlyphPlay][r_];
    const uint8_t u = (uint8_t)c_;
    return (uint8_t)kFontData_05x07[(u < 128) ? kFontMap[u] : 52][r_];
}

// ---- primitives -------------------------------------------------------------------------------------

void fillRRect(Lcd& l_, int16_t x_, int16_t y_, int16_t w_, int16_t h_, int16_t r_, RGB16Color c_) {
    if ((w_ <= 0) || (h_ <= 0)) return;
    if (r_ * 2 > w_) r_ = w_ / 2;
    if (r_ * 2 > h_) r_ = h_ / 2;
    l_.setForeColor(c_);
    if (r_ <= 0) { l_.fillRect(x_, y_, w_, h_); return; }
    l_.fillRect(x_, y_ + r_, w_, h_ - 2 * r_);
    for (int16_t i = 0; i < r_; i++) {   // the rounded top and bottom rows
        const float d = (float)(r_ - i) - 0.5f;
        const int16_t in = (int16_t)((float)r_ - sqrtf((float)(r_ * r_) - d * d) + 0.5f);
        l_.fillRect(x_ + in, y_ + i, w_ - 2 * in, 1);
        l_.fillRect(x_ + in, y_ + h_ - 1 - i, w_ - 2 * in, 1);
    }
}

uint16_t dots(Lcd& l_, const char* t_, int16_t x_, int16_t y_, uint8_t pitch_, uint8_t dot_, RGB16Color on_, RGB16Color off_, uint8_t align_, uint8_t cols_) {
    uint16_t n = (uint16_t)strlen(t_);
    if (cols_ && (n > cols_)) n = cols_;
    if (n == 0) return 0;
    const uint16_t w = (uint16_t)(n * pitch_ * 6 - pitch_);
    if (align_ == 2) x_ -= w;
    else if (align_ == 1) x_ -= w / 2;
    const bool ghosts = (off_ != on_);
    for (uint16_t c = 0; c < n; c++) {
        const int16_t cx = x_ + c * pitch_ * 6;
        for (uint8_t y = 0; y < 7; y++) {
            const uint8_t bits = glyphRow(t_[c], y);
            for (uint8_t x = 0; x < 5; x++) {
                const bool lit = bits & (0x10 >> x);
                if (!lit && !ghosts) continue;
                l_.setForeColor(lit ? on_ : off_);
                l_.fillRect(cx + x * pitch_, y_ + y * pitch_, dot_, dot_);
            }
        }
    }
    return w;
}

void text(Lcd& l_, const char* t_, int16_t x_, int16_t y_, LcdFont f_, RGB16Color fg_, RGB16Color bg_, LcdAlign a_, uint16_t maxLen_) {
    uint16_t n = (uint16_t)strlen(t_);
    if (n > maxLen_) n = maxLen_;
    if (n == 0) return;
    l_.setFont(f_);
    l_.setSpacing(1);
    l_.setAlignment(a_);
    l_.setForeColor(fg_);
    l_.setBackColor(bg_);
    l_.sansForce = (f_ == FONT_10x14) || (f_ == FONT_14x18);
    l_.drawText(t_, n, x_, y_);
    l_.sansForce = false;
    l_.setAlignment(LEFT);
}

bool inShape(uint8_t s_, float u_, float v_) {
    /// @brief The characters' bodies, 24 units across, centre (0, 0), bottom near v = 12.
    const float au = fabsf(u_), av = fabsf(v_);
    switch (s_) {
        case 0: return u_ * u_ + v_ * v_ <= 144.0f;                                         // ball
        case 1: return (au <= 11.0f) && (av <= 11.0f);                                      // box
        case 2: return (v_ >= -12.0f) && (v_ <= 11.5f) && (au <= (v_ + 12.0f) * 0.55f);    // tent
        case 3: return au + av <= 13.0f;                                                    // diamond
        case 4: return (v_ <= 11.5f) && (u_ * u_ + (v_ - 11.5f) * (v_ - 11.5f) <= 182.0f); // dome
        case 5: return (au <= 8.0f) && ((av <= 4.0f) || (u_ * u_ + (av - 4.0f) * (av - 4.0f) <= 64.0f));   // capsule
        case 6: return (au <= 11.0f) && (av <= 11.0f) && (au + av <= 15.5f);               // octagon
        case 7: return ((au <= 5.5f) && (av <= 12.0f)) || ((av <= 5.5f) && (au <= 12.0f)); // plus
        case 8: return (v_ >= -10.0f) && (v_ <= 11.5f) && (au <= 7.5f + (v_ + 10.0f) * 0.25f);   // bucket
        default: return (u_ * u_) * (1.0f / 169.0f) + ((v_ - 3.0f) * (v_ - 3.0f)) * (1.0f / 81.0f) <= 1.0f;   // bean
    }
}

void drawCritter(Lcd& l_, const Pose& p_, int16_t x0_, int16_t x1_, int16_t y0_, int16_t y1_, const Bg& bg_) {
    constexpr int16_t kMaxRows = 140;
    if (y1_ - y0_ + 1 > kMaxRows) y1_ = y0_ + kMaxRows - 1;
    const int16_t rows = y1_ - y0_ + 1;
    if ((rows <= 0) || (x1_ < x0_)) return;
    const RGB16Color body = p_.sleep ? mix(0x0000, kCritterColor[p_.shape % kPads], 0.4f) : kCritterColor[p_.shape % kPads];
    const float baseY = (float)(p_.ground - 1) - p_.hop;     // the body's bottom row
    const float isx = p_.scale / p_.sx, isy = p_.scale / p_.sy;
    const float grow = 12.0f / (12.0f + 2.2f * p_.scale);  // the outline: about 2 px round the body
    RGB16Color col[kMaxRows];
    for (int16_t x = x0_; x <= x1_; x++) {
        const float u = (float)(x - p_.cx) * isx;
        for (int16_t r = 0; r < rows; r++) {
            const int16_t y = y0_ + r;
            RGB16Color c = bg_.base;
            for (uint8_t k = 0; k < bg_.n; k++) {
                const BgRect& b = bg_.r[k];
                if ((x >= b.x) && (x < b.x + b.w) && (y >= b.y) && (y < b.y + b.h)) c = b.c;
            }
            const float v = 12.0f + ((float)y - baseY) * isy;
            if (inShape(p_.shape, u, v)) {
                c = body;
                const float eu = fabsf(fabsf(u) - 4.2f), ev = fabsf(v - 2.0f);
                if ((eu <= 1.5f) && (ev <= (p_.shut ? 0.6f : 1.9f))) c = kEye;
            } else if (p_.outline && inShape(p_.shape, u * grow, v * grow)) {
                c = kBg;
            }
            col[r] = c;
        }
        l_.drawColumn((uint16_t)x, (uint16_t)y0_, (uint16_t)rows, col);
    }
}

void dotColumn(Lcd& l_, int16_t x_, int16_t y0_, int16_t h_, RGB16Color bg_, const RGB16Color* dot_, uint8_t n_, int16_t dy_) {
    constexpr int16_t kMax = 120;
    if (h_ > kMax) h_ = kMax;
    if (h_ <= 0) return;
    RGB16Color col[kMax];
    for (int16_t r = 0; r < h_; r++) col[r] = bg_;
    for (uint8_t i = 0; i < n_; i++) {
        const int16_t y = dy_ + 4 * i;
        for (int16_t k = 0; k < 3; k++) if ((y + k >= 0) && (y + k < h_)) col[y + k] = dot_[i];
    }
    for (int16_t k = 0; k < 3; k++) l_.drawColumn((uint16_t)(x_ + k), (uint16_t)y0_, (uint16_t)h_, col);
    for (int16_t r = 0; r < h_; r++) col[r] = bg_;
    l_.drawColumn((uint16_t)(x_ + 3), (uint16_t)y0_, (uint16_t)h_, col);
}

namespace {
inline uint32_t rnd() {
    scr.rand = scr.rand * 1664525u + 1013904223u;
    return scr.rand >> 8;
}
}  // namespace

Pose padPose(uint8_t l_, uint32_t now_, bool sleeping_) {
    Pose p{};
    p.shape = l_;
    p.hop = scr.hop[l_];
    p.sx = 1.0f;
    p.sy = 1.0f;
    const uint32_t since = now_ - scr.landTick[l_];
    if ((p.hop > 0.0f) && (scr.hopV[l_] > 200.0f)) { p.sx = 0.9f; p.sy = 1.14f; }   // going up fast: stretched
    else if ((p.hop <= 0.0f) && (since < 110)) {                                    // just landed: squashed
        const float t = (float)since / 110.0f;
        p.sy = 0.72f + 0.28f * t;
        p.sx = 1.22f - 0.22f * t;
    }
    if (!sleeping_ && ((int32_t)(now_ - scr.blinkTick[l_]) > 140)) scr.blinkTick[l_] = now_ + 1800 + (rnd() % 5200);
    const bool blink = (int32_t)(now_ - scr.blinkTick[l_]) >= 0;
    p.sleep = sleeping_;
    p.shut = sleeping_ || blink || (p.hop > 3.0f);          // shut while blinking and in the air (happy)
    p.outline = true;
    return p;
}

// ---- the knob texts the stock menus draw ---------------------------------------------------------

namespace {
void put(char* d_, uint8_t n_, const char* t_, uint16_t len_) {
    while (len_ && (*t_ == ' ')) { t_++; len_--; }
    while (len_ && (t_[len_ - 1] == ' ')) len_--;
    if (len_ > n_ - 1) len_ = n_ - 1;
    for (uint16_t i = 0; i < len_; i++) {
        const char c = t_[i];
        d_[i] = ((c >= 'a') && (c <= 'z')) ? (char)(c - 32) : c;   // the dot font is capitals
    }
    d_[len_] = 0;
}

void catchText(const char* t_, uint16_t len_, uint16_t x_, uint16_t y_) {
    /// @brief Lcd::dbText: a text the stock firmware drew while a DB1200 screen owns the display.
    if ((x_ == kMenuIconLeftX) && (y_ == kMenuIconLeftY)) { put(scr.menuWord, sizeof(scr.menuWord), t_, len_); return; }
    uint8_t row;
    if ((y_ == kMenuHeaderY[0]) || (y_ == kMenuSignBoxY[0]) || (y_ == kMenuDataY[0])) row = 0;
    else if ((y_ == kMenuHeaderY[4]) || (y_ == kMenuSignBoxY[4]) || (y_ == kMenuDataY[4])) row = 4;
    else return;
    int8_t k = -1;
    for (uint8_t c = 0; c < 4; c++)
        if ((x_ >= kMenuLineX[c]) && (x_ < kMenuLineX[c] + 175)) k = (int8_t)(row + c);
    if (k < 0) return;
    Knob& kb = scr.knob[k];
    if (y_ == kMenuHeaderY[k]) {
        if (x_ == kMenuHeaderX[k]) put(kb.label, sizeof(kb.label), t_, len_);
        else put(kb.tag, sizeof(kb.tag), t_, len_);
    } else if (y_ == kMenuSignBoxY[k]) {
        put(kb.unit, sizeof(kb.unit), t_, len_);
    } else if (x_ == kMenuDataX[k]) {
        put(kb.value, sizeof(kb.value), t_, len_);
    }
}

// a few stock knob names read better as the DB1200 says them
const char* knobName(const char* l_) {
    static const char* const kFrom[] = {"INST", "SAMPLE", "RESOLUTION", "QUANTIZE", "SP FILTER", "45 RPM", "DIRECTION", "PROBABILITY"};
    static const char* const kTo[] = {"FOLDER", "SOUND", "DECAY", "AUTO-COR", "CHANNEL", "SPEED", "PLAY", "CHANCE"};
    for (uint8_t i = 0; i < 8; i++)
        if (strcmp(l_, kFrom[i]) == 0) return kTo[i];
    return l_;
}
}  // namespace

}  // namespace db

using namespace db;

// ---- owning the display -------------------------------------------------------------------------

bool Controller::db_ownWanted() const {
    return ((page == PAGE_MAIN) && db_mainShown()) || (page == PAGE_BROWSE) || (page == PAGE_SP) || (page == PAGE_EAR);
}

void Controller::db_frameSync() {
    /// @brief Called before a page draws (and every main loop): take the display, or give it back.
    const bool want = db_ownWanted();
    if (want && !scr.own) {
        scr.own = 1;
        scr.full = 1;
        scr.refill = 1;
        scr.mode = 0xFF;
        lcd.dbText = &catchText;
        lcd.dbOwn = true;
    } else if (!want && scr.own) {
        db_ownRelease();
    }
}

void Controller::db_ownRelease() {
    /// @brief Give the display back: the stock screen is drawn whole again (images, menu, tabs).
    scr.own = 0;
    scr.shown = 0;
    lcd.dbOwn = false;
    lcd.dbPass = false;
    lcd.dbText = nullptr;
    const LcdFont font = lcd.getFont();
    const LcdAlign align = lcd.getAlignment();
    const uint16_t spacing = lcd.getSpacing();
    lcd.setProtect(false);
    lcd.setBackColor(BLACK);
    lcd.clearRect(0, 0, kLCD_HEIGHT, kLCD_WIDTH);
    lcd_drawPage(false);
    if (page != PAGE_NONE) {   // as page_open does over the stock screen
        lcd.setBackColor(BLACK);
        lcd.clearRect(kImageMenuAX + kPageMfpImageX, kImageMenuAY + kPageMfpImageRow, kPageMfpWidth, kPageMfpHeight);
        if (kMainView) lcd.clearRect(kPlayX - 6, kPlayY - 6, kPlayWidth + 8, 13);
    }
    lcd_drawMenuIcon(menu);
    lcd_drawSongBankTab(activeSongBank, false);
    lcd_drawMeasureBar();
    for (uint8_t i = 0; i < kEncoderSize; i++) lcd_drawEncoderBox(i);
    if (preMenu == menu) lcd_transitionSelect();
    if ((menu == LAYER_INST_0_MENU) || (menu == LAYER_INST_1_MENU) || (menu == LAYER_INST_2_MENU)) {
        if ((selectedLayerNum >= 0) && (selectedLayerNum < kLayerLibrarySize)) lcd_drawLayerTab(selectedLayerNum);
    }
    perform_restoreKnobs();   // the menu's knob boxes (protection back on after)
    stripSig = 0;   // the song overview strip under the knobs is drawn whole again
    pageFullRedraw = true;
    lcd.setFont(font);
    lcd.setAlignment(align);
    lcd.setSpacing(spacing);
    if (page != PAGE_NONE) lcd.setProtect(true, kPageX, kPageY, kPageWidth, kPageHeight);
}

void Controller::db_refillKnobs() {
    /// @brief Catch the current menu's knob texts again (a new menu, drum or LFO).
    memset((void*)scr.knob, 0, sizeof(scr.knob));
    scr.menuWord[0] = 0;
    const LcdFont font = lcd.getFont();
    const LcdAlign align = lcd.getAlignment();
    const bool prot = lcd.getProtect(), pass = lcd.dbPass;
    lcd.dbPass = false;   // the stock drawing is caught, not drawn
    perform_restoreKnobs();
    lcd_drawMenuLabel(menu, -1);
    if (page == PAGE_SP) {   // INST: knobs 3-4 are CHANNEL and SPEED (the SP page's)
        memset((void*)&scr.knob[2], 0, 2 * sizeof(Knob));
        sp_drawKnobs();
        db_rowFillKnobs();   // knobs 5-8 on SLICE / ENV / FEEL (Db1200Rows.cpp)
    }
    if (page == PAGE_EAR) {   // CHOP: knobs 1-4 are START, END, SLIDE, LOOP (chop by ear's)
        memset((void*)&scr.knob[0], 0, 4 * sizeof(Knob));
        ear_drawKnobs();
    }
    lcd.dbPass = pass;
    lcd.setFont(font);
    lcd.setAlignment(align);
    if (!prot) lcd.setProtect(false);
    for (uint8_t k = 0; k < kKnobs; k++) scr.knobKey[k] = 0;
    scr.tabKey[0] = 0;
}

uint8_t Controller::db_focusPad() const {
    if ((page == PAGE_BROWSE) || (page == PAGE_SP) || (page == PAGE_EAR)) return ((selectedLayerNum >= 0) && (selectedLayerNum < kLayerLibrarySize)) ? (uint8_t)selectedLayerNum : 0;
    if (lastPadLayer < kLayerLibrarySize) return lastPadLayer;
    return ((selectedLayerNum >= 0) && (selectedLayerNum < kLayerLibrarySize)) ? (uint8_t)selectedLayerNum : 0;
}

void Controller::db_padName(uint8_t l_, char* out_, uint8_t n_) {
    /// @brief The drum's name as the screens show it ("" when the pad has no sound).
    const Layer& L = layerLibrary[l_];
    char name[24];
    memcpy(name, L.instLoadedData.nameShortL, 12);
    name[12] = 0;
    for (int8_t k = 11; (k >= 0) && (name[k] == ' '); k--) name[k] = 0;
    const char* nm = name;
    while (*nm == ' ') nm++;
    if (name_get(l_, name)) nm = name;
    if ((*nm == 0) || (*nm == '-') || !L.samplePlay) nm = "";
    snprintf(out_, n_, "%s", nm);
    for (char* p = out_; *p; p++)
        if ((*p >= 'a') && (*p <= 'z')) *p = (char)(*p - 32);
}

// ---- the frame ------------------------------------------------------------------------------------

bool Controller::db_drawFrame(uint8_t mode_) {
    /// @brief Status line, knob boxes and tabs. Called by HOME / SOUND (protection already off).
    Pass pass(lcd);
    const uint32_t now = HAL_GetTick();
    const uint32_t mk = fnv(fnv(fnv(fnv(fnv(kFnv0, menu), (uint8_t)selectedLayerNum), (uint8_t)selectedLfoNum), activeEncoderBank), page);
    if (mk != scr.menuKey) { scr.menuKey = mk; scr.refill = 1; }
    if (mode_ != scr.mode) { scr.mode = mode_; scr.full = 1; }
    pageFullRedraw = false;   // (the stock code asks for it a lot; a DB1200 screen redraws only what changed)
    if (scr.refill) { scr.refill = 0; db_refillKnobs(); }
    if (scr.full) {
        lcd.setBackColor(BLACK);
        lcd.clearRect(0, 0, kLCD_HEIGHT, kLCD_WIDTH);
        scr.statusKey = 0;
        scr.sideKey = 0;
        for (uint8_t k = 0; k < kKnobs; k++) scr.knobKey[k] = 0;
        for (uint8_t t = 0; t < 4; t++) scr.tabKey[t] = 0;
    }
    // the knob turned last lights its box for a while
    for (uint8_t k = 0; k < kKnobs; k++) {
        const uint32_t m = encoder[k].millisCurrent;
        if (m != scr.encSeen[k]) {
            if (scr.encSeen[k] != 0) { scr.hotKnob = (int8_t)k; scr.hotTick = now; }
            scr.encSeen[k] = m;
        }
    }
    if ((scr.hotKnob >= 0) && (now - scr.hotTick > 2500)) scr.hotKnob = -1;
    if (now - scr.cpuTick >= 500) { scr.cpuTick = now; scr.cpuPct = (uint8_t)(cpuLoad * 100.0f + 0.5f); }

    db_drawStatus();
    for (uint8_t k = 0; k < kKnobs; k++) db_drawKnob(k);
    db_drawTabs(mode_);
    const bool full = scr.full;
    scr.full = 0;
    return full;
}

void Controller::db_drawStatus() {
    const uint8_t f = db_focusPad();
    char name[24];
    db_padName(f, name, sizeof(name));
    const uint8_t tr = recordActive ? 2 : (playActive ? 1 : 0);
    uint32_t key = fnv(fnv(fnv(fnv(fnv(fnv(kFnv0, f), tr), activeSongBank), songMode), (uint32_t)currentFileNum), projectDirty);
    key = fnv(fnvs(key, name), scr.cpuPct / 5);
    if (key == scr.statusKey) return;
    const bool all = (scr.statusKey == 0);
    scr.statusKey = key;
    lcd.setBackColor(BLACK);
    if (all) dots(lcd, "DB1200", 22, 6, 2, 2, kHot, kHot);
    // every field is written over in place, at a fixed width (no clearing: no flicker)
    // the focused pad: its character and name
    Bg bg{};
    bg.base = kBg;
    Pose p{};
    p.shape = f;
    p.cx = 112;
    p.ground = 23;
    p.scale = 24.0f / 18.0f;
    p.sx = p.sy = 1.0f;
    drawCritter(lcd, p, 102, 122, 2, 22, bg);
    char t[40];
    snprintf(t, sizeof(t), "%02u %-13.13s", (unsigned)(f + 1), name[0] ? name : "EMPTY");
    text(lcd, t, 128, 6, FONT_10x14, name[0] ? kHot : kDim, kBg, LEFT, 16);
    // segment and transport
    if (songMode) snprintf(t, sizeof(t), "SONG ");
    else snprintf(t, sizeof(t), "SEG %u", (unsigned)(activeSongBank + 1));
    text(lcd, t, 330, 6, FONT_10x14, kLabel, kBg);
    const RGB16Color tc = (tr == 2) ? kHot : ((tr == 1) ? kGood : kDim);
    lcd.setForeColor(kBg);
    lcd.fillRect(398, 6, 14, 14);
    lcd.setForeColor(tc);
    if (tr == 1) lcd.fillTriangle(400, 8, 400, 18, 409, 13);
    else if (tr == 2) lcd.fillCircle(405, 13, 5);
    else lcd.fillRect(400, 8, 10, 10);
    text(lcd, (tr == 2) ? "REC " : ((tr == 1) ? "PLAY" : "STOP"), 416, 6, FONT_10x14, tc, kBg);
    // project
    char pr[24];
    if (currentFileNum >= 0) snprintf(pr, sizeof(pr), "PROJECT FILE_%03d%s", currentFileNum + 1, projectDirty ? " *" : "");
    else snprintf(pr, sizeof(pr), "PROJECT NEW%s", projectDirty ? " *" : "");
    snprintf(t, sizeof(t), "%-18.18s", pr);
    text(lcd, t, 560, 6, FONT_10x14, kLabel, kBg, LEFT, 18);
    snprintf(pr, sizeof(pr), "CPU %u%%", (unsigned)scr.cpuPct);
    snprintf(t, sizeof(t), "%8s", pr);
    text(lcd, t, 938, 6, FONT_10x14, (scr.cpuPct > 85) ? kHot : kDim, kBg, RIGHT);
}

void Controller::db_drawKnob(uint8_t k_) {
    const Knob& kb = scr.knob[k_];
    const bool hot = (scr.hotKnob == (int8_t)k_);
    const bool used = (encoder[k_].function != ENC_FNC_NONE) || kb.label[0] || kb.value[0];
    // INST: the row these knobs are on (EDIT: 1-4 the chop, 5-8 the envelope)
    const uint8_t rowTag = (page != PAGE_SP) ? 0 : ((k_ >= 4) ? (uint8_t)(env.row + 1) : ((env.row == kRowEdit) ? (uint8_t)(kRowCount + 1) : 0));
    uint32_t key = fnv(fnv(fnv(kFnv0, hot), used), rowTag);
    key = fnvs(fnvs(fnvs(fnvs(key, kb.label), kb.tag), kb.unit), kb.value);
    if (key == scr.knobKey[k_]) return;
    const bool all = (scr.knobKey[k_] == 0);
    scr.knobKey[k_] = key;

    const int16_t x = kKnobX0 + (k_ & 3) * kKnobPitch, y = (k_ < 4) ? kKnobTopY : kKnobBotY;
    const RGB16Color kc = kKnobColor[k_ & 3];
    const int16_t gx = x + 10, gy = y + 32, gw = kKnobW - 20, gh = 24;
    if (all) {
        fillRRect(lcd, x, y, kKnobW, kKnobH, 6, kPanel);
    } else {   // just the parts that change
        lcd.setForeColor(kPanel);
        lcd.fillRect(x + 30, y + 4, kKnobW - 36, 22);
    }
    // the knob's number in its colour
    char n[2] = {(char)('1' + k_), 0};
    lcd.setForeColor(used ? kc : kLine);
    lcd.fillCircle(x + 16, y + 16, 10);
    text(lcd, n, x + 16, y + 9, FONT_10x14, kBg, used ? kc : kLine, CENTER);
    // name (and a tag, if the menu put one in the box)
    text(lcd, knobName(kb.label), x + 32, y + 9, FONT_10x14, used ? kLabel : kLine, kPanel, LEFT, rowTag ? 7 : 11);
    if (rowTag) {
        static constexpr const char* kRowTag[kRowCount + 1] = {"VOICE", "ENV", "FEEL", "SLICE"};
        fillRRect(lcd, x + kKnobW - 56, y + 6, 50, 16, 3, kHot);
        text(lcd, kRowTag[(rowTag - 1) % (kRowCount + 1)], x + kKnobW - 31, y + 10, FONT_05x07, kBg, kHot, CENTER);
    } else if (kb.tag[0]) text(lcd, kb.tag, x + kKnobW - 8, y + 11, FONT_07x09, kDim, kPanel, RIGHT, 6);
    // the value on the green glass
    fillRRect(lcd, gx, gy, gw, gh, 3, used ? kGlass : mix(kPanel, kGlass, 0.25f));
    char v[24];
    if (kb.unit[0] && kb.value[0]) {
        const bool sym = (kb.unit[1] == 0) && !(((kb.unit[0] >= 'A') && (kb.unit[0] <= 'Z')));
        snprintf(v, sizeof(v), sym ? "%s%s" : "%s %s", kb.value, kb.unit);
    } else snprintf(v, sizeof(v), "%s", kb.value[0] ? kb.value : kb.unit);
    char pad[16];
    snprintf(pad, sizeof(pad), "%11.11s", v);
    if (used) dots(lcd, pad, gx + gw - 6, gy + 5, 2, 2, kInk, kGhost, 2, 11);
    // under the glass: lit while it is the knob you just turned
    lcd.setForeColor(hot ? kc : mix(kPanel, kc, 0.22f));
    lcd.fillRect(gx, gy + gh + 4, gw, 3);
}

void Controller::db_drawTabs(uint8_t mode_) {
    char t[24];
    // PAGE (top left): the screen, and whose knobs these are
    {
        const uint32_t key = fnvs(fnv(kFnv0, mode_ + 1), scr.menuWord);
        if (key != scr.tabKey[0]) {
            scr.tabKey[0] = key;
            fillRRect(lcd, kTabLX, kKnobTopY, kTabW, kKnobH, 6, kPanel);
            text(lcd, "PAGE", kTabLX + kTabW / 2, kKnobTopY + 5, FONT_07x09, kLabel, kPanel, CENTER);
            static const char* const kWord[4] = {"HOME", "SOUND", "INST", "CHOP"};
            const char* w = kWord[(mode_ < 4) ? mode_ : 0];
            dots(lcd, w, kTabLX + kTabW / 2, kKnobTopY + 19, 3, 2, kHot, mix(kPanel, kHot, 0.12f), 1);
            snprintf(t, sizeof(t), "KNOBS %s", scr.menuWord);
            text(lcd, t, kTabLX + kTabW / 2, kKnobTopY + 50, FONT_05x07, kDim, kPanel, CENTER, 16);
        }
    }
    // SEGMENT (top right)
    {
        const uint32_t key = fnv(fnv(kFnv0, activeSongBank), songMode);
        if (key != scr.tabKey[1]) {
            scr.tabKey[1] = key;
            fillRRect(lcd, kTabRX, kKnobTopY, kTabW, kKnobH, 6, kPanel);
            text(lcd, songMode ? "SONG" : "SEGMENT", kTabRX + kTabW / 2, kKnobTopY + 5, FONT_07x09, kLabel, kPanel, CENTER);
            snprintf(t, sizeof(t), "%u", (unsigned)(activeSongBank + 1));
            dots(lcd, t, kTabRX + kTabW / 2, kKnobTopY + 22, 4, 3, kText, mix(kPanel, kText, 0.1f), 1);
        }
    }
    // BANK (bottom left): the pad bank, in its colour
    {
        const uint32_t key = fnv(kFnv0, liveBank);
        if (key != scr.tabKey[2]) {
            scr.tabKey[2] = key;
            const RGB16Color c = kBankSquare[liveBank % kPadBankCount];
            fillRRect(lcd, kTabLX, kKnobBotY, kTabW, kKnobH, 6, c);
            text(lcd, "BANK", kTabLX + kTabW / 2, kKnobBotY + 5, FONT_07x09, kBankText, c, CENTER);
            t[0] = (char)('A' + (liveBank % kPadBankCount));
            t[1] = 0;
            dots(lcd, t, kTabLX + kTabW / 2, kKnobBotY + 20, 5, 4, kBankText, kBankText, 1);
        }
    }
    // PAD (bottom right): the focused pad, in its character's colour
    {
        const uint8_t f = db_focusPad();
        const uint32_t key = fnv(kFnv0, f);
        if (key != scr.tabKey[3]) {
            scr.tabKey[3] = key;
            fillRRect(lcd, kTabRX, kKnobBotY, kTabW, kKnobH, 6, kPanel);
            text(lcd, "PAD", kTabRX + kTabW / 2, kKnobBotY + 5, FONT_07x09, kLabel, kPanel, CENTER);
            snprintf(t, sizeof(t), "%02u", (unsigned)(f + 1));
            dots(lcd, t, kTabRX + kTabW / 2, kKnobBotY + 22, 4, 3, kCritterColor[f], mix(kPanel, kCritterColor[f], 0.12f), 1);
        }
    }
}

#endif  // DB1200_BUILD
