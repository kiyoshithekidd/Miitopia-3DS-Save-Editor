#include "miitopia_save.h"
#include "save_backend.h"
#include "ui_shell.h"

#include <stdio.h>
#include <string.h>
#include <vector>

static const char* const INSPECT_LOG_PATH = "sdmc:/3ds/mtse/inspect_log.txt";

enum MenuState {
    STATE_SOURCE_PICKER = 0,
    STATE_SUMMARY,
    STATE_PARTY_LIST,
    STATE_FILE_DETAILS,
    STATE_REFUSED
};

static int buildTouchButtons(MenuState state,
                             bool hasMultipleSources,
                             bool hasRawAttempt,
                             TouchButton outBtns[5]) {
    if (state == STATE_REFUSED) {
        int count = 0;
        if (hasMultipleSources) {
            outBtns[count++] = {12.0f, 186.0f, 68.0f, 36.0f, KEY_A, "Switch",
                                Theme::colHeader(), Theme::colGold(), Theme::colTextLight()};
        }
        if (hasRawAttempt) {
            float x = 12.0f + (float)count * 76.0f;
            outBtns[count++] = {x, 186.0f, 68.0f, 36.0f, KEY_X, "Log SD",
                                Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        }
        float rx = 12.0f + (float)count * 76.0f;
        outBtns[count++] = {rx, 186.0f, 68.0f, 36.0f, KEY_Y, "Rescan",
                            Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        outBtns[count++] = {240.0f, 186.0f, 68.0f, 36.0f, KEY_START, "Exit",
                            Theme::colCrimson(), Theme::colGold(), Theme::colTextLight()};
        return count;
    }

    if (state == STATE_SOURCE_PICKER) {
        outBtns[0] = {12.0f,  186.0f, 64.0f, 36.0f, KEY_DUP,   "Up",
                      Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        outBtns[1] = {89.0f,  186.0f, 64.0f, 36.0f, KEY_DDOWN, "Down",
                      Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        outBtns[2] = {167.0f, 186.0f, 64.0f, 36.0f, KEY_A,     "Open",
                      Theme::colHeader(), Theme::colGold(), Theme::colTextLight()};
        outBtns[3] = {244.0f, 186.0f, 64.0f, 36.0f, KEY_START, "Exit",
                      Theme::colCrimson(), Theme::colGold(), Theme::colTextLight()};
        return 4;
    }

    if (state == STATE_PARTY_LIST || state == STATE_FILE_DETAILS) {
        outBtns[0] = {12.0f,  186.0f, 64.0f, 36.0f, KEY_DUP,   "Up",
                      Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        outBtns[1] = {89.0f,  186.0f, 64.0f, 36.0f, KEY_DDOWN, "Down",
                      Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        outBtns[2] = {167.0f, 186.0f, 64.0f, 36.0f, KEY_B,     "Back",
                      Theme::colHeader(), Theme::colGold(), Theme::colTextLight()};
        outBtns[3] = {244.0f, 186.0f, 64.0f, 36.0f, KEY_START, "Exit",
                      Theme::colCrimson(), Theme::colGold(), Theme::colTextLight()};
        return 4;
    }

    outBtns[0] = {12.0f,  186.0f, 64.0f, 36.0f, KEY_DUP,   "Up",
                  Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
    outBtns[1] = {89.0f,  186.0f, 64.0f, 36.0f, KEY_DDOWN, "Down",
                  Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
    outBtns[2] = {167.0f, 186.0f, 64.0f, 36.0f, KEY_A,     "Select",
                  Theme::colHeader(), Theme::colGold(), Theme::colTextLight()};
    outBtns[3] = {244.0f, 186.0f, 64.0f, 36.0f, KEY_START, "Exit",
                  Theme::colCrimson(), Theme::colGold(), Theme::colTextLight()};
    return 4;
}

static bool loadAndValidateSelectedSource(UIShellContext& ui,
                                          const SaveSourceInfo& src,
                                          RawSaveFolder& outRaw,
                                          MiitopiaSaveSummary& outSummary,
                                          bool& outHasRawAttempt,
                                          char* statusToast,
                                          size_t toastSize) {
    renderBusyFrame(ui, "Inspecting Save...", "Reading 7 save files (read-only)...");
    outHasRawAttempt = loadRawSaveFolder(src, outRaw);

    if (!outHasRawAttempt) {
        memset(&outSummary, 0, sizeof(outSummary));
        outSummary.valid = false;
        snprintf(outSummary.refusalReason, sizeof(outSummary.refusalReason),
                 "Failed to read save files from %s.", src.displayLabel);
        return false;
    }

    bool ok = validateAndParseSave(outRaw, src.hintRegion, src.type, outSummary);
    std::string report = formatInspectReport(src, outRaw, outSummary);
    bool logged = writeInspectLog(INSPECT_LOG_PATH, report);
    if (ok && statusToast && toastSize > 0) {
        snprintf(statusToast, toastSize, "%s",
                 logged ? "Inspect log written to sdmc:/3ds/mtse/inspect_log.txt"
                        : "Save loaded (inspect log write failed)");
    }
    return ok;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;

    UIShellContext ui;
    initServices(ui);

    std::vector<SaveSourceInfo> sources;
    int selectedSourceIdx = -1;
    RawSaveFolder currentRaw;
    MiitopiaSaveSummary summary;
    memset(&summary, 0, sizeof(summary));
    bool hasRawAttempt = false;
    char statusToast[96] = "";

    MenuState state = STATE_REFUSED;
    int cursorIndex = 0;
    int scrollOffset = 0;
    int summaryReturnCursor = 0;

    auto rescanAndEnter = [&]() {
        renderBusyFrame(ui, "Scanning Saves...", "Probing Cartridge, SD Digital & Checkpoint...");
        discoverSaveSources(sources);
        selectedSourceIdx = -1;
        hasRawAttempt = false;
        statusToast[0] = '\0';
        cursorIndex = 0;
        scrollOffset = 0;

        if (sources.empty()) {
            memset(&summary, 0, sizeof(summary));
            summary.valid = false;
            snprintf(summary.refusalReason, sizeof(summary.refusalReason),
                     "No Miitopia 3DS save found. Checked Cartridge, SD Digital, "
                     "Checkpoint (0x01B4E/0x01B4F/0x01788), and sdmc:/3ds/mtse/test_save/.");
            state = STATE_REFUSED;
        } else if (sources.size() == 1) {
            selectedSourceIdx = 0;
            bool ok = loadAndValidateSelectedSource(ui, sources[0], currentRaw, summary,
                                                    hasRawAttempt, statusToast, sizeof(statusToast));
            state = ok ? STATE_SUMMARY : STATE_REFUSED;
        } else {
            state = STATE_SOURCE_PICKER;
        }
    };

    rescanAndEnter();

    while (aptMainLoop()) {
        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_TOUCH) {
            touchPosition touch;
            hidTouchRead(&touch);
            TouchButton tBtns[5];
            int tBtnCount = buildTouchButtons(state, sources.size() > 1, hasRawAttempt, tBtns);
            kDown |= hitTestTouchButtons(touch, tBtns, tBtnCount);
        }

        if (kDown & KEY_START) {
            break;
        }

        if (state == STATE_SOURCE_PICKER) {
            adjustListNav(kDown, (int)sources.size(), cursorIndex, scrollOffset);
            if ((kDown & KEY_A) && !sources.empty()) {
                selectedSourceIdx = cursorIndex;
                bool ok = loadAndValidateSelectedSource(ui, sources[selectedSourceIdx],
                                                        currentRaw, summary, hasRawAttempt,
                                                        statusToast, sizeof(statusToast));
                cursorIndex = 0;
                scrollOffset = 0;
                state = ok ? STATE_SUMMARY : STATE_REFUSED;
            } else if (kDown & KEY_Y) {
                rescanAndEnter();
            } else if ((kDown & KEY_B) && summary.valid && selectedSourceIdx >= 0) {
                state = STATE_SUMMARY;
                cursorIndex = summaryReturnCursor;
                scrollOffset = 0;
                adjustListNav(0, 10, cursorIndex, scrollOffset);
            }
        } else if (state == STATE_SUMMARY) {
            const int summaryItemCount = 10;
            adjustListNav(kDown, summaryItemCount, cursorIndex, scrollOffset);

            if (kDown & KEY_A) {
                statusToast[0] = '\0';
                if (cursorIndex >= 2 && cursorIndex <= 5) {
                    snprintf(statusToast, sizeof(statusToast),
                             "M1 Read-Only Inspector: edits unlock in Milestone 3.");
                } else if (cursorIndex == 6) {
                    summaryReturnCursor = cursorIndex;
                    state = STATE_PARTY_LIST;
                    cursorIndex = 0;
                    scrollOffset = 0;
                } else if (cursorIndex == 7) {
                    summaryReturnCursor = cursorIndex;
                    state = STATE_FILE_DETAILS;
                    cursorIndex = 0;
                    scrollOffset = 0;
                } else if (cursorIndex == 8 && selectedSourceIdx >= 0) {
                    std::string report = formatInspectReport(sources[selectedSourceIdx], currentRaw, summary);
                    bool logged = writeInspectLog(INSPECT_LOG_PATH, report);
                    snprintf(statusToast, sizeof(statusToast), "%s",
                             logged ? "Saved sdmc:/3ds/mtse/inspect_log.txt"
                                    : "Failed to write inspect_log.txt");
                } else if (cursorIndex == 9) {
                    summaryReturnCursor = cursorIndex;
                    renderBusyFrame(ui, "Scanning Saves...", "Refreshing available save sources...");
                    discoverSaveSources(sources);
                    cursorIndex = 0;
                    scrollOffset = 0;
                    if (sources.empty()) {
                        memset(&summary, 0, sizeof(summary));
                        summary.valid = false;
                        snprintf(summary.refusalReason, sizeof(summary.refusalReason),
                                 "No Miitopia 3DS save found on rescan.");
                        state = STATE_REFUSED;
                    } else {
                        state = STATE_SOURCE_PICKER;
                    }
                }
            } else if (kDown & KEY_Y) {
                rescanAndEnter();
            }
        } else if (state == STATE_PARTY_LIST) {
            adjustListNav(kDown, MIITOPIA_PARTY_SLOTS, cursorIndex, scrollOffset);
            if (kDown & KEY_B) {
                state = STATE_SUMMARY;
                cursorIndex = summaryReturnCursor;
                scrollOffset = 0;
                adjustListNav(0, 10, cursorIndex, scrollOffset);
            }
        } else if (state == STATE_FILE_DETAILS) {
            adjustListNav(kDown, MIITOPIA_FILE_COUNT, cursorIndex, scrollOffset);
            if (kDown & KEY_B) {
                state = STATE_SUMMARY;
                cursorIndex = summaryReturnCursor;
                scrollOffset = 0;
                adjustListNav(0, 10, cursorIndex, scrollOffset);
            }
        } else if (state == STATE_REFUSED) {
            if ((kDown & KEY_A) && sources.size() > 1) {
                statusToast[0] = '\0';
                cursorIndex = (selectedSourceIdx >= 0) ? selectedSourceIdx : 0;
                scrollOffset = 0;
                adjustListNav(0, (int)sources.size(), cursorIndex, scrollOffset);
                state = STATE_SOURCE_PICKER;
            } else if ((kDown & KEY_X) && hasRawAttempt && selectedSourceIdx >= 0) {
                std::string report = formatInspectReport(sources[selectedSourceIdx], currentRaw, summary);
                bool logged = writeInspectLog(INSPECT_LOG_PATH, report);
                snprintf(statusToast, sizeof(statusToast), "%s",
                         logged ? "Wrote sdmc:/3ds/mtse/inspect_log.txt"
                                : "Failed to write inspect_log.txt");
            } else if (kDown & KEY_Y) {
                rescanAndEnter();
            }
        }

        // Render current screen
        C2D_TextBufClear(ui.topBuf);
        C2D_TextBufClear(ui.bottomBuf);
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);

        char statusBanner[96] = "Milestone 1: Read-Only Mode (No Save Writes)";
        char bottomHint[256] = "";

        if (state == STATE_REFUSED) {
            char srcDesc[192] = "";
            if (selectedSourceIdx >= 0 && selectedSourceIdx < (int)sources.size()) {
                snprintf(srcDesc, sizeof(srcDesc), "Target: %s (%s)",
                         sources[selectedSourceIdx].displayLabel,
                         sources[selectedSourceIdx].subLabel);
            }
            drawTopRefusalFrame(ui, "Miitopia Save Inspector", srcDesc, summary.refusalReason);
            snprintf(bottomHint, sizeof(bottomHint),
                     "%s%s[Y] Rescan Saves   [START] Exit\n"
                     "Milestone 1 is strictly read-only.",
                     (sources.size() > 1) ? "[A] Switch Save   " : "",
                     hasRawAttempt ? "[X] Write Inspect Log\n" : "");
        } else if (state == STATE_SOURCE_PICKER) {
            std::vector<UIRow> rows;
            for (size_t i = 0; i < sources.size(); i++) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%.46s", sources[i].displayLabel);
                snprintf(r.value, sizeof(r.value), "%.24s", sources[i].subLabel);
                r.valueColor = 0;
                rows.push_back(r);
            }
            drawTopListFrame(ui, "Select Miitopia Save Source", nullptr, nullptr, true,
                             rows, cursorIndex, scrollOffset);
            snprintf(statusBanner, sizeof(statusBanner),
                     "Found %zu save source(s) - Read-Only", sources.size());
            snprintf(bottomHint, sizeof(bottomHint),
                     "[Up/Down] Choose Save   [A] Inspect\n"
                     "[Y] Rescan   [START] Exit");
        } else if (state == STATE_SUMMARY) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            std::vector<UIRow> rows;
            char goldFmt[32];
            formatUintWithCommas(summary.gold, goldFmt, sizeof(goldFmt));

            auto pushRow = [&](const char* lbl, const char* val, u32 valColor) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%s", lbl);
                snprintf(r.value, sizeof(r.value), "%s", val);
                r.valueColor = valColor;
                rows.push_back(r);
            };

            char targetVal[40];
            if (activeSrc.type == SOURCE_CHECKPOINT) {
                snprintf(targetVal, sizeof(targetVal), "%.24s", activeSrc.subLabel);
            } else {
                snprintf(targetVal, sizeof(targetVal), "%s (%s)",
                         getSourceTag(activeSrc.type), getRegionCode(summary.detectedRegion));
            }
            pushRow("Target Save", targetVal, Theme::colHeader());
            pushRow("Integrity Check", "7/7 Files Valid", Theme::colOkGreen());

            char valBuf[48];
            snprintf(valBuf, sizeof(valBuf), "%s G%s", goldFmt, summary.goldAboveGameCap ? " (>cap)" : "");
            pushRow("Gold", valBuf, 0);

            snprintf(valBuf, sizeof(valBuf), "%u%s", (unsigned)summary.gameTickets,
                     summary.ticketsAboveGameCap ? " (>cap)" : "");
            pushRow("Game Tickets", valBuf, 0);

            snprintf(valBuf, sizeof(valBuf), "%u%s", (unsigned)summary.hpBananas,
                     summary.bananasAboveGameCap ? " (>cap)" : "");
            pushRow("HP Bananas", valBuf, 0);

            snprintf(valBuf, sizeof(valBuf), "%u%s", (unsigned)summary.mpCandies,
                     summary.candiesAboveGameCap ? " (>cap)" : "");
            pushRow("MP Candies", valBuf, 0);

            snprintf(valBuf, sizeof(valBuf), "%d / %d Miis >",
                     summary.occupiedPartyCount, MIITOPIA_PARTY_SLOTS);
            pushRow("Party Summary (Read-Only)", valBuf, Theme::colHeader());

            pushRow("Save File Details (7 Files)", "Inspect >", Theme::colHeader());
            pushRow("Write Inspect Log to SD", "Export", Theme::colHeader());

            snprintf(valBuf, sizeof(valBuf), "%zu found >", sources.size());
            pushRow("Switch Save Source", valBuf, Theme::colHeader());

            drawTopListFrame(ui, "Miitopia Save Summary",
                             getRegionCode(summary.detectedRegion),
                             getSourceTag(activeSrc.type),
                             true,
                             rows, cursorIndex, scrollOffset);

            snprintf(statusBanner, sizeof(statusBanner), "%.72s", summary.readOnlyNotice);
            snprintf(bottomHint, sizeof(bottomHint),
                     "Active: %s\n"
                     "[A] Open / Export Log   [Y] Rescan\n"
                     "[START] Exit (Read-Only Mode)",
                     activeSrc.displayLabel);
        } else if (state == STATE_PARTY_LIST) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            std::vector<UIRow> rows;
            for (int i = 0; i < MIITOPIA_PARTY_SLOTS; i++) {
                const PartyMiiSummary& p = summary.party[i];
                UIRow r;
                if (p.occupied) {
                    snprintf(r.label, sizeof(r.label), "%d. %.28s",
                             i + 1, p.nameUtf8[0] ? p.nameUtf8 : "(Unnamed)");
                    if (p.jobId == 0xFFu) {
                        snprintf(r.value, sizeof(r.value), "Traveler");
                    } else {
                        snprintf(r.value, sizeof(r.value), "%s Lv.%u",
                                 p.jobName, (unsigned)p.level);
                    }
                    r.valueColor = Theme::colHeader();
                } else {
                    snprintf(r.label, sizeof(r.label), "%d. (Empty Slot)", i + 1);
                    snprintf(r.value, sizeof(r.value), "-");
                    r.valueColor = Theme::colTextMuted();
                }
                rows.push_back(r);
            }
            drawTopListFrame(ui, "Party Summary (Read-Only)",
                             getRegionCode(summary.detectedRegion),
                             getSourceTag(activeSrc.type),
                             true,
                             rows, cursorIndex, scrollOffset);
            snprintf(statusBanner, sizeof(statusBanner),
                     "hero.sav (10 Inn Slots) - Read-Only");
            snprintf(bottomHint, sizeof(bottomHint),
                     "[Up/Down] Scroll Party   [B] Back\n"
                     "[START] Exit");
        } else if (state == STATE_FILE_DETAILS) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            std::vector<UIRow> rows;
            for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%s", MIITOPIA_SAVE_FILES[i]);
                snprintf(r.value, sizeof(r.value), "%luB [%02X %02X %02X %02X]",
                         (unsigned long)summary.fileSizes[i],
                         (unsigned)summary.fileHeaders[i][0],
                         (unsigned)summary.fileHeaders[i][1],
                         (unsigned)summary.fileHeaders[i][2],
                         (unsigned)summary.fileHeaders[i][3]);
                r.valueColor = 0;
                rows.push_back(r);
            }
            drawTopListFrame(ui, "7-File Save Details",
                             getRegionCode(summary.detectedRegion),
                             getSourceTag(activeSrc.type),
                             true,
                             rows, cursorIndex, scrollOffset);
            snprintf(statusBanner, sizeof(statusBanner),
                     "Sizes & First 4 Header Bytes");
            snprintf(bottomHint, sizeof(bottomHint),
                     "[Up/Down] Scroll Files   [B] Back\n"
                     "[START] Exit");
        }

        TouchButton bBtns[5];
        int bBtnCount = buildTouchButtons(state, sources.size() > 1, hasRawAttempt, bBtns);
        drawBottomFrame(ui, statusBanner, bottomHint, statusToast, bBtns, bBtnCount);
        C3D_FrameEnd(0);
    }

    exitServices(ui);
    return 0;
}
