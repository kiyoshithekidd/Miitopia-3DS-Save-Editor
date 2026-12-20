#include "backup_manager.h"
#include "equipment_catalog.h"
#include "miitopia_grub_names.h"
#include "miitopia_save.h"
#include "save_backend.h"
#include "sha256.h"
#include "ui_shell.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

static void writeU16LE(std::vector<u8>& buf, size_t off, u16 v) {
    buf[off]     = (u8)(v & 0xFFu);
    buf[off + 1] = (u8)((v >> 8) & 0xFFu);
}

static void writeU32LE(std::vector<u8>& buf, size_t off, u32 v) {
    buf[off]     = (u8)(v & 0xFFu);
    buf[off + 1] = (u8)((v >> 8) & 0xFFu);
    buf[off + 2] = (u8)((v >> 16) & 0xFFu);
    buf[off + 3] = (u8)((v >> 24) & 0xFFu);
}

static void writeAsciiAsUtf16LE(std::vector<u8>& buf, size_t off, const char* s, size_t maxChars) {
    for (size_t i = 0; i < maxChars; i++) {
        buf[off + i * 2] = 0;
        buf[off + i * 2 + 1] = 0;
    }
    for (size_t i = 0; i < maxChars && s[i] != '\0'; i++) {
        buf[off + i * 2] = (u8)s[i];
        buf[off + i * 2 + 1] = 0;
    }
}

static RawSaveFolder makeSyntheticSave(bool isJp, size_t heroSizeOverride = 0, u32 declaredPartyCount = 6u) {
    RawSaveFolder raw;
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        raw.files[i].present = true;
    }

    // 0: common.sav
    std::vector<u8> common(0x2E68u, 0);
    memcpy(common.data(), COMMON_MAGIC, 8);
    writeU32LE(common, COMMON_OFF_GOLD, 123456u);
    writeU16LE(common, COMMON_OFF_BANANAS, 42u);
    writeU16LE(common, COMMON_OFF_CANDIES, 17u);
    writeU16LE(common, COMMON_OFF_TICKETS, 88u);
    raw.files[0].bytes = common;
    raw.files[0].size  = common.size();

    // 1: hero.sav
    const u32 stride = isJp ? HERO_STRIDE_JP : HERO_STRIDE_WEST;
    const size_t heroDefault = isJp ? HERO_MIN_SIZE_JP : (HERO_MIN_SIZE_WEST + 8u);
    const size_t heroSz      = (heroSizeOverride > 0) ? heroSizeOverride : heroDefault;
    std::vector<u8> hero(heroSz, 0);
    writeU32LE(hero, 0, HERO_MAGIC_VERSION);
    writeU32LE(hero, 4, declaredPartyCount);

    auto setMii = [&](int slot, const char* name, const char* warCry, u8 jobId, u32 exp) {
        u32 slotBase = 0x08u + (u32)slot * stride;
        hero[slotBase + 0] = 0x03; // non-zero CFSD header byte
        hero[slotBase + 0x5Eu] = 0xAB;
        hero[slotBase + 0x5Fu] = 0xCD;
        writeAsciiAsUtf16LE(hero, 0x70u + (u32)slot * stride, name, 10);

        u32 warOff = (isJp ? 0x8Cu : 0x86u) + (u32)slot * stride;
        writeAsciiAsUtf16LE(hero, warOff, warCry, isJp ? 10 : 26);

        u32 jobOff = (isJp ? 0xA6u : 0xC6u) + (u32)slot * stride;
        hero[jobOff] = jobId;

        int expIdx = jobIdToExpIndex(jobId);
        if (expIdx >= 0) {
            u32 expBase = (isJp ? 0xB8u : 0xD8u) + (u32)slot * stride;
            writeU32LE(hero, expBase + (u32)expIdx * 4u, exp);
        }
    };

    if (declaredPartyCount >= 1u) setMii(0, "Kiyoshi",   "Let us go!", 0,    0u);       // Warrior Lv.1
    if (declaredPartyCount >= 2u) setMii(1, "Aria",      "Fire!",      4,    9u);       // Pop Star (M) Lv.1
    if (declaredPartyCount >= 3u) setMii(2, "Melody",    "Encore!",    5,    10u);      // Pop Star (F) Lv.2
    if (declaredPartyCount >= 4u) setMii(3, "Vlad",      "Bite!",      6,    340u);     // Vampire Lv.5
    if (declaredPartyCount >= 5u) setMii(4, "Sylph",     "Arrow!",     14,   2983350u); // Elf Lv.50
    if (declaredPartyCount >= 6u) setMii(5, "Wanderer",  "Hi!",        0xFF, 0u);       // Traveler

    raw.files[1].bytes = hero;
    raw.files[1].size  = hero.size();

    // 2: quest.sav
    std::vector<u8> quest(0x4E20u, 0);
    memcpy(quest.data(), QUEST_MAGIC, 8);
    raw.files[2].bytes = quest;
    raw.files[2].size  = quest.size();

    // 3: cottage.sav (version=3, villaCount=0)
    std::vector<u8> cottage(256u, 0);
    writeU32LE(cottage, 0, COTTAGE_MAGIC_VERSION);
    writeU32LE(cottage, 4, 0u);
    raw.files[3].bytes = cottage;
    raw.files[3].size  = cottage.size();

    // 4..6: event_flag, map_flag, stage_flag (u32 crc32, u32 count, count*4 payload)
    for (int i = 4; i < MIITOPIA_FILE_COUNT; i++) {
        const u32 entryCount = 62u;
        std::vector<u8> flagBuf(8u + entryCount * 4u, 0);
        for (size_t b = 8; b < flagBuf.size(); b++) {
            flagBuf[b] = (u8)((i * 31u + b) & 0xFFu);
        }
        writeU32LE(flagBuf, 0, computeCrc32(flagBuf.data() + 8, flagBuf.size() - 8));
        writeU32LE(flagBuf, 4, entryCount);
        raw.files[i].bytes = flagBuf;
        raw.files[i].size  = flagBuf.size();
    }

    return raw;
}

static void mkdirRecursive(const std::string& path) {
    std::string cur;
    for (size_t i = 0; i < path.size(); i++) {
        cur += path[i];
        if (path[i] == '/' && cur.size() > 1) {
            mkdir(cur.c_str(), 0777);
        }
    }
    mkdir(path.c_str(), 0777);
}

static void rmRf(const std::string& path) {
    std::string cmd = "rm -rf \"" + path + "\"";
    int rc = system(cmd.c_str());
    (void)rc;
}

static void writeFileBytes(const std::string& path, const std::vector<u8>& data) {
    FILE* f = fopen(path.c_str(), "wb");
    assert(f != nullptr);
    if (!data.empty()) {
        size_t w = fwrite(data.data(), 1, data.size(), f);
        assert(w == data.size());
    }
    fclose(f);
}

static void writeSaveFolderToDisk(const std::string& dir, const RawSaveFolder& raw) {
    mkdirRecursive(dir);
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        if (raw.files[i].present) {
            writeFileBytes(dir + "/" + MIITOPIA_SAVE_FILES[i], raw.files[i].bytes);
        }
    }
}

static void testValidWestSaveAndParty() {
    RawSaveFolder raw = makeSyntheticSave(false);
    MiitopiaSaveSummary sum;
    bool ok = validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum);
    assert(ok);
    assert(sum.valid);
    assert(sum.detectedRegion == REGION_US);
    assert(sum.regionWriteSupported == true);
    assert(sum.gold == 123456u);
    assert(sum.hpBananas == 42u);
    assert(sum.mpCandies == 17u);
    assert(sum.gameTickets == 88u);
    assert(!sum.goldAboveGameCap);
    assert(!sum.ticketsAboveGameCap);
    assert(!sum.bananasAboveGameCap);
    assert(!sum.candiesAboveGameCap);
    assert(sum.occupiedPartyCount == 6);

    assert(strcmp(sum.party[0].nameUtf8, "Kiyoshi") == 0);
    assert(sum.party[0].jobId == 0 && sum.party[0].level == 1);
    assert(strcmp(sum.party[0].jobName, "Warrior") == 0);

    assert(strcmp(sum.party[1].nameUtf8, "Aria") == 0);
    assert(sum.party[1].jobId == 4 && sum.party[1].level == 1);
    assert(strcmp(sum.party[1].jobName, "Pop Star (M)") == 0);

    assert(strcmp(sum.party[2].nameUtf8, "Melody") == 0);
    assert(sum.party[2].jobId == 5 && sum.party[2].level == 2);
    assert(strcmp(sum.party[2].jobName, "Pop Star (F)") == 0);

    assert(strcmp(sum.party[3].nameUtf8, "Vlad") == 0);
    assert(sum.party[3].jobId == 6 && sum.party[3].level == 5);
    assert(strcmp(sum.party[3].jobName, "Vampire") == 0);

    assert(strcmp(sum.party[4].nameUtf8, "Sylph") == 0);
    assert(sum.party[4].jobId == 14 && sum.party[4].level == 50);
    assert(strcmp(sum.party[4].jobName, "Elf") == 0);

    assert(strcmp(sum.party[5].nameUtf8, "Wanderer") == 0);
    assert(sum.party[5].jobId == 0xFF && sum.party[5].level == 0);
    assert(strcmp(sum.party[5].jobName, "Traveler") == 0);

    for (int s = 6; s < 10; s++) {
        assert(!sum.party[s].occupied);
    }

    assert(expToLevel(0u) == 1);
    assert(expToLevel(9u) == 1);
    assert(expToLevel(10u) == 2);
    assert(expToLevel(MIITOPIA_MAX_EXP) == 50);
    printf("[PASS] testValidWestSaveAndParty\n");
}

static void testValidJpSaveReadOnly() {
    RawSaveFolder raw = makeSyntheticSave(true);
    MiitopiaSaveSummary sum;
    bool ok = validateAndParseSave(raw, REGION_JP, SOURCE_CHECKPOINT, sum);
    assert(ok);
    assert(sum.valid);
    assert(sum.detectedRegion == REGION_JP);
    assert(sum.regionWriteSupported == false);
    assert(strstr(sum.readOnlyNotice, "JP save detected") != nullptr);
    assert(sum.occupiedPartyCount == 6);
    assert(strcmp(sum.party[0].nameUtf8, "Kiyoshi") == 0);
    assert(strcmp(sum.party[4].nameUtf8, "Sylph") == 0);
    assert(sum.party[4].level == 50);
    printf("[PASS] testValidJpSaveReadOnly\n");
}

static void testSevenFileCompletenessRefusal() {
    {
        RawSaveFolder raw = makeSyntheticSave(false);
        raw.files[6].present = false; // missing stage_flag
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(!sum.valid);
        assert(strstr(sum.refusalReason, "stage_flag") != nullptr);
    }
    {
        RawSaveFolder raw = makeSyntheticSave(false);
        raw.files[3].present = false; // missing cottage.sav
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_EU, SOURCE_CHECKPOINT, sum));
        assert(!sum.valid);
        assert(strstr(sum.refusalReason, "cottage.sav") != nullptr);
    }
    {
        RawSaveFolder raw = makeSyntheticSave(false);
        raw.files[0].bytes.clear();
        raw.files[0].size = 0; // empty common.sav
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(!sum.valid);
        assert(strstr(sum.refusalReason, "common.sav") != nullptr);
    }
    printf("[PASS] testSevenFileCompletenessRefusal\n");
}

static void testMagicHeaderRefusal() {
    for (int f = 0; f < 3; f++) {
        RawSaveFolder raw = makeSyntheticSave(false);
        raw.files[f].bytes[0] ^= 0x55u;
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(!sum.valid);
    }
    printf("[PASS] testMagicHeaderRefusal\n");
}

static void testWrongRegionRefusal() {
    // 1. US hint with JP-sized hero.sav (0x22B8)
    {
        RawSaveFolder jpRaw = makeSyntheticSave(true);
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(jpRaw, REGION_US, SOURCE_CHECKPOINT, sum));
        assert(!sum.valid);
    }
    // 2. US hint with JP-layout data padded to >= 0x23F8
    {
        RawSaveFolder jpPadded = makeSyntheticSave(true, HERO_MIN_SIZE_WEST);
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(jpPadded, REGION_US, SOURCE_CHECKPOINT, sum));
        assert(!sum.valid);
    }
    // 3. JP hint with US/EU layout data
    {
        RawSaveFolder westRaw = makeSyntheticSave(false);
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(westRaw, REGION_JP, SOURCE_CHECKPOINT, sum));
        assert(!sum.valid);
        assert(strstr(sum.refusalReason, "Region mismatch") != nullptr);
    }
    // 4. Unknown hint outside test folder must refuse
    {
        RawSaveFolder westRaw = makeSyntheticSave(false);
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(westRaw, REGION_UNKNOWN, SOURCE_CHECKPOINT, sum));
        assert(!sum.valid);
    }
    printf("[PASS] testWrongRegionRefusal\n");
}

static void testHighExistingBrionjvValues() {
    RawSaveFolder raw = makeSyntheticSave(false);
    writeU32LE(raw.files[0].bytes, COMMON_OFF_GOLD, 9999999u);
    writeU16LE(raw.files[0].bytes, COMMON_OFF_TICKETS, 9999u);
    writeU16LE(raw.files[0].bytes, COMMON_OFF_BANANAS, 1200u);
    writeU16LE(raw.files[0].bytes, COMMON_OFF_CANDIES, 1001u);

    MiitopiaSaveSummary sum;
    assert(validateAndParseSave(raw, REGION_EU, SOURCE_SD_DIGITAL, sum));
    assert(sum.gold == 9999999u);
    assert(sum.gameTickets == 9999u);
    assert(sum.hpBananas == 1200u);
    assert(sum.mpCandies == 1001u);
    assert(sum.goldAboveGameCap);
    assert(sum.ticketsAboveGameCap);
    assert(sum.bananasAboveGameCap);
    assert(sum.candiesAboveGameCap);
    printf("[PASS] testHighExistingBrionjvValues\n");
}

static void testCheckpointAndTestFolderDiscovery() {
    char tmpl[] = "/tmp/mtse_test_XXXXXX";
    char* rootPtr = mkdtemp(tmpl);
    assert(rootPtr != nullptr);
    std::string root(rootPtr);

    std::string chkRoot = root + "/Checkpoint/saves";
    RawSaveFolder westRaw = makeSyntheticSave(false);
    RawSaveFolder jpRaw   = makeSyntheticSave(true);

    writeSaveFolderToDisk(chkRoot + "/0x01B4E Miitopia/20261201_old", westRaw);
    writeSaveFolderToDisk(chkRoot + "/0x01B4E Miitopia/20261215_editor_test", westRaw);
    writeSaveFolderToDisk(chkRoot + "/0x01B4F Miitopia/eu_bak", westRaw);
    writeSaveFolderToDisk(chkRoot + "/0x01788 \xE3\x83\x9F\xE3\x83\xBC\xE3\x83\x88\xE3\x83\x94\xE3\x82\xA2/jp_bak", jpRaw);

    // Demo & Casting Call folders must be ignored!
    writeSaveFolderToDisk(chkRoot + "/0x01B4E Miitopia Demo/slot1", westRaw);
    writeSaveFolderToDisk(chkRoot + "/0x01B4E Miitopia Casting Call/slot1", westRaw);
    writeSaveFolderToDisk(chkRoot + "/0x01788 \xE3\x83\x9F\xE3\x83\xBC\xE3\x83\x88\xE3\x83\x94\xE3\x82\xA2 \xE4\xBD\x93\xE9\xA8\x93\xE7\x89\x88/slot1", jpRaw);

    std::vector<SaveSourceInfo> found;
    discoverCheckpointSourcesAt(chkRoot.c_str(), found);
    assert(found.size() == 4);

    // Title folders sorted ascending, slots within each folder sorted descending
    assert(found[0].hintRegion == REGION_JP);
    assert(strcmp(found[0].subLabel, "jp_bak") == 0);
    assert(found[1].hintRegion == REGION_US);
    assert(strcmp(found[1].subLabel, "20261215_editor_test") == 0);
    assert(found[2].hintRegion == REGION_US);
    assert(strcmp(found[2].subLabel, "20261201_old") == 0);
    assert(found[3].hintRegion == REGION_EU);
    assert(strcmp(found[3].subLabel, "eu_bak") == 0);

    // Load Checkpoint US save back from disk and verify
    RawSaveFolder loaded;
    assert(loadRawSaveFolder(found[1], loaded));
    MiitopiaSaveSummary sum;
    assert(validateAndParseSave(loaded, found[1].hintRegion, found[1].type, sum));
    assert(sum.gold == 123456u);

    // Test test_save discovery + autodetect
    std::string testDir = root + "/mtse/test_save";
    writeSaveFolderToDisk(testDir, westRaw);
    std::vector<SaveSourceInfo> testFound;
    discoverTestFolderAt(testDir.c_str(), testFound);
    assert(testFound.size() == 1);
    assert(testFound[0].type == SOURCE_TEST_FOLDER);

    RawSaveFolder testLoaded;
    assert(loadRawSaveFolder(testFound[0], testLoaded));
    MiitopiaSaveSummary testSum;
    assert(validateAndParseSave(testLoaded, testFound[0].hintRegion, testFound[0].type, testSum));
    assert(testSum.detectedRegion == REGION_US_OR_EU);

    // Test inspect report formatting and file output
    std::string report = formatInspectReport(found[1], loaded, sum);
    assert(report.find("common.sav") != std::string::npos);
    assert(report.find("stage_flag") != std::string::npos);
    assert(report.find("123,456 G") != std::string::npos);
    assert(report.find("Kiyoshi") != std::string::npos);
    assert(report.find("Slot 7 (slotBase=") != std::string::npos);

    std::string logPath = root + "/inspect_log.txt";
    assert(writeInspectLog(logPath.c_str(), report));

    rmRf(root);
    printf("[PASS] testCheckpointAndTestFolderDiscovery\n");
}

