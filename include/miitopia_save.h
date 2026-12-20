#pragma once

#include "platform_types.h"

#include <stddef.h>
#include <string>
#include <vector>

static const u32 MIITOPIA_TITLE_HIGH   = 0x00040000u;
static const u32 MIITOPIA_TITLE_LOW_US = 0x001B4E00u;
static const u32 MIITOPIA_TITLE_LOW_EU = 0x001B4F00u;
static const u32 MIITOPIA_TITLE_LOW_JP = 0x00178800u;

static const int MIITOPIA_FILE_COUNT = 7;
extern const char* const MIITOPIA_SAVE_FILES[MIITOPIA_FILE_COUNT];

static const u32 MAX_GOLD         = 999999u;
static const u16 MAX_GAME_TICKETS = 999u;
static const u16 MAX_HP_BANANAS   = 999u;
static const u16 MAX_MP_CANDIES   = 999u;

static const int MIITOPIA_GRUB_COUNT         = 196;     // 0x002C..0x00EF (196 x u8)
static const u8  MAX_GRUB_QTY                = 99u;
static const u32 COMMON_OFF_GRUB_START       = 0x002Cu;
static const u32 COMMON_OFF_GRUB_CATALOG     = 0x0218u; // 0x0218..0x0231 (26 bytes, read-only)
static const int MIITOPIA_GRUB_CATALOG_BYTES = 26;

static const int MIITOPIA_SPRINKLE_COUNT     = 5;       // 0x00F4..0x00FD (5 x u16)
static const u32 COMMON_OFF_SPRINKLES_START  = 0x00F4u;
static const u32 COMMON_OFF_SPRINKLE_UNLOCK  = 0x0100u; // u8, read-only in M5
static const u16 MAX_SPRINKLE_HP             = 999u;
static const u16 MAX_SPRINKLE_MP             = 500u;
static const u16 MAX_SPRINKLE_LIFE           = 1u;
static const u16 MAX_SPRINKLE_SHIELD         = 5u;
static const u16 MAX_SPRINKLE_HYPER          = 5u;

static const int MIITOPIA_PARTY_SLOTS = 10;
static const u32 HERO_STRIDE_WEST = 0x398u;
static const u32 HERO_STRIDE_JP   = 0x378u;

static const size_t HERO_NAME_MAX_CHARS        = 10u;
static const size_t HERO_WARCRY_MAX_CHARS      = 26u;
static const int    MIITOPIA_PERSONALITY_COUNT = 7;
static const int    MIITOPIA_FOOD_STAT_COUNT   = 6;
static const u8     MAX_HERO_LEVEL             = 50u;
static const u8     MAX_FOOD_BONUS             = 99u;
static const u32    MAX_FOOD_EXP               = 8000u;
static const int    MIITOPIA_JOB_COUNT         = 15;
static const u8     MAX_REL_LEVEL              = 99u;
static const u16    REL_EXP_PER_LEVEL          = 5u;
static const u16    MAX_REL_EXP                = 490u;
static const int    MIITOPIA_MAX_REL_PAIRS     = 45;

static const u32 HERO_OFF_WEST_NAME        = 0x70u;
static const u32 HERO_OFF_WEST_WARCRY      = 0x86u;
static const u32 HERO_OFF_WEST_PERSONALITY = 0xC5u;
static const u32 HERO_OFF_WEST_JOB         = 0xC6u;
static const u32 HERO_OFF_WEST_EXP         = 0xD8u;
static const u32 HERO_OFF_WEST_FOOD        = 0x114u;
static const u32 HERO_OFF_WEST_REL         = 0x130u;
static const u32 HERO_OFF_WEST_EQUIPPED    = 0x280u; // 15 jobs x 4B: [weapon, hat/color, clothing, reserved]
static const u32 HERO_OFF_WEST_APPEARANCE  = 0x2BCu; // 15 jobs x 4B: [weapon, hat/color, clothing, reserved]
static const u32 HERO_OFF_WEST_OWNED_WEAP  = 0x2F8u; // 14 x u32 LE owned weapons bitmasks
static const u32 HERO_OFF_WEST_OWNED_CLOTH = 0x330u; // 14 x u32 LE owned clothing bitmasks

static const u32 COMMON_OFF_EQUIP_WEAP     = 0x0234u; // 14 x u32 LE global weapon catalog bitmasks
static const u32 COMMON_OFF_EQUIP_CLOTH    = 0x026Cu; // 14 x u32 LE global clothing catalog bitmasks
static const int MIITOPIA_EQUIP_JOB_SLOTS  = 15;
static const int MIITOPIA_EQUIP_MASK_COUNT = 14;

