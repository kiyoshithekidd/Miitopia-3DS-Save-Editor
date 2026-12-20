#include "backup_manager.h"
#include "save_backend.h"
#include "sha256.h"

#include <algorithm>
#include <ctype.h>
#include <dirent.h>
#include <memory>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

BackupRecord::BackupRecord()
    : sourceType(SOURCE_CHECKPOINT),
      region(REGION_UNKNOWN),
      isInitial(false),
      complete(false) {
    memset(sourceLabel, 0, sizeof(sourceLabel));
    memset(sourceSubLabel, 0, sizeof(sourceSubLabel));
    memset(timestamp, 0, sizeof(timestamp));
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        fileSizes[i] = 0;
        memset(fileSha256[i], 0, sizeof(fileSha256[i]));
    }
}

PendingTransaction::PendingTransaction()
    : exists(false),
      parseOk(false),
      region(REGION_UNKNOWN),
      diagnosis(RECOVERY_NONE),
      matchesPreCount(0),
      matchesPostCount(0),
      backupValid(false),
      targetReadable(false),
      hasTempFiles(false) {
    memset(operation, 0, sizeof(operation));
    memset(&target, 0, sizeof(target));
    memset(timestamp, 0, sizeof(timestamp));
    memset(summaryMessage, 0, sizeof(summaryMessage));
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        memset(preSha256[i], 0, sizeof(preSha256[i]));
        memset(postSha256[i], 0, sizeof(postSha256[i]));
    }
}

TxResult::TxResult()
    : ok(false),
      verifiedCount(0),
      journalLeftBehind(false) {
    memset(message, 0, sizeof(message));
}

MtseStoragePaths defaultMtsePaths() {
    return makeMtsePaths("sdmc:/3ds/mtse");
}

MtseStoragePaths makeMtsePaths(const std::string& rootDir) {
    std::string root = rootDir;
    while (root.size() > 1 && root[root.size() - 1] == '/') {
        root.pop_back();
    }
    MtseStoragePaths p;
    p.rootDir = root;
    p.backupsDir = root + "/backups";
    p.pendingTxPath = root + "/pending_tx.txt";
    p.inspectLogPath = root + "/inspect_log.txt";
    return p;
}

static bool isDir(const std::string& path) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0) return false;
    return S_ISDIR(st.st_mode);
}

static bool isFile(const std::string& path) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0) return false;
    return S_ISREG(st.st_mode);
}

static std::string stripNewlines(const char* s) {
    std::string out;
    if (!s) return out;
    for (size_t i = 0; s[i] != '\0'; i++) {
        if (s[i] != '\r' && s[i] != '\n') {
            out.push_back(s[i]);
        }
    }
    return out;
}

static std::string trimLineEnding(const std::string& s) {
    std::string out = s;
    while (!out.empty() && (out[out.size() - 1] == '\r' || out[out.size() - 1] == '\n')) {
        out.pop_back();
    }
    return out;
}

static bool writeTextFileChecked(const std::string& path, const std::string& text) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    size_t written = fwrite(text.data(), 1, text.size(), f);
    int flushRc = fflush(f);
    int closeRc = fclose(f);
    return (written == text.size() && flushRc == 0 && closeRc == 0);
}

static bool readTextFile(const std::string& path, std::string& outText) {
    outText.clear();
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[512];
    size_t got = 0;
    while ((got = fread(buf, 1, sizeof(buf), f)) > 0) {
        outText.append(buf, got);
        if (outText.size() > 65536u) {
            fclose(f);
            return false;
        }
    }
    fclose(f);
    return true;
}

static void zeroSha256Hex(char outHex[65]) {
    memset(outHex, '0', 64);
    outHex[64] = '\0';
}

static const char* regionKeyToken(SaveRegion reg) {
    switch (reg) {
        case REGION_US:       return "US";
        case REGION_EU:       return "EU";
        case REGION_JP:       return "JP";
        case REGION_US_OR_EU: return "USEU";
        default:              return "UNK";
    }
}

static std::string sanitizeKeyToken(const char* input, size_t maxLen) {
    std::string out;
    if (!input) return out;
    for (size_t i = 0; input[i] != '\0' && out.size() < maxLen; i++) {
        unsigned char c = (unsigned char)input[i];
        if (isalnum(c) || c == '-' || c == '_') {
            out.push_back((char)c);
        } else if (c == ' ' || c == '.') {
            if (!out.empty() && out[out.size() - 1] != '_') {
                out.push_back('_');
            }
        }
    }
    while (!out.empty() && out[out.size() - 1] == '_') {
        out.pop_back();
    }
    return out;
}

static void nowTimestampCompact(char out[16]) {
    time_t now = time(nullptr);
    struct tm* tmInfo = localtime(&now);
    if (tmInfo && strftime(out, 16, "%Y%m%d_%H%M%S", tmInfo) > 0) {
        return;
    }
    snprintf(out, 16, "19700101_000000");
}

static bool parseKeyValueLine(const std::string& line, std::string& outKey, std::string& outVal) {
    size_t eq = line.find('=');
    if (eq == std::string::npos || eq == 0) return false;
    outKey = line.substr(0, eq);
    outVal = line.substr(eq + 1);
    return true;
}

void computeFolderSha256(const RawSaveFolder& raw, char outHex[MIITOPIA_FILE_COUNT][65]) {
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        if (!raw.files[i].present) {
            zeroSha256Hex(outHex[i]);
            continue;
        }
        sha256Hex(raw.files[i].bytes.empty() ? nullptr : raw.files[i].bytes.data(),
                  raw.files[i].bytes.size(),
                  outHex[i]);
    }
}

std::string makeSourceKey(const SaveSourceInfo& src, SaveRegion detectedRegion) {
    SaveRegion reg = (detectedRegion != REGION_UNKNOWN) ? detectedRegion : src.hintRegion;
    const char* rtok = regionKeyToken(reg);

    if (src.type == SOURCE_CARTRIDGE) {
        return std::string("cart_") + rtok;
    }
    if (src.type == SOURCE_SD_DIGITAL) {
        return std::string("sd_") + rtok;
    }
    if (src.type == SOURCE_CHECKPOINT) {
        std::string slotTok = sanitizeKeyToken(src.subLabel, 20);
        if (slotTok.empty()) slotTok = "slot";
        return std::string("chk_") + rtok + "_" + slotTok;
    }
    return "test_save";
}

