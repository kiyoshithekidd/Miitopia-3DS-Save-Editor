#include "save_backend.h"
#include "sha256.h"

#include <algorithm>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#if defined(_WIN32)
#include <direct.h>
#endif

SafeArchive::SafeArchive(u32 archiveId, FS_Path path) : mArchive(0) {
#ifdef HOST_TEST
    (void)archiveId;
    (void)path;
#else
    if (R_FAILED(FSUSER_OpenArchive(&mArchive, (FS_ArchiveID)archiveId, path))) {
        mArchive = 0;
    }
#endif
}

SafeArchive::~SafeArchive() {
#ifndef HOST_TEST
    if (mArchive != 0) {
        FSUSER_CloseArchive(mArchive);
        mArchive = 0;
    }
#endif
}

static bool containsInsensitive(const char* haystack, const char* needle) {
    if (!haystack || !needle) return false;
    size_t nlen = strlen(needle);
    if (nlen == 0) return true;
    for (const char* p = haystack; *p != '\0'; p++) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0' &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return true;
    }
    return false;
}

static bool startsWithPrefixCaseInsensitive(const char* name, const char* prefix5) {
    if (!name || !prefix5) return false;
    for (size_t i = 0; i < 5; i++) {
        if (name[i] == '\0') return false;
        if (tolower((unsigned char)name[i]) != tolower((unsigned char)prefix5[i])) {
            return false;
        }
    }
    char next = name[5];
    return (next == '\0' || next == ' ' || next == '_');
}

static SaveRegion matchCheckpointTitleFolder(const char* folderName, u32& outTitleLowId) {
    if (!folderName || folderName[0] == '.') return REGION_UNKNOWN;

    // Demos and Casting Call share the 20-bit UniqueId; skip them explicitly.
    if (containsInsensitive(folderName, "demo") ||
        containsInsensitive(folderName, "casting") ||
        strstr(folderName, "\xE4\xBD\x93\xE9\xA8\x93\xE7\x89\x88") != nullptr) {
        return REGION_UNKNOWN;
    }

    auto matchesHexPrefix = [&](const char* hex5) -> bool {
        if (strlen(folderName) >= 7 &&
            folderName[0] == '0' &&
            tolower((unsigned char)folderName[1]) == 'x') {
            for (int i = 0; i < 5; i++) {
                if (tolower((unsigned char)folderName[2 + i]) != tolower((unsigned char)hex5[i])) {
                    return false;
                }
            }
            char c = folderName[7];
            return (c == '\0' || c == ' ' || c == '_');
        }
        return startsWithPrefixCaseInsensitive(folderName, hex5);
    };

    if (matchesHexPrefix("01B4E")) {
        outTitleLowId = MIITOPIA_TITLE_LOW_US;
        return REGION_US;
    }
    if (matchesHexPrefix("01B4F")) {
        outTitleLowId = MIITOPIA_TITLE_LOW_EU;
        return REGION_EU;
    }
    if (matchesHexPrefix("01788")) {
        outTitleLowId = MIITOPIA_TITLE_LOW_JP;
        return REGION_JP;
    }
    return REGION_UNKNOWN;
}

static bool isDirectoryPath(const char* path) {
    struct stat st;
    if (stat(path, &st) != 0) return false;
    return S_ISDIR(st.st_mode);
}

static bool isRegularFilePath(const char* path) {
    struct stat st;
    if (stat(path, &st) != 0) return false;
    return S_ISREG(st.st_mode);
}