static const u32 COMMON_OFF_GOLD    = 0x0024u;
static const u32 COMMON_OFF_BANANAS = 0x0028u;
static const u32 COMMON_OFF_CANDIES = 0x002Au;
static const u32 COMMON_OFF_TICKETS = 0x083Au;
static const u32 COMMON_MIN_SIZE    = 0x083Cu;

static const u32 HERO_MIN_SIZE_WEST = 0x08u + (u32)MIITOPIA_PARTY_SLOTS * HERO_STRIDE_WEST;
static const u32 HERO_MIN_SIZE_JP   = 0x08u + (u32)MIITOPIA_PARTY_SLOTS * HERO_STRIDE_JP;

static const u32 MIITOPIA_MAX_EXP = 2983350u;

static const u32 HERO_MAGIC_VERSION    = 0x0000000Cu;
static const u32 COTTAGE_MAGIC_VERSION = 0x00000003u;
static const u32 COTTAGE_MAX_MIIS      = 90u;

extern const u8 COMMON_MAGIC[8];
extern const u8 QUEST_MAGIC[8];

enum SaveRegion {
    REGION_UNKNOWN = 0,
    REGION_US,
    REGION_EU,
    REGION_JP,
    REGION_US_OR_EU
};

enum SaveSourceType {
    SOURCE_CARTRIDGE = 0,
    SOURCE_SD_DIGITAL,
    SOURCE_CHECKPOINT,
    SOURCE_TEST_FOLDER
};

struct SaveSourceInfo {
    SaveSourceType type;
    SaveRegion hintRegion;
    u32 titleLowId;
    u32 mediaType;
    char displayLabel[64];
    char subLabel[96];
    char sdDirPath[256];
};

struct RawSaveFile {
    bool present;
    u64 size;
    std::vector<u8> bytes;
};

struct RawSaveFolder {
    RawSaveFile files[MIITOPIA_FILE_COUNT];
    RawSaveFolder();
};

struct PartyMiiSummary {
    int slotIndex;
    bool occupied;
    bool miidataNonZero;
    char nameUtf8[40];
    char warCryUtf8[108];
    u8 personalityId;
    const char* personalityName;
    u8 jobId;
    const char* jobName;
    u32 activeExp;
    u8 level;
    u32 jobExp[14];
    u32 foodExp[MIITOPIA_FOOD_STAT_COUNT];
    u8 foodBonus[MIITOPIA_FOOD_STAT_COUNT];
    bool foodAboveCap[MIITOPIA_FOOD_STAT_COUNT];
    u16 relationshipExp[MIITOPIA_PARTY_SLOTS];
    u8 equippedWeapon[MIITOPIA_EQUIP_JOB_SLOTS];
    u8 equippedClothing[MIITOPIA_EQUIP_JOB_SLOTS];
    u8 appearanceWeapon[MIITOPIA_EQUIP_JOB_SLOTS];
    u8 appearanceClothing[MIITOPIA_EQUIP_JOB_SLOTS];
    u32 ownedWeaponMasks[MIITOPIA_EQUIP_MASK_COUNT];
    u32 ownedClothingMasks[MIITOPIA_EQUIP_MASK_COUNT];
    u8 cfsdTailBytes[2];
};

struct MiitopiaSaveSummary {
    bool valid;
    bool regionWriteSupported;
    SaveRegion detectedRegion;
    char refusalReason[192];
    char readOnlyNotice[160];

    u32 gold;
    u16 hpBananas;
    u16 mpCandies;
    u16 gameTickets;

    bool goldAboveGameCap;
    bool ticketsAboveGameCap;
    bool bananasAboveGameCap;
    bool candiesAboveGameCap;

    u16 sprinkles[MIITOPIA_SPRINKLE_COUNT];
    bool sprinkleAboveGameCap[MIITOPIA_SPRINKLE_COUNT];
    u8 sprinkleUnlockByte;

    u8 grub[MIITOPIA_GRUB_COUNT];
    int ownedGrubTypes;
    bool anyGrubAboveGameCap;

    u32 catalogWeaponMasks[MIITOPIA_EQUIP_MASK_COUNT];
    u32 catalogClothingMasks[MIITOPIA_EQUIP_MASK_COUNT];

    u32 declaredPartyCount;
    u32 declaredVillaCount;