static void testEarlyGamePartyCounts() {
    // Party of 1 (new save)
    {
        RawSaveFolder raw = makeSyntheticSave(false, 0, 1u);
        MiitopiaSaveSummary sum;
        assert(validateAndParseSave(raw, REGION_US, SOURCE_CHECKPOINT, sum));
        assert(sum.declaredPartyCount == 1u);
        assert(sum.occupiedPartyCount == 1);
    }
    // Party of 3
    {
        RawSaveFolder raw = makeSyntheticSave(false, 0, 3u);
        MiitopiaSaveSummary sum;
        assert(validateAndParseSave(raw, REGION_US, SOURCE_CHECKPOINT, sum));
        assert(sum.declaredPartyCount == 3u);
        assert(sum.occupiedPartyCount == 3);
    }
    // Full party of 10
    {
        RawSaveFolder raw = makeSyntheticSave(false, 0, 10u);
        MiitopiaSaveSummary sum;
        assert(validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(sum.declaredPartyCount == 10u);
    }
    // Invalid party count > 10 refused
    {
        RawSaveFolder raw = makeSyntheticSave(false, 0, 11u);
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(!sum.valid);
    }
    printf("[PASS] testEarlyGamePartyCounts\n");
}

static void testCottageAndFlagIntegrityRefusal() {
    // Bad cottage.sav version
    {
        RawSaveFolder raw = makeSyntheticSave(false);
        writeU32LE(raw.files[3].bytes, 0, 99u);
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(strstr(sum.refusalReason, "cottage.sav") != nullptr);
    }
    // Bad cottage.sav villa count (> 90)
    {
        RawSaveFolder raw = makeSyntheticSave(false);
        writeU32LE(raw.files[3].bytes, 4, 91u);
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(strstr(sum.refusalReason, "cottage.sav") != nullptr);
    }
    // Corrupted event_flag CRC32
    {
        RawSaveFolder raw = makeSyntheticSave(false);
        raw.files[4].bytes[12] ^= 0xFFu;
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(strstr(sum.refusalReason, "event_flag") != nullptr);
        assert(strstr(sum.refusalReason, "CRC32") != nullptr);
    }
    // Truncated stage_flag length mismatch
    {
        RawSaveFolder raw = makeSyntheticSave(false);
        raw.files[6].bytes.pop_back();
        raw.files[6].size = raw.files[6].bytes.size();
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(strstr(sum.refusalReason, "stage_flag") != nullptr);
    }
    printf("[PASS] testCottageAndFlagIntegrityRefusal\n");
}

static void writeTextToFile(const std::string& path, const std::string& content) {
    std::vector<u8> bytes(content.begin(), content.end());
    writeFileBytes(path, bytes);
}

static SaveSourceInfo makeDiskSource(SaveSourceType type, SaveRegion region,
                                     const char* label, const char* subLabel,
                                     const std::string& dirPath) {
    SaveSourceInfo src;
    memset(&src, 0, sizeof(src));
    src.type = type;
    src.hintRegion = region;
    src.titleLowId = (region == REGION_US) ? MIITOPIA_TITLE_LOW_US
                   : (region == REGION_EU) ? MIITOPIA_TITLE_LOW_EU
                   : (region == REGION_JP) ? MIITOPIA_TITLE_LOW_JP : 0u;
    src.mediaType = MEDIATYPE_SD;
    snprintf(src.displayLabel, sizeof(src.displayLabel), "%s", label);
    snprintf(src.subLabel, sizeof(src.subLabel), "%s", subLabel);
    snprintf(src.sdDirPath, sizeof(src.sdDirPath), "%s", dirPath.c_str());
    return src;
}

static bool foldersByteEqual(const RawSaveFolder& a, const RawSaveFolder& b) {
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        if (a.files[i].present != b.files[i].present) return false;
        if (a.files[i].bytes != b.files[i].bytes) return false;
    }
    return true;
}

