#include "backup_manager.h"
#include "equipment_catalog.h"
#include "miitopia_grub_names.h"
#include "miitopia_save.h"
#include "save_backend.h"
#include "ui_shell.h"

#include <stdio.h>
#include <string.h>
#include <vector>

// Override libctru's 32 KB default main-thread stack to 256 KB so deep
// save-commit / backup / SHA-256 call stacks never overflow below 0x08000000.
extern "C" {
    u32 __stacksize__ = 256u * 1024u;
}

static const int SUMMARY_ROW_COUNT = 14;
static const int HERO_EDIT_ROW_COUNT = 11;
static const u32 STEP_KEY_MASK = KEY_DLEFT | KEY_DRIGHT | KEY_DUP | KEY_DDOWN | KEY_L | KEY_R;
static const u32 BATCH_STEP_KEY_MASK = KEY_DLEFT | KEY_DRIGHT | KEY_L | KEY_R;
static const u32 GRUB_STEP_KEY_MASK = KEY_DLEFT | KEY_DRIGHT;
static const int REPEAT_DELAY_FRAMES = 20;
static const int REPEAT_INTERVAL_FRAMES = 4;

enum MenuState {
    STATE_SOURCE_PICKER = 0,
    STATE_SUMMARY,
    STATE_PARTY_LIST,
    STATE_EDIT_HERO_MII,
    STATE_CONFIRM_HERO_MII,
    STATE_EDIT_RELATIONSHIPS,
    STATE_CONFIRM_RELATIONSHIPS,
    STATE_EDIT_EQUIPMENT,
    STATE_CONFIRM_EQUIPMENT,
    STATE_FILE_DETAILS,
    STATE_BACKUP_BROWSER,
    STATE_CONFIRM_RESTORE,
    STATE_EDIT_RESOURCE,
    STATE_CONFIRM_EDIT,
    STATE_EDIT_SPRINKLES,
    STATE_CONFIRM_SPRINKLES,
    STATE_EDIT_GRUB,
    STATE_CONFIRM_GRUB,
    STATE_RECOVERY,
    STATE_REFUSED
};

static bool promptSwkbdText(const char* hintText,
                            const char* initialText,
                            int maxLength,
                            bool allowEmpty,
                            char* outBuf,
                            size_t outBufSize) {
    SwkbdState swkbd;
    swkbdInit(&swkbd, SWKBD_TYPE_NORMAL, 2, maxLength);
    swkbdSetInitialText(&swkbd, initialText ? initialText : "");
    swkbdSetHintText(&swkbd, hintText ? hintText : "");
    swkbdSetValidation(&swkbd,
                       allowEmpty ? SWKBD_ANYTHING : SWKBD_NOTEMPTY_NOTBLANK,
                       0, 0);
    swkbdSetFeatures(&swkbd, SWKBD_DEFAULT_QWERTY);
    SwkbdButton btn = swkbdInputText(&swkbd, outBuf, outBufSize);
    return (btn == SWKBD_BUTTON_CONFIRM);
}

static bool canClearPendingTx(const PendingTransaction& tx) {
    return (tx.diagnosis == RECOVERY_INTACT_PRE ||
            tx.diagnosis == RECOVERY_COMPLETE_POST ||
            tx.diagnosis == RECOVERY_ORPHAN_TEMP_FILES);
}

static ResourceField summaryRowToResourceField(int rowIndex) {
    switch (rowIndex) {
        case 2:  return RES_GOLD;
        case 3:  return RES_GAME_TICKETS;
        case 4:  return RES_HP_BANANAS;
        case 5:  return RES_MP_CANDIES;
        default: return RES_GOLD;
    }
}

static UIIconId resourceFieldToIcon(ResourceField field) {
    switch (field) {
        case RES_GOLD:         return UI_ICON_GOLD;
        case RES_GAME_TICKETS: return UI_ICON_TICKETS;
        case RES_HP_BANANAS:   return UI_ICON_BANANAS;
        case RES_MP_CANDIES:   return UI_ICON_CANDIES;
        default:               return UI_ICON_NONE;
    }
}

