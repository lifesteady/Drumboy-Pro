#ifndef __LCD_H
#define __LCD_H

#include <stdio.h>
#include <stdlib.h>

#include "Font_05x07.h"
#include "Font_07x09.h"
#include "Font_10x14.h"
#include "Font_14x18.h"
#include "SansText.h"   // custom: smooth Liberation Sans text
#include "Global.h"
#include "Icon.h"
#include "NT35510.h"
#include "main.h"
#include "string.h"

// clang-format off

class Lcd {
   private:
    /* Panel State ------------------------------------------------ */

    uint16_t width;                                                     // Active logical panel width
    uint16_t height;                                                    // Active logical panel height
    RGB16Color foreColor;                                               // Current drawing foreground color
    RGB16Color backColor;                                               // Current drawing background color
    LcdRotation rotation;                                               // Current LCD rotation mode

    /* Font Rendering State -------------------------------------- */

    LcdFont font;                                                       // Active font preset
    LcdAlign fontAlignment;                                             // Current text alignment mode
    const uint16_t* fontData;                                           // Pointer to selected font bitmap table
    uint16_t fontSpacing;                                               // Extra pixel spacing between characters
    uint16_t fontWidth;                                                 // Glyph width for selected font
    uint16_t fontHeight;                                                // Glyph height for selected font

    /* Custom: protected area (full-screen pages) ---------------- */
    // While active, any drawing that touches this rectangle is skipped, so background
    // UI updates can't scribble over a page. The page itself drops protection to draw.
    bool protectActive = false;
    uint16_t protectX0 = 0, protectY0 = 0, protectX1 = 0, protectY1 = 0;

    /* Low-Level Bus Primitives ---------------------------------- */

    ALWAYSINLINE void writeCommand(uint16_t command) {
        LCD_RS_GPIO_Port->BSRR = (uint32_t)LCD_RS_Pin << 16U;
        LCD_DATA_GPIO_Port->ODR = command;
        LCD_WR_GPIO_Port->BSRR = (uint32_t)LCD_WR_Pin << 16U;           // Low
        LCD_WR_GPIO_Port->BSRR = (uint32_t)LCD_WR_Pin;                  // High
    }

    ALWAYSINLINE void writeData(uint16_t data) {
        LCD_RS_GPIO_Port->BSRR = (uint32_t)LCD_RS_Pin;
        LCD_DATA_GPIO_Port->ODR = data;
        LCD_WR_GPIO_Port->BSRR = (uint32_t)LCD_WR_Pin << 16U;           // Low
        LCD_WR_GPIO_Port->BSRR = (uint32_t)LCD_WR_Pin;                  // High
    }

    /* Private Helper Functions ---------------------------------- */