void formatTimestampDisplay(const char* yyyymmddHhmmss, char* out, size_t outSize) {
    if (!out || outSize == 0) return;
    if (!yyyymmddHhmmss || strlen(yyyymmddHhmmss) < 15 || yyyymmddHhmmss[8] != '_') {
        snprintf(out, outSize, "%s", yyyymmddHhmmss ? yyyymmddHhmmss : "Unknown");
        return;
    }
    snprintf(out, outSize, "%.4s-%.2s-%.2s %.2s:%.2s:%.2s",
             yyyymmddHhmmss,
             yyyymmddHhmmss + 4,
             yyyymmddHhmmss + 6,
             yyyymmddHhmmss + 9,
             yyyymmddHhmmss + 11,
             yyyymmddHhmmss + 13);
}

bool areRegionsCompatibleForRestore(SaveRegion backupReg, SaveRegion targetReg, SaveSourceType targetType) {
    if (backupReg == REGION_UNKNOWN || targetReg == REGION_UNKNOWN) return false;
    if (targetReg == REGION_JP) return false;
    if (backupReg == REGION_JP) return false;
    if (backupReg == targetReg) return true;
    if (targetType == SOURCE_TEST_FOLDER && targetReg == REGION_US_OR_EU) {
        return (backupReg == REGION_US || backupReg == REGION_EU || backupReg == REGION_US_OR_EU);
    }
    return false;
}

static std::string baseFolderName(const std::string& fullPath) {
    size_t slash = fullPath.find_last_of("/\\");
    if (slash == std::string::npos) return fullPath;
    return fullPath.substr(slash + 1);
}

bool loadBackupManifest(const std::string& backupDir, BackupRecord& outRecord) {
    outRecord = BackupRecord();
    if (backupDir.empty() || !isDir(backupDir)) return false;

    std::string manifestPath = backupDir + "/manifest.txt";
    std::string text;
    if (!readTextFile(manifestPath, text)) return false;

    bool sawVersion = false;
    bool sawComplete = false;
    bool sawName[MIITOPIA_FILE_COUNT] = {false};
    bool sawSize[MIITOPIA_FILE_COUNT] = {false};
    bool sawHash[MIITOPIA_FILE_COUNT] = {false};

    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = (nl == std::string::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? text.size() : (nl + 1);
        line = trimLineEnding(line);
        if (line.empty()) continue;

        std::string key, val;
        if (!parseKeyValueLine(line, key, val)) continue;

        if (key == "version") {
            sawVersion = (val == "1");
        } else if (key == "source_key") {
            outRecord.sourceKey = val;
        } else if (key == "source_type") {
            int st = atoi(val.c_str());
            if (st >= SOURCE_CARTRIDGE && st <= SOURCE_TEST_FOLDER) {
                outRecord.sourceType = (SaveSourceType)st;
            }
        } else if (key == "source_label") {
            snprintf(outRecord.sourceLabel, sizeof(outRecord.sourceLabel), "%s", val.c_str());
        } else if (key == "source_sublabel") {
            snprintf(outRecord.sourceSubLabel, sizeof(outRecord.sourceSubLabel), "%s", val.c_str());
        } else if (key == "region") {
            int rg = atoi(val.c_str());
            if (rg >= REGION_UNKNOWN && rg <= REGION_US_OR_EU) {
                outRecord.region = (SaveRegion)rg;
            }
        } else if (key == "timestamp") {
            snprintf(outRecord.timestamp, sizeof(outRecord.timestamp), "%s", val.c_str());
        } else if (key == "initial") {
            outRecord.isInitial = (val == "1");
        } else if (key == "complete") {
            sawComplete = (val == "1");
        } else {
            for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
                char kName[24], kSize[24], kHash[24];
                snprintf(kName, sizeof(kName), "file%d_name", i);
                snprintf(kSize, sizeof(kSize), "file%d_size", i);
                snprintf(kHash, sizeof(kHash), "file%d_sha256", i);
                if (key == kName) {
                    if (val == MIITOPIA_SAVE_FILES[i]) sawName[i] = true;
                } else if (key == kSize) {
                    char* endp = nullptr;
                    unsigned long long sz = strtoull(val.c_str(), &endp, 10);
                    if (endp && *endp == '\0') {
                        outRecord.fileSizes[i] = (u64)sz;
                        sawSize[i] = true;
                    }
                } else if (key == kHash) {
                    if (isValidSha256Hex(val.c_str())) {
                        snprintf(outRecord.fileSha256[i], sizeof(outRecord.fileSha256[i]),
                                 "%s", val.c_str());
                        sawHash[i] = true;
                    }
                }
            }
        }
    }

    if (!sawVersion || !sawComplete || outRecord.sourceKey.empty() || outRecord.timestamp[0] == '\0') {
        return false;
    }
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        if (!sawName[i] || !sawSize[i] || !sawHash[i]) return false;
    }

    outRecord.fullPath = backupDir;
    outRecord.folderName = baseFolderName(backupDir);
    outRecord.complete = true;
    return true;
}

bool verifyBackupFolder(const BackupRecord& rec, RawSaveFolder& outLoadedRaw, std::string& outError) {
    outError.clear();
    outLoadedRaw = RawSaveFolder();

    if (!rec.complete || rec.fullPath.empty() || !isDir(rec.fullPath)) {
        outError = "Backup folder is missing or incomplete.";
        return false;
    }
    if (!loadRawSaveFromDir(rec.fullPath.c_str(), outLoadedRaw)) {
        outError = "Failed reading backup save files.";
        return false;
    }

    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        if (!outLoadedRaw.files[i].present) {
            outError = std::string("Backup missing ") + MIITOPIA_SAVE_FILES[i];
            return false;
        }
        if ((u64)outLoadedRaw.files[i].bytes.size() != rec.fileSizes[i]) {
            outError = std::string("Backup size mismatch on ") + MIITOPIA_SAVE_FILES[i];
            return false;
        }
        char actualHex[65];
        sha256Hex(outLoadedRaw.files[i].bytes.empty() ? nullptr : outLoadedRaw.files[i].bytes.data(),
                  outLoadedRaw.files[i].bytes.size(), actualHex);
        if (!sha256HexEqual(actualHex, rec.fileSha256[i])) {
            outError = std::string("Backup SHA-256 mismatch on ") + MIITOPIA_SAVE_FILES[i];
            return false;
        }
    }

    return true;
}