static void testSha256KnownVectors() {
    char hex[65];

    // Empty string
    sha256Hex(nullptr, 0, hex);
    assert(strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0);

    // "abc"
    const char* abc = "abc";
    sha256Hex((const u8*)abc, 3, hex);
    assert(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);

    // Two-block FIPS 180-4 vector
    const char* v2 = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    sha256Hex((const u8*)v2, strlen(v2), hex);
    assert(strcmp(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1") == 0);

    assert(isValidSha256Hex(hex));
    assert(sha256HexEqual(hex, "248D6A61D20638B8E5C026930C3E6039A33CE45964FF2167F6ECEDD419DB06C1"));
    assert(!isValidSha256Hex("1234"));
    assert(!isValidSha256Hex("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz"));
    printf("[PASS] testSha256KnownVectors\n");
}

static void testBackupCreateVerifyAndInitialTag() {
    std::string root = "/tmp/mtse_test_m2_backup_" + std::to_string((long)getpid());
    rmRf(root);
    MtseStoragePaths paths = makeMtsePaths(root + "/mtse");
    std::string saveDir = root + "/save_us";

    RawSaveFolder raw = makeSyntheticSave(false);
    writeSaveFolderToDisk(saveDir, raw);
    SaveSourceInfo src = makeDiskSource(SOURCE_CHECKPOINT, REGION_US,
                                        "Checkpoint (US)", "clean_slot", saveDir);
    MiitopiaSaveSummary sum;
    assert(validateAndParseSave(raw, REGION_US, SOURCE_CHECKPOINT, sum));

    // First backup must be tagged INITIAL with complete=1 manifest.
    BackupRecord first;
    std::string err;
    assert(createWholeFolderBackup(paths, src, raw, sum, first, err));
    assert(first.complete);
    assert(first.isInitial);
    assert(first.region == REGION_US);

    RawSaveFolder loaded;
    assert(verifyBackupFolder(first, loaded, err));
    assert(foldersByteEqual(loaded, raw));

    // Second backup gets unique folder name and isInitial=false.
    BackupRecord second;
    assert(createWholeFolderBackup(paths, src, raw, sum, second, err));
    assert(second.complete);
    assert(!second.isInitial);
    assert(second.fullPath != first.fullPath);
    assert(countBackupsForSource(paths, first.sourceKey) == 2);

    // ensureSessionBackup reuses verified session backup without creating a third.
    bool sessionBacked = false;
    std::string sessionDir;
    BackupRecord ses1, ses2;
    assert(ensureSessionBackup(paths, src, raw, sum, sessionBacked, sessionDir, ses1, err));
    assert(sessionBacked);
    assert(ensureSessionBackup(paths, src, raw, sum, sessionBacked, sessionDir, ses2, err));
    assert(ses1.fullPath == ses2.fullPath);
    assert(countBackupsForSource(paths, first.sourceKey) == 3);

    // Tampering with one backed-up file must fail SHA-256 verification.
    std::vector<u8> tampered = raw.files[0].bytes;
    tampered[COMMON_OFF_GOLD] ^= 0x01u;
    writeFileBytes(first.fullPath + "/common.sav", tampered);
    assert(!verifyBackupFolder(first, loaded, err));
    assert(err.find("SHA-256") != std::string::npos);

    rmRf(root);
    printf("[PASS] testBackupCreateVerifyAndInitialTag\n");
}

static void testBackupBrowserRegionFilterAndOrdering() {
    std::string root = "/tmp/mtse_test_m2_filter_" + std::to_string((long)getpid());
    rmRf(root);
    MtseStoragePaths paths = makeMtsePaths(root + "/mtse");

    RawSaveFolder rawUs = makeSyntheticSave(false);
    RawSaveFolder rawEu = makeSyntheticSave(false);
    RawSaveFolder rawJp = makeSyntheticSave(true);

    MiitopiaSaveSummary sumUs, sumEu, sumJp;
    assert(validateAndParseSave(rawUs, REGION_US, SOURCE_CHECKPOINT, sumUs));
    assert(validateAndParseSave(rawEu, REGION_EU, SOURCE_CHECKPOINT, sumEu));
    assert(validateAndParseSave(rawJp, REGION_JP, SOURCE_CHECKPOINT, sumJp));

    SaveSourceInfo srcUs = makeDiskSource(SOURCE_CHECKPOINT, REGION_US, "Checkpoint (US)", "us1", root + "/us");
    SaveSourceInfo srcEu = makeDiskSource(SOURCE_CHECKPOINT, REGION_EU, "Checkpoint (EU)", "eu1", root + "/eu");
    SaveSourceInfo srcJp = makeDiskSource(SOURCE_CHECKPOINT, REGION_JP, "Checkpoint (JP)", "jp1", root + "/jp");

    BackupRecord bUs1, bUs2, bEu, bJp;
    std::string err;
    assert(createWholeFolderBackup(paths, srcUs, rawUs, sumUs, bUs1, err));
    assert(createWholeFolderBackup(paths, srcUs, rawUs, sumUs, bUs2, err));
    assert(createWholeFolderBackup(paths, srcEu, rawEu, sumEu, bEu, err));
    assert(createWholeFolderBackup(paths, srcJp, rawJp, sumJp, bJp, err));

    // Add an incomplete backup folder (missing complete=1) to verify it is skipped.
    std::string incDir = paths.backupsDir + "/chk_US_partial_20990101_000000";
    mkdirRecursive(incDir);
    writeTextToFile(incDir + "/manifest.txt", "version=1\nsource_key=chk_US_partial\n");

    std::vector<BackupRecord> compatUs;
    int incompleteCount = 0;
    listCompatibleBackups(paths, REGION_US, SOURCE_CHECKPOINT, compatUs, &incompleteCount);
    assert(compatUs.size() == 2);
    assert(incompleteCount == 1);
    assert(compatUs[0].folderName > compatUs[1].folderName);
    assert(compatUs[0].region == REGION_US && compatUs[1].region == REGION_US);

    std::vector<BackupRecord> compatEu;
    listCompatibleBackups(paths, REGION_EU, SOURCE_CHECKPOINT, compatEu, nullptr);
    assert(compatEu.size() == 1);
    assert(compatEu[0].region == REGION_EU);

    // JP restore is locked read-only in v1.
    std::vector<BackupRecord> compatJp;
    listCompatibleBackups(paths, REGION_JP, SOURCE_CHECKPOINT, compatJp, nullptr);
    assert(compatJp.empty());

    // test_save (REGION_US_OR_EU) accepts US and EU backups but never JP.
    std::vector<BackupRecord> compatTest;
    listCompatibleBackups(paths, REGION_US_OR_EU, SOURCE_TEST_FOLDER, compatTest, nullptr);
    assert(compatTest.size() == 3);

    rmRf(root);
    printf("[PASS] testBackupBrowserRegionFilterAndOrdering\n");
}

static void testVerifiedRestoreAndCancelByteIdentity() {
    std::string root = "/tmp/mtse_test_m2_restore_" + std::to_string((long)getpid());
    rmRf(root);
    MtseStoragePaths paths = makeMtsePaths(root + "/mtse");
    std::string saveDir = root + "/chk_save";

    // State A (original)
    RawSaveFolder stateA = makeSyntheticSave(false, 0, 3u);
    writeU32LE(stateA.files[0].bytes, COMMON_OFF_GOLD, 12345u);
    writeSaveFolderToDisk(saveDir, stateA);

    SaveSourceInfo src = makeDiskSource(SOURCE_CHECKPOINT, REGION_US,
                                        "Checkpoint (US)", "slotA", saveDir);
    MiitopiaSaveSummary sumA;
    assert(validateAndParseSave(stateA, REGION_US, SOURCE_CHECKPOINT, sumA));

    BackupRecord backupA;
    std::string err;
    assert(createWholeFolderBackup(paths, src, stateA, sumA, backupA, err));

    // Overwrite target on disk with State B (different gold)
    RawSaveFolder stateB = makeSyntheticSave(false, 0, 3u);
    writeU32LE(stateB.files[0].bytes, COMMON_OFF_GOLD, 99999u);
    writeSaveFolderToDisk(saveDir, stateB);

    // Verify tampered backup refuses restore and leaves State B byte-identical.
    BackupRecord badBackup = backupA;
    badBackup.fullPath = root + "/tampered_bak";
    mkdirRecursive(badBackup.fullPath);
    writeSaveFolderToDisk(badBackup.fullPath, stateA);
    std::vector<u8> corruptCommon = stateA.files[0].bytes;
    corruptCommon[0x40] ^= 0xAAu;
    writeFileBytes(badBackup.fullPath + "/common.sav", corruptCommon);
    // Copy manifest.txt from backupA
    FILE* mf = fopen((backupA.fullPath + "/manifest.txt").c_str(), "rb");
    assert(mf != nullptr);
    std::string mtext;
    char mbuf[256];
    size_t got = 0;
    while ((got = fread(mbuf, 1, sizeof(mbuf), mf)) > 0) mtext.append(mbuf, got);
    fclose(mf);
    writeTextToFile(badBackup.fullPath + "/manifest.txt", mtext);

    TxResult badTx = restoreFromBackup(paths, src, REGION_US, badBackup);
    assert(!badTx.ok);
    RawSaveFolder afterBad;
    assert(loadRawSaveFromDir(saveDir.c_str(), afterBad));
    assert(foldersByteEqual(afterBad, stateB));

    // JP restore must be refused without touching target.
    TxResult jpTx = restoreFromBackup(paths, src, REGION_JP, backupA);
    assert(!jpTx.ok);

    // Verified restore of backupA returns target byte-identical to stateA and clears journal/temps.
    TxResult okTx = restoreFromBackup(paths, src, REGION_US, backupA);
    assert(okTx.ok);
    assert(okTx.verifiedCount == MIITOPIA_FILE_COUNT);
    assert(!okTx.journalLeftBehind);

    RawSaveFolder afterRestore;
    assert(loadRawSaveFromDir(saveDir.c_str(), afterRestore));
    assert(foldersByteEqual(afterRestore, stateA));

    struct stat st;
    assert(stat(paths.pendingTxPath.c_str(), &st) != 0);
    bool hasTmp = false, hasPrev = false;
    assert(!dirHasLeftoverMtseTempFiles(saveDir, hasTmp, hasPrev));

    rmRf(root);
    printf("[PASS] testVerifiedRestoreAndCancelByteIdentity\n");
}

static void testTransactionalRecoveryPendingTxAndTempFiles() {
    std::string root = "/tmp/mtse_test_m2_recovery_" + std::to_string((long)getpid());
    rmRf(root);
    MtseStoragePaths paths = makeMtsePaths(root + "/mtse");
    std::string saveDir = root + "/chk_rec";

    RawSaveFolder preRaw = makeSyntheticSave(false, 0, 3u);
    writeU32LE(preRaw.files[0].bytes, COMMON_OFF_GOLD, 500u);
    RawSaveFolder postRaw = makeSyntheticSave(false, 0, 3u);
    writeU32LE(postRaw.files[0].bytes, COMMON_OFF_GOLD, 5000u);

    writeSaveFolderToDisk(saveDir, preRaw);
    SaveSourceInfo src = makeDiskSource(SOURCE_CHECKPOINT, REGION_US,
                                        "Checkpoint (US)", "rec1", saveDir);
    std::vector<SaveSourceInfo> sources;
    sources.push_back(src);

    MiitopiaSaveSummary preSum;
    assert(validateAndParseSave(preRaw, REGION_US, SOURCE_CHECKPOINT, preSum));
    BackupRecord backup;
    std::string err;
    assert(createWholeFolderBackup(paths, src, preRaw, preSum, backup, err));

    char preSha[MIITOPIA_FILE_COUNT][65];
    char postSha[MIITOPIA_FILE_COUNT][65];
    computeFolderSha256(preRaw, preSha);
    computeFolderSha256(postRaw, postSha);

    auto writeSyntheticJournal = [&]() {
        assert(ensureDirTree(paths.rootDir));
        std::string j;
        j += "version=1\noperation=EDIT\ntimestamp=20261218_130000\n";
        j += "target_type=" + std::to_string((int)src.type) + "\n";
        j += "target_media_type=" + std::to_string((unsigned long)src.mediaType) + "\n";
        j += "target_title_low_id=001B4E00\ntarget_hint_region=" + std::to_string((int)REGION_US) + "\n";
        j += "target_label=Checkpoint (US)\ntarget_sublabel=rec1\n";
        j += "target_sd_dir=" + saveDir + "\n";
        j += "region=" + std::to_string((int)REGION_US) + "\n";
        j += "backup_dir=" + backup.fullPath + "\n";
        for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
            j += "pre" + std::to_string(i) + "_sha256=" + preSha[i] + "\n";
            j += "post" + std::to_string(i) + "_sha256=" + postSha[i] + "\n";
        }
        writeTextToFile(paths.pendingTxPath, j);
    };

    // Case 1: Target matches 7/7 pre-edit hashes.
    writeSyntheticJournal();
    PendingTransaction tx;
    assert(inspectPendingTransaction(paths, sources, tx));
    assert(tx.exists && tx.parseOk && tx.backupValid);
    assert(tx.diagnosis == RECOVERY_INTACT_PRE);
    assert(tx.matchesPreCount == 7 && tx.matchesPostCount == 6);
    assert(cleanupPendingTransaction(paths, tx));
    assert(!inspectPendingTransaction(paths, sources, tx));

    // Case 2: Target matches 7/7 post-edit hashes.
    writeSaveFolderToDisk(saveDir, postRaw);
    writeSyntheticJournal();
    assert(inspectPendingTransaction(paths, sources, tx));
    assert(tx.diagnosis == RECOVERY_COMPLETE_POST);
    assert(tx.matchesPostCount == 7 && tx.matchesPreCount == 6);
    assert(cleanupPendingTransaction(paths, tx));

    // Case 3: Partial / mid-write mismatch -> recover from verified backup back to preRaw.
    RawSaveFolder brokenRaw = preRaw;
    brokenRaw.files[0].bytes[COMMON_OFF_GOLD] ^= 0x55u;
    writeSaveFolderToDisk(saveDir, brokenRaw);
    writeTextToFile(saveDir + "/common.sav.mtse.tmp", "partial");
    writeSyntheticJournal();
    assert(inspectPendingTransaction(paths, sources, tx));
    assert(tx.diagnosis == RECOVERY_PARTIAL_MISMATCH);
    assert(tx.hasTempFiles && tx.backupValid);

    BackupRecord recManifest;
    assert(loadBackupManifest(tx.backupDir, recManifest));
    TxResult recRes = restoreFromBackup(paths, tx.target, tx.region, recManifest);
    assert(recRes.ok && recRes.verifiedCount == 7);
    assert(!inspectPendingTransaction(paths, sources, tx));
    RawSaveFolder recoveredRaw;
    assert(loadRawSaveFromDir(saveDir.c_str(), recoveredRaw));
    assert(foldersByteEqual(recoveredRaw, preRaw));

    // Case 4: Orphan .mtse.tmp with no pending_tx.txt and intact 7/7 save.
    writeTextToFile(saveDir + "/hero.sav.mtse.tmp", "stale");
    assert(inspectPendingTransaction(paths, sources, tx));
    assert(tx.diagnosis == RECOVERY_ORPHAN_TEMP_FILES);
    assert(cleanupPendingTransaction(paths, tx));
    assert(!inspectPendingTransaction(paths, sources, tx));

    rmRf(root);
    printf("[PASS] testTransactionalRecoveryPendingTxAndTempFiles\n");
}

static void testResourceEditSteppingCapsAndOverCap() {
    RawSaveFolder raw = makeSyntheticSave(false, 0, 3u);
    writeU32LE(raw.files[0].bytes, COMMON_OFF_GOLD, 200u);
    writeU16LE(raw.files[0].bytes, COMMON_OFF_TICKETS, 5u);
    writeU16LE(raw.files[0].bytes, COMMON_OFF_BANANAS, 10u);
    writeU16LE(raw.files[0].bytes, COMMON_OFF_CANDIES, 20u);
    MiitopiaSaveSummary sum;
    assert(validateAndParseSave(raw, REGION_US, SOURCE_CHECKPOINT, sum));

    // Gold 3-tier stepping, floor at 0, ceiling at 999,999, Max, and Revert.
    ResourceEditSession gold = initResourceEditSession(RES_GOLD, sum);
    const ResourceMeta& gm = getResourceMeta(RES_GOLD);
    assert(gold.originalValue == 200u && gold.stagedValue == 200u);
    assert(!gold.originalAboveCap && !canConfirmResourceEdit(gold));
    stepResourceEdit(gold, (int64_t)gm.stepSmall);
    assert(gold.stagedValue == 300u && canConfirmResourceEdit(gold));
    stepResourceEdit(gold, (int64_t)gm.stepMedium);
    assert(gold.stagedValue == 1300u);
    stepResourceEdit(gold, (int64_t)gm.stepLarge);
    assert(gold.stagedValue == 11300u);
    stepResourceEdit(gold, -50000);
    assert(gold.stagedValue == 0u);
    setResourceEditMax(gold);
    assert(gold.stagedValue == MAX_GOLD);
    stepResourceEdit(gold, (int64_t)gm.stepLarge);
    assert(gold.stagedValue == MAX_GOLD);
    revertResourceEdit(gold);
    assert(gold.stagedValue == 200u && !canConfirmResourceEdit(gold));

    // 3-digit resource stepping (Tickets, Bananas, Candies).
    ResourceField threeDigit[3] = {RES_GAME_TICKETS, RES_HP_BANANAS, RES_MP_CANDIES};
    for (int i = 0; i < 3; i++) {
        ResourceEditSession ed = initResourceEditSession(threeDigit[i], sum);
        const ResourceMeta& m = getResourceMeta(threeDigit[i]);
        assert(m.maxValue == 999u && m.stepSmall == 1u && m.stepMedium == 10u && m.stepLarge == 100u);
        u32 orig = ed.originalValue;
        stepResourceEdit(ed, (int64_t)m.stepSmall);
        assert(ed.stagedValue == orig + 1u);
        stepResourceEdit(ed, (int64_t)m.stepMedium);
        assert(ed.stagedValue == orig + 11u);
        stepResourceEdit(ed, (int64_t)m.stepLarge);
        assert(ed.stagedValue == orig + 111u);
        setResourceEditMax(ed);
        assert(ed.stagedValue == 999u);
        stepResourceEdit(ed, 1);
        assert(ed.stagedValue == 999u);
        revertResourceEdit(ed);
        assert(ed.stagedValue == orig && !canConfirmResourceEdit(ed));
    }

    // Over-cap pre-existing values display honestly, block confirm until adjusted,
    // clamp into 0..cap on first step or X Max, and revert cleanly with Y.
    writeU32LE(raw.files[0].bytes, COMMON_OFF_GOLD, 1500000u);
    writeU16LE(raw.files[0].bytes, COMMON_OFF_TICKETS, 5000u);
    assert(validateAndParseSave(raw, REGION_US, SOURCE_CHECKPOINT, sum));
    ResourceEditSession overGold = initResourceEditSession(RES_GOLD, sum);
    assert(overGold.originalAboveCap && overGold.stagedValue == 1500000u);
    assert(!canConfirmResourceEdit(overGold));
    stepResourceEdit(overGold, 100);
    assert(overGold.stagedValue == MAX_GOLD && canConfirmResourceEdit(overGold));
    revertResourceEdit(overGold);
    assert(overGold.stagedValue == 1500000u && !canConfirmResourceEdit(overGold));
    setResourceEditMax(overGold);
    assert(overGold.stagedValue == MAX_GOLD && canConfirmResourceEdit(overGold));

    ResourceEditSession overTix = initResourceEditSession(RES_GAME_TICKETS, sum);
    assert(overTix.originalAboveCap && overTix.stagedValue == 5000u && !canConfirmResourceEdit(overTix));
    stepResourceEdit(overTix, -1);
    assert(overTix.stagedValue == MAX_GAME_TICKETS && canConfirmResourceEdit(overTix));

    printf("[PASS] testResourceEditSteppingCapsAndOverCap\n");
}

static void testApplyResourceEditCommonOnlyBytePrecision() {
    RawSaveFolder base = makeSyntheticSave(false, 0, 3u);
    struct Case {
        ResourceField field;
        u32 newVal;
        u32 offset;
        u8 width;
    };
    const Case cases[4] = {
        {RES_GOLD,         654321u, COMMON_OFF_GOLD,    4u},
        {RES_GAME_TICKETS,    777u, COMMON_OFF_TICKETS, 2u},
        {RES_HP_BANANAS,      321u, COMMON_OFF_BANANAS, 2u},
        {RES_MP_CANDIES,      123u, COMMON_OFF_CANDIES, 2u}
    };

    for (int c = 0; c < 4; c++) {
        RawSaveFolder patched;
        std::string err;
        assert(applyResourceEditToRaw(base, cases[c].field, cases[c].newVal, patched, err));

        // Files 1..6 must be 100% byte-identical.
        for (int f = 1; f < MIITOPIA_FILE_COUNT; f++) {
            assert(patched.files[f].bytes == base.files[f].bytes);
        }
        // common.sav must differ ONLY within [offset, offset + width).
        assert(patched.files[0].bytes.size() == base.files[0].bytes.size());
        for (size_t b = 0; b < base.files[0].bytes.size(); b++) {
            if (b >= cases[c].offset && b < cases[c].offset + cases[c].width) {
                continue;
            }
            assert(patched.files[0].bytes[b] == base.files[0].bytes[b]);
        }

        MiitopiaSaveSummary sum;
        assert(validateAndParseSave(patched, REGION_US, SOURCE_CHECKPOINT, sum));
        if (cases[c].field == RES_GOLD) assert(sum.gold == cases[c].newVal);
        if (cases[c].field == RES_GAME_TICKETS) assert(sum.gameTickets == cases[c].newVal);
        if (cases[c].field == RES_HP_BANANAS) assert(sum.hpBananas == cases[c].newVal);
        if (cases[c].field == RES_MP_CANDIES) assert(sum.mpCandies == cases[c].newVal);
    }

    // Over-cap writes must be rejected cleanly.
    RawSaveFolder rejected;
    std::string err;
    assert(!applyResourceEditToRaw(base, RES_GOLD, MAX_GOLD + 1u, rejected, err));
    assert(!applyResourceEditToRaw(base, RES_GAME_TICKETS, MAX_GAME_TICKETS + 1u, rejected, err));
    assert(!applyResourceEditToRaw(base, RES_HP_BANANAS, MAX_HP_BANANAS + 1u, rejected, err));
    assert(!applyResourceEditToRaw(base, RES_MP_CANDIES, MAX_MP_CANDIES + 1u, rejected, err));

    printf("[PASS] testApplyResourceEditCommonOnlyBytePrecision\n");
}

static void testCommitSingleResourceEditEndToEndAndSessionBackup() {
    std::string root = "/tmp/mtse_test_m3_commit_" + std::to_string((long)getpid());
    rmRf(root);
    MtseStoragePaths paths = makeMtsePaths(root + "/mtse");
    std::string saveDir = root + "/chk_us";

    RawSaveFolder origRaw = makeSyntheticSave(false, 0, 3u);
    writeU32LE(origRaw.files[0].bytes, COMMON_OFF_GOLD, 200u);
    writeU16LE(origRaw.files[0].bytes, COMMON_OFF_TICKETS, 2u);
    writeU16LE(origRaw.files[0].bytes, COMMON_OFF_BANANAS, 3u);
    writeU16LE(origRaw.files[0].bytes, COMMON_OFF_CANDIES, 4u);
    writeSaveFolderToDisk(saveDir, origRaw);

    SaveSourceInfo src = makeDiskSource(SOURCE_CHECKPOINT, REGION_US,
                                        "Checkpoint (US)", "m3_slot", saveDir);
    std::vector<SaveSourceInfo> sources;
    sources.push_back(src);

    RawSaveFolder curRaw;
    MiitopiaSaveSummary curSum;
    assert(loadRawSaveFromDir(saveDir.c_str(), curRaw));
    assert(validateAndParseSave(curRaw, REGION_US, SOURCE_CHECKPOINT, curSum));

    bool sessionBackedUp = false;
    std::string sessionBackupDir;
    bool createdNew = false;
    std::string folderName;

    // Edit 1 (Gold): creates INITIAL backup, writes only common.sav, verifies 7/7 SHA-256.
    TxResult tx1 = commitSingleResourceEdit(paths, src, curRaw, curSum, RES_GOLD, 88800u,
                                            sessionBackedUp, sessionBackupDir,
                                            createdNew, folderName);
    assert(tx1.ok && tx1.verifiedCount == 7 && !tx1.journalLeftBehind);
    assert(sessionBackedUp && createdNew && !folderName.empty());

    std::string key = makeSourceKey(src, REGION_US);
    assert(countBackupsForSource(paths, key) == 1);
    BackupRecord initialBak;
    assert(loadBackupManifest(sessionBackupDir, initialBak));
    assert(initialBak.isInitial && initialBak.complete);

    // Reload and perform edits 2..4 in same session: must reuse session backup.
    assert(loadRawSaveFromDir(saveDir.c_str(), curRaw));
    assert(validateAndParseSave(curRaw, REGION_US, SOURCE_CHECKPOINT, curSum));
    TxResult tx2 = commitSingleResourceEdit(paths, src, curRaw, curSum, RES_GAME_TICKETS, 456u,
                                            sessionBackedUp, sessionBackupDir,
                                            createdNew, folderName);
    assert(tx2.ok && !createdNew);

    assert(loadRawSaveFromDir(saveDir.c_str(), curRaw));
    assert(validateAndParseSave(curRaw, REGION_US, SOURCE_CHECKPOINT, curSum));
    TxResult tx3 = commitSingleResourceEdit(paths, src, curRaw, curSum, RES_HP_BANANAS, 123u,
                                            sessionBackedUp, sessionBackupDir,
                                            createdNew, folderName);
    assert(tx3.ok && !createdNew);

    assert(loadRawSaveFromDir(saveDir.c_str(), curRaw));
    assert(validateAndParseSave(curRaw, REGION_US, SOURCE_CHECKPOINT, curSum));
    TxResult tx4 = commitSingleResourceEdit(paths, src, curRaw, curSum, RES_MP_CANDIES, 321u,
                                            sessionBackedUp, sessionBackupDir,
                                            createdNew, folderName);
    assert(tx4.ok && !createdNew);

    assert(countBackupsForSource(paths, key) == 1);

    // Confirm all 4 edited values landed and files 1..6 remain byte-identical.
    assert(loadRawSaveFromDir(saveDir.c_str(), curRaw));
    assert(validateAndParseSave(curRaw, REGION_US, SOURCE_CHECKPOINT, curSum));
    assert(curSum.gold == 88800u && curSum.gameTickets == 456u &&
           curSum.hpBananas == 123u && curSum.mpCandies == 321u);
    for (int f = 1; f < MIITOPIA_FILE_COUNT; f++) {
        assert(curRaw.files[f].bytes == origRaw.files[f].bytes);
    }

    // No pending_tx.txt or temp files left behind.
    PendingTransaction ptx;
    assert(!inspectPendingTransaction(paths, sources, ptx));

    // Restore from the auto-created INITIAL backup returns all 7 files byte-identical to origRaw.
    TxResult rest = restoreFromBackup(paths, src, REGION_US, initialBak);
    assert(rest.ok && rest.verifiedCount == 7);
    RawSaveFolder restored;
    assert(loadRawSaveFromDir(saveDir.c_str(), restored));
    assert(foldersByteEqual(restored, origRaw));

    rmRf(root);
    printf("[PASS] testCommitSingleResourceEditEndToEndAndSessionBackup\n");
}

static void testCancelAndReadOnlyJpRefusalZeroSideEffects() {
    std::string root = "/tmp/mtse_test_m3_cancel_jp_" + std::to_string((long)getpid());
    rmRf(root);
    MtseStoragePaths paths = makeMtsePaths(root + "/mtse");

    // Western cancel simulation: stage edit, revert/cancel, confirm 0 backups and byte-identical save.
    std::string usDir = root + "/us";
    RawSaveFolder usRaw = makeSyntheticSave(false, 0, 3u);
    writeSaveFolderToDisk(usDir, usRaw);
    MiitopiaSaveSummary usSum;
    assert(validateAndParseSave(usRaw, REGION_US, SOURCE_CHECKPOINT, usSum));

    ResourceEditSession ed = initResourceEditSession(RES_GOLD, usSum);
    stepResourceEdit(ed, 10000);
    assert(canConfirmResourceEdit(ed));
    revertResourceEdit(ed);
    assert(!canConfirmResourceEdit(ed));

    struct stat st;
    assert(stat(paths.backupsDir.c_str(), &st) != 0);
    assert(stat(paths.pendingTxPath.c_str(), &st) != 0);
    RawSaveFolder afterCancel;
    assert(loadRawSaveFromDir(usDir.c_str(), afterCancel));
    assert(foldersByteEqual(afterCancel, usRaw));

    // JP save refusal: commitSingleResourceEdit refuses without creating any backup or touching files.
    std::string jpDir = root + "/jp";
    RawSaveFolder jpRaw = makeSyntheticSave(true, 0, 3u);
    writeSaveFolderToDisk(jpDir, jpRaw);
    SaveSourceInfo jpSrc = makeDiskSource(SOURCE_CHECKPOINT, REGION_JP, "Checkpoint (JP)", "j1", jpDir);
    MiitopiaSaveSummary jpSum;
    assert(validateAndParseSave(jpRaw, REGION_JP, SOURCE_CHECKPOINT, jpSum));
    assert(!jpSum.regionWriteSupported);

    bool sessionBackedUp = false;
    std::string sessionBackupDir;
    bool createdNew = false;
    std::string folderName;
    TxResult jpTx = commitSingleResourceEdit(paths, jpSrc, jpRaw, jpSum, RES_GOLD, 50000u,
                                             sessionBackedUp, sessionBackupDir,
                                             createdNew, folderName);
    assert(!jpTx.ok && !createdNew && !sessionBackedUp);
    assert(stat(paths.backupsDir.c_str(), &st) != 0);
    assert(stat(paths.pendingTxPath.c_str(), &st) != 0);
    RawSaveFolder jpAfter;
    assert(loadRawSaveFromDir(jpDir.c_str(), jpAfter));
    assert(foldersByteEqual(jpAfter, jpRaw));

    rmRf(root);
    printf("[PASS] testCancelAndReadOnlyJpRefusalZeroSideEffects\n");
}

static void testEarlyGameLayoutResourceEditRoundTrip() {
    std::string root = "/tmp/mtse_test_m3_realsize_" + std::to_string((long)getpid());
    rmRf(root);
    MtseStoragePaths paths = makeMtsePaths(root + "/mtse");

    u32 partyCounts[2] = {1u, 3u};
    for (int idx = 0; idx < 2; idx++) {
        std::string saveDir = root + "/slot_" + std::to_string(partyCounts[idx]);
        RawSaveFolder raw = makeSyntheticSave(false, 0, partyCounts[idx]);
        // Pad to real US retail 3DS save sizes verified on hardware.
        raw.files[0].bytes.resize(11880u, 0);
        raw.files[0].size = 11880u;
        raw.files[1].bytes.resize(9216u, 0);
        raw.files[1].size = 9216u;
        raw.files[2].bytes.resize(20000u, 0);
        raw.files[2].size = 20000u;
        raw.files[3].bytes.resize(82808u, 0);
        raw.files[3].size = 82808u;

        // Resize flag files with valid entry count + IEEE CRC32.
        const u32 flagCounts[3] = {415u, 939u, 397u};
        for (int f = 0; f < 3; f++) {
            size_t sz = 8u + (size_t)flagCounts[f] * 4u;
            std::vector<u8>& fb = raw.files[4 + f].bytes;
            fb.assign(sz, 0);
            writeU32LE(fb, 4, flagCounts[f]);
            u32 crc = computeCrc32(fb.data() + 8, fb.size() - 8);
            writeU32LE(fb, 0, crc);
            raw.files[4 + f].size = sz;
        }

        writeSaveFolderToDisk(saveDir, raw);
        SaveSourceInfo src = makeDiskSource(SOURCE_CHECKPOINT, REGION_US,
                                            "Checkpoint (US)", "early", saveDir);
        MiitopiaSaveSummary sum;
        assert(validateAndParseSave(raw, REGION_US, SOURCE_CHECKPOINT, sum));
        assert(sum.declaredPartyCount == partyCounts[idx]);

        bool sessionBackedUp = false;
        std::string sessionBackupDir;
        bool createdNew = false;
        std::string folderName;
        TxResult tx = commitSingleResourceEdit(paths, src, raw, sum, RES_GOLD, 999999u,
                                               sessionBackedUp, sessionBackupDir,
                                               createdNew, folderName);
        assert(tx.ok && tx.verifiedCount == 7);

        RawSaveFolder after;
        MiitopiaSaveSummary afterSum;
        assert(loadRawSaveFromDir(saveDir.c_str(), after));
        assert(validateAndParseSave(after, REGION_US, SOURCE_CHECKPOINT, afterSum));
        assert(afterSum.gold == 999999u);
        assert(afterSum.declaredPartyCount == partyCounts[idx]);
        assert(after.files[0].bytes.size() == 11880u);
        for (int f = 1; f < MIITOPIA_FILE_COUNT; f++) {
            assert(after.files[f].bytes == raw.files[f].bytes);
        }
    }

    rmRf(root);
    printf("[PASS] testEarlyGameLayoutResourceEditRoundTrip\n");
}

static void testFullLevelTableAndAllJobs() {
    static const u32 EXPECTED_EXP[50] = {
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

    assert(expToLevel(0u) == 1);
    for (int i = 1; i < 50; i++) {
        assert(expToLevel(EXPECTED_EXP[i] - 1u) == (u8)i);
        assert(expToLevel(EXPECTED_EXP[i]) == (u8)(i + 1));
    }
    assert(expToLevel(MIITOPIA_MAX_EXP + 50000u) == 50);
    assert(expToLevel(0xFFFFFFFFu) == 50);

    static const char* const EXPECTED_JOBS[15] = {
        "Warrior", "Mage", "Cleric", "Thief", "Pop Star (M)",
        "Pop Star (F)", "Vampire", "Chef", "Tank", "Imp",
        "Princess", "Flower", "Scientist", "Cat", "Elf"
    };
    static const int EXPECTED_EXP_IDX[15] = {
        0, 1, 2, 3, 4, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13
    };
    for (int j = 0; j < 15; j++) {
        assert(strcmp(getJobName((u8)j), EXPECTED_JOBS[j]) == 0);
        assert(jobIdToExpIndex((u8)j) == EXPECTED_EXP_IDX[j]);
    }
    assert(jobIdToExpIndex(4) == jobIdToExpIndex(5));
    assert(strcmp(getJobName(0xFFu), "Traveler") == 0);
    assert(jobIdToExpIndex(0xFFu) == -1);
    for (int j = 15; j < 255; j++) {
        assert(strcmp(getJobName((u8)j), "Unknown") == 0);
        assert(jobIdToExpIndex((u8)j) == -1);
    }
    printf("[PASS] testFullLevelTableAndAllJobs\n");
}

static void testUtf16LeMultiByteAndFormatting() {
    char out[32];

    // ASCII with embedded null terminator
    const u8 ascii[] = {'H', 0, 'e', 0, 'r', 0, 'o', 0, 0, 0, 'X', 0};
    utf16leToUtf8(out, sizeof(out), ascii, 6);
    assert(strcmp(out, "Hero") == 0);

    // 2-byte accented Latin (U+00E9 = e-acute)
    const u8 latin2[] = {0x43, 0x00, 0x61, 0x00, 0x66, 0x00, 0xE9, 0x00, 0x00, 0x00};
    utf16leToUtf8(out, sizeof(out), latin2, 5);
    assert(strcmp(out, "Caf\xC3\xA9") == 0);

    // 3-byte Japanese katakana + kanji (U+30DF, U+52C7)
    const u8 jp3[] = {0xDF, 0x30, 0xC7, 0x52, 0x00, 0x00};
    utf16leToUtf8(out, sizeof(out), jp3, 3);
    assert(strcmp(out, "\xE3\x83\x9F\xE5\x8B\x87") == 0);

    // Tight truncation must never split a multi-byte UTF-8 sequence.
    char tiny3[3];
    utf16leToUtf8(tiny3, sizeof(tiny3), jp3, 2);
    assert(strcmp(tiny3, "") == 0);

    const u8 mix23[] = {0xE9, 0x00, 0xDF, 0x30};
    char tiny4[4];
    utf16leToUtf8(tiny4, sizeof(tiny4), mix23, 2);
    assert(strcmp(tiny4, "\xC3\xA9") == 0);

    // formatUintWithCommas edge cases and small buffer fallback.
    char num[24];
    formatUintWithCommas(0u, num, sizeof(num));
    assert(strcmp(num, "0") == 0);
    formatUintWithCommas(999u, num, sizeof(num));
    assert(strcmp(num, "999") == 0);
    formatUintWithCommas(1000u, num, sizeof(num));
    assert(strcmp(num, "1,000") == 0);
    formatUintWithCommas(999999u, num, sizeof(num));
    assert(strcmp(num, "999,999") == 0);
    formatUintWithCommas(4294967295u, num, sizeof(num));
    assert(strcmp(num, "4,294,967,295") == 0);

    char smallNum[6];
    formatUintWithCommas(1000000u, smallNum, sizeof(smallNum));
    assert(strlen(smallNum) < sizeof(smallNum));
    assert(strcmp(smallNum, "10000") == 0);
    printf("[PASS] testUtf16LeMultiByteAndFormatting\n");
}

static void testCheckpointDiscoveryAndDemoExclusionEdgeCases() {
    std::string root = "/tmp/mtse_test_m4_disc_" + std::to_string((long)getpid());
    rmRf(root);
    std::string chkRoot = root + "/Checkpoint/saves";
    RawSaveFolder westRaw = makeSyntheticSave(false);
    RawSaveFolder jpRaw = makeSyntheticSave(true);

    // Valid title folder naming variations.
    writeSaveFolderToDisk(chkRoot + "/01B4E_Miitopia/s1", westRaw);
    writeSaveFolderToDisk(chkRoot + "/0x01b4f_eu/s2", westRaw);
    writeSaveFolderToDisk(chkRoot + "/0x01788_jp/s3", jpRaw);

    // Excluded variants: uppercase DEMO/CASTING, unrelated title, stray file.
    writeSaveFolderToDisk(chkRoot + "/0x01B4E MIITOPIA DEMO/slot1", westRaw);
    writeSaveFolderToDisk(chkRoot + "/0x01B4E CASTING CALL/slot1", westRaw);
    writeSaveFolderToDisk(chkRoot + "/0x008C3 Tomodachi Life/slot1", westRaw);
    mkdirRecursive(chkRoot);
    writeTextToFile(chkRoot + "/notes.txt", "stray file");

    std::vector<SaveSourceInfo> found;
    discoverCheckpointSourcesAt(chkRoot.c_str(), found);
    assert(found.size() == 3);
    assert(found[0].hintRegion == REGION_US && strcmp(found[0].subLabel, "s1") == 0);
    assert(found[1].hintRegion == REGION_JP && strcmp(found[1].subLabel, "s3") == 0);
    assert(found[2].hintRegion == REGION_EU && strcmp(found[2].subLabel, "s2") == 0);

    // Empty test_save folder must yield 0 sources.
    std::string emptyTest = root + "/mtse/test_save";
    mkdirRecursive(emptyTest);
    std::vector<SaveSourceInfo> testFound;
    discoverTestFolderAt(emptyTest.c_str(), testFound);
    assert(testFound.empty());

    rmRf(root);
    printf("[PASS] testCheckpointDiscoveryAndDemoExclusionEdgeCases\n");
}

static void testExpandedRefusalGatesAndTestFolderRegion() {
    // Corrupted map_flag CRC32
    {
        RawSaveFolder raw = makeSyntheticSave(false);
        raw.files[5].bytes[10] ^= 0x5Au;
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(strstr(sum.refusalReason, "map_flag") != nullptr);
        assert(strstr(sum.refusalReason, "CRC32") != nullptr);
    }
    // Corrupted stage_flag CRC32
    {
        RawSaveFolder raw = makeSyntheticSave(false);
        raw.files[6].bytes[10] ^= 0xA5u;
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(strstr(sum.refusalReason, "stage_flag") != nullptr);
        assert(strstr(sum.refusalReason, "CRC32") != nullptr);
    }
    // Truncated cottage.sav, quest.sav, hero.sav
    {
        RawSaveFolder raw = makeSyntheticSave(false);
        raw.files[3].bytes.resize(4);
        raw.files[3].size = 4;
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(strstr(sum.refusalReason, "cottage.sav") != nullptr);
    }
    {
        RawSaveFolder raw = makeSyntheticSave(false);
        raw.files[2].bytes.resize(4);
        raw.files[2].size = 4;
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(strstr(sum.refusalReason, "quest.sav") != nullptr);
    }
    {
        RawSaveFolder raw = makeSyntheticSave(false);
        raw.files[1].bytes.resize(100);
        raw.files[1].size = 100;
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(strstr(sum.refusalReason, "hero.sav") != nullptr);
    }
    // Occupied slot with invalid jobId (20)
    {
        RawSaveFolder raw = makeSyntheticSave(false, 0, 1u);
        raw.files[1].bytes[0xC6u] = 20u;
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(!sum.valid);
    }
    // Occupied slot with EXP above MIITOPIA_MAX_EXP
    {
        RawSaveFolder raw = makeSyntheticSave(false, 0, 1u);
        writeU32LE(raw.files[1].bytes, 0xD8u, MIITOPIA_MAX_EXP + 1u);
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(!sum.valid);
    }
    // 0 occupied slots with corrupt non-0/non-0xFF jobId in slot 0
    {
        RawSaveFolder raw = makeSyntheticSave(false, 0, 0u);
        raw.files[1].bytes[0xC6u] = 7u;
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, sum));
        assert(!sum.valid);
    }
    // test_save JP autodetect stays read-only
    {
        RawSaveFolder jpRaw = makeSyntheticSave(true, 0, 3u);
        MiitopiaSaveSummary sum;
        assert(validateAndParseSave(jpRaw, REGION_UNKNOWN, SOURCE_TEST_FOLDER, sum));
        assert(sum.detectedRegion == REGION_JP);
        assert(!sum.regionWriteSupported);
    }
    // test_save ambiguous tie (0 occupied slots valid in both layouts)
    {
        RawSaveFolder blankRaw = makeSyntheticSave(false, 0, 0u);
        MiitopiaSaveSummary sum;
        assert(!validateAndParseSave(blankRaw, REGION_UNKNOWN, SOURCE_TEST_FOLDER, sum));
        assert(strstr(sum.refusalReason, "Ambiguous") != nullptr);
    }
    printf("[PASS] testExpandedRefusalGatesAndTestFolderRegion\n");
}