void discoverCheckpointSourcesAt(const char* checkpointSavesRoot, std::vector<SaveSourceInfo>& outSources) {
    if (!checkpointSavesRoot || !isDirectoryPath(checkpointSavesRoot)) return;

    DIR* rootDir = opendir(checkpointSavesRoot);
    if (!rootDir) return;

    std::vector<std::string> titleFolders;
    struct dirent* ent = nullptr;
    while ((ent = readdir(rootDir)) != nullptr) {
        if (ent->d_name[0] == '.') continue;
        titleFolders.push_back(ent->d_name);
    }
    closedir(rootDir);

    std::sort(titleFolders.begin(), titleFolders.end());

    for (size_t i = 0; i < titleFolders.size(); i++) {
        u32 titleLowId = 0;
        SaveRegion reg = matchCheckpointTitleFolder(titleFolders[i].c_str(), titleLowId);
        if (reg == REGION_UNKNOWN) continue;

        std::string titlePath = std::string(checkpointSavesRoot) + "/" + titleFolders[i];
        if (!isDirectoryPath(titlePath.c_str())) continue;

        DIR* slotDir = opendir(titlePath.c_str());
        if (!slotDir) continue;

        std::vector<std::string> slotNames;
        struct dirent* slotEnt = nullptr;
        while ((slotEnt = readdir(slotDir)) != nullptr) {
            if (slotEnt->d_name[0] == '.') continue;
            std::string fullSlot = titlePath + "/" + slotEnt->d_name;
            if (isDirectoryPath(fullSlot.c_str())) {
                slotNames.push_back(slotEnt->d_name);
            }
        }
        closedir(slotDir);

        // Sort descending so newest timestamped Checkpoint backups appear first.
        std::sort(slotNames.begin(), slotNames.end(), std::greater<std::string>());

        for (size_t j = 0; j < slotNames.size(); j++) {
            SaveSourceInfo info;
            memset(&info, 0, sizeof(info));
            info.type = SOURCE_CHECKPOINT;
            info.hintRegion = reg;
            info.titleLowId = titleLowId;
            info.mediaType = MEDIATYPE_SD;
            snprintf(info.displayLabel, sizeof(info.displayLabel),
                     "Checkpoint (%s)", getRegionCode(reg));
            snprintf(info.subLabel, sizeof(info.subLabel),
                     "%s", slotNames[j].c_str());
            snprintf(info.sdDirPath, sizeof(info.sdDirPath),
                     "%s/%s", titlePath.c_str(), slotNames[j].c_str());
            outSources.push_back(info);
        }
    }
}

void discoverTestFolderAt(const char* testDirPath, std::vector<SaveSourceInfo>& outSources) {
    if (!testDirPath || !isDirectoryPath(testDirPath)) return;

    bool hasAnySaveFile = false;
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        std::string fpath = std::string(testDirPath) + "/" + MIITOPIA_SAVE_FILES[i];
        if (isRegularFilePath(fpath.c_str())) {
            hasAnySaveFile = true;
            break;
        }
    }
    if (!hasAnySaveFile) return;

    SaveSourceInfo info;
    memset(&info, 0, sizeof(info));
    info.type = SOURCE_TEST_FOLDER;
    info.hintRegion = REGION_UNKNOWN;
    info.titleLowId = 0;
    info.mediaType = MEDIATYPE_SD;
    snprintf(info.displayLabel, sizeof(info.displayLabel), "Test Save Folder");
    snprintf(info.subLabel, sizeof(info.subLabel), "%s", testDirPath);
    snprintf(info.sdDirPath, sizeof(info.sdDirPath), "%s", testDirPath);
    outSources.push_back(info);
}

#ifndef HOST_TEST
static bool probeArchiveHasCommonSav(u32 mediaType, u32 titleLowId) {
    u32 pathData[3] = {mediaType, titleLowId, MIITOPIA_TITLE_HIGH};
    FS_Path arcPath = {PATH_BINARY, 12, (const void*)pathData};
    SafeArchive arc(ARCHIVE_USER_SAVEDATA, arcPath);
    if (!arc.isOpen()) return false;

    Handle fh = 0;
    Result res = FSUSER_OpenFile(&fh, arc.get(), fsMakePath(PATH_ASCII, "/common.sav"), FS_OPEN_READ, 0);
    if (R_FAILED(res)) return false;
    FSFILE_Close(fh);
    return true;
}
#endif

