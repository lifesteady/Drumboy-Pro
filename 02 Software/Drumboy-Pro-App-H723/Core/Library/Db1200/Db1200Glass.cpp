// DB1200 build: the knob modules. Compiles to nothing in the main firmware (no DB1200_BUILD).
//
// The 8 knob slots (4 above the page, 4 below) are drawn as modules in the DB1200 style:
//   - a dark body with a dot in the knob's colour holding its number (1-8); the four columns are
//     blue, green, cream and orange, like the OP-1's encoders,
//   - the knob's label where it always was (moved right of the dot),
//   - its value on a green LCD readout, in dot-matrix like the main screen, with a stripe in the
//     knob's colour under it.
// The menus keep drawing exactly as before; Lcd does the restyling as they draw:
//   - a black clear or fill over a module paints the module back (body, dot, glass, stripe),
//   - text and lines inside a module get its colours (black becomes the body or the glass),
//   - FONT_07x09 text that lands on a readout is drawn as 5 x 7 dots, 2 px each.
// No RAM: the layout is constant.
#ifdef DB1200_BUILD

#include "Lcd.h"
#include "Db1200.h"

namespace {

constexpr int32_t kTopY0 = 31, kTopY1 = 98;        // module rows (y0 <= y < y1)
constexpr int32_t kBotY0 = 453, kBotY1 = 516;
constexpr int32_t kModX0 = 4, kModX1 = 172;        // from the slot's line (kMenuLineX)
constexpr int32_t kGlassX0 = 27, kGlassX1 = 170;   // the readout (right of the select mark)
constexpr int32_t kGlassUp = 5, kGlassDown = 14;   // around the value's row (kMenuDataY)
constexpr int32_t kStripeH = 2;
constexpr int32_t kDotDx = 14, kDotDy = 8, kDotR = 9;   // the number dot (its digit is 2 px a dot)
constexpr int32_t kDotPitch = 2;                   // readout dots
constexpr uint8_t kModules = 11;                   // 8 knobs, then the PAGE, SEGMENT and PAD tabs
constexpr uint8_t kTabPage = 8, kTabSeg = 9, kTabPad = 10;
const char* const kTabLabel[3] = {"PAGE", "SEGMENT", "PAD"};
constexpr int32_t kTabValueY = 14;                 // the value's dots start this far below the tab's top

struct Box { int32_t x0, y0, x1, y1; };

inline Box moduleBox(uint8_t k_) {
    if (k_ == kTabPage) return Box{24, kTopY0, 126, kTopY1};
    if (k_ == kTabSeg) return Box{834, kTopY0, 936, kTopY1};
    if (k_ == kTabPad) return Box{834, kBotY0, 936, kBotY1};
    const int32_t lx = kMenuLineX[k_];
    return (k_ < 4) ? Box{lx + kModX0, kTopY0, lx + kModX1, kTopY1} : Box{lx + kModX0, kBotY0, lx + kModX1, kBotY1};
}
inline Box glassBox(uint8_t k_) {
    const int32_t lx = kMenuLineX[k_], dy = kMenuDataY[k_];
    return Box{lx + kGlassX0, dy - kGlassUp, lx + kGlassX1, dy + kGlassDown};
}
inline Box stripeBox(uint8_t k_) {
    const Box g = glassBox(k_);
    return Box{g.x0, g.y1, g.x1, g.y1 + kStripeH};
}
inline bool inside(const Box& b_, int32_t x_, int32_t y_, int32_t w_, int32_t h_) {
    return (x_ >= b_.x0) && (y_ >= b_.y0) && (x_ + w_ <= b_.x1) && (y_ + h_ <= b_.y1);
}
inline bool inBand(int32_t y_, int32_t h_) {
    /// @brief Quick test: does the rectangle reach a module row at all?
    const int32_t y1 = y_ + h_;
    return ((y1 > kTopY0) && (y_ < kTopY1)) || ((y1 > kBotY0) && (y_ < kBotY1));
}
int8_t moduleOf(int32_t x_, int32_t y_, int32_t w_, int32_t h_) {
    /// @brief The module that holds the whole rectangle, or -1.
    if ((w_ <= 0) || (h_ <= 0) || !inBand(y_, h_)) return -1;
    for (uint8_t k = 0; k < kModules; k++) if (inside(moduleBox(k), x_, y_, w_, h_)) return (int8_t)k;
    return -1;
}

RGB16Color glassInk(RGB16Color c_) {
    /// @brief A menu colour (already themed) as a lit dot on the glass.
    switch (c_) {
        case 0x0000: return db::kGlass;   // black text: hidden
        case kThemeAccent: case kThemeAmber: case kThemeTip: case kThemeSelect: case 0xF800: return db::kGlassHot;
        case kThemeLine: case kThemeMid: case kThemeHeader: return db::kGlassDim;
        default: break;
    }
    const int r = (c_ >> 11) & 0x1F, g = ((c_ >> 5) & 0x3F) >> 1, b = c_ & 0x1F;
    if ((r > g + 6) && (r > b + 6)) return db::kGlassHot;   // reds and oranges
    if (r + g + b < 30) return db::kGlassDim;               // dark greys
    return db::kGlassInk;
}

inline RGB16Color blend(RGB16Color a_, RGB16Color b_, uint8_t t_) {
    /// @brief a_ to b_, t_ / 255 of the way.
    const int ar = (a_ >> 11) & 0x1F, ag = (a_ >> 5) & 0x3F, ab = a_ & 0x1F;
    const int br = (b_ >> 11) & 0x1F, bg = (b_ >> 5) & 0x3F, bb = b_ & 0x1F;
    return (RGB16Color)(((ar + (br - ar) * t_ / 255) << 11) | ((ag + (bg - ag) * t_ / 255) << 5) | (ab + (bb - ab) * t_ / 255));
}

RGB16Color stripeColor(uint8_t k_) {
    /// @brief The stripe under a readout: the knob's colour, flashing white when its value changes.
    const RGB16Color base = blend(db::kBody, db::kKnobColor[k_ & 3], 200);
    const uint32_t t0 = db::scr.flash[k_];
    if (t0 == 0) return base;
    const uint32_t age = HAL_GetTick() - t0;
    if (age >= db::kFlashMs) return base;
    return blend(base, (RGB16Color)0xFFFF, (uint8_t)(230 - (230 * age) / db::kFlashMs));
}

RGB16Color modulePixel(uint8_t k_, int32_t x_, int32_t y_) {
    /// @brief The module's own picture: body, number dot or tab label, readout, stripe.
    const Box m = moduleBox(k_);
    if (k_ >= kTabPage) {
        // a side tab: its label in small letters at the top
        const char* lab = kTabLabel[k_ - kTabPage];
        const int32_t n = (int32_t)strlen(lab), w = n * 6 - 1;
        const int32_t lx = (m.x0 + m.x1 - w) / 2, ly = m.y0 + 5;
        const int32_t gx = x_ - lx, gy = y_ - ly;
        if ((gx >= 0) && (gx < w) && (gy >= 0) && (gy < 7) && ((gx % 6) < 5) && (db::glyphRow(lab[gx / 6], (uint8_t)gy) & (0x10 >> (gx % 6)))) return kThemeHeader;
        return db::kBody;
    }
    const Box g = glassBox(k_);
    if ((x_ >= g.x0) && (x_ < g.x1)) {
        if ((y_ >= g.y0) && (y_ < g.y1)) return db::kGlass;
        if ((y_ >= g.y1) && (y_ < g.y1 + kStripeH)) return stripeColor(k_);
    }
    const int32_t cx = kMenuLineX[k_] + kDotDx, cy = kMenuHeaderY[k_] + kDotDy;
    const int32_t dx = x_ - cx, dy = y_ - cy;
    if (dx * dx + dy * dy <= kDotR * kDotR + 3) {
        // the knob's number, 5 x 7 dots of 2 px, in the middle of the dot
        const int32_t gx = (dx + 5) >> 1, gy = (dy + 7) >> 1;
        if ((dx >= -5) && (dx < 5) && (dy >= -7) && (dy < 7) && (db::glyphRow((char)('1' + k_), (uint8_t)gy) & (0x10 >> gx))) return (RGB16Color)0x18C3;
        return db::kKnobColor[k_ & 3];
    }
    return db::kBody;
}

}  // namespace

