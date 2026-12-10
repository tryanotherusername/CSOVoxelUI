#pragma once

#include <stdint.h>

uint32_t RLE_Decompress(const uint8_t* data, uint32_t size, uint8_t* out, uint32_t maxOutBytes = 8192);
uint32_t RLE_Compress(const uint16_t* data, uint32_t wordCount, uint16_t* out, uint32_t maxOutWords = 8192);
