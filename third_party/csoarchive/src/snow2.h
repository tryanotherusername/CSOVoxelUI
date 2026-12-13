// snow2.h - SNOW 2.0 stream cipher (128-bit key), written from the published algorithm
// (P. Ekdahl, T. Johansson, "A new version of the stream cipher SNOW", SAC 2002).
//
// Own implementation: fixed-width 32-bit arithmetic (portable to LP64), state per object (thread safe),
// tables computed at first use. Its keystream equals the authors' "fast" C version that FileSystem_Nar.dll
// embeds (checked word by word on random keys and on every retail package; see README.md).
#ifndef CSOARCHIVE_SNOW2_H
#define CSOARCHIVE_SNOW2_H

#include <cstdint>

namespace csoarc {

class Snow2 {
public:
    // key[0] = most significant byte of k3 ... key[15] = least significant byte of k0 (big-endian words);
    // the IV words are XORed into the LFSR like the authors' snow_loadkey_fast(key, 128, IV3, IV2, IV1, IV0).
    void LoadKey128(const uint8_t key[16], uint32_t iv3 = 0, uint32_t iv2 = 0, uint32_t iv1 = 0, uint32_t iv0 = 0);
    // next keystream word
    uint32_t Next();

private:
    uint32_t s_[16] = {};  // LFSR, s_[(t_ + i) & 15] = s_{t+i}
    unsigned t_ = 0;
    uint32_t r1_ = 0, r2_ = 0;
    uint32_t& S(unsigned i) { return s_[(t_ + i) & 15]; }
    void Clock(bool init);
};

}  // namespace csoarc

#endif