    PartyMiiSummary party[MIITOPIA_PARTY_SLOTS];
    int occupiedPartyCount;

    u64 fileSizes[MIITOPIA_FILE_COUNT];
    u8 fileHeaders[MIITOPIA_FILE_COUNT][16];
};

void utf16leToUtf8(char* outUtf8, size_t maxOutBytes, const u8* inBytes, size_t maxCodeUnits);
size_t utf8ToUtf16le(u8* outBytes, size_t maxCodeUnits, const char* inUtf8);
u16 readU16LE(const std::vector<u8>& buf, size_t offset);
u32 readU32LE(const std::vector<u8>& buf, size_t offset);
u32 computeCrc32(const u8* data, size_t len);

const char* getRegionCode(SaveRegion reg);
const char* getSourceTag(SaveSourceType type);
const char* getJobName(u8 jobId);
const char* getPersonalityName(u8 personalityId);
const char* getFoodStatName(int statIndex);
int jobIdToExpIndex(u8 jobId);
u8 expToLevel(u32 exp);
u32 levelToExp(u8 level);
u8 foodExpToBonus(u32 foodExp);
u32 foodBonusToExp(u8 bonus);
u8 relExpToLevel(u16 relExp);
u16 relLevelToExp(u8 level);

void formatUintWithCommas(u32 val, char* out, size_t outSize);

bool validateAndParseSave(const RawSaveFolder& raw,
                          SaveRegion hintRegion,
                          SaveSourceType sourceType,
                          MiitopiaSaveSummary& out);

std::string formatInspectReport(const SaveSourceInfo& src,
                                const RawSaveFolder& raw,
                                const MiitopiaSaveSummary& summary);

enum ResourceField {
    RES_GOLD = 0,
    RES_GAME_TICKETS,
    RES_HP_BANANAS,
    RES_MP_CANDIES
};

struct ResourceMeta {
    ResourceField field;
    const char* name;
    const char* unitSuffix;
    u32 offset;
    u8 byteWidth;
    u32 maxValue;
    u32 stepSmall;
    u32 stepMedium;
    u32 stepLarge;
};

struct ResourceEditSession {
    ResourceField field;
    u32 originalValue;
    u32 stagedValue;
    bool originalAboveCap;
    bool modified;
};

const ResourceMeta& getResourceMeta(ResourceField field);
ResourceEditSession initResourceEditSession(ResourceField field, const MiitopiaSaveSummary& summary);
void stepResourceEdit(ResourceEditSession& edit, int64_t delta);
void setResourceEditMax(ResourceEditSession& edit);
void revertResourceEdit(ResourceEditSession& edit);
bool canConfirmResourceEdit(const ResourceEditSession& edit);
void formatResourceValue(ResourceField field, u32 value, char* out, size_t outSize);
bool applyResourceEditToRaw(const RawSaveFolder& srcRaw,
                            ResourceField field,
                            u32 newValue,
                            RawSaveFolder& outNewRaw,
                            std::string& outError);

// --- Milestone 5: Batch Staged Sprinkles & Grub Editors (common.sav only) ---

struct SprinkleMeta {
    int index;
    const char* name;
    u32 offset;
    u16 maxValue;
    u16 stepSmall;
    u16 stepMedium;
    u16 stepLarge;
};

struct SprinkleEditSession {
    u16 originalValues[MIITOPIA_SPRINKLE_COUNT];
    u16 stagedValues[MIITOPIA_SPRINKLE_COUNT];
    bool originalAboveCap[MIITOPIA_SPRINKLE_COUNT];
    bool modified[MIITOPIA_SPRINKLE_COUNT];
    u8 unlockByteReadOnly;
};

const SprinkleMeta& getSprinkleMeta(int index);
SprinkleEditSession initSprinkleEditSession(const MiitopiaSaveSummary& summary);
void stepSprinkleEdit(SprinkleEditSession& edit, int index, int delta);
void setSprinkleEditMax(SprinkleEditSession& edit, int index);
void revertSprinkleEdit(SprinkleEditSession& edit, int index);
void revertAllSprinkleEdits(SprinkleEditSession& edit);
int countModifiedSprinkles(const SprinkleEditSession& edit);
bool canConfirmSprinkleEdit(const SprinkleEditSession& edit);
bool applySprinkleBatchToRaw(const RawSaveFolder& srcRaw,
                             const SprinkleEditSession& edit,
                             RawSaveFolder& outNewRaw,
                             std::string& outError);

enum GrubFilterMode {
    GRUB_FILTER_ALL = 0,
    GRUB_FILTER_OWNED,
    GRUB_FILTER_MODIFIED
};