Lcd::DbGuard::DbGuard(Lcd& l_, int32_t x_, int32_t y_, int32_t w_, int32_t h_, DbKind kind_)
    : l(l_), f(l_.foreColor), b(l_.backColor), x(x_), y(y_), w(w_), h(h_), restore(false), repaint(false) {
    if ((w_ <= 0) || (h_ <= 0) || !inBand(y_, h_)) return;
    if (kind_ != DB_DRAW) {
        // a black fill: let it happen, then paint the modules it crossed back
        const RGB16Color c = (kind_ == DB_FILL_BACK) ? l_.backColor : l_.foreColor;
        repaint = (c == 0x0000);
        return;
    }
    const int8_t k = moduleOf(x_, y_, w_, h_);
    if (k < 0) return;
    restore = true;
    const Box g = glassBox((uint8_t)k);
    if (inside(g, x_, y_, w_, h_)) {
        l_.foreColor = glassInk(l_.foreColor);
        if (l_.backColor == 0x0000) l_.backColor = db::kGlass;
    } else {
        if (l_.foreColor == 0x0000) l_.foreColor = db::kBody;
        if (l_.backColor == 0x0000) l_.backColor = db::kBody;
    }
}

Lcd::DbGuard::~DbGuard() {
    if (restore) { l.foreColor = f; l.backColor = b; }
    if (repaint) l.dbRepaint(x, y, w, h);
}

