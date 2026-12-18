#include "ui_shell.h"

#ifndef HOST_TEST

#include <stdio.h>
#include <string.h>

static u32 g_oldTimeLimit = UINT32_MAX;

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
}

void exitServices(UIShellContext& ctx) {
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
        drawBadge(ctx.topBuf, rightEdge, 5.0f, bw, 18.0f, "READ-ONLY",
                  Theme::colBadgeRo(), Theme::colGold(), Theme::colTextLight());
        rightEdge -= 4.0f;
    }
    if (regionBadge && regionBadge[0] != '\0') {
        const float bw = 42.0f;
        rightEdge -= bw;
        drawBadge(ctx.topBuf, rightEdge, 5.0f, bw, 18.0f, regionBadge,
                  Theme::colCrimson(), Theme::colGold(), Theme::colTextLight());
        rightEdge -= 4.0f;
    }
    if (sourceBadge && sourceBadge[0] != '\0') {
        const float bw = 42.0f;
        rightEdge -= bw;
        drawBadge(ctx.topBuf, rightEdge, 5.0f, bw, 18.0f, sourceBadge,
                  Theme::colCard(), Theme::colGold(), Theme::colTextDark());
    }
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
    drawTopHeaderBar(ctx, title ? title : "Working...", nullptr, nullptr, readOnlyBadge);
    drawPanel(28.0f, 64.0f, 344.0f, 110.0f, 0.30f, Theme::colCard(), Theme::colGold());
    drawTextShadowed(ctx.topBuf, subtitle ? subtitle : "Please wait...",
                     46.0f, 102.0f, 0.44f, 0.44f,
                     Theme::colTextDark(), Theme::colShadowLt());

    C2D_TargetClear(ctx.bottomTarget, Theme::colBgBot());
    C2D_SceneBegin(ctx.bottomTarget);
    drawPanel(16.0f, 20.0f, 288.0f, 52.0f, 0.25f, Theme::colHeader(), Theme::colGold());
    drawTextShadowed(ctx.bottomBuf, "Miitopia 3DS Save Editor",
                     52.0f, 36.0f, 0.50f, 0.50f,
                     Theme::colTextLight(), Theme::colShadowDk());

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
        }

        drawTextShadowed(ctx.topBuf, rows[idx].label, 24.0f, rowY + 2.0f, 0.42f, 0.42f,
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

    drawTopHeaderBar(ctx, headerTitle, regionBadge, sourceBadge, readOnlyBadge);

    u32 cardBg = alertCrimson ? Theme::colErrorBg() : Theme::colCard();
    u32 accent = alertCrimson ? Theme::colCrimson() : Theme::colHeader();
    u32 border = alertCrimson ? Theme::colCrimson() : Theme::colGold();
    drawPanel(14.0f, 38.0f, 372.0f, 192.0f, 0.30f, cardBg, border);
    C2D_DrawRectSolid(14.0f, 38.0f, 0.36f, 372.0f, 22.0f, accent);
    drawTextShadowed(ctx.topBuf, cardTitle ? cardTitle : "Details",
                     24.0f, 41.0f, 0.43f, 0.43f,
                     Theme::colTextLight(), Theme::colShadowDk());

    int shown = (int)infoRows.size();
    if (shown > 6) shown = 6;
    for (int i = 0; i < shown; i++) {
        float ry = 65.0f + (float)(i * 19);
        drawPanel(22.0f, ry, 356.0f, 17.0f, 0.33f, Theme::colCard(), Theme::colCardBorder());
        drawTextShadowed(ctx.topBuf, infoRows[i].label, 28.0f, ry + 1.0f, 0.38f, 0.38f,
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

    drawTopHeaderBar(ctx, headerTitle ? headerTitle : "Save Refused", nullptr, nullptr, true);
    drawPanel(18.0f, 44.0f, 364.0f, 176.0f, 0.30f, Theme::colErrorBg(), Theme::colCrimson());
    C2D_DrawRectSolid(18.0f, 44.0f, 0.36f, 364.0f, 22.0f, Theme::colCrimson());
    drawTextShadowed(ctx.topBuf, "Cannot Edit or Open Save Safely", 28.0f, 47.0f, 0.44f, 0.44f,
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

    // Warm storybook title banner on bottom screen
    drawPanel(12.0f, 10.0f, 296.0f, 42.0f, 0.28f, Theme::colHeader(), Theme::colGold());
    drawTextShadowed(ctx.bottomBuf, "Miitopia 3DS Save Editor", 52.0f, 15.0f, 0.48f, 0.48f,
                     Theme::colTextLight(), Theme::colShadowDk());
    drawTextShadowed(ctx.bottomBuf, statusTitle ? statusTitle : "Milestone 2: Backup & Restore",
                     24.0f, 34.0f, 0.36f, 0.36f,
                     Theme::colRowSel(), Theme::colShadowDk());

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

#endif
