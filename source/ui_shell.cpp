#include "ui_shell.h"

#ifndef HOST_TEST

#include "sprites.h"

#include <stdio.h>
#include <string.h>

static u32 g_oldTimeLimit = UINT32_MAX;

static bool drawSpriteAt(C2D_SpriteSheet sheet, size_t idx, float x, float y, float z,
                         float scaleX = 1.0f, float scaleY = 1.0f) {
    if (!sheet || idx >= C2D_SpriteSheetCount(sheet)) return false;
    C2D_DrawImageAt(C2D_SpriteSheetGetImage(sheet, idx), x, y, z, nullptr, scaleX, scaleY);
    return true;
}

static bool iconIdToSpriteIdx(UIIconId icon, size_t& outIdx) {
    switch (icon) {
        case UI_ICON_GOLD:    outIdx = sprites_icon_gold_idx;    return true;
        case UI_ICON_TICKETS: outIdx = sprites_icon_tickets_idx; return true;
        case UI_ICON_BANANAS: outIdx = sprites_icon_bananas_idx; return true;
        case UI_ICON_CANDIES: outIdx = sprites_icon_candies_idx; return true;
        case UI_ICON_BACKUP:  outIdx = sprites_icon_backup_idx;  return true;
        case UI_ICON_RESTORE: outIdx = sprites_icon_restore_idx; return true;
        case UI_ICON_PARTY:   outIdx = sprites_icon_party_idx;   return true;
        case UI_ICON_FILES:   outIdx = sprites_icon_files_idx;   return true;
        case UI_ICON_LOG:     outIdx = sprites_icon_log_idx;     return true;
        case UI_ICON_SWITCH:  outIdx = sprites_icon_switch_idx;  return true;
        case UI_ICON_TARGET:  outIdx = sprites_icon_target_idx;  return true;
        case UI_ICON_OK:      outIdx = sprites_icon_ok_idx;      return true;
        case UI_ICON_ALERT:   outIdx = sprites_alert_shield_idx; return true;
        default:              return false;
    }
}

static bool regionBadgeToSpriteIdx(const char* badge, size_t& outIdx) {
    if (!badge) return false;
    if (strcmp(badge, "US") == 0)    { outIdx = sprites_badge_us_idx;   return true; }
    if (strcmp(badge, "EU") == 0)    { outIdx = sprites_badge_eu_idx;   return true; }
    if (strcmp(badge, "JP") == 0)    { outIdx = sprites_badge_jp_idx;   return true; }
    if (strcmp(badge, "US/EU") == 0) { outIdx = sprites_badge_useu_idx; return true; }
    return false;
}

static bool sourceBadgeToSpriteIdx(const char* badge, size_t& outIdx) {
    if (!badge) return false;
    if (strcmp(badge, "CART") == 0) { outIdx = sprites_badge_cart_idx; return true; }
    if (strcmp(badge, "SD") == 0)   { outIdx = sprites_badge_sd_idx;   return true; }
    if (strcmp(badge, "CHK") == 0)  { outIdx = sprites_badge_chk_idx;  return true; }
    if (strcmp(badge, "TEST") == 0) { outIdx = sprites_badge_test_idx; return true; }
    return false;
}

void initServices(UIShellContext& ctx) {
    hidInit();
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();
    APT_GetAppCpuTimeLimit(&g_oldTimeLimit);
    APT_SetAppCpuTimeLimit(30);
    gfxSetScreenFormat(GFX_BOTTOM, GSP_BGR8_OES);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);

    ctx.topTarget = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    ctx.bottomTarget = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    ctx.topBuf = C2D_TextBufNew(4096);
    ctx.bottomBuf = C2D_TextBufNew(4096);
    ctx.romfsMounted = R_SUCCEEDED(romfsInit());
    ctx.spriteSheet = ctx.romfsMounted ? C2D_SpriteSheetLoad("romfs:/gfx/sprites.t3x") : nullptr;
}