int countBackupsForSource(const MtseStoragePaths& paths, const std::string& sourceKey) {
    if (sourceKey.empty() || !isDir(paths.backupsDir)) return 0;

    DIR* d = opendir(paths.backupsDir.c_str());
    if (!d) return 0;

    int count = 0;
    struct dirent* ent = nullptr;
    while ((ent = readdir(d)) != nullptr) {
        if (ent->d_name[0] == '.') continue;
        std::string full = paths.backupsDir + "/" + ent->d_name;
        if (!isDir(full)) continue;
        BackupRecord rec;
        if (loadBackupManifest(full, rec) && rec.sourceKey == sourceKey) {
            count++;
        }
    }
    closedir(d);
    return count;
}

void listCompatibleBackups(const MtseStoragePaths& paths,
                           SaveRegion targetRegion,
                           SaveSourceType targetType,
                           std::vector<BackupRecord>& outBackups,
                           int* outIncompleteCount) {
    outBackups.clear();
    if (outIncompleteCount) *outIncompleteCount = 0;
    if (!isDir(paths.backupsDir)) return;

    DIR* d = opendir(paths.backupsDir.c_str());
    if (!d) return;

    struct dirent* ent = nullptr;
    while ((ent = readdir(d)) != nullptr) {
        if (ent->d_name[0] == '.') continue;
        std::string full = paths.backupsDir + "/" + ent->d_name;
        if (!isDir(full)) continue;

        BackupRecord rec;
        if (!loadBackupManifest(full, rec)) {
            if (outIncompleteCount) (*outIncompleteCount)++;
            continue;
        }
        if (areRegionsCompatibleForRestore(rec.region, targetRegion, targetType)) {
            outBackups.push_back(rec);
        }
    }
    closedir(d);

    std::sort(outBackups.begin(), outBackups.end(), [](const BackupRecord& a, const BackupRecord& b) {
        int tsCmp = strcmp(a.timestamp, b.timestamp);
        if (tsCmp != 0) return tsCmp > 0;
        return a.folderName > b.folderName;
    });
}

bool createWholeFolderBackup(const MtseStoragePaths& paths,
                             const SaveSourceInfo& src,
                             const RawSaveFolder& raw,
                             const MiitopiaSaveSummary& summary,
                             BackupRecord& outRecord,
                             std::string& outError) {
    outError.clear();
    outRecord = BackupRecord();

    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        if (!raw.files[i].present || raw.files[i].bytes.size() != raw.files[i].size) {
            outError = std::string("Cannot back up incomplete file: ") + MIITOPIA_SAVE_FILES[i];
            return false;
        }
    }

    if (!ensureDirTree(paths.backupsDir)) {
        outError = "Failed to create backup directory on SD card.";
        return false;
    }

    SaveRegion effectiveRegion = (summary.detectedRegion != REGION_UNKNOWN)
        ? summary.detectedRegion
        : src.hintRegion;
    std::string sourceKey = makeSourceKey(src, effectiveRegion);
    int existingCount = countBackupsForSource(paths, sourceKey);
    bool isInitial = (existingCount == 0);

    char ts[16];
    nowTimestampCompact(ts);

    std::string folderName = sourceKey + "_" + ts;
    std::string backupDir = paths.backupsDir + "/" + folderName;
    if (isDir(backupDir) || isFile(backupDir)) {
        bool foundUnique = false;
        for (int suffix = 1; suffix <= 99; suffix++) {
            char sufBuf[8];
            snprintf(sufBuf, sizeof(sufBuf), "_%02d", suffix);
            std::string candidateName = folderName + sufBuf;
            std::string candidateDir = paths.backupsDir + "/" + candidateName;
            if (!isDir(candidateDir) && !isFile(candidateDir)) {
                folderName = candidateName;
                backupDir = candidateDir;
                foundUnique = true;
                break;
            }
        }
        if (!foundUnique) {
            outError = "Could not pick a unique backup folder name.";
            return false;
        }
    }

    if (!ensureDirTree(backupDir)) {
        outError = "Failed creating backup folder.";
        return false;
    }

    char hashes[MIITOPIA_FILE_COUNT][65];
    computeFolderSha256(raw, hashes);

    // Copy and verify all 7 files before writing manifest.txt with complete=1.
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        std::string dstPath = backupDir + "/" + MIITOPIA_SAVE_FILES[i];
        if (!writeWholeFileAndVerifySha256(dstPath, raw.files[i].bytes, hashes[i])) {
            outError = std::string("Backup copy verification failed on ") + MIITOPIA_SAVE_FILES[i];
            return false;
        }
    }

    std::string manifest;
    manifest.reserve(1536);
    manifest += "version=1\n";
    manifest += "source_key=" + sourceKey + "\n";
    manifest += "source_type=" + std::to_string((int)src.type) + "\n";
    manifest += "source_label=" + stripNewlines(src.displayLabel) + "\n";
    manifest += "source_sublabel=" + stripNewlines(src.subLabel) + "\n";
    manifest += "region=" + std::to_string((int)effectiveRegion) + "\n";
    manifest += std::string("timestamp=") + ts + "\n";
    manifest += std::string("initial=") + (isInitial ? "1" : "0") + "\n";
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        char lineBuf[256];
        snprintf(lineBuf, sizeof(lineBuf),
                 "file%d_name=%s\nfile%d_size=%llu\nfile%d_sha256=%.64s\n",
                 i, MIITOPIA_SAVE_FILES[i],
                 i, (unsigned long long)raw.files[i].bytes.size(),
                 i, hashes[i]);
        manifest += lineBuf;
    }
    manifest += "complete=1\n";

    std::string manifestPath = backupDir + "/manifest.txt";
    if (!writeTextFileChecked(manifestPath, manifest)) {
        outError = "Failed writing backup manifest.txt.";
        return false;
    }

    if (!loadBackupManifest(backupDir, outRecord)) {
        outError = "Backup manifest re-read verification failed.";
        return false;
    }
    return true;
}

