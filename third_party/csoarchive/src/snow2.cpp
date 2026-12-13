// snow2.cpp - SNOW 2.0, see snow2.h
#include "snow2.h"

namespace csoarc {
namespace {

// GF(2^8) multiplication by x, reduction polynomial given by its low byte
uint8_t XTime(uint8_t a, uint8_t poly) {
    return static_cast<uint8_t>((a << 1) ^ ((a & 0x80) ? poly : 0));
}
uint8_t MulPow(uint8_t c, int k, uint8_t poly) {  // c * x^k
    while (k-- > 0) c = XTime(c, poly);
    return c;
}
uint8_t Mul(uint8_t a, uint8_t b, uint8_t poly) {
    uint8_t r = 0;
    while (b) {
        if (b & 1) r ^= a;
        a = XTime(a, poly);
        b >>= 1;
    }
    return r;
}

struct Tables {
    uint32_t alphaMul[256];     // c * alpha     (alpha^-1 below), as a word of GF(2^8) elements
    uint32_t alphaInvMul[256];
    uint32_t t[4][256];         // AES S-box followed by the MixColumn of one input byte
    Tables() {
        // beta = x in GF(2^8) mod x^8 + x^7 + x^5 + x^3 + 1 (low byte 0xA9).
        // alpha is a root of x^4 + b^23 x^3 + b^245 x^2 + b^48 x + b^239, so c*alpha = (c b^23, c b^245, c b^48, c b^239)
        // and c*alpha^-1 = (c b^16, c b^39, c b^6, c b^64) (most significant byte first).
        const uint8_t kBeta = 0xA9;
        for (int c = 0; c < 256; ++c) {
            uint8_t b = static_cast<uint8_t>(c);
            alphaMul[c] = (uint32_t(MulPow(b, 23, kBeta)) << 24) | (uint32_t(MulPow(b, 245, kBeta)) << 16) |
                          (uint32_t(MulPow(b, 48, kBeta)) << 8) | uint32_t(MulPow(b, 239, kBeta));
            alphaInvMul[c] = (uint32_t(MulPow(b, 16, kBeta)) << 24) | (uint32_t(MulPow(b, 39, kBeta)) << 16) |
                             (uint32_t(MulPow(b, 6, kBeta)) << 8) | uint32_t(MulPow(b, 64, kBeta));
        }
        // Rijndael S-box over GF(2^8) mod x^8 + x^4 + x^3 + x + 1 (low byte 0x1B): inverse, then the affine map
        const uint8_t kAes = 0x1B;
        uint8_t sbox[256];
        for (int a = 0; a < 256; ++a) {
            uint8_t inv = 0;
            if (a)
                for (int b = 1; b < 256; ++b)
                    if (Mul(static_cast<uint8_t>(a), static_cast<uint8_t>(b), kAes) == 1) {
                        inv = static_cast<uint8_t>(b);
                        break;
                    }
            uint8_t s = inv;
            for (int r = 1; r <= 4; ++r) s ^= static_cast<uint8_t>((inv << r) | (inv >> (8 - r)));
            sbox[a] = static_cast<uint8_t>(s ^ 0x63);
        }
        // S(w): bytes w0 (least significant) .. w3, each through the S-box, then MixColumn
        // [2 3 1 1; 1 2 3 1; 1 1 2 3; 3 1 1 2] with r0 the least significant output byte.
        static const uint8_t kMix[4][4] = {{2, 1, 1, 3}, {3, 2, 1, 1}, {1, 3, 2, 1}, {1, 1, 3, 2}};  // [input j][output i]
        for (int j = 0; j < 4; ++j)
            for (int x = 0; x < 256; ++x) {
                uint32_t w = 0;
                for (int i = 0; i < 4; ++i) w |= uint32_t(Mul(sbox[x], kMix[j][i], kAes)) << (8 * i);
                t[j][x] = w;
            }
    }
};

const Tables& Tab() {
    static const Tables tables;
    return tables;
}

}  // namespace

void Snow2::Clock(bool init) {
    const Tables& tb = Tab();
    uint32_t s0 = S(0), s11 = S(11);
    uint32_t v = ((s0 << 8) ^ tb.alphaMul[s0 >> 24]) ^ S(2) ^ ((s11 >> 8) ^ tb.alphaInvMul[s11 & 0xFF]);
    if (init) v ^= (r1_ + S(15)) ^ r2_;
    uint32_t r1 = r2_ + S(5);
    r2_ = tb.t[0][r1_ & 0xFF] ^ tb.t[1][(r1_ >> 8) & 0xFF] ^ tb.t[2][(r1_ >> 16) & 0xFF] ^ tb.t[3][r1_ >> 24];
    r1_ = r1;
    S(0) = v;  // the new word becomes s_{t+16}
    t_ = (t_ + 1) & 15;
}

void Snow2::LoadKey128(const uint8_t key[16], uint32_t iv3, uint32_t iv2, uint32_t iv1, uint32_t iv0) {
    uint32_t k[4];
    for (int i = 0; i < 4; ++i)
        k[i] = (uint32_t(key[4 * i]) << 24) | (uint32_t(key[4 * i + 1]) << 16) | (uint32_t(key[4 * i + 2]) << 8) |
               uint32_t(key[4 * i + 3]);
    t_ = 0;
    for (int i = 0; i < 4; ++i) {
        s_[15 - i] = k[i];
        s_[11 - i] = ~k[i];
        s_[7 - i] = k[i];
        s_[3 - i] = ~k[i];
    }
    s_[15] ^= iv0;
    s_[12] ^= iv1;
    s_[10] ^= iv2;
    s_[9] ^= iv3;
    r1_ = r2_ = 0;
    for (int i = 0; i < 32; ++i) Clock(true);
}

uint32_t Snow2::Next() {
    Clock(false);
    return ((r1_ + S(15)) ^ r2_) ^ S(0);
}

}  // namespace csoarc