void exitServices(UIShellContext& ctx) {
    if (ctx.spriteSheet) {
        C2D_SpriteSheetFree(ctx.spriteSheet);
        ctx.spriteSheet = nullptr;
    }
    if (ctx.romfsMounted) {
        romfsExit();
        ctx.romfsMounted = false;
    }
    if (ctx.topBuf) C2D_TextBufDelete(ctx.topBuf);
    if (ctx.bottomBuf) C2D_TextBufDelete(ctx.bottomBuf);
    ctx.topBuf = nullptr;
    ctx.bottomBuf = nullptr;
    if (g_oldTimeLimit != UINT32_MAX) {
        APT_SetAppCpuTimeLimit(g_oldTimeLimit);
    }
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    hidExit();
}

void drawPanel(float x, float y, float w, float h, float z, u32 fillColor, u32 borderColor) {
    C2D_DrawRectSolid(x, y, z, w, h, borderColor);
    if (w > 2.0f && h > 2.0f) {
        C2D_DrawRectSolid(x + 1.0f, y + 1.0f, z + 0.02f, w - 2.0f, h - 2.0f, fillColor);
    }
}

void drawTextShadowed(C2D_TextBuf buf, const char* str, float x, float y,
                      float scaleX, float scaleY, u32 color, u32 shadowColor) {
    if (!str || str[0] == '\0') return;
    C2D_Text txt;
    C2D_TextParse(&txt, buf, str);
    C2D_TextOptimize(&txt);
    C2D_DrawText(&txt, C2D_WithColor, x + 1.0f, y + 1.0f, 0.58f, scaleX, scaleY, shadowColor);
    C2D_DrawText(&txt, C2D_WithColor, x, y, 0.65f, scaleX, scaleY, color);
}

void drawTextRight(C2D_TextBuf buf, const char* str, float rightX, float y,
                   float scaleX, float scaleY, u32 color, u32 shadowColor) {
    if (!str || str[0] == '\0') return;
    C2D_Text txt;
    C2D_TextParse(&txt, buf, str);
    C2D_TextOptimize(&txt);
    float tw = 0.0f, th = 0.0f;
    C2D_TextGetDimensions(&txt, scaleX, scaleY, &tw, &th);
    float x = rightX - tw;
    C2D_DrawText(&txt, C2D_WithColor, x + 1.0f, y + 1.0f, 0.58f, scaleX, scaleY, shadowColor);
    C2D_DrawText(&txt, C2D_WithColor, x, y, 0.65f, scaleX, scaleY, color);
}

void drawBadge(C2D_TextBuf buf, float x, float y, float w, float h,
               const char* label, u32 bgColor, u32 borderColor, u32 textColor) {
    drawPanel(x, y, w, h, 0.40f, bgColor, borderColor);
    if (!label || label[0] == '\0') return;
    C2D_Text txt;
    C2D_TextParse(&txt, buf, label);
    C2D_TextOptimize(&txt);
    float tw = 0.0f, th = 0.0f;
    C2D_TextGetDimensions(&txt, 0.36f, 0.36f, &tw, &th);
    float tx = x + (w - tw) * 0.5f;
    float ty = y + (h - th) * 0.5f - 1.0f;
    C2D_DrawText(&txt, C2D_WithColor, tx, ty, 0.65f, 0.36f, 0.36f, textColor);
}

