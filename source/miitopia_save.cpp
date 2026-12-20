// Save offsets, header signatures, job IDs, and the 50-level EXP threshold
// table were learned/adapted from Brionjv/Miitopia-Save-Editor (MIT License).
// See THIRD_PARTY_LICENSES.md for the full license notice.

#include "miitopia_save.h"
#include "miitopia_grub_names.h"

#include <stdio.h>
#include <string.h>

const char* const MIITOPIA_SAVE_FILES[MIITOPIA_FILE_COUNT] = {
    "common.sav",
    "hero.sav",
    "quest.sav",
    "cottage.sav",
    "event_flag",
    "map_flag",
    "stage_flag"
};

const u8 COMMON_MAGIC[8] = {0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
const u8 QUEST_MAGIC[8]  = {0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

// 50-entry cumulative EXP table for levels 1..50 (shared across all 14 jobs).
// Source: Brionjv/Miitopia-Save-Editor (Copyright (c) 2017 Brionjv, MIT).
static const u32 MIITOPIA_LEVEL_EXP[50] = {
    0u,       10u,      50u,      150u,     340u,
    650u,     1140u,    1870u,    2920u,    4390u,
    6390u,    9060u,    12570u,   17120u,   22920u,
    30230u,   39340u,   50580u,   64320u,   80960u,
    100960u,  124820u,  153090u,  186360u,  225300u,
    270610u,  315920u,  361230u,  406540u,  451850u,
    497160u,  545590u,  599690u,  659900u,  726690u,
    800540u,  881950u,  971440u,  1069540u, 1176790u,
    1293750u, 1420990u, 1559090u, 1708640u, 1870250u,
    2044530u, 2232090u, 2448870u, 2698120u, 2983350u
};

RawSaveFolder::RawSaveFolder() {
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        files[i].present = false;
        files[i].size = 0;
    }
}

void utf16leToUtf8(char* outUtf8, size_t maxOutBytes, const u8* inBytes, size_t maxCodeUnits) {
    if (!outUtf8 || maxOutBytes == 0) return;
    outUtf8[0] = '\0';
    if (!inBytes) return;

    size_t pos = 0;
    for (size_t i = 0; i < maxCodeUnits; i++) {
        u16 ch = (u16)inBytes[i * 2] | (u16)((u16)inBytes[i * 2 + 1] << 8);
        if (ch == 0) break;
        if (ch < 0x80u) {
            if (pos + 1 >= maxOutBytes) break;
            outUtf8[pos++] = (char)ch;
        } else if (ch < 0x800u) {
            if (pos + 2 >= maxOutBytes) break;
            outUtf8[pos++] = (char)(0xC0u | (ch >> 6));
            outUtf8[pos++] = (char)(0x80u | (ch & 0x3Fu));
        } else {
            if (pos + 3 >= maxOutBytes) break;
            outUtf8[pos++] = (char)(0xE0u | (ch >> 12));
            outUtf8[pos++] = (char)(0x80u | ((ch >> 6) & 0x3Fu));
            outUtf8[pos++] = (char)(0x80u | (ch & 0x3Fu));
        }
    }
    outUtf8[pos] = '\0';
}

u16 readU16LE(const std::vector<u8>& buf, size_t offset) {
    if (offset + 2 > buf.size()) return 0;
    return (u16)buf[offset] | (u16)((u16)buf[offset + 1] << 8);
}

u32 readU32LE(const std::vector<u8>& buf, size_t offset) {
    if (offset + 4 > buf.size()) return 0;
    return (u32)buf[offset]
         | ((u32)buf[offset + 1] << 8)
         | ((u32)buf[offset + 2] << 16)
         | ((u32)buf[offset + 3] << 24);
}

u32 computeCrc32(const u8* data, size_t len) {
    u32 crc = 0xFFFFFFFFu;
    if (data) {
        for (size_t i = 0; i < len; i++) {
            crc ^= (u32)data[i];
            for (int b = 0; b < 8; b++) {
                u32 mask = (u32)(-(int)(crc & 1u));
                crc = (crc >> 1) ^ (0xEDB88320u & mask);
            }
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

const char* getRegionCode(SaveRegion reg) {
    switch (reg) {
        case REGION_US:       return "US";
        case REGION_EU:       return "EU";
        case REGION_JP:       return "JP";
        case REGION_US_OR_EU: return "US/EU";
        default:              return "UNKNOWN";
    }
}

const char* getSourceTag(SaveSourceType type) {
    switch (type) {
        case SOURCE_CARTRIDGE:   return "CART";
        case SOURCE_SD_DIGITAL:  return "SD";
        case SOURCE_CHECKPOINT:  return "CHK";
        case SOURCE_TEST_FOLDER: return "TEST";
        default:                 return "UNK";
    }
}

const char* getJobName(u8 jobId) {
    static const char* const JOBS[15] = {
        "Warrior",
        "Mage",
        "Cleric",
        "Thief",
        "Pop Star (M)",
        "Pop Star (F)",
        "Vampire",
        "Chef",
        "Tank",
        "Imp",
        "Princess",
        "Flower",
        "Scientist",
        "Cat",
        "Elf"
    };
    if (jobId < 15) return JOBS[jobId];
    if (jobId == 0xFFu) return "Traveler";
    return "Unknown";
}

int jobIdToExpIndex(u8 jobId) {
    if (jobId > 14) return -1;
    // Pop Star (M)=4 and Pop Star (F)=5 share the Pop Star EXP slot (index 4).
    if (jobId <= 4) return (int)jobId;
    return (int)(jobId - 1);
}

u8 expToLevel(u32 exp) {
    u8 level = 1;
    for (int i = 0; i < 50; i++) {
        if (exp >= MIITOPIA_LEVEL_EXP[i]) {
            level = (u8)(i + 1);
        } else {
            break;
        }
    }
    return level;
}

void formatUintWithCommas(u32 val, char* out, size_t outSize) {
    if (!out || outSize == 0) return;
    char digits[32];
    snprintf(digits, sizeof(digits), "%lu", (unsigned long)val);
    size_t len = strlen(digits);
    size_t commas = (len > 0) ? ((len - 1) / 3) : 0;
    size_t total = len + commas;
    if (total + 1 > outSize) {
        snprintf(out, outSize, "%lu", (unsigned long)val);
        return;
    }
    out[total] = '\0';
    size_t outPos = total;
    size_t group = 0;
    for (size_t i = len; i > 0; i--) {
        if (group == 3) {
            out[--outPos] = ',';
            group = 0;
        }
        out[--outPos] = digits[i - 1];
        group++;
    }
}

static void resetSummary(MiitopiaSaveSummary& out) {
    memset(&out, 0, sizeof(out));
    out.valid = false;
    out.regionWriteSupported = false;
    out.detectedRegion = REGION_UNKNOWN;
    for (int i = 0; i < MIITOPIA_PARTY_SLOTS; i++) {
        out.party[i].slotIndex = i;
        out.party[i].jobId = 0xFFu;
        out.party[i].jobName = "Traveler";
    }
}

static bool tryParseHeroLayout(const std::vector<u8>& heroBytes,
                               bool isJp,
                               PartyMiiSummary outParty[MIITOPIA_PARTY_SLOTS],
                               int& outOccupied,
                               int& outNamedCount) {
    const u32 stride  = isJp ? HERO_STRIDE_JP : HERO_STRIDE_WEST;
    const u32 minSize = isJp ? HERO_MIN_SIZE_JP : HERO_MIN_SIZE_WEST;
    if (heroBytes.size() < minSize) return false;

    const u32 jobRel = isJp ? 0xA6u : 0xC6u;
    const u32 expRel = isJp ? 0xB8u : 0xD8u;

    outOccupied = 0;
    outNamedCount = 0;
    bool allEmptyJobsValid = true;

    for (int s = 0; s < MIITOPIA_PARTY_SLOTS; s++) {
        PartyMiiSummary& p = outParty[s];
        memset(&p, 0, sizeof(p));
        p.slotIndex = s;

        u32 slotBase = 0x08u + (u32)s * stride;
        u32 nameOff  = 0x70u + (u32)s * stride;
        u32 jobOff   = jobRel + (u32)s * stride;
        u32 expBase  = expRel + (u32)s * stride;

        if (expBase + 14u * 4u > heroBytes.size()) return false;

        bool nonZeroMii = false;
        for (u32 b = 0; b < 0x60u; b++) {
            if (heroBytes[slotBase + b] != 0) {
                nonZeroMii = true;
                break;
            }
        }
        p.miidataNonZero = nonZeroMii;
        p.cfsdTailBytes[0] = heroBytes[slotBase + 0x5Eu];
        p.cfsdTailBytes[1] = heroBytes[slotBase + 0x5Fu];

        utf16leToUtf8(p.nameUtf8, sizeof(p.nameUtf8), &heroBytes[nameOff], 10);
        if (p.nameUtf8[0] != '\0') {
            outNamedCount++;
        }

        p.jobId = heroBytes[jobOff];
        p.jobName = getJobName(p.jobId);
        p.occupied = (p.nameUtf8[0] != '\0') || nonZeroMii;

        int expIdx = jobIdToExpIndex(p.jobId);
        if (expIdx >= 0) {
            p.activeExp = readU32LE(heroBytes, expBase + (u32)expIdx * 4u);
            p.level = expToLevel(p.activeExp);
        } else {
            p.activeExp = 0;
            p.level = 0;
        }

        if (p.occupied) {
            if (p.jobId > 14 && p.jobId != 0xFFu) {
                return false;
            }
            if (p.jobId != 0xFFu && p.activeExp > MIITOPIA_MAX_EXP) {
                return false;
            }
            outOccupied++;
        } else {
            if (p.jobId != 0x00u && p.jobId != 0xFFu) {
                allEmptyJobsValid = false;
            }
        }
    }

    if (outOccupied == 0 && !allEmptyJobsValid) {
        return false;
    }

    return true;
}

bool validateAndParseSave(const RawSaveFolder& raw,
                          SaveRegion hintRegion,
                          SaveSourceType sourceType,
                          MiitopiaSaveSummary& out) {
    resetSummary(out);

    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        out.fileSizes[i] = raw.files[i].present ? raw.files[i].size : 0;
        if (raw.files[i].present && !raw.files[i].bytes.empty()) {
            size_t copyLen = raw.files[i].bytes.size() < 16 ? raw.files[i].bytes.size() : 16;
            memcpy(out.fileHeaders[i], raw.files[i].bytes.data(), copyLen);
        }
    }

    // Gate 1: Source Title ID / region hint check
    if (sourceType != SOURCE_TEST_FOLDER && hintRegion == REGION_UNKNOWN) {
        snprintf(out.refusalReason, sizeof(out.refusalReason),
                 "Unknown save source or unsupported Title ID.");
        return false;
    }

    // Gate 2: All 7 files must exist, be non-empty, and match loaded size
    std::string missingList;
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        const RawSaveFile& rf = raw.files[i];
        if (!rf.present || rf.size == 0 || rf.bytes.empty() || rf.bytes.size() != rf.size) {
            if (!missingList.empty()) missingList += ", ";
            missingList += MIITOPIA_SAVE_FILES[i];
        }
    }
    if (!missingList.empty()) {
        snprintf(out.refusalReason, sizeof(out.refusalReason),
                 "Missing or empty save file(s): %.150s", missingList.c_str());
        return false;
    }

    // Gate 3: Magic headers, sizes, and integrity checks across all 7 files
    const std::vector<u8>& commonBytes  = raw.files[0].bytes;
    const std::vector<u8>& heroBytes    = raw.files[1].bytes;
    const std::vector<u8>& questBytes   = raw.files[2].bytes;
    const std::vector<u8>& cottageBytes = raw.files[3].bytes;

    if (commonBytes.size() < COMMON_MIN_SIZE || memcmp(commonBytes.data(), COMMON_MAGIC, 8) != 0) {
        snprintf(out.refusalReason, sizeof(out.refusalReason),
                 "Invalid common.sav header or file too small (need >= 0x%X bytes).",
                 (unsigned)COMMON_MIN_SIZE);
        return false;
    }

    if (heroBytes.size() < HERO_MIN_SIZE_JP) {
        snprintf(out.refusalReason, sizeof(out.refusalReason),
                 "hero.sav too small (%lu bytes, need >= 0x%X).",
                 (unsigned long)heroBytes.size(), (unsigned)HERO_MIN_SIZE_JP);
        return false;
    }
    const u32 heroVersion = readU32LE(heroBytes, 0);
    const u32 partyCount  = readU32LE(heroBytes, 4);
    if (heroVersion != HERO_MAGIC_VERSION || partyCount > (u32)MIITOPIA_PARTY_SLOTS) {
        snprintf(out.refusalReason, sizeof(out.refusalReason),
                 "Invalid hero.sav header (ver=0x%lX count=%lu, expected ver=0x%lX count<=%d).",
                 (unsigned long)heroVersion, (unsigned long)partyCount,
                 (unsigned long)HERO_MAGIC_VERSION, MIITOPIA_PARTY_SLOTS);
        return false;
    }

    if (questBytes.size() < 8 || memcmp(questBytes.data(), QUEST_MAGIC, 8) != 0) {
        snprintf(out.refusalReason, sizeof(out.refusalReason),
                 "Invalid quest.sav header or file too small.");
        return false;
    }

    if (cottageBytes.size() < 8) {
        snprintf(out.refusalReason, sizeof(out.refusalReason),
                 "Invalid cottage.sav: file too small.");
        return false;
    }
    const u32 cottageVersion = readU32LE(cottageBytes, 0);
    const u32 villaCount     = readU32LE(cottageBytes, 4);
    if (cottageVersion != COTTAGE_MAGIC_VERSION || villaCount > COTTAGE_MAX_MIIS) {
        snprintf(out.refusalReason, sizeof(out.refusalReason),
                 "Invalid cottage.sav header (ver=0x%lX count=%lu).",
                 (unsigned long)cottageVersion, (unsigned long)villaCount);
        return false;
    }

    for (int f = 4; f <= 6; f++) {
        const std::vector<u8>& fb = raw.files[f].bytes;
        if (fb.size() < 8) {
            snprintf(out.refusalReason, sizeof(out.refusalReason),
                     "Invalid %s: file too small.", MIITOPIA_SAVE_FILES[f]);
            return false;
        }
        const u32 storedCrc  = readU32LE(fb, 0);
        const u32 entryCount = readU32LE(fb, 4);
        if ((u64)entryCount * 4ULL + 8ULL != (u64)fb.size()) {
            snprintf(out.refusalReason, sizeof(out.refusalReason),
                     "Invalid %s length (%lu entries vs %llu bytes).",
                     MIITOPIA_SAVE_FILES[f],
                     (unsigned long)entryCount,
                     (unsigned long long)fb.size());
            return false;
        }
        const u32 calcCrc = computeCrc32(fb.data() + 8, fb.size() - 8);
        if (calcCrc != storedCrc) {
            snprintf(out.refusalReason, sizeof(out.refusalReason),
                     "CRC32 mismatch in %s (stored 0x%08lX != calc 0x%08lX).",
                     MIITOPIA_SAVE_FILES[f],
                     (unsigned long)storedCrc,
                     (unsigned long)calcCrc);
            return false;
        }
    }

    PartyMiiSummary westParty[MIITOPIA_PARTY_SLOTS];
    PartyMiiSummary jpParty[MIITOPIA_PARTY_SLOTS];
    int westOcc = 0, westNamed = 0;
    int jpOcc = 0, jpNamed = 0;

    bool westOk = tryParseHeroLayout(heroBytes, false, westParty, westOcc, westNamed);
    bool jpOk   = tryParseHeroLayout(heroBytes, true,  jpParty,   jpOcc,   jpNamed);

    SaveRegion resolvedRegion = REGION_UNKNOWN;
    const PartyMiiSummary* chosenParty = nullptr;
    int chosenOccupied = 0;

    if (hintRegion == REGION_US || hintRegion == REGION_EU) {
        if (!westOk || (jpOk && jpNamed > westNamed)) {
            snprintf(out.refusalReason, sizeof(out.refusalReason),
                     (jpOk && jpNamed > westNamed)
                         ? "Region mismatch: expected US/EU layout, found JP."
                         : "Region mismatch or invalid hero.sav (expected US/EU layout).");
            return false;
        }
        resolvedRegion = hintRegion;
        chosenParty = westParty;
        chosenOccupied = westOcc;
    } else if (hintRegion == REGION_JP) {
        if (!jpOk || (westOk && westNamed > jpNamed)) {
            if (westOk) {
                snprintf(out.refusalReason, sizeof(out.refusalReason),
                         "Region mismatch: expected JP layout, found US/EU.");
            } else {
                snprintf(out.refusalReason, sizeof(out.refusalReason),
                         "Invalid hero.sav for JP region.");
            }
            return false;
        }
        resolvedRegion = REGION_JP;
        chosenParty = jpParty;
        chosenOccupied = jpOcc;
    } else {
        // SOURCE_TEST_FOLDER with REGION_UNKNOWN
        if (westOk && !jpOk) {
            resolvedRegion = REGION_US_OR_EU;
            chosenParty = westParty;
            chosenOccupied = westOcc;
        } else if (jpOk && !westOk) {
            resolvedRegion = REGION_JP;
            chosenParty = jpParty;
            chosenOccupied = jpOcc;
        } else if (westOk && jpOk) {
            if (westNamed > jpNamed) {
                resolvedRegion = REGION_US_OR_EU;
                chosenParty = westParty;
                chosenOccupied = westOcc;
            } else if (jpNamed > westNamed) {
                resolvedRegion = REGION_JP;
                chosenParty = jpParty;
                chosenOccupied = jpOcc;
            } else {
                snprintf(out.refusalReason, sizeof(out.refusalReason),
                         "Ambiguous region in test_save folder: cannot distinguish US/EU from JP.");
                return false;
            }
        } else {
            snprintf(out.refusalReason, sizeof(out.refusalReason),
                     "Could not validate hero.sav as US/EU or JP layout.");
            return false;
        }
    }

    // Gate 4: Populate validated resources & read-only notices
    out.valid = true;
    out.detectedRegion = resolvedRegion;
    out.declaredPartyCount = partyCount;
    out.declaredVillaCount = villaCount;
    out.occupiedPartyCount = chosenOccupied;
    for (int i = 0; i < MIITOPIA_PARTY_SLOTS; i++) {
        out.party[i] = chosenParty[i];
    }

    out.gold        = readU32LE(commonBytes, COMMON_OFF_GOLD);
    out.hpBananas   = readU16LE(commonBytes, COMMON_OFF_BANANAS);
    out.mpCandies   = readU16LE(commonBytes, COMMON_OFF_CANDIES);
    out.gameTickets = readU16LE(commonBytes, COMMON_OFF_TICKETS);

    out.goldAboveGameCap    = (out.gold > MAX_GOLD);
    out.ticketsAboveGameCap = (out.gameTickets > MAX_GAME_TICKETS);
    out.bananasAboveGameCap = (out.hpBananas > MAX_HP_BANANAS);
    out.candiesAboveGameCap = (out.mpCandies > MAX_MP_CANDIES);

    static const u16 kSprinkleCaps[MIITOPIA_SPRINKLE_COUNT] = {
        MAX_SPRINKLE_HP,
        MAX_SPRINKLE_MP,
        MAX_SPRINKLE_LIFE,
        MAX_SPRINKLE_SHIELD,
        MAX_SPRINKLE_HYPER
    };
    for (int i = 0; i < MIITOPIA_SPRINKLE_COUNT; i++) {
        u16 val = readU16LE(commonBytes, COMMON_OFF_SPRINKLES_START + (size_t)i * 2u);
        out.sprinkles[i] = val;
        out.sprinkleAboveGameCap[i] = (val > kSprinkleCaps[i]);
    }
    out.sprinkleUnlockByte = commonBytes[COMMON_OFF_SPRINKLE_UNLOCK];

    out.ownedGrubTypes = 0;
    out.anyGrubAboveGameCap = false;
    for (int i = 0; i < MIITOPIA_GRUB_COUNT; i++) {
        u8 qty = commonBytes[COMMON_OFF_GRUB_START + (size_t)i];
        out.grub[i] = qty;
        if (qty > 0u) out.ownedGrubTypes++;
        if (qty > MAX_GRUB_QTY) out.anyGrubAboveGameCap = true;
    }

    if (resolvedRegion == REGION_JP) {
        out.regionWriteSupported = false;
        snprintf(out.readOnlyNotice, sizeof(out.readOnlyNotice),
                 "JP save detected: read-only until JP layout is verified.");
    } else {
        out.regionWriteSupported = true;
        snprintf(out.readOnlyNotice, sizeof(out.readOnlyNotice),
                 "US/EU save validated (v1.0.0 safe resource editing).");
    }

    return true;
}

static void appendHexSlice(std::string& dst, const u8* data, size_t totalSize, size_t offset, size_t len) {
    char buf[8];
    for (size_t i = 0; i < len; i++) {
        if (offset + i >= totalSize) break;
        if (i > 0) dst += ' ';
        snprintf(buf, sizeof(buf), "%02X", (unsigned)data[offset + i]);
        dst += buf;
    }
}

std::string formatInspectReport(const SaveSourceInfo& src,
                                const RawSaveFolder& raw,
                                const MiitopiaSaveSummary& summary) {
    std::string out;
    out.reserve(4096);
    char line[512];

    out += "=== Miitopia 3DS Save Editor v1.0.0 - Inspect Log ===\n";
    snprintf(line, sizeof(line), "Source: %s (%s)\n", src.displayLabel, src.subLabel);
    out += line;
    snprintf(line, sizeof(line), "Source Tag: %s | Hint Region: %s | Title ID: 00040000%08lX\n",
             getSourceTag(src.type), getRegionCode(src.hintRegion), (unsigned long)src.titleLowId);
    out += line;
    if (src.sdDirPath[0] != '\0') {
        snprintf(line, sizeof(line), "SD Path: %s\n", src.sdDirPath);
        out += line;
    }

    snprintf(line, sizeof(line), "Validation: %s | Detected Region: %s | WriteSupported(v1): %s\n",
             summary.valid ? "VALID" : "REFUSED",
             getRegionCode(summary.detectedRegion),
             summary.regionWriteSupported ? "YES" : "NO");
    out += line;

    if (!summary.valid) {
        snprintf(line, sizeof(line), "Refusal Reason: %s\n", summary.refusalReason);
        out += line;
    } else {
        snprintf(line, sizeof(line), "Notice: %s\n", summary.readOnlyNotice);
        out += line;
        snprintf(line, sizeof(line),
                 "Declared Party Count: %lu | Declared Villa Count: %lu | Flag CRC32: OK\n",
                 (unsigned long)summary.declaredPartyCount,
                 (unsigned long)summary.declaredVillaCount);
        out += line;
    }

    out += "\n--- 7-File Inventory ---\n";
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        const RawSaveFile& rf = raw.files[i];
        if (!rf.present) {
            snprintf(line, sizeof(line), "  %-12s : MISSING\n", MIITOPIA_SAVE_FILES[i]);
            out += line;
        } else {
            snprintf(line, sizeof(line), "  %-12s : %8llu bytes (0x%06llX) | hdr16: ",
                     MIITOPIA_SAVE_FILES[i],
                     (unsigned long long)rf.size,
                     (unsigned long long)rf.size);
            out += line;
            appendHexSlice(out, rf.bytes.data(), rf.bytes.size(), 0, 16);
            out += "\n";
        }
    }

    if (summary.valid) {
        char goldStr[32];
        formatUintWithCommas(summary.gold, goldStr, sizeof(goldStr));
        out += "\n--- Resources (common.sav) ---\n";
        snprintf(line, sizeof(line), "  Gold (0x0024)        : %s G%s\n",
                 goldStr, summary.goldAboveGameCap ? " [>999,999 cap]" : "");
        out += line;
        snprintf(line, sizeof(line), "  Game Tickets (0x083A): %u%s\n",
                 (unsigned)summary.gameTickets, summary.ticketsAboveGameCap ? " [>999 cap]" : "");
        out += line;
        snprintf(line, sizeof(line), "  HP Bananas (0x0028)  : %u%s\n",
                 (unsigned)summary.hpBananas, summary.bananasAboveGameCap ? " [>999 cap]" : "");
        out += line;
        snprintf(line, sizeof(line), "  MP Candies (0x002A)  : %u%s\n",
                 (unsigned)summary.mpCandies, summary.candiesAboveGameCap ? " [>999 cap]" : "");
        out += line;

        out += "\n--- Sprinkles (common.sav 0x00F4..0x00FD, unlock 0x0100) ---\n";
        for (int i = 0; i < MIITOPIA_SPRINKLE_COUNT; i++) {
            const SprinkleMeta& sm = getSprinkleMeta(i);
            snprintf(line, sizeof(line), "  %-16s (0x%04X)    : %u%s\n",
                     sm.name,
                     (unsigned)sm.offset,
                     (unsigned)summary.sprinkles[i],
                     summary.sprinkleAboveGameCap[i] ? " [>normal cap]" : "");
            out += line;
        }
        snprintf(line, sizeof(line), "  Unlock Byte (0x0100)         : 0x%02X (%u) [read-only]\n",
                 (unsigned)summary.sprinkleUnlockByte,
                 (unsigned)summary.sprinkleUnlockByte);
        out += line;

        out += "\n--- Grub Inventory (common.sav 0x002C..0x00EF, non-zero slots) ---\n";
        snprintf(line, sizeof(line), "  Owned Types: %d / %d%s\n",
                 summary.ownedGrubTypes,
                 MIITOPIA_GRUB_COUNT,
                 summary.anyGrubAboveGameCap ? " [some >99 cap]" : "");
        out += line;
        for (int i = 0; i < MIITOPIA_GRUB_COUNT; i++) {
            if (summary.grub[i] > 0u) {
                snprintf(line, sizeof(line), "  [%3d] 0x%04X %-24s : %u%s\n",
                         i,
                         (unsigned)(COMMON_OFF_GRUB_START + (u32)i),
                         getGrubName(i),
                         (unsigned)summary.grub[i],
                         summary.grub[i] > MAX_GRUB_QTY ? " [>99 cap]" : "");
                out += line;
            }
        }
        if (raw.files[0].present && raw.files[0].bytes.size() >= COMMON_OFF_GRUB_CATALOG + (size_t)MIITOPIA_GRUB_CATALOG_BYTES) {
            out += "  Catalog Bitmask (0x0218..0x0231, read-only): ";
            appendHexSlice(out, raw.files[0].bytes.data(), raw.files[0].bytes.size(),
                           COMMON_OFF_GRUB_CATALOG, (size_t)MIITOPIA_GRUB_CATALOG_BYTES);
            out += "\n";
        }

        out += "\n--- Party Summary (hero.sav, 10 slots, read-only) ---\n";
        snprintf(line, sizeof(line), "  Declared count: %lu | Occupied slots: %d / %d\n",
                 (unsigned long)summary.declaredPartyCount,
                 summary.occupiedPartyCount, MIITOPIA_PARTY_SLOTS);
        out += line;

        int firstEmpty = -1;
        for (int s = 0; s < MIITOPIA_PARTY_SLOTS; s++) {
            const PartyMiiSummary& p = summary.party[s];
            if (!p.occupied && firstEmpty < 0) firstEmpty = s;
            snprintf(line, sizeof(line),
                     "  Slot %2d: %-7s | miiNZ=%d | Name=\"%s\" | Job=%u (%s) | EXP=%lu | Lv.%u | tail=%02X %02X\n",
                     s + 1,
                     p.occupied ? "USED" : "EMPTY",
                     p.miidataNonZero ? 1 : 0,
                     p.nameUtf8[0] ? p.nameUtf8 : "(none)",
                     (unsigned)p.jobId,
                     p.jobName,
                     (unsigned long)p.activeExp,
                     (unsigned)p.level,
                     (unsigned)p.cfsdTailBytes[0],
                     (unsigned)p.cfsdTailBytes[1]);
            out += line;
        }

        const RawSaveFile& heroFile = raw.files[1];
        if (heroFile.present && !heroFile.bytes.empty()) {
            const bool isJp = (summary.detectedRegion == REGION_JP);
            const u32 stride = isJp ? HERO_STRIDE_JP : HERO_STRIDE_WEST;

            out += "\n--- hero.sav Diagnostic Hex (Slot 1 & First Empty Slot) ---\n";
            int sampleSlots[2] = {0, firstEmpty};
            for (int k = 0; k < 2; k++) {
                int s = sampleSlots[k];
                if (s < 0 || (k == 1 && s == 0)) continue;
                u32 slotBase = 0x08u + (u32)s * stride;
                snprintf(line, sizeof(line), "  Slot %d (slotBase=0x%04X):\n", s + 1, (unsigned)slotBase);
                out += line;

                out += "    +0x5E..+0x5F (file +0x66..+0x67): ";
                appendHexSlice(out, heroFile.bytes.data(), heroFile.bytes.size(), slotBase + 0x5Eu, 2);
                out += "\n";

                out += "    +0x68..+0x7D (file +0x70..+0x85): ";
                appendHexSlice(out, heroFile.bytes.data(), heroFile.bytes.size(), slotBase + 0x68u, 0x16u);
                out += "\n";
            }
        }
    }

    return out;
}

static const ResourceMeta RESOURCE_TABLE[4] = {
    {RES_GOLD,         "Gold",         " G", COMMON_OFF_GOLD,    4u, MAX_GOLD,         100u, 1000u, 10000u},
    {RES_GAME_TICKETS, "Game Tickets", "",   COMMON_OFF_TICKETS, 2u, MAX_GAME_TICKETS,   1u,   10u,   100u},
    {RES_HP_BANANAS,   "HP Bananas",   "",   COMMON_OFF_BANANAS, 2u, MAX_HP_BANANAS,     1u,   10u,   100u},
    {RES_MP_CANDIES,   "MP Candies",   "",   COMMON_OFF_CANDIES, 2u, MAX_MP_CANDIES,     1u,   10u,   100u}
};

const ResourceMeta& getResourceMeta(ResourceField field) {
    int idx = (int)field;
    if (idx < 0 || idx >= 4) idx = 0;
    return RESOURCE_TABLE[idx];
}

ResourceEditSession initResourceEditSession(ResourceField field, const MiitopiaSaveSummary& summary) {
    const ResourceMeta& meta = getResourceMeta(field);
    u32 val = 0;
    switch (meta.field) {
        case RES_GOLD:         val = summary.gold; break;
        case RES_GAME_TICKETS: val = (u32)summary.gameTickets; break;
        case RES_HP_BANANAS:   val = (u32)summary.hpBananas; break;
        case RES_MP_CANDIES:   val = (u32)summary.mpCandies; break;
    }

    ResourceEditSession edit;
    edit.field = meta.field;
    edit.originalValue = val;
    edit.stagedValue = val;
    edit.originalAboveCap = (val > meta.maxValue);
    edit.modified = false;
    return edit;
}

void stepResourceEdit(ResourceEditSession& edit, int64_t delta) {
    const ResourceMeta& meta = getResourceMeta(edit.field);
    int64_t candidate = (int64_t)edit.stagedValue + delta;
    if (candidate < 0) candidate = 0;
    if (candidate > (int64_t)meta.maxValue) candidate = (int64_t)meta.maxValue;
    edit.stagedValue = (u32)candidate;
    edit.modified = (edit.stagedValue != edit.originalValue);
}

void setResourceEditMax(ResourceEditSession& edit) {
    const ResourceMeta& meta = getResourceMeta(edit.field);
    edit.stagedValue = meta.maxValue;
    edit.modified = (edit.stagedValue != edit.originalValue);
}

void revertResourceEdit(ResourceEditSession& edit) {
    edit.stagedValue = edit.originalValue;
    edit.modified = false;
}

bool canConfirmResourceEdit(const ResourceEditSession& edit) {
    const ResourceMeta& meta = getResourceMeta(edit.field);
    return edit.modified &&
           (edit.stagedValue != edit.originalValue) &&
           (edit.stagedValue <= meta.maxValue);
}

void formatResourceValue(ResourceField field, u32 value, char* out, size_t outSize) {
    if (!out || outSize == 0) return;
    const ResourceMeta& meta = getResourceMeta(field);
    char numBuf[32];
    formatUintWithCommas(value, numBuf, sizeof(numBuf));
    snprintf(out, outSize, "%s%s", numBuf, meta.unitSuffix);
}

bool applyResourceEditToRaw(const RawSaveFolder& srcRaw,
                            ResourceField field,
                            u32 newValue,
                            RawSaveFolder& outNewRaw,
                            std::string& outError) {
    outError.clear();
    const ResourceMeta& meta = getResourceMeta(field);
    if (newValue > meta.maxValue) {
        outError = "Value exceeds verified game maximum.";
        return false;
    }

    const RawSaveFile& common = srcRaw.files[0];
    if (!common.present || common.bytes.size() < COMMON_MIN_SIZE ||
        meta.offset + meta.byteWidth > common.bytes.size()) {
        outError = "common.sav is missing or too small for resource edit.";
        return false;
    }

    outNewRaw = srcRaw;
    std::vector<u8>& dst = outNewRaw.files[0].bytes;
    if (meta.byteWidth == 4u) {
        dst[meta.offset + 0] = (u8)(newValue & 0xFFu);
        dst[meta.offset + 1] = (u8)((newValue >> 8) & 0xFFu);
        dst[meta.offset + 2] = (u8)((newValue >> 16) & 0xFFu);
        dst[meta.offset + 3] = (u8)((newValue >> 24) & 0xFFu);
    } else if (meta.byteWidth == 2u) {
        dst[meta.offset + 0] = (u8)(newValue & 0xFFu);
        dst[meta.offset + 1] = (u8)((newValue >> 8) & 0xFFu);
    } else {
        outError = "Unsupported resource byte width.";
        return false;
    }
    return true;
}

// --- Milestone 5: Batch Staged Sprinkles & Grub Editors (common.sav only) ---

// Order matches RewardHelp.csv (20, 10, 1, 5, 5) and battle.msbt
// (GodPowerHealHP, GodPowerHealMP, GodPowerRevive, GodPowerExcite, GodPowerShield).
static const SprinkleMeta SPRINKLE_TABLE[MIITOPIA_SPRINKLE_COUNT] = {
    {0, "HP Sprinkles",     COMMON_OFF_SPRINKLES_START + 0u, MAX_SPRINKLE_HP,     1u, 10u, 100u},
    {1, "MP Sprinkles",     COMMON_OFF_SPRINKLES_START + 2u, MAX_SPRINKLE_MP,     1u, 10u,  50u},
    {2, "Life Sprinkles",   COMMON_OFF_SPRINKLES_START + 4u, MAX_SPRINKLE_LIFE,   1u,  1u,   1u},
    {3, "Hyper Sprinkles",  COMMON_OFF_SPRINKLES_START + 6u, MAX_SPRINKLE_HYPER,  1u,  1u,   5u},
    {4, "Shield Sprinkles", COMMON_OFF_SPRINKLES_START + 8u, MAX_SPRINKLE_SHIELD, 1u,  1u,   5u}
};

const SprinkleMeta& getSprinkleMeta(int index) {
    if (index < 0 || index >= MIITOPIA_SPRINKLE_COUNT) index = 0;
    return SPRINKLE_TABLE[index];
}

SprinkleEditSession initSprinkleEditSession(const MiitopiaSaveSummary& summary) {
    SprinkleEditSession edit;
    memset(&edit, 0, sizeof(edit));
    edit.unlockByteReadOnly = summary.sprinkleUnlockByte;
    for (int i = 0; i < MIITOPIA_SPRINKLE_COUNT; i++) {
        const SprinkleMeta& meta = getSprinkleMeta(i);
        edit.originalValues[i] = summary.sprinkles[i];
        edit.stagedValues[i] = summary.sprinkles[i];
        edit.originalAboveCap[i] = (summary.sprinkles[i] > meta.maxValue);
        edit.modified[i] = false;
    }
    return edit;
}

void stepSprinkleEdit(SprinkleEditSession& edit, int index, int delta) {
    if (index < 0 || index >= MIITOPIA_SPRINKLE_COUNT) return;
    const SprinkleMeta& meta = getSprinkleMeta(index);
    int candidate = (int)edit.stagedValues[index] + delta;
    if (candidate < 0) candidate = 0;
    if (candidate > (int)meta.maxValue) candidate = (int)meta.maxValue;
    edit.stagedValues[index] = (u16)candidate;
    edit.modified[index] = (edit.stagedValues[index] != edit.originalValues[index]);
}

void setSprinkleEditMax(SprinkleEditSession& edit, int index) {
    if (index < 0 || index >= MIITOPIA_SPRINKLE_COUNT) return;
    const SprinkleMeta& meta = getSprinkleMeta(index);
    edit.stagedValues[index] = meta.maxValue;
    edit.modified[index] = (edit.stagedValues[index] != edit.originalValues[index]);
}

void revertSprinkleEdit(SprinkleEditSession& edit, int index) {
    if (index < 0 || index >= MIITOPIA_SPRINKLE_COUNT) return;
    edit.stagedValues[index] = edit.originalValues[index];
    edit.modified[index] = false;
}

void revertAllSprinkleEdits(SprinkleEditSession& edit) {
    for (int i = 0; i < MIITOPIA_SPRINKLE_COUNT; i++) {
        revertSprinkleEdit(edit, i);
    }
}

int countModifiedSprinkles(const SprinkleEditSession& edit) {
    int count = 0;
    for (int i = 0; i < MIITOPIA_SPRINKLE_COUNT; i++) {
        if (edit.modified[i] && edit.stagedValues[i] != edit.originalValues[i]) {
            count++;
        }
    }
    return count;
}

bool canConfirmSprinkleEdit(const SprinkleEditSession& edit) {
    int modCount = 0;
    for (int i = 0; i < MIITOPIA_SPRINKLE_COUNT; i++) {
        if (edit.modified[i] && edit.stagedValues[i] != edit.originalValues[i]) {
            const SprinkleMeta& meta = getSprinkleMeta(i);
            if (edit.stagedValues[i] > meta.maxValue) return false;
            modCount++;
        }
    }
    return modCount > 0;
}

bool applySprinkleBatchToRaw(const RawSaveFolder& srcRaw,
                             const SprinkleEditSession& edit,
                             RawSaveFolder& outNewRaw,
                             std::string& outError) {
    outError.clear();
    if (countModifiedSprinkles(edit) == 0) {
        outError = "No sprinkle changes to apply.";
        return false;
    }

    const RawSaveFile& common = srcRaw.files[0];
    if (!common.present || common.bytes.size() < COMMON_MIN_SIZE) {
        outError = "common.sav is missing or too small for sprinkle edit.";
        return false;
    }

    for (int i = 0; i < MIITOPIA_SPRINKLE_COUNT; i++) {
        if (edit.modified[i] && edit.stagedValues[i] != edit.originalValues[i]) {
            const SprinkleMeta& meta = getSprinkleMeta(i);
            if (edit.stagedValues[i] > meta.maxValue) {
                outError = "Staged sprinkle value exceeds verified normal cap.";
                return false;
            }
        }
    }

    outNewRaw = srcRaw;
    std::vector<u8>& dst = outNewRaw.files[0].bytes;
    for (int i = 0; i < MIITOPIA_SPRINKLE_COUNT; i++) {
        if (edit.modified[i] && edit.stagedValues[i] != edit.originalValues[i]) {
            const SprinkleMeta& meta = getSprinkleMeta(i);
            u16 val = edit.stagedValues[i];
            dst[meta.offset + 0] = (u8)(val & 0xFFu);
            dst[meta.offset + 1] = (u8)((val >> 8) & 0xFFu);
        }
    }
    return true;
}

const char* getGrubFilterLabel(GrubFilterMode mode) {
    switch (mode) {
        case GRUB_FILTER_ALL:      return "All (196)";
        case GRUB_FILTER_OWNED:    return "Owned (>0)";
        case GRUB_FILTER_MODIFIED: return "Modified";
        default:                   return "All (196)";
    }
}

GrubEditSession initGrubEditSession(const MiitopiaSaveSummary& summary) {
    GrubEditSession edit;
    memset(&edit, 0, sizeof(edit));
    for (int i = 0; i < MIITOPIA_GRUB_COUNT; i++) {
        edit.originalValues[i] = summary.grub[i];
        edit.stagedValues[i] = summary.grub[i];
        edit.originalAboveCap[i] = (summary.grub[i] > MAX_GRUB_QTY);
        edit.modified[i] = false;
    }
    return edit;
}

void stepGrubEdit(GrubEditSession& edit, int slotIndex, int delta) {
    if (slotIndex < 0 || slotIndex >= MIITOPIA_GRUB_COUNT) return;
    int candidate = (int)edit.stagedValues[slotIndex] + delta;
    if (candidate < 0) candidate = 0;
    if (candidate > (int)MAX_GRUB_QTY) candidate = (int)MAX_GRUB_QTY;
    edit.stagedValues[slotIndex] = (u8)candidate;
    edit.modified[slotIndex] = (edit.stagedValues[slotIndex] != edit.originalValues[slotIndex]);
}

void setGrubEditMax(GrubEditSession& edit, int slotIndex) {
    if (slotIndex < 0 || slotIndex >= MIITOPIA_GRUB_COUNT) return;
    edit.stagedValues[slotIndex] = MAX_GRUB_QTY;
    edit.modified[slotIndex] = (edit.stagedValues[slotIndex] != edit.originalValues[slotIndex]);
}

void revertGrubEdit(GrubEditSession& edit, int slotIndex) {
    if (slotIndex < 0 || slotIndex >= MIITOPIA_GRUB_COUNT) return;
    edit.stagedValues[slotIndex] = edit.originalValues[slotIndex];
    edit.modified[slotIndex] = false;
}

void revertAllGrubEdits(GrubEditSession& edit) {
    for (int i = 0; i < MIITOPIA_GRUB_COUNT; i++) {
        revertGrubEdit(edit, i);
    }
}

int countModifiedGrub(const GrubEditSession& edit) {
    int count = 0;
    for (int i = 0; i < MIITOPIA_GRUB_COUNT; i++) {
        if (edit.modified[i] && edit.stagedValues[i] != edit.originalValues[i]) {
            count++;
        }
    }
    return count;
}

bool canConfirmGrubEdit(const GrubEditSession& edit) {
    int modCount = 0;
    for (int i = 0; i < MIITOPIA_GRUB_COUNT; i++) {
        if (edit.modified[i] && edit.stagedValues[i] != edit.originalValues[i]) {
            if (edit.stagedValues[i] > MAX_GRUB_QTY) return false;
            modCount++;
        }
    }
    return modCount > 0;
}

void buildFilteredGrubIndices(const GrubEditSession& edit,
                              GrubFilterMode mode,
                              std::vector<int>& outIndices) {
    outIndices.clear();
    outIndices.reserve(MIITOPIA_GRUB_COUNT);
    for (int i = 0; i < MIITOPIA_GRUB_COUNT; i++) {
        bool include = false;
        if (mode == GRUB_FILTER_ALL) {
            include = true;
        } else if (mode == GRUB_FILTER_OWNED) {
            include = (edit.stagedValues[i] > 0u || edit.originalValues[i] > 0u);
        } else if (mode == GRUB_FILTER_MODIFIED) {
            include = (edit.modified[i] && edit.stagedValues[i] != edit.originalValues[i]);
        }
        if (include) outIndices.push_back(i);
    }
}

bool applyGrubBatchToRaw(const RawSaveFolder& srcRaw,
                         const GrubEditSession& edit,
                         RawSaveFolder& outNewRaw,
                         std::string& outError) {
    outError.clear();
    if (countModifiedGrub(edit) == 0) {
        outError = "No grub changes to apply.";
        return false;
    }

    const RawSaveFile& common = srcRaw.files[0];
    if (!common.present || common.bytes.size() < COMMON_MIN_SIZE) {
        outError = "common.sav is missing or too small for grub edit.";
        return false;
    }

    for (int i = 0; i < MIITOPIA_GRUB_COUNT; i++) {
        if (edit.modified[i] && edit.stagedValues[i] != edit.originalValues[i]) {
            if (edit.stagedValues[i] > MAX_GRUB_QTY) {
                outError = "Staged grub value exceeds verified 99 cap.";
                return false;
            }
        }
    }

    outNewRaw = srcRaw;
    std::vector<u8>& dst = outNewRaw.files[0].bytes;
    for (int i = 0; i < MIITOPIA_GRUB_COUNT; i++) {
        if (edit.modified[i] && edit.stagedValues[i] != edit.originalValues[i]) {
            dst[COMMON_OFF_GRUB_START + (size_t)i] = edit.stagedValues[i];
        }
    }
    return true;
}
