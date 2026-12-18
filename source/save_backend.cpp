#include "save_backend.h"

#include <algorithm>
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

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