static void testCrossRegionRestoreAndBackupSorting() {
    assert(areRegionsCompatibleForRestore(REGION_US, REGION_US, SOURCE_SD_DIGITAL));
    assert(areRegionsCompatibleForRestore(REGION_EU, REGION_EU, SOURCE_SD_DIGITAL));
    assert(!areRegionsCompatibleForRestore(REGION_US, REGION_EU, SOURCE_SD_DIGITAL));
    assert(!areRegionsCompatibleForRestore(REGION_EU, REGION_US, SOURCE_SD_DIGITAL));
    assert(!areRegionsCompatibleForRestore(REGION_JP, REGION_US, SOURCE_SD_DIGITAL));
    assert(!areRegionsCompatibleForRestore(REGION_US, REGION_JP, SOURCE_SD_DIGITAL));
    assert(!areRegionsCompatibleForRestore(REGION_UNKNOWN, REGION_US, SOURCE_SD_DIGITAL));
    assert(areRegionsCompatibleForRestore(REGION_US, REGION_US_OR_EU, SOURCE_TEST_FOLDER));
    assert(areRegionsCompatibleForRestore(REGION_EU, REGION_US_OR_EU, SOURCE_TEST_FOLDER));
    assert(!areRegionsCompatibleForRestore(REGION_JP, REGION_US_OR_EU, SOURCE_TEST_FOLDER));

    std::string root = "/tmp/mtse_test_m4_xreg_" + std::to_string((long)getpid());
    rmRf(root);
    MtseStoragePaths paths = makeMtsePaths(root + "/mtse");

    SaveSourceInfo cartUs = makeDiskSource(SOURCE_CARTRIDGE, REGION_US, "Cartridge (US)", "c", "");
    SaveSourceInfo sdEu   = makeDiskSource(SOURCE_SD_DIGITAL, REGION_EU, "SD Digital (EU)", "s", "");
    SaveSourceInfo chkUs  = makeDiskSource(SOURCE_CHECKPOINT, REGION_US, "Checkpoint (US)", "slot 1.a", root + "/us");
    SaveSourceInfo testS  = makeDiskSource(SOURCE_TEST_FOLDER, REGION_UNKNOWN, "Test Save Folder", "t", root + "/t");
    assert(makeSourceKey(cartUs, REGION_US) == "cart_US");
    assert(makeSourceKey(sdEu, REGION_EU) == "sd_EU");
    assert(makeSourceKey(chkUs, REGION_US) == "chk_US_slot_1_a");
    assert(makeSourceKey(testS, REGION_US_OR_EU) == "test_save");

    RawSaveFolder rawUs = makeSyntheticSave(false, 0, 3u);
    writeU32LE(rawUs.files[0].bytes, COMMON_OFF_GOLD, 1111u);
    writeSaveFolderToDisk(root + "/us", rawUs);
    MiitopiaSaveSummary sumUs;
    assert(validateAndParseSave(rawUs, REGION_US, SOURCE_CHECKPOINT, sumUs));

    BackupRecord bakUs;
    std::string err;
    assert(createWholeFolderBackup(paths, chkUs, rawUs, sumUs, bakUs, err));

    RawSaveFolder rawJp = makeSyntheticSave(true, 0, 3u);
    MiitopiaSaveSummary sumJp;
    assert(validateAndParseSave(rawJp, REGION_JP, SOURCE_CHECKPOINT, sumJp));
    SaveSourceInfo chkJp = makeDiskSource(SOURCE_CHECKPOINT, REGION_JP, "Checkpoint (JP)", "j1", root + "/jp");
    BackupRecord bakJp;
    assert(createWholeFolderBackup(paths, chkJp, rawJp, sumJp, bakJp, err));

    // Cross-region restores must all refuse and keep target bytes untouched.
    std::string euDir = root + "/eu";
    RawSaveFolder rawEu = makeSyntheticSave(false, 0, 3u);
    writeU32LE(rawEu.files[0].bytes, COMMON_OFF_GOLD, 2222u);
    writeSaveFolderToDisk(euDir, rawEu);
    SaveSourceInfo chkEu = makeDiskSource(SOURCE_CHECKPOINT, REGION_EU, "Checkpoint (EU)", "e1", euDir);
    MiitopiaSaveSummary sumEu;
    assert(validateAndParseSave(rawEu, REGION_EU, SOURCE_CHECKPOINT, sumEu));
    BackupRecord bakEu;
    assert(createWholeFolderBackup(paths, chkEu, rawEu, sumEu, bakEu, err));

    assert(!restoreFromBackup(paths, chkEu, REGION_EU, bakUs).ok);
    assert(!restoreFromBackup(paths, chkUs, REGION_US, bakEu).ok);
    assert(!restoreFromBackup(paths, chkUs, REGION_US, bakJp).ok);
    assert(!restoreFromBackup(paths, chkJp, REGION_JP, bakUs).ok);

    RawSaveFolder euAfter;
    assert(loadRawSaveFromDir(euDir.c_str(), euAfter));
    assert(foldersByteEqual(euAfter, rawEu));

    // Multi-timestamp sorting across distinct manifest timestamps.
    MtseStoragePaths sortPaths = makeMtsePaths(root + "/sort_mtse");
    const char* stamps[3] = {"20261201_090000", "20261215_120000", "20261210_080000"};
    char hashes[MIITOPIA_FILE_COUNT][65];
    computeFolderSha256(rawUs, hashes);
    for (int s = 0; s < 3; s++) {
        std::string bdir = sortPaths.backupsDir + "/chk_US_s_" + stamps[s];
        mkdirRecursive(bdir);
        writeSaveFolderToDisk(bdir, rawUs);
        std::string m = "version=1\nsource_key=chk_US_s\nsource_type=2\nsource_label=Checkpoint (US)\n";
        m += "source_sublabel=s\nregion=" + std::to_string((int)REGION_US) + "\n";
        m += std::string("timestamp=") + stamps[s] + "\ninitial=0\n";
        for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
            m += "file" + std::to_string(i) + "_name=" + MIITOPIA_SAVE_FILES[i] + "\n";
            m += "file" + std::to_string(i) + "_size=" + std::to_string((unsigned long long)rawUs.files[i].bytes.size()) + "\n";
            m += "file" + std::to_string(i) + "_sha256=" + hashes[i] + "\n";
        }
        m += "complete=1\n";
        writeTextToFile(bdir + "/manifest.txt", m);
    }
    std::vector<BackupRecord> sorted;
    listCompatibleBackups(sortPaths, REGION_US, SOURCE_CHECKPOINT, sorted, nullptr);
    assert(sorted.size() == 3);
    assert(strcmp(sorted[0].timestamp, "20261215_120000") == 0);
    assert(strcmp(sorted[1].timestamp, "20261210_080000") == 0);
    assert(strcmp(sorted[2].timestamp, "20261201_090000") == 0);

    rmRf(root);
    printf("[PASS] testCrossRegionRestoreAndBackupSorting\n");
}