bool ensureSessionBackup(const MtseStoragePaths& paths,
                         const SaveSourceInfo& src,
                         const RawSaveFolder& raw,
                         const MiitopiaSaveSummary& summary,
                         bool& inOutSessionBackedUp,
                         std::string& inOutSessionBackupDir,
                         BackupRecord& outRecord,
                         std::string& outError) {
    outError.clear();
    if (inOutSessionBackedUp && !inOutSessionBackupDir.empty()) {
        BackupRecord existing;
        RawSaveFolder dummyRaw;
        std::string verifyErr;
        if (loadBackupManifest(inOutSessionBackupDir, existing) &&
            verifyBackupFolder(existing, dummyRaw, verifyErr)) {
            outRecord = existing;
            return true;
        }
    }

    if (!createWholeFolderBackup(paths, src, raw, summary, outRecord, outError)) {
        return false;
    }
    inOutSessionBackedUp = true;
    inOutSessionBackupDir = outRecord.fullPath;
    return true;
}

static bool writePendingTxJournal(const MtseStoragePaths& paths,
                                  const SaveSourceInfo& target,
                                  SaveRegion region,
                                  const std::string& backupDir,
                                  const char* operationName,
                                  const char preSha256[MIITOPIA_FILE_COUNT][65],
                                  const char postSha256[MIITOPIA_FILE_COUNT][65]) {
    if (!ensureDirTree(paths.rootDir)) return false;

    char ts[16];
    nowTimestampCompact(ts);

    std::string text;
    text.reserve(2048);
    text += "version=1\n";
    text += std::string("operation=") + stripNewlines(operationName ? operationName : "WRITE") + "\n";
    text += std::string("timestamp=") + ts + "\n";
    text += "target_type=" + std::to_string((int)target.type) + "\n";
    text += "target_media_type=" + std::to_string((unsigned long)target.mediaType) + "\n";
    char idBuf[32];
    snprintf(idBuf, sizeof(idBuf), "%08lX", (unsigned long)target.titleLowId);
    text += std::string("target_title_low_id=") + idBuf + "\n";
    text += "target_hint_region=" + std::to_string((int)target.hintRegion) + "\n";
    text += "target_label=" + stripNewlines(target.displayLabel) + "\n";
    text += "target_sublabel=" + stripNewlines(target.subLabel) + "\n";
    text += "target_sd_dir=" + stripNewlines(target.sdDirPath) + "\n";
    text += "region=" + std::to_string((int)region) + "\n";
    text += "backup_dir=" + stripNewlines(backupDir.c_str()) + "\n";
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        char lineBuf[256];
        snprintf(lineBuf, sizeof(lineBuf),
                 "pre%d_sha256=%.64s\npost%d_sha256=%.64s\n",
                 i, preSha256[i], i, postSha256[i]);
        text += lineBuf;
    }
    return writeTextFileChecked(paths.pendingTxPath, text);
}

TxResult executeTransactionalSaveWrite(const MtseStoragePaths& paths,
                                       const SaveSourceInfo& target,
                                       const RawSaveFolder& currentTargetRaw,
                                       const RawSaveFolder& newRaw,
                                       const std::string& verifiedBackupDir,
                                       const char* operationName,
                                       int singleFileIndex) {
    TxResult res;

    // Gate 1: validate the payload before creating any journal or touching target.
    std::unique_ptr<MiitopiaSaveSummary> newSummary(new MiitopiaSaveSummary());
    memset(newSummary.get(), 0, sizeof(MiitopiaSaveSummary));
    if (!validateAndParseSave(newRaw, target.hintRegion, target.type, *newSummary)) {
        snprintf(res.message, sizeof(res.message),
                 "Aborted: payload failed validation (%.140s).", newSummary->refusalReason);
        return res;
    }
    if (!newSummary->regionWriteSupported) {
        snprintf(res.message, sizeof(res.message),
                 "Aborted: %s saves are read-only in v1.",
                 getRegionCode(newSummary->detectedRegion));
        return res;
    }

    // Gate 2: re-verify backup manifest and all 7 SHA-256 hashes before touching target.
    std::unique_ptr<BackupRecord> backupRec(new BackupRecord());
    RawSaveFolder verifiedBackupRaw;
    std::string backupErr;
    if (!loadBackupManifest(verifiedBackupDir, *backupRec) ||
        !verifyBackupFolder(*backupRec, verifiedBackupRaw, backupErr)) {
        snprintf(res.message, sizeof(res.message),
                 "Aborted: backup verification failed (%.120s).",
                 backupErr.empty() ? "invalid manifest" : backupErr.c_str());
        return res;
    }

    char preSha[MIITOPIA_FILE_COUNT][65];
    char postSha[MIITOPIA_FILE_COUNT][65];
    computeFolderSha256(currentTargetRaw, preSha);
    computeFolderSha256(newRaw, postSha);

    // Gate 3: persist write-ahead recovery journal before modifying target.
    if (!writePendingTxJournal(paths, target, newSummary->detectedRegion,
                               verifiedBackupDir, operationName, preSha, postSha)) {
        snprintf(res.message, sizeof(res.message),
                 "Aborted: failed to write pending_tx.txt recovery journal.");
        return res;
    }

    // Gate 4: perform atomic directory swap (SD) or un-committed live archive write.
    std::string writeErr;
    if (!writeRawSaveFolderTransactional(target, newRaw, postSha, writeErr, singleFileIndex)) {
        res.journalLeftBehind = true;
        snprintf(res.message, sizeof(res.message),
                 "Write failed: %.120s. Recovery journal kept.", writeErr.c_str());
        return res;
    }

    // Gate 5: independent read-back verification of all 7 files from disk/archive.
    RawSaveFolder verifyRaw;
    if (!loadRawSaveFolder(target, verifyRaw)) {
        res.journalLeftBehind = true;
        snprintf(res.message, sizeof(res.message),
                 "Write verify failed: could not re-read target. Journal kept.");
        return res;
    }

    int matched = 0;
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        if (!verifyRaw.files[i].present ||
            verifyRaw.files[i].bytes.size() != newRaw.files[i].bytes.size()) {
            continue;
        }
        char actualHex[65];
        sha256Hex(verifyRaw.files[i].bytes.empty() ? nullptr : verifyRaw.files[i].bytes.data(),
                  verifyRaw.files[i].bytes.size(), actualHex);
        if (sha256HexEqual(actualHex, postSha[i])) {
            matched++;
        }
    }
    res.verifiedCount = matched;

    if (matched != MIITOPIA_FILE_COUNT) {
        res.journalLeftBehind = true;
        snprintf(res.message, sizeof(res.message),
                 "Verify mismatch (%d/7 SHA-256). Recovery journal kept.", matched);
        return res;
    }

    if (target.type == SOURCE_CHECKPOINT || target.type == SOURCE_TEST_FOLDER) {
        cleanupMtseTempFilesInDir(target.sdDirPath, true, true);
    }

    if (remove(paths.pendingTxPath.c_str()) != 0 && isFile(paths.pendingTxPath)) {
        res.journalLeftBehind = true;
        snprintf(res.message, sizeof(res.message),
                 "Verified 7/7 SHA-256, but failed clearing pending_tx.txt.");
        return res;
    }

    res.ok = true;
    snprintf(res.message, sizeof(res.message),
             "%.40s verified (7/7 SHA-256 match).", operationName ? operationName : "Write");
    return res;
}

