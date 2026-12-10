#pragma once

#include <stdint.h>

uint32_t LZSS_Compress(uint16_t* data, uint8_t* out, uint32_t size, uint32_t* buffer);
uint32_t LZSS_Decompress(uint8_t* data, uint8_t* out, uint32_t a3[2]);