static void testRecoveryEdgeCasesAndAtomicSwapSafety() {
    std::string root = "/tmp/mtse_test_m4_rec_" + std::to_string((long)getpid());
    rmRf(root);
    MtseStoragePaths paths = makeMtsePaths(root + "/mtse");
    std::string saveDir = root + "/chk_save";

    RawSaveFolder baseRaw = makeSyntheticSave(false, 0, 3u);
    writeU32LE(baseRaw.files[0].bytes, COMMON_OFF_GOLD, 777u);
    writeSaveFolderToDisk(saveDir, baseRaw);
    SaveSourceInfo src = makeDiskSource(SOURCE_CHECKPOINT, REGION_US, "Checkpoint (US)", "r1", saveDir);
    std::vector<SaveSourceInfo> sources;
    sources.push_back(src);
    MiitopiaSaveSummary baseSum;
    assert(validateAndParseSave(baseRaw, REGION_US, SOURCE_CHECKPOINT, baseSum));

    // Create a valid backup so orphan .mtse.prev recovery can find it.
    BackupRecord validBak;
    std::string err;
    assert(createWholeFolderBackup(paths, src, baseRaw, baseSum, validBak, err));

    // 1. Orphan .mtse.prev with no pending_tx.txt -> RECOVERY_PARTIAL_MISMATCH + links backup.
    writeTextToFile(saveDir + "/common.sav.mtse.prev", "old");
    PendingTransaction tx;
    assert(inspectPendingTransaction(paths, sources, tx));
    assert(tx.diagnosis == RECOVERY_PARTIAL_MISMATCH);
    assert(tx.hasTempFiles && tx.backupValid);
    assert(tx.backupDir == validBak.fullPath);
    assert(cleanupPendingTransaction(paths, tx));

    // 2. Corrupt/truncated pending_tx.txt -> parseOk=false and RECOVERY_PARTIAL_MISMATCH.
    assert(ensureDirTree(paths.rootDir));
    writeTextToFile(paths.pendingTxPath, "version=1\noperation=EDIT\n");
    assert(inspectPendingTransaction(paths, sources, tx));
    assert(tx.exists && !tx.parseOk && tx.diagnosis == RECOVERY_PARTIAL_MISMATCH);
    assert(remove(paths.pendingTxPath.c_str()) == 0);

    // 3. Deleted or tampered active session backup forces ensureSessionBackup to create a fresh one.
    bool sesFlag = false;
    std::string sesDir;
    BackupRecord ses1, ses2, ses3;
    assert(ensureSessionBackup(paths, src, baseRaw, baseSum, sesFlag, sesDir, ses1, err));
    rmRf(ses1.fullPath);
    assert(ensureSessionBackup(paths, src, baseRaw, baseSum, sesFlag, sesDir, ses2, err));
    RawSaveFolder sesLoaded;
    assert(ses2.complete && verifyBackupFolder(ses2, sesLoaded, err));

    // Tamper with ses2 on disk so it stays present; next ensureSessionBackup must roll to a new folder.
    std::vector<u8> sesTamper = baseRaw.files[0].bytes;
    sesTamper[0x24] ^= 0x22u;
    writeFileBytes(ses2.fullPath + "/common.sav", sesTamper);
    assert(ensureSessionBackup(paths, src, baseRaw, baseSum, sesFlag, sesDir, ses3, err));
    assert(ses3.fullPath != ses2.fullPath && ses3.complete);
    assert(verifyBackupFolder(ses3, sesLoaded, err));

    // 4. executeTransactionalSaveWrite refuses invalid payload or tampered backup with zero journal.
    RawSaveFolder badPayload = baseRaw;
    badPayload.files[0].bytes[0] ^= 0xFFu;
    TxResult badPayRes = executeTransactionalSaveWrite(paths, src, baseRaw, badPayload, ses3.fullPath, "EDIT", 0);
    assert(!badPayRes.ok && !badPayRes.journalLeftBehind);
    struct stat st;
    assert(stat(paths.pendingTxPath.c_str(), &st) != 0);

    std::vector<u8> tamperedBak = baseRaw.files[0].bytes;
    tamperedBak[0x24] ^= 0x11u;
    writeFileBytes(ses3.fullPath + "/common.sav", tamperedBak);
    TxResult badBakRes = executeTransactionalSaveWrite(paths, src, baseRaw, baseRaw, ses3.fullPath, "EDIT", 0);
    assert(!badBakRes.ok && !badBakRes.journalLeftBehind);
    assert(stat(paths.pendingTxPath.c_str(), &st) != 0);

    // 5. writeRawSaveToDirAtomic error paths leave target byte-identical.
    char expectedSha[MIITOPIA_FILE_COUNT][65];
    computeFolderSha256(baseRaw, expectedSha);
    assert(!writeRawSaveToDirAtomic(saveDir.c_str(), baseRaw, expectedSha, err, 9));
    assert(!writeRawSaveToDirAtomic((root + "/missing_dir").c_str(), baseRaw, expectedSha, err, 0));
    char wrongSha[MIITOPIA_FILE_COUNT][65];
    computeFolderSha256(baseRaw, wrongSha);
    wrongSha[0][0] = (wrongSha[0][0] == '0') ? '1' : '0';
    assert(!writeRawSaveToDirAtomic(saveDir.c_str(), baseRaw, wrongSha, err, 0));

    RawSaveFolder afterErrors;
    assert(loadRawSaveFromDir(saveDir.c_str(), afterErrors));
    assert(foldersByteEqual(afterErrors, baseRaw));

    rmRf(root);
    printf("[PASS] testRecoveryEdgeCasesAndAtomicSwapSafety\n");
}

static void testUiListNavAndTouchHitTesting() {
    // Empty list resets cursor and scroll.
    int cur = 5, scr = 3;
    adjustListNav(KEY_DDOWN, 0, cur, scr);
    assert(cur == 0 && scr == 0);

    // Wrap-around top and bottom on 12 items (> MAX_VISIBLE_ROWS == 9).
    cur = 0; scr = 0;
    adjustListNav(KEY_DUP, 12, cur, scr);
    assert(cur == 11 && scr == 3);
    adjustListNav(KEY_DDOWN, 12, cur, scr);
    assert(cur == 0 && scr == 0);

    // Scrolling forward tracks cursor past row 8.
    for (int i = 0; i < 10; i++) {
        adjustListNav(KEY_DDOWN, 12, cur, scr);
    }
    assert(cur == 10 && scr == 2);

    // Clamping when list shrinks below current cursor.
    adjustListNav(0, 4, cur, scr);
    assert(cur == 3 && scr == 2);
    adjustListNav(KEY_DUP, 4, cur, scr);
    assert(cur == 2 && scr == 2);
    adjustListNav(KEY_DUP, 4, cur, scr);
    assert(cur == 1 && scr == 1);

    // Touch button hit-testing: interior, inclusive min edges, exclusive max edges, miss.
    TouchButton btns[2] = {
        {10.0f, 180.0f, 60.0f, 36.0f, 0x01u, "A", 0, 0, 0},
        {80.0f, 180.0f, 60.0f, 36.0f, 0x02u, "B", 0, 0, 0}
    };
    touchPosition tp;
    tp = {30, 195};  assert(hitTestTouchButtons(tp, btns, 2) == 0x01u);
    tp = {10, 180};  assert(hitTestTouchButtons(tp, btns, 2) == 0x01u);
    tp = {69, 215};  assert(hitTestTouchButtons(tp, btns, 2) == 0x01u);
    tp = {70, 195};  assert(hitTestTouchButtons(tp, btns, 2) == 0u);
    tp = {30, 216};  assert(hitTestTouchButtons(tp, btns, 2) == 0u);
    tp = {80, 180};  assert(hitTestTouchButtons(tp, btns, 2) == 0x02u);
    tp = {140, 195}; assert(hitTestTouchButtons(tp, btns, 2) == 0u);
    tp = {0, 0};     assert(hitTestTouchButtons(tp, btns, 2) == 0u);
    printf("[PASS] testUiListNavAndTouchHitTesting\n");
}

static void testM5AConsumablesReadOnlyParsingAndInspectLog() {
    RawSaveFolder raw = makeSyntheticSave(false);
    // Populate sprinkles: HP=20, MP=10, Life=1, Slot3=5, Slot4=99 (>5 normal cap), unlock=3
    writeU16LE(raw.files[0].bytes, COMMON_OFF_SPRINKLES_START + 0u, 20u);
    writeU16LE(raw.files[0].bytes, COMMON_OFF_SPRINKLES_START + 2u, 10u);
    writeU16LE(raw.files[0].bytes, COMMON_OFF_SPRINKLES_START + 4u, 1u);
    writeU16LE(raw.files[0].bytes, COMMON_OFF_SPRINKLES_START + 6u, 5u);
    writeU16LE(raw.files[0].bytes, COMMON_OFF_SPRINKLES_START + 8u, 99u);
    raw.files[0].bytes[COMMON_OFF_SPRINKLE_UNLOCK] = 3u;

    // Populate grub: slot 0 = 1, slot 42 = 9, slot 195 = 120 (>99 cap)
    raw.files[0].bytes[COMMON_OFF_GRUB_START + 0u]   = 1u;
    raw.files[0].bytes[COMMON_OFF_GRUB_START + 42u]  = 9u;
    raw.files[0].bytes[COMMON_OFF_GRUB_START + 195u] = 120u;
    raw.files[0].bytes[COMMON_OFF_GRUB_CATALOG + 0u] = 0x45u;
    raw.files[0].bytes[COMMON_OFF_GRUB_CATALOG + 1u] = 0x17u;

    MiitopiaSaveSummary summary;
    assert(validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, summary));
    assert(summary.sprinkles[0] == 20u && !summary.sprinkleAboveGameCap[0]);
    assert(summary.sprinkles[1] == 10u && !summary.sprinkleAboveGameCap[1]);
    assert(summary.sprinkles[2] == 1u  && !summary.sprinkleAboveGameCap[2]);
    assert(summary.sprinkles[3] == 5u  && !summary.sprinkleAboveGameCap[3]);
    assert(summary.sprinkles[4] == 99u && summary.sprinkleAboveGameCap[4]);
    assert(summary.sprinkleUnlockByte == 3u);

    assert(summary.ownedGrubTypes == 3);
    assert(summary.grub[0] == 1u);
    assert(summary.grub[42] == 9u);
    assert(summary.grub[195] == 120u);
    assert(summary.anyGrubAboveGameCap);

    SaveSourceInfo src;
    memset(&src, 0, sizeof(src));
    src.type = SOURCE_SD_DIGITAL;
    src.hintRegion = REGION_US;
    src.titleLowId = MIITOPIA_TITLE_LOW_US;
    snprintf(src.displayLabel, sizeof(src.displayLabel), "SD Digital (US)");
    snprintf(src.subLabel, sizeof(src.subLabel), "00040000001B4E00");

    std::string report = formatInspectReport(src, raw, summary);
    assert(report.find("--- Sprinkles (common.sav 0x00F4..0x00FD") != std::string::npos);
    assert(report.find("Unlock Byte (0x0100)         : 0x03 (3) [read-only]") != std::string::npos);
    assert(report.find("Shield Sprinkles (0x00FC)    : 99 [>normal cap]") != std::string::npos);
    assert(report.find("Owned Types: 3 / 196 [some >99 cap]") != std::string::npos);
    assert(report.find("[  0] 0x002C Slime Jelly") != std::string::npos);
    assert(report.find("[195] 0x00EF Grilled Mahimahi") != std::string::npos);
    assert(report.find(": 120 [>99 cap]") != std::string::npos);
    assert(report.find("Catalog Bitmask (0x0218..0x0231, read-only): 45 17") != std::string::npos);
    printf("[PASS] testM5AConsumablesReadOnlyParsingAndInspectLog\n");
}

static void testM5SprinkleBatchSteppingCapsAndOverCap() {
    RawSaveFolder raw = makeSyntheticSave(false);
    writeU16LE(raw.files[0].bytes, COMMON_OFF_SPRINKLES_START + 0u, 20u);  // HP
    writeU16LE(raw.files[0].bytes, COMMON_OFF_SPRINKLES_START + 2u, 10u);  // MP
    writeU16LE(raw.files[0].bytes, COMMON_OFF_SPRINKLES_START + 4u, 1u);   // Life
    writeU16LE(raw.files[0].bytes, COMMON_OFF_SPRINKLES_START + 6u, 5u);   // Hyper
    writeU16LE(raw.files[0].bytes, COMMON_OFF_SPRINKLES_START + 8u, 99u);  // Shield (>5 cap)
    raw.files[0].bytes[COMMON_OFF_SPRINKLE_UNLOCK] = 3u;

    MiitopiaSaveSummary summary;
    assert(validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, summary));
    SprinkleEditSession edit = initSprinkleEditSession(summary);
    assert(edit.unlockByteReadOnly == 3u);
    assert(!canConfirmSprinkleEdit(edit));
    assert(edit.originalAboveCap[4] && edit.stagedValues[4] == 99u);

    // Stepping HP up and past cap clamps to 999
    stepSprinkleEdit(edit, 0, 2000);
    assert(edit.stagedValues[0] == MAX_SPRINKLE_HP && edit.modified[0]);
    // Stepping MP down below 0 clamps to 0
    stepSprinkleEdit(edit, 1, -50);
    assert(edit.stagedValues[1] == 0u && edit.modified[1]);
    // Stepping over-cap Shield clamps into 0..5 range
    stepSprinkleEdit(edit, 4, 1);
    assert(edit.stagedValues[4] == MAX_SPRINKLE_SHIELD && edit.modified[4]);
    assert(countModifiedSprinkles(edit) == 3);
    assert(canConfirmSprinkleEdit(edit));

    // Revert single item and all items
    revertSprinkleEdit(edit, 4);
    assert(edit.stagedValues[4] == 99u && !edit.modified[4]);
    assert(countModifiedSprinkles(edit) == 2);
    revertAllSprinkleEdits(edit);
    assert(countModifiedSprinkles(edit) == 0);
    assert(!canConfirmSprinkleEdit(edit));
    printf("[PASS] testM5SprinkleBatchSteppingCapsAndOverCap\n");
}

