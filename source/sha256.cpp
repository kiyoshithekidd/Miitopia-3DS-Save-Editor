#include "sha256.h"

#include <string.h>

static const u32 SHA256_K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
    0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
    0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
    0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static inline u32 rotr32(u32 x, u32 n) {
    return (x >> n) | (x << (32u - n));
}

struct Sha256State {
    u32 h[8];
    u64 bitLen;
    u8 buf[64];
    size_t bufLen;
};

static void sha256Transform(Sha256State& st, const u8 block[64]) {
    u32 w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = ((u32)block[i * 4 + 0] << 24)
             | ((u32)block[i * 4 + 1] << 16)
             | ((u32)block[i * 4 + 2] << 8)
             | ((u32)block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; i++) {
        u32 s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        u32 s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    u32 a = st.h[0];
    u32 b = st.h[1];
    u32 c = st.h[2];
    u32 d = st.h[3];
    u32 e = st.h[4];
    u32 f = st.h[5];
    u32 g = st.h[6];
    u32 hh = st.h[7];

    for (int i = 0; i < 64; i++) {
        u32 s1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        u32 ch = (e & f) ^ ((~e) & g);
        u32 temp1 = hh + s1 + ch + SHA256_K[i] + w[i];
        u32 s0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        u32 maj = (a & b) ^ (a & c) ^ (b & c);
        u32 temp2 = s0 + maj;

        hh = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }

    st.h[0] += a;
    st.h[1] += b;
    st.h[2] += c;
    st.h[3] += d;
    st.h[4] += e;
    st.h[5] += f;
    st.h[6] += g;
    st.h[7] += hh;
}

static void sha256Init(Sha256State& st) {
    st.h[0] = 0x6a09e667u;
    st.h[1] = 0xbb67ae85u;
    st.h[2] = 0x3c6ef372u;
    st.h[3] = 0xa54ff53au;
    st.h[4] = 0x510e527fu;
    st.h[5] = 0x9b05688cu;
    st.h[6] = 0x1f83d9abu;
    st.h[7] = 0x5be0cd19u;
    st.bitLen = 0;
    memset(st.buf, 0, sizeof(st.buf));
    st.bufLen = 0;
}

static void sha256Update(Sha256State& st, const u8* data, size_t len) {
    if (!data || len == 0) return;

    st.bitLen += (u64)len * 8ULL;
    size_t offset = 0;
    while (offset < len) {
        size_t space = 64u - st.bufLen;
        size_t take = (len - offset < space) ? (len - offset) : space;
        memcpy(st.buf + st.bufLen, data + offset, take);
        st.bufLen += take;
        offset += take;
        if (st.bufLen == 64u) {
            sha256Transform(st, st.buf);
            st.bufLen = 0;
        }
    }
}

static void sha256Final(Sha256State& st, u8 outDigest[32]) {
    st.buf[st.bufLen++] = 0x80u;
    if (st.bufLen > 56u) {
        while (st.bufLen < 64u) {
            st.buf[st.bufLen++] = 0;
        }
        sha256Transform(st, st.buf);
        st.bufLen = 0;
    }
    while (st.bufLen < 56u) {
        st.buf[st.bufLen++] = 0;
    }

    for (int i = 0; i < 8; i++) {
        st.buf[56 + i] = (u8)((st.bitLen >> (56 - i * 8)) & 0xFFu);
    }
    sha256Transform(st, st.buf);

    for (int i = 0; i < 8; i++) {
        outDigest[i * 4 + 0] = (u8)((st.h[i] >> 24) & 0xFFu);
        outDigest[i * 4 + 1] = (u8)((st.h[i] >> 16) & 0xFFu);
        outDigest[i * 4 + 2] = (u8)((st.h[i] >> 8) & 0xFFu);
        outDigest[i * 4 + 3] = (u8)(st.h[i] & 0xFFu);
    }
}

void sha256Bytes(const u8* data, size_t len, u8 outDigest[32]) {
    Sha256State st;
    sha256Init(st);
    sha256Update(st, data, len);
    sha256Final(st, outDigest);
}

void sha256Hex(const u8* data, size_t len, char outHex[65]) {
    static const char HEX_DIGITS[] = "0123456789abcdef";
    u8 digest[32];
    sha256Bytes(data, len, digest);
    for (int i = 0; i < 32; i++) {
        outHex[i * 2 + 0] = HEX_DIGITS[(digest[i] >> 4) & 0x0Fu];
        outHex[i * 2 + 1] = HEX_DIGITS[digest[i] & 0x0Fu];
    }
    outHex[64] = '\0';
}

static bool isHexChar(char c) {
    return (c >= '0' && c <= '9') ||
           (c >= 'a' && c <= 'f') ||
           (c >= 'A' && c <= 'F');
}

static char toLowerHex(char c) {
    if (c >= 'A' && c <= 'F') return (char)(c - 'A' + 'a');
    return c;
}

bool isValidSha256Hex(const char* hex) {
    if (!hex) return false;
    for (int i = 0; i < 64; i++) {
        if (hex[i] == '\0' || !isHexChar(hex[i])) return false;
    }
    return hex[64] == '\0';
}

bool sha256HexEqual(const char* a, const char* b) {
    if (!isValidSha256Hex(a) || !isValidSha256Hex(b)) return false;
    for (int i = 0; i < 64; i++) {
        if (toLowerHex(a[i]) != toLowerHex(b[i])) return false;
    }
    return true;
}
