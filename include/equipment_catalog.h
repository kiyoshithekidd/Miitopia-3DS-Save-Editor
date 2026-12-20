#pragma once

#include "platform_types.h"

struct EquipmentItemInfo {
    u8 id;          // Item ID stored in hero.sav equipped/appearance bytes
    u8 bitIndex;    // Bit index (0..31) in the job's u32 owned/catalog bitmask
    const char* name;
    u16 atk;
    u16 mag;
    u16 def;
    u16 price;
};

int getWeaponCountForJob(u8 jobId);
const EquipmentItemInfo* getWeaponInfo(u8 jobId, int index);
const EquipmentItemInfo* findWeaponById(u8 jobId, u8 itemId);
const char* getWeaponName(u8 jobId, u8 itemId);

int getClothingCountForJob(u8 jobId);
const EquipmentItemInfo* getClothingInfo(u8 jobId, int index);
const EquipmentItemInfo* findClothingById(u8 jobId, u8 itemId);
const char* getClothingName(u8 jobId, u8 itemId);