void discoverSaveSources(std::vector<SaveSourceInfo>& outSources) {
    outSources.clear();

#ifndef HOST_TEST
    struct Candidate {
        u32 titleLowId;
        SaveRegion region;
    };
    static const Candidate CANDIDATES[3] = {
        {MIITOPIA_TITLE_LOW_US, REGION_US},
        {MIITOPIA_TITLE_LOW_EU, REGION_EU},
        {MIITOPIA_TITLE_LOW_JP, REGION_JP}
    };

    bool cardInserted = false;
    if (!R_FAILED(FSUSER_CardSlotIsInserted(&cardInserted)) && cardInserted) {
        for (int i = 0; i < 3; i++) {
            if (probeArchiveHasCommonSav(MEDIATYPE_GAME_CARD, CANDIDATES[i].titleLowId)) {
                SaveSourceInfo info;
                memset(&info, 0, sizeof(info));
                info.type = SOURCE_CARTRIDGE;
                info.hintRegion = CANDIDATES[i].region;
                info.titleLowId = CANDIDATES[i].titleLowId;
                info.mediaType = MEDIATYPE_GAME_CARD;
                snprintf(info.displayLabel, sizeof(info.displayLabel),
                         "Cartridge (%s)", getRegionCode(CANDIDATES[i].region));
                snprintf(info.subLabel, sizeof(info.subLabel),
                         "Live Game Card 00040000%08lX", (unsigned long)CANDIDATES[i].titleLowId);
                outSources.push_back(info);
            }
        }
    }

    for (int i = 0; i < 3; i++) {
        if (probeArchiveHasCommonSav(MEDIATYPE_SD, CANDIDATES[i].titleLowId)) {
            SaveSourceInfo info;
            memset(&info, 0, sizeof(info));
            info.type = SOURCE_SD_DIGITAL;
            info.hintRegion = CANDIDATES[i].region;
            info.titleLowId = CANDIDATES[i].titleLowId;
            info.mediaType = MEDIATYPE_SD;
            snprintf(info.displayLabel, sizeof(info.displayLabel),
                     "SD Digital (%s)", getRegionCode(CANDIDATES[i].region));
            snprintf(info.subLabel, sizeof(info.subLabel),
                     "Live Installed 00040000%08lX", (unsigned long)CANDIDATES[i].titleLowId);
            outSources.push_back(info);
        }
    }

    discoverCheckpointSourcesAt("sdmc:/3ds/Checkpoint/saves", outSources);
    discoverTestFolderAt("sdmc:/3ds/mtse/test_save", outSources);
#endif
}

bool loadRawSaveFromDir(const char* dirPath, RawSaveFolder& outRaw) {
    outRaw = RawSaveFolder();
    if (!dirPath || !isDirectoryPath(dirPath)) return false;

    bool anyRead = false;
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        std::string fullPath = std::string(dirPath) + "/" + MIITOPIA_SAVE_FILES[i];
        struct stat st;
        if (stat(fullPath.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
            continue;
        }
        if (st.st_size < 0 || (u64)st.st_size > 16ULL * 1024ULL * 1024ULL) {
            continue;
        }

        FILE* f = fopen(fullPath.c_str(), "rb");
        if (!f) continue;

        RawSaveFile& rf = outRaw.files[i];
        rf.present = true;
        rf.size = (u64)st.st_size;
        rf.bytes.resize((size_t)rf.size);

        if (rf.size > 0) {
            size_t totalRead = 0;
            while (totalRead < rf.bytes.size()) {
                size_t got = fread(rf.bytes.data() + totalRead, 1, rf.bytes.size() - totalRead, f);
                if (got == 0) break;
                totalRead += got;
            }
            rf.bytes.resize(totalRead);
        }
        fclose(f);
        anyRead = true;
    }

    return anyRead;
}

