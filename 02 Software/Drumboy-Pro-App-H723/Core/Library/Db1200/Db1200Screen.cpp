// DB1200 build, step 5: the display. Compiles to nothing in the main firmware (no DB1200_BUILD).
//
// The main screen (the page area, 920 x 320) becomes the DB1200's own:
//   - LCD     two lines of 20 characters on a backlit-green dot-matrix panel, like the SP's 2 x 16.
//             Line 1: transport, segment, BAR.BEAT / bars, tempo. Line 2: the last pad you played,
//             its name, DECAY and output channel.
//   - INFO    beside it: SWING, AUTO-CORRECT, TAP / REPEAT, time signature.
//   - METERS  one LED ladder per pad (after its output filter) and the output, L and R, with peak hold.
//   - STRIP   each pad has a little character under its meter that hops when the pad plays (higher
//             for a harder hit), squashes when it lands and blinks now and then; a muted pad's
//             sleeps. A ball bounces on every beat over the output meter, and a ruler under the
//             ground lights the sixteenth the playhead is on.
// Everything is drawn in pieces: only what changed, so a frame stays short. State: db::scr, in
// RAM_D2 (RAM_D1 is full). Static locals would land in RAM_D1, so there are none here.
#ifdef DB1200_BUILD

#include "Controller.h"
#include "Db1200.h"

static_assert(db::kPads == kLayerLibrarySize, "one DB1200 meter and character per pad");

namespace db {
__attribute__((section(".RAM_D2"))) Screen scr;
}  // namespace db

