#pragma once

#include "miitopia_save.h"

#include <string>
#include <vector>

struct MtseStoragePaths {
    std::string rootDir;
    std::string backupsDir;
    std::string pendingTxPath;
    std::string inspectLogPath;
};

MtseStoragePaths defaultMtsePaths();
MtseStoragePaths makeMtsePaths(const std::string& rootDir);

struct BackupRecord {
    std::string folderName;
    std::string fullPath;
    std::string sourceKey;
    char sourceLabel[64];
    char sourceSubLabel[96];
    SaveSourceType sourceType;
    SaveRegion region;
    char timestamp[24];
    bool isInitial;
    bool complete;
    u64 fileSizes[MIITOPIA_FILE_COUNT];
    char fileSha256[MIITOPIA_FILE_COUNT][65];

    BackupRecord();
};

enum RecoveryDiagnosis {
    RECOVERY_NONE = 0,
    RECOVERY_INTACT_PRE,
    RECOVERY_COMPLETE_POST,
    RECOVERY_PARTIAL_MISMATCH,
    RECOVERY_ORPHAN_TEMP_FILES
};

struct PendingTransaction {
    bool exists;
    bool parseOk;
    char operation[16];
    SaveSourceInfo target;
    SaveRegion region;
    std::string backupDir;
    char timestamp[24];
    char preSha256[MIITOPIA_FILE_COUNT][65];
    char postSha256[MIITOPIA_FILE_COUNT][65];
    RecoveryDiagnosis diagnosis;
    int matchesPreCount;
    int matchesPostCount;
    bool backupValid;
    bool targetReadable;
    bool hasTempFiles;
    char summaryMessage[192];

    PendingTransaction();
};

struct TxResult {
    bool ok;
    int verifiedCount;
    bool journalLeftBehind;
    char message[192];

    TxResult();
};

void computeFolderSha256(const RawSaveFolder& raw, char outHex[MIITOPIA_FILE_COUNT][65]);
std::string makeSourceKey(const SaveSourceInfo& src, SaveRegion detectedRegion);
void formatTimestampDisplay(const char* yyyymmddHhmmss, char* out, size_t outSize);
bool areRegionsCompatibleForRestore(SaveRegion backupReg, SaveRegion targetReg, SaveSourceType targetType);

bool loadBackupManifest(const std::string& backupDir, BackupRecord& outRecord);
bool verifyBackupFolder(const BackupRecord& rec, RawSaveFolder& outLoadedRaw, std::string& outError);
int countBackupsForSource(const MtseStoragePaths& paths, const std::string& sourceKey);
void listCompatibleBackups(const MtseStoragePaths& paths,
                           SaveRegion targetRegion,
                           SaveSourceType targetType,
                           std::vector<BackupRecord>& outBackups,
                           int* outIncompleteCount = nullptr);

bool createWholeFolderBackup(const MtseStoragePaths& paths,
                             const SaveSourceInfo& src,
                             const RawSaveFolder& raw,
                             const MiitopiaSaveSummary& summary,
                             BackupRecord& outRecord,
                             std::string& outError);

bool ensureSessionBackup(const MtseStoragePaths& paths,
                         const SaveSourceInfo& src,
                         const RawSaveFolder& raw,
                         const MiitopiaSaveSummary& summary,
                         bool& inOutSessionBackedUp,
                         std::string& inOutSessionBackupDir,
                         BackupRecord& outRecord,
                         std::string& outError);

TxResult executeTransactionalSaveWrite(const MtseStoragePaths& paths,
                                       const SaveSourceInfo& target,
                                       const RawSaveFolder& currentTargetRaw,
                                       const RawSaveFolder& newRaw,
                                       const std::string& verifiedBackupDir,
                                       const char* operationName,
                                       int singleFileIndex = -1);

TxResult commitSingleResourceEdit(const MtseStoragePaths& paths,
                                  const SaveSourceInfo& target,
                                  const RawSaveFolder& currentRaw,
                                  const MiitopiaSaveSummary& currentSummary,
                                  ResourceField field,
                                  u32 newValue,
                                  bool& inOutSessionBackedUp,
                                  std::string& inOutSessionBackupDir,
                                  bool& outCreatedNewBackup,
                                  std::string& outBackupFolderName);

TxResult commitSprinkleBatchEdit(const MtseStoragePaths& paths,
                                 const SaveSourceInfo& target,
                                 const RawSaveFolder& currentRaw,
                                 const MiitopiaSaveSummary& currentSummary,
                                 const SprinkleEditSession& edit,
                                 bool& inOutSessionBackedUp,
                                 std::string& inOutSessionBackupDir,
                                 bool& outCreatedNewBackup,
                                 std::string& outBackupFolderName);

TxResult commitGrubBatchEdit(const MtseStoragePaths& paths,
                             const SaveSourceInfo& target,
                             const RawSaveFolder& currentRaw,
                             const MiitopiaSaveSummary& currentSummary,
                             const GrubEditSession& edit,
                             bool& inOutSessionBackedUp,
                             std::string& inOutSessionBackupDir,
                             bool& outCreatedNewBackup,
                             std::string& outBackupFolderName);

TxResult commitHeroMiiEdit(const MtseStoragePaths& paths,
                           const SaveSourceInfo& target,
                           const RawSaveFolder& currentRaw,
                           const MiitopiaSaveSummary& currentSummary,
                           const HeroMiiEditSession& edit,
                           bool& inOutSessionBackedUp,
                           std::string& inOutSessionBackupDir,
                           bool& outCreatedNewBackup,
                           std::string& outBackupFolderName);

TxResult commitRelationshipBatchEdit(const MtseStoragePaths& paths,
                                     const SaveSourceInfo& target,
                                     const RawSaveFolder& currentRaw,
                                     const MiitopiaSaveSummary& currentSummary,
                                     const RelationshipEditSession& edit,
                                     bool& inOutSessionBackedUp,
                                     std::string& inOutSessionBackupDir,
                                     bool& outCreatedNewBackup,
                                     std::string& outBackupFolderName);

TxResult commitEquipmentEdit(const MtseStoragePaths& paths,
                             const SaveSourceInfo& target,
                             const RawSaveFolder& currentRaw,
                             const MiitopiaSaveSummary& currentSummary,
                             const EquipmentEditSession& edit,
                             bool& inOutSessionBackedUp,
                             std::string& inOutSessionBackupDir,
                             bool& outCreatedNewBackup,
                             std::string& outBackupFolderName);

TxResult restoreFromBackup(const MtseStoragePaths& paths,
                           const SaveSourceInfo& target,
                           SaveRegion targetRegion,
                           const BackupRecord& backup);

bool inspectPendingTransaction(const MtseStoragePaths& paths,
                               const std::vector<SaveSourceInfo>& discoveredSources,
                               PendingTransaction& outTx);

bool cleanupPendingTransaction(const MtseStoragePaths& paths,
                               const PendingTransaction& tx);
