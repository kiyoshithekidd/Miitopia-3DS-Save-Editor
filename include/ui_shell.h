#pragma once

#include "miitopia_save.h"

#ifndef HOST_TEST
#include <3ds.h>
#include <citro2d.h>

namespace Theme {
    inline u32 colBgTop()      { return C2D_Color32(246, 238, 219, 255); }
    inline u32 colBgBot()      { return C2D_Color32(239, 227, 200, 255); }
    inline u32 colHeader()     { return C2D_Color32(35,  75,  122, 255); }
    inline u32 colGold()       { return C2D_Color32(217, 164, 65,  255); }
    inline u32 colCrimson()    { return C2D_Color32(181, 62,  46,  255); }
    inline u32 colCard()       { return C2D_Color32(255, 251, 240, 255); }
    inline u32 colCardBorder() { return C2D_Color32(200, 181, 147, 255); }
    inline u32 colRowSel()     { return C2D_Color32(251, 228, 168, 255); }
    inline u32 colTextDark()   { return C2D_Color32(58,  34,  28,  255); }
    inline u32 colTextLight()  { return C2D_Color32(255, 251, 240, 255); }
    inline u32 colTextMuted()  { return C2D_Color32(122, 102, 86,  255); }
    inline u32 colShadowLt()   { return C2D_Color32(255, 255, 255, 190); }
    inline u32 colShadowDk()   { return C2D_Color32(20,  35,  58,  200); }
    inline u32 colErrorBg()    { return C2D_Color32(251, 234, 230, 255); }
    inline u32 colOkGreen()    { return C2D_Color32(46,  125, 68,  255); }
    inline u32 colBadgeRo()    { return C2D_Color32(84,  110, 122, 255); }
}

struct UIRow {
    char label[64];
    char value[48];
    u32 valueColor;
};

struct TouchButton {
    float x, y, w, h;
    u32 keyMask;
    const char* label;
    u32 bgColor;
    u32 borderColor;
    u32 textColor;
};

struct UIShellContext {
    C3D_RenderTarget* topTarget;
    C3D_RenderTarget* bottomTarget;
    C2D_TextBuf topBuf;
    C2D_TextBuf bottomBuf;
};

static const int MAX_VISIBLE_ROWS = 9;

void initServices(UIShellContext& ctx);
void exitServices(UIShellContext& ctx);

void drawPanel(float x, float y, float w, float h, float z, u32 fillColor, u32 borderColor);
void drawBadge(C2D_TextBuf buf, float x, float y, float w, float h,
               const char* label, u32 bgColor, u32 borderColor, u32 textColor);

void drawTextShadowed(C2D_TextBuf buf, const char* str, float x, float y,
                      float scaleX, float scaleY, u32 color, u32 shadowColor);
void drawTextRight(C2D_TextBuf buf, const char* str, float rightX, float y,
                   float scaleX, float scaleY, u32 color, u32 shadowColor);

void renderBusyFrame(UIShellContext& ctx, const char* title, const char* subtitle, bool readOnlyBadge = false);

void drawTopListFrame(UIShellContext& ctx,
                      const char* headerTitle,
                      const char* regionBadge,
                      const char* sourceBadge,
                      bool readOnlyBadge,
                      const std::vector<UIRow>& rows,
                      int cursorIndex,
                      int scrollOffset);

void drawTopDetailCardFrame(UIShellContext& ctx,
                            const char* headerTitle,
                            const char* cardTitle,
                            bool alertCrimson,
                            const char* regionBadge,
                            const char* sourceBadge,
                            bool readOnlyBadge,
                            const std::vector<UIRow>& infoRows,
                            const char* footerNote);

void drawTopRefusalFrame(UIShellContext& ctx,
                         const char* headerTitle,
                         const char* sourceText,
                         const char* reasonText);

void drawBottomFrame(UIShellContext& ctx,
                     const char* statusTitle,
                     const char* hintText,
                     const char* toastText,
                     const TouchButton* buttons,
                     int buttonCount);

u32 hitTestTouchButtons(const touchPosition& touch, const TouchButton* buttons, int buttonCount);

void adjustListNav(u32 kDown, int totalItems, int& cursorIndex, int& scrollOffset);

#endif