bool loadRawSaveFolder(const SaveSourceInfo& src, RawSaveFolder& outRaw) {
    if (src.type == SOURCE_CHECKPOINT || src.type == SOURCE_TEST_FOLDER) {
        return loadRawSaveFromDir(src.sdDirPath, outRaw);
    }

#ifdef HOST_TEST
    return false;
#else
    outRaw = RawSaveFolder();
    u32 pathData[3] = {src.mediaType, src.titleLowId, MIITOPIA_TITLE_HIGH};
    FS_Path arcPath = {PATH_BINARY, 12, (const void*)pathData};
    SafeArchive arc(ARCHIVE_USER_SAVEDATA, arcPath);
    if (!arc.isOpen()) return false;

    bool anyRead = false;
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        char relPath[64];
        snprintf(relPath, sizeof(relPath), "/%s", MIITOPIA_SAVE_FILES[i]);

        Handle fh = 0;
        Result res = FSUSER_OpenFile(&fh, arc.get(), fsMakePath(PATH_ASCII, relPath), FS_OPEN_READ, 0);
        if (R_FAILED(res)) continue;

        u64 fileSize = 0;
        if (!R_FAILED(FSFILE_GetSize(fh, &fileSize)) && fileSize <= 16ULL * 1024ULL * 1024ULL) {
            RawSaveFile& rf = outRaw.files[i];
            rf.present = true;
            rf.size = fileSize;
            rf.bytes.resize((size_t)fileSize);

            u64 offset = 0;
            while (offset < fileSize) {
                u32 chunkSize = (u32)((fileSize - offset) > 65536ULL ? 65536ULL : (fileSize - offset));
                u32 bytesRead = 0;
                if (R_FAILED(FSFILE_Read(fh, &bytesRead, offset, rf.bytes.data() + offset, chunkSize)) || bytesRead == 0) {
                    break;
                }
                offset += bytesRead;
            }
            rf.bytes.resize((size_t)offset);
            anyRead = true;
        }
        FSFILE_Close(fh);
    }

    return anyRead;
#endif
}

bool writeInspectLog(const char* outPath, const std::string& content) {
    if (!outPath || outPath[0] == '\0') return false;

#ifndef HOST_TEST
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/mtse", 0777);
#endif

    FILE* f = fopen(outPath, "wb");
    if (!f) return false;
    size_t written = fwrite(content.data(), 1, content.size(), f);
    fflush(f);
    fclose(f);
    return (written == content.size());
}

static bool makeSingleDir(const char* path) {
    if (!path || path[0] == '\0') return false;
    if (isDirectoryPath(path)) return true;
#if defined(_WIN32)
    int rc = _mkdir(path);
#else
    int rc = mkdir(path, 0777);
#endif
    if (rc == 0) return true;
    return (errno == EEXIST && isDirectoryPath(path));
}

bool ensureDirTree(const std::string& dirPath) {
    if (dirPath.empty()) return false;

    std::string norm = dirPath;
    for (size_t i = 0; i < norm.size(); i++) {
        if (norm[i] == '\\') norm[i] = '/';
    }
    while (norm.size() > 1 && norm[norm.size() - 1] == '/') {
        // Keep trailing slash on root paths like "/" or "C:/" or "sdmc:/".
        if (norm.size() == 3 && isalpha((unsigned char)norm[0]) && norm[1] == ':') break;
        if (norm == "sdmc:/") break;
        norm.pop_back();
    }
    if (isDirectoryPath(norm.c_str())) return true;

    size_t startPos = 0;
    if (norm.size() >= 6 && norm.compare(0, 6, "sdmc:/") == 0) {
        startPos = 6;
    } else if (norm.size() >= 3 && isalpha((unsigned char)norm[0]) && norm[1] == ':' && norm[2] == '/') {
        startPos = 3;
    } else if (norm[0] == '/') {
        startPos = 1;
    }

    for (size_t i = startPos; i < norm.size(); i++) {
        if (norm[i] == '/') {
            if (i > startPos) {
                std::string prefix = norm.substr(0, i);
                if (!makeSingleDir(prefix.c_str())) return false;
            }
        }
    }
    return makeSingleDir(norm.c_str());
}

