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
constexpr int32_t kDotDx = 14, kDotR = 6;          // the number dot, centred on the label's row
constexpr int32_t kDotPitch = 2;                   // readout dots

struct Box { int32_t x0, y0, x1, y1; };

inline Box moduleBox(uint8_t k_) {
    const int32_t lx = kMenuLineX[k_];
    return (k_ < 4) ? Box{lx + kModX0, kTopY0, lx + kModX1, kTopY1} : Box{lx + kModX0, kBotY0, lx + kModX1, kBotY1};
}
inline Box glassBox(uint8_t k_) {
    const int32_t lx = kMenuLineX[k_], dy = kMenuDataY[k_];
    return Box{lx + kGlassX0, dy - kGlassUp, lx + kGlassX1, dy + kGlassDown};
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
    for (uint8_t k = 0; k < 8; k++) if (inside(moduleBox(k), x_, y_, w_, h_)) return (int8_t)k;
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

RGB16Color modulePixel(uint8_t k_, int32_t x_, int32_t y_) {
    /// @brief The module's own picture: body, number dot, readout, stripe.
    const Box g = glassBox(k_);
    if ((x_ >= g.x0) && (x_ < g.x1)) {
        if ((y_ >= g.y0) && (y_ < g.y1)) return db::kGlass;
        if ((y_ >= g.y1) && (y_ < g.y1 + kStripeH)) return db::kKnobColor[k_ & 3];
    }
    const int32_t cx = kMenuLineX[k_] + kDotDx, cy = kMenuHeaderY[k_] + 4;
    const int32_t dx = x_ - cx, dy = y_ - cy;
    if (dx * dx + dy * dy <= kDotR * kDotR + 2) {
        // the knob's number, 5 x 7, in the middle of the dot
        const int32_t gx = dx + 2, gy = dy + 3;
        if ((gx >= 0) && (gx < 5) && (gy >= 0) && (gy < 7) && (db::glyphRow((char)('1' + k_), (uint8_t)gy) & (0x10 >> gx))) return db::kGlassInk;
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
    for (uint8_t k = 0; k < 8; k++) {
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

void Lcd::dbPaintModules() {
    for (uint8_t k = 0; k < 8; k++) {
        const Box m = moduleBox(k);
        dbRepaint(m.x0, m.y0, m.x1 - m.x0, m.y1 - m.y0);
    }
}

bool Lcd::dbGlassText(const char text_[], uint16_t n_, uint16_t x_, uint16_t y_) {
    /// @brief A FONT_07x09 text that sits on a readout: drawn as dots there instead. True = done.
    if ((font != FONT_07x09) || (n_ == 0) || !inBand(y_, fontHeight)) return false;
    const int32_t wOld = (int32_t)n_ * (fontWidth + fontSpacing);
    const int32_t xOld = (fontAlignment == CENTER) ? (int32_t)x_ - wOld / 2 : ((fontAlignment == RIGHT) ? (int32_t)x_ - wOld : (int32_t)x_);
    int8_t k = -1;
    for (uint8_t i = 0; i < 8; i++) if (inside(glassBox(i), xOld, y_, wOld, fontHeight)) { k = (int8_t)i; break; }
    if (k < 0) return false;
    const Box g = glassBox((uint8_t)k);
    constexpr int32_t kCell = 6 * kDotPitch, kH = 7 * kDotPitch;
    const int32_t wNew = (int32_t)n_ * kCell - kDotPitch;
    int32_t x0 = (fontAlignment == CENTER) ? (int32_t)x_ - wNew / 2 : ((fontAlignment == RIGHT) ? (int32_t)x_ - wNew : (int32_t)x_);
    const int32_t yTop = (g.y0 + g.y1 - kH) / 2;
    const RGB16Color on = glassInk(foreColor);
    RGB16Color col[kH];
    for (uint16_t c = 0; c < n_; c++) {
        const char ch = text_[c];
        for (int32_t dx = 0; dx < kCell; dx++) {
            const int32_t px = x0 + (int32_t)c * kCell + dx;
            if ((px < g.x0) || (px >= g.x1)) continue;
            const int32_t gx = dx / kDotPitch;
            for (int32_t r = 0; r < kH; r++) {
                if (gx >= 5) { col[r] = db::kGlass; continue; }   // the gap between characters
                col[r] = (db::glyphRow(ch, (uint8_t)(r / kDotPitch)) & (0x10 >> gx)) ? on : db::kGlassDot;
            }
            drawColumn((uint16_t)px, (uint16_t)yTop, (uint16_t)kH, col);
        }
    }
    return true;
}

#endif  // DB1200_BUILD
