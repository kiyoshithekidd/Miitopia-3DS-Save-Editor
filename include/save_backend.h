#pragma once

#include "miitopia_save.h"

#include <string>
#include <vector>

class SafeArchive {
private:
    FS_Archive mArchive;
public:
    SafeArchive(u32 archiveId, FS_Path path);
    ~SafeArchive();

    FS_Archive get() const { return mArchive; }
    bool isOpen() const { return mArchive != 0; }

    SafeArchive(const SafeArchive&) = delete;
    SafeArchive& operator=(const SafeArchive&) = delete;
};

void discoverCheckpointSourcesAt(const char* checkpointSavesRoot, std::vector<SaveSourceInfo>& outSources);
void discoverTestFolderAt(const char* testDirPath, std::vector<SaveSourceInfo>& outSources);
void discoverSaveSources(std::vector<SaveSourceInfo>& outSources);

bool loadRawSaveFromDir(const char* dirPath, RawSaveFolder& outRaw);
bool loadRawSaveFolder(const SaveSourceInfo& src, RawSaveFolder& outRaw);

bool writeInspectLog(const char* outPath, const std::string& content);

bool ensureDirTree(const std::string& dirPath);
bool writeWholeFileAndVerifySha256(const std::string& path,
                                    const std::vector<u8>& data,
                                    const char expectedHex[65]);

bool dirHasLeftoverMtseTempFiles(const std::string& dirPath, bool& outHasTmp, bool& outHasPrev);
void cleanupMtseTempFilesInDir(const std::string& dirPath, bool removeTmp, bool removePrev);

bool writeRawSaveToDirAtomic(const char* dirPath,
                             const RawSaveFolder& newRaw,
                             const char expectedPostSha256[MIITOPIA_FILE_COUNT][65],
                             std::string& outError,
                             int singleFileIndex = -1);

bool writeRawSaveFolderTransactional(const SaveSourceInfo& target,
                                     const RawSaveFolder& newRaw,
                                     const char expectedPostSha256[MIITOPIA_FILE_COUNT][65],
                                     std::string& outError,
                                     int singleFileIndex = -1);