bool writeWholeFileAndVerifySha256(const std::string& path,
                                    const std::vector<u8>& data,
                                    const char expectedHex[65]) {
    if (path.empty() || !isValidSha256Hex(expectedHex)) return false;

    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;

    size_t totalWritten = 0;
    while (totalWritten < data.size()) {
        size_t chunk = fwrite(data.data() + totalWritten, 1, data.size() - totalWritten, f);
        if (chunk == 0) {
            fclose(f);
            remove(path.c_str());
            return false;
        }
        totalWritten += chunk;
    }
    if (fflush(f) != 0 || fclose(f) != 0) {
        remove(path.c_str());
        return false;
    }

    struct stat st;
    if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
    if ((u64)st.st_size != (u64)data.size()) return false;

    FILE* rf = fopen(path.c_str(), "rb");
    if (!rf) return false;

    std::vector<u8> readBack(data.size());
    size_t totalRead = 0;
    while (totalRead < readBack.size()) {
        size_t got = fread(readBack.data() + totalRead, 1, readBack.size() - totalRead, rf);
        if (got == 0) break;
        totalRead += got;
    }
    fclose(rf);
    if (totalRead != data.size()) return false;

    char actualHex[65];
    sha256Hex(readBack.empty() ? nullptr : readBack.data(), readBack.size(), actualHex);
    return sha256HexEqual(actualHex, expectedHex);
}

static std::string makeTempPath(const std::string& dirPath, const char* fileName, const char* suffix) {
    return dirPath + "/" + fileName + suffix;
}

bool dirHasLeftoverMtseTempFiles(const std::string& dirPath, bool& outHasTmp, bool& outHasPrev) {
    outHasTmp = false;
    outHasPrev = false;
    if (dirPath.empty() || !isDirectoryPath(dirPath.c_str())) return false;

    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        std::string tmpPath = makeTempPath(dirPath, MIITOPIA_SAVE_FILES[i], ".mtse.tmp");
        std::string prevPath = makeTempPath(dirPath, MIITOPIA_SAVE_FILES[i], ".mtse.prev");
        if (isRegularFilePath(tmpPath.c_str())) outHasTmp = true;
        if (isRegularFilePath(prevPath.c_str())) outHasPrev = true;
    }
    return outHasTmp || outHasPrev;
}

void cleanupMtseTempFilesInDir(const std::string& dirPath, bool removeTmp, bool removePrev) {
    if (dirPath.empty() || !isDirectoryPath(dirPath.c_str())) return;

    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        if (removeTmp) {
            std::string tmpPath = makeTempPath(dirPath, MIITOPIA_SAVE_FILES[i], ".mtse.tmp");
            if (isRegularFilePath(tmpPath.c_str())) {
                remove(tmpPath.c_str());
            }
        }
        if (removePrev) {
            std::string prevPath = makeTempPath(dirPath, MIITOPIA_SAVE_FILES[i], ".mtse.prev");
            if (isRegularFilePath(prevPath.c_str())) {
                remove(prevPath.c_str());
            }
        }
    }
}

static void rollbackAtomicDirSwap(const std::string& dir, const bool hadOrig[MIITOPIA_FILE_COUNT],
                                  const bool swapped[MIITOPIA_FILE_COUNT]) {
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        if (!swapped[i]) continue;
        std::string origPath = dir + "/" + MIITOPIA_SAVE_FILES[i];
        std::string prevPath = makeTempPath(dir, MIITOPIA_SAVE_FILES[i], ".mtse.prev");
        if (hadOrig[i] && isRegularFilePath(prevPath.c_str())) {
            remove(origPath.c_str());
            rename(prevPath.c_str(), origPath.c_str());
        } else {
            remove(origPath.c_str());
        }
    }
    cleanupMtseTempFilesInDir(dir, true, true);
}

