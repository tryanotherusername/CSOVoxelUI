#include "lzss.h"
#include <string>

uint32_t LZSS_Compress(uint16_t* data, uint8_t* out, uint32_t size, uint32_t* buffer)
{
    return 0;
}

uint32_t LZSS_CoreDecompress(uint8_t* data, uint8_t* out, uint32_t outSize, uint32_t state[2], uint8_t* outBase);

uint32_t LZSS_Decompress(uint8_t* data, uint8_t* out, uint32_t state[2])
{
    const uint32_t headerSize = ((*data & 2) != 0) ? 4 : 1;

    const uint32_t shiftBits = 8 * (4 - headerSize);

    const uint32_t outSize = *(uint32_t*)&data[headerSize + 1] & (0xFFFFFFFF >> shiftBits);

    int result;
    if ((*data & 1) != 0)
    {
        result = LZSS_CoreDecompress(data, out, outSize, state, out);
    }
    else
    {
        memcpy(out, &data[2 * headerSize + 1], outSize);
        result = outSize;
    }

    *state = 0;
    return result;
}

uint32_t LZSS_CoreDecompress(uint8_t* data, uint8_t* out, uint32_t outSize, uint32_t state[2], uint8_t* outBase)
{
    const uint32_t lenTable[16] = { 4,0,1,0,2,0,1,0,3,0,1,0,2,0,1,0 };

    int headerSkip = ((*data & 2) != 0) ? 9 : 3;
    uint32_t flags = 1;
    uint8_t* dst = out;
    const uint8_t* src = &data[headerSkip];
    uint8_t* dstEnd = &out[outSize - 1];

    uint32_t mask = ((*data & 2) != 0) ? 0xFFFFFFFFu : 255u;

    const uint8_t* dataEnd = &data[(*(uint32_t*)(data + 1) & mask)];
    const uint8_t* limit = dataEnd - 1;

    while (true)
    {
        if (flags == 1)
        {
            if (src + 3 > limit)
                return 0;

            flags = *(uint32_t*)src;
            src += 4;
        }

        if (src + 3 > limit)
            break;

        uint32_t token = *(uint32_t*)src;

        uint32_t newFlags = flags;
        if ((flags & 1) != 0)
        {
            uint32_t length, offset = 0;
            newFlags = flags >> 1;
            if ((token & 3) != 0)
            {
                if ((token & 2) != 0)
                {
                    uint32_t newToken = token;
                    if ((token & 1) != 0)
                    {
                        newToken = token >> 7;
                        if ((token & 127) == 3)
                        {
                            offset = token >> 15;
                            length = (uint8_t)newToken + 3;
                            src += 4;
                        }
                        else
                        {
                            src += 3;
                            offset = newToken & 0x1FFFF;
                            length = ((token >> 2) & 0x1F) + 2;
                        }
                    }
                    else
                    {
                        offset = (uint16_t)token >> 6;
                        length = ((token >> 2) & 0xF) + 3;
                        src += 2;
                    }
                }
                else
                {
                    length = 3;
                    offset = (uint16_t)*(uint32_t*)src >> 2;
                    src += 2;
                }
            }
            else
            {
                ++src;
                offset = (uint8_t)token >> 2;
                length = 3;
            }
            if (&dst[-(int32_t)offset] < outBase || &dst[-(int32_t)offset] > dst - 3 || length > dstEnd - dst - 3)
                return 0;
            uint8_t* copyDst = dst;
            int32_t backward = -(int32_t)offset;
            uint32_t loop = 0;
            do
            {
                uint32_t data = *(uint32_t*)&copyDst[backward];
                copyDst += 3;
                loop += 3;
                *(uint32_t*)(copyDst - 3) = data;
            } while (loop < length);

            flags = newFlags;
            //dst += length;
            dst = &out[length];
            limit = dataEnd - 1;
            out += length;
        }
        else
        {
            if (dst >= dstEnd - 10)
            {
                if (dst > dstEnd)
                    return outSize;
                while (true)
                {
                    const uint8_t* next = src + 4;
                    uint32_t f = flags;
                    if (flags == 1)
                        flags = 0x80000000;
                    if (f != 1)
                        next = src;
                    if (next >= dataEnd)
                        break;
                    src = next + 1;
                    *dst++ = *next;
                    flags >>= 1;
                    if (dst > dstEnd)
                        return outSize;
                }
                return 0;
            }
            *(uint32_t*)dst = token;
            uint32_t step = lenTable[flags & 0xF];
            flags >>= step;
            src += step;
            limit = dataEnd - 1;
            dst += step;
            out = dst;
        }
    }
    return 0;
}