TxResult commitSingleResourceEdit(const MtseStoragePaths& paths,
                                  const SaveSourceInfo& target,
                                  const RawSaveFolder& currentRaw,
                                  const MiitopiaSaveSummary& currentSummary,
                                  ResourceField field,
                                  u32 newValue,
                                  bool& inOutSessionBackedUp,
                                  std::string& inOutSessionBackupDir,
                                  bool& outCreatedNewBackup,
                                  std::string& outBackupFolderName) {
    TxResult res;
    outCreatedNewBackup = false;
    outBackupFolderName.clear();

    if (!currentSummary.valid) {
        snprintf(res.message, sizeof(res.message), "Aborted: current save is not valid.");
        return res;
    }
    if (!currentSummary.regionWriteSupported) {
        snprintf(res.message, sizeof(res.message),
                 "Aborted: %s saves are read-only in v1.",
                 getRegionCode(currentSummary.detectedRegion));
        return res;
    }

    RawSaveFolder newRaw;
    std::string patchErr;
    if (!applyResourceEditToRaw(currentRaw, field, newValue, newRaw, patchErr)) {
        snprintf(res.message, sizeof(res.message), "Aborted: %.140s", patchErr.c_str());
        return res;
    }

    bool hadSessionBackup = inOutSessionBackedUp && !inOutSessionBackupDir.empty();
    std::string prevDir = inOutSessionBackupDir;
    BackupRecord bakRec;
    std::string bakErr;
    if (!ensureSessionBackup(paths, target, currentRaw, currentSummary,
                             inOutSessionBackedUp, inOutSessionBackupDir,
                             bakRec, bakErr)) {
        snprintf(res.message, sizeof(res.message),
                 "Aborted: backup failed (%.120s).", bakErr.c_str());
        return res;
    }

    outCreatedNewBackup = (!hadSessionBackup || prevDir != bakRec.fullPath);
    outBackupFolderName = bakRec.folderName;

    // Resource edits write only common.sav (index 0) while still verifying all 7/7 SHA-256 hashes.
    return executeTransactionalSaveWrite(paths, target, currentRaw, newRaw,
                                         inOutSessionBackupDir, "EDIT", 0);
}

static TxResult commitPreparedCommonSavEdit(const MtseStoragePaths& paths,
                                            const SaveSourceInfo& target,
                                            const RawSaveFolder& currentRaw,
                                            const MiitopiaSaveSummary& currentSummary,
                                            const RawSaveFolder& newRaw,
                                            const char* operationName,
                                            bool& inOutSessionBackedUp,
                                            std::string& inOutSessionBackupDir,
                                            bool& outCreatedNewBackup,
                                            std::string& outBackupFolderName) {
    TxResult res;
    bool hadSessionBackup = inOutSessionBackedUp && !inOutSessionBackupDir.empty();
    std::string prevDir = inOutSessionBackupDir;
    BackupRecord bakRec;
    std::string bakErr;
    if (!ensureSessionBackup(paths, target, currentRaw, currentSummary,
                             inOutSessionBackedUp, inOutSessionBackupDir,
                             bakRec, bakErr)) {
        snprintf(res.message, sizeof(res.message),
                 "Aborted: backup failed (%.120s).", bakErr.c_str());
        return res;
    }

    outCreatedNewBackup = (!hadSessionBackup || prevDir != bakRec.fullPath);
    outBackupFolderName = bakRec.folderName;

    return executeTransactionalSaveWrite(paths, target, currentRaw, newRaw,
                                         inOutSessionBackupDir, operationName, 0);
}

TxResult commitSprinkleBatchEdit(const MtseStoragePaths& paths,
                                 const SaveSourceInfo& target,
                                 const RawSaveFolder& currentRaw,
                                 const MiitopiaSaveSummary& currentSummary,
                                 const SprinkleEditSession& edit,
                                 bool& inOutSessionBackedUp,
                                 std::string& inOutSessionBackupDir,
                                 bool& outCreatedNewBackup,
                                 std::string& outBackupFolderName) {
    TxResult res;
    outCreatedNewBackup = false;
    outBackupFolderName.clear();

    if (!currentSummary.valid) {
        snprintf(res.message, sizeof(res.message), "Aborted: current save is not valid.");
        return res;
    }
    if (!currentSummary.regionWriteSupported) {
        snprintf(res.message, sizeof(res.message),
                 "Aborted: %s saves are read-only in v1.",
                 getRegionCode(currentSummary.detectedRegion));
        return res;
    }

    RawSaveFolder newRaw;
    std::string patchErr;
    if (!applySprinkleBatchToRaw(currentRaw, edit, newRaw, patchErr)) {
        snprintf(res.message, sizeof(res.message), "Aborted: %.140s", patchErr.c_str());
        return res;
    }

    return commitPreparedCommonSavEdit(paths, target, currentRaw, currentSummary, newRaw,
                                       "SPRINKLE", inOutSessionBackedUp, inOutSessionBackupDir,
                                       outCreatedNewBackup, outBackupFolderName);
}

TxResult commitGrubBatchEdit(const MtseStoragePaths& paths,
                             const SaveSourceInfo& target,
                             const RawSaveFolder& currentRaw,
                             const MiitopiaSaveSummary& currentSummary,
                             const GrubEditSession& edit,
                             bool& inOutSessionBackedUp,
                             std::string& inOutSessionBackupDir,
                             bool& outCreatedNewBackup,
                             std::string& outBackupFolderName) {
    TxResult res;
    outCreatedNewBackup = false;
    outBackupFolderName.clear();

    if (!currentSummary.valid) {
        snprintf(res.message, sizeof(res.message), "Aborted: current save is not valid.");
        return res;
    }
    if (!currentSummary.regionWriteSupported) {
        snprintf(res.message, sizeof(res.message),
                 "Aborted: %s saves are read-only in v1.",
                 getRegionCode(currentSummary.detectedRegion));
        return res;
    }

    RawSaveFolder newRaw;
    std::string patchErr;
    if (!applyGrubBatchToRaw(currentRaw, edit, newRaw, patchErr)) {
        snprintf(res.message, sizeof(res.message), "Aborted: %.140s", patchErr.c_str());
        return res;
    }

    return commitPreparedCommonSavEdit(paths, target, currentRaw, currentSummary, newRaw,
                                       "GRUB", inOutSessionBackedUp, inOutSessionBackupDir,
                                       outCreatedNewBackup, outBackupFolderName);
}

TxResult commitHeroMiiEdit(const MtseStoragePaths& paths,
                           const SaveSourceInfo& target,
                           const RawSaveFolder& currentRaw,
                           const MiitopiaSaveSummary& currentSummary,
                           const HeroMiiEditSession& edit,
                           bool& inOutSessionBackedUp,
                           std::string& inOutSessionBackupDir,
                           bool& outCreatedNewBackup,
                           std::string& outBackupFolderName) {
    TxResult res;
    outCreatedNewBackup = false;
    outBackupFolderName.clear();

    if (!currentSummary.valid) {
        snprintf(res.message, sizeof(res.message), "Aborted: current save is not valid.");
        return res;
    }
    if (!currentSummary.regionWriteSupported) {
        snprintf(res.message, sizeof(res.message),
                 "Aborted: %s saves are read-only.",
                 getRegionCode(currentSummary.detectedRegion));
        return res;
    }

    RawSaveFolder newRaw;
    std::string patchErr;
    if (!applyHeroMiiEditToRaw(currentRaw, edit, newRaw, patchErr)) {
        snprintf(res.message, sizeof(res.message), "Aborted: %.140s", patchErr.c_str());
        return res;
    }

    bool hadSessionBackup = inOutSessionBackedUp && !inOutSessionBackupDir.empty();
    std::string prevDir = inOutSessionBackupDir;
    BackupRecord bakRec;
    std::string bakErr;
    if (!ensureSessionBackup(paths, target, currentRaw, currentSummary,
                             inOutSessionBackedUp, inOutSessionBackupDir,
                             bakRec, bakErr)) {
        snprintf(res.message, sizeof(res.message),
                 "Aborted: backup failed (%.120s).", bakErr.c_str());
        return res;
    }

    outCreatedNewBackup = (!hadSessionBackup || prevDir != bakRec.fullPath);
    outBackupFolderName = bakRec.folderName;

    // singleFileIndex = 1 -> MIITOPIA_SAVE_FILES[1] ("hero.sav")
    return executeTransactionalSaveWrite(paths, target, currentRaw, newRaw,
                                         inOutSessionBackupDir, "HERO_EDIT", 1);
}

TxResult commitRelationshipBatchEdit(const MtseStoragePaths& paths,
                                     const SaveSourceInfo& target,
                                     const RawSaveFolder& currentRaw,
                                     const MiitopiaSaveSummary& currentSummary,
                                     const RelationshipEditSession& edit,
                                     bool& inOutSessionBackedUp,
                                     std::string& inOutSessionBackupDir,
                                     bool& outCreatedNewBackup,
                                     std::string& outBackupFolderName) {
    TxResult res;
    outCreatedNewBackup = false;
    outBackupFolderName.clear();

    if (!currentSummary.valid) {
        snprintf(res.message, sizeof(res.message), "Aborted: current save is not valid.");
        return res;
    }
    if (!currentSummary.regionWriteSupported) {
        snprintf(res.message, sizeof(res.message),
                 "Aborted: %s saves are read-only.",
                 getRegionCode(currentSummary.detectedRegion));
        return res;
    }

    RawSaveFolder newRaw;
    std::string patchErr;
    if (!applyRelationshipBatchToRaw(currentRaw, edit, newRaw, patchErr)) {
        snprintf(res.message, sizeof(res.message), "Aborted: %.140s", patchErr.c_str());
        return res;
    }

    bool hadSessionBackup = inOutSessionBackedUp && !inOutSessionBackupDir.empty();
    std::string prevDir = inOutSessionBackupDir;
    BackupRecord bakRec;
    std::string bakErr;
    if (!ensureSessionBackup(paths, target, currentRaw, currentSummary,
                             inOutSessionBackedUp, inOutSessionBackupDir,
                             bakRec, bakErr)) {
        snprintf(res.message, sizeof(res.message),
                 "Aborted: backup failed (%.120s).", bakErr.c_str());
        return res;
    }

    outCreatedNewBackup = (!hadSessionBackup || prevDir != bakRec.fullPath);
    outBackupFolderName = bakRec.folderName;

    // singleFileIndex = 1 -> MIITOPIA_SAVE_FILES[1] ("hero.sav")
    return executeTransactionalSaveWrite(paths, target, currentRaw, newRaw,
                                         inOutSessionBackupDir, "REL_EDIT", 1);
}

