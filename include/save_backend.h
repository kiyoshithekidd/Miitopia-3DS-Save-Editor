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