namespace {

using db::scr;

constexpr RGB16Color rgb(uint8_t r_, uint8_t g_, uint8_t b_) {
    return (RGB16Color)(((r_ >> 3) << 11) | ((g_ >> 2) << 5) | (b_ >> 3));
}
inline RGB16Color mix(RGB16Color a_, RGB16Color b_, float t_) {
    const int ar = (a_ >> 11) & 0x1F, ag = (a_ >> 5) & 0x3F, ab = a_ & 0x1F;
    const int br = (b_ >> 11) & 0x1F, bg = (b_ >> 5) & 0x3F, bb = b_ & 0x1F;
    return (RGB16Color)(((int)(ar + (br - ar) * t_) << 11) | ((int)(ag + (bg - ag) * t_) << 5) | (int)(ab + (bb - ab) * t_));
}

// ---- layout (the page area is x 20..939, y 131..450)
constexpr uint16_t kX0 = kPageX, kW = kPageWidth;
// LCD: bezel, glass, 20 x 2 characters of 5 x 7 dots (5 px dots on a 6 px pitch)
constexpr uint16_t kBezelX = 24, kBezelY = 135, kBezelW = 752, kBezelH = 117;
constexpr uint16_t kGlassX = kBezelX + 6, kGlassY = kBezelY + 6, kGlassW = kBezelW - 12, kGlassH = kBezelH - 12;
constexpr uint16_t kDot = 5, kPitch = 6, kCellW = 6 * kPitch, kLineH = 7 * kPitch - 1;
constexpr uint16_t kTextW = db::kLcdCols * kCellW - (kCellW - (5 * kPitch - 1));
constexpr uint16_t kTextX = kGlassX + (kGlassW - kTextW) / 2;
constexpr uint16_t kTextY[2] = {kGlassY + 6, kGlassY + 6 + kLineH + 11};
// info, right of the LCD
constexpr uint16_t kInfoX = kBezelX + kBezelW + 10, kInfoR = kX0 + kW - 4;
constexpr uint16_t kInfoY[4] = {139, 168, 197, 226};
// meters: 10 pad columns of 80 px, then the output (120 px)
constexpr uint16_t kColW = 80, kOutX = kX0 + db::kPads * kColW, kOutW = kX0 + kW - kOutX;
constexpr uint8_t kSegs = 15;
constexpr uint16_t kSegH = 5, kSegPitch = 6, kSegBottom = 350;   // bottom row of the lowest segment
constexpr uint16_t kMeterW = 36, kOutBarW = 22;
constexpr uint16_t kLabelY0 = 355, kLabelY1 = 367;
constexpr float kFloorDb = -45.0f;                               // the lowest segment lights from here (3 dB a segment)
// strip
constexpr uint16_t kSkyY = 380, kGroundY = 431, kStripRows = kGroundY - kSkyY + 1;
constexpr uint16_t kRulerY = 436, kRulerH = 11, kRulerX = kX0 + 4, kRulerW = kW - 8;
constexpr int16_t kCritterHalf = 19;                            // columns either side of a character's middle
constexpr float kCritterScale = 0.8f;                            // the shapes are drawn 30 px across (1 / 0.8 of their 24)
constexpr float kHopMax = 20.0f;                                 // px
constexpr float kGravity = 1800.0f;                              // px / s^2

// ---- colours
constexpr RGB16Color kGlass = rgb(150, 178, 64);                // backlit LCD
constexpr RGB16Color kGlassDot = rgb(140, 167, 58);             // an unlit dot, just visible
constexpr RGB16Color kInk = rgb(28, 40, 14);                    // a lit dot
constexpr RGB16Color kBezel = rgb(26, 28, 24);
constexpr RGB16Color kCritterColor[db::kPads] = {
    rgb(255, 122, 47), rgb(248, 212, 68), rgb(76, 141, 246), rgb(143, 209, 106), rgb(242, 123, 160),
    rgb(232, 228, 216), rgb(229, 72, 59), rgb(62, 193, 184), rgb(160, 107, 224), rgb(217, 178, 111)};
constexpr RGB16Color kEye = rgb(16, 16, 14);

// ---- 5 x 7 characters (the firmware's small font) + three of our own: play, record, stop
constexpr char kGlyphPlay = '\x01', kGlyphRec = '\x02', kGlyphStop = '\x03';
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

inline uint8_t glyphRow(char c_, uint8_t r_) {
    if ((c_ >= kGlyphPlay) && (c_ <= kGlyphStop)) return kOwnGlyph[c_ - kGlyphPlay][r_];
    const uint8_t u = (uint8_t)c_;
    return (uint8_t)kFontData_05x07[(u < 128) ? kFontMap[u] : 52][r_];
}

inline uint32_t fnv(uint32_t h_, uint32_t v_) { return (h_ ^ v_) * 16777619u; }

inline uint32_t rnd() {
    scr.rand = scr.rand * 1664525u + 1013904223u;
    return scr.rand >> 8;
}

inline bool inShape(uint8_t s_, float u_, float v_) {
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

}  // namespace

// =============================================================================================

void Controller::db_screenInit() {
    memset((void*)&scr, 0, sizeof(scr));
    for (uint8_t i = 0; i < db::kMeterCount; i++) { scr.meterDb[i] = -90.0f; scr.holdDb[i] = -90.0f; }
    scr.rand = 0x1200DB;
    for (uint8_t i = 0; i < db::kPads; i++) scr.blinkTick[i] = 1500 + (rnd() % 4000);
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
    const bool full = pageFullRedraw || !scr.shown || !scr.drawn;
    const uint32_t now = HAL_GetTick();
    if (full) {
        pageFullRedraw = false;
        scr.shown = 1;
        scr.drawn = 1;
        lcd.setBackColor(BLACK);
        lcd.clearRect(kPageX, kPageY, kPageWidth, kPageHeight);
        // LCD bezel and glass
        lcd.setForeColor(kBezel);
        lcd.fillRect(kBezelX, kBezelY, kBezelW, kBezelH);
        lcd.setForeColor(kThemeLine);
        lcd.drawRect(kBezelX, kBezelY, kBezelW, kBezelH);
        lcd.setForeColor(kGlass);
        lcd.fillRect(kGlassX, kGlassY, kGlassW, kGlassH);
        // the ground
        lcd.setForeColor(kThemeLine);
        lcd.drawHLine(kX0, kGroundY, kW);
        scr.frameTick = now;
        scr.meterTick = 0;
    }
    db_drawLcd(full);
    db_drawInfo(full);
    if (full || (now - scr.meterTick >= 33)) {
        scr.meterTick = now;
        db_drawMeters(full);
    }
    db_drawStrip(full);
    main_stripTick();   // the song overview under the knobs keeps moving (it puts protection back on)
}

// ---- LCD ----------------------------------------------------------------------------------

void Controller::db_drawLcd(bool full_) {
    char t[2][db::kLcdCols + 8];

    // line 1: transport, segment (SNG in song mode), BAR.BEAT / bars, tempo
    const char tr = recordActive ? kGlyphRec : (playActive ? kGlyphPlay : kGlyphStop);
    const uint32_t bi = barInterval ? barInterval : kMeasureInterval;
    const unsigned bar = (unsigned)(playInterval / bi) + 1, beat = (unsigned)((playInterval % bi) / kMeasureInterval) + 1;
    snprintf(t[0], sizeof(t[0]), "%c%s%u %02u.%u/%02u %3uBPM", tr, songMode ? "SNG" : "SEG", (unsigned)(activeSongBank + 1) % 10,
             bar % 100, beat % 10, (unsigned)rhythm.bar % 100, (unsigned)rhythm.tempo);

    // line 2: the last pad you played: number, name, DECAY, output channel
    uint8_t l = (lastPadLayer < kLayerLibrarySize) ? lastPadLayer : ((selectedLayerNum >= 0) && (selectedLayerNum < kLayerLibrarySize) ? (uint8_t)selectedLayerNum : 0);
    const Layer& L = layerLibrary[l];
    char name[16];
    memcpy(name, L.instLoadedData.nameShortL, 12);
    name[12] = 0;
    for (int8_t k = 11; (k >= 0) && (name[k] == ' '); k--) name[k] = 0;
    const char* nm = name;
    while (*nm == ' ') nm++;
    if (name_get(l, name)) nm = name;
    if ((*nm == 0) || (*nm == '-') || !L.samplePlay) nm = "--------";
    const uint8_t ch = (L.spFilter < kSpFilterCount) ? L.spFilter : kSpFilterDefault;
    static const char* const kCh[3] = {"12", "36", "78"};
    snprintf(t[1], sizeof(t[1]), "%02u %-8.8s D%02u CH%s", (unsigned)(l + 1), nm, (unsigned)db_decay(l), kCh[ch]);

    for (uint8_t r = 0; r < 2; r++) {
        bool ended = false;
        for (uint8_t c = 0; c < db::kLcdCols; c++) {
            if (!ended && (t[r][c] == 0)) ended = true;
            const char ch2 = ended ? ' ' : t[r][c];
            if (!full_ && (scr.lcd[r][c] == ch2)) continue;
            scr.lcd[r][c] = ch2;
            const uint16_t x0 = kTextX + c * kCellW, y0 = kTextY[r];
            for (uint8_t y = 0; y < 7; y++) {
                const uint8_t bits = glyphRow(ch2, y);
                for (uint8_t x = 0; x < 5; x++) {
                    lcd.setForeColor((bits & (0x10 >> x)) ? kInk : kGlassDot);
                    lcd.fillRect(x0 + x * kPitch, y0 + y * kPitch, kDot, kDot);
                }
            }
        }
    }
}

// ---- info beside the LCD --------------------------------------------------------------------

void Controller::db_drawInfo(bool full_) {
    const uint8_t q = (rhythm.quantize < kQuantizeOff + 1) ? rhythm.quantize : kQuantizeOff;
    uint32_t key = fnv(fnv(fnv(fnv(2166136261u, rhythm.swing), rhythm.swingGrid), q), (db::seq.tap << 8) | rhythm.measure);
    if (!full_ && (key == scr.infoKey)) return;
    scr.infoKey = key;

    char v[4][16];
    snprintf(v[0], sizeof(v[0]), "%u%%", (unsigned)rhythm.swing);
    // the quantize names are right-aligned in 10: trim the front
    const char* qn = kQuantizeDataLibrary[q].nameLongR;
    while (*qn == ' ') qn++;
    snprintf(v[1], sizeof(v[1]), "%.8s", (q == kQuantizeOff) ? "HI-RES" : qn);
    snprintf(v[2], sizeof(v[2]), "%s", db::seq.tap ? "TAP" : "REPEAT");
    snprintf(v[3], sizeof(v[3]), "%u/4", (unsigned)rhythm.measure);
    static const char* const kLab[4] = {"SWING", "A-CORR", "REPT KEY", "METER"};

    lcd.setBackColor(BLACK);
    lcd.clearRect(kInfoX, kInfoY[0], kInfoR - kInfoX + 1, kBezelY + kBezelH - kInfoY[0]);
    lcd.setSpacing(1);
    for (uint8_t i = 0; i < 4; i++) {
        lcd.setFont(FONT_07x09);
        lcd.setAlignment(LEFT);
        lcd.setForeColor(kThemeHeader);
        lcd.drawText(kLab[i], strlen(kLab[i]), kInfoX, kInfoY[i]);
        lcd.setFont(FONT_10x14);
        lcd.setAlignment(RIGHT);
        lcd.setForeColor((i == 2) ? kThemeAccent : kThemeInk);
        lcd.drawText(v[i], strlen(v[i]), kInfoR, kInfoY[i] + 11);
    }
    lcd.setAlignment(LEFT);
}

// ---- meters -----------------------------------------------------------------------------------

void Controller::db_drawMeters(bool full_) {
    const uint32_t now = HAL_GetTick();
    static_assert(kSegBottom - (kSegs - 1) * kSegPitch > kBezelY + kBezelH, "meters below the LCD");
    const float dt = 0.033f;
    for (uint8_t i = 0; i < db::kMeterCount; i++) {
        float p;
        if (i < db::kPads) { p = scr.padPeak[i]; scr.padPeak[i] = 0.0f; }
        else { p = scr.outPeak[i - db::kPads]; scr.outPeak[i - db::kPads] = 0.0f; }
        const float d = (p > 1.0e-5f) ? 20.0f * log10f(p) : -100.0f;
        float m = scr.meterDb[i] - 26.0f * dt;                  // falls 26 dB a second
        if (d > m) m = d;
        scr.meterDb[i] = m;
        if (d >= scr.holdDb[i]) { scr.holdDb[i] = d; scr.holdTick[i] = now; }
        else if (now - scr.holdTick[i] > 900) scr.holdDb[i] -= 40.0f * dt;
        auto segOf = [](float db_) -> uint8_t {
            if (db_ <= kFloorDb) return 0;
            const int n = (int)((db_ - kFloorDb) / 3.0f) + 1;
            return (uint8_t)((n > kSegs) ? kSegs : n);
        };
        const uint8_t n = segOf(m);
        uint8_t h = segOf(scr.holdDb[i]);
        if (h <= n) h = 0;
        if (!full_ && (n == scr.meterSeg[i]) && (h == scr.holdSeg[i])) continue;
        scr.meterSeg[i] = n;
        scr.holdSeg[i] = h;

        uint16_t x, w;
        if (i < db::kPads) { x = kX0 + i * kColW + (kColW - kMeterW) / 2; w = kMeterW; }
        else { x = kOutX + kOutW / 2 + ((i == db::kPads) ? -(int)kOutBarW - 3 : 3); w = kOutBarW; }
        const bool muted = (i < db::kPads) && liveSilent(i);
        for (uint8_t s = 0; s < kSegs; s++) {
            const RGB16Color on = (s >= 13) ? kThemeAccent : ((s >= 9) ? kThemeAmber : kThemeGood);
            RGB16Color c;
            if (s < n) c = muted ? mix(0x0000, on, 0.45f) : on;
            else if (s + 1 == h) c = mix(on, (RGB16Color)0xFFFF, 0.25f);
            else c = mix(0x0000, on, 0.14f);
            lcd.setForeColor(c);
            lcd.fillRect(x, kSegBottom - s * kSegPitch - (kSegH - 1), w, kSegH);
        }
    }

    // labels: number (the last pad played lights up) and name, in the pad bank's colour
    uint32_t key = fnv(2166136261u, lastPadLayer);
    for (uint8_t l = 0; l < kLayerLibrarySize; l++) {
        const Layer& L = layerLibrary[l];
        key = fnv(fnv(key, liveSilent(l)), L.samplePlay);
        for (uint8_t k = 0; k < 12; k++) key = fnv(key, (uint8_t)L.instLoadedData.nameShortL[k]);
    }
    key = fnv(key, liveBank);
    if (!full_ && (key == scr.labelKey)) return;
    scr.labelKey = key;
    lcd.setBackColor(BLACK);
    lcd.setFont(FONT_07x09);
    lcd.setSpacing(1);
    lcd.setAlignment(CENTER);
    lcd.clearRect(kX0, kLabelY0, kW, kSkyY - kLabelY0);
    for (uint8_t l = 0; l < kLayerLibrarySize; l++) {
        const Layer& L = layerLibrary[l];
        const uint16_t cx = kX0 + l * kColW + kColW / 2;
        char num[4];
        snprintf(num, sizeof(num), "%02u", (unsigned)(l + 1));
        lcd.setForeColor((l == lastPadLayer) ? kThemeAccent : kThemeHeader);
        lcd.drawText(num, 2, cx, kLabelY0);
        char name[16];
        memcpy(name, L.instLoadedData.nameShortL, 12);
        name[12] = 0;
        for (int8_t k = 11; (k >= 0) && (name[k] == ' '); k--) name[k] = 0;
        const char* nm = name;
        while (*nm == ' ') nm++;
        if (name_get(l, name)) nm = name;
        const bool empty = (*nm == 0) || (*nm == '-') || !L.samplePlay;
        if (empty) nm = "---";
        lcd.setForeColor(empty ? kThemeLine : (liveSilent(l) ? kThemeMid : kBankColor[liveBank & 3]));
        const uint8_t len = (uint8_t)strlen(nm);
        lcd.drawText(nm, (len > 8) ? 8 : len, cx, kLabelY1);
    }
    lcd.setForeColor(kThemeHeader);
    lcd.drawText("L  R", 4, kOutX + kOutW / 2, kLabelY0);
    lcd.drawText("OUT", 3, kOutX + kOutW / 2, kLabelY1);
    lcd.setAlignment(LEFT);
}

// ---- the strip --------------------------------------------------------------------------------

void Controller::db_drawStrip(bool full_) {
    const uint32_t now = HAL_GetTick();
    float dt = (float)(now - scr.frameTick) * 0.001f;
    scr.frameTick = now;
    if (dt > 0.05f) dt = 0.05f;
    for (uint8_t l = 0; l < kLayerLibrarySize; l++) {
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
        db_drawCritter(l, now, full_);
    }
    db_drawBall(full_);
    db_drawRuler(full_);
}

void Controller::db_drawCritter(uint8_t l_, uint32_t now_, bool full_) {
    // pose: height, squash / stretch, eyes
    const float hop = scr.hop[l_];
    float sx = 1.0f, sy = 1.0f;
    const uint32_t since = now_ - scr.landTick[l_];
    if ((hop > 0.0f) && (scr.hopV[l_] > 200.0f)) { sx = 0.9f; sy = 1.14f; }      // going up fast: stretched
    else if ((hop <= 0.0f) && (since < 110)) {                                  // just landed: squashed, springing back
        const float t = (float)since / 110.0f;
        sy = 0.72f + 0.28f * t;
        sx = 1.22f - 0.22f * t;
    }
    const bool sleeping = liveSilent(l_);                                       // a muted pad's character sleeps
    if (!sleeping && ((int32_t)(now_ - scr.blinkTick[l_]) > 140)) scr.blinkTick[l_] = now_ + 1800 + (rnd() % 5200);
    const bool blink = (int32_t)(now_ - scr.blinkTick[l_]) >= 0;
    const bool eyesShut = sleeping || blink || (hop > 3.0f);                    // shut while blinking and in the air (happy)
    const int16_t hopPx = (int16_t)(hop + 0.5f);
    uint32_t key = fnv(fnv(fnv(2166136261u, (uint32_t)hopPx), (uint32_t)(sy * 32.0f)), (uint32_t)eyesShut | ((uint32_t)sleeping << 1));
    if (!full_ && (key == scr.critterKey[l_])) return;
    scr.critterKey[l_] = key;

    const RGB16Color body = sleeping ? mix(0x0000, kCritterColor[l_], 0.4f) : kCritterColor[l_];
    const RGB16Color ground = kThemeLine, shadow = mix(0x0000, kThemeLine, 0.45f);
    const int16_t cx = kX0 + l_ * kColW + kColW / 2;
    const float baseY = (float)(kGroundY - 1) - (float)hopPx;                  // the body's bottom row
    const float isx = kCritterScale / sx, isy = kCritterScale / sy;
    const float shadowW = 16.0f - hop * 0.4f;
    RGB16Color col[kStripRows];
    for (int16_t dx = -kCritterHalf; dx <= kCritterHalf; dx++) {
        const float u = (float)dx * isx;
        for (uint16_t r = 0; r < kStripRows - 1; r++) {
            const float py = (float)(kSkyY + r);
            const float v = 12.0f + (py - baseY) * isy;
            RGB16Color c = 0x0000;
            if (inShape(l_, u, v)) {
                c = body;
                const float eu = fabsf(fabsf(u) - 4.2f), ev = fabsf(v - 2.0f);
                if ((eu <= 1.5f) && (ev <= (eyesShut ? 0.6f : 1.9f))) c = kEye;
            }
            col[r] = c;
        }
        col[kStripRows - 1] = ((hop > 0.0f) && (fabsf((float)dx) <= shadowW)) ? shadow : ground;
        lcd.drawColumn((uint16_t)(cx + dx), kSkyY, kStripRows, col);
    }
}

void Controller::db_drawBall(bool full_) {
    /// @brief Over the output meter: a ball that bounces once a beat (lands on the beat).
    float hop = 0.0f, sy = 1.0f;
    if (playActive) {
        const float f = (float)(playInterval % kMeasureInterval) / (float)kMeasureInterval;
        hop = 30.0f * 4.0f * f * (1.0f - f);
        if (f < 0.07f) sy = 0.7f + 0.3f * (f / 0.07f);
    }
    const int16_t hopPx = (int16_t)(hop + 0.5f);
    const uint32_t key = fnv(fnv(2166136261u, (uint32_t)hopPx), (uint32_t)(sy * 32.0f));
    if (!full_ && (key == scr.ballKey)) return;
    scr.ballKey = key;
    const int16_t cx = kOutX + kOutW / 2;
    const float r = 7.0f, rx = r / sy;   // squashed wider
    const float cy = (float)(kGroundY - 1) - (float)hopPx - r * sy;
    const RGB16Color ball = kThemeInk, ground = kThemeLine, shadow = mix(0x0000, kThemeLine, 0.45f);
    RGB16Color col[kStripRows];
    for (int16_t dx = -11; dx <= 11; dx++) {
        for (uint16_t row = 0; row < kStripRows - 1; row++) {
            const float u = (float)dx / rx, v = ((float)(kSkyY + row) - cy) / (r * sy);
            col[row] = (u * u + v * v <= 1.0f) ? ball : (RGB16Color)0x0000;
        }
        col[kStripRows - 1] = ((hop > 0.5f) && (abs(dx) <= 8 - hopPx / 5)) ? shadow : ground;
        lcd.drawColumn((uint16_t)(cx + dx), kSkyY, kStripRows, col);
    }
}

void Controller::db_drawRuler(bool full_) {
    /// @brief Under the ground: one block per sixteenth of the bar, the playhead's lit.
    const uint32_t six = kMeasureInterval / 4;
    const uint32_t bi = barInterval ? barInterval : kMeasureInterval;
    uint16_t steps = (uint16_t)(bi / six);
    if (steps < 1) steps = 1;
    if (steps > 64) steps = 64;
    const int16_t cur = (int16_t)((playInterval % bi) / six);
    const uint32_t key = fnv(2166136261u, steps);
    const bool all = full_ || (key != scr.rulerKey);
    if (all) {
        scr.rulerKey = key;
        lcd.setBackColor(BLACK);
        lcd.clearRect(kRulerX, kRulerY, kRulerW, kRulerH);
    } else if (cur == scr.rulerStep) return;
    const int16_t old = scr.rulerStep;
    scr.rulerStep = cur;
    const uint16_t w = kRulerW / steps;
    auto block = [&](int16_t k_) {
        if ((k_ < 0) || (k_ >= (int16_t)steps)) return;
        const bool beat = (k_ % 4) == 0, on = (k_ == cur);
        const uint16_t x = kRulerX + k_ * w + 1, bw = (w > 3) ? (w - 2) : 1;
        const uint16_t h = (on || beat) ? kRulerH : 6;
        lcd.setBackColor(BLACK);
        lcd.clearRect(x, kRulerY, bw, kRulerH);
        lcd.setForeColor(on ? kThemeAccent : (beat ? kThemeLine : mix(0x0000, kThemeLine, 0.55f)));
        lcd.fillRect(x, kRulerY + kRulerH - h, bw, h);
    };
    if (all) { for (int16_t k = 0; k < (int16_t)steps; k++) block(k); }
    else { block(old); block(cur); }
}

#endif  // DB1200_BUILD