void Lcd::dbRepaint(int32_t x_, int32_t y_, int32_t w_, int32_t h_) {
    /// @brief Paints the modules' own picture wherever the rectangle covers them.
    if (!inBand(y_, h_)) return;
    RGB16Color col[kBotY1 - kBotY0 > kTopY1 - kTopY0 ? kBotY1 - kBotY0 : kTopY1 - kTopY0];
    for (uint8_t k = 0; k < kModules; k++) {
        const Box m = moduleBox(k);
        const int32_t x0 = (x_ > m.x0) ? x_ : m.x0, x1 = (x_ + w_ < m.x1) ? x_ + w_ : m.x1;
        const int32_t y0 = (y_ > m.y0) ? y_ : m.y0, y1 = (y_ + h_ < m.y1) ? y_ + h_ : m.y1;
        if ((x0 >= x1) || (y0 >= y1)) continue;
        for (int32_t x = x0; x < x1; x++) {
            for (int32_t y = y0; y < y1; y++) col[y - y0] = modulePixel(k, x, y);
            drawColumn((uint16_t)x, (uint16_t)y0, (uint16_t)(y1 - y0), col);
        }
    }
}

void Lcd::dbPaintStripe(uint8_t k_) {
    /// @brief Redraws one readout's stripe (its flash fades from the main loop).
    if (k_ >= 8) return;
    const Box s = stripeBox(k_);
    dbRepaint(s.x0, s.y0, s.x1 - s.x0, s.y1 - s.y0);
}

void Lcd::dbPaintModules() {
    for (uint8_t k = 0; k < kModules; k++) {
        const Box m = moduleBox(k);
        dbRepaint(m.x0, m.y0, m.x1 - m.x0, m.y1 - m.y0);
    }
}

bool Lcd::dbGlassText(const char text_[], uint16_t n_, uint16_t x_, uint16_t y_) {
    /// @brief A text that lands on a readout (FONT_07x09) or a side tab's value (FONT_10x14) is drawn
    /// as dots there instead. True = done.
    if ((n_ == 0) || !inBand(y_, fontHeight) || ((font != FONT_07x09) && (font != FONT_10x14))) return false;
    const int32_t wOld = (int32_t)n_ * (fontWidth + fontSpacing);
    const int32_t xOld = (fontAlignment == CENTER) ? (int32_t)x_ - wOld / 2 : ((fontAlignment == RIGHT) ? (int32_t)x_ - wOld : (int32_t)x_);
    int8_t k = -1;
    Box g{0, 0, 0, 0};
    if (font == FONT_07x09) {
        for (uint8_t i = 0; i < 8; i++) if (inside(glassBox(i), xOld, y_, wOld, fontHeight)) { k = (int8_t)i; g = glassBox(i); break; }
    } else {
        for (uint8_t i = kTabPage; i < kModules; i++) {
            Box t = moduleBox(i);
            t.y0 += kTabValueY;
            if (inside(Box{t.x0 - 12, t.y0, t.x1 + 12, t.y1}, xOld, y_, wOld, fontHeight)) { k = (int8_t)i; g = t; break; }
        }
    }
    if (k < 0) return false;
    const bool tab = (k >= kTabPage);
    int32_t pitch = kDotPitch, dot = kDotPitch;
    if (tab) pitch = ((int32_t)n_ * 18 <= (g.x1 - g.x0) - 6) ? 3 : 2;   // big dots when the word fits
    const int32_t cell = 6 * pitch, hgt = 7 * pitch;
    const int32_t wNew = (int32_t)n_ * cell - pitch;
    int32_t x0;
    if (tab) x0 = (g.x0 + g.x1 - wNew) / 2;   // a tab's value is always centred
    else x0 = (fontAlignment == CENTER) ? (int32_t)x_ - wNew / 2 : ((fontAlignment == RIGHT) ? (int32_t)x_ - wNew : (int32_t)x_);
    const int32_t yTop = (g.y0 + g.y1 - hgt) / 2;
    RGB16Color on, off, bg;
    if (tab) {
        on = (foreColor == 0x0000) ? db::kBody : ((k == kTabPage) ? kThemeAccent : foreColor);
        bg = db::kBody;
        off = blend(db::kBody, on, 28);
        // the old value may have been wider: clear the tab's value area first
        dbRepaint(g.x0, g.y0, g.x1 - g.x0, g.y1 - g.y0);
    } else {
        on = glassInk(foreColor);
        bg = db::kGlass;
        off = db::kGlassDot;
        const uint32_t now = HAL_GetTick(), was = db::scr.flash[k];   // a new value: its stripe flashes
        db::scr.flash[k] = now | 1u;
        if ((was == 0) || (now - was > 40)) dbPaintStripe((uint8_t)k);
    }
    RGB16Color col[7 * 3];
    for (uint16_t c = 0; c < n_; c++) {
        const char ch = text_[c];
        for (int32_t dx = 0; dx < cell; dx++) {
            const int32_t px = x0 + (int32_t)c * cell + dx;
            if ((px < g.x0) || (px >= g.x1)) continue;
            const int32_t gx = dx / pitch;
            const bool gapX = (gx >= 5) || ((dx % pitch) >= dot);
            for (int32_t r = 0; r < hgt; r++) {
                if (gapX || ((r % pitch) >= dot)) { col[r] = bg; continue; }
                col[r] = (db::glyphRow(ch, (uint8_t)(r / pitch)) & (0x10 >> gx)) ? on : off;
            }
            drawColumn((uint16_t)px, (uint16_t)yTop, (uint16_t)hgt, col);
        }
    }
    return true;
}

#endif  // DB1200_BUILD