struct GrubEditSession {
    u8 originalValues[MIITOPIA_GRUB_COUNT];
    u8 stagedValues[MIITOPIA_GRUB_COUNT];
    bool originalAboveCap[MIITOPIA_GRUB_COUNT];
    bool modified[MIITOPIA_GRUB_COUNT];
};

const char* getGrubFilterLabel(GrubFilterMode mode);
GrubEditSession initGrubEditSession(const MiitopiaSaveSummary& summary);
void stepGrubEdit(GrubEditSession& edit, int slotIndex, int delta);
void setGrubEditMax(GrubEditSession& edit, int slotIndex);
void revertGrubEdit(GrubEditSession& edit, int slotIndex);
void revertAllGrubEdits(GrubEditSession& edit);
int countModifiedGrub(const GrubEditSession& edit);
bool canConfirmGrubEdit(const GrubEditSession& edit);
void buildFilteredGrubIndices(const GrubEditSession& edit,
                              GrubFilterMode mode,
                              std::vector<int>& outIndices);
bool applyGrubBatchToRaw(const RawSaveFolder& srcRaw,
                         const GrubEditSession& edit,
                         RawSaveFolder& outNewRaw,
                         std::string& outError);

// --- Milestone 6a/6b: Single-Mii Core & Class Editor (hero.sav only, US/EU) ---

struct HeroMiiEditSession {
    int slotIndex;
    u8 originalJobId;
    u8 stagedJobId;
    u8 jobId;
    const char* jobName;
    bool jobEditable;
    bool jobModified;
    bool switchedToZeroExpJob;
    bool levelEditable;
    u32 originalJobExp[14];

    char originalNameUtf8[40];
    char stagedNameUtf8[40];
    bool nameModified;

    char originalWarCryUtf8[108];
    char stagedWarCryUtf8[108];
    bool warCryModified;

    u8 originalPersonality;
    u8 stagedPersonality;
    bool personalityModified;

    u32 originalActiveExp;
    u8 originalLevel;
    u8 stagedLevel;
    u32 stagedActiveExp;
    bool levelModified;

    u32 originalFoodExp[MIITOPIA_FOOD_STAT_COUNT];
    u8 originalFoodBonus[MIITOPIA_FOOD_STAT_COUNT];
    u8 stagedFoodBonus[MIITOPIA_FOOD_STAT_COUNT];
    u32 stagedFoodExp[MIITOPIA_FOOD_STAT_COUNT];
    bool foodAboveCap[MIITOPIA_FOOD_STAT_COUNT];
    bool foodModified[MIITOPIA_FOOD_STAT_COUNT];
};

HeroMiiEditSession initHeroMiiEditSession(int slotIndex, const MiitopiaSaveSummary& summary);
void initHeroMiiEditSessionInPlace(int slotIndex, const MiitopiaSaveSummary& summary, HeroMiiEditSession& out);
bool setHeroEditName(HeroMiiEditSession& edit, const char* utf8Name);
void setHeroEditWarCry(HeroMiiEditSession& edit, const char* utf8WarCry);
void stepHeroEditPersonality(HeroMiiEditSession& edit, int delta);
void stepHeroEditJob(HeroMiiEditSession& edit, int delta);
void stepHeroEditLevel(HeroMiiEditSession& edit, int delta);
void setHeroEditLevelMax(HeroMiiEditSession& edit);
void stepHeroEditFoodBonus(HeroMiiEditSession& edit, int statIndex, int delta);
void setHeroEditFoodBonusMax(HeroMiiEditSession& edit, int statIndex);
void revertHeroEditName(HeroMiiEditSession& edit);
void revertHeroEditWarCry(HeroMiiEditSession& edit);
void revertHeroEditPersonality(HeroMiiEditSession& edit);
void revertHeroEditJob(HeroMiiEditSession& edit);
void revertHeroEditLevel(HeroMiiEditSession& edit);
void revertHeroEditFoodBonus(HeroMiiEditSession& edit, int statIndex);
void revertAllHeroEdits(HeroMiiEditSession& edit);
int countModifiedHeroFields(const HeroMiiEditSession& edit);
bool canConfirmHeroEdit(const HeroMiiEditSession& edit);
bool applyHeroMiiEditToRaw(const RawSaveFolder& srcRaw,
                           const HeroMiiEditSession& edit,
                           RawSaveFolder& outNewRaw,
                           std::string& outError);