static void drawTopHeaderBar(UIShellContext& ctx,
                             const char* headerTitle,
                             const char* regionBadge,
                             const char* sourceBadge,
                             bool readOnlyBadge) {
    // Deep adventure-blue header with a warm gold underline
    C2D_DrawRectSolid(0.0f, 0.0f, 0.25f, 400.0f, 28.0f, Theme::colHeader());
    C2D_DrawRectSolid(0.0f, 28.0f, 0.28f, 400.0f, 2.0f, Theme::colGold());
    drawTextShadowed(ctx.topBuf, headerTitle ? headerTitle : "Miitopia Save Editor",
                     10.0f, 6.0f, 0.45f, 0.45f,
                     Theme::colTextLight(), Theme::colShadowDk());

    float rightEdge = 392.0f;
    if (readOnlyBadge) {
        const float bw = 58.0f;
        rightEdge -= bw;
        if (!drawSpriteAt(ctx.spriteSheet, sprites_badge_ro_idx, rightEdge, 5.0f, 0.50f)) {
            drawBadge(ctx.topBuf, rightEdge, 5.0f, bw, 18.0f, "READ-ONLY",
                      Theme::colBadgeRo(), Theme::colGold(), Theme::colTextLight());
        }
        rightEdge -= 4.0f;
    }
    if (regionBadge && regionBadge[0] != '\0') {
        const float bw = 42.0f;
        rightEdge -= bw;
        size_t sIdx = 0;
        if (!regionBadgeToSpriteIdx(regionBadge, sIdx) ||
            !drawSpriteAt(ctx.spriteSheet, sIdx, rightEdge, 5.0f, 0.50f)) {
            drawBadge(ctx.topBuf, rightEdge, 5.0f, bw, 18.0f, regionBadge,
                      Theme::colCrimson(), Theme::colGold(), Theme::colTextLight());
        }
        rightEdge -= 4.0f;
    }
    if (sourceBadge && sourceBadge[0] != '\0') {
        const float bw = 42.0f;
        rightEdge -= bw;
        size_t sIdx = 0;
        if (!sourceBadgeToSpriteIdx(sourceBadge, sIdx) ||
            !drawSpriteAt(ctx.spriteSheet, sIdx, rightEdge, 5.0f, 0.50f)) {
            drawBadge(ctx.topBuf, rightEdge, 5.0f, bw, 18.0f, sourceBadge,
                      Theme::colCard(), Theme::colGold(), Theme::colTextDark());
        }
    }
}

static void drawBottomHeaderBanner(UIShellContext& ctx, const char* statusTitle) {
    bool drewBanner = drawSpriteAt(ctx.spriteSheet, sprites_banner_emblem_idx, 12.0f, 10.0f, 0.34f);
    if (!drewBanner) {
        drawPanel(12.0f, 10.0f, 296.0f, 42.0f, 0.28f, Theme::colHeader(), Theme::colGold());
    }
    float titleX = drewBanner ? 62.0f : 52.0f;
    float subX = drewBanner ? 62.0f : 24.0f;
    drawTextShadowed(ctx.bottomBuf, "Miitopia 3DS Save Editor", titleX, 14.0f, 0.45f, 0.45f,
                     Theme::colTextLight(), Theme::colShadowDk());
    drawTextShadowed(ctx.bottomBuf, statusTitle ? statusTitle : "v1.0.0 | Safe Resource Editor",
                     subX, 33.0f, 0.35f, 0.35f,
                     Theme::colRowSel(), Theme::colShadowDk());
}

static void wrapTextBlock(const char* input, char* outBuf, size_t outSize, size_t softLimit, size_t hardLimit) {
    if (!outBuf || outSize == 0) return;
    outBuf[0] = '\0';
    if (!input) return;

    size_t outPos = 0;
    size_t lineLen = 0;
    for (size_t i = 0; input[i] != '\0' && outPos + 2 < outSize; i++) {
        char c = input[i];
        if (c == '\n') {
            outBuf[outPos++] = '\n';
            lineLen = 0;
            continue;
        }
        if (lineLen >= softLimit && c == ' ') {
            outBuf[outPos++] = '\n';
            lineLen = 0;
            continue;
        }
        if (lineLen >= hardLimit) {
            outBuf[outPos++] = '\n';
            lineLen = 0;
        }
        outBuf[outPos++] = c;
        lineLen++;
    }
    outBuf[outPos] = '\0';
}

void renderBusyFrame(UIShellContext& ctx, const char* title, const char* subtitle, bool readOnlyBadge) {
    if (!ctx.topTarget || !ctx.bottomTarget || !ctx.topBuf || !ctx.bottomBuf) return;

    C2D_TextBufClear(ctx.topBuf);
    C2D_TextBufClear(ctx.bottomBuf);
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);

    C2D_TargetClear(ctx.topTarget, Theme::colBgTop());
    C2D_SceneBegin(ctx.topTarget);
    drawSpriteAt(ctx.spriteSheet, sprites_top_bg_idx, 0.0f, 0.0f, 0.05f);
    drawTopHeaderBar(ctx, title ? title : "Working...", nullptr, nullptr, readOnlyBadge);
    drawPanel(28.0f, 64.0f, 344.0f, 110.0f, 0.30f, Theme::colCard(), Theme::colGold());
    drawTextShadowed(ctx.topBuf, subtitle ? subtitle : "Please wait...",
                     46.0f, 102.0f, 0.44f, 0.44f,
                     Theme::colTextDark(), Theme::colShadowLt());

    C2D_TargetClear(ctx.bottomTarget, Theme::colBgBot());
    C2D_SceneBegin(ctx.bottomTarget);
    drawSpriteAt(ctx.spriteSheet, sprites_bottom_bg_idx, 0.0f, 0.0f, 0.05f);
    drawBottomHeaderBanner(ctx, "Working...");

    C3D_FrameEnd(0);
}

