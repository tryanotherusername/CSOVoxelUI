#include "rle.h"

uint32_t RLE_Decompress(const uint8_t* data, uint32_t size, uint8_t* out, uint32_t maxOutBytes)
{
    const uint8_t* inPtr = data;
    const uint8_t* endPtr = data + size;
    uint8_t* outPtr = out;
    uint8_t* outEnd = out + maxOutBytes;

    while (inPtr + 4 <= endPtr)
    {
        uint16_t runLength = *(const uint16_t*)inPtr;
        uint16_t value = *(const uint16_t*)(inPtr + 2);
        inPtr += 4;

        if (runLength > 0)
        {
            uint32_t totalBytes = (uint32_t)runLength * 2u;
            if ((uint32_t)(outEnd - outPtr) < totalBytes)
                return 0;

            uint32_t pattern = ((uint32_t)value << 16) | value;

            uint32_t blocks = totalBytes / 4;
            for (uint32_t i = 0; i < blocks; ++i)
            {
                *(uint32_t*)outPtr = pattern;
                outPtr += 4;
            }

            if (totalBytes & 2)
            {
                *(uint16_t*)outPtr = value;
                outPtr += 2;
            }
        }
    }

    return (uint32_t)(outPtr - out);
}

uint32_t RLE_Compress(const uint16_t* data, uint32_t wordCount, uint16_t* out, uint32_t maxOutWords)
{
    if (wordCount == 0 || maxOutWords < 2) return 0;

    const uint16_t* inPtr = data;
    uint16_t* outPtr = out;
    uint16_t* outEnd = out + maxOutWords;
    const uint16_t* end = data + wordCount;

    uint16_t runLength = 1;

    for (const uint16_t* cur = data + 1; cur < end; ++cur)
    {
        if (*cur == *inPtr && runLength < 0xFFFF)
        {
            ++runLength;
        }
        else
        {
            if (outPtr + 2 > outEnd)
                return 0;
            *outPtr++ = runLength;
            *outPtr++ = *inPtr;
            inPtr = cur;
            runLength = 1;
        }
    }

    if (outPtr + 2 > outEnd)
        return 0;
    *outPtr++ = runLength;
    *outPtr++ = *inPtr;

    return (uint32_t)((outPtr - out) * sizeof(uint16_t));
}