// --- Milestone 6b: Symmetric Party Relationships Editor (hero.sav only, US/EU) ---

struct RelationshipPairEntry {
    int slotA;
    int slotB;
    char nameA[40];
    char nameB[40];
    u16 originalExpAB;
    u16 originalExpBA;
    bool originallyAsymmetric;
    u8 originalLevel;
    u8 stagedLevel;
    u16 stagedExp;
    bool modified;
};

struct RelationshipEditSession {
    int pairCount;
    RelationshipPairEntry pairs[MIITOPIA_MAX_REL_PAIRS];
};

RelationshipEditSession initRelationshipEditSession(const MiitopiaSaveSummary& summary);
void initRelationshipEditSessionInPlace(const MiitopiaSaveSummary& summary, RelationshipEditSession& out);
void stepRelationshipPair(RelationshipEditSession& edit, int pairIndex, int delta);
void setRelationshipPairMax(RelationshipEditSession& edit, int pairIndex);
void revertRelationshipPair(RelationshipEditSession& edit, int pairIndex);
void revertAllRelationshipEdits(RelationshipEditSession& edit);
int countModifiedRelationships(const RelationshipEditSession& edit);
bool canConfirmRelationshipEdit(const RelationshipEditSession& edit);
bool applyRelationshipBatchToRaw(const RawSaveFolder& srcRaw,
                                 const RelationshipEditSession& edit,
                                 RawSaveFolder& outNewRaw,
                                 std::string& outError);

// --- Milestone 7: Single-Mii Equipment Editor (hero.sav + common.sav, US/EU) ---

struct EquipmentEditSession {
    int slotIndex;
    char miiNameUtf8[40];
    u8 activeJobId;

    u8 origEquippedWeapon[MIITOPIA_EQUIP_JOB_SLOTS];
    u8 origEquippedClothing[MIITOPIA_EQUIP_JOB_SLOTS];
    u8 origAppearanceWeapon[MIITOPIA_EQUIP_JOB_SLOTS];
    u8 origAppearanceClothing[MIITOPIA_EQUIP_JOB_SLOTS];

    u8 stagedEquippedWeapon[MIITOPIA_EQUIP_JOB_SLOTS];
    u8 stagedEquippedClothing[MIITOPIA_EQUIP_JOB_SLOTS];
    u8 stagedAppearanceWeapon[MIITOPIA_EQUIP_JOB_SLOTS];
    u8 stagedAppearanceClothing[MIITOPIA_EQUIP_JOB_SLOTS];

    u32 origOwnedWeaponMasks[MIITOPIA_EQUIP_MASK_COUNT];
    u32 origOwnedClothingMasks[MIITOPIA_EQUIP_MASK_COUNT];
    u32 stagedOwnedWeaponMasks[MIITOPIA_EQUIP_MASK_COUNT];
    u32 stagedOwnedClothingMasks[MIITOPIA_EQUIP_MASK_COUNT];
};

void initEquipmentEditSessionInPlace(int slotIndex,
                                     const MiitopiaSaveSummary& summary,
                                     EquipmentEditSession& out);
bool isEquipmentItemOwned(const EquipmentEditSession& edit,
                          u8 jobId,
                          bool isClothing,
                          u8 itemId);
bool isEquipmentItemProtected(const EquipmentEditSession& edit,
                              u8 jobId,
                              bool isClothing,
                              u8 itemId);
bool toggleEquipmentOwned(EquipmentEditSession& edit,
                          u8 jobId,
                          bool isClothing,
                          u8 itemId);
void setEquipmentEquipped(EquipmentEditSession& edit,
                          u8 jobId,
                          bool isClothing,
                          u8 itemId);
void setEquipmentAppearance(EquipmentEditSession& edit,
                            u8 jobId,
                            bool isClothing,
                            u8 itemId);
void revertEquipmentJob(EquipmentEditSession& edit, u8 jobId);
void revertAllEquipmentEdits(EquipmentEditSession& edit);
int countOwnedEquipmentForJob(const EquipmentEditSession& edit,
                              u8 jobId,
                              bool isClothing);
int countEquipmentChangesForJob(const EquipmentEditSession& edit, u8 jobId);
int countEquipmentChanges(const EquipmentEditSession& edit);
bool canConfirmEquipmentEdit(const EquipmentEditSession& edit);
bool applyEquipmentEditToRaw(const RawSaveFolder& srcRaw,
                             const EquipmentEditSession& edit,
                             RawSaveFolder& outNewRaw,
                             std::string& outError);
