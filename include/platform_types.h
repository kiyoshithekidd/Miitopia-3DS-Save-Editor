#pragma once

#include <stdint.h>

#ifdef HOST_TEST

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int32_t Result;
typedef uint32_t Handle;
typedef uint64_t FS_Archive;
typedef struct {
    int dummy;
} FS_Path;

#ifndef R_FAILED
#define R_FAILED(res) ((res) < 0)
#endif

#ifndef MEDIATYPE_SD
#define MEDIATYPE_SD 1
#endif

#ifndef MEDIATYPE_GAME_CARD
#define MEDIATYPE_GAME_CARD 2
#endif

#else

#include <3ds.h>

#endif
