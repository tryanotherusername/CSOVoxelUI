#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

struct TextureData {
    std::string name;
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgbaPixels;
};

class TgaLoader {
public:
    static TextureData LoadFromMemory(const uint8_t* data, size_t size, const std::string& name) {
        if (!data || size < 18) {
            throw std::runtime_error("TGA data too small: " + name);
        }

        const uint8_t idLength = data[0];
        const uint8_t colorMapType = data[1];
        const uint8_t imageType = data[2];
        const uint16_t colorMapStart = static_cast<uint16_t>(data[3]) | (static_cast<uint16_t>(data[4]) << 8);
        const uint16_t colorMapLen = static_cast<uint16_t>(data[5]) | (static_cast<uint16_t>(data[6]) << 8);
        const uint8_t colorMapBits = data[7];
        const uint16_t width = static_cast<uint16_t>(data[12]) | (static_cast<uint16_t>(data[13]) << 8);
        const uint16_t height = static_cast<uint16_t>(data[14]) | (static_cast<uint16_t>(data[15]) << 8);
        const uint8_t bpp = data[16];
        const uint8_t descriptor = data[17];

        if (width == 0 || height == 0 || width > 8192 || height > 8192) {
            throw std::runtime_error("Invalid TGA dimensions: " + name);
        }

        const bool isRle = (imageType == 9 || imageType == 10 || imageType == 11);
        const uint8_t baseType = isRle ? static_cast<uint8_t>(imageType - 8) : imageType;
        if (baseType != 1 && baseType != 2 && baseType != 3) {
            throw std::runtime_error("Unsupported TGA image type: " + name);
        }

        size_t offset = 18 + idLength;
        size_t cmapBytesPerEntry = (colorMapBits + 7) / 8;
        size_t cmapBytes = (colorMapType == 1) ? static_cast<size_t>(colorMapLen) * cmapBytesPerEntry : 0;
        if (offset + cmapBytes > size) {
            throw std::runtime_error("Truncated TGA colormap: " + name);
        }
        const uint8_t* cmapData = data + offset;
        offset += cmapBytes;

        const size_t bytesPerPixel = (bpp + 7) / 8;
        if (bytesPerPixel == 0 || bytesPerPixel > 4) {
            throw std::runtime_error("Unsupported TGA bit depth: " + name);
        }

        const size_t pixelCount = static_cast<size_t>(width) * height;
        std::vector<uint8_t> rawPixels(pixelCount * bytesPerPixel, 0);

        if (!isRle) {
            size_t needed = pixelCount * bytesPerPixel;
            if (offset + needed > size) {
                throw std::runtime_error("Truncated uncompressed TGA data: " + name);
            }
            std::memcpy(rawPixels.data(), data + offset, needed);
        } else {
            size_t p = 0;
            while (p < pixelCount && offset < size) {
                uint8_t packet = data[offset++];
                uint32_t count = static_cast<uint32_t>(packet & 0x7Fu) + 1u;
                if (packet & 0x80u) {
                    if (offset + bytesPerPixel > size) break;
                    const uint8_t* sample = data + offset;
                    offset += bytesPerPixel;
                    for (uint32_t i = 0; i < count && p < pixelCount; ++i, ++p) {
                        std::memcpy(&rawPixels[p * bytesPerPixel], sample, bytesPerPixel);
                    }
                } else {
                    for (uint32_t i = 0; i < count && p < pixelCount; ++i, ++p) {
                        if (offset + bytesPerPixel > size) break;
                        std::memcpy(&rawPixels[p * bytesPerPixel], data + offset, bytesPerPixel);
                        offset += bytesPerPixel;
                    }
                }
            }
        }

        auto decodePixel = [&](const uint8_t* src, uint8_t outRgba[4]) {
            if (baseType == 3) {
                outRgba[0] = src[0];
                outRgba[1] = src[0];
                outRgba[2] = src[0];
                outRgba[3] = (bytesPerPixel == 2) ? src[1] : 255;
                return;
            }
            if (baseType == 1) {
                uint32_t idx = src[0];
                if (idx >= colorMapStart && (idx - colorMapStart) < colorMapLen) {
                    const uint8_t* c = cmapData + (idx - colorMapStart) * cmapBytesPerEntry;
                    if (cmapBytesPerEntry >= 3) {
                        outRgba[0] = c[2];
                        outRgba[1] = c[1];
                        outRgba[2] = c[0];
                        outRgba[3] = (cmapBytesPerEntry >= 4) ? c[3] : 255;
                        return;
                    }
                }
                outRgba[0] = outRgba[1] = outRgba[2] = 0;
                outRgba[3] = 255;
                return;
            }
            // True-color (baseType == 2)
            if (bytesPerPixel == 2) {
                uint16_t v = static_cast<uint16_t>(src[0]) | (static_cast<uint16_t>(src[1]) << 8);
                outRgba[0] = static_cast<uint8_t>(((v >> 10) & 0x1F) * 255 / 31);
                outRgba[1] = static_cast<uint8_t>(((v >> 5) & 0x1F) * 255 / 31);
                outRgba[2] = static_cast<uint8_t>((v & 0x1F) * 255 / 31);
                outRgba[3] = (v & 0x8000) ? 255 : 255;
            } else if (bytesPerPixel == 3) {
                outRgba[0] = src[2];
                outRgba[1] = src[1];
                outRgba[2] = src[0];
                outRgba[3] = 255;
            } else {
                outRgba[0] = src[2];
                outRgba[1] = src[1];
                outRgba[2] = src[0];
                outRgba[3] = src[3];
            }
        };

        TextureData tex;
        tex.name = name;
        tex.width = width;
        tex.height = height;
        tex.rgbaPixels.resize(pixelCount * 4);

        const bool topOrigin = (descriptor & 0x20u) != 0;
        for (uint32_t y = 0; y < height; ++y) {
            uint32_t dstY = topOrigin ? y : (height - 1u - y);
            for (uint32_t x = 0; x < width; ++x) {
                const uint8_t* src = &rawPixels[(static_cast<size_t>(y) * width + x) * bytesPerPixel];
                uint8_t* dst = &tex.rgbaPixels[(static_cast<size_t>(dstY) * width + x) * 4];
                decodePixel(src, dst);
            }
        }
        return tex;
    }