void drawTopListFrame(UIShellContext& ctx,
                      const char* headerTitle,
                      const char* regionBadge,
                      const char* sourceBadge,
                      bool readOnlyBadge,
                      const std::vector<UIRow>& rows,
                      int cursorIndex,
                      int scrollOffset) {
    C2D_TargetClear(ctx.topTarget, Theme::colBgTop());
    C2D_SceneBegin(ctx.topTarget);
    drawSpriteAt(ctx.spriteSheet, sprites_top_bg_idx, 0.0f, 0.0f, 0.05f);

    drawTopHeaderBar(ctx, headerTitle, regionBadge, sourceBadge, readOnlyBadge);

    int totalRows = (int)rows.size();
    for (int r = 0; r < MAX_VISIBLE_ROWS && (scrollOffset + r) < totalRows; r++) {
        int idx = scrollOffset + r;
        bool isSel = (idx == cursorIndex);
        float rowY = 36.0f + (float)(r * 22);

        u32 fillCol = isSel ? Theme::colRowSel() : Theme::colCard();
        u32 borderCol = isSel ? Theme::colGold() : Theme::colCardBorder();
        drawPanel(14.0f, rowY, 372.0f, 19.0f, 0.30f, fillCol, borderCol);

        if (isSel) {
            C2D_DrawRectSolid(15.0f, rowY + 1.0f, 0.38f, 4.0f, 17.0f, Theme::colCrimson());
            drawSpriteAt(ctx.spriteSheet, sprites_cursor_pointer_idx, 1.0f, rowY + 2.5f, 0.50f);
        }

        float labelX = 24.0f;
        size_t iconIdx = 0;
        if (iconIdToSpriteIdx(rows[idx].icon, iconIdx) &&
            drawSpriteAt(ctx.spriteSheet, iconIdx, 22.0f, rowY + 1.5f, 0.50f)) {
            labelX = 42.0f;
        }

        drawTextShadowed(ctx.topBuf, rows[idx].label, labelX, rowY + 2.0f, 0.42f, 0.42f,
                         Theme::colTextDark(), Theme::colShadowLt());

        if (rows[idx].value[0] != '\0') {
            u32 valCol = (rows[idx].valueColor != 0)
                ? rows[idx].valueColor
                : (isSel ? Theme::colCrimson() : Theme::colTextDark());
            drawTextRight(ctx.topBuf, rows[idx].value, 378.0f, rowY + 2.0f, 0.41f, 0.41f,
                          valCol, Theme::colShadowLt());
        }
    }

    if (totalRows > MAX_VISIBLE_ROWS) {
        const float trackX = 391.0f;
        const float trackY = 36.0f;
        const float trackH = 195.0f;
        C2D_DrawRectSolid(trackX, trackY, 0.28f, 4.0f, trackH, Theme::colCardBorder());
        float thumbH = (trackH * (float)MAX_VISIBLE_ROWS) / (float)totalRows;
        if (thumbH < 18.0f) thumbH = 18.0f;
        float maxScroll = (float)(totalRows - MAX_VISIBLE_ROWS);
        float frac = (maxScroll > 0.0f) ? ((float)scrollOffset / maxScroll) : 0.0f;
        float thumbY = trackY + frac * (trackH - thumbH);
        C2D_DrawRectSolid(trackX, thumbY, 0.36f, 4.0f, thumbH, Theme::colCrimson());
    }
}