bool writeRawSaveToDirAtomic(const char* dirPath,
                             const RawSaveFolder& newRaw,
                             const char expectedPostSha256[MIITOPIA_FILE_COUNT][65],
                             std::string& outError,
                             int singleFileIndex) {
    outError.clear();
    if (singleFileIndex < -1 || singleFileIndex >= MIITOPIA_FILE_COUNT) {
        outError = "Invalid single file index.";
        return false;
    }
    if (!dirPath || !isDirectoryPath(dirPath)) {
        outError = "Target directory does not exist.";
        return false;
    }

    int startIdx = (singleFileIndex >= 0) ? singleFileIndex : 0;
    int endIdx = (singleFileIndex >= 0) ? singleFileIndex : (MIITOPIA_FILE_COUNT - 1);

    std::string dir(dirPath);
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        if (!newRaw.files[i].present || !isValidSha256Hex(expectedPostSha256[i])) {
            outError = std::string("Missing source data or hash for ") + MIITOPIA_SAVE_FILES[i];
            return false;
        }
        char memHex[65];
        sha256Hex(newRaw.files[i].bytes.empty() ? nullptr : newRaw.files[i].bytes.data(),
                  newRaw.files[i].bytes.size(), memHex);
        if (!sha256HexEqual(memHex, expectedPostSha256[i])) {
            outError = std::string("In-memory hash mismatch for ") + MIITOPIA_SAVE_FILES[i];
            return false;
        }
    }

    // Phase 1: Stage and verify temp file(s) without touching originals.
    for (int i = startIdx; i <= endIdx; i++) {
        std::string tmpPath = makeTempPath(dir, MIITOPIA_SAVE_FILES[i], ".mtse.tmp");
        if (!writeWholeFileAndVerifySha256(tmpPath, newRaw.files[i].bytes, expectedPostSha256[i])) {
            cleanupMtseTempFilesInDir(dir, true, false);
            outError = std::string("Failed staging ") + MIITOPIA_SAVE_FILES[i] + ".mtse.tmp";
            return false;
        }
    }

    // Phase 2: Move target original(s) to .mtse.prev and rename verified .mtse.tmp file(s) into place.
    bool hadOrig[MIITOPIA_FILE_COUNT];
    bool swapped[MIITOPIA_FILE_COUNT];
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        hadOrig[i] = false;
        swapped[i] = false;
    }

    for (int i = startIdx; i <= endIdx; i++) {
        std::string origPath = dir + "/" + MIITOPIA_SAVE_FILES[i];
        std::string tmpPath = makeTempPath(dir, MIITOPIA_SAVE_FILES[i], ".mtse.tmp");
        std::string prevPath = makeTempPath(dir, MIITOPIA_SAVE_FILES[i], ".mtse.prev");

        if (isRegularFilePath(prevPath.c_str())) {
            remove(prevPath.c_str());
        }
        if (isRegularFilePath(origPath.c_str())) {
            hadOrig[i] = true;
            if (rename(origPath.c_str(), prevPath.c_str()) != 0) {
                rollbackAtomicDirSwap(dir, hadOrig, swapped);
                outError = std::string("Failed moving original ") + MIITOPIA_SAVE_FILES[i];
                return false;
            }
        }
        if (rename(tmpPath.c_str(), origPath.c_str()) != 0) {
            if (hadOrig[i] && isRegularFilePath(prevPath.c_str())) {
                rename(prevPath.c_str(), origPath.c_str());
            }
            rollbackAtomicDirSwap(dir, hadOrig, swapped);
            outError = std::string("Failed swapping in ") + MIITOPIA_SAVE_FILES[i];
            return false;
        }
        swapped[i] = true;
    }

    // Phase 3: Re-read all 7 final files from disk and verify SHA-256 before removing .mtse.prev.
    RawSaveFolder verifyRaw;
    if (!loadRawSaveFromDir(dir.c_str(), verifyRaw)) {
        rollbackAtomicDirSwap(dir, hadOrig, swapped);
        outError = "Failed re-reading target directory after swap.";
        return false;
    }
    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        if (!verifyRaw.files[i].present ||
            verifyRaw.files[i].bytes.size() != newRaw.files[i].bytes.size()) {
            rollbackAtomicDirSwap(dir, hadOrig, swapped);
            outError = std::string("Post-swap size mismatch on ") + MIITOPIA_SAVE_FILES[i];
            return false;
        }
        char actualHex[65];
        sha256Hex(verifyRaw.files[i].bytes.empty() ? nullptr : verifyRaw.files[i].bytes.data(),
                  verifyRaw.files[i].bytes.size(), actualHex);
        if (!sha256HexEqual(actualHex, expectedPostSha256[i])) {
            rollbackAtomicDirSwap(dir, hadOrig, swapped);
            outError = std::string("Post-swap SHA-256 mismatch on ") + MIITOPIA_SAVE_FILES[i];
            return false;
        }
    }

    cleanupMtseTempFilesInDir(dir, true, true);
    return true;
}