TxResult commitEquipmentEdit(const MtseStoragePaths& paths,
                             const SaveSourceInfo& target,
                             const RawSaveFolder& currentRaw,
                             const MiitopiaSaveSummary& currentSummary,
                             const EquipmentEditSession& edit,
                             bool& inOutSessionBackedUp,
                             std::string& inOutSessionBackupDir,
                             bool& outCreatedNewBackup,
                             std::string& outBackupFolderName) {
    TxResult res;
    outCreatedNewBackup = false;
    outBackupFolderName.clear();

    if (!currentSummary.valid) {
        snprintf(res.message, sizeof(res.message), "Aborted: current save is not valid.");
        return res;
    }
    if (!currentSummary.regionWriteSupported) {
        snprintf(res.message, sizeof(res.message),
                 "Aborted: %s saves are read-only.",
                 getRegionCode(currentSummary.detectedRegion));
        return res;
    }

    RawSaveFolder newRaw;
    std::string patchErr;
    if (!applyEquipmentEditToRaw(currentRaw, edit, newRaw, patchErr)) {
        snprintf(res.message, sizeof(res.message), "Aborted: %.140s", patchErr.c_str());
        return res;
    }

    bool hadSessionBackup = inOutSessionBackedUp && !inOutSessionBackupDir.empty();
    std::string prevDir = inOutSessionBackupDir;
    std::unique_ptr<BackupRecord> bakRec(new BackupRecord());
    std::string bakErr;
    if (!ensureSessionBackup(paths, target, currentRaw, currentSummary,
                             inOutSessionBackedUp, inOutSessionBackupDir,
                             *bakRec, bakErr)) {
        snprintf(res.message, sizeof(res.message),
                 "Aborted: backup failed (%.120s).", bakErr.c_str());
        return res;
    }

    outCreatedNewBackup = (!hadSessionBackup || prevDir != bakRec->fullPath);
    outBackupFolderName = bakRec->folderName;

    // singleFileIndex = -1 -> writes both modified common.sav and hero.sav atomically.
    return executeTransactionalSaveWrite(paths, target, currentRaw, newRaw,
                                         inOutSessionBackupDir, "EQUIP_EDIT", -1);
}

TxResult restoreFromBackup(const MtseStoragePaths& paths,
                           const SaveSourceInfo& target,
                           SaveRegion targetRegion,
                           const BackupRecord& backup) {
    TxResult res;
    if (!areRegionsCompatibleForRestore(backup.region, targetRegion, target.type)) {
        snprintf(res.message, sizeof(res.message),
                 "Restore refused: backup (%s) incompatible with target (%s).",
                 getRegionCode(backup.region), getRegionCode(targetRegion));
        return res;
    }

    RawSaveFolder backupRaw;
    std::string verifyErr;
    if (!verifyBackupFolder(backup, backupRaw, verifyErr)) {
        snprintf(res.message, sizeof(res.message),
                 "Restore refused: %s", verifyErr.c_str());
        return res;
    }

    // Best-effort read of current target (may be partial during crash recovery).
    RawSaveFolder currentRaw;
    loadRawSaveFolder(target, currentRaw);

    res = executeTransactionalSaveWrite(paths, target, currentRaw, backupRaw,
                                        backup.fullPath, "RESTORE");
    if (res.ok && (target.type == SOURCE_CHECKPOINT || target.type == SOURCE_TEST_FOLDER)) {
        cleanupMtseTempFilesInDir(target.sdDirPath, true, true);
    }
    return res;
}

static bool parsePendingTxFile(const std::string& path, PendingTransaction& outTx) {
    std::string text;
    if (!readTextFile(path, text)) return false;

    bool sawVersion = false;
    bool sawPre[MIITOPIA_FILE_COUNT] = {false};
    bool sawPost[MIITOPIA_FILE_COUNT] = {false};

    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = (nl == std::string::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? text.size() : (nl + 1);
        line = trimLineEnding(line);
        if (line.empty()) continue;

        std::string key, val;
        if (!parseKeyValueLine(line, key, val)) continue;

        if (key == "version") {
            sawVersion = (val == "1");
        } else if (key == "operation") {
            snprintf(outTx.operation, sizeof(outTx.operation), "%s", val.c_str());
        } else if (key == "timestamp") {
            snprintf(outTx.timestamp, sizeof(outTx.timestamp), "%s", val.c_str());
        } else if (key == "target_type") {
            int st = atoi(val.c_str());
            if (st >= SOURCE_CARTRIDGE && st <= SOURCE_TEST_FOLDER) {
                outTx.target.type = (SaveSourceType)st;
            }
        } else if (key == "target_media_type") {
            outTx.target.mediaType = (u32)strtoul(val.c_str(), nullptr, 10);
        } else if (key == "target_title_low_id") {
            outTx.target.titleLowId = (u32)strtoul(val.c_str(), nullptr, 16);
        } else if (key == "target_hint_region") {
            int rg = atoi(val.c_str());
            if (rg >= REGION_UNKNOWN && rg <= REGION_US_OR_EU) {
                outTx.target.hintRegion = (SaveRegion)rg;
            }
        } else if (key == "target_label") {
            snprintf(outTx.target.displayLabel, sizeof(outTx.target.displayLabel), "%s", val.c_str());
        } else if (key == "target_sublabel") {
            snprintf(outTx.target.subLabel, sizeof(outTx.target.subLabel), "%s", val.c_str());
        } else if (key == "target_sd_dir") {
            snprintf(outTx.target.sdDirPath, sizeof(outTx.target.sdDirPath), "%s", val.c_str());
        } else if (key == "region") {
            int rg = atoi(val.c_str());
            if (rg >= REGION_UNKNOWN && rg <= REGION_US_OR_EU) {
                outTx.region = (SaveRegion)rg;
            }
        } else if (key == "backup_dir") {
            outTx.backupDir = val;
        } else {
            for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
                char kPre[24], kPost[24];
                snprintf(kPre, sizeof(kPre), "pre%d_sha256", i);
                snprintf(kPost, sizeof(kPost), "post%d_sha256", i);
                if (key == kPre && isValidSha256Hex(val.c_str())) {
                    snprintf(outTx.preSha256[i], sizeof(outTx.preSha256[i]), "%s", val.c_str());
                    sawPre[i] = true;
                } else if (key == kPost && isValidSha256Hex(val.c_str())) {
                    snprintf(outTx.postSha256[i], sizeof(outTx.postSha256[i]), "%s", val.c_str());
                    sawPost[i] = true;
                }
            }
        }
    }

    if (!sawVersion || outTx.target.displayLabel[0] == '\0') return false;
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        if (!sawPre[i] || !sawPost[i]) return false;
    }
    return true;
}