static void testM5SprinkleBatchApplyAndCommitEndToEnd() {
    std::string root = "/tmp/mtse_test_m5_sprinkle_" + std::to_string((long)getpid());
    rmRf(root);
    MtseStoragePaths paths = makeMtsePaths(root + "/mtse");
    std::string saveDir = root + "/cp_save";

    RawSaveFolder baseRaw = makeSyntheticSave(false);
    writeU16LE(baseRaw.files[0].bytes, COMMON_OFF_SPRINKLES_START + 0u, 20u);
    writeU16LE(baseRaw.files[0].bytes, COMMON_OFF_SPRINKLES_START + 2u, 10u);
    writeU16LE(baseRaw.files[0].bytes, COMMON_OFF_SPRINKLES_START + 4u, 0u);
    writeU16LE(baseRaw.files[0].bytes, COMMON_OFF_SPRINKLES_START + 6u, 2u);
    writeU16LE(baseRaw.files[0].bytes, COMMON_OFF_SPRINKLES_START + 8u, 3u);
    baseRaw.files[0].bytes[COMMON_OFF_SPRINKLE_UNLOCK] = 2u;
    writeSaveFolderToDisk(saveDir, baseRaw);

    SaveSourceInfo target = makeDiskSource(SOURCE_CHECKPOINT, REGION_US,
                                           "Checkpoint (US)", "M5Sprinkle", saveDir);
    MiitopiaSaveSummary summary;
    assert(validateAndParseSave(baseRaw, REGION_US, SOURCE_CHECKPOINT, summary));

    SprinkleEditSession edit = initSprinkleEditSession(summary);
    setSprinkleEditMax(edit, 0); // HP -> 999
    setSprinkleEditMax(edit, 2); // Life -> 1
    setSprinkleEditMax(edit, 4); // Shield -> 5

    // Verify applySprinkleBatchToRaw touches ONLY changed sprinkle u16s, never 0x0100 or other 6 files
    RawSaveFolder patched;
    std::string err;
    assert(applySprinkleBatchToRaw(baseRaw, edit, patched, err));
    for (int f = 1; f < MIITOPIA_FILE_COUNT; f++) {
        assert(patched.files[f].bytes == baseRaw.files[f].bytes);
    }
    assert(patched.files[0].bytes[COMMON_OFF_SPRINKLE_UNLOCK] == 2u);
    assert(readU16LE(patched.files[0].bytes, COMMON_OFF_SPRINKLES_START + 0u) == 999u);
    assert(readU16LE(patched.files[0].bytes, COMMON_OFF_SPRINKLES_START + 2u) == 10u);
    assert(readU16LE(patched.files[0].bytes, COMMON_OFF_SPRINKLES_START + 4u) == 1u);
    assert(readU16LE(patched.files[0].bytes, COMMON_OFF_SPRINKLES_START + 6u) == 2u);
    assert(readU16LE(patched.files[0].bytes, COMMON_OFF_SPRINKLES_START + 8u) == 5u);

    // Commit end-to-end with auto-backup & 7/7 SHA-256 verification
    bool sessBak = false;
    std::string sessBakDir;
    bool createdBak = false;
    std::string bakName;
    TxResult tx = commitSprinkleBatchEdit(paths, target, baseRaw, summary, edit,
                                          sessBak, sessBakDir, createdBak, bakName);
    assert(tx.ok && tx.verifiedCount == MIITOPIA_FILE_COUNT && createdBak && sessBak);

    RawSaveFolder onDisk;
    assert(loadRawSaveFromDir(saveDir.c_str(), onDisk));
    assert(foldersByteEqual(onDisk, patched));

    // JP read-only refusal leaves files untouched
    MiitopiaSaveSummary jpSum = summary;
    jpSum.detectedRegion = REGION_JP;
    jpSum.regionWriteSupported = false;
    TxResult jpTx = commitSprinkleBatchEdit(paths, target, baseRaw, jpSum, edit,
                                            sessBak, sessBakDir, createdBak, bakName);
    assert(!jpTx.ok);

    rmRf(root);
    printf("[PASS] testM5SprinkleBatchApplyAndCommitEndToEnd\n");
}

static void testM5GrubNameTableCompletenessAndHardwareAnchors() {
    for (int i = 0; i < MIITOPIA_GRUB_COUNT; i++) {
        const char* nm = getGrubName(i);
        assert(nm != nullptr && nm[0] != '\0');
        assert(strcmp(nm, "Unknown Grub") != 0);
        for (const char* p = nm; *p; p++) {
            assert((unsigned char)(*p) >= 32u && (unsigned char)(*p) <= 126u);
        }
    }
    assert(strcmp(getGrubName(-1), "Unknown Grub") == 0);
    assert(strcmp(getGrubName(MIITOPIA_GRUB_COUNT), "Unknown Grub") == 0);

    // Hardware spot-check anchors verified from US 3DS Dish.csv + grubmax/grublow diff
    assert(strcmp(getGrubName(0),   "Slime Jelly") == 0);
    assert(strcmp(getGrubName(3),   "Golem Steak") == 0);
    assert(strcmp(getGrubName(4),   "Golem Steak *") == 0);
    assert(strcmp(getGrubName(6),   "Goblin Ham") == 0);
    assert(strcmp(getGrubName(9),   "Butterfly Honey") == 0);
    assert(strcmp(getGrubName(157), "Snurp Radish") == 0);
    assert(strcmp(getGrubName(158), "Snurp Radish *") == 0);
    assert(strcmp(getGrubName(159), "Snurp Radish **") == 0);
    assert(strcmp(getGrubName(195), "Grilled Mahimahi") == 0);
    printf("[PASS] testM5GrubNameTableCompletenessAndHardwareAnchors\n");
}

static void testM5GrubBatchFiltersSteppingAndOverCap() {
    RawSaveFolder raw = makeSyntheticSave(false);
    raw.files[0].bytes[COMMON_OFF_GRUB_START + 3u]   = 8u;
    raw.files[0].bytes[COMMON_OFF_GRUB_START + 158u] = 5u;
    raw.files[0].bytes[COMMON_OFF_GRUB_START + 195u] = 150u; // pre-existing >99 cap

    MiitopiaSaveSummary summary;
    assert(validateAndParseSave(raw, REGION_US, SOURCE_SD_DIGITAL, summary));
    GrubEditSession edit = initGrubEditSession(summary);
    assert(!canConfirmGrubEdit(edit));
    assert(edit.originalAboveCap[195] && edit.stagedValues[195] == 150u);

    std::vector<int> idxs;
    buildFilteredGrubIndices(edit, GRUB_FILTER_ALL, idxs);
    assert((int)idxs.size() == MIITOPIA_GRUB_COUNT);
    buildFilteredGrubIndices(edit, GRUB_FILTER_OWNED, idxs);
    assert(idxs.size() == 3u && idxs[0] == 3 && idxs[1] == 158 && idxs[2] == 195);
    buildFilteredGrubIndices(edit, GRUB_FILTER_MODIFIED, idxs);
    assert(idxs.empty());

    stepGrubEdit(edit, 6, 1);      // Goblin Ham: 0 -> 1
    setGrubEditMax(edit, 158);     // Snurp Radish *: 5 -> 99
    stepGrubEdit(edit, 195, -1);   // Over-cap 150 clamps down to 99
    assert(edit.stagedValues[195] == MAX_GRUB_QTY);
    assert(countModifiedGrub(edit) == 3);
    assert(canConfirmGrubEdit(edit));

    buildFilteredGrubIndices(edit, GRUB_FILTER_MODIFIED, idxs);
    assert(idxs.size() == 3u && idxs[0] == 6 && idxs[1] == 158 && idxs[2] == 195);

    revertGrubEdit(edit, 195);
    assert(edit.stagedValues[195] == 150u && !edit.modified[195]);
    assert(countModifiedGrub(edit) == 2);
    printf("[PASS] testM5GrubBatchFiltersSteppingAndOverCap\n");
}

static void testM5GrubBatchApplyAndCommitRoundTrip() {
    std::string root = "/tmp/mtse_test_m5_grub_" + std::to_string((long)getpid());
    rmRf(root);
    MtseStoragePaths paths = makeMtsePaths(root + "/mtse");
    std::string saveDir = root + "/cp_save";

    RawSaveFolder baseRaw = makeSyntheticSave(false);
    baseRaw.files[0].bytes[COMMON_OFF_GRUB_START + 3u] = 8u;
    baseRaw.files[0].bytes[COMMON_OFF_GRUB_CATALOG + 0u] = 0xAAu;
    baseRaw.files[0].bytes[COMMON_OFF_GRUB_CATALOG + 1u] = 0x55u;
    writeSaveFolderToDisk(saveDir, baseRaw);

    SaveSourceInfo target = makeDiskSource(SOURCE_CHECKPOINT, REGION_US,
                                           "Checkpoint (US)", "M5Grub", saveDir);
    MiitopiaSaveSummary summary;
    assert(validateAndParseSave(baseRaw, REGION_US, SOURCE_CHECKPOINT, summary));

    GrubEditSession edit = initGrubEditSession(summary);
    setGrubEditMax(edit, 3);    // Golem Steak -> 99
    stepGrubEdit(edit, 159, 5); // Snurp Radish ** -> 5

    bool sessBak = false;
    std::string sessBakDir;
    bool createdBak = false;
    std::string bakName;
    TxResult tx = commitGrubBatchEdit(paths, target, baseRaw, summary, edit,
                                      sessBak, sessBakDir, createdBak, bakName);
    assert(tx.ok && tx.verifiedCount == MIITOPIA_FILE_COUNT && createdBak);

    RawSaveFolder afterWrite;
    assert(loadRawSaveFromDir(saveDir.c_str(), afterWrite));
    assert(afterWrite.files[0].bytes[COMMON_OFF_GRUB_START + 3u] == 99u);
    assert(afterWrite.files[0].bytes[COMMON_OFF_GRUB_START + 159u] == 5u);
    // Catalog bitmask and other 6 files must remain byte-identical
    assert(afterWrite.files[0].bytes[COMMON_OFF_GRUB_CATALOG + 0u] == 0xAAu);
    assert(afterWrite.files[0].bytes[COMMON_OFF_GRUB_CATALOG + 1u] == 0x55u);
    for (int f = 1; f < MIITOPIA_FILE_COUNT; f++) {
        assert(afterWrite.files[f].bytes == baseRaw.files[f].bytes);
    }

    // Restore from the auto-created backup and verify exact pre-edit byte identity
    BackupRecord bakRec;
    assert(loadBackupManifest(sessBakDir, bakRec));
    TxResult rest = restoreFromBackup(paths, target, REGION_US, bakRec);
    assert(rest.ok && rest.verifiedCount == MIITOPIA_FILE_COUNT);

    RawSaveFolder afterRestore;
    assert(loadRawSaveFromDir(saveDir.c_str(), afterRestore));
    assert(foldersByteEqual(afterRestore, baseRaw));

    rmRf(root);
    printf("[PASS] testM5GrubBatchApplyAndCommitRoundTrip\n");
}

static void testM6aUtf8ToUtf16leRoundTripAndClamping() {
    u8 buf[HERO_NAME_MAX_CHARS * 2u];
    char out[40];

    // ASCII round-trip + zero-padding remainder
    memset(buf, 0xFF, sizeof(buf));
    size_t n = utf8ToUtf16le(buf, HERO_NAME_MAX_CHARS, "Yoshi");
    assert(n == 5);
    for (size_t i = 10; i < sizeof(buf); i++) {
        assert(buf[i] == 0);
    }
    utf16leToUtf8(out, sizeof(out), buf, HERO_NAME_MAX_CHARS);
    assert(strcmp(out, "Yoshi") == 0);

    // Accented + 3-byte Japanese round-trip
    n = utf8ToUtf16le(buf, HERO_NAME_MAX_CHARS, "Caf\xC3\xA9\xE3\x83\x9F");
    assert(n == 5);
    utf16leToUtf8(out, sizeof(out), buf, HERO_NAME_MAX_CHARS);
    assert(strcmp(out, "Caf\xC3\xA9\xE3\x83\x9F") == 0);

    // Clamping at 10 chars
    n = utf8ToUtf16le(buf, HERO_NAME_MAX_CHARS, "1234567890ABCDEF");
    assert(n == HERO_NAME_MAX_CHARS);
    utf16leToUtf8(out, sizeof(out), buf, HERO_NAME_MAX_CHARS);
    assert(strcmp(out, "1234567890") == 0);

    // Non-BMP 4-byte emoji skipped cleanly
    n = utf8ToUtf16le(buf, HERO_NAME_MAX_CHARS, "Hi\xF0\x9F\x98\x80!");
    assert(n == 3);
    utf16leToUtf8(out, sizeof(out), buf, HERO_NAME_MAX_CHARS);
    assert(strcmp(out, "Hi!") == 0);

    // Empty string writes 0 code units and zeroes buffer
    memset(buf, 0xAA, sizeof(buf));
    assert(utf8ToUtf16le(buf, HERO_NAME_MAX_CHARS, "") == 0);
    for (size_t i = 0; i < sizeof(buf); i++) assert(buf[i] == 0);

    printf("[PASS] testM6aUtf8ToUtf16leRoundTripAndClamping\n");
}

static void testM6aFoodExpTableAndLevelThresholds() {
    assert(foodBonusToExp(0) == 0u);
    assert(foodBonusToExp(1) == 30u);
    assert(foodBonusToExp(10) == 300u);
    assert(foodBonusToExp(20) == 700u);
    assert(foodBonusToExp(30) == 1300u);
    assert(foodBonusToExp(40) == 2100u);
    assert(foodBonusToExp(99) == 8000u);
    assert(foodBonusToExp(255) == 8000u);

    assert(foodExpToBonus(0u) == 0u);
    assert(foodExpToBonus(29u) == 0u);
    assert(foodExpToBonus(30u) == 1u);
    assert(foodExpToBonus(2142u) == 40u);
    assert(foodExpToBonus(7999u) == 98u);
    assert(foodExpToBonus(8000u) == 99u);
    assert(foodExpToBonus(99999u) == 99u);

    for (u8 b = 0; b <= MAX_FOOD_BONUS; b++) {
        assert(foodExpToBonus(foodBonusToExp(b)) == b);
    }

    assert(levelToExp(0) == 0u);
    assert(levelToExp(1) == 0u);
    assert(levelToExp(50) == MIITOPIA_MAX_EXP);
    assert(levelToExp(99) == MIITOPIA_MAX_EXP);
    for (u8 lv = 1; lv <= MAX_HERO_LEVEL; lv++) {
        assert(expToLevel(levelToExp(lv)) == lv);
    }

    for (u8 p = 0; p < (u8)MIITOPIA_PERSONALITY_COUNT; p++) {
        assert(strcmp(getPersonalityName(p), "Unknown") != 0);
    }
    assert(strcmp(getPersonalityName(7), "Unknown") == 0);

    printf("[PASS] testM6aFoodExpTableAndLevelThresholds\n");
}

static void testM6aHeroEditSessionStagingRevertAndTravelerGuard() {
    RawSaveFolder raw = makeSyntheticSave(false);
    // Slot 0: Pop Star (M) jobId=4, partial EXP=2087 (Lv 8), Pers=2 (Laid-back),
    // Food HP=2142 (+40 with +42 partial), MP=300 (+10)
    raw.files[1].bytes[HERO_OFF_WEST_PERSONALITY] = 2u;
    raw.files[1].bytes[HERO_OFF_WEST_JOB] = 4u;
    writeU32LE(raw.files[1].bytes, HERO_OFF_WEST_EXP + 4u * 4u, 2087u);
    writeU32LE(raw.files[1].bytes, HERO_OFF_WEST_FOOD + 0u * 4u, 2142u);
    writeU32LE(raw.files[1].bytes, HERO_OFF_WEST_FOOD + 1u * 4u, 300u);

    // Slot 1: Traveler (0xFF)
    const u32 s1 = HERO_STRIDE_WEST;
    raw.files[1].bytes[s1 + HERO_OFF_WEST_JOB] = 0xFFu;
    raw.files[1].bytes[s1 + 0x08u] = 0x11u; // non-zero CFSD so slot is occupied

    MiitopiaSaveSummary sum;
    assert(validateAndParseSave(raw, REGION_US, SOURCE_CHECKPOINT, sum));
    assert(sum.party[0].personalityId == 2u);
    assert(strcmp(sum.party[0].personalityName, "Laid-back") == 0);
    assert(sum.party[0].level == 8u);
    assert(sum.party[0].foodBonus[0] == 40u);
    assert(sum.party[0].foodBonus[1] == 10u);

    HeroMiiEditSession edit = initHeroMiiEditSession(0, sum);
    assert(edit.levelEditable);
    assert(!canConfirmHeroEdit(edit));

    // Empty name rejected; valid name accepted; empty war cry accepted (different from "Let us go!")
    assert(!setHeroEditName(edit, ""));
    assert(setHeroEditName(edit, "HeroMax"));
    assert(edit.nameModified);
    setHeroEditWarCry(edit, "Charge!");
    assert(edit.warCryModified);
    setHeroEditWarCry(edit, "");
    assert(edit.warCryModified);
    setHeroEditWarCry(edit, "Let us go!");
    assert(!edit.warCryModified); // matches original war cry

    // Personality wraps 0..6
    stepHeroEditPersonality(edit, -3); // 2 -> 6 (Cautious)
    assert(edit.stagedPersonality == 6u && edit.personalityModified);
    stepHeroEditPersonality(edit, 1);  // 6 -> 0 (Kind)
    assert(edit.stagedPersonality == 0u);

    // Level stepping and revert restores exact partial EXP (2087)
    stepHeroEditLevel(edit, 10);
    assert(edit.stagedLevel == 18u && edit.stagedActiveExp == levelToExp(18u) && edit.levelModified);
    stepHeroEditLevel(edit, -10);
    assert(edit.stagedLevel == 8u && edit.stagedActiveExp == 2087u && !edit.levelModified);
    setHeroEditLevelMax(edit);
    assert(edit.stagedLevel == 50u && edit.stagedActiveExp == MIITOPIA_MAX_EXP && edit.levelModified);

    // Food bonus stepping and revert restores exact partial Food EXP (2142)
    stepHeroEditFoodBonus(edit, 0, 5);
    assert(edit.stagedFoodBonus[0] == 45u && edit.stagedFoodExp[0] == 2600u && edit.foodModified[0]);
    stepHeroEditFoodBonus(edit, 0, -5);
    assert(edit.stagedFoodBonus[0] == 40u && edit.stagedFoodExp[0] == 2142u && !edit.foodModified[0]);
    setHeroEditFoodBonusMax(edit, 1);
    assert(edit.stagedFoodBonus[1] == 99u && edit.stagedFoodExp[1] == 8000u && edit.foodModified[1]);

    assert(countModifiedHeroFields(edit) == 4); // Name, Pers, Level, Food MP
    assert(canConfirmHeroEdit(edit));

    revertAllHeroEdits(edit);
    assert(countModifiedHeroFields(edit) == 0);
    assert(!canConfirmHeroEdit(edit));
    assert(edit.stagedActiveExp == 2087u);
    assert(edit.stagedFoodExp[0] == 2142u);

    // Traveler slot must disable level editing
    HeroMiiEditSession trav = initHeroMiiEditSession(1, sum);
    assert(!trav.levelEditable);
    stepHeroEditLevel(trav, 5);
    setHeroEditLevelMax(trav);
    assert(!trav.levelModified);

    printf("[PASS] testM6aHeroEditSessionStagingRevertAndTravelerGuard\n");
}