static int buildTouchButtons(MenuState state,
                             bool hasMultipleSources,
                             bool hasRawAttempt,
                             const PendingTransaction& pendingTx,
                             TouchButton outBtns[5]) {
    if (state == STATE_EDIT_RESOURCE || state == STATE_EDIT_SPRINKLES) {
        outBtns[0] = {8.0f,   186.0f, 56.0f, 36.0f, KEY_DLEFT,  "-Step",
                      Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        outBtns[1] = {70.0f,  186.0f, 56.0f, 36.0f, KEY_DRIGHT, "+Step",
                      Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        outBtns[2] = {132.0f, 186.0f, 56.0f, 36.0f, KEY_X,      "Max",
                      Theme::colCard(), Theme::colGold(), Theme::colTextDark()};
        outBtns[3] = {194.0f, 186.0f, 56.0f, 36.0f, KEY_A,      "Review",
                      Theme::colHeader(), Theme::colGold(), Theme::colTextLight()};
        outBtns[4] = {256.0f, 186.0f, 56.0f, 36.0f, KEY_B,      "Cancel",
                      Theme::colCrimson(), Theme::colGold(), Theme::colTextLight()};
        return 5;
    }

    if (state == STATE_EDIT_GRUB) {
        outBtns[0] = {8.0f,   186.0f, 56.0f, 36.0f, KEY_DLEFT,  "-1",
                      Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        outBtns[1] = {70.0f,  186.0f, 56.0f, 36.0f, KEY_DRIGHT, "+1",
                      Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        outBtns[2] = {132.0f, 186.0f, 56.0f, 36.0f, KEY_Y,      "Filter",
                      Theme::colCard(), Theme::colGold(), Theme::colTextDark()};
        outBtns[3] = {194.0f, 186.0f, 56.0f, 36.0f, KEY_A,      "Review",
                      Theme::colHeader(), Theme::colGold(), Theme::colTextLight()};
        outBtns[4] = {256.0f, 186.0f, 56.0f, 36.0f, KEY_B,      "Cancel",
                      Theme::colCrimson(), Theme::colGold(), Theme::colTextLight()};
        return 5;
    }

    if (state == STATE_EDIT_HERO_MII || state == STATE_EDIT_RELATIONSHIPS) {
        outBtns[0] = {8.0f,   186.0f, 56.0f, 36.0f, KEY_DLEFT,  "-1",
                      Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        outBtns[1] = {70.0f,  186.0f, 56.0f, 36.0f, KEY_DRIGHT, "+1",
                      Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        outBtns[2] = {132.0f, 186.0f, 56.0f, 36.0f, KEY_X,      "Max",
                      Theme::colCard(), Theme::colGold(), Theme::colTextDark()};
        outBtns[3] = {194.0f, 186.0f, 56.0f, 36.0f, KEY_Y,      "Review",
                      Theme::colHeader(), Theme::colGold(), Theme::colTextLight()};
        outBtns[4] = {256.0f, 186.0f, 56.0f, 36.0f, KEY_B,      "Cancel",
                      Theme::colCrimson(), Theme::colGold(), Theme::colTextLight()};
        return 5;
    }

    if (state == STATE_EDIT_EQUIPMENT) {
        outBtns[0] = {8.0f,   186.0f, 56.0f, 36.0f, KEY_A,      "Own",
                      Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        outBtns[1] = {70.0f,  186.0f, 56.0f, 36.0f, KEY_X,      "Equip",
                      Theme::colCard(), Theme::colGold(), Theme::colTextDark()};
        outBtns[2] = {132.0f, 186.0f, 56.0f, 36.0f, KEY_Y,      "Appear",
                      Theme::colCard(), Theme::colGold(), Theme::colTextDark()};
        outBtns[3] = {194.0f, 186.0f, 56.0f, 36.0f, KEY_SELECT, "Review",
                      Theme::colHeader(), Theme::colGold(), Theme::colTextLight()};
        outBtns[4] = {256.0f, 186.0f, 56.0f, 36.0f, KEY_B,      "Cancel",
                      Theme::colCrimson(), Theme::colGold(), Theme::colTextLight()};
        return 5;
    }

    if (state == STATE_CONFIRM_EDIT || state == STATE_CONFIRM_SPRINKLES ||
        state == STATE_CONFIRM_GRUB || state == STATE_CONFIRM_HERO_MII ||
        state == STATE_CONFIRM_RELATIONSHIPS || state == STATE_CONFIRM_EQUIPMENT) {
        outBtns[0] = {12.0f,  186.0f, 108.0f, 36.0f, KEY_A,     "Save",
                      Theme::colCrimson(), Theme::colGold(), Theme::colTextLight()};
        outBtns[1] = {130.0f, 186.0f, 92.0f,  36.0f, KEY_B,     "Cancel",
                      Theme::colHeader(), Theme::colGold(), Theme::colTextLight()};
        outBtns[2] = {232.0f, 186.0f, 76.0f,  36.0f, KEY_START, "Exit",
                      Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        return 3;
    }

    if (state == STATE_RECOVERY) {
        int count = 0;
        if (pendingTx.backupValid) {
            outBtns[count++] = {12.0f, 186.0f, 92.0f, 36.0f, KEY_A, "Restore",
                                Theme::colCrimson(), Theme::colGold(), Theme::colTextLight()};
        }
        if (canClearPendingTx(pendingTx)) {
            float x = 12.0f + (float)count * 100.0f;
            outBtns[count++] = {x, 186.0f, 92.0f, 36.0f, KEY_X, "Clear",
                                Theme::colHeader(), Theme::colGold(), Theme::colTextLight()};
        }
        outBtns[count++] = {224.0f, 186.0f, 84.0f, 36.0f, KEY_START, "Exit",
                            Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        return count;
    }

    if (state == STATE_CONFIRM_RESTORE) {
        outBtns[0] = {12.0f,  186.0f, 108.0f, 36.0f, KEY_A,     "Restore",
                      Theme::colCrimson(), Theme::colGold(), Theme::colTextLight()};
        outBtns[1] = {130.0f, 186.0f, 92.0f,  36.0f, KEY_B,     "Cancel",
                      Theme::colHeader(), Theme::colGold(), Theme::colTextLight()};
        outBtns[2] = {232.0f, 186.0f, 76.0f,  36.0f, KEY_START, "Exit",
                      Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        return 3;
    }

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

    if (state == STATE_BACKUP_BROWSER) {
        outBtns[0] = {12.0f,  186.0f, 64.0f, 36.0f, KEY_DUP,   "Up",
                      Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        outBtns[1] = {89.0f,  186.0f, 64.0f, 36.0f, KEY_DDOWN, "Down",
                      Theme::colCard(), Theme::colCardBorder(), Theme::colTextDark()};
        outBtns[2] = {167.0f, 186.0f, 64.0f, 36.0f, KEY_A,     "Verify",
                      Theme::colHeader(), Theme::colGold(), Theme::colTextLight()};
        outBtns[3] = {244.0f, 186.0f, 64.0f, 36.0f, KEY_B,     "Back",
                      Theme::colCrimson(), Theme::colGold(), Theme::colTextLight()};
        return 4;
    }

    if (state == STATE_PARTY_LIST) {
        outBtns[0] = {12.0f,  186.0f, 68.0f, 36.0f, KEY_A,     "Edit",
                      Theme::colHeader(), Theme::colGold(), Theme::colTextLight()};
        outBtns[1] = {88.0f,  186.0f, 68.0f, 36.0f, KEY_Y,     "Gear",
                      Theme::colCard(), Theme::colGold(), Theme::colTextDark()};
        outBtns[2] = {164.0f, 186.0f, 68.0f, 36.0f, KEY_X,     "Rels",
                      Theme::colCard(), Theme::colGold(), Theme::colTextDark()};
        outBtns[3] = {240.0f, 186.0f, 68.0f, 36.0f, KEY_B,     "Back",
                      Theme::colCrimson(), Theme::colGold(), Theme::colTextLight()};
        return 4;
    }

    if (state == STATE_FILE_DETAILS) {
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
                                          const MtseStoragePaths& storagePaths,
                                          const SaveSourceInfo& src,
                                          RawSaveFolder& outRaw,
                                          MiitopiaSaveSummary& outSummary,
                                          bool& outHasRawAttempt,
                                          char* statusToast,
                                          size_t toastSize) {
    renderBusyFrame(ui, "Inspecting Save...", "Reading 7 save files (read-only)...", true);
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
    bool logged = writeInspectLog(storagePaths.inspectLogPath.c_str(), report);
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

    MtseStoragePaths storagePaths = defaultMtsePaths();
    std::vector<SaveSourceInfo> sources;
    int selectedSourceIdx = -1;
    RawSaveFolder currentRaw;
    static MiitopiaSaveSummary summary;
    memset(&summary, 0, sizeof(summary));
    static PendingTransaction pendingTx;
    pendingTx = PendingTransaction();
    std::vector<BackupRecord> compatibleBackups;
    static BackupRecord selectedBackup;
    selectedBackup = BackupRecord();
    int incompleteBackupCount = 0;
    int backupCountForSource = 0;
    bool hasRawAttempt = false;
    char statusToast[96] = "";

    static ResourceEditSession editSession;
    editSession = initResourceEditSession(RES_GOLD, summary);
    static SprinkleEditSession sprinkleSession;
    sprinkleSession = initSprinkleEditSession(summary);
    static GrubEditSession grubSession;
    grubSession = initGrubEditSession(summary);
    static HeroMiiEditSession heroSession;
    initHeroMiiEditSessionInPlace(0, summary, heroSession);
    static RelationshipEditSession relSession;
    initRelationshipEditSessionInPlace(summary, relSession);
    static EquipmentEditSession equipSession;
    initEquipmentEditSessionInPlace(0, summary, equipSession);
    u8 equipJobId = 0;
    bool equipClothingTab = false;
    GrubFilterMode grubFilter = GRUB_FILTER_ALL;
    std::vector<int> filteredGrubIndices;
    bool sessionBackedUp = false;
    std::string sessionBackupDir;
    std::string sessionBackupFolderName;
    u32 repeatKeyMask = 0;
    int repeatHoldFrames = 0;

    MenuState state = STATE_REFUSED;
    int cursorIndex = 0;
    int scrollOffset = 0;
    int summaryReturnCursor = 0;
    int backupReturnCursor = 0;
    int partyReturnCursor = 0;

    auto resetSessionBackup = [&]() {
        sessionBackedUp = false;
        sessionBackupDir.clear();
        sessionBackupFolderName.clear();
    };

    auto refreshBackupLists = [&]() {
        compatibleBackups.clear();
        incompleteBackupCount = 0;
        backupCountForSource = 0;
        if (!summary.valid || selectedSourceIdx < 0 || selectedSourceIdx >= (int)sources.size()) {
            return;
        }
        std::string key = makeSourceKey(sources[selectedSourceIdx], summary.detectedRegion);
        backupCountForSource = countBackupsForSource(storagePaths, key);
        listCompatibleBackups(storagePaths, summary.detectedRegion,
                              sources[selectedSourceIdx].type,
                              compatibleBackups, &incompleteBackupCount);
    };

    auto rescanAndEnter = [&]() {
        renderBusyFrame(ui, "Scanning Saves...", "Probing saves & recovery journal...", true);
        discoverSaveSources(sources);
        selectedSourceIdx = -1;
        hasRawAttempt = false;
        statusToast[0] = '\0';
        cursorIndex = 0;
        scrollOffset = 0;
        repeatKeyMask = 0;
        repeatHoldFrames = 0;
        resetSessionBackup();

        if (inspectPendingTransaction(storagePaths, sources, pendingTx)) {
            state = STATE_RECOVERY;
            return;
        }

        if (sources.empty()) {
            memset(&summary, 0, sizeof(summary));
            summary.valid = false;
            snprintf(summary.refusalReason, sizeof(summary.refusalReason),
                     "No Miitopia 3DS save found. Checked Cartridge, SD Digital, "
                     "Checkpoint (0x01B4E/0x01B4F/0x01788), and sdmc:/3ds/mtse/test_save/.");
            state = STATE_REFUSED;
        } else if (sources.size() == 1) {
            selectedSourceIdx = 0;
            bool ok = loadAndValidateSelectedSource(ui, storagePaths, sources[0], currentRaw,
                                                    summary, hasRawAttempt,
                                                    statusToast, sizeof(statusToast));
            if (ok) refreshBackupLists();
            state = ok ? STATE_SUMMARY : STATE_REFUSED;
        } else {
            state = STATE_SOURCE_PICKER;
        }
    };

    rescanAndEnter();

    while (aptMainLoop()) {
        hidScanInput();
        u32 kDown = hidKeysDown();
        u32 kHeld = hidKeysHeld();

        if (kDown & KEY_TOUCH) {
            touchPosition touch;
            hidTouchRead(&touch);
            TouchButton tBtns[5];
            int tBtnCount = buildTouchButtons(state, sources.size() > 1, hasRawAttempt,
                                              pendingTx, tBtns);
            kDown |= hitTestTouchButtons(touch, tBtns, tBtnCount);
        }

        if (kDown & KEY_START) {
            break;
        }

        if (state == STATE_RECOVERY) {
            if ((kDown & KEY_A) && pendingTx.backupValid) {
                BackupRecord brec;
                if (loadBackupManifest(pendingTx.backupDir, brec)) {
                    renderBusyFrame(ui, "Recovering Save...",
                                    "Restoring verified 7-file backup...", false);
                    TxResult tx = restoreFromBackup(storagePaths, pendingTx.target,
                                                    pendingTx.region, brec);
                    if (tx.ok) {
                        rescanAndEnter();
                        snprintf(statusToast, sizeof(statusToast),
                                 "Recovered & verified 7/7 SHA-256!");
                    } else {
                        inspectPendingTransaction(storagePaths, sources, pendingTx);
                        snprintf(statusToast, sizeof(statusToast), "%.90s", tx.message);
                    }
                } else {
                    snprintf(statusToast, sizeof(statusToast),
                             "Backup manifest unreadable; cannot restore.");
                }
            } else if ((kDown & KEY_X) && canClearPendingTx(pendingTx)) {
                bool cleared = cleanupPendingTransaction(storagePaths, pendingTx);
                if (cleared) {
                    rescanAndEnter();
                    snprintf(statusToast, sizeof(statusToast),
                             "Recovery journal/temp files cleared.");
                } else {
                    snprintf(statusToast, sizeof(statusToast),
                             "Failed clearing recovery files.");
                }
            }
        } else if (state == STATE_SOURCE_PICKER) {
            adjustListNav(kDown, (int)sources.size(), cursorIndex, scrollOffset);
            if ((kDown & KEY_A) && !sources.empty()) {
                selectedSourceIdx = cursorIndex;
                resetSessionBackup();
                bool ok = loadAndValidateSelectedSource(ui, storagePaths,
                                                        sources[selectedSourceIdx],
                                                        currentRaw, summary, hasRawAttempt,
                                                        statusToast, sizeof(statusToast));
                if (ok) refreshBackupLists();
                cursorIndex = 0;
                scrollOffset = 0;
                state = ok ? STATE_SUMMARY : STATE_REFUSED;
            } else if (kDown & KEY_Y) {
                rescanAndEnter();
            } else if ((kDown & KEY_B) && summary.valid && selectedSourceIdx >= 0) {
                state = STATE_SUMMARY;
                cursorIndex = summaryReturnCursor;
                scrollOffset = 0;
                adjustListNav(0, SUMMARY_ROW_COUNT, cursorIndex, scrollOffset);
            }
        } else if (state == STATE_SUMMARY) {
            adjustListNav(kDown, SUMMARY_ROW_COUNT, cursorIndex, scrollOffset);

            if (kDown & KEY_A) {
                statusToast[0] = '\0';
                if (cursorIndex >= 2 && cursorIndex <= 5) {
                    if (!summary.regionWriteSupported) {
                        snprintf(statusToast, sizeof(statusToast),
                                 "JP saves are read-only in v1 (editing locked).");
                    } else {
                        summaryReturnCursor = cursorIndex;
                        ResourceField field = summaryRowToResourceField(cursorIndex);
                        editSession = initResourceEditSession(field, summary);
                        repeatKeyMask = 0;
                        repeatHoldFrames = 0;
                        state = STATE_EDIT_RESOURCE;
                    }
                } else if (cursorIndex == 6) {
                    if (!summary.regionWriteSupported) {
                        snprintf(statusToast, sizeof(statusToast),
                                 "JP saves are read-only in v1 (editing locked).");
                    } else {
                        summaryReturnCursor = cursorIndex;
                        sprinkleSession = initSprinkleEditSession(summary);
                        cursorIndex = 0;
                        scrollOffset = 0;
                        repeatKeyMask = 0;
                        repeatHoldFrames = 0;
                        state = STATE_EDIT_SPRINKLES;
                    }
                } else if (cursorIndex == 7) {
                    if (!summary.regionWriteSupported) {
                        snprintf(statusToast, sizeof(statusToast),
                                 "JP saves are read-only in v1 (editing locked).");
                    } else {
                        summaryReturnCursor = cursorIndex;
                        grubSession = initGrubEditSession(summary);
                        grubFilter = GRUB_FILTER_ALL;
                        buildFilteredGrubIndices(grubSession, grubFilter, filteredGrubIndices);
                        cursorIndex = 0;
                        scrollOffset = 0;
                        repeatKeyMask = 0;
                        repeatHoldFrames = 0;
                        state = STATE_EDIT_GRUB;
                    }
                } else if (cursorIndex == 8 && selectedSourceIdx >= 0) {
                    renderBusyFrame(ui, "Backing Up Save...",
                                    "Copying 7 files & verifying SHA-256...", false);
                    BackupRecord newRec;
                    std::string err;
                    if (createWholeFolderBackup(storagePaths, sources[selectedSourceIdx],
                                                currentRaw, summary, newRec, err)) {
                        refreshBackupLists();
                        snprintf(statusToast, sizeof(statusToast), "%sBackup OK (7/7 SHA-256)",
                                 newRec.isInitial ? "[INITIAL] " : "");
                    } else {
                        snprintf(statusToast, sizeof(statusToast), "Backup failed: %.70s",
                                 err.c_str());
                    }
                } else if (cursorIndex == 9 && selectedSourceIdx >= 0) {
                    if (!summary.regionWriteSupported) {
                        snprintf(statusToast, sizeof(statusToast),
                                 "JP saves are read-only in v1 (restore locked).");
                    } else {
                        summaryReturnCursor = cursorIndex;
                        refreshBackupLists();
                        cursorIndex = 0;
                        scrollOffset = 0;
                        state = STATE_BACKUP_BROWSER;
                    }
                } else if (cursorIndex == 10) {
                    summaryReturnCursor = cursorIndex;
                    state = STATE_PARTY_LIST;
                    cursorIndex = 0;
                    scrollOffset = 0;
                } else if (cursorIndex == 11) {
                    summaryReturnCursor = cursorIndex;
                    state = STATE_FILE_DETAILS;
                    cursorIndex = 0;
                    scrollOffset = 0;
                } else if (cursorIndex == 12 && selectedSourceIdx >= 0) {
                    std::string report = formatInspectReport(sources[selectedSourceIdx], currentRaw, summary);
                    bool logged = writeInspectLog(storagePaths.inspectLogPath.c_str(), report);
                    snprintf(statusToast, sizeof(statusToast), "%s",
                             logged ? "Saved sdmc:/3ds/mtse/inspect_log.txt"
                                    : "Failed to write inspect_log.txt");
                } else if (cursorIndex == 13) {
                    summaryReturnCursor = cursorIndex;
                    renderBusyFrame(ui, "Scanning Saves...", "Refreshing available save sources...", true);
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
        } else if (state == STATE_EDIT_RESOURCE) {
            const ResourceMeta& meta = getResourceMeta(editSession.field);
            u32 kDownStep = kDown & STEP_KEY_MASK;
            u32 kHeldStep = kHeld & STEP_KEY_MASK;

            // Hold-to-repeat applies only to step keys; action keys never auto-repeat.
            if (kDownStep != 0) {
                repeatKeyMask = kDownStep;
                repeatHoldFrames = 0;
            } else if (kHeldStep != 0 && kHeldStep == repeatKeyMask) {
                repeatHoldFrames++;
                if (repeatHoldFrames >= REPEAT_DELAY_FRAMES &&
                    ((repeatHoldFrames - REPEAT_DELAY_FRAMES) % REPEAT_INTERVAL_FRAMES) == 0) {
                    kDownStep = repeatKeyMask;
                }
            } else {
                repeatKeyMask = kHeldStep;
                repeatHoldFrames = 0;
            }

            if (kDownStep != 0) {
                statusToast[0] = '\0';
                if (kDownStep & KEY_DLEFT)  stepResourceEdit(editSession, -(int64_t)meta.stepSmall);
                if (kDownStep & KEY_DRIGHT) stepResourceEdit(editSession,  (int64_t)meta.stepSmall);
                if (kDownStep & KEY_DDOWN)  stepResourceEdit(editSession, -(int64_t)meta.stepMedium);
                if (kDownStep & KEY_DUP)    stepResourceEdit(editSession,  (int64_t)meta.stepMedium);
                if (kDownStep & KEY_L)      stepResourceEdit(editSession, -(int64_t)meta.stepLarge);
                if (kDownStep & KEY_R)      stepResourceEdit(editSession,  (int64_t)meta.stepLarge);
            }

            if (kDown & KEY_X) {
                setResourceEditMax(editSession);
                statusToast[0] = '\0';
            } else if (kDown & KEY_Y) {
                revertResourceEdit(editSession);
                snprintf(statusToast, sizeof(statusToast), "Reverted to current value.");
            } else if (kDown & KEY_B) {
                repeatKeyMask = 0;
                repeatHoldFrames = 0;
                state = STATE_SUMMARY;
                cursorIndex = summaryReturnCursor;
                scrollOffset = 0;
                adjustListNav(0, SUMMARY_ROW_COUNT, cursorIndex, scrollOffset);
                snprintf(statusToast, sizeof(statusToast), "Edit cancelled. Save untouched.");
            } else if (kDown & KEY_A) {
                if (!canConfirmResourceEdit(editSession)) {
                    snprintf(statusToast, sizeof(statusToast),
                             "No change to save. Adjust value or [B] Cancel.");
                } else {
                    repeatKeyMask = 0;
                    repeatHoldFrames = 0;
                    statusToast[0] = '\0';
                    state = STATE_CONFIRM_EDIT;
                }
            }
        } else if (state == STATE_CONFIRM_EDIT) {
            if (kDown & KEY_B) {
                state = STATE_EDIT_RESOURCE;
                snprintf(statusToast, sizeof(statusToast),
                         "Save cancelled. No backup or write made.");
            } else if ((kDown & KEY_A) && selectedSourceIdx >= 0) {
                const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
                renderBusyFrame(ui, "Saving Edit...",
                                "Backing up, writing common.sav, verifying 7/7...", false);
                bool createdNewBackup = false;
                std::string createdFolderName;
                TxResult tx = commitSingleResourceEdit(storagePaths, activeSrc,
                                                       currentRaw, summary,
                                                       editSession.field,
                                                       editSession.stagedValue,
                                                       sessionBackedUp,
                                                       sessionBackupDir,
                                                       createdNewBackup,
                                                       createdFolderName);
                if (tx.ok) {
                    if (createdNewBackup && !createdFolderName.empty()) {
                        sessionBackupFolderName = createdFolderName;
                    }
                    bool ok = loadAndValidateSelectedSource(ui, storagePaths, activeSrc,
                                                            currentRaw, summary, hasRawAttempt,
                                                            nullptr, 0);
                    if (ok) {
                        refreshBackupLists();
                        state = STATE_SUMMARY;
                        cursorIndex = summaryReturnCursor;
                        scrollOffset = 0;
                        adjustListNav(0, SUMMARY_ROW_COUNT, cursorIndex, scrollOffset);
                        if (createdNewBackup && !createdFolderName.empty()) {
                            snprintf(statusToast, sizeof(statusToast),
                                     "Saved! Backup: %.44s", createdFolderName.c_str());
                        } else {
                            snprintf(statusToast, sizeof(statusToast),
                                     "Saved & verified 7/7 SHA-256!");
                        }
                    } else {
                        state = STATE_REFUSED;
                    }
                } else if (tx.journalLeftBehind) {
                    inspectPendingTransaction(storagePaths, sources, pendingTx);
                    state = STATE_RECOVERY;
                    snprintf(statusToast, sizeof(statusToast), "%.90s", tx.message);
                } else {
                    state = STATE_SUMMARY;
                    cursorIndex = summaryReturnCursor;
                    scrollOffset = 0;
                    adjustListNav(0, SUMMARY_ROW_COUNT, cursorIndex, scrollOffset);
                    snprintf(statusToast, sizeof(statusToast), "%.90s", tx.message);
                }
            }
        } else if (state == STATE_EDIT_SPRINKLES) {
            adjustListNav(kDown, MIITOPIA_SPRINKLE_COUNT, cursorIndex, scrollOffset);
            const SprinkleMeta& sm = getSprinkleMeta(cursorIndex);

            u32 kDownStep = kDown & BATCH_STEP_KEY_MASK;
            u32 kHeldStep = kHeld & BATCH_STEP_KEY_MASK;
            if (kDownStep != 0) {
                repeatKeyMask = kDownStep;
                repeatHoldFrames = 0;
            } else if (kHeldStep != 0 && kHeldStep == repeatKeyMask) {
                repeatHoldFrames++;
                if (repeatHoldFrames >= REPEAT_DELAY_FRAMES &&
                    ((repeatHoldFrames - REPEAT_DELAY_FRAMES) % REPEAT_INTERVAL_FRAMES) == 0) {
                    kDownStep = repeatKeyMask;
                }
            } else {
                repeatKeyMask = kHeldStep;
                repeatHoldFrames = 0;
            }

            if (kDownStep != 0) {
                statusToast[0] = '\0';
                if (kDownStep & KEY_DLEFT)  stepSprinkleEdit(sprinkleSession, cursorIndex, -(int)sm.stepSmall);
                if (kDownStep & KEY_DRIGHT) stepSprinkleEdit(sprinkleSession, cursorIndex,  (int)sm.stepSmall);
                if (kDownStep & KEY_L)      stepSprinkleEdit(sprinkleSession, cursorIndex, -(int)sm.stepMedium);
                if (kDownStep & KEY_R)      stepSprinkleEdit(sprinkleSession, cursorIndex,  (int)sm.stepMedium);
            }

            if (kDown & KEY_X) {
                setSprinkleEditMax(sprinkleSession, cursorIndex);
                statusToast[0] = '\0';
            } else if (kDown & KEY_Y) {
                revertSprinkleEdit(sprinkleSession, cursorIndex);
                snprintf(statusToast, sizeof(statusToast), "Reverted %s.", sm.name);
            } else if (kDown & KEY_B) {
                repeatKeyMask = 0;
                repeatHoldFrames = 0;
                state = STATE_SUMMARY;
                cursorIndex = summaryReturnCursor;
                scrollOffset = 0;
                adjustListNav(0, SUMMARY_ROW_COUNT, cursorIndex, scrollOffset);
                snprintf(statusToast, sizeof(statusToast), "Sprinkle edits cancelled. Save untouched.");
            } else if (kDown & KEY_A) {
                if (!canConfirmSprinkleEdit(sprinkleSession)) {
                    snprintf(statusToast, sizeof(statusToast),
                             "No sprinkle changes yet. Adjust or [B] Cancel.");
                } else {
                    repeatKeyMask = 0;
                    repeatHoldFrames = 0;
                    statusToast[0] = '\0';
                    state = STATE_CONFIRM_SPRINKLES;
                }
            }
        } else if (state == STATE_CONFIRM_SPRINKLES) {
            if (kDown & KEY_B) {
                state = STATE_EDIT_SPRINKLES;
                snprintf(statusToast, sizeof(statusToast), "Back to Sprinkles (not saved yet).");
            } else if ((kDown & KEY_A) && selectedSourceIdx >= 0) {
                const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
                renderBusyFrame(ui, "Saving Sprinkles...",
                                "Backing up, writing common.sav, verifying 7/7...", false);
                bool createdNewBackup = false;
                std::string createdFolderName;
                TxResult tx = commitSprinkleBatchEdit(storagePaths, activeSrc,
                                                      currentRaw, summary,
                                                      sprinkleSession,
                                                      sessionBackedUp,
                                                      sessionBackupDir,
                                                      createdNewBackup,
                                                      createdFolderName);
                if (tx.ok) {
                    if (createdNewBackup && !createdFolderName.empty()) {
                        sessionBackupFolderName = createdFolderName;
                    }
                    bool ok = loadAndValidateSelectedSource(ui, storagePaths, activeSrc,
                                                            currentRaw, summary, hasRawAttempt,
                                                            nullptr, 0);
                    if (ok) {
                        refreshBackupLists();
                        state = STATE_SUMMARY;
                        cursorIndex = summaryReturnCursor;
                        scrollOffset = 0;
                        adjustListNav(0, SUMMARY_ROW_COUNT, cursorIndex, scrollOffset);
                        if (createdNewBackup && !createdFolderName.empty()) {
                            snprintf(statusToast, sizeof(statusToast),
                                     "Sprinkles saved! Bak: %.40s", createdFolderName.c_str());
                        } else {
                            snprintf(statusToast, sizeof(statusToast),
                                     "Sprinkles saved & verified 7/7 SHA-256!");
                        }
                    } else {
                        state = STATE_REFUSED;
                    }
                } else if (tx.journalLeftBehind) {
                    inspectPendingTransaction(storagePaths, sources, pendingTx);
                    state = STATE_RECOVERY;
                    snprintf(statusToast, sizeof(statusToast), "%.90s", tx.message);
                } else {
                    state = STATE_SUMMARY;
                    cursorIndex = summaryReturnCursor;
                    scrollOffset = 0;
                    adjustListNav(0, SUMMARY_ROW_COUNT, cursorIndex, scrollOffset);
                    snprintf(statusToast, sizeof(statusToast), "%.90s", tx.message);
                }
            }
        } else if (state == STATE_EDIT_GRUB) {
            int visibleCount = (int)filteredGrubIndices.size();
            if (visibleCount > 0) {
                if (kDown & KEY_L) {
                    cursorIndex -= MAX_VISIBLE_ROWS;
                    if (cursorIndex < 0) cursorIndex = 0;
                    if (cursorIndex < scrollOffset) scrollOffset = cursorIndex;
                } else if (kDown & KEY_R) {
                    cursorIndex += MAX_VISIBLE_ROWS;
                    if (cursorIndex >= visibleCount) cursorIndex = visibleCount - 1;
                    if (cursorIndex >= scrollOffset + MAX_VISIBLE_ROWS) {
                        scrollOffset = cursorIndex - MAX_VISIBLE_ROWS + 1;
                    }
                } else {
                    adjustListNav(kDown, visibleCount, cursorIndex, scrollOffset);
                }

                int slotIdx = filteredGrubIndices[cursorIndex];
                u32 kDownStep = kDown & GRUB_STEP_KEY_MASK;
                u32 kHeldStep = kHeld & GRUB_STEP_KEY_MASK;
                if (kDownStep != 0) {
                    repeatKeyMask = kDownStep;
                    repeatHoldFrames = 0;
                } else if (kHeldStep != 0 && kHeldStep == repeatKeyMask) {
                    repeatHoldFrames++;
                    if (repeatHoldFrames >= REPEAT_DELAY_FRAMES &&
                        ((repeatHoldFrames - REPEAT_DELAY_FRAMES) % REPEAT_INTERVAL_FRAMES) == 0) {
                        kDownStep = repeatKeyMask;
                    }
                } else {
                    repeatKeyMask = kHeldStep;
                    repeatHoldFrames = 0;
                }

                if (kDownStep != 0) {
                    statusToast[0] = '\0';
                    if (kDownStep & KEY_DLEFT)  stepGrubEdit(grubSession, slotIdx, -1);
                    if (kDownStep & KEY_DRIGHT) stepGrubEdit(grubSession, slotIdx,  1);
                }

                if (kDown & KEY_X) {
                    setGrubEditMax(grubSession, slotIdx);
                    statusToast[0] = '\0';
                } else if (kDown & KEY_SELECT) {
                    revertGrubEdit(grubSession, slotIdx);
                    snprintf(statusToast, sizeof(statusToast), "Reverted %.32s.", getGrubName(slotIdx));
                }
            }

            if (kDown & KEY_Y) {
                grubFilter = (GrubFilterMode)(((int)grubFilter + 1) % 3);
                buildFilteredGrubIndices(grubSession, grubFilter, filteredGrubIndices);
                cursorIndex = 0;
                scrollOffset = 0;
                repeatKeyMask = 0;
                repeatHoldFrames = 0;
                snprintf(statusToast, sizeof(statusToast), "Filter: %s (%zu items)",
                         getGrubFilterLabel(grubFilter), filteredGrubIndices.size());
            } else if (kDown & KEY_B) {
                repeatKeyMask = 0;
                repeatHoldFrames = 0;
                state = STATE_SUMMARY;
                cursorIndex = summaryReturnCursor;
                scrollOffset = 0;
                adjustListNav(0, SUMMARY_ROW_COUNT, cursorIndex, scrollOffset);
                snprintf(statusToast, sizeof(statusToast), "Grub edits cancelled. Save untouched.");
            } else if (kDown & KEY_A) {
                if (!canConfirmGrubEdit(grubSession)) {
                    snprintf(statusToast, sizeof(statusToast),
                             "No grub changes yet. Adjust or [B] Cancel.");
                } else {
                    repeatKeyMask = 0;
                    repeatHoldFrames = 0;
                    statusToast[0] = '\0';
                    state = STATE_CONFIRM_GRUB;
                }
            }
        } else if (state == STATE_CONFIRM_GRUB) {
            if (kDown & KEY_B) {
                state = STATE_EDIT_GRUB;
                snprintf(statusToast, sizeof(statusToast), "Back to Grub (not saved yet).");
            } else if ((kDown & KEY_A) && selectedSourceIdx >= 0) {
                const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
                renderBusyFrame(ui, "Saving Grub...",
                                "Backing up, writing common.sav, verifying 7/7...", false);
                bool createdNewBackup = false;
                std::string createdFolderName;
                TxResult tx = commitGrubBatchEdit(storagePaths, activeSrc,
                                                  currentRaw, summary,
                                                  grubSession,
                                                  sessionBackedUp,
                                                  sessionBackupDir,
                                                  createdNewBackup,
                                                  createdFolderName);
                if (tx.ok) {
                    if (createdNewBackup && !createdFolderName.empty()) {
                        sessionBackupFolderName = createdFolderName;
                    }
                    bool ok = loadAndValidateSelectedSource(ui, storagePaths, activeSrc,
                                                            currentRaw, summary, hasRawAttempt,
                                                            nullptr, 0);
                    if (ok) {
                        refreshBackupLists();
                        state = STATE_SUMMARY;
                        cursorIndex = summaryReturnCursor;
                        scrollOffset = 0;
                        adjustListNav(0, SUMMARY_ROW_COUNT, cursorIndex, scrollOffset);
                        if (createdNewBackup && !createdFolderName.empty()) {
                            snprintf(statusToast, sizeof(statusToast),
                                     "Grub saved! Bak: %.42s", createdFolderName.c_str());
                        } else {
                            snprintf(statusToast, sizeof(statusToast),
                                     "Grub saved & verified 7/7 SHA-256!");
                        }
                    } else {
                        state = STATE_REFUSED;
                    }
                } else if (tx.journalLeftBehind) {
                    inspectPendingTransaction(storagePaths, sources, pendingTx);
                    state = STATE_RECOVERY;
                    snprintf(statusToast, sizeof(statusToast), "%.90s", tx.message);
                } else {
                    state = STATE_SUMMARY;
                    cursorIndex = summaryReturnCursor;
                    scrollOffset = 0;
                    adjustListNav(0, SUMMARY_ROW_COUNT, cursorIndex, scrollOffset);
                    snprintf(statusToast, sizeof(statusToast), "%.90s", tx.message);
                }
            }
        } else if (state == STATE_BACKUP_BROWSER) {
            int total = compatibleBackups.empty() ? 1 : (int)compatibleBackups.size();
            adjustListNav(kDown, total, cursorIndex, scrollOffset);

            if (kDown & KEY_B) {
                statusToast[0] = '\0';
                state = STATE_SUMMARY;
                cursorIndex = summaryReturnCursor;
                scrollOffset = 0;
                adjustListNav(0, SUMMARY_ROW_COUNT, cursorIndex, scrollOffset);
            } else if ((kDown & KEY_A) && !compatibleBackups.empty()) {
                renderBusyFrame(ui, "Verifying Backup...",
                                "Checking 7/7 backup SHA-256 hashes...", false);
                RawSaveFolder dummyRaw;
                std::string verr;
                if (verifyBackupFolder(compatibleBackups[cursorIndex], dummyRaw, verr)) {
                    selectedBackup = compatibleBackups[cursorIndex];
                    backupReturnCursor = cursorIndex;
                    statusToast[0] = '\0';
                    state = STATE_CONFIRM_RESTORE;
                } else {
                    snprintf(statusToast, sizeof(statusToast),
                             "Backup SHA-256 failed! Refused.");
                }
            }
        } else if (state == STATE_CONFIRM_RESTORE) {
            if (kDown & KEY_B) {
                state = STATE_BACKUP_BROWSER;
                cursorIndex = backupReturnCursor;
                scrollOffset = 0;
                adjustListNav(0, (int)compatibleBackups.size(), cursorIndex, scrollOffset);
                snprintf(statusToast, sizeof(statusToast),
                         "Restore cancelled. Save untouched.");
            } else if ((kDown & KEY_A) && selectedSourceIdx >= 0) {
                const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
                renderBusyFrame(ui, "Restoring Backup...",
                                "Writing 7 files & verifying SHA-256...", false);
                TxResult tx = restoreFromBackup(storagePaths, activeSrc,
                                                summary.detectedRegion, selectedBackup);
                if (tx.ok) {
                    resetSessionBackup();
                    bool ok = loadAndValidateSelectedSource(ui, storagePaths, activeSrc,
                                                            currentRaw, summary, hasRawAttempt,
                                                            nullptr, 0);
                    if (ok) {
                        refreshBackupLists();
                        state = STATE_SUMMARY;
                        cursorIndex = summaryReturnCursor;
                        scrollOffset = 0;
                        adjustListNav(0, SUMMARY_ROW_COUNT, cursorIndex, scrollOffset);
                        snprintf(statusToast, sizeof(statusToast),
                                 "Restored & verified 7/7 SHA-256!");
                    } else {
                        state = STATE_REFUSED;
                    }
                } else if (tx.journalLeftBehind) {
                    inspectPendingTransaction(storagePaths, sources, pendingTx);
                    state = STATE_RECOVERY;
                    snprintf(statusToast, sizeof(statusToast), "%.90s", tx.message);
                } else {
                    state = STATE_BACKUP_BROWSER;
                    cursorIndex = backupReturnCursor;
                    scrollOffset = 0;
                    adjustListNav(0, (int)compatibleBackups.size(), cursorIndex, scrollOffset);
                    snprintf(statusToast, sizeof(statusToast), "%.90s", tx.message);
                }
            }
        } else if (state == STATE_PARTY_LIST) {
            adjustListNav(kDown, MIITOPIA_PARTY_SLOTS, cursorIndex, scrollOffset);
            if (kDown & KEY_B) {
                statusToast[0] = '\0';
                state = STATE_SUMMARY;
                cursorIndex = summaryReturnCursor;
                scrollOffset = 0;
                adjustListNav(0, SUMMARY_ROW_COUNT, cursorIndex, scrollOffset);
            } else if (kDown & KEY_A) {
                const PartyMiiSummary& p = summary.party[cursorIndex];
                if (!p.occupied) {
                    snprintf(statusToast, sizeof(statusToast),
                             "Slot %d is empty (cannot edit).", cursorIndex + 1);
                } else if (!summary.regionWriteSupported) {
                    snprintf(statusToast, sizeof(statusToast),
                             "JP saves are read-only in this release.");
                } else {
                    partyReturnCursor = cursorIndex;
                    initHeroMiiEditSessionInPlace(cursorIndex, summary, heroSession);
                    cursorIndex = 0;
                    scrollOffset = 0;
                    repeatKeyMask = 0;
                    repeatHoldFrames = 0;
                    statusToast[0] = '\0';
                    state = STATE_EDIT_HERO_MII;
                }
            } else if (kDown & KEY_Y) {
                const PartyMiiSummary& p = summary.party[cursorIndex];
                if (!p.occupied) {
                    snprintf(statusToast, sizeof(statusToast),
                             "Slot %d is empty (no equipment).", cursorIndex + 1);
                } else if (!summary.regionWriteSupported) {
                    snprintf(statusToast, sizeof(statusToast),
                             "JP saves are read-only in this release.");
                } else if (p.jobId >= (u8)MIITOPIA_EQUIP_JOB_SLOTS) {
                    snprintf(statusToast, sizeof(statusToast),
                             "Traveler slot has no standard job gear.");
                } else {
                    partyReturnCursor = cursorIndex;
                    initEquipmentEditSessionInPlace(cursorIndex, summary, equipSession);
                    equipJobId = p.jobId;
                    equipClothingTab = false;
                    cursorIndex = 0;
                    scrollOffset = 0;
                    repeatKeyMask = 0;
                    repeatHoldFrames = 0;
                    statusToast[0] = '\0';
                    state = STATE_EDIT_EQUIPMENT;
                }
            } else if (kDown & KEY_X) {
                if (!summary.regionWriteSupported) {
                    snprintf(statusToast, sizeof(statusToast),
                             "JP saves are read-only in this release.");
                } else {
                    initRelationshipEditSessionInPlace(summary, relSession);
                    if (relSession.pairCount == 0) {
                        snprintf(statusToast, sizeof(statusToast),
                                 "Need at least 2 party Miis for relationships.");
                    } else {
                        partyReturnCursor = cursorIndex;
                        cursorIndex = 0;
                        scrollOffset = 0;
                        repeatKeyMask = 0;
                        repeatHoldFrames = 0;
                        statusToast[0] = '\0';
                        state = STATE_EDIT_RELATIONSHIPS;
                    }
                }
            }
        } else if (state == STATE_EDIT_HERO_MII) {
            adjustListNav(kDown, HERO_EDIT_ROW_COUNT, cursorIndex, scrollOffset);

            u32 stepDown = kDown & BATCH_STEP_KEY_MASK;
            u32 stepHeld = kHeld & BATCH_STEP_KEY_MASK;
            u32 stepAction = 0;

            if (stepDown != 0) {
                stepAction = stepDown;
                repeatKeyMask = stepDown;
                repeatHoldFrames = 0;
            } else if (repeatKeyMask != 0 && (stepHeld & repeatKeyMask) == repeatKeyMask) {
                repeatHoldFrames++;
                if (repeatHoldFrames >= REPEAT_DELAY_FRAMES &&
                    ((repeatHoldFrames - REPEAT_DELAY_FRAMES) % REPEAT_INTERVAL_FRAMES) == 0) {
                    stepAction = repeatKeyMask;
                }
            } else {
                repeatKeyMask = 0;
                repeatHoldFrames = 0;
            }

            if (stepAction != 0) {
                int delta = 0;
                if (stepAction & KEY_DRIGHT) delta = 1;
                else if (stepAction & KEY_DLEFT) delta = -1;
                else if (stepAction & KEY_R) delta = 10;
                else if (stepAction & KEY_L) delta = -10;

                if (cursorIndex == 2) {
                    stepHeroEditPersonality(heroSession, (delta > 0) ? 1 : -1);
                } else if (cursorIndex == 3) {
                    if (heroSession.jobEditable) {
                        stepHeroEditJob(heroSession, (delta > 0) ? 1 : -1);
                    } else {
                        snprintf(statusToast, sizeof(statusToast),
                                 "Traveler class is read-only.");
                    }
                } else if (cursorIndex == 4) {
                    if (heroSession.levelEditable) {
                        stepHeroEditLevel(heroSession, delta);
                    } else {
                        snprintf(statusToast, sizeof(statusToast),
                                 "Traveler has no job EXP slot.");
                    }
                } else if (cursorIndex >= 5 && cursorIndex < 5 + MIITOPIA_FOOD_STAT_COUNT) {
                    stepHeroEditFoodBonus(heroSession, cursorIndex - 5, delta);
                }
            }

            if (kDown & KEY_X) {
                if (cursorIndex == 4) {
                    if (heroSession.levelEditable) {
                        setHeroEditLevelMax(heroSession);
                        snprintf(statusToast, sizeof(statusToast), "Staged max Lv.50.");
                    } else {
                        snprintf(statusToast, sizeof(statusToast), "Traveler level is read-only.");
                    }
                } else if (cursorIndex >= 5 && cursorIndex < 5 + MIITOPIA_FOOD_STAT_COUNT) {
                    int f = cursorIndex - 5;
                    setHeroEditFoodBonusMax(heroSession, f);
                    snprintf(statusToast, sizeof(statusToast), "Staged max +99 %s.", getFoodStatName(f));
                }
            } else if (kDown & KEY_SELECT) {
                if (cursorIndex == 0) revertHeroEditName(heroSession);
                else if (cursorIndex == 1) revertHeroEditWarCry(heroSession);
                else if (cursorIndex == 2) revertHeroEditPersonality(heroSession);
                else if (cursorIndex == 3) revertHeroEditJob(heroSession);
                else if (cursorIndex == 4) revertHeroEditLevel(heroSession);
                else if (cursorIndex >= 5 && cursorIndex < 5 + MIITOPIA_FOOD_STAT_COUNT) {
                    revertHeroEditFoodBonus(heroSession, cursorIndex - 5);
                }
                snprintf(statusToast, sizeof(statusToast), "Reverted selected field.");
            } else if (kDown & KEY_B) {
                repeatKeyMask = 0;
                repeatHoldFrames = 0;
                state = STATE_PARTY_LIST;
                cursorIndex = partyReturnCursor;
                scrollOffset = 0;
                adjustListNav(0, MIITOPIA_PARTY_SLOTS, cursorIndex, scrollOffset);
                snprintf(statusToast, sizeof(statusToast), "Mii edit cancelled. Save untouched.");
            } else if ((kDown & KEY_A) && cursorIndex == 0) {
                char buf[64];
                memset(buf, 0, sizeof(buf));
                if (promptSwkbdText("Enter Mii Name (1-10 chars)", heroSession.stagedNameUtf8,
                                    (int)HERO_NAME_MAX_CHARS, false, buf, sizeof(buf))) {
                    if (setHeroEditName(heroSession, buf)) {
                        snprintf(statusToast, sizeof(statusToast), "Staged Name: %.28s", heroSession.stagedNameUtf8);
                    } else {
                        snprintf(statusToast, sizeof(statusToast), "Name cannot be empty.");
                    }
                }
            } else if ((kDown & KEY_A) && cursorIndex == 1) {
                char buf[128];
                memset(buf, 0, sizeof(buf));
                if (promptSwkbdText("Enter War Cry (0-26 chars)", heroSession.stagedWarCryUtf8,
                                    (int)HERO_WARCRY_MAX_CHARS, true, buf, sizeof(buf))) {
                    setHeroEditWarCry(heroSession, buf);
                    snprintf(statusToast, sizeof(statusToast), "Staged War Cry.");
                }
            } else if ((kDown & KEY_Y) || ((kDown & KEY_A) && cursorIndex >= 2)) {
                if (!canConfirmHeroEdit(heroSession)) {
                    snprintf(statusToast, sizeof(statusToast),
                             "No Mii changes yet. Edit a field or [B] Cancel.");
                } else {
                    repeatKeyMask = 0;
                    repeatHoldFrames = 0;
                    statusToast[0] = '\0';
                    state = STATE_CONFIRM_HERO_MII;
                }
            }
        } else if (state == STATE_CONFIRM_HERO_MII) {
            if (kDown & KEY_B) {
                state = STATE_EDIT_HERO_MII;
                snprintf(statusToast, sizeof(statusToast), "Back to Mii Editor (not saved yet).");
            } else if ((kDown & KEY_A) && selectedSourceIdx >= 0) {
                const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
                renderBusyFrame(ui, "Saving Party Mii...",
                                "Backing up, writing hero.sav, verifying 7/7...", false);
                bool createdNewBackup = false;
                std::string createdFolderName;
                TxResult tx = commitHeroMiiEdit(storagePaths, activeSrc,
                                                currentRaw, summary,
                                                heroSession,
                                                sessionBackedUp,
                                                sessionBackupDir,
                                                createdNewBackup,
                                                createdFolderName);
                if (tx.ok) {
                    if (createdNewBackup && !createdFolderName.empty()) {
                        sessionBackupFolderName = createdFolderName;
                    }
                    bool ok = loadAndValidateSelectedSource(ui, storagePaths, activeSrc,
                                                            currentRaw, summary, hasRawAttempt,
                                                            nullptr, 0);
                    if (ok) {
                        refreshBackupLists();
                        state = STATE_PARTY_LIST;
                        cursorIndex = partyReturnCursor;
                        scrollOffset = 0;
                        adjustListNav(0, MIITOPIA_PARTY_SLOTS, cursorIndex, scrollOffset);
                        if (createdNewBackup && !createdFolderName.empty()) {
                            snprintf(statusToast, sizeof(statusToast),
                                     "Mii saved! Bak: %.42s", createdFolderName.c_str());
                        } else {
                            snprintf(statusToast, sizeof(statusToast),
                                     "Mii saved & verified 7/7 SHA-256!");
                        }
                    } else {
                        state = STATE_REFUSED;
                    }
                } else if (tx.journalLeftBehind) {
                    inspectPendingTransaction(storagePaths, sources, pendingTx);
                    state = STATE_RECOVERY;
                    snprintf(statusToast, sizeof(statusToast), "%.90s", tx.message);
                } else {
                    state = STATE_PARTY_LIST;
                    cursorIndex = partyReturnCursor;
                    scrollOffset = 0;
                    adjustListNav(0, MIITOPIA_PARTY_SLOTS, cursorIndex, scrollOffset);
                    snprintf(statusToast, sizeof(statusToast), "%.90s", tx.message);
                }
            }
        } else if (state == STATE_EDIT_RELATIONSHIPS) {
            int totalPairs = (relSession.pairCount > 0) ? relSession.pairCount : 1;
            adjustListNav(kDown, totalPairs, cursorIndex, scrollOffset);

            u32 stepDown = kDown & BATCH_STEP_KEY_MASK;
            u32 stepHeld = kHeld & BATCH_STEP_KEY_MASK;
            u32 stepAction = 0;

            if (stepDown != 0) {
                stepAction = stepDown;
                repeatKeyMask = stepDown;
                repeatHoldFrames = 0;
            } else if (repeatKeyMask != 0 && (stepHeld & repeatKeyMask) == repeatKeyMask) {
                repeatHoldFrames++;
                if (repeatHoldFrames >= REPEAT_DELAY_FRAMES &&
                    ((repeatHoldFrames - REPEAT_DELAY_FRAMES) % REPEAT_INTERVAL_FRAMES) == 0) {
                    stepAction = repeatKeyMask;
                }
            } else {
                repeatKeyMask = 0;
                repeatHoldFrames = 0;
            }

            if (stepAction != 0 && relSession.pairCount > 0) {
                int delta = 0;
                if (stepAction & KEY_DRIGHT) delta = 1;
                else if (stepAction & KEY_DLEFT) delta = -1;
                else if (stepAction & KEY_R) delta = 10;
                else if (stepAction & KEY_L) delta = -10;
                stepRelationshipPair(relSession, cursorIndex, delta);
            }

            if ((kDown & KEY_X) && relSession.pairCount > 0) {
                setRelationshipPairMax(relSession, cursorIndex);
                snprintf(statusToast, sizeof(statusToast), "Staged max Lv.99 (symmetric).");
            } else if ((kDown & KEY_SELECT) && relSession.pairCount > 0) {
                revertRelationshipPair(relSession, cursorIndex);
                snprintf(statusToast, sizeof(statusToast), "Reverted selected pair.");
            } else if (kDown & KEY_B) {
                repeatKeyMask = 0;
                repeatHoldFrames = 0;
                state = STATE_PARTY_LIST;
                cursorIndex = partyReturnCursor;
                scrollOffset = 0;
                adjustListNav(0, MIITOPIA_PARTY_SLOTS, cursorIndex, scrollOffset);
                snprintf(statusToast, sizeof(statusToast), "Relationships cancelled. Save untouched.");
            } else if (kDown & (KEY_Y | KEY_A)) {
                if (!canConfirmRelationshipEdit(relSession)) {
                    snprintf(statusToast, sizeof(statusToast),
                             "No relationship changes yet. Adjust or [B] Cancel.");
                } else {
                    repeatKeyMask = 0;
                    repeatHoldFrames = 0;
                    statusToast[0] = '\0';
                    state = STATE_CONFIRM_RELATIONSHIPS;
                }
            }
        } else if (state == STATE_CONFIRM_RELATIONSHIPS) {
            if (kDown & KEY_B) {
                state = STATE_EDIT_RELATIONSHIPS;
                snprintf(statusToast, sizeof(statusToast), "Back to Relationships (not saved yet).");
            } else if ((kDown & KEY_A) && selectedSourceIdx >= 0) {
                const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
                renderBusyFrame(ui, "Saving Relationships...",
                                "Backing up, writing hero.sav, verifying 7/7...", false);
                bool createdNewBackup = false;
                std::string createdFolderName;
                TxResult tx = commitRelationshipBatchEdit(storagePaths, activeSrc,
                                                          currentRaw, summary,
                                                          relSession,
                                                          sessionBackedUp,
                                                          sessionBackupDir,
                                                          createdNewBackup,
                                                          createdFolderName);
                if (tx.ok) {
                    if (createdNewBackup && !createdFolderName.empty()) {
                        sessionBackupFolderName = createdFolderName;
                    }
                    bool ok = loadAndValidateSelectedSource(ui, storagePaths, activeSrc,
                                                            currentRaw, summary, hasRawAttempt,
                                                            nullptr, 0);
                    if (ok) {
                        refreshBackupLists();
                        state = STATE_PARTY_LIST;
                        cursorIndex = partyReturnCursor;
                        scrollOffset = 0;
                        adjustListNav(0, MIITOPIA_PARTY_SLOTS, cursorIndex, scrollOffset);
                        if (createdNewBackup && !createdFolderName.empty()) {
                            snprintf(statusToast, sizeof(statusToast),
                                     "Relationships saved! Bak: %.34s", createdFolderName.c_str());
                        } else {
                            snprintf(statusToast, sizeof(statusToast),
                                     "Relationships saved & verified 7/7!");
                        }
                    } else {
                        state = STATE_REFUSED;
                    }
                } else if (tx.journalLeftBehind) {
                    inspectPendingTransaction(storagePaths, sources, pendingTx);
                    state = STATE_RECOVERY;
                    snprintf(statusToast, sizeof(statusToast), "%.90s", tx.message);
                } else {
                    state = STATE_PARTY_LIST;
                    cursorIndex = partyReturnCursor;
                    scrollOffset = 0;
                    adjustListNav(0, MIITOPIA_PARTY_SLOTS, cursorIndex, scrollOffset);
                    snprintf(statusToast, sizeof(statusToast), "%.90s", tx.message);
                }
            }
        } else if (state == STATE_EDIT_EQUIPMENT) {
            int itemCount = equipClothingTab
                ? getClothingCountForJob(equipJobId)
                : getWeaponCountForJob(equipJobId);
            if (itemCount < 1) itemCount = 1;
            adjustListNav(kDown, itemCount, cursorIndex, scrollOffset);

            if (kDown & (KEY_DLEFT | KEY_DRIGHT)) {
                equipClothingTab = !equipClothingTab;
                cursorIndex = 0;
                scrollOffset = 0;
                statusToast[0] = '\0';
            } else if (kDown & KEY_L) {
                equipJobId = (equipJobId == 0u) ? (u8)(MIITOPIA_EQUIP_JOB_SLOTS - 1) : (u8)(equipJobId - 1u);
                cursorIndex = 0;
                scrollOffset = 0;
                statusToast[0] = '\0';
            } else if (kDown & KEY_R) {
                equipJobId = (u8)((equipJobId + 1u) % (u8)MIITOPIA_EQUIP_JOB_SLOTS);
                cursorIndex = 0;
                scrollOffset = 0;
                statusToast[0] = '\0';
            } else if (kDown & KEY_A) {
                const EquipmentItemInfo* info = equipClothingTab
                    ? getClothingInfo(equipJobId, cursorIndex)
                    : getWeaponInfo(equipJobId, cursorIndex);
                if (info) {
                    if (!toggleEquipmentOwned(equipSession, equipJobId, equipClothingTab, info->id)) {
                        snprintf(statusToast, sizeof(statusToast),
                                 "Cannot un-own equipped or appearance item.");
                    } else {
                        bool nowOwned = isEquipmentItemOwned(equipSession, equipJobId, equipClothingTab, info->id);
                        snprintf(statusToast, sizeof(statusToast), "%s: %.40s",
                                 nowOwned ? "Owned" : "Un-owned", info->name);
                    }
                }
            } else if (kDown & KEY_X) {
                const EquipmentItemInfo* info = equipClothingTab
                    ? getClothingInfo(equipJobId, cursorIndex)
                    : getWeaponInfo(equipJobId, cursorIndex);
                if (info) {
                    setEquipmentEquipped(equipSession, equipJobId, equipClothingTab, info->id);
                    snprintf(statusToast, sizeof(statusToast), "Equipped (+owned): %.40s", info->name);
                }
            } else if (kDown & KEY_Y) {
                const EquipmentItemInfo* info = equipClothingTab
                    ? getClothingInfo(equipJobId, cursorIndex)
                    : getWeaponInfo(equipJobId, cursorIndex);
                if (info) {
                    setEquipmentAppearance(equipSession, equipJobId, equipClothingTab, info->id);
                    snprintf(statusToast, sizeof(statusToast), "Appearance (+owned): %.40s", info->name);
                }
            } else if (kDown & KEY_SELECT) {
                if (!canConfirmEquipmentEdit(equipSession)) {
                    snprintf(statusToast, sizeof(statusToast),
                             "No gear changes yet. Edit or [B] Cancel.");
                } else {
                    statusToast[0] = '\0';
                    state = STATE_CONFIRM_EQUIPMENT;
                }
            } else if (kDown & KEY_B) {
                state = STATE_PARTY_LIST;
                cursorIndex = partyReturnCursor;
                scrollOffset = 0;
                adjustListNav(0, MIITOPIA_PARTY_SLOTS, cursorIndex, scrollOffset);
                snprintf(statusToast, sizeof(statusToast), "Equipment cancelled. Save untouched.");
            }
        } else if (state == STATE_CONFIRM_EQUIPMENT) {
            if (kDown & KEY_B) {
                state = STATE_EDIT_EQUIPMENT;
                snprintf(statusToast, sizeof(statusToast), "Back to Equipment (not saved yet).");
            } else if ((kDown & KEY_A) && selectedSourceIdx >= 0) {
                const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
                renderBusyFrame(ui, "Saving Equipment...",
                                "Backing up, writing hero.sav + common.sav...", false);
                bool createdNewBackup = false;
                std::string createdFolderName;
                TxResult tx = commitEquipmentEdit(storagePaths, activeSrc,
                                                  currentRaw, summary,
                                                  equipSession,
                                                  sessionBackedUp,
                                                  sessionBackupDir,
                                                  createdNewBackup,
                                                  createdFolderName);
                if (tx.ok) {
                    if (createdNewBackup && !createdFolderName.empty()) {
                        sessionBackupFolderName = createdFolderName;
                    }
                    bool ok = loadAndValidateSelectedSource(ui, storagePaths, activeSrc,
                                                            currentRaw, summary, hasRawAttempt,
                                                            nullptr, 0);
                    if (ok) {
                        refreshBackupLists();
                        state = STATE_PARTY_LIST;
                        cursorIndex = partyReturnCursor;
                        scrollOffset = 0;
                        adjustListNav(0, MIITOPIA_PARTY_SLOTS, cursorIndex, scrollOffset);
                        if (createdNewBackup && !createdFolderName.empty()) {
                            snprintf(statusToast, sizeof(statusToast),
                                     "Gear saved! Bak: %.34s", createdFolderName.c_str());
                        } else {
                            snprintf(statusToast, sizeof(statusToast),
                                     "Gear saved & verified 7/7!");
                        }
                    } else {
                        state = STATE_REFUSED;
                    }
                } else if (tx.journalLeftBehind) {
                    inspectPendingTransaction(storagePaths, sources, pendingTx);
                    state = STATE_RECOVERY;
                    snprintf(statusToast, sizeof(statusToast), "%.90s", tx.message);
                } else {
                    state = STATE_PARTY_LIST;
                    cursorIndex = partyReturnCursor;
                    scrollOffset = 0;
                    adjustListNav(0, MIITOPIA_PARTY_SLOTS, cursorIndex, scrollOffset);
                    snprintf(statusToast, sizeof(statusToast), "%.90s", tx.message);
                }
            }
        } else if (state == STATE_FILE_DETAILS) {
            adjustListNav(kDown, MIITOPIA_FILE_COUNT, cursorIndex, scrollOffset);
            if (kDown & KEY_B) {
                state = STATE_SUMMARY;
                cursorIndex = summaryReturnCursor;
                scrollOffset = 0;
                adjustListNav(0, SUMMARY_ROW_COUNT, cursorIndex, scrollOffset);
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
                bool logged = writeInspectLog(storagePaths.inspectLogPath.c_str(), report);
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

        char statusBanner[96] = "v1.0.0 | Safe Resource Editor";
        char bottomHint[256] = "";

        if (state == STATE_RECOVERY) {
            std::vector<UIRow> rows;
            auto pushInfo = [&](const char* lbl, const char* val, u32 col, UIIconId ic = UI_ICON_NONE) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%.63s", lbl);
                snprintf(r.value, sizeof(r.value), "%.47s", val);
                r.valueColor = col;
                r.icon = ic;
                rows.push_back(r);
            };
            pushInfo("Target Save",
                     pendingTx.target.displayLabel[0] ? pendingTx.target.displayLabel : "Unknown",
                     Theme::colHeader(), UI_ICON_TARGET);
            pushInfo("Region", getRegionCode(pendingTx.region), 0);
            pushInfo("Operation", pendingTx.operation[0] ? pendingTx.operation : "UNKNOWN", 0);

            char matchBuf[48];
            if (!pendingTx.parseOk) {
                snprintf(matchBuf, sizeof(matchBuf), "Journal Unreadable");
            } else if (pendingTx.diagnosis == RECOVERY_ORPHAN_TEMP_FILES) {
                snprintf(matchBuf, sizeof(matchBuf), "7/7 Valid (Temp Leftover)");
            } else {
                snprintf(matchBuf, sizeof(matchBuf), "Pre %d/7 | Post %d/7",
                         pendingTx.matchesPreCount, pendingTx.matchesPostCount);
            }
            pushInfo("Target Status", matchBuf,
                     (pendingTx.diagnosis == RECOVERY_PARTIAL_MISMATCH)
                         ? Theme::colCrimson() : Theme::colOkGreen(),
                     (pendingTx.diagnosis == RECOVERY_PARTIAL_MISMATCH)
                         ? UI_ICON_ALERT : UI_ICON_OK);

            pushInfo("Backup Check",
                     pendingTx.backupValid ? "Verified 7/7 SHA-256" : "None / Unavailable",
                     pendingTx.backupValid ? Theme::colOkGreen() : Theme::colCrimson(),
                     pendingTx.backupValid ? UI_ICON_BACKUP : UI_ICON_ALERT);

            bool isAlert = (pendingTx.diagnosis == RECOVERY_PARTIAL_MISMATCH);
            drawTopDetailCardFrame(ui, "Startup Recovery Check",
                                   isAlert ? "Interrupted Write Detected" : "Recovery Journal Found",
                                   isAlert, getRegionCode(pendingTx.region),
                                   getSourceTag(pendingTx.target.type),
                                   false, rows, pendingTx.summaryMessage);

            snprintf(statusBanner, sizeof(statusBanner), "Recovery Required Before Editing");
            snprintf(bottomHint, sizeof(bottomHint),
                     "%s%s[START] Exit (Keep Journal)\n"
                     "Journal: sdmc:/3ds/mtse/pending_tx.txt",
                     pendingTx.backupValid ? "[A] Restore Verified Backup\n" : "",
                     canClearPendingTx(pendingTx) ? "[X] Clear Journal / Temp Files\n" : "");
        } else if (state == STATE_REFUSED) {
            char srcDesc[192] = "";
            if (selectedSourceIdx >= 0 && selectedSourceIdx < (int)sources.size()) {
                snprintf(srcDesc, sizeof(srcDesc), "Target: %s (%s)",
                         sources[selectedSourceIdx].displayLabel,
                         sources[selectedSourceIdx].subLabel);
            }
            drawTopRefusalFrame(ui, "Miitopia Save Editor", srcDesc, summary.refusalReason);
            snprintf(bottomHint, sizeof(bottomHint),
                     "%s%s[Y] Rescan Saves   [START] Exit\n"
                     "Unidentified saves are never written.",
                     (sources.size() > 1) ? "[A] Switch Save   " : "",
                     hasRawAttempt ? "[X] Write Inspect Log\n" : "");
        } else if (state == STATE_SOURCE_PICKER) {
            std::vector<UIRow> rows;
            for (size_t i = 0; i < sources.size(); i++) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%.46s", sources[i].displayLabel);
                snprintf(r.value, sizeof(r.value), "%.24s", sources[i].subLabel);
                r.valueColor = 0;
                r.icon = UI_ICON_TARGET;
                rows.push_back(r);
            }
            drawTopListFrame(ui, "Select Miitopia Save Source", nullptr, nullptr, true,
                             rows, cursorIndex, scrollOffset);
            snprintf(statusBanner, sizeof(statusBanner),
                     "Found %zu save source(s)", sources.size());
            snprintf(bottomHint, sizeof(bottomHint),
                     "[Up/Down] Choose Save   [A] Open\n"
                     "[Y] Rescan   [START] Exit");
        } else if (state == STATE_SUMMARY) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            std::vector<UIRow> rows;
            char goldFmt[32];
            formatUintWithCommas(summary.gold, goldFmt, sizeof(goldFmt));

            auto pushRow = [&](const char* lbl, const char* val, u32 valColor, UIIconId ic) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%.63s", lbl);
                snprintf(r.value, sizeof(r.value), "%.47s", val);
                r.valueColor = valColor;
                r.icon = ic;
                rows.push_back(r);
            };

            char targetVal[40];
            if (activeSrc.type == SOURCE_CHECKPOINT) {
                snprintf(targetVal, sizeof(targetVal), "%.24s", activeSrc.subLabel);
            } else {
                snprintf(targetVal, sizeof(targetVal), "%s (%s)",
                         getSourceTag(activeSrc.type), getRegionCode(summary.detectedRegion));
            }
            pushRow("Target Save", targetVal, Theme::colHeader(), UI_ICON_TARGET);
            pushRow("Integrity Check", "7/7 Files Valid", Theme::colOkGreen(), UI_ICON_OK);

            u32 resValCol = summary.regionWriteSupported ? Theme::colHeader() : 0;
            char valBuf[48];
            snprintf(valBuf, sizeof(valBuf), "%s G%s", goldFmt, summary.goldAboveGameCap ? " (>cap)" : "");
            pushRow("Gold", valBuf, resValCol, UI_ICON_GOLD);

            snprintf(valBuf, sizeof(valBuf), "%u%s", (unsigned)summary.gameTickets,
                     summary.ticketsAboveGameCap ? " (>cap)" : "");
            pushRow("Game Tickets", valBuf, resValCol, UI_ICON_TICKETS);

            snprintf(valBuf, sizeof(valBuf), "%u%s", (unsigned)summary.hpBananas,
                     summary.bananasAboveGameCap ? " (>cap)" : "");
            pushRow("HP Bananas", valBuf, resValCol, UI_ICON_BANANAS);

            snprintf(valBuf, sizeof(valBuf), "%u%s", (unsigned)summary.mpCandies,
                     summary.candiesAboveGameCap ? " (>cap)" : "");
            pushRow("MP Candies", valBuf, resValCol, UI_ICON_CANDIES);

            snprintf(valBuf, sizeof(valBuf), "HP %u / MP %u >",
                     (unsigned)summary.sprinkles[0], (unsigned)summary.sprinkles[1]);
            pushRow("Sprinkles (5)", valBuf, resValCol, UI_ICON_CANDIES);

            snprintf(valBuf, sizeof(valBuf), "%d / %d owned >",
                     summary.ownedGrubTypes, MIITOPIA_GRUB_COUNT);
            pushRow("Grub Inventory", valBuf, resValCol, UI_ICON_BANANAS);

            if (backupCountForSource > 0) {
                snprintf(valBuf, sizeof(valBuf), "%d saved", backupCountForSource);
            } else {
                snprintf(valBuf, sizeof(valBuf), "None yet");
            }
            pushRow("Back Up Save Now", valBuf, Theme::colOkGreen(), UI_ICON_BACKUP);

            if (!summary.regionWriteSupported) {
                pushRow("Restore from Backup", "JP Read-Only", Theme::colBadgeRo(), UI_ICON_RESTORE);
            } else {
                snprintf(valBuf, sizeof(valBuf), "%zu avail >", compatibleBackups.size());
                pushRow("Restore from Backup", valBuf, Theme::colHeader(), UI_ICON_RESTORE);
            }

            snprintf(valBuf, sizeof(valBuf), "%d / %d Miis >",
                     summary.occupiedPartyCount, MIITOPIA_PARTY_SLOTS);
            pushRow(summary.regionWriteSupported ? "Party & Mii Editor" : "Party Summary (Read-Only)",
                    valBuf, Theme::colHeader(), UI_ICON_PARTY);

            pushRow("Save File Details (7 Files)", "Inspect >", Theme::colHeader(), UI_ICON_FILES);
            pushRow("Write Inspect Log to SD", "Export", Theme::colHeader(), UI_ICON_LOG);

            snprintf(valBuf, sizeof(valBuf), "%zu found >", sources.size());
            pushRow("Switch Save Source", valBuf, Theme::colHeader(), UI_ICON_SWITCH);

            drawTopListFrame(ui, "Miitopia Save Summary",
                             getRegionCode(summary.detectedRegion),
                             getSourceTag(activeSrc.type),
                             !summary.regionWriteSupported,
                             rows, cursorIndex, scrollOffset);

            snprintf(statusBanner, sizeof(statusBanner), "%s",
                     summary.regionWriteSupported
                         ? "v1.0.0 | Safe Resource Editor"
                         : "JP Save: Read-Only Mode in v1");
            snprintf(bottomHint, sizeof(bottomHint),
                     "Active: %s\n"
                     "[A] Edit / Backup / Restore   [Y] Rescan\n"
                     "[START] Exit",
                     activeSrc.displayLabel);
        } else if (state == STATE_EDIT_RESOURCE) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            const ResourceMeta& meta = getResourceMeta(editSession.field);
            UIIconId fieldIcon = resourceFieldToIcon(editSession.field);
            char curFmt[40];
            char newFmt[40];
            char maxFmt[40];
            char curDisp[48];
            char deltaDisp[48];
            formatResourceValue(editSession.field, editSession.originalValue, curFmt, sizeof(curFmt));
            formatResourceValue(editSession.field, editSession.stagedValue, newFmt, sizeof(newFmt));
            formatResourceValue(editSession.field, meta.maxValue, maxFmt, sizeof(maxFmt));

            snprintf(curDisp, sizeof(curDisp), "%s%s", curFmt,
                     editSession.originalAboveCap ? " (>cap)" : "");

            int64_t diff = (int64_t)editSession.stagedValue - (int64_t)editSession.originalValue;
            if (diff == 0) {
                snprintf(deltaDisp, sizeof(deltaDisp), "No change");
            } else {
                char absFmt[36];
                u32 absDiff = (u32)(diff < 0 ? -diff : diff);
                formatResourceValue(editSession.field, absDiff, absFmt, sizeof(absFmt));
                snprintf(deltaDisp, sizeof(deltaDisp), "%c%s", diff > 0 ? '+' : '-', absFmt);
            }

            const char* stepDesc = (editSession.field == RES_GOLD)
                ? "L/R:10k  U/D:1k  </>:100"
                : "L/R:100  U/D:10  </>:1";

            std::vector<UIRow> rows;
            auto pushInfo = [&](const char* lbl, const char* val, u32 col, UIIconId ic = UI_ICON_NONE) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%.63s", lbl);
                snprintf(r.value, sizeof(r.value), "%.47s", val);
                r.valueColor = col;
                r.icon = ic;
                rows.push_back(r);
            };
            pushInfo("Current Value", curDisp, 0, fieldIcon);
            u32 newCol = (editSession.stagedValue > meta.maxValue)
                ? Theme::colCrimson()
                : (editSession.modified ? Theme::colOkGreen() : Theme::colTextDark());
            pushInfo("New Value", newFmt, newCol, fieldIcon);
            pushInfo("Change", deltaDisp,
                     diff == 0 ? Theme::colTextMuted() : (diff > 0 ? Theme::colOkGreen() : Theme::colCrimson()));
            pushInfo("Verified Max", maxFmt, Theme::colHeader(), UI_ICON_OK);
            pushInfo("Step Controls", stepDesc, Theme::colTextDark());

            char cardTitle[64];
            snprintf(cardTitle, sizeof(cardTitle), "Adjust %s (common.sav)", meta.name);
            const char* note = (editSession.originalAboveCap && !editSession.modified)
                ? "Pre-existing value is above verified max. First step clamps into range. [A] disabled until changed."
                : "Adjust with D-pad/L/R, [X] Max, or [Y] Revert. [B] cancels with zero writes and no backup.";

            drawTopDetailCardFrame(ui, "Edit Resource", cardTitle, false,
                                   getRegionCode(summary.detectedRegion),
                                   getSourceTag(activeSrc.type),
                                   false, rows, note);

            snprintf(statusBanner, sizeof(statusBanner), "Editing %s (Hold D-pad/L/R)", meta.name);
            snprintf(bottomHint, sizeof(bottomHint),
                     "[L/R] Large  [U/D] Med  [</>] Small\n"
                     "[X] Max   [Y] Revert\n"
                     "[A] Review Confirm   [B] Cancel");
        } else if (state == STATE_CONFIRM_EDIT) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            const ResourceMeta& meta = getResourceMeta(editSession.field);
            char curFmt[24];
            char newFmt[24];
            char transition[48];
            char backupStat[48];
            formatResourceValue(editSession.field, editSession.originalValue, curFmt, sizeof(curFmt));
            formatResourceValue(editSession.field, editSession.stagedValue, newFmt, sizeof(newFmt));
            snprintf(transition, sizeof(transition), "%.19s -> %.19s", curFmt, newFmt);

            if (sessionBackedUp && !sessionBackupFolderName.empty()) {
                snprintf(backupStat, sizeof(backupStat), "Protected: %.34s",
                         sessionBackupFolderName.c_str());
            } else {
                snprintf(backupStat, sizeof(backupStat), "Auto-backup 7 files first");
            }

            std::vector<UIRow> rows;
            auto pushInfo = [&](const char* lbl, const char* val, u32 col, UIIconId ic = UI_ICON_NONE) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%.63s", lbl);
                snprintf(r.value, sizeof(r.value), "%.47s", val);
                r.valueColor = col;
                r.icon = ic;
                rows.push_back(r);
            };
            pushInfo("Target Save", activeSrc.displayLabel, Theme::colHeader(), UI_ICON_TARGET);
            pushInfo("Resource", meta.name, 0, resourceFieldToIcon(editSession.field));
            pushInfo("Current -> New", transition, Theme::colOkGreen());
            pushInfo("File Written", "common.sav only (6 untouched)", Theme::colHeader(), UI_ICON_FILES);
            pushInfo("Backup Status", backupStat,
                     sessionBackedUp ? Theme::colOkGreen() : Theme::colCrimson(),
                     sessionBackedUp ? UI_ICON_OK : UI_ICON_BACKUP);

            drawTopDetailCardFrame(ui, "Confirm Resource Edit",
                                   "Save This Change?",
                                   true,
                                   getRegionCode(summary.detectedRegion),
                                   getSourceTag(activeSrc.type),
                                   false, rows,
                                   "Press [A] to save common.sav and verify 7/7 SHA-256 hashes. "
                                   "Press [B] to cancel with no backup or write.");
            snprintf(statusBanner, sizeof(statusBanner), "Confirm Before Writing Save");
            snprintf(bottomHint, sizeof(bottomHint),
                     "[A] Confirm & Save common.sav\n"
                     "[B] Cancel (No Backup or Write)\n"
                     "[START] Exit");
        } else if (state == STATE_EDIT_SPRINKLES) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            std::vector<UIRow> rows;
            for (int i = 0; i < MIITOPIA_SPRINKLE_COUNT; i++) {
                const SprinkleMeta& sm = getSprinkleMeta(i);
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%s (max %u)", sm.name, (unsigned)sm.maxValue);
                if (sprinkleSession.modified[i]) {
                    snprintf(r.value, sizeof(r.value), "%u -> %u",
                             (unsigned)sprinkleSession.originalValues[i],
                             (unsigned)sprinkleSession.stagedValues[i]);
                    r.valueColor = Theme::colOkGreen();
                } else {
                    snprintf(r.value, sizeof(r.value), "%u%s",
                             (unsigned)sprinkleSession.stagedValues[i],
                             sprinkleSession.originalAboveCap[i] ? " (>cap)" : "");
                    r.valueColor = sprinkleSession.originalAboveCap[i]
                        ? Theme::colCrimson() : Theme::colHeader();
                }
                r.icon = UI_ICON_CANDIES;
                rows.push_back(r);
            }
            drawTopListFrame(ui, "Edit Sprinkles (Batch)",
                             getRegionCode(summary.detectedRegion),
                             getSourceTag(activeSrc.type),
                             false, rows, cursorIndex, scrollOffset);
            int modCnt = countModifiedSprinkles(sprinkleSession);
            snprintf(statusBanner, sizeof(statusBanner),
                     "Modified: %d/5 | Unlock 0x0100=%u (RO)",
                     modCnt, (unsigned)sprinkleSession.unlockByteReadOnly);
            snprintf(bottomHint, sizeof(bottomHint),
                     "[</>] Small  [L/R] Med  [X] Max  [Y] Revert\n"
                     "[A] Review & Save (%d)   [B] Cancel All",
                     modCnt);
        } else if (state == STATE_CONFIRM_SPRINKLES) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            std::vector<UIRow> rows;
            auto pushInfo = [&](const char* lbl, const char* val, u32 col, UIIconId ic = UI_ICON_NONE) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%.63s", lbl);
                snprintf(r.value, sizeof(r.value), "%.47s", val);
                r.valueColor = col;
                r.icon = ic;
                rows.push_back(r);
            };
            pushInfo("Target Save", activeSrc.displayLabel, Theme::colHeader(), UI_ICON_TARGET);
            int shown = 0;
            int totalMod = countModifiedSprinkles(sprinkleSession);
            for (int i = 0; i < MIITOPIA_SPRINKLE_COUNT; i++) {
                if (sprinkleSession.modified[i] &&
                    sprinkleSession.stagedValues[i] != sprinkleSession.originalValues[i]) {
                    if (shown < 3) {
                        const SprinkleMeta& sm = getSprinkleMeta(i);
                        char tr[40];
                        snprintf(tr, sizeof(tr), "%u -> %u",
                                 (unsigned)sprinkleSession.originalValues[i],
                                 (unsigned)sprinkleSession.stagedValues[i]);
                        pushInfo(sm.name, tr, Theme::colOkGreen(), UI_ICON_CANDIES);
                    }
                    shown++;
                }
            }
            if (totalMod > 3) {
                char moreBuf[32];
                snprintf(moreBuf, sizeof(moreBuf), "+%d more sprinkle(s)", totalMod - 3);
                pushInfo("Additional", moreBuf, Theme::colOkGreen());
            }
            pushInfo("File Written", "common.sav (0x0100 untouched)", Theme::colHeader(), UI_ICON_FILES);
            char backupStat[48];
            if (sessionBackedUp && !sessionBackupFolderName.empty()) {
                snprintf(backupStat, sizeof(backupStat), "Protected: %.34s",
                         sessionBackupFolderName.c_str());
            } else {
                snprintf(backupStat, sizeof(backupStat), "Auto-backup 7 files first");
            }
            pushInfo("Backup Status", backupStat,
                     sessionBackedUp ? Theme::colOkGreen() : Theme::colCrimson(),
                     sessionBackedUp ? UI_ICON_OK : UI_ICON_BACKUP);

            drawTopDetailCardFrame(ui, "Confirm Sprinkles Edit",
                                   "Save Sprinkle Changes?",
                                   true,
                                   getRegionCode(summary.detectedRegion),
                                   getSourceTag(activeSrc.type),
                                   false, rows,
                                   "Press [A] to write common.sav & verify 7/7 SHA-256. "
                                   "Press [B] to go back without writing.");
            snprintf(statusBanner, sizeof(statusBanner), "Confirm %d Sprinkle Change(s)", totalMod);
            snprintf(bottomHint, sizeof(bottomHint),
                     "[A] Confirm & Save common.sav\n"
                     "[B] Back to Sprinkles (No Write)\n"
                     "[START] Exit");
        } else if (state == STATE_EDIT_GRUB) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            std::vector<UIRow> rows;
            if (filteredGrubIndices.empty()) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "(No grub in '%s' filter)",
                         getGrubFilterLabel(grubFilter));
                snprintf(r.value, sizeof(r.value), "[Y] Filter");
                r.valueColor = Theme::colTextMuted();
                rows.push_back(r);
            } else {
                for (size_t i = 0; i < filteredGrubIndices.size(); i++) {
                    int slotIdx = filteredGrubIndices[i];
                    UIRow r;
                    snprintf(r.label, sizeof(r.label), "%.38s", getGrubName(slotIdx));
                    if (grubSession.modified[slotIdx]) {
                        snprintf(r.value, sizeof(r.value), "%u -> %u",
                                 (unsigned)grubSession.originalValues[slotIdx],
                                 (unsigned)grubSession.stagedValues[slotIdx]);
                        r.valueColor = Theme::colOkGreen();
                    } else {
                        snprintf(r.value, sizeof(r.value), "%u%s",
                                 (unsigned)grubSession.stagedValues[slotIdx],
                                 grubSession.originalAboveCap[slotIdx] ? " (>99)" : "");
                        r.valueColor = grubSession.originalAboveCap[slotIdx]
                            ? Theme::colCrimson()
                            : (grubSession.stagedValues[slotIdx] > 0u ? Theme::colHeader() : Theme::colTextMuted());
                    }
                    r.icon = UI_ICON_BANANAS;
                    rows.push_back(r);
                }
            }
            char hdrTitle[48];
            snprintf(hdrTitle, sizeof(hdrTitle), "Grub [%s]", getGrubFilterLabel(grubFilter));
            drawTopListFrame(ui, hdrTitle,
                             getRegionCode(summary.detectedRegion),
                             getSourceTag(activeSrc.type),
                             false, rows, cursorIndex, scrollOffset);
            int modCnt = countModifiedGrub(grubSession);
            snprintf(statusBanner, sizeof(statusBanner),
                     "%zu shown | %d modified (cap 99)",
                     filteredGrubIndices.size(), modCnt);
            snprintf(bottomHint, sizeof(bottomHint),
                     "[</>] -/+1  [L/R] Page  [X] Max 99  [SEL] Revert\n"
                     "[Y] Filter   [A] Review (%d)   [B] Cancel All",
                     modCnt);
        } else if (state == STATE_CONFIRM_GRUB) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            std::vector<UIRow> rows;
            auto pushInfo = [&](const char* lbl, const char* val, u32 col, UIIconId ic = UI_ICON_NONE) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%.63s", lbl);
                snprintf(r.value, sizeof(r.value), "%.47s", val);
                r.valueColor = col;
                r.icon = ic;
                rows.push_back(r);
            };
            int totalMod = countModifiedGrub(grubSession);
            char countVal[32];
            snprintf(countVal, sizeof(countVal), "%d dish(es) changed", totalMod);
            pushInfo("Grub Changes", countVal, Theme::colOkGreen(), UI_ICON_BANANAS);

            int shown = 0;
            for (int i = 0; i < MIITOPIA_GRUB_COUNT && shown < 3; i++) {
                if (grubSession.modified[i] &&
                    grubSession.stagedValues[i] != grubSession.originalValues[i]) {
                    char tr[32];
                    snprintf(tr, sizeof(tr), "%u -> %u",
                             (unsigned)grubSession.originalValues[i],
                             (unsigned)grubSession.stagedValues[i]);
                    pushInfo(getGrubName(i), tr, Theme::colOkGreen());
                    shown++;
                }
            }
            if (totalMod > 3) {
                char moreBuf[32];
                snprintf(moreBuf, sizeof(moreBuf), "+%d more dish(es)", totalMod - 3);
                pushInfo("Additional", moreBuf, Theme::colOkGreen());
            }
            pushInfo("File Written", "common.sav (catalog untouched)", Theme::colHeader(), UI_ICON_FILES);
            char backupStat[48];
            if (sessionBackedUp && !sessionBackupFolderName.empty()) {
                snprintf(backupStat, sizeof(backupStat), "Protected: %.34s",
                         sessionBackupFolderName.c_str());
            } else {
                snprintf(backupStat, sizeof(backupStat), "Auto-backup 7 files first");
            }
            pushInfo("Backup Status", backupStat,
                     sessionBackedUp ? Theme::colOkGreen() : Theme::colCrimson(),
                     sessionBackedUp ? UI_ICON_OK : UI_ICON_BACKUP);

            drawTopDetailCardFrame(ui, "Confirm Grub Inventory Edit",
                                   "Save Grub Changes?",
                                   true,
                                   getRegionCode(summary.detectedRegion),
                                   getSourceTag(activeSrc.type),
                                   false, rows,
                                   "Press [A] to write common.sav & verify 7/7 SHA-256. "
                                   "Press [B] to go back without writing.");
            snprintf(statusBanner, sizeof(statusBanner), "Confirm %d Grub Change(s)", totalMod);
            snprintf(bottomHint, sizeof(bottomHint),
                     "[A] Confirm & Save common.sav\n"
                     "[B] Back to Grub (No Write)\n"
                     "[START] Exit");
        } else if (state == STATE_BACKUP_BROWSER) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            std::vector<UIRow> rows;
            if (compatibleBackups.empty()) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "(No verified backups for %s)",
                         getRegionCode(summary.detectedRegion));
                snprintf(r.value, sizeof(r.value), "-");
                r.valueColor = Theme::colTextMuted();
                r.icon = UI_ICON_RESTORE;
                rows.push_back(r);
            } else {
                for (size_t i = 0; i < compatibleBackups.size(); i++) {
                    const BackupRecord& br = compatibleBackups[i];
                    char tsDisp[32];
                    formatTimestampDisplay(br.timestamp, tsDisp, sizeof(tsDisp));
                    UIRow r;
                    snprintf(r.label, sizeof(r.label), "%s%s",
                             br.isInitial ? "[INIT] " : "", tsDisp);
                    snprintf(r.value, sizeof(r.value), "%.22s", br.sourceKey.c_str());
                    r.valueColor = br.isInitial ? Theme::colOkGreen() : Theme::colHeader();
                    r.icon = br.isInitial ? UI_ICON_BACKUP : UI_ICON_RESTORE;
                    rows.push_back(r);
                }
            }
            drawTopListFrame(ui, "Select Backup to Restore",
                             getRegionCode(summary.detectedRegion),
                             getSourceTag(activeSrc.type),
                             false, rows, cursorIndex, scrollOffset);
            if (incompleteBackupCount > 0) {
                snprintf(statusBanner, sizeof(statusBanner),
                         "%zu verified (%d incomplete skipped)",
                         compatibleBackups.size(), incompleteBackupCount);
            } else {
                snprintf(statusBanner, sizeof(statusBanner),
                         "%zu verified backup(s) (newest first)",
                         compatibleBackups.size());
            }
            snprintf(bottomHint, sizeof(bottomHint),
                     "Target: %s\n"
                     "[A] Verify SHA-256 & Review   [B] Back\n"
                     "Backups stay in sdmc:/3ds/mtse/backups/",
                     activeSrc.displayLabel);
        } else if (state == STATE_CONFIRM_RESTORE) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            char tsDisp[32];
            formatTimestampDisplay(selectedBackup.timestamp, tsDisp, sizeof(tsDisp));
            std::vector<UIRow> rows;
            auto pushInfo = [&](const char* lbl, const char* val, u32 col, UIIconId ic = UI_ICON_NONE) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%.63s", lbl);
                snprintf(r.value, sizeof(r.value), "%.47s", val);
                r.valueColor = col;
                r.icon = ic;
                rows.push_back(r);
            };
            pushInfo("Target Save", activeSrc.displayLabel, Theme::colHeader(), UI_ICON_TARGET);
            pushInfo("Backup Time", tsDisp, 0);
            pushInfo("Backup Tag", selectedBackup.isInitial ? "INITIAL" : "Snapshot",
                     selectedBackup.isInitial ? Theme::colOkGreen() : Theme::colHeader(),
                     UI_ICON_BACKUP);
            char folderShort[48];
            snprintf(folderShort, sizeof(folderShort), "%.30s", selectedBackup.folderName.c_str());
            pushInfo("Backup Folder", folderShort, 0, UI_ICON_FILES);
            pushInfo("Backup SHA-256", "7/7 Files Verified", Theme::colOkGreen(), UI_ICON_OK);
            pushInfo("Action", "Overwrite 7 files & verify", Theme::colCrimson(), UI_ICON_ALERT);

            drawTopDetailCardFrame(ui, "Confirm 7-File Restore",
                                   "Overwrite Target Save?",
                                   true,
                                   getRegionCode(summary.detectedRegion),
                                   getSourceTag(activeSrc.type),
                                   false, rows,
                                   "Press [A] to write all 7 files and verify 7/7 SHA-256 hashes. "
                                   "Press [B] to cancel with zero changes.");
            snprintf(statusBanner, sizeof(statusBanner), "Confirm Before Overwriting Save");
            snprintf(bottomHint, sizeof(bottomHint),
                     "[A] Confirm 7-File Restore\n"
                     "[B] Cancel (Leaves Save Byte-Identical)\n"
                     "[START] Exit");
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
                    r.icon = UI_ICON_PARTY;
                } else {
                    snprintf(r.label, sizeof(r.label), "%d. (Empty Slot)", i + 1);
                    snprintf(r.value, sizeof(r.value), "-");
                    r.valueColor = Theme::colTextMuted();
                }
                rows.push_back(r);
            }
            drawTopListFrame(ui,
                             summary.regionWriteSupported ? "Party & Mii Editor" : "Party Summary (Read-Only)",
                             getRegionCode(summary.detectedRegion),
                             getSourceTag(activeSrc.type),
                             !summary.regionWriteSupported,
                             rows, cursorIndex, scrollOffset);
            snprintf(statusBanner, sizeof(statusBanner), "%s",
                     summary.regionWriteSupported
                         ? "Select an occupied Mii to edit (hero.sav)"
                         : "hero.sav (10 Inn Slots) - Read-Only");
            snprintf(bottomHint, sizeof(bottomHint), "%s",
                     summary.regionWriteSupported
                         ? "[A] Edit Mii   [Y] Equipment   [X] Relationships\n[Up/Down] Scroll Party   [B] Back"
                         : "[Up/Down] Scroll Party   [B] Back\n[START] Exit");
        } else if (state == STATE_EDIT_HERO_MII) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            std::vector<UIRow> rows;
            auto pushRow = [&](const char* lbl, const char* val, u32 col, UIIconId ic = UI_ICON_PARTY) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%.63s", lbl);
                snprintf(r.value, sizeof(r.value), "%.47s", val);
                r.valueColor = col;
                r.icon = ic;
                rows.push_back(r);
            };
            char valBuf[64];

            // Row 0: Name
            if (heroSession.nameModified) {
                snprintf(valBuf, sizeof(valBuf), "%.20s*", heroSession.stagedNameUtf8);
                pushRow("Name [A: Keyboard]", valBuf, Theme::colOkGreen());
            } else {
                snprintf(valBuf, sizeof(valBuf), "%.20s", heroSession.stagedNameUtf8);
                pushRow("Name [A: Keyboard]", valBuf, Theme::colHeader());
            }

            // Row 1: War Cry
            if (heroSession.warCryModified) {
                snprintf(valBuf, sizeof(valBuf), "%.22s*",
                         heroSession.stagedWarCryUtf8[0] ? heroSession.stagedWarCryUtf8 : "(Empty)");
                pushRow("War Cry [A: Keyboard]", valBuf, Theme::colOkGreen());
            } else {
                snprintf(valBuf, sizeof(valBuf), "%.22s",
                         heroSession.stagedWarCryUtf8[0] ? heroSession.stagedWarCryUtf8 : "(Empty)");
                pushRow("War Cry [A: Keyboard]", valBuf, Theme::colHeader());
            }

            // Row 2: Personality
            if (heroSession.personalityModified) {
                snprintf(valBuf, sizeof(valBuf), "%s -> %s",
                         getPersonalityName(heroSession.originalPersonality),
                         getPersonalityName(heroSession.stagedPersonality));
                pushRow("Personality", valBuf, Theme::colOkGreen());
            } else {
                snprintf(valBuf, sizeof(valBuf), "%s", getPersonalityName(heroSession.stagedPersonality));
                pushRow("Personality", valBuf, Theme::colHeader());
            }

            // Row 3: Class / Job
            if (!heroSession.jobEditable) {
                pushRow("Class / Job", "Traveler (RO)", Theme::colTextMuted());
            } else if (heroSession.jobModified) {
                snprintf(valBuf, sizeof(valBuf), "%s -> %s",
                         getJobName(heroSession.originalJobId),
                         getJobName(heroSession.stagedJobId));
                pushRow("Class / Job", valBuf,
                        heroSession.switchedToZeroExpJob ? Theme::colCrimson() : Theme::colOkGreen());
            } else {
                snprintf(valBuf, sizeof(valBuf), "%s", getJobName(heroSession.stagedJobId));
                pushRow("Class / Job", valBuf, Theme::colHeader());
            }

            // Row 4: Level (Current / Staged Job)
            char lvlLbl[48];
            snprintf(lvlLbl, sizeof(lvlLbl), "Level (%s)", heroSession.jobName);
            if (!heroSession.levelEditable) {
                pushRow(lvlLbl, "Read-Only", Theme::colTextMuted());
            } else if (heroSession.levelModified) {
                snprintf(valBuf, sizeof(valBuf), "Lv.%u -> Lv.%u",
                         (unsigned)heroSession.originalLevel, (unsigned)heroSession.stagedLevel);
                pushRow(lvlLbl, valBuf, Theme::colOkGreen());
            } else {
                snprintf(valBuf, sizeof(valBuf), "Lv.%u (%lu EXP)",
                         (unsigned)heroSession.stagedLevel, (unsigned long)heroSession.stagedActiveExp);
                pushRow(lvlLbl, valBuf, Theme::colHeader());
            }

            // Rows 5..10: Grub Stat Boosts (+0..+99)
            for (int f = 0; f < MIITOPIA_FOOD_STAT_COUNT; f++) {
                char fLbl[32];
                snprintf(fLbl, sizeof(fLbl), "Grub %s", getFoodStatName(f));
                if (heroSession.foodModified[f]) {
                    snprintf(valBuf, sizeof(valBuf), "+%u -> +%u",
                             (unsigned)heroSession.originalFoodBonus[f],
                             (unsigned)heroSession.stagedFoodBonus[f]);
                    pushRow(fLbl, valBuf, Theme::colOkGreen(), UI_ICON_BANANAS);
                } else {
                    snprintf(valBuf, sizeof(valBuf), "+%u%s",
                             (unsigned)heroSession.stagedFoodBonus[f],
                             heroSession.foodAboveCap[f] ? " (>cap)" : "");
                    pushRow(fLbl, valBuf,
                            heroSession.foodAboveCap[f] ? Theme::colCrimson() : Theme::colHeader(),
                            UI_ICON_BANANAS);
                }
            }

            char hdrTitle[48];
            snprintf(hdrTitle, sizeof(hdrTitle), "Edit Mii #%d: %.20s",
                     heroSession.slotIndex + 1, heroSession.stagedNameUtf8);
            drawTopListFrame(ui, hdrTitle,
                             getRegionCode(summary.detectedRegion),
                             getSourceTag(activeSrc.type),
                             false, rows, cursorIndex, scrollOffset);

            int modCnt = countModifiedHeroFields(heroSession);
            if (cursorIndex == 2) {
                snprintf(statusBanner, sizeof(statusBanner),
                         "Food likes are fixed at creation & don't change.");
            } else if (cursorIndex == 3 && heroSession.switchedToZeroExpJob) {
                snprintf(statusBanner, sizeof(statusBanner),
                         "Note: 0-EXP job selected (equipment unchanged).");
            } else {
                snprintf(statusBanner, sizeof(statusBanner),
                         "hero.sav Slot %d | %d field(s) modified",
                         heroSession.slotIndex + 1, modCnt);
            }
            if (cursorIndex <= 1) {
                snprintf(bottomHint, sizeof(bottomHint),
                         "[A] Open 3DS Keyboard   [SEL] Revert Field\n"
                         "[Y] Review (%d)   [B] Cancel All",
                         modCnt);
            } else {
                snprintf(bottomHint, sizeof(bottomHint),
                         "[</>] -/+1  [L/R] -/+10  [X] Max  [SEL] Revert\n"
                         "[Y/A] Review (%d)   [B] Cancel All",
                         modCnt);
            }
        } else if (state == STATE_CONFIRM_HERO_MII) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            std::vector<UIRow> rows;
            auto pushInfo = [&](const char* lbl, const char* val, u32 col, UIIconId ic = UI_ICON_NONE) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%.63s", lbl);
                snprintf(r.value, sizeof(r.value), "%.47s", val);
                r.valueColor = col;
                r.icon = ic;
                rows.push_back(r);
            };

            int totalMod = countModifiedHeroFields(heroSession);
            int maxShow = heroSession.switchedToZeroExpJob ? 3 : 4;
            int shown = 0;
            char tr[48];

            if (heroSession.nameModified && shown < maxShow) {
                snprintf(tr, sizeof(tr), "%.12s -> %.12s",
                         heroSession.originalNameUtf8, heroSession.stagedNameUtf8);
                pushInfo("Name", tr, Theme::colOkGreen(), UI_ICON_PARTY);
                shown++;
            }
            if (heroSession.warCryModified && shown < maxShow) {
                snprintf(tr, sizeof(tr), "%.10s -> %.10s",
                         heroSession.originalWarCryUtf8[0] ? heroSession.originalWarCryUtf8 : "(Empty)",
                         heroSession.stagedWarCryUtf8[0] ? heroSession.stagedWarCryUtf8 : "(Empty)");
                pushInfo("War Cry", tr, Theme::colOkGreen(), UI_ICON_PARTY);
                shown++;
            }
            if (heroSession.personalityModified && shown < maxShow) {
                snprintf(tr, sizeof(tr), "%s -> %s",
                         getPersonalityName(heroSession.originalPersonality),
                         getPersonalityName(heroSession.stagedPersonality));
                pushInfo("Personality", tr, Theme::colOkGreen(), UI_ICON_PARTY);
                shown++;
            }
            if (heroSession.jobModified && shown < maxShow) {
                snprintf(tr, sizeof(tr), "%s -> %s",
                         getJobName(heroSession.originalJobId),
                         getJobName(heroSession.stagedJobId));
                pushInfo("Class / Job", tr,
                         heroSession.switchedToZeroExpJob ? Theme::colCrimson() : Theme::colOkGreen(),
                         UI_ICON_PARTY);
                shown++;
            }
            if (heroSession.levelModified && shown < maxShow) {
                snprintf(tr, sizeof(tr), "Lv.%u -> Lv.%u (%lu EXP)",
                         (unsigned)heroSession.originalLevel,
                         (unsigned)heroSession.stagedLevel,
                         (unsigned long)heroSession.stagedActiveExp);
                pushInfo("Level", tr, Theme::colOkGreen(), UI_ICON_PARTY);
                shown++;
            }
            for (int f = 0; f < MIITOPIA_FOOD_STAT_COUNT && shown < maxShow; f++) {
                if (heroSession.foodModified[f]) {
                    char fLbl[32];
                    snprintf(fLbl, sizeof(fLbl), "Grub %s", getFoodStatName(f));
                    snprintf(tr, sizeof(tr), "+%u -> +%u (%lu EXP)",
                             (unsigned)heroSession.originalFoodBonus[f],
                             (unsigned)heroSession.stagedFoodBonus[f],
                             (unsigned long)heroSession.stagedFoodExp[f]);
                    pushInfo(fLbl, tr, Theme::colOkGreen(), UI_ICON_BANANAS);
                    shown++;
                }
            }
            if (totalMod > shown) {
                snprintf(tr, sizeof(tr), "+%d more field(s)", totalMod - shown);
                pushInfo("Additional", tr, Theme::colOkGreen());
            }
            if (heroSession.switchedToZeroExpJob) {
                pushInfo("Class Warning", "Lv.1 (0 EXP) job; verify gear in-game",
                         Theme::colCrimson(), UI_ICON_ALERT);
            }

            pushInfo("File Written", "hero.sav (CFSD untouched)", Theme::colHeader(), UI_ICON_FILES);
            char backupStat[48];
            if (sessionBackedUp && !sessionBackupFolderName.empty()) {
                snprintf(backupStat, sizeof(backupStat), "Protected: %.34s",
                         sessionBackupFolderName.c_str());
            } else {
                snprintf(backupStat, sizeof(backupStat), "Auto-backup 7 files first");
            }
            pushInfo("Backup Status", backupStat,
                     sessionBackedUp ? Theme::colOkGreen() : Theme::colCrimson(),
                     sessionBackedUp ? UI_ICON_OK : UI_ICON_BACKUP);

            char cardSub[48];
            snprintf(cardSub, sizeof(cardSub), "Save Slot #%d (%.16s)?",
                     heroSession.slotIndex + 1, heroSession.stagedNameUtf8);
            drawTopDetailCardFrame(ui, "Confirm Party Mii Edit",
                                   cardSub,
                                   true,
                                   getRegionCode(summary.detectedRegion),
                                   getSourceTag(activeSrc.type),
                                   false, rows,
                                   "Press [A] to write hero.sav & verify 7/7 SHA-256. "
                                   "Press [B] to go back without writing.");
            snprintf(statusBanner, sizeof(statusBanner), "%s",
                     heroSession.switchedToZeroExpJob
                         ? "Warning: Switching to 0-EXP job (gear untouched)"
                         : "Confirm Party Mii Changes");
            snprintf(bottomHint, sizeof(bottomHint),
                     "[A] Confirm & Save hero.sav\n"
                     "[B] Back to Mii Editor (No Write)\n"
                     "[START] Exit");
        } else if (state == STATE_EDIT_RELATIONSHIPS) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            std::vector<UIRow> rows;
            for (int i = 0; i < relSession.pairCount; i++) {
                const RelationshipPairEntry& p = relSession.pairs[i];
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%.12s <-> %.12s", p.nameA, p.nameB);
                if (p.modified) {
                    snprintf(r.value, sizeof(r.value), "Lv.%u -> Lv.%u",
                             (unsigned)p.originalLevel, (unsigned)p.stagedLevel);
                    r.valueColor = Theme::colOkGreen();
                } else {
                    snprintf(r.value, sizeof(r.value), "Lv.%u%s",
                             (unsigned)p.originalLevel,
                             p.originallyAsymmetric ? " (~)" : "");
                    r.valueColor = Theme::colHeader();
                }
                r.icon = UI_ICON_PARTY;
                rows.push_back(r);
            }
            drawTopListFrame(ui, "Party Relationships (Symmetric)",
                             getRegionCode(summary.detectedRegion),
                             getSourceTag(activeSrc.type),
                             false, rows, cursorIndex, scrollOffset);

            int modCnt = countModifiedRelationships(relSession);
            if (cursorIndex >= 0 && cursorIndex < relSession.pairCount) {
                const RelationshipPairEntry& fp = relSession.pairs[cursorIndex];
                snprintf(statusBanner, sizeof(statusBanner),
                         "Raw EXP A->B:%u B->A:%u | %d pair(s) mod",
                         (unsigned)fp.originalExpAB, (unsigned)fp.originalExpBA, modCnt);
            } else {
                snprintf(statusBanner, sizeof(statusBanner),
                         "%d pair(s) | %d modified", relSession.pairCount, modCnt);
            }
            snprintf(bottomHint, sizeof(bottomHint),
                     "[</>] -/+1  [L/R] -/+10  [X] Max 99  [SEL] Revert\n"
                     "[Y/A] Review (%d)   [B] Cancel All",
                     modCnt);
        } else if (state == STATE_CONFIRM_RELATIONSHIPS) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            std::vector<UIRow> rows;
            auto pushInfo = [&](const char* lbl, const char* val, u32 col, UIIconId ic = UI_ICON_NONE) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%.63s", lbl);
                snprintf(r.value, sizeof(r.value), "%.47s", val);
                r.valueColor = col;
                r.icon = ic;
                rows.push_back(r);
            };
            int totalMod = countModifiedRelationships(relSession);
            char countVal[32];
            snprintf(countVal, sizeof(countVal), "%d pair(s) changed", totalMod);
            pushInfo("Relationship Changes", countVal, Theme::colOkGreen(), UI_ICON_PARTY);

            int shown = 0;
            for (int i = 0; i < relSession.pairCount && shown < 3; i++) {
                const RelationshipPairEntry& p = relSession.pairs[i];
                if (p.modified) {
                    char pairLbl[40];
                    char tr[36];
                    snprintf(pairLbl, sizeof(pairLbl), "%.10s <-> %.10s", p.nameA, p.nameB);
                    snprintf(tr, sizeof(tr), "Lv.%u -> Lv.%u (%u EXP)",
                             (unsigned)p.originalLevel, (unsigned)p.stagedLevel, (unsigned)p.stagedExp);
                    pushInfo(pairLbl, tr, Theme::colOkGreen());
                    shown++;
                }
            }
            if (totalMod > 3) {
                char moreBuf[32];
                snprintf(moreBuf, sizeof(moreBuf), "+%d more pair(s)", totalMod - 3);
                pushInfo("Additional", moreBuf, Theme::colOkGreen());
            }
            pushInfo("File Written", "hero.sav (both A->B & B->A)", Theme::colHeader(), UI_ICON_FILES);
            char backupStat[48];
            if (sessionBackedUp && !sessionBackupFolderName.empty()) {
                snprintf(backupStat, sizeof(backupStat), "Protected: %.34s",
                         sessionBackupFolderName.c_str());
            } else {
                snprintf(backupStat, sizeof(backupStat), "Auto-backup 7 files first");
            }
            pushInfo("Backup Status", backupStat,
                     sessionBackedUp ? Theme::colOkGreen() : Theme::colCrimson(),
                     sessionBackedUp ? UI_ICON_OK : UI_ICON_BACKUP);

            drawTopDetailCardFrame(ui, "Confirm Relationships Edit",
                                   "Save Symmetric Levels?",
                                   true,
                                   getRegionCode(summary.detectedRegion),
                                   getSourceTag(activeSrc.type),
                                   false, rows,
                                   "Press [A] to write hero.sav & verify 7/7 SHA-256. "
                                   "Press [B] to go back without writing.");
            snprintf(statusBanner, sizeof(statusBanner), "Confirm %d Relationship Change(s)", totalMod);
            snprintf(bottomHint, sizeof(bottomHint),
                     "[A] Confirm & Save hero.sav\n"
                     "[B] Back to Relationships (No Write)\n"
                     "[START] Exit");
        } else if (state == STATE_EDIT_EQUIPMENT) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            std::vector<UIRow> rows;
            int itemCount = equipClothingTab
                ? getClothingCountForJob(equipJobId)
                : getWeaponCountForJob(equipJobId);
            u8 eqId  = equipClothingTab ? equipSession.stagedEquippedClothing[equipJobId]
                                        : equipSession.stagedEquippedWeapon[equipJobId];
            u8 appId = equipClothingTab ? equipSession.stagedAppearanceClothing[equipJobId]
                                        : equipSession.stagedAppearanceWeapon[equipJobId];
            for (int i = 0; i < itemCount; i++) {
                const EquipmentItemInfo* info = equipClothingTab
                    ? getClothingInfo(equipJobId, i)
                    : getWeaponInfo(equipJobId, i);
                if (!info) continue;
                bool owned = isEquipmentItemOwned(equipSession, equipJobId, equipClothingTab, info->id);
                bool isEq  = (eqId == info->id);
                bool isApp = (appId == info->id);

                UIRow r;
                snprintf(r.label, sizeof(r.label), "[%c] %.34s",
                         owned ? 'x' : ' ', info->name);
                char badge[8];
                snprintf(badge, sizeof(badge), "%s%s",
                         isEq ? "E" : "", isApp ? (isEq ? "/A" : "A") : "");
                if (equipClothingTab) {
                    if (badge[0]) {
                        snprintf(r.value, sizeof(r.value), "[%s] DEF+%u", badge, (unsigned)info->def);
                    } else {
                        snprintf(r.value, sizeof(r.value), "DEF+%u", (unsigned)info->def);
                    }
                } else {
                    if (info->mag > 0u) {
                        if (badge[0]) {
                            snprintf(r.value, sizeof(r.value), "[%s] A+%u M+%u",
                                     badge, (unsigned)info->atk, (unsigned)info->mag);
                        } else {
                            snprintf(r.value, sizeof(r.value), "A+%u M+%u",
                                     (unsigned)info->atk, (unsigned)info->mag);
                        }
                    } else {
                        if (badge[0]) {
                            snprintf(r.value, sizeof(r.value), "[%s] ATK+%u", badge, (unsigned)info->atk);
                        } else {
                            snprintf(r.value, sizeof(r.value), "ATK+%u", (unsigned)info->atk);
                        }
                    }
                }
                r.valueColor = (isEq || isApp) ? Theme::colOkGreen()
                                               : (owned ? Theme::colHeader() : Theme::colTextMuted());
                r.icon = UI_ICON_PARTY;
                rows.push_back(r);
            }

            char titleBuf[64];
            snprintf(titleBuf, sizeof(titleBuf), "%.10s: %s %s%s",
                     equipSession.miiNameUtf8[0] ? equipSession.miiNameUtf8 : "Mii",
                     getJobName(equipJobId),
                     equipClothingTab ? "Outfits" : "Weapons",
                     (equipJobId == equipSession.activeJobId) ? "*" : "");
            drawTopListFrame(ui, titleBuf,
                             getRegionCode(summary.detectedRegion),
                             getSourceTag(activeSrc.type),
                             false, rows, cursorIndex, scrollOffset);

            const char* eqName  = equipClothingTab ? getClothingName(equipJobId, eqId)
                                                   : getWeaponName(equipJobId, eqId);
            const char* appName = equipClothingTab ? getClothingName(equipJobId, appId)
                                                   : getWeaponName(equipJobId, appId);
            int totalMod = countEquipmentChanges(equipSession);
            int ownedCnt = countOwnedEquipmentForJob(equipSession, equipJobId, equipClothingTab);
            snprintf(statusBanner, sizeof(statusBanner),
                     "E:%.13s | A:%.13s (%d/%d)",
                     eqName, appName, ownedCnt, itemCount);
            snprintf(bottomHint, sizeof(bottomHint),
                     "[A] Own  [X] Equip  [Y] Appear  [</>] %s\n"
                     "[L/R] Job  [SEL] Review (%d)  [B] Cancel",
                     equipClothingTab ? "Weapons" : "Outfits", totalMod);
        } else if (state == STATE_CONFIRM_EQUIPMENT) {
            const SaveSourceInfo& activeSrc = sources[selectedSourceIdx];
            std::vector<UIRow> rows;
            auto pushInfo = [&](const char* lbl, const char* val, u32 col, UIIconId ic = UI_ICON_NONE) {
                UIRow r;
                snprintf(r.label, sizeof(r.label), "%.63s", lbl);
                snprintf(r.value, sizeof(r.value), "%.47s", val);
                r.valueColor = col;
                r.icon = ic;
                rows.push_back(r);
            };

            int totalMod = countEquipmentChanges(equipSession);
            char miiVal[48];
            snprintf(miiVal, sizeof(miiVal), "%.20s (%d change%s)",
                     equipSession.miiNameUtf8[0] ? equipSession.miiNameUtf8 : "(Unnamed)",
                     totalMod, (totalMod == 1) ? "" : "s");
            pushInfo("Mii & Changes", miiVal, Theme::colOkGreen(), UI_ICON_PARTY);

            int shown = 0;
            for (int j = 0; j < MIITOPIA_EQUIP_JOB_SLOTS && shown < 3; j++) {
                int jMod = countEquipmentChangesForJob(equipSession, (u8)j);
                if (jMod > 0) {
                    char jobVal[48];
                    bool eqW = (equipSession.stagedEquippedWeapon[j] != equipSession.origEquippedWeapon[j]);
                    bool eqC = (equipSession.stagedEquippedClothing[j] != equipSession.origEquippedClothing[j]);
                    bool apW = (equipSession.stagedAppearanceWeapon[j] != equipSession.origAppearanceWeapon[j]);
                    bool apC = (equipSession.stagedAppearanceClothing[j] != equipSession.origAppearanceClothing[j]);
                    snprintf(jobVal, sizeof(jobVal), "%d chg%s%s%s%s",
                             jMod,
                             eqW ? " EqW" : "", eqC ? " EqC" : "",
                             apW ? " ApW" : "", apC ? " ApC" : "");
                    pushInfo(getJobName((u8)j), jobVal, Theme::colOkGreen());
                    shown++;
                }
            }
            pushInfo("Files Written", "hero.sav + common.sav (catalog OR)", Theme::colHeader(), UI_ICON_FILES);
            char backupStat[48];
            if (sessionBackedUp && !sessionBackupFolderName.empty()) {
                snprintf(backupStat, sizeof(backupStat), "Protected: %.34s",
                         sessionBackupFolderName.c_str());
            } else {
                snprintf(backupStat, sizeof(backupStat), "Auto-backup 7 files first");
            }
            pushInfo("Backup Status", backupStat,
                     sessionBackedUp ? Theme::colOkGreen() : Theme::colCrimson(),
                     sessionBackedUp ? UI_ICON_OK : UI_ICON_BACKUP);

            drawTopDetailCardFrame(ui, "Confirm Equipment Edit",
                                   "Save Gear & Catalog?",
                                   true,
                                   getRegionCode(summary.detectedRegion),
                                   getSourceTag(activeSrc.type),
                                   false, rows,
                                   "Press [A] to write hero.sav + common.sav & verify 7/7 SHA-256. "
                                   "Press [B] to go back without writing.");
            snprintf(statusBanner, sizeof(statusBanner), "Confirm %d Equipment Change(s)", totalMod);
            snprintf(bottomHint, sizeof(bottomHint),
                     "[A] Confirm & Save hero.sav + common.sav\n"
                     "[B] Back to Equipment (No Write)\n"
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
                r.icon = UI_ICON_FILES;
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
        int bBtnCount = buildTouchButtons(state, sources.size() > 1, hasRawAttempt,
                                          pendingTx, bBtns);
        drawBottomFrame(ui, statusBanner, bottomHint, statusToast, bBtns, bBtnCount);
        C3D_FrameEnd(0);
    }

    exitServices(ui);
    return 0;
}
