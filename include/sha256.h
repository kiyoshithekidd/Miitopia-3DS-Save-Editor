#pragma once

#include "platform_types.h"

#include <stddef.h>

void sha256Bytes(const u8* data, size_t len, u8 outDigest[32]);
void sha256Hex(const u8* data, size_t len, char outHex[65]);
bool isValidSha256Hex(const char* hex);
bool sha256HexEqual(const char* a, const char* b);
