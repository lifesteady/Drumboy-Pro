// DB1200 build: drawing helpers shared by the DB1200 screens (Db1200Frame.cpp, Db1200Screen.cpp,
// Db1200Sound.cpp). Include after Controller.h. Nothing here in the main firmware.
#pragma once
#ifdef DB1200_BUILD

#include "Controller.h"
#include "Db1200.h"

namespace db {

constexpr RGB16Color rgb(uint8_t r_, uint8_t g_, uint8_t b_) {
    return (RGB16Color)(((r_ >> 3) << 11) | ((g_ >> 2) << 5) | (b_ >> 3));
}
inline RGB16Color mix(RGB16Color a_, RGB16Color b_, float t_) {
    const int ar = (a_ >> 11) & 0x1F, ag = (a_ >> 5) & 0x3F, ab = a_ & 0x1F;
    const int br = (b_ >> 11) & 0x1F, bg = (b_ >> 5) & 0x3F, bb = b_ & 0x1F;
    return (RGB16Color)(((int)(ar + (br - ar) * t_) << 11) | ((int)(ag + (bg - ag) * t_) << 5) | (int)(ab + (bb - ab) * t_));
}
inline uint32_t fnv(uint32_t h_, uint32_t v_) { return (h_ ^ v_) * 16777619u; }
inline uint32_t fnvs(uint32_t h_, const char* s_) {
    while (*s_) h_ = fnv(h_, (uint8_t)*s_++);
    return h_;
}
constexpr uint32_t kFnv0 = 2166136261u;

// ---- palette (the approved mock-ups)
constexpr RGB16Color kBg = 0x0000;
constexpr RGB16Color kPanel = rgb(28, 30, 27);
constexpr RGB16Color kLabel = rgb(157, 179, 134);
constexpr RGB16Color kText = rgb(207, 224, 184);
constexpr RGB16Color kDim = rgb(110, 122, 98);
constexpr RGB16Color kLine = rgb(70, 80, 62);
constexpr RGB16Color kGlass = rgb(150, 178, 64);             // backlit LCD
constexpr RGB16Color kGhost = rgb(140, 167, 58);             // an unlit dot, just visible
constexpr RGB16Color kInk = rgb(28, 40, 14);                 // a lit dot
constexpr RGB16Color kHot = rgb(255, 122, 47);
constexpr RGB16Color kAmber = rgb(242, 181, 68);
constexpr RGB16Color kGood = rgb(143, 209, 106);
constexpr RGB16Color kEye = rgb(16, 16, 14);
constexpr RGB16Color kKnobColor[4] = {rgb(76, 141, 246), rgb(143, 209, 106), rgb(232, 228, 214), rgb(255, 122, 47)};
constexpr RGB16Color kCritterColor[kPads] = {
    rgb(255, 122, 47), rgb(248, 212, 68), rgb(76, 141, 246), rgb(143, 209, 106), rgb(242, 123, 160),
    rgb(232, 228, 214), rgb(229, 72, 59), rgb(62, 193, 184), rgb(160, 107, 224), rgb(217, 178, 111)};
inline RGB16Color ledColor(uint8_t seg_) { return (seg_ >= 13) ? kHot : ((seg_ >= 9) ? kAmber : kGood); }

// ---- the frame (the parts every DB1200 screen shares)
constexpr uint16_t kStatusH = 26;
constexpr uint16_t kKnobTopY = 30, kKnobBotY = 452, kKnobH = 66, kKnobX0 = 134, kKnobPitch = 175, kKnobW = 167;
constexpr uint16_t kTabLX = 22, kTabRX = 838, kTabW = 100;
constexpr uint16_t kMidY = 104;                              // the screens' own part: y 104 .. 447

// ---- 5 x 7 characters (the firmware's small font) + our own: play, record, stop
constexpr char kGlyphPlay = '\x01', kGlyphRec = '\x02', kGlyphStop = '\x03';
uint8_t glyphRow(char c_, uint8_t r_);

// While a DB1200 screen draws: its drawing goes through (Lcd::dbOwn drops everything else).
struct Pass {
    Lcd& l;
    bool old;
    explicit Pass(Lcd& l_) : l(l_), old(l_.dbPass) { l.dbPass = true; }
    ~Pass() { l.dbPass = old; }
};

void fillRRect(Lcd& l_, int16_t x_, int16_t y_, int16_t w_, int16_t h_, int16_t r_, RGB16Color c_);
// dot-matrix text: 5 x 7 dots of dot_ px on a pitch_ px grid; off_ != on_ also draws the unlit dots.
// align: 0 left (x_ = left), 1 centre, 2 right (x_ = right edge). Returns the width.
uint16_t dots(Lcd& l_, const char* t_, int16_t x_, int16_t y_, uint8_t pitch_, uint8_t dot_, RGB16Color on_, RGB16Color off_, uint8_t align_ = 0, uint8_t cols_ = 0);
// plain text in one of the firmware's fonts (FONT_10x14 / 14x18 smooth)
void text(Lcd& l_, const char* t_, int16_t x_, int16_t y_, LcdFont f_, RGB16Color fg_, RGB16Color bg_, LcdAlign a_ = LEFT, uint16_t maxLen_ = 64);

bool inShape(uint8_t s_, float u_, float v_);
// one 4 px column of a dot-matrix picture on glass: n_ dots of 3 x 3 px, dot i at y0_ + dy_ + 4 i in
// colour dot_[i], over bg_ from y0_ for h_ px (at most 120); the 4th px is a gap in bg_.
void dotColumn(Lcd& l_, int16_t x_, int16_t y0_, int16_t h_, RGB16Color bg_, const RGB16Color* dot_, uint8_t n_, int16_t dy_);

// A character, drawn column by column over a background of rectangles (later ones on top), with a
// dark outline so it reads over lit LEDs. Draws the box x0..x1, y0..y1 (at most 140 rows) whole.
struct BgRect {
    int16_t x, y, w, h;
    RGB16Color c;
};
struct Bg {
    RGB16Color base;
    uint8_t n;
    BgRect r[16];
    void add(int16_t x_, int16_t y_, int16_t w_, int16_t h_, RGB16Color c_) {
        if (n < 16) r[n++] = {x_, y_, w_, h_, c_};
    }
};
struct Pose {
    uint8_t shape;
    int16_t cx, ground;                                      // middle column, the row under its feet
    float scale;                                             // shape units per px (the shapes are 24 units across)
    float hop, sx, sy;                                       // px above the ground; stretch
    bool shut, sleep, outline;
};
void drawCritter(Lcd& l_, const Pose& p_, int16_t x0_, int16_t x1_, int16_t y0_, int16_t y1_, const Bg& bg_);
// one pad's character's pose, from db::scr (hop physics are run by db_stepCritters)
Pose padPose(uint8_t l_, uint32_t now_, bool sleeping_);

}  // namespace db

#endif  // DB1200_BUILD