bool writeRawSaveFolderTransactional(const SaveSourceInfo& target,
                                     const RawSaveFolder& newRaw,
                                     const char expectedPostSha256[MIITOPIA_FILE_COUNT][65],
                                     std::string& outError,
                                     int singleFileIndex) {
    if (singleFileIndex < -1 || singleFileIndex >= MIITOPIA_FILE_COUNT) {
        outError = "Invalid single file index.";
        return false;
    }
    if (target.type == SOURCE_CHECKPOINT || target.type == SOURCE_TEST_FOLDER) {
        return writeRawSaveToDirAtomic(target.sdDirPath, newRaw, expectedPostSha256,
                                       outError, singleFileIndex);
    }

#ifdef HOST_TEST
    (void)newRaw;
    (void)expectedPostSha256;
    outError = "Live archive writes are unavailable in HOST_TEST.";
    return false;
#else
    outError.clear();
    int startIdx = (singleFileIndex >= 0) ? singleFileIndex : 0;
    int endIdx = (singleFileIndex >= 0) ? singleFileIndex : (MIITOPIA_FILE_COUNT - 1);

    for (int i = 0; i < MIITOPIA_FILE_COUNT; i++) {
        if (!newRaw.files[i].present || !isValidSha256Hex(expectedPostSha256[i])) {
            outError = std::string("Missing source data or hash for ") + MIITOPIA_SAVE_FILES[i];
            return false;
        }
        char memHex[65];
        sha256Hex(newRaw.files[i].bytes.empty() ? nullptr : newRaw.files[i].bytes.data(),
                  newRaw.files[i].bytes.size(), memHex);
        if (!sha256HexEqual(memHex, expectedPostSha256[i])) {
            outError = std::string("In-memory hash mismatch for ") + MIITOPIA_SAVE_FILES[i];
            return false;
        }
    }

    u32 pathData[3] = {target.mediaType, target.titleLowId, MIITOPIA_TITLE_HIGH};
    FS_Path arcPath = {PATH_BINARY, 12, (const void*)pathData};
    SafeArchive arc(ARCHIVE_USER_SAVEDATA, arcPath);
    if (!arc.isOpen()) {
        outError = "Failed to open live save archive for writing.";
        return false;
    }

    // Write selected file(s) first; only commit if every write succeeds.
    for (int i = startIdx; i <= endIdx; i++) {
        char relPath[64];
        snprintf(relPath, sizeof(relPath), "/%s", MIITOPIA_SAVE_FILES[i]);

        Handle fh = 0;
        Result res = FSUSER_OpenFile(&fh, arc.get(), fsMakePath(PATH_ASCII, relPath),
                                     FS_OPEN_WRITE | FS_OPEN_CREATE, 0);
        if (R_FAILED(res)) {
            outError = std::string("Failed opening live file ") + MIITOPIA_SAVE_FILES[i];
            return false;
        }

        u64 fileSize = (u64)newRaw.files[i].bytes.size();
        res = FSFILE_SetSize(fh, fileSize);
        if (R_FAILED(res)) {
            FSFILE_Close(fh);
            outError = std::string("Failed sizing live file ") + MIITOPIA_SAVE_FILES[i];
            return false;
        }

        u64 offset = 0;
        while (offset < fileSize) {
            u32 chunkSize = (u32)((fileSize - offset) > 65536ULL ? 65536ULL : (fileSize - offset));
            u32 bytesWritten = 0;
            res = FSFILE_Write(fh, &bytesWritten, offset,
                               newRaw.files[i].bytes.data() + offset,
                               chunkSize, FS_WRITE_FLUSH);
            if (R_FAILED(res) || bytesWritten != chunkSize) {
                FSFILE_Close(fh);
                outError = std::string("Failed writing live file ") + MIITOPIA_SAVE_FILES[i];
                return false;
            }
            offset += bytesWritten;
        }
        FSFILE_Close(fh);
    }

    Result commitRes = FSUSER_ControlArchive(arc.get(), ARCHIVE_ACTION_COMMIT_SAVE_DATA,
                                             nullptr, 0, nullptr, 0);
    if (R_FAILED(commitRes)) {
        outError = "Failed committing live save archive.";
        return false;
    }

    return true;
#endif
}
