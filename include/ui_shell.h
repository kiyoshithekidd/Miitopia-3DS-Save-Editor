#pragma once

#include "miitopia_save.h"

struct TouchButton {
    float x, y, w, h;
    u32 keyMask;
    const char* label;
    u32 bgColor;
    u32 borderColor;
    u32 textColor;
};

static const int MAX_VISIBLE_ROWS = 9;

u32 hitTestTouchButtons(const touchPosition& touch, const TouchButton* buttons, int buttonCount);
void adjustListNav(u32 kDown, int totalItems, int& cursorIndex, int& scrollOffset);

#ifndef HOST_TEST
#include <3ds.h>
#include <citro2d.h>

namespace Theme {
    inline u32 colBgTop()      { return C2D_Color32(174, 213, 163, 255); }
    inline u32 colBgBot()      { return C2D_Color32(189, 176, 220, 255); }
    inline u32 colHeader()     { return C2D_Color32(44,  140, 156, 255); }
    inline u32 colGold()       { return C2D_Color32(234, 182, 56,  255); }
    inline u32 colCrimson()    { return C2D_Color32(216, 74,  54,  255); }
    inline u32 colCard()       { return C2D_Color32(251, 246, 222, 255); }
    inline u32 colCardBorder() { return C2D_Color32(156, 176, 146, 255); }
    inline u32 colRowSel()     { return C2D_Color32(255, 240, 172, 255); }
    inline u32 colTextDark()   { return C2D_Color32(44,  50,  58,  255); }
    inline u32 colTextLight()  { return C2D_Color32(255, 253, 246, 255); }
    inline u32 colTextMuted()  { return C2D_Color32(100, 110, 118, 255); }
    inline u32 colShadowLt()   { return C2D_Color32(255, 255, 255, 180); }
    inline u32 colShadowDk()   { return C2D_Color32(24,  72,  82,  200); }
    inline u32 colErrorBg()    { return C2D_Color32(254, 236, 230, 255); }
    inline u32 colOkGreen()    { return C2D_Color32(46,  146, 82,  255); }
    inline u32 colBadgeRo()    { return C2D_Color32(75,  79,  92,  255); }
}

enum UIIconId {
    UI_ICON_NONE = 0,
    UI_ICON_GOLD,
    UI_ICON_TICKETS,
    UI_ICON_BANANAS,
    UI_ICON_CANDIES,
    UI_ICON_BACKUP,
    UI_ICON_RESTORE,
    UI_ICON_PARTY,
    UI_ICON_FILES,
    UI_ICON_LOG,
    UI_ICON_SWITCH,
    UI_ICON_TARGET,
    UI_ICON_OK,
    UI_ICON_ALERT
};

struct UIRow {
    char label[64];
    char value[48];
    u32 valueColor;
    UIIconId icon;

    UIRow() : valueColor(0), icon(UI_ICON_NONE) {
        label[0] = '\0';
        value[0] = '\0';
    }
};

struct UIShellContext {
    C3D_RenderTarget* topTarget;
    C3D_RenderTarget* bottomTarget;
    C2D_TextBuf topBuf;
    C2D_TextBuf bottomBuf;
    C2D_SpriteSheet spriteSheet;
    bool romfsMounted;
};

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

#endif