static void testM6aCommitHeroMiiEditEndToEndAndJpRefusal() {
    std::string root = "/tmp/mtse_test_m6a_commit_" + std::to_string((long)getpid());
    rmRf(root);
    MtseStoragePaths paths = makeMtsePaths(root + "/mtse");
    std::string saveDir = root + "/us_save";

    RawSaveFolder baseRaw = makeSyntheticSave(false);
    // Stamp recognizable CFSD bytes in slot 0 (+0x08..+0x67) and partial food EXP on HP
    for (u32 b = 0; b < 0x60u; b++) {
        baseRaw.files[1].bytes[0x08u + b] = (u8)(0x30u + (b & 0x3Fu));
    }
    baseRaw.files[1].bytes[HERO_OFF_WEST_PERSONALITY] = 1u; // Energetic
    baseRaw.files[1].bytes[HERO_OFF_WEST_JOB] = 4u;         // Pop Star (M)
    writeU32LE(baseRaw.files[1].bytes, HERO_OFF_WEST_EXP + 4u * 4u, 2087u);
    writeU32LE(baseRaw.files[1].bytes, HERO_OFF_WEST_FOOD + 0u * 4u, 2142u); // untouched HP
    writeU32LE(baseRaw.files[1].bytes, HERO_OFF_WEST_FOOD + 2u * 4u, 150u);  // Attack +5 -> will edit to +50
    writeSaveFolderToDisk(saveDir, baseRaw);

    SaveSourceInfo target = makeDiskSource(SOURCE_CHECKPOINT, REGION_US,
                                           "Checkpoint (US)", "M6a", saveDir);
    MiitopiaSaveSummary sum;
    assert(validateAndParseSave(baseRaw, REGION_US, SOURCE_CHECKPOINT, sum));

    HeroMiiEditSession edit = initHeroMiiEditSession(0, sum);
    assert(setHeroEditName(edit, "Yoshi"));
    setHeroEditWarCry(edit, "Let's go!");
    stepHeroEditPersonality(edit, 2); // 1 -> 3 (Cool)
    stepHeroEditLevel(edit, 12);      // 8 -> 20
    stepHeroEditFoodBonus(edit, 2, 45); // Attack +5 -> +50 (3100 EXP)

    bool sessBak = false;
    std::string sessBakDir;
    bool createdBak = false;
    std::string bakName;
    TxResult tx = commitHeroMiiEdit(paths, target, baseRaw, sum, edit,
                                    sessBak, sessBakDir, createdBak, bakName);
    assert(tx.ok && tx.verifiedCount == MIITOPIA_FILE_COUNT && createdBak);

    RawSaveFolder afterWrite;
    MiitopiaSaveSummary afterSum;
    assert(loadRawSaveFromDir(saveDir.c_str(), afterWrite));
    assert(validateAndParseSave(afterWrite, REGION_US, SOURCE_CHECKPOINT, afterSum));
    assert(strcmp(afterSum.party[0].nameUtf8, "Yoshi") == 0);
    assert(strcmp(afterSum.party[0].warCryUtf8, "Let's go!") == 0);
    assert(afterSum.party[0].personalityId == 3u);
    assert(afterSum.party[0].level == 20u);
    assert(afterSum.party[0].activeExp == levelToExp(20u));
    assert(afterSum.party[0].foodBonus[2] == 50u);
    assert(afterSum.party[0].foodExp[2] == 3100u);

    // Untouched HP food EXP (2142), CFSD block (+0x08..+0x67), and all other 6 files must be byte-identical
    assert(afterSum.party[0].foodExp[0] == 2142u);
    assert(memcmp(&afterWrite.files[1].bytes[0x08u], &baseRaw.files[1].bytes[0x08u], 0x60u) == 0);
    for (int f = 0; f < MIITOPIA_FILE_COUNT; f++) {
        if (f == 1) continue;
        assert(afterWrite.files[f].bytes == baseRaw.files[f].bytes);
    }

    // Restore from auto-created backup -> exact byte identity
    BackupRecord bakRec;
    assert(loadBackupManifest(sessBakDir, bakRec));
    TxResult rest = restoreFromBackup(paths, target, REGION_US, bakRec);
    assert(rest.ok && rest.verifiedCount == MIITOPIA_FILE_COUNT);
    RawSaveFolder afterRestore;
    assert(loadRawSaveFromDir(saveDir.c_str(), afterRestore));
    assert(foldersByteEqual(afterRestore, baseRaw));

    // JP save must be refused with zero side effects
    std::string jpDir = root + "/jp_save";
    MtseStoragePaths jpPaths = makeMtsePaths(root + "/mtse_jp");
    RawSaveFolder jpRaw = makeSyntheticSave(true);
    writeSaveFolderToDisk(jpDir, jpRaw);
    SaveSourceInfo jpSrc = makeDiskSource(SOURCE_CHECKPOINT, REGION_JP,
                                          "Checkpoint (JP)", "jp", jpDir);
    MiitopiaSaveSummary jpSum;
    assert(validateAndParseSave(jpRaw, REGION_JP, SOURCE_CHECKPOINT, jpSum));
    assert(!jpSum.regionWriteSupported);
    HeroMiiEditSession jpEdit = initHeroMiiEditSession(0, jpSum);
    setHeroEditName(jpEdit, "Blocked");
    bool jpBak = false;
    std::string jpBakDir;
    bool jpCreated = false;
    std::string jpBakName;
    TxResult jpTx = commitHeroMiiEdit(jpPaths, jpSrc, jpRaw, jpSum, jpEdit,
                                      jpBak, jpBakDir, jpCreated, jpBakName);
    assert(!jpTx.ok && !jpCreated);
    RawSaveFolder jpAfter;
    assert(loadRawSaveFromDir(jpDir.c_str(), jpAfter));
    assert(foldersByteEqual(jpAfter, jpRaw));

    rmRf(root);
    printf("[PASS] testM6aCommitHeroMiiEditEndToEndAndJpRefusal\n");
}

static void testM6bClassSwitchingZeroExpWarningAndPopStarSharedExp() {
    RawSaveFolder raw = makeSyntheticSave(false, 0, 6u);
    // Slot 0: Warrior (0) with 500 EXP (Lv.5), Pop Star EXP slot 4 has 1870 (Lv.8), Elf slot 13 has 0 EXP
    writeU32LE(raw.files[1].bytes, HERO_OFF_WEST_EXP + 0u * 4u, 500u);
    writeU32LE(raw.files[1].bytes, HERO_OFF_WEST_EXP + 4u * 4u, 1870u);
    writeU32LE(raw.files[1].bytes, HERO_OFF_WEST_EXP + 13u * 4u, 0u);

    MiitopiaSaveSummary sum;
    assert(validateAndParseSave(raw, REGION_US, SOURCE_CHECKPOINT, sum));

    // Slot 5 is Traveler (0xFF) -> jobEditable must be false
    HeroMiiEditSession trav = initHeroMiiEditSession(5, sum);
    assert(!trav.jobEditable);
    stepHeroEditJob(trav, 1);
    assert(!trav.jobModified && trav.stagedJobId == 0xFFu);

    // Slot 0: Warrior -> Pop Star (M) (4) has 1870 EXP -> switchedToZeroExpJob must be false
    HeroMiiEditSession edit = initHeroMiiEditSession(0, sum);
    assert(edit.jobEditable && edit.originalJobId == 0u);
    stepHeroEditJob(edit, 4); // 0 -> 4 Pop Star (M)
    assert(edit.stagedJobId == 4u && edit.jobModified);
    assert(!edit.switchedToZeroExpJob);
    assert(edit.stagedLevel == 8u && edit.stagedActiveExp == 1870u);

    // Pop Star (F) (5) shares EXP index 4 (1870 EXP, Lv.8)
    stepHeroEditJob(edit, 1); // 4 -> 5 Pop Star (F)
    assert(edit.stagedJobId == 5u && !edit.switchedToZeroExpJob);
    assert(edit.stagedLevel == 8u && edit.stagedActiveExp == 1870u);

    // Switch to Elf (14) which has 0 EXP -> switchedToZeroExpJob must be true
    stepHeroEditJob(edit, 9); // 5 -> 14 Elf
    assert(edit.stagedJobId == 14u && edit.switchedToZeroExpJob);
    assert(edit.stagedLevel == 1u && edit.stagedActiveExp == 0u);

    // Wrap-around from 14 + 1 -> 0 (original Warrior -> jobModified false)
    stepHeroEditJob(edit, 1);
    assert(edit.stagedJobId == 0u && !edit.jobModified && !edit.switchedToZeroExpJob);
    assert(edit.stagedActiveExp == 500u);

    // Switch to Elf (14) and bump Elf level to 10; apply and confirm Warrior EXP stays 500!
    stepHeroEditJob(edit, -1); // 0 -> 14 Elf
    assert(edit.stagedJobId == 14u && edit.switchedToZeroExpJob);
    stepHeroEditLevel(edit, 9); // Lv.1 -> Lv.10
    assert(edit.levelModified && edit.stagedLevel == 10u);

    RawSaveFolder outRaw;
    std::string err;
    assert(applyHeroMiiEditToRaw(raw, edit, outRaw, err));
    assert(outRaw.files[1].bytes[HERO_OFF_WEST_JOB] == 14u);
    assert(readU32LE(outRaw.files[1].bytes, HERO_OFF_WEST_EXP + 0u * 4u) == 500u);
    assert(readU32LE(outRaw.files[1].bytes, HERO_OFF_WEST_EXP + 13u * 4u) == levelToExp(10u));

    printf("[PASS] testM6bClassSwitchingZeroExpWarningAndPopStarSharedExp\n");
}

static void testM6bRelationshipLevelMathAndPairGeneration() {
    assert(relLevelToExp(1) == 0u);
    assert(relLevelToExp(2) == 5u);
    assert(relLevelToExp(10) == 45u);
    assert(relLevelToExp(99) == 490u);
    assert(relLevelToExp(200) == 490u);
    assert(relExpToLevel(0u) == 1u);
    assert(relExpToLevel(4u) == 1u);
    assert(relExpToLevel(5u) == 2u);
    assert(relExpToLevel(490u) == 99u);
    assert(relExpToLevel(9999u) == 99u);
    for (u8 lv = 1; lv <= MAX_REL_LEVEL; lv++) {
        assert(relExpToLevel(relLevelToExp(lv)) == lv);
    }

    // 4 occupied party Miis -> 4*3/2 = 6 pairs
    RawSaveFolder raw = makeSyntheticSave(false, 0, 4u);
    // Asymmetric pair (0,1): 0->1 = 30, 1->0 = 23 (avg 26 -> Lv.6)
    writeU16LE(raw.files[1].bytes, 0u * HERO_STRIDE_WEST + HERO_OFF_WEST_REL + 1u * 2u, 30u);
    writeU16LE(raw.files[1].bytes, 1u * HERO_STRIDE_WEST + HERO_OFF_WEST_REL + 0u * 2u, 23u);
    // Symmetric pair (0,2): 0->2 = 45, 2->0 = 45 (Lv.10)
    writeU16LE(raw.files[1].bytes, 0u * HERO_STRIDE_WEST + HERO_OFF_WEST_REL + 2u * 2u, 45u);
    writeU16LE(raw.files[1].bytes, 2u * HERO_STRIDE_WEST + HERO_OFF_WEST_REL + 0u * 2u, 45u);

    MiitopiaSaveSummary sum;
    assert(validateAndParseSave(raw, REGION_US, SOURCE_CHECKPOINT, sum));
    RelationshipEditSession edit = initRelationshipEditSession(sum);
    assert(edit.pairCount == 6);
    assert(edit.pairs[0].slotA == 0 && edit.pairs[0].slotB == 1);
    assert(edit.pairs[0].originallyAsymmetric);
    assert(edit.pairs[0].originalLevel == 6u);
    assert(edit.pairs[1].slotA == 0 && edit.pairs[1].slotB == 2);
    assert(!edit.pairs[1].originallyAsymmetric && edit.pairs[1].originalLevel == 10u);

    assert(!canConfirmRelationshipEdit(edit));
    stepRelationshipPair(edit, 0, 14); // 6 -> 20 (95 EXP)
    assert(edit.pairs[0].modified && edit.pairs[0].stagedLevel == 20u && edit.pairs[0].stagedExp == 95u);
    setRelationshipPairMax(edit, 1);   // 10 -> 99 (490 EXP)
    assert(edit.pairs[1].modified && edit.pairs[1].stagedLevel == 99u && edit.pairs[1].stagedExp == 490u);
    assert(countModifiedRelationships(edit) == 2 && canConfirmRelationshipEdit(edit));

    revertRelationshipPair(edit, 0);
    assert(countModifiedRelationships(edit) == 1 && !edit.pairs[0].modified);
    revertAllRelationshipEdits(edit);
    assert(countModifiedRelationships(edit) == 0 && !canConfirmRelationshipEdit(edit));

    // Single occupied Mii -> 0 pairs
    RawSaveFolder solo = makeSyntheticSave(false, 0, 1u);
    MiitopiaSaveSummary soloSum;
    assert(validateAndParseSave(solo, REGION_US, SOURCE_CHECKPOINT, soloSum));
    RelationshipEditSession soloEdit = initRelationshipEditSession(soloSum);
    assert(soloEdit.pairCount == 0);

    printf("[PASS] testM6bRelationshipLevelMathAndPairGeneration\n");
}

static void testM6bCommitRelationshipBatchSymmetricAndJpRefusal() {
    std::string root = "/tmp/mtse_test_m6b_rel_" + std::to_string((long)getpid());
    rmRf(root);
    MtseStoragePaths paths = makeMtsePaths(root + "/mtse");
    std::string saveDir = root + "/us_save";

    RawSaveFolder baseRaw = makeSyntheticSave(false, 0, 4u);
    // Pair (0,1): asymmetric (30 / 23) -> will edit to Lv.25 (120 EXP both ways)
    writeU16LE(baseRaw.files[1].bytes, 0u * HERO_STRIDE_WEST + HERO_OFF_WEST_REL + 1u * 2u, 30u);
    writeU16LE(baseRaw.files[1].bytes, 1u * HERO_STRIDE_WEST + HERO_OFF_WEST_REL + 0u * 2u, 23u);
    // Pair (2,3): asymmetric (17 / 11) -> untouched, must remain exact bytes!
    writeU16LE(baseRaw.files[1].bytes, 2u * HERO_STRIDE_WEST + HERO_OFF_WEST_REL + 3u * 2u, 17u);
    writeU16LE(baseRaw.files[1].bytes, 3u * HERO_STRIDE_WEST + HERO_OFF_WEST_REL + 2u * 2u, 11u);
    writeSaveFolderToDisk(saveDir, baseRaw);

    SaveSourceInfo target = makeDiskSource(SOURCE_CHECKPOINT, REGION_US,
                                           "Checkpoint (US)", "M6bRel", saveDir);
    MiitopiaSaveSummary sum;
    assert(validateAndParseSave(baseRaw, REGION_US, SOURCE_CHECKPOINT, sum));

    RelationshipEditSession edit = initRelationshipEditSession(sum);
    stepRelationshipPair(edit, 0, 19); // Lv.6 -> Lv.25 (120 EXP)
    assert(edit.pairs[0].stagedLevel == 25u && edit.pairs[0].stagedExp == 120u);

    bool sessBak = false;
    std::string sessBakDir;
    bool createdBak = false;
    std::string bakName;
    TxResult tx = commitRelationshipBatchEdit(paths, target, baseRaw, sum, edit,
                                              sessBak, sessBakDir, createdBak, bakName);
    assert(tx.ok && tx.verifiedCount == MIITOPIA_FILE_COUNT && createdBak);

    RawSaveFolder afterWrite;
    MiitopiaSaveSummary afterSum;
    assert(loadRawSaveFromDir(saveDir.c_str(), afterWrite));
    assert(validateAndParseSave(afterWrite, REGION_US, SOURCE_CHECKPOINT, afterSum));

    // Both directions of (0,1) must be 120
    assert(afterSum.party[0].relationshipExp[1] == 120u);
    assert(afterSum.party[1].relationshipExp[0] == 120u);
    // Untouched asymmetric pair (2,3) must remain exact (17 / 11)
    assert(afterSum.party[2].relationshipExp[3] == 17u);
    assert(afterSum.party[3].relationshipExp[2] == 11u);
    // Other 6 files must be byte-identical
    for (int f = 0; f < MIITOPIA_FILE_COUNT; f++) {
        if (f == 1) continue;
        assert(afterWrite.files[f].bytes == baseRaw.files[f].bytes);
    }

    // Restore backup -> exact byte identity
    BackupRecord bakRec;
    assert(loadBackupManifest(sessBakDir, bakRec));
    TxResult rest = restoreFromBackup(paths, target, REGION_US, bakRec);
    assert(rest.ok && rest.verifiedCount == MIITOPIA_FILE_COUNT);
    RawSaveFolder afterRestore;
    assert(loadRawSaveFromDir(saveDir.c_str(), afterRestore));
    assert(foldersByteEqual(afterRestore, baseRaw));

    // JP refusal with zero side effects
    std::string jpDir = root + "/jp_save";
    MtseStoragePaths jpPaths = makeMtsePaths(root + "/mtse_jp");
    RawSaveFolder jpRaw = makeSyntheticSave(true, 0, 4u);
    writeSaveFolderToDisk(jpDir, jpRaw);
    SaveSourceInfo jpSrc = makeDiskSource(SOURCE_CHECKPOINT, REGION_JP,
                                          "Checkpoint (JP)", "jp", jpDir);
    MiitopiaSaveSummary jpSum;
    assert(validateAndParseSave(jpRaw, REGION_JP, SOURCE_CHECKPOINT, jpSum));
    RelationshipEditSession jpEdit = initRelationshipEditSession(jpSum);
    setRelationshipPairMax(jpEdit, 0);
    bool jpBak = false;
    std::string jpBakDir;
    bool jpCreated = false;
    std::string jpBakName;
    TxResult jpTx = commitRelationshipBatchEdit(jpPaths, jpSrc, jpRaw, jpSum, jpEdit,
                                                jpBak, jpBakDir, jpCreated, jpBakName);
    assert(!jpTx.ok && !jpCreated);
    RawSaveFolder jpAfter;
    assert(loadRawSaveFromDir(jpDir.c_str(), jpAfter));
    assert(foldersByteEqual(jpAfter, jpRaw));

    rmRf(root);
    printf("[PASS] testM6bCommitRelationshipBatchSymmetricAndJpRefusal\n");
}