    static TextureData Load(const std::string& filepath) {
        std::ifstream file(filepath, std::ios::binary | std::ios::ate);
        if (!file) {
            throw std::runtime_error("Failed to open TGA: " + filepath);
        }
        std::streamsize sz = file.tellg();
        if (sz < 18) {
            throw std::runtime_error("TGA file too small: " + filepath);
        }
        std::vector<uint8_t> buf(static_cast<size_t>(sz));
        file.seekg(0, std::ios::beg);
        file.read(reinterpret_cast<char*>(buf.data()), sz);
        return LoadFromMemory(buf.data(), buf.size(), filepath);
    }

    static TextureData ResampleRgba(const TextureData& src, uint32_t dstW, uint32_t dstH) {
        TextureData out;
        out.name = src.name;
        out.width = dstW;
        out.height = dstH;
        out.rgbaPixels.resize(static_cast<size_t>(dstW) * dstH * 4, 255);
        if (src.width == 0 || src.height == 0 || src.rgbaPixels.size() < static_cast<size_t>(src.width) * src.height * 4) {
            return out;
        }
        if (src.width == dstW && src.height == dstH) {
            out.rgbaPixels = src.rgbaPixels;
            return out;
        }
        for (uint32_t y = 0; y < dstH; ++y) {
            uint32_t sy = std::min<uint32_t>((y * src.height) / dstH, src.height - 1);
            for (uint32_t x = 0; x < dstW; ++x) {
                uint32_t sx = std::min<uint32_t>((x * src.width) / dstW, src.width - 1);
                const uint8_t* s = &src.rgbaPixels[(static_cast<size_t>(sy) * src.width + sx) * 4];
                uint8_t* d = &out.rgbaPixels[(static_cast<size_t>(y) * dstW + x) * 4];
                d[0] = s[0];
                d[1] = s[1];
                d[2] = s[2];
                d[3] = s[3];
            }
        }
        return out;
    }
};