void drawTopDetailCardFrame(UIShellContext& ctx,
                            const char* headerTitle,
                            const char* cardTitle,
                            bool alertCrimson,
                            const char* regionBadge,
                            const char* sourceBadge,
                            bool readOnlyBadge,
                            const std::vector<UIRow>& infoRows,
                            const char* footerNote) {
    C2D_TargetClear(ctx.topTarget, Theme::colBgTop());
    C2D_SceneBegin(ctx.topTarget);
    drawSpriteAt(ctx.spriteSheet, sprites_top_bg_idx, 0.0f, 0.0f, 0.05f);

    drawTopHeaderBar(ctx, headerTitle, regionBadge, sourceBadge, readOnlyBadge);

    u32 cardBg = alertCrimson ? Theme::colErrorBg() : Theme::colCard();
    u32 accent = alertCrimson ? Theme::colCrimson() : Theme::colHeader();
    u32 border = alertCrimson ? Theme::colCrimson() : Theme::colGold();
    drawPanel(14.0f, 38.0f, 372.0f, 192.0f, 0.30f, cardBg, border);
    C2D_DrawRectSolid(14.0f, 38.0f, 0.36f, 372.0f, 22.0f, accent);

    float titleX = 24.0f;
    if (alertCrimson && drawSpriteAt(ctx.spriteSheet, sprites_alert_shield_idx, 19.0f, 40.0f, 0.50f)) {
        titleX = 42.0f;
    }
    drawTextShadowed(ctx.topBuf, cardTitle ? cardTitle : "Details",
                     titleX, 41.0f, 0.43f, 0.43f,
                     Theme::colTextLight(), Theme::colShadowDk());

    int shown = (int)infoRows.size();
    if (shown > 6) shown = 6;
    for (int i = 0; i < shown; i++) {
        float ry = 65.0f + (float)(i * 19);
        drawPanel(22.0f, ry, 356.0f, 17.0f, 0.33f, Theme::colCard(), Theme::colCardBorder());
        float lblX = 28.0f;
        size_t iconIdx = 0;
        if (iconIdToSpriteIdx(infoRows[i].icon, iconIdx) &&
            drawSpriteAt(ctx.spriteSheet, iconIdx, 26.0f, ry + 1.5f, 0.50f, 0.875f, 0.875f)) {
            lblX = 44.0f;
        }
        drawTextShadowed(ctx.topBuf, infoRows[i].label, lblX, ry + 1.0f, 0.38f, 0.38f,
                         Theme::colTextMuted(), Theme::colShadowLt());
        if (infoRows[i].value[0] != '\0') {
            u32 valCol = (infoRows[i].valueColor != 0) ? infoRows[i].valueColor : Theme::colTextDark();
            drawTextRight(ctx.topBuf, infoRows[i].value, 372.0f, ry + 1.0f, 0.38f, 0.38f,
                          valCol, Theme::colShadowLt());
        }
    }

    if (footerNote && footerNote[0] != '\0') {
        char wrapped[320];
        wrapTextBlock(footerNote, wrapped, sizeof(wrapped), 48, 54);
        float noteY = 66.0f + (float)(shown * 19) + 4.0f;
        if (noteY > 184.0f) noteY = 184.0f;
        drawTextShadowed(ctx.topBuf, wrapped, 24.0f, noteY, 0.37f, 0.37f,
                         Theme::colTextDark(), Theme::colShadowLt());
    }
}

void drawTopRefusalFrame(UIShellContext& ctx,
                         const char* headerTitle,
                         const char* sourceText,
                         const char* reasonText) {
    C2D_TargetClear(ctx.topTarget, Theme::colBgTop());
    C2D_SceneBegin(ctx.topTarget);
    drawSpriteAt(ctx.spriteSheet, sprites_top_bg_idx, 0.0f, 0.0f, 0.05f);

    drawTopHeaderBar(ctx, headerTitle ? headerTitle : "Save Refused", nullptr, nullptr, true);
    drawPanel(18.0f, 44.0f, 364.0f, 176.0f, 0.30f, Theme::colErrorBg(), Theme::colCrimson());
    C2D_DrawRectSolid(18.0f, 44.0f, 0.36f, 364.0f, 22.0f, Theme::colCrimson());

    float titleX = 28.0f;
    if (drawSpriteAt(ctx.spriteSheet, sprites_alert_shield_idx, 22.0f, 46.0f, 0.50f)) {
        titleX = 45.0f;
    }
    drawTextShadowed(ctx.topBuf, "Cannot Edit or Open Save Safely", titleX, 47.0f, 0.44f, 0.44f,
                     Theme::colTextLight(), Theme::colShadowDk());

    if (sourceText && sourceText[0] != '\0') {
        drawTextShadowed(ctx.topBuf, sourceText, 28.0f, 76.0f, 0.39f, 0.39f,
                         Theme::colTextMuted(), Theme::colShadowLt());
    }

    char wrapped[320];
    wrapTextBlock(reasonText, wrapped, sizeof(wrapped), 42, 48);

    drawTextShadowed(ctx.topBuf, wrapped, 28.0f, 102.0f, 0.42f, 0.42f,
                     Theme::colTextDark(), Theme::colShadowLt());
}