    void setAddressWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);
    void clearAddressWindow();
    void fastFill(RGB16Color color, uint32_t pix);
    uint8_t getLetter(char letter);
    RGB16Color alphaColor(RGB16Color color_, uint8_t alpha);
    RGB16Color alphaColor(struct RGB24RawColor color_, uint8_t alpha);
    RGB16Color convertColor(struct RGB24RawColor color_);

   public:
    /* Lifecycle -------------------------------------------------- */

    Lcd(LcdRotation rotation_, RGB16Color foreColor_, RGB16Color backColor_, LcdFont font_);
    ~Lcd();

    /* State Accessors ------------------------------------------- */

    uint16_t getWidth() const { return width; }
    uint16_t getHeight() const { return height; }
    void setForeColor(RGB16Color color_) { foreColor = themeMap(color_); }  // custom theme hook
    RGB16Color getForeColor() const { return foreColor; }
    void setBackColor(RGB16Color color_) { backColor = themeMap(color_); }  // custom theme hook
    RGB16Color getBackColor() const { return backColor; }
    void setRotation(LcdRotation rotation_);
    LcdRotation getRotation() const { return rotation; }
    void setFont(LcdFont font_);
    LcdFont getFont() const { return font; }
    void setSpacing(uint16_t spacing_) { fontSpacing = spacing_; }
    uint16_t getSpacing() const { return fontSpacing; }
    void setAlignment(LcdAlign align_) { fontAlignment = align_; }
    LcdAlign getAlignment() const { return fontAlignment; }

    /* Core Display Functions ------------------------------------ */

    void initialize();
    void clearScreen();
    void fillScreen();
    void fillScreen(RGB16Color color);

    /* Primitive Drawing Functions ------------------------------- */

    void drawPixel(uint16_t x, uint16_t y);
    void drawHLine(uint16_t x, uint16_t y, int16_t l);
    void drawVLine(uint16_t x, uint16_t y, int16_t l);
    void drawLine(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);
    void drawRect(uint16_t x, uint16_t y, uint32_t w, uint32_t h);
    void fillRect(uint16_t x, uint16_t y, uint32_t w, uint32_t h);
    void drawCircle(uint16_t x, uint16_t y, uint16_t r);
    void drawCircleHelper(uint16_t x, uint16_t y, uint16_t r, uint8_t cornername);
    void drawQuarterCircle(uint16_t x, uint16_t y, uint16_t r, uint8_t quarter);
    void drawHalfCircle(uint16_t x, uint16_t y, uint16_t r, uint8_t half);
    void fillCircle(uint16_t x, uint16_t y, uint16_t r);
    void fillCircleHelper(uint16_t x, uint16_t y, uint16_t r, uint8_t cornername, uint16_t delta);
    void drawTriangle(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t x3, uint16_t y3);
    void fillTriangle(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t x3, uint16_t y3);

    /* Primitive Clear Functions --------------------------------- */

    void clearHLine(uint16_t x, uint16_t y, uint16_t l);
    void clearVLine(uint16_t x, uint16_t y, uint16_t l);
    void clearRect(uint16_t x, uint16_t y, uint32_t w, uint32_t h);

    /* Image Drawing Functions ----------------------------------- */

    void drawRGB16Image(const RGB16Color* indexPtr, const uint8_t* pixelPtr, uint8_t indexSize, uint16_t x, uint16_t y, uint16_t w, uint16_t h);
    void drawRGB16Image(const RGB16Color* indexPtr, const uint8_t* pixelPtr, uint8_t indexSize, uint8_t alpha, uint16_t x, uint16_t y, uint16_t w, uint16_t h);
    void drawRGB16ImagePartial(const RGB16Color* indexPtr, const uint8_t* pixelPtr, uint8_t indexSize, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t xStart, uint16_t xWidth);
    void drawRGB24Image(const RGB24RawColor* indexPtr, const uint8_t* pixelPtr, uint8_t indexSize, uint16_t x, uint16_t y, uint16_t w, uint16_t h);
    void drawRGB24Image(const RGB24RawColor* indexPtr, const uint8_t* pixelPtr, uint8_t indexSize, uint8_t alpha, uint16_t x, uint16_t y, uint16_t w, uint16_t h);
    void fadeRGB16Image(const RGB16Color* indexPtr, const uint8_t* pixelPtr, uint8_t indexSize, uint16_t x, uint16_t y, uint16_t w, uint16_t h, bool mode, uint8_t step, uint16_t delay);
    void fadeRGB24Image(const RGB24RawColor* indexPtr, const uint8_t* pixelPtr, uint8_t indexSize, uint16_t x, uint16_t y, uint16_t w, uint16_t h, bool mode, uint8_t step, uint16_t delay);

    /* Startup Alert Functions ----------------------------------- */

    void drawInitSdAlert(SdResult result);
    void drawInitSdReadAlert();
    void clearInitSdAlert();

    /* Text Rendering Functions ---------------------------------- */

    void drawText(const char text[], uint16_t textLength, uint16_t x, uint16_t y);
    void drawNumber(int32_t num, uint8_t numSize, uint16_t x, uint16_t y);

    /* Display Control Functions --------------------------------- */

    /* Custom: protected area ----------------------------------- */

    void setProtect(bool on_, uint16_t x_ = 0, uint16_t y_ = 0, uint16_t w_ = 0, uint16_t h_ = 0) {
        protectActive = on_ && (w_ > 0) && (h_ > 0);
        protectX0 = x_; protectY0 = y_; protectX1 = x_ + w_ - 1; protectY1 = y_ + h_ - 1;
    }
    bool getProtect() const { return protectActive; }
    /// Custom: colour the first chars_ characters of the NEXT drawText (smooth font only), so a
    /// summary line can lead with a highlighted word laid out exactly like the rest of the line.
    void setAccentPrefix(uint8_t chars_, RGB16Color color_) { accentChars = chars_; accentColor = color_; }
    uint8_t accentChars = 0;
    bool sansForce = false;   // custom: smooth font for the next texts even outside the page area
    RGB16Color accentColor = 0;
    bool isProtected(int32_t x_, int32_t y_, int32_t w_, int32_t h_) const {
        if (!protectActive || (w_ <= 0) || (h_ <= 0)) return false;
        return !((x_ + w_ - 1 < protectX0) || (x_ > protectX1) || (y_ + h_ - 1 < protectY0) || (y_ > protectY1));
    }
    uint16_t getFontWidth() const { return fontWidth; }
    void drawColumn(uint16_t x, uint16_t y, uint16_t h, const RGB16Color* colors);   // custom: one column of ready-made pixels
    uint16_t getFontHeight() const { return fontHeight; }

#ifdef DB1200_BUILD
    /* DB1200 build: the knob modules (Db1200/Db1200Glass.cpp) ---- */
    // Each knob slot is a module: a dark body, a numbered dot in the knob's colour and a green
    // LCD readout. Anything the menus draw there is recoloured to match, black fills repaint
    // the module, and the value text becomes dot-matrix on the glass.
    enum DbKind : uint8_t { DB_DRAW = 0, DB_FILL_BACK = 1, DB_FILL_FORE = 2 };
    struct DbGuard {
        Lcd& l;
        RGB16Color f, b;
        int32_t x, y, w, h;
        bool restore, repaint;
        DbGuard(Lcd& l_, int32_t x_, int32_t y_, int32_t w_, int32_t h_, DbKind kind_);
        ~DbGuard();
    };
    bool dbGlassText(const char text_[], uint16_t n_, uint16_t x_, uint16_t y_);
    void dbRepaint(int32_t x_, int32_t y_, int32_t w_, int32_t h_);
    void dbPaintModules();
    void dbPaintStripe(uint8_t k_);
#endif

    void invertDisplay(bool invert);
    void displayOn();
    void displayOff();
};

// clang-format on

#endif
