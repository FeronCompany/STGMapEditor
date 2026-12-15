#include "cec/core/render/Image.h"

#include <cstdio>
#include <cstring>
#include <vector>

namespace cec {
namespace core {

namespace detail_image {

unsigned int crc32Update(unsigned int crc, const unsigned char* data, size_t length) {
    static unsigned int table[256];
    static bool initialized = false;
    if (!initialized) {
        for (unsigned int i = 0; i < 256; ++i) {
            unsigned int c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        initialized = true;
    }
    unsigned int result = crc;
    for (size_t i = 0; i < length; ++i) result = table[(result ^ data[i]) & 0xFF] ^ (result >> 8);
    return result;
}

void writeBigEndian(unsigned int value, std::vector<unsigned char>& out) {
    out.push_back(static_cast<unsigned char>((value >> 24) & 0xFF));
    out.push_back(static_cast<unsigned char>((value >> 16) & 0xFF));
    out.push_back(static_cast<unsigned char>((value >> 8) & 0xFF));
    out.push_back(static_cast<unsigned char>(value & 0xFF));
}

void writeChunk(std::vector<unsigned char>& png, const char* type, const std::vector<unsigned char>& data) {
    writeBigEndian(static_cast<unsigned int>(data.size()), png);
    const unsigned char* type_bytes = reinterpret_cast<const unsigned char*>(type);
    png.insert(png.end(), type_bytes, type_bytes + 4);
    png.insert(png.end(), data.begin(), data.end());

    unsigned int crc = crc32Update(0xFFFFFFFFu, type_bytes, 4);
    if (!data.empty()) crc = crc32Update(crc, data.data(), data.size());
    crc ^= 0xFFFFFFFFu;
    writeBigEndian(crc, png);
}

unsigned int adler32(const unsigned char* data, size_t length) {
    unsigned int a = 1, b = 0;
    for (size_t i = 0; i < length; ++i) {
        a = (a + data[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

}  // namespace detail_image
using namespace detail_image;

int writePngBgra(const std::string& path, const unsigned char* bgra, int width, int height) {
    if (!bgra || width <= 0 || height <= 0) return -1;

    // Raw scanlines: filter byte 0 + RGB triples.
    std::vector<unsigned char> raw;
    raw.reserve(static_cast<size_t>(height) * (static_cast<size_t>(width) * 3 + 1));
    for (int y = 0; y < height; ++y) {
        raw.push_back(0);
        const unsigned char* row = bgra + static_cast<size_t>(y) * width * 4;
        for (int x = 0; x < width; ++x) {
            raw.push_back(row[x * 4 + 2]);
            raw.push_back(row[x * 4 + 1]);
            raw.push_back(row[x * 4 + 0]);
        }
    }

    // zlib stream with stored (uncompressed) deflate blocks.
    std::vector<unsigned char> zlib;
    zlib.push_back(0x78);
    zlib.push_back(0x01);
    size_t offset = 0;
    while (offset < raw.size() || raw.empty()) {
        size_t remaining = raw.size() - offset;
        size_t block = remaining > 65535 ? 65535 : remaining;
        bool final_block = (offset + block) >= raw.size();
        zlib.push_back(final_block ? 0x01 : 0x00);
        zlib.push_back(static_cast<unsigned char>(block & 0xFF));
        zlib.push_back(static_cast<unsigned char>((block >> 8) & 0xFF));
        unsigned short nlen = static_cast<unsigned short>(~block & 0xFFFF);
        zlib.push_back(static_cast<unsigned char>(nlen & 0xFF));
        zlib.push_back(static_cast<unsigned char>((nlen >> 8) & 0xFF));
        if (block > 0) zlib.insert(zlib.end(), raw.begin() + static_cast<long>(offset),
                                   raw.begin() + static_cast<long>(offset + block));
        offset += block;
        if (final_block) break;
    }
    writeBigEndian(adler32(raw.data(), raw.size()), zlib);

    std::vector<unsigned char> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

    std::vector<unsigned char> ihdr;
    writeBigEndian(static_cast<unsigned int>(width), ihdr);
    writeBigEndian(static_cast<unsigned int>(height), ihdr);
    ihdr.push_back(8);  // bit depth
    ihdr.push_back(2);  // colour type: truecolour
    ihdr.push_back(0);  // compression
    ihdr.push_back(0);  // filter
    ihdr.push_back(0);  // interlace
    writeChunk(png, "IHDR", ihdr);
    writeChunk(png, "IDAT", zlib);
    writeChunk(png, "IEND", {});

    FILE* file = nullptr;
    if (fopen_s(&file, path.c_str(), "wb") != 0 || !file) return -1;
    size_t written = std::fwrite(png.data(), 1, png.size(), file);
    std::fclose(file);
    return written == png.size() ? 0 : -1;
}

}  // namespace core
}  // namespace cec