static void testM7EquipmentCatalogIntegrityAndPopStarSplit() {
    for (u8 j = 0; j < 15u; j++) {
        assert(getWeaponCountForJob(j) == 20);
        for (int i = 0; i < 20; i++) {
            const EquipmentItemInfo* w = getWeaponInfo(j, i);
            assert(w != nullptr && w->name != nullptr && w->name[0] != '\0');
            assert(w->id == (u8)i && w->bitIndex == (u8)i);
        }
    }
    assert(getWeaponCountForJob(0xFFu) == 0);
    assert(getClothingCountForJob(0xFFu) == 0);

    // Clothing counts: Fighter=31, Pop Star M=16 (bits 0..15), Pop Star F=16 (bits 16..31), others=30.
    assert(getClothingCountForJob(0u) == 31);
    assert(getClothingCountForJob(4u) == 16);
    assert(getClothingCountForJob(5u) == 16);
    for (u8 j = 1u; j < 15u; j++) {
        if (j == 4u || j == 5u) continue;
        assert(getClothingCountForJob(j) == 30);
    }

    // Pop Star M vs F non-overlapping clothing bit indices
    for (int i = 0; i < 16; i++) {
        const EquipmentItemInfo* m = getClothingInfo(4u, i);
        const EquipmentItemInfo* f = getClothingInfo(5u, i);
        assert(m && f);
        assert(m->id == (u8)i && m->bitIndex == (u8)i);
        assert(f->id == (u8)i && f->bitIndex == (u8)(16 + i));
    }

    // Spot-check RomFS US names
    assert(strcmp(getWeaponName(0u, 0u), "Squire Sword") == 0);
    assert(strcmp(getWeaponName(0u, 19u), "Emperor Sword") == 0);
    assert(strcmp(getClothingName(0u, 0u), "Squire Armor") == 0);
    assert(strcmp(getClothingName(4u, 0u), "Debutant Threads") == 0);
    assert(strcmp(getClothingName(5u, 0u), "Debutante Outfit") == 0);
    printf("[PASS] testM7EquipmentCatalogIntegrityAndPopStarSplit\n");
}

static void testM7EquipmentSessionAutoOwnProtectionAndRevert() {
    RawSaveFolder raw = makeSyntheticSave(false, 0, 2u);
    // Slot 0 (Warrior): owns weapon 0, equipped weapon 0, appearance weapon 0
    raw.files[1].bytes[HERO_OFF_WEST_EQUIPPED + 0u]   = 0u;
    raw.files[1].bytes[HERO_OFF_WEST_APPEARANCE + 0u] = 0u;
    writeU32LE(raw.files[1].bytes, HERO_OFF_WEST_OWNED_WEAP + 0u, 1u << 0);
    writeU32LE(raw.files[1].bytes, HERO_OFF_WEST_OWNED_CLOTH + 0u, 1u << 0);

    MiitopiaSaveSummary sum;
    assert(validateAndParseSave(raw, REGION_US, SOURCE_CHECKPOINT, sum));

    EquipmentEditSession edit;
    initEquipmentEditSessionInPlace(0, sum, edit);
    assert(!canConfirmEquipmentEdit(edit));
    assert(isEquipmentItemOwned(edit, 0u, false, 0u));
    assert(isEquipmentItemProtected(edit, 0u, false, 0u));
    // Cannot un-own currently equipped/appearance weapon 0
    assert(!toggleEquipmentOwned(edit, 0u, false, 0u));

    // Equip unowned weapon 19 -> auto-owns bit 19
    assert(!isEquipmentItemOwned(edit, 0u, false, 19u));
    setEquipmentEquipped(edit, 0u, false, 19u);
    assert(isEquipmentItemOwned(edit, 0u, false, 19u));
    assert(isEquipmentItemProtected(edit, 0u, false, 19u));
    assert(!toggleEquipmentOwned(edit, 0u, false, 19u));

    // Set appearance to weapon 5 -> auto-owns bit 5, and weapon 0 is no longer protected!
    setEquipmentAppearance(edit, 0u, false, 5u);
    assert(isEquipmentItemOwned(edit, 0u, false, 5u));
    assert(!isEquipmentItemProtected(edit, 0u, false, 0u));
    assert(toggleEquipmentOwned(edit, 0u, false, 0u));
    assert(!isEquipmentItemOwned(edit, 0u, false, 0u));

    // Pop Star M (4) and F (5) share weapon mask index 4: equipping weapon 7 on Pop Star F protects it on M too.
    setEquipmentEquipped(edit, 5u, false, 7u);
    assert(isEquipmentItemOwned(edit, 4u, false, 7u));
    assert(isEquipmentItemProtected(edit, 4u, false, 7u));
    assert(!toggleEquipmentOwned(edit, 4u, false, 7u));

    // Pop Star F clothing uses bits 16..31 without colliding with Pop Star M bits 0..15.
    setEquipmentEquipped(edit, 5u, true, 3u);
    assert(isEquipmentItemOwned(edit, 5u, true, 3u));
    assert((edit.stagedOwnedClothingMasks[4] & (1u << 19)) != 0u);
    assert(!isEquipmentItemOwned(edit, 4u, true, 3u));

    assert(canConfirmEquipmentEdit(edit));
    revertAllEquipmentEdits(edit);
    assert(!canConfirmEquipmentEdit(edit));
    printf("[PASS] testM7EquipmentSessionAutoOwnProtectionAndRevert\n");
}

static void testM7EquipmentApplyDualFileAdditiveCatalogAndHatPreservation() {
    RawSaveFolder raw = makeSyntheticSave(false, 0, 2u);
    // Seed sentinel hat/color (+1) and reserved (+3) bytes on slot 0 Warrior equipped & appearance
    raw.files[1].bytes[HERO_OFF_WEST_EQUIPPED + 1u]   = 0x05u;
    raw.files[1].bytes[HERO_OFF_WEST_EQUIPPED + 3u]   = 0xA5u;
    raw.files[1].bytes[HERO_OFF_WEST_APPEARANCE + 1u] = 0x07u;
    raw.files[1].bytes[HERO_OFF_WEST_APPEARANCE + 3u] = 0x5Au;

    // Seed Warrior owned weapon bits 0 & 2, and common.sav catalog bits 0, 2, 4 (bit 4 from another Mii)
    writeU32LE(raw.files[1].bytes, HERO_OFF_WEST_OWNED_WEAP + 0u, (1u << 0) | (1u << 2));
    writeU32LE(raw.files[0].bytes, COMMON_OFF_EQUIP_WEAP + 0u, (1u << 0) | (1u << 2) | (1u << 4));

    MiitopiaSaveSummary sum;
    assert(validateAndParseSave(raw, REGION_US, SOURCE_CHECKPOINT, sum));

    EquipmentEditSession edit;
    initEquipmentEditSessionInPlace(0, sum, edit);
    // Un-own weapon 2, equip weapon 19, set appearance outfit 10
    assert(toggleEquipmentOwned(edit, 0u, false, 2u));
    setEquipmentEquipped(edit, 0u, false, 19u);
    setEquipmentAppearance(edit, 0u, true, 10u);

    RawSaveFolder outRaw;
    std::string err;
    assert(applyEquipmentEditToRaw(raw, edit, outRaw, err));

    // Hat/color (+1) and reserved (+3) bytes strictly preserved
    assert(outRaw.files[1].bytes[HERO_OFF_WEST_EQUIPPED + 0u]   == 19u);
    assert(outRaw.files[1].bytes[HERO_OFF_WEST_EQUIPPED + 1u]   == 0x05u);
    assert(outRaw.files[1].bytes[HERO_OFF_WEST_EQUIPPED + 3u]   == 0xA5u);
    assert(outRaw.files[1].bytes[HERO_OFF_WEST_APPEARANCE + 1u] == 0x07u);
    assert(outRaw.files[1].bytes[HERO_OFF_WEST_APPEARANCE + 2u] == 10u);
    assert(outRaw.files[1].bytes[HERO_OFF_WEST_APPEARANCE + 3u] == 0x5Au);

    // hero.sav reflects un-owned bit 2 and newly owned bit 19
    u32 heroWeap = readU32LE(outRaw.files[1].bytes, HERO_OFF_WEST_OWNED_WEAP + 0u);
    assert(heroWeap == ((1u << 0) | (1u << 19)));
    u32 heroCloth = readU32LE(outRaw.files[1].bytes, HERO_OFF_WEST_OWNED_CLOTH + 0u);
    assert((heroCloth & (1u << 10)) != 0u);

    // common.sav is additive-only: keeps bits 0, 2, 4 AND adds bit 19 (and outfit bit 10)
    u32 catWeap = readU32LE(outRaw.files[0].bytes, COMMON_OFF_EQUIP_WEAP + 0u);
    assert(catWeap == ((1u << 0) | (1u << 2) | (1u << 4) | (1u << 19)));
    u32 catCloth = readU32LE(outRaw.files[0].bytes, COMMON_OFF_EQUIP_CLOTH + 0u);
    assert((catCloth & (1u << 10)) != 0u);

    // Files 2..6 completely untouched
    for (int f = 2; f < MIITOPIA_FILE_COUNT; f++) {
        assert(outRaw.files[f].bytes == raw.files[f].bytes);
    }
    printf("[PASS] testM7EquipmentApplyDualFileAdditiveCatalogAndHatPreservation\n");
}

static void testM7CommitEquipmentEndToEndAndJpRefusal() {
    std::string root = "/tmp/mtse_test_m7_equip_" + std::to_string((long)getpid());
    rmRf(root);
    std::string saveDir = root + "/us_save";
    MtseStoragePaths paths = makeMtsePaths(root + "/mtse");

    RawSaveFolder raw = makeSyntheticSave(false, 0, 2u);
    writeSaveFolderToDisk(saveDir, raw);
    SaveSourceInfo src = makeDiskSource(SOURCE_CHECKPOINT, REGION_US,
                                        "Checkpoint (US)", "us", saveDir);

    MiitopiaSaveSummary sum;
    assert(validateAndParseSave(raw, REGION_US, SOURCE_CHECKPOINT, sum));

    EquipmentEditSession edit;
    initEquipmentEditSessionInPlace(0, sum, edit);
    setEquipmentEquipped(edit, 0u, false, 15u);
    setEquipmentAppearance(edit, 0u, true, 12u);

    bool sesBak = false;
    std::string sesBakDir;
    bool createdBak = false;
    std::string bakName;
    TxResult tx = commitEquipmentEdit(paths, src, raw, sum, edit,
                                      sesBak, sesBakDir, createdBak, bakName);
    assert(tx.ok && tx.verifiedCount == MIITOPIA_FILE_COUNT);
    assert(createdBak && sesBak && !bakName.empty());

    // Reload from disk and verify both hero.sav and common.sav persisted
    RawSaveFolder reloaded;
    assert(loadRawSaveFromDir(saveDir.c_str(), reloaded));
    MiitopiaSaveSummary postSum;
    assert(validateAndParseSave(reloaded, REGION_US, SOURCE_CHECKPOINT, postSum));
    assert(postSum.party[0].equippedWeapon[0] == 15u);
    assert(postSum.party[0].appearanceClothing[0] == 12u);
    assert((postSum.party[0].ownedWeaponMasks[0] & (1u << 15)) != 0u);
    assert((postSum.catalogWeaponMasks[0] & (1u << 15)) != 0u);
    assert((postSum.catalogClothingMasks[0] & (1u << 12)) != 0u);

    // JP refusal with zero side effects
    std::string jpDir = root + "/jp_save";
    MtseStoragePaths jpPaths = makeMtsePaths(root + "/mtse_jp");
    RawSaveFolder jpRaw = makeSyntheticSave(true, 0, 2u);
    writeSaveFolderToDisk(jpDir, jpRaw);
    SaveSourceInfo jpSrc = makeDiskSource(SOURCE_CHECKPOINT, REGION_JP,
                                          "Checkpoint (JP)", "jp", jpDir);
    MiitopiaSaveSummary jpSum;
    assert(validateAndParseSave(jpRaw, REGION_JP, SOURCE_CHECKPOINT, jpSum));
    EquipmentEditSession jpEdit;
    initEquipmentEditSessionInPlace(0, jpSum, jpEdit);
    setEquipmentEquipped(jpEdit, 0u, false, 5u);
    bool jpBak = false;
    std::string jpBakDir;
    bool jpCreated = false;
    std::string jpBakName;
    TxResult jpTx = commitEquipmentEdit(jpPaths, jpSrc, jpRaw, jpSum, jpEdit,
                                        jpBak, jpBakDir, jpCreated, jpBakName);
    assert(!jpTx.ok && !jpCreated);
    RawSaveFolder jpAfter;
    assert(loadRawSaveFromDir(jpDir.c_str(), jpAfter));
    assert(foldersByteEqual(jpAfter, jpRaw));

    rmRf(root);
    printf("[PASS] testM7CommitEquipmentEndToEndAndJpRefusal\n");
}

int main() {
    testValidWestSaveAndParty();
    testValidJpSaveReadOnly();
    testSevenFileCompletenessRefusal();
    testMagicHeaderRefusal();
    testWrongRegionRefusal();
    testHighExistingBrionjvValues();
    testCheckpointAndTestFolderDiscovery();
    testEarlyGamePartyCounts();
    testCottageAndFlagIntegrityRefusal();
    testSha256KnownVectors();
    testBackupCreateVerifyAndInitialTag();
    testBackupBrowserRegionFilterAndOrdering();
    testVerifiedRestoreAndCancelByteIdentity();
    testTransactionalRecoveryPendingTxAndTempFiles();
    testResourceEditSteppingCapsAndOverCap();
    testApplyResourceEditCommonOnlyBytePrecision();
    testCommitSingleResourceEditEndToEndAndSessionBackup();
    testCancelAndReadOnlyJpRefusalZeroSideEffects();
    testEarlyGameLayoutResourceEditRoundTrip();
    testFullLevelTableAndAllJobs();
    testUtf16LeMultiByteAndFormatting();
    testCheckpointDiscoveryAndDemoExclusionEdgeCases();
    testExpandedRefusalGatesAndTestFolderRegion();
    testCrossRegionRestoreAndBackupSorting();
    testRecoveryEdgeCasesAndAtomicSwapSafety();
    testUiListNavAndTouchHitTesting();
    testM5AConsumablesReadOnlyParsingAndInspectLog();
    testM5SprinkleBatchSteppingCapsAndOverCap();
    testM5SprinkleBatchApplyAndCommitEndToEnd();
    testM5GrubNameTableCompletenessAndHardwareAnchors();
    testM5GrubBatchFiltersSteppingAndOverCap();
    testM5GrubBatchApplyAndCommitRoundTrip();
    testM6aUtf8ToUtf16leRoundTripAndClamping();
    testM6aFoodExpTableAndLevelThresholds();
    testM6aHeroEditSessionStagingRevertAndTravelerGuard();
    testM6aCommitHeroMiiEditEndToEndAndJpRefusal();
    testM6bClassSwitchingZeroExpWarningAndPopStarSharedExp();
    testM6bRelationshipLevelMathAndPairGeneration();
    testM6bCommitRelationshipBatchSymmetricAndJpRefusal();
    testM7EquipmentCatalogIntegrityAndPopStarSplit();
    testM7EquipmentSessionAutoOwnProtectionAndRevert();
    testM7EquipmentApplyDualFileAdditiveCatalogAndHatPreservation();
    testM7CommitEquipmentEndToEndAndJpRefusal();
    printf("All Miitopia host unit tests passed!\n");
    return 0;
}