void drawBottomFrame(UIShellContext& ctx,
                     const char* statusTitle,
                     const char* hintText,
                     const char* toastText,
                     const TouchButton* buttons,
                     int buttonCount) {
    C2D_TargetClear(ctx.bottomTarget, Theme::colBgBot());
    C2D_SceneBegin(ctx.bottomTarget);
    drawSpriteAt(ctx.spriteSheet, sprites_bottom_bg_idx, 0.0f, 0.0f, 0.05f);

    drawBottomHeaderBanner(ctx, statusTitle);

    // Footer card with controls / read-only notice / toast
    drawPanel(12.0f, 60.0f, 296.0f, 114.0f, 0.28f, Theme::colCard(), Theme::colCardBorder());
    if (hintText && hintText[0] != '\0') {
        drawTextShadowed(ctx.bottomBuf, hintText, 22.0f, 70.0f, 0.40f, 0.40f,
                         Theme::colTextDark(), Theme::colShadowLt());
    }
    if (toastText && toastText[0] != '\0') {
        drawPanel(18.0f, 142.0f, 284.0f, 24.0f, 0.34f, Theme::colRowSel(), Theme::colGold());
        drawTextShadowed(ctx.bottomBuf, toastText, 24.0f, 146.0f, 0.38f, 0.38f,
                         Theme::colCrimson(), Theme::colShadowLt());
    }

    for (int i = 0; i < buttonCount; i++) {
        const TouchButton& b = buttons[i];
        drawPanel(b.x, b.y, b.w, b.h, 0.32f, b.bgColor, b.borderColor);
        if (b.label && b.label[0] != '\0') {
            C2D_Text txt;
            C2D_TextParse(&txt, ctx.bottomBuf, b.label);
            C2D_TextOptimize(&txt);
            float lw = 0.0f, lh = 0.0f;
            C2D_TextGetDimensions(&txt, 0.41f, 0.41f, &lw, &lh);
            float lx = b.x + (b.w - lw) * 0.5f;
            float ly = b.y + (b.h - lh) * 0.5f - 1.0f;
            C2D_DrawText(&txt, C2D_WithColor, lx, ly, 0.65f, 0.41f, 0.41f, b.textColor);
        }
    }
}

#endif

u32 hitTestTouchButtons(const touchPosition& touch, const TouchButton* buttons, int buttonCount) {
    for (int i = 0; i < buttonCount; i++) {
        const TouchButton& b = buttons[i];
        if ((float)touch.px >= b.x && (float)touch.px < (b.x + b.w) &&
            (float)touch.py >= b.y && (float)touch.py < (b.y + b.h)) {
            return b.keyMask;
        }
    }
    return 0;
}

void adjustListNav(u32 kDown, int totalItems, int& cursorIndex, int& scrollOffset) {
    if (totalItems <= 0) {
        cursorIndex = 0;
        scrollOffset = 0;
        return;
    }
    if (cursorIndex >= totalItems) cursorIndex = totalItems - 1;
    if (cursorIndex < 0) cursorIndex = 0;

    if (kDown & KEY_DUP) {
        cursorIndex = (cursorIndex > 0) ? (cursorIndex - 1) : (totalItems - 1);
    }
    if (kDown & KEY_DDOWN) {
        cursorIndex = (cursorIndex < totalItems - 1) ? (cursorIndex + 1) : 0;
    }
    if (cursorIndex < scrollOffset) {
        scrollOffset = cursorIndex;
    }
    if (cursorIndex >= scrollOffset + MAX_VISIBLE_ROWS) {
        scrollOffset = cursorIndex - MAX_VISIBLE_ROWS + 1;
    }
    if (scrollOffset < 0) scrollOffset = 0;
}