bool inspectPendingTransaction(const MtseStoragePaths& paths,
                               const std::vector<SaveSourceInfo>& discoveredSources,
                               PendingTransaction& outTx) {
    outTx = PendingTransaction();

    if (isFile(paths.pendingTxPath)) {
        outTx.exists = true;
        outTx.parseOk = parsePendingTxFile(paths.pendingTxPath, outTx);
        if (!outTx.parseOk) {
            outTx.diagnosis = RECOVERY_PARTIAL_MISMATCH;
            snprintf(outTx.summaryMessage, sizeof(outTx.summaryMessage),
                     "Unreadable pending_tx.txt journal detected. Inspect backups before editing.");
            return true;
        }

        if (!outTx.backupDir.empty()) {
            BackupRecord brec;
            RawSaveFolder dummyRaw;
            std::string berr;
            outTx.backupValid = loadBackupManifest(outTx.backupDir, brec) &&
                                verifyBackupFolder(brec, dummyRaw, berr);
        }

        if (outTx.target.type == SOURCE_CHECKPOINT || outTx.target.type == SOURCE_TEST_FOLDER) {
            bool hasTmp = false;
            bool hasPrev = false;
            outTx.hasTempFiles = dirHasLeftoverMtseTempFiles(outTx.target.sdDirPath, hasTmp, hasPrev);
        }

        RawSaveFolder curRaw;
        outTx.targetReadable = loadRawSaveFolder(outTx.target, curRaw);
        if (outTx.targetReadable) {
            for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
                if (!curRaw.files[i].present) continue;
                char curHex[65];
                sha256Hex(curRaw.files[i].bytes.empty() ? nullptr : curRaw.files[i].bytes.data(),
                          curRaw.files[i].bytes.size(), curHex);
                if (sha256HexEqual(curHex, outTx.preSha256[i])) {
                    outTx.matchesPreCount++;
                }
                if (sha256HexEqual(curHex, outTx.postSha256[i])) {
                    outTx.matchesPostCount++;
                }
            }
        }

        if (outTx.matchesPostCount == MIITOPIA_FILE_COUNT) {
            outTx.diagnosis = RECOVERY_COMPLETE_POST;
            snprintf(outTx.summaryMessage, sizeof(outTx.summaryMessage),
                     "Previous %s finished (7/7 post-edit SHA-256 match). Safe to clear journal.",
                     outTx.operation[0] ? outTx.operation : "write");
        } else if (outTx.matchesPreCount == MIITOPIA_FILE_COUNT) {
            outTx.diagnosis = RECOVERY_INTACT_PRE;
            snprintf(outTx.summaryMessage, sizeof(outTx.summaryMessage),
                     "Target matches pre-edit state (7/7 SHA-256). Safe to clear journal.");
        } else {
            outTx.diagnosis = RECOVERY_PARTIAL_MISMATCH;
            snprintf(outTx.summaryMessage, sizeof(outTx.summaryMessage),
                     "Interrupted write detected (pre %d/7, post %d/7). %s",
                     outTx.matchesPreCount, outTx.matchesPostCount,
                     outTx.backupValid ? "Restore verified backup with [A]."
                                       : "Backup missing or invalid; do not edit.");
        }
        return true;
    }

    // No pending_tx.txt; scan SD save folders for orphaned .mtse.tmp / .mtse.prev files.
    for (size_t i = 0; i < discoveredSources.size(); i++) {
        const SaveSourceInfo& src = discoveredSources[i];
        if (src.type != SOURCE_CHECKPOINT && src.type != SOURCE_TEST_FOLDER) continue;

        bool hasTmp = false;
        bool hasPrev = false;
        if (!dirHasLeftoverMtseTempFiles(src.sdDirPath, hasTmp, hasPrev)) continue;

        outTx.exists = true;
        outTx.parseOk = true;
        snprintf(outTx.operation, sizeof(outTx.operation), "TEMP_CLEAN");
        outTx.target = src;
        outTx.region = src.hintRegion;
        outTx.hasTempFiles = true;

        RawSaveFolder curRaw;
        MiitopiaSaveSummary sum;
        memset(&sum, 0, sizeof(sum));
        outTx.targetReadable = loadRawSaveFolder(src, curRaw);
        bool targetValid = outTx.targetReadable &&
                           validateAndParseSave(curRaw, src.hintRegion, src.type, sum);
        if (targetValid) {
            outTx.region = sum.detectedRegion;
        }

        if (!targetValid || hasPrev) {
            std::vector<BackupRecord> compat;
            listCompatibleBackups(paths, outTx.region, src.type, compat, nullptr);
            for (size_t b = 0; b < compat.size(); b++) {
                RawSaveFolder dummyRaw;
                std::string berr;
                if (verifyBackupFolder(compat[b], dummyRaw, berr)) {
                    outTx.backupDir = compat[b].fullPath;
                    outTx.backupValid = true;
                    break;
                }
            }
            outTx.diagnosis = RECOVERY_PARTIAL_MISMATCH;
            snprintf(outTx.summaryMessage, sizeof(outTx.summaryMessage),
                     "Leftover temp files (%s%s) found in %s. Review before editing.",
                     hasTmp ? ".mtse.tmp" : "",
                     (hasTmp && hasPrev) ? " + " : (hasPrev ? ".mtse.prev" : ""),
                     src.displayLabel);
        } else {
            outTx.diagnosis = RECOVERY_ORPHAN_TEMP_FILES;
            snprintf(outTx.summaryMessage, sizeof(outTx.summaryMessage),
                     "Leftover .mtse.tmp files found; all 7 save files are intact. Safe to clean.");
        }
        return true;
    }

    return false;
}

bool cleanupPendingTransaction(const MtseStoragePaths& paths,
                               const PendingTransaction& tx) {
    if (tx.target.type == SOURCE_CHECKPOINT || tx.target.type == SOURCE_TEST_FOLDER) {
        if (tx.target.sdDirPath[0] != '\0') {
            cleanupMtseTempFilesInDir(tx.target.sdDirPath, true, true);
            bool hasTmp = false;
            bool hasPrev = false;
            if (dirHasLeftoverMtseTempFiles(tx.target.sdDirPath, hasTmp, hasPrev)) {
                return false;
            }
        }
    }

    if (isFile(paths.pendingTxPath)) {
        if (remove(paths.pendingTxPath.c_str()) != 0 && isFile(paths.pendingTxPath)) {
            return false;
        }
    }
    return true;
}
