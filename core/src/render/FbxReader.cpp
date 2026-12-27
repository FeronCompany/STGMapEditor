#include "render/FbxReader.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

#include "render/Rasterizer.h"

namespace cec {
namespace core {
namespace detail_fbx {

constexpr double kFbxTime = 46186158000.0;
constexpr size_t kMaxFileBytes = 1024ull * 1024ull * 1024ull;
constexpr size_t kMaxValueBytes = 512ull * 1024ull * 1024ull;
constexpr size_t kMaxNodes = 1000000;
constexpr size_t kMaxStringBytes = 1024 * 1024;
constexpr size_t kMaxVertices = 4000000;
constexpr size_t kMaxIndices = 12000000;
constexpr size_t kMaxJoints = 4096;
constexpr size_t kMaxTimes = 60000;

void setError(std::string* error, const std::string& message) {
    if (error) *error = message;
}

enum class ValueKind { Integer, Real, String, Raw, IntArray, RealArray };

struct Value {
    ValueKind kind = ValueKind::Integer;
    std::int64_t integer = 0;
    double real = 0.0;
    std::string text;
    std::vector<std::int64_t> ints;
    std::vector<double> reals;
};

struct Node {
    std::string name;
    std::vector<Value> values;
    std::vector<Node> children;
};

const Node* childNode(const Node* node, const char* name) {
    if (!node) return nullptr;
    for (const Node& child : node->children) {
        if (child.name == name) return &child;
    }
    return nullptr;
}

bool valueInteger(const Value& value, std::int64_t* out) {
    if (value.kind == ValueKind::Integer) {
        if (out) *out = value.integer;
        return true;
    }
    if (value.kind == ValueKind::Real && std::isfinite(value.real)) {
        if (out) *out = static_cast<std::int64_t>(value.real);
        return true;
    }
    return false;
}

bool valueNumber(const Value& value, double* out) {
    if (value.kind == ValueKind::Integer) {
        if (out) *out = static_cast<double>(value.integer);
        return true;
    }
    if (value.kind == ValueKind::Real) {
        if (out) *out = value.real;
        return true;
    }
    return false;
}

std::int64_t nodeInt(const Node* node, std::size_t index, std::int64_t fallback) {
    if (!node || index >= node->values.size()) return fallback;
    std::int64_t value = fallback;
    return valueInteger(node->values[index], &value) ? value : fallback;
}

double nodeNumber(const Node* node, std::size_t index, double fallback) {
    if (!node || index >= node->values.size()) return fallback;
    double value = fallback;
    return valueNumber(node->values[index], &value) ? value : fallback;
}

std::string nodeString(const Node* node, std::size_t index, const std::string& fallback = {}) {
    if (!node || index >= node->values.size()) return fallback;
    const Value& value = node->values[index];
    if (value.kind == ValueKind::String || value.kind == ValueKind::Raw) return value.text;
    return fallback;
}

std::vector<double> numericArray(const Node* node) {
    std::vector<double> out;
    if (!node) return out;
    for (const Value& value : node->values) {
        if (value.kind == ValueKind::RealArray) return value.reals;
        if (value.kind == ValueKind::IntArray) {
            out.reserve(value.ints.size());
            for (std::int64_t item : value.ints) out.push_back(static_cast<double>(item));
            return out;
        }
    }
    if (const Node* array = childNode(node, "a")) {
        for (const Value& value : array->values) {
            if (value.kind == ValueKind::RealArray) return value.reals;
            if (value.kind == ValueKind::IntArray) {
                out.reserve(value.ints.size());
                for (std::int64_t item : value.ints) out.push_back(static_cast<double>(item));
                return out;
            }
        }
    }
    for (const Value& value : node->values) {
        double number = 0.0;
        if (valueNumber(value, &number)) out.push_back(number);
    }
    return out;
}

std::vector<std::int64_t> integerArray(const Node* node) {
    std::vector<std::int64_t> out;
    if (!node) return out;
    for (const Value& value : node->values) {
        if (value.kind == ValueKind::IntArray) return value.ints;
        if (value.kind == ValueKind::RealArray) {
            out.reserve(value.reals.size());
            for (double item : value.reals) out.push_back(static_cast<std::int64_t>(std::llround(item)));
            return out;
        }
    }
    if (const Node* array = childNode(node, "a")) {
        for (const Value& value : array->values) {
            if (value.kind == ValueKind::IntArray) return value.ints;
            if (value.kind == ValueKind::RealArray) {
                out.reserve(value.reals.size());
                for (double item : value.reals) out.push_back(static_cast<std::int64_t>(std::llround(item)));
                return out;
            }
        }
    }
    for (const Value& value : node->values) {
        std::int64_t integer = 0;
        if (valueInteger(value, &integer)) out.push_back(integer);
    }
    return out;
}

std::vector<unsigned char> rawArray(const Node* node) {
    std::vector<unsigned char> out;
    if (!node) return out;
    auto append = [&](const Node* source) {
        if (!source) return false;
        for (const Value& value : source->values) {
            if (value.kind == ValueKind::Raw) {
                out.assign(value.text.begin(), value.text.end());
                return true;
            }
        }
        return false;
    };
    if (append(node)) return out;
    if (const Node* content = childNode(node, "Content")) {
        if (append(content)) return out;
    }
    return out;
}

const Node* rootChild(const Node* document, const char* name) {
    if (!document) return nullptr;
    for (const Node& child : document->children) {
        if (child.name == name) return &child;
    }
    return nullptr;
}

struct ByteReader {
    const unsigned char* data = nullptr;
    size_t size = 0;
    size_t pos = 0;

    bool bytes(void* out, size_t count) {
        if (count > size - pos) return false;
        if (count) std::memcpy(out, data + pos, count);
        pos += count;
        return true;
    }
    bool u8(std::uint8_t* out) { return bytes(out, 1); }
    bool u16(std::uint16_t* out) {
        unsigned char b[2] = {};
        if (!bytes(b, 2)) return false;
        *out = static_cast<std::uint16_t>(b[0]) | (static_cast<std::uint16_t>(b[1]) << 8);
        return true;
    }
    bool u32(std::uint32_t* out) {
        unsigned char b[4] = {};
        if (!bytes(b, 4)) return false;
        *out = static_cast<std::uint32_t>(b[0]) | (static_cast<std::uint32_t>(b[1]) << 8) |
               (static_cast<std::uint32_t>(b[2]) << 16) | (static_cast<std::uint32_t>(b[3]) << 24);
        return true;
    }
    bool u64(std::uint64_t* out) {
        unsigned char b[8] = {};
        if (!bytes(b, 8)) return false;
        std::uint64_t value = 0;
        for (int i = 7; i >= 0; --i) value = (value << 8) | b[i];
        *out = value;
        return true;
    }
    bool f32(float* out) {
        std::uint32_t bits = 0;
        if (!u32(&bits)) return false;
        std::memcpy(out, &bits, sizeof(bits));
        return true;
    }
    bool f64(double* out) {
        std::uint64_t bits = 0;
        if (!u64(&bits)) return false;
        std::memcpy(out, &bits, sizeof(bits));
        return true;
    }
};

struct InflateBits {
    const unsigned char* data = nullptr;
    size_t size = 0;
    size_t pos = 0;
    std::uint32_t buffer = 0;
    int count = 0;

    bool read(int bits, std::uint32_t* out) {
        while (count < bits) {
            if (pos >= size) return false;
            buffer |= static_cast<std::uint32_t>(data[pos++]) << count;
            count += 8;
        }
        *out = bits == 0 ? 0 : (buffer & ((1u << bits) - 1u));
        buffer >>= bits;
        count -= bits;
        return true;
    }

    void align() {
        buffer = 0;
        count = 0;
    }
};

struct InflateHuffman {
    std::uint16_t count[16] = {};
    std::uint16_t symbol[320] = {};
};

bool inflateBuild(InflateHuffman* table, const unsigned char* lengths, int count) {
    if (!table || !lengths || count < 0 || count > 320) return false;
    for (int i = 0; i < 16; ++i) table->count[i] = 0;
    for (int i = 0; i < count; ++i) {
        if (lengths[i] > 15) return false;
        ++table->count[lengths[i]];
    }
    if (table->count[0] == count) return false;
    std::uint16_t offsets[16] = {};
    for (int len = 1; len < 15; ++len) offsets[len + 1] = offsets[len] + table->count[len];
    for (int symbol = 0; symbol < count; ++symbol) {
        if (lengths[symbol] != 0) table->symbol[offsets[lengths[symbol]]++] = static_cast<std::uint16_t>(symbol);
    }
    return true;
}

bool inflateDecode(InflateBits& bits, const InflateHuffman& table, int* symbol) {
    if (!symbol) return false;
    int code = 0;
    int first = 0;
    int index = 0;
    for (int len = 1; len <= 15; ++len) {
        std::uint32_t bit = 0;
        if (!bits.read(1, &bit)) return false;
        code |= static_cast<int>(bit);
        const int count = table.count[len];
        if (code - first < count) {
            *symbol = table.symbol[index + code - first];
            return true;
        }
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return false;
}

bool inflateZlib(const unsigned char* source, size_t length, size_t expected, std::vector<unsigned char>* out) {
    if (!out || !source || length < 6 || expected == 0 || expected > kMaxValueBytes) return false;
    if ((source[0] & 0x0F) != 8 || (static_cast<unsigned int>(source[0]) * 256u + source[1]) % 31u != 0) return false;
    InflateBits bits{source + 2, length - 6, 0, 0, 0};
    out->clear();
    out->reserve(expected);
    static const unsigned short length_base[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
        67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const unsigned char length_extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                    2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const unsigned short distance_base[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
        1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const unsigned char distance_extra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6,
                                                      6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    int final_block = 0;
    while (!final_block) {
        std::uint32_t value = 0;
        if (!bits.read(1, &value)) return false;
        final_block = static_cast<int>(value);
        if (!bits.read(2, &value)) return false;
        const int type = static_cast<int>(value);
        if (type == 0) {
            bits.align();
            if (bits.pos + 4 > bits.size) return false;
            const unsigned int length16 = static_cast<unsigned int>(bits.data[bits.pos]) |
                                          (static_cast<unsigned int>(bits.data[bits.pos + 1]) << 8);
            const unsigned int complement = static_cast<unsigned int>(bits.data[bits.pos + 2]) |
                                            (static_cast<unsigned int>(bits.data[bits.pos + 3]) << 8);
            bits.pos += 4;
            if ((length16 ^ 0xFFFFu) != complement || bits.pos + length16 > bits.size ||
                out->size() + length16 > expected) return false;
            out->insert(out->end(), bits.data + bits.pos, bits.data + bits.pos + length16);
            bits.pos += length16;
            continue;
        }
        if (type != 1 && type != 2) return false;
        InflateHuffman length_table;
        InflateHuffman distance_table;
        if (type == 1) {
            unsigned char lengths[288] = {};
            for (int i = 0; i < 144; ++i) lengths[i] = 8;
            for (int i = 144; i < 256; ++i) lengths[i] = 9;
            for (int i = 256; i < 280; ++i) lengths[i] = 7;
            for (int i = 280; i < 288; ++i) lengths[i] = 8;
            unsigned char dist_lengths[32] = {};
            for (int i = 0; i < 32; ++i) dist_lengths[i] = 5;
            if (!inflateBuild(&length_table, lengths, 288) || !inflateBuild(&distance_table, dist_lengths, 32))
                return false;
        } else {
            std::uint32_t hlit = 0, hdist = 0, hclen = 0;
            if (!bits.read(5, &hlit) || !bits.read(5, &hdist) || !bits.read(4, &hclen)) return false;
            const int literal_count = static_cast<int>(hlit) + 257;
            const int distance_count = static_cast<int>(hdist) + 1;
            const int code_count = static_cast<int>(hclen) + 4;
            if (literal_count > 286 || distance_count > 30) return false;
            static const unsigned char order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            unsigned char code_lengths[19] = {};
            for (int i = 0; i < code_count; ++i) {
                if (!bits.read(3, &value)) return false;
                code_lengths[order[i]] = static_cast<unsigned char>(value);
            }
            InflateHuffman code_table;
            if (!inflateBuild(&code_table, code_lengths, 19)) return false;
            unsigned char lengths[320] = {};
            int total = literal_count + distance_count;
            int index = 0;
            while (index < total) {
                int symbol = 0;
                if (!inflateDecode(bits, code_table, &symbol)) return false;
                if (symbol < 16) {
                    lengths[index++] = static_cast<unsigned char>(symbol);
                } else {
                    unsigned char previous = 0;
                    int repeat = 0;
                    if (symbol == 16) {
                        if (index == 0 || !bits.read(2, &value)) return false;
                        previous = lengths[index - 1];
                        repeat = 3 + static_cast<int>(value);
                    } else if (symbol == 17) {
                        if (!bits.read(3, &value)) return false;
                        repeat = 3 + static_cast<int>(value);
                    } else if (symbol == 18) {
                        if (!bits.read(7, &value)) return false;
                        repeat = 11 + static_cast<int>(value);
                    } else {
                        return false;
                    }
                    if (index + repeat > total) return false;
                    for (int r = 0; r < repeat; ++r) lengths[index++] = previous;
                }
            }
            if (!inflateBuild(&length_table, lengths, literal_count) ||
                !inflateBuild(&distance_table, lengths + literal_count, distance_count))
                return false;
        }
        while (true) {
            int symbol = 0;
            if (!inflateDecode(bits, length_table, &symbol)) return false;
            if (symbol < 256) {
                if (out->size() >= expected) return false;
                out->push_back(static_cast<unsigned char>(symbol));
                continue;
            }
            if (symbol == 256) break;
            symbol -= 257;
            if (symbol < 0 || symbol >= 29) return false;
            std::uint32_t extra = 0;
            if (!bits.read(length_extra[symbol], &extra)) return false;
            const size_t copy_length = length_base[symbol] + extra;
            int distance_symbol = 0;
            if (!inflateDecode(bits, distance_table, &distance_symbol) || distance_symbol < 0 || distance_symbol >= 30)
                return false;
            if (!bits.read(distance_extra[distance_symbol], &extra)) return false;
            const size_t distance = distance_base[distance_symbol] + extra;
            if (distance == 0 || distance > out->size() || out->size() + copy_length > expected) return false;
            for (size_t i = 0; i < copy_length; ++i) out->push_back((*out)[out->size() - distance]);
        }
    }
    return out->size() == expected;
}

bool readBinaryArray(ByteReader& reader, char type, Value* out) {
    std::uint32_t count = 0, encoding = 0, compressed = 0;
    if (!reader.u32(&count) || !reader.u32(&encoding) || !reader.u32(&compressed)) return false;
    const size_t element_size = (type == 'f' || type == 'i') ? 4 : (type == 'b') ? 1 : 8;
    const std::uint64_t bytes64 = static_cast<std::uint64_t>(count) * element_size;
    if (bytes64 > kMaxValueBytes) return false;
    const size_t bytes = static_cast<size_t>(bytes64);
    std::vector<unsigned char> raw;
    if (encoding == 1) {
        if (compressed > kMaxValueBytes || compressed > reader.size - reader.pos) return false;
        const unsigned char* compressed_data = reader.data + reader.pos;
        reader.pos += compressed;
        if (!inflateZlib(compressed_data, compressed, bytes, &raw)) return false;
    } else if (encoding == 0) {
        if (compressed != bytes || bytes > reader.size - reader.pos) return false;
        raw.assign(reader.data + reader.pos, reader.data + reader.pos + bytes);
        reader.pos += bytes;
    } else {
        return false;
    }
    if (type == 'f' || type == 'd') {
        out->kind = ValueKind::RealArray;
        out->reals.resize(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            if (type == 'f') {
                float value = 0.0f;
                std::memcpy(&value, raw.data() + static_cast<size_t>(i) * 4, sizeof(value));
                out->reals[i] = value;
            } else {
                double value = 0.0;
                std::memcpy(&value, raw.data() + static_cast<size_t>(i) * 8, sizeof(value));
                out->reals[i] = value;
            }
        }
    } else if (type == 'l' || type == 'i') {
        out->kind = ValueKind::IntArray;
        out->ints.resize(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            if (type == 'i') {
                std::int32_t value = 0;
                std::memcpy(&value, raw.data() + static_cast<size_t>(i) * 4, sizeof(value));
                out->ints[i] = value;
            } else {
                std::int64_t value = 0;
                std::memcpy(&value, raw.data() + static_cast<size_t>(i) * 8, sizeof(value));
                out->ints[i] = value;
            }
        }
    } else {
        out->kind = ValueKind::IntArray;
        out->ints.resize(count);
        for (std::uint32_t i = 0; i < count; ++i) out->ints[i] = raw[i] ? 1 : 0;
    }
    return true;
}

bool readBinaryValue(ByteReader& reader, Value* out, std::string* error) {
    char type = 0;
    if (!reader.bytes(&type, 1)) {
        setError(error, "truncated FBX property type");
        return false;
    }
    switch (type) {
        case 'Y': {
            std::uint16_t value = 0;
            if (!reader.u16(&value)) break;
            out->kind = ValueKind::Integer;
            out->integer = static_cast<std::int16_t>(value);
            return true;
        }
        case 'C': {
            std::uint8_t value = 0;
            if (!reader.u8(&value)) break;
            out->kind = ValueKind::Integer;
            out->integer = value ? 1 : 0;
            return true;
        }
        case 'I': {
            std::uint32_t value = 0;
            if (!reader.u32(&value)) break;
            out->kind = ValueKind::Integer;
            out->integer = static_cast<std::int32_t>(value);
            return true;
        }
        case 'F': {
            float value = 0.0f;
            if (!reader.f32(&value)) break;
            out->kind = ValueKind::Real;
            out->real = value;
            return true;
        }
        case 'D': {
            double value = 0.0;
            if (!reader.f64(&value)) break;
            out->kind = ValueKind::Real;
            out->real = value;
            return true;
        }
        case 'L': {
            std::uint64_t value = 0;
            if (!reader.u64(&value)) break;
            out->kind = ValueKind::Integer;
            out->integer = static_cast<std::int64_t>(value);
            return true;
        }
        case 'f':
        case 'd':
        case 'l':
        case 'i':
        case 'b':
            if (!readBinaryArray(reader, type, out)) {
                setError(error, "invalid compressed FBX array");
                return false;
            }
            return true;
        case 'S':
        case 'R': {
            std::uint32_t length = 0;
            if (!reader.u32(&length) || length > kMaxStringBytes || length > reader.size - reader.pos) break;
            out->kind = type == 'S' ? ValueKind::String : ValueKind::Raw;
            out->text.assign(length, '\0');
            if (length && !reader.bytes(&out->text[0], length)) break;
            return true;
        }
        default:
            setError(error, std::string("unsupported FBX property type: ") + type);
            return false;
    }
    setError(error, "truncated FBX property");
    return false;
}

bool readBinaryNode(ByteReader& reader, std::uint32_t version, int depth, size_t* budget, Node* out,
                    bool* null_node, std::string* error) {
    const bool wide = version >= 7500;
    const size_t header_size = wide ? 25 : 13;
    if (depth > 128 || ++(*budget) > kMaxNodes) {
        setError(error, "FBX node depth or count budget exceeded");
        return false;
    }
    std::uint64_t end_offset = 0, num_properties = 0, property_bytes = 0;
    std::uint8_t name_length = 0;
    if (wide) {
        if (!reader.u64(&end_offset) || !reader.u64(&num_properties) || !reader.u64(&property_bytes) ||
            !reader.u8(&name_length)) {
            setError(error, "truncated FBX node header");
            return false;
        }
    } else {
        std::uint32_t end32 = 0, props32 = 0, bytes32 = 0;
        if (!reader.u32(&end32) || !reader.u32(&props32) || !reader.u32(&bytes32) || !reader.u8(&name_length)) {
            setError(error, "truncated FBX node header");
            return false;
        }
        end_offset = end32;
        num_properties = props32;
        property_bytes = bytes32;
    }
    if (null_node) *null_node = end_offset == 0;
    if (end_offset == 0) return true;
    if (name_length == 0 || name_length > 255 || end_offset > reader.size || end_offset < reader.pos ||
        num_properties > 1000000 || property_bytes > end_offset - reader.pos) {
        setError(error, "invalid FBX node bounds");
        return false;
    }
    out->name.assign(name_length, '\0');
    if (!reader.bytes(&out->name[0], name_length)) {
        setError(error, "truncated FBX node name");
        return false;
    }
    const size_t property_start = reader.pos;
    const size_t property_end = property_start + static_cast<size_t>(property_bytes);
    out->values.reserve(static_cast<size_t>(std::min<std::uint64_t>(num_properties, 64)));
    for (std::uint64_t i = 0; i < num_properties; ++i) {
        Value value;
        if (!readBinaryValue(reader, &value, error)) return false;
        if (reader.pos > property_end) {
            setError(error, "FBX property exceeds declared property list");
            return false;
        }
        out->values.push_back(std::move(value));
    }
    if (reader.pos > property_end) {
        setError(error, "FBX property list length mismatch");
        return false;
    }
    reader.pos = property_end;
    while (reader.pos < end_offset) {
        Node child;
        bool is_null = false;
        if (!readBinaryNode(reader, version, depth + 1, budget, &child, &is_null, error)) return false;
        if (is_null) break;
        out->children.push_back(std::move(child));
    }
    if (reader.pos > end_offset) {
        setError(error, "FBX child node exceeds parent bounds");
        return false;
    }
    reader.pos = static_cast<size_t>(end_offset);
    return true;
}

bool parseBinary(const std::vector<unsigned char>& bytes, Node* document, std::uint32_t* out_version,
                 std::string* error) {
    ByteReader reader{bytes.data(), bytes.size(), 0};
    static const char kMagic[] = "Kaydara FBX Binary  \x00\x1a\x00";
    if (bytes.size() < 27 || std::memcmp(bytes.data(), kMagic, 23) != 0) {
        setError(error, "invalid FBX binary signature");
        return false;
    }
    reader.pos = 23;
    std::uint32_t version = 0;
    if (!reader.u32(&version) || version < 7000 || version > 8000) {
        setError(error, "FBX 7.x binary version required");
        return false;
    }
    if (out_version) *out_version = version;
    const size_t footer = version >= 7500 ? 25 : 13;
    size_t budget = 0;
    while (reader.pos + footer <= bytes.size()) {
        Node node;
        bool is_null = false;
        if (!readBinaryNode(reader, version, 0, &budget, &node, &is_null, error)) return false;
        if (is_null) break;
        document->children.push_back(std::move(node));
    }
    return true;
}

struct AsciiToken {
    enum class Kind { End, Identifier, Number, String, LBrace, RBrace, Colon, Comma, Star };
    Kind kind = Kind::End;
    std::string text;
    double number = 0.0;
    bool integer = false;
};

struct AsciiParser {
    const std::string& text;
    size_t pos = 0;
    std::deque<AsciiToken> lookahead;

    explicit AsciiParser(const std::string& source) : text(source) {}

    static bool delimiter(char c) {
        return c == '{' || c == '}' || c == ':' || c == ',' || c == ';' || c == '"' || c == '*' ||
               std::isspace(static_cast<unsigned char>(c)) != 0;
    }

    AsciiToken lex() {
        while (pos < text.size()) {
            const char c = text[pos];
            if (std::isspace(static_cast<unsigned char>(c))) {
                ++pos;
                continue;
            }
            if (c == ';') {
                while (pos < text.size() && text[pos] != '\n') ++pos;
                continue;
            }
            break;
        }
        AsciiToken token;
        if (pos >= text.size()) return token;
        const char c = text[pos];
        if (c == '{') { token.kind = AsciiToken::Kind::LBrace; ++pos; return token; }
        if (c == '}') { token.kind = AsciiToken::Kind::RBrace; ++pos; return token; }
        if (c == ':') { token.kind = AsciiToken::Kind::Colon; ++pos; return token; }
        if (c == ',') { token.kind = AsciiToken::Kind::Comma; ++pos; return token; }
        if (c == '*') { token.kind = AsciiToken::Kind::Star; ++pos; return token; }
        if (c == '"') {
            ++pos;
            token.kind = AsciiToken::Kind::String;
            while (pos < text.size()) {
                const char ch = text[pos++];
                if (ch == '"') break;
                if (ch == '\\' && pos < text.size()) {
                    const char escaped = text[pos++];
                    switch (escaped) {
                        case 'n': token.text.push_back('\n'); break;
                        case 'r': token.text.push_back('\r'); break;
                        case 't': token.text.push_back('\t'); break;
                        default: token.text.push_back(escaped); break;
                    }
                } else {
                    token.text.push_back(ch);
                }
            }
            return token;
        }
        const size_t start = pos;
        while (pos < text.size() && !delimiter(text[pos])) ++pos;
        if (pos == start) {
            token.kind = AsciiToken::Kind::Identifier;
            token.text.push_back(text[pos++]);
            return token;
        }
        token.text = text.substr(start, pos - start);
        char* end = nullptr;
        const double number = std::strtod(token.text.c_str(), &end);
        if (end && end == token.text.c_str() + token.text.size()) {
            token.kind = AsciiToken::Kind::Number;
            token.number = number;
            token.integer = token.text.find_first_of(".eE") == std::string::npos;
        } else {
            token.kind = AsciiToken::Kind::Identifier;
        }
        return token;
    }

    const AsciiToken& peek(size_t offset = 0) {
        while (lookahead.size() <= offset) lookahead.push_back(lex());
        return lookahead[offset];
    }

    AsciiToken take() {
        if (lookahead.empty()) lookahead.push_back(lex());
        AsciiToken token = std::move(lookahead.front());
        lookahead.pop_front();
        return token;
    }

    bool parseValue(Value* out) {
        const AsciiToken token = take();
        if (token.kind == AsciiToken::Kind::Number) {
            if (token.integer) {
                std::int64_t integer = 0;
                const auto parsed = std::from_chars(token.text.data(), token.text.data() + token.text.size(), integer);
                if (parsed.ec == std::errc{} && parsed.ptr == token.text.data() + token.text.size()) {
                    out->kind = ValueKind::Integer;
                    out->integer = integer;
                } else {
                    out->kind = ValueKind::Real;
                    out->real = token.number;
                }
            } else {
                out->kind = ValueKind::Real;
                out->real = token.number;
            }
            return true;
        }
        if (token.kind == AsciiToken::Kind::Identifier || token.kind == AsciiToken::Kind::String) {
            out->kind = ValueKind::String;
            out->text = token.text;
            return true;
        }
        return false;
    }

    bool parseNode(Node* out, int depth, std::string* error) {
        if (depth > 128) {
            setError(error, "FBX node depth exceeded");
            return false;
        }
        const AsciiToken& name_token = peek();
        if (name_token.kind != AsciiToken::Kind::Identifier && name_token.kind != AsciiToken::Kind::String) {
            setError(error, "expected FBX node name");
            return false;
        }
        out->name = take().text;
        if (peek().kind != AsciiToken::Kind::Colon) {
            setError(error, "expected ':' after FBX node name");
            return false;
        }
        take();
        const bool compact_array = out->name == "a";
        while (true) {
            const AsciiToken& next = peek();
            if (next.kind == AsciiToken::Kind::LBrace || next.kind == AsciiToken::Kind::RBrace ||
                next.kind == AsciiToken::Kind::End || next.kind == AsciiToken::Kind::Comma) {
                break;
            }
            if (compact_array && next.kind == AsciiToken::Kind::Number) {
                Value array;
                array.kind = ValueKind::RealArray;
                while (peek().kind == AsciiToken::Kind::Number) {
                    array.reals.push_back(take().number);
                    if (peek().kind == AsciiToken::Kind::Comma) take();
                    else break;
                }
                out->values.push_back(std::move(array));
                break;
            }
            if (next.kind == AsciiToken::Kind::Identifier && peek(1).kind == AsciiToken::Kind::Colon) break;
            if (next.kind == AsciiToken::Kind::Star) {
                take();
                if (peek().kind != AsciiToken::Kind::Number) {
                    setError(error, "invalid FBX array count");
                    return false;
                }
                Value count;
                count.kind = ValueKind::Integer;
                count.integer = static_cast<std::int64_t>(take().number);
                out->values.push_back(std::move(count));
            } else {
                Value value;
                if (!parseValue(&value)) break;
                out->values.push_back(std::move(value));
            }
            if (peek().kind == AsciiToken::Kind::Comma) {
                take();
                continue;
            }
            break;
        }
        if (peek().kind == AsciiToken::Kind::LBrace) {
            take();
            while (true) {
                const AsciiToken& next = peek();
                if (next.kind == AsciiToken::Kind::RBrace) {
                    take();
                    break;
                }
                if (next.kind == AsciiToken::Kind::End) {
                    setError(error, "unterminated FBX node block");
                    return false;
                }
                if (next.kind != AsciiToken::Kind::Identifier && next.kind != AsciiToken::Kind::String) {
                    take();
                    continue;
                }
                Node child;
                if (!parseNode(&child, depth + 1, error)) return false;
                out->children.push_back(std::move(child));
            }
        }
        return true;
    }

    bool parseDocument(Node* document, std::string* error) {
        while (peek().kind != AsciiToken::Kind::End) {
            if (peek().kind != AsciiToken::Kind::Identifier && peek().kind != AsciiToken::Kind::String) {
                take();
                continue;
            }
            if (peek(1).kind != AsciiToken::Kind::Colon) {
                take();
                continue;
            }
            Node node;
            if (!parseNode(&node, 0, error)) return false;
            document->children.push_back(std::move(node));
        }
        return true;
    }
};

bool parseAscii(const std::string& text, Node* document, std::string* error) {
    if (text.size() > kMaxFileBytes) {
        setError(error, "FBX file exceeds size limit");
        return false;
    }
    AsciiParser parser(text);
    return parser.parseDocument(document, error);
}

Vec3 vec3FromValues(const std::vector<double>& values, std::size_t offset, const Vec3& fallback) {
    if (values.size() < offset + 3) return fallback;
    for (std::size_t i = 0; i < 3; ++i) {
        if (!std::isfinite(values[offset + i])) return fallback;
    }
    return Vec3(static_cast<float>(values[offset]), static_cast<float>(values[offset + 1]),
                static_cast<float>(values[offset + 2]));
}

bool finiteMatrix(const Mat4& matrix) {
    for (const auto& row : matrix.m) {
        for (float value : row) {
            if (!std::isfinite(value)) return false;
        }
    }
    return true;
}

bool invertMatrix(const Mat4& input, Mat4* output) {
    if (!output) return false;
    double aug[4][8] = {};
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) aug[r][c] = input.m[r][c];
        aug[r][r + 4] = 1.0;
    }
    for (int col = 0; col < 4; ++col) {
        int pivot = col;
        for (int row = col + 1; row < 4; ++row) {
            if (std::fabs(aug[row][col]) > std::fabs(aug[pivot][col])) pivot = row;
        }
        if (std::fabs(aug[pivot][col]) < 1e-12) return false;
        if (pivot != col) {
            for (int c = 0; c < 8; ++c) std::swap(aug[pivot][c], aug[col][c]);
        }
        const double divisor = aug[col][col];
        for (int c = 0; c < 8; ++c) aug[col][c] /= divisor;
        for (int row = 0; row < 4; ++row) {
            if (row == col) continue;
            const double factor = aug[row][col];
            for (int c = 0; c < 8; ++c) aug[row][c] -= factor * aug[col][c];
        }
    }
    Mat4 result;
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) result.m[r][c] = static_cast<float>(aug[r][c + 4]);
    }
    if (!finiteMatrix(result)) return false;
    *output = result;
    return true;
}

Mat4 matrixFromQuat(const Quat& q_in) {
    const Quat q = normalizeQuat(q_in);
    Mat4 out;
    const Vec3 x = q.rotate(Vec3(1, 0, 0));
    const Vec3 y = q.rotate(Vec3(0, 1, 0));
    const Vec3 z = q.rotate(Vec3(0, 0, 1));
    out.m[0][0] = x.x; out.m[1][0] = x.y; out.m[2][0] = x.z;
    out.m[0][1] = y.x; out.m[1][1] = y.y; out.m[2][1] = y.z;
    out.m[0][2] = z.x; out.m[1][2] = z.y; out.m[2][2] = z.z;
    return out;
}

Quat quatFromMatrix(const Mat4& m) {
    const float trace = m.m[0][0] + m.m[1][1] + m.m[2][2];
    Quat q;
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q = Quat(0.25f * s, (m.m[2][1] - m.m[1][2]) / s, (m.m[0][2] - m.m[2][0]) / s,
                 (m.m[1][0] - m.m[0][1]) / s);
    } else if (m.m[0][0] > m.m[1][1] && m.m[0][0] > m.m[2][2]) {
        const float s = std::sqrt(std::max(0.0f, 1.0f + m.m[0][0] - m.m[1][1] - m.m[2][2])) * 2.0f;
        q = Quat((m.m[2][1] - m.m[1][2]) / s, 0.25f * s, (m.m[0][1] + m.m[1][0]) / s,
                 (m.m[0][2] + m.m[2][0]) / s);
    } else if (m.m[1][1] > m.m[2][2]) {
        const float s = std::sqrt(std::max(0.0f, 1.0f + m.m[1][1] - m.m[0][0] - m.m[2][2])) * 2.0f;
        q = Quat((m.m[0][2] - m.m[2][0]) / s, (m.m[0][1] + m.m[1][0]) / s, 0.25f * s,
                 (m.m[1][2] + m.m[2][1]) / s);
    } else {
        const float s = std::sqrt(std::max(0.0f, 1.0f + m.m[2][2] - m.m[0][0] - m.m[1][1])) * 2.0f;
        q = Quat((m.m[1][0] - m.m[0][1]) / s, (m.m[0][2] + m.m[2][0]) / s, (m.m[1][2] + m.m[2][1]) / s,
                 0.25f * s);
    }
    return normalizeQuat(q);
}

Mat4 rotationFromOrder(int order, const Vec3& degrees) {
    const float x = degrees.x * kDegToRad;
    const float y = degrees.y * kDegToRad;
    const float z = degrees.z * kDegToRad;
    const Mat4 rx = Mat4::rotationX(x);
    const Mat4 ry = Mat4::rotationY(y);
    const Mat4 rz = Mat4::rotationZ(z);
    switch (order) {
        case 1: return ry * rz * rx;
        case 2: return rx * rz * ry;
        case 3: return rz * rx * ry;
        case 4: return ry * rx * rz;
        case 5: return rx * ry * rz;
        case 0:
        case 6:
        default: return rz * ry * rx;
    }
}

Mat4 rotationFromOrderQuat(int order, const Quat& q) {
    if (order == 0 || order == 6) return matrixFromQuat(q);
    return matrixFromQuat(q);
}

bool decomposeTRS(const Mat4& matrix, BoneTransform* out) {
    if (!out) return false;
    const Vec3 c0(matrix.m[0][0], matrix.m[1][0], matrix.m[2][0]);
    const Vec3 c1(matrix.m[0][1], matrix.m[1][1], matrix.m[2][1]);
    const Vec3 c2(matrix.m[0][2], matrix.m[1][2], matrix.m[2][2]);
    const float sx = length(c0);
    const float sy = length(c1);
    const float sz = length(c2);
    if (sx < 1e-9f || sy < 1e-9f || sz < 1e-9f) return false;
    Mat4 rotation;
    for (int r = 0; r < 3; ++r) {
        rotation.m[r][0] = matrix.m[r][0] / sx;
        rotation.m[r][1] = matrix.m[r][1] / sy;
        rotation.m[r][2] = matrix.m[r][2] / sz;
    }
    if (!finiteMatrix(rotation)) return false;
    out->translation = Vec3(matrix.m[0][3], matrix.m[1][3], matrix.m[2][3]);
    out->scale = Vec3(sx, sy, sz);
    out->rotation = quatFromMatrix(rotation);
    return true;
}

Mat4 rawFbxMatrixToMat4(const std::vector<double>& raw, bool* valid) {
    if (valid) *valid = false;
    if (raw.size() != 16) return Mat4();
    auto isAffine = [](const Mat4& m) {
        return finiteMatrix(m) && std::fabs(m.m[3][0]) < 1e-3f && std::fabs(m.m[3][1]) < 1e-3f &&
               std::fabs(m.m[3][2]) < 1e-3f && std::fabs(m.m[3][3] - 1.0f) < 1e-3f;
    };
    Mat4 transposed;
    Mat4 direct;
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            const float value = static_cast<float>(raw[static_cast<size_t>(r * 4 + c)]);
            transposed.m[c][r] = value;
            direct.m[r][c] = value;
        }
    }
    if (isAffine(transposed)) {
        if (valid) *valid = true;
        return transposed;
    }
    if (isAffine(direct)) {
        if (valid) *valid = true;
        return direct;
    }
    return Mat4();
}

struct FbxMatrixProperty {
    bool valid = false;
    Mat4 matrix;
};

using PropMap = std::map<std::string, std::vector<double>>;

void collectProperties(const Node* node, PropMap* out) {
    if (!node || !out) return;
    for (const Node& child : node->children) {
        if (child.name != "Properties70") continue;
        for (const Node& prop : child.children) {
            if (prop.name != "P" || prop.values.size() < 5) continue;
            if (prop.values[0].kind != ValueKind::String) continue;
            std::vector<double> values;
            for (size_t i = 4; i < prop.values.size(); ++i) {
                double number = 0.0;
                if (valueNumber(prop.values[i], &number)) values.push_back(number);
            }
            (*out)[prop.values[0].text] = std::move(values);
        }
    }
}

bool hasProperty(const PropMap& props, const Node* node, const char* name) {
    if (props.find(name) != props.end()) return true;
    return childNode(node, name) != nullptr;
}

std::vector<double> propertyNumbers(const PropMap& props, const Node* node, const char* name) {
    auto it = props.find(name);
    if (it != props.end()) return it->second;
    if (const Node* child = childNode(node, name)) return numericArray(child);
    return {};
}

double propertyScalar(const PropMap& props, const Node* node, const char* name, double fallback) {
    auto it = props.find(name);
    if (it != props.end() && !it->second.empty()) return it->second[0];
    if (const Node* child = childNode(node, name)) {
        const std::vector<double> values = numericArray(child);
        if (!values.empty()) return values[0];
    }
    return fallback;
}

Vec3 propertyVec3(const PropMap& props, const Node* node, const char* name, const Vec3& fallback) {
    const std::vector<double> values = propertyNumbers(props, node, name);
    return vec3FromValues(values, 0, fallback);
}

struct ModelInfo {
    const struct Element* element = nullptr;
    int parent = -1;
    PropMap props;
    Mat4 rest_local;
    Mat4 rest_world;
};

struct Element {
    const Node* node = nullptr;
    std::string class_name;
    std::string name;
    std::string type;
    std::uint64_t id = 0;
    PropMap props;
};

struct Connection {
    std::string type;
    std::uint64_t src = 0;
    std::uint64_t dst = 0;
    std::string prop;
};

struct LayerData {
    bool present = false;
    std::string mapping;
    std::string reference;
    std::vector<double> values;
    std::vector<std::int64_t> indices;
};

struct BuiltGeometry {
    MeshAsset asset;
    std::vector<unsigned int> control_points;
};

struct CurveData {
    std::vector<double> times;
    std::vector<double> values;

    double eval(double time) const {
        if (values.empty()) return 0.0;
        if (times.empty() || time <= times.front()) return values.front();
        if (time >= times.back()) return values.back();
        const auto upper = std::upper_bound(times.begin(), times.end(), time);
        const size_t next = static_cast<size_t>(upper - times.begin());
        if (next == 0) return values.front();
        const size_t prev = next - 1;
        const double span = times[next] - times[prev];
        const double blend = span > 1e-12 ? (time - times[prev]) / span : 0.0;
        return values[prev] + (values[next] - values[prev]) * blend;
    }
};

struct CurveNodeAnim {
    std::string property;
    std::array<CurveData, 4> curves;
    std::array<bool, 4> present = {false, false, false, false};
};

struct StackAnim {
    std::uint64_t stack_id = 0;
    std::string name;
    double start = 0.0;
    double stop = 0.0;
    bool has_range = false;
    std::map<int, std::map<std::string, CurveNodeAnim>> targets;
};

struct OverrideValues {
    bool has_translation = false;
    Vec3 translation;
    bool has_rotation = false;
    bool rotation_quaternion = false;
    Vec3 rotation_euler;
    Quat rotation;
    bool has_scale = false;
    Vec3 scale;
};

struct MaterialBuildContext {
    std::vector<MaterialSlot>* materials = nullptr;
    std::vector<std::string>* slot_ids = nullptr;
    std::vector<std::vector<unsigned char>>* images = nullptr;
    std::map<std::uint64_t, std::string> texture_paths;
};

Mat4 localMatrixFromProperties(const PropMap& props, const Node* node, const OverrideValues* overrides) {
    const Vec3 translation = overrides && overrides->has_translation
                                 ? overrides->translation
                                 : propertyVec3(props, node, "Lcl Translation", Vec3(0.0f));
    const Vec3 rotation_euler = overrides && overrides->has_rotation && !overrides->rotation_quaternion
                                    ? overrides->rotation_euler
                                    : propertyVec3(props, node, "Lcl Rotation", Vec3(0.0f));
    const Vec3 scaling =
        overrides && overrides->has_scale ? overrides->scale : propertyVec3(props, node, "Lcl Scaling", Vec3(1.0f));
    const Vec3 rotation_offset = propertyVec3(props, node, "RotationOffset", Vec3(0.0f));
    const Vec3 rotation_pivot = propertyVec3(props, node, "RotationPivot", Vec3(0.0f));
    const Vec3 pre_rotation = propertyVec3(props, node, "PreRotation", Vec3(0.0f));
    const Vec3 post_rotation = propertyVec3(props, node, "PostRotation", Vec3(0.0f));
    const Vec3 scaling_offset = propertyVec3(props, node, "ScalingOffset", Vec3(0.0f));
    const Vec3 scaling_pivot = propertyVec3(props, node, "ScalingPivot", Vec3(0.0f));
    const int rotation_order =
        static_cast<int>(propertyScalar(props, node, "RotationOrder", 0.0));
    Mat4 rotation = rotationFromOrder(rotation_order, rotation_euler);
    if (overrides && overrides->has_rotation && overrides->rotation_quaternion) {
        rotation = rotationFromOrderQuat(rotation_order, overrides->rotation);
    }
    const Mat4 post_inverse = rotationFromOrder(0, Vec3(-post_rotation.x, -post_rotation.y, -post_rotation.z));
    const Mat4 result = Mat4::translation(translation) * rotationFromOrder(0, rotation_offset) *
                        Mat4::translation(rotation_pivot) * rotationFromOrder(0, pre_rotation) * rotation *
                        post_inverse * Mat4::translation(rotation_pivot * -1.0f) *
                        Mat4::translation(scaling_offset) * Mat4::translation(scaling_pivot) *
                        Mat4::scaling(scaling) * Mat4::translation(scaling_pivot * -1.0f);
    return result;
}

Mat4 quatMatrix(const Quat& q) { return matrixFromQuat(q); }

struct Extractor {
    const Node* document = nullptr;
    std::filesystem::path source_dir;
    FbxImportResult* result = nullptr;
    std::string* error = nullptr;
    std::vector<Element> elements;
    std::unordered_map<std::uint64_t, size_t> element_lookup;
    std::vector<Connection> connections;
    std::vector<ModelInfo> models;
    std::unordered_map<std::uint64_t, int> model_by_element;
    std::vector<int> model_order;
    std::uint64_t default_material_id = 0;

    const Element* element(std::uint64_t id) const {
        auto it = element_lookup.find(id);
        return it == element_lookup.end() ? nullptr : &elements[it->second];
    }
    int modelIndex(std::uint64_t element_id) const {
        auto it = model_by_element.find(element_id);
        return it == model_by_element.end() ? -1 : it->second;
    }
    bool isClass(std::uint64_t id, const char* class_name) const {
        const Element* e = element(id);
        return e && e->class_name == class_name;
    }

    bool parseScene();
    bool parseModels();
    bool parseConnections();
    bool computeModelOrder();
    bool worldRestForModel(int model_index, Mat4* out) const;
    std::uint64_t geometryModelId(std::uint64_t geometry_id) const;
    bool geometryMaterials(std::uint64_t geometry_id, std::uint64_t model_id,
                           MaterialBuildContext* context);
    bool materialSlot(const Element& material, MaterialBuildContext* context, MaterialSlot* out);
    std::string texturePath(const Element& texture, MaterialBuildContext* context);
    bool buildGeometry(std::uint64_t geometry_id, std::uint64_t model_id, bool unique_vertices,
                       BuiltGeometry* out);
    bool buildSkeletal(const Element& geometry, int model_index, FbxSkeletalMeshData* out);
    bool buildGeometryOnly(const Element& geometry, int model_index, BuiltGeometry* out);
    bool buildSkinSkeleton(const Element& geometry, int model_index, const BuiltGeometry& built,
                           SkeletalMeshData* out, std::vector<int>* joint_models_out = nullptr);
    std::vector<const Element*> geometryClusters(std::uint64_t geometry_id);
    bool buildAnimationForSkeleton(const std::vector<int>& joint_models, int mesh_model_index,
                                   const std::string& animation_name);
    bool extract();
    void warn(const std::string& message) {
        if (result) result->warnings.push_back(message);
    }
};

std::string stripObjectPrefix(const std::string& name) {
    const size_t binary_separator = name.find('\0');
    if (binary_separator != std::string::npos && binary_separator + 1 < name.size() &&
        name[binary_separator + 1] == '\x01') {
        return name.substr(0, binary_separator);
    }
    const size_t split = name.find("::");
    return split == std::string::npos ? name : name.substr(split + 2);
}

bool Extractor::parseConnections() {
    const Node* container = rootChild(document, "Connections");
    if (!container) return true;
    connections.reserve(container->children.size());
    for (const Node& node : container->children) {
        if (node.name != "C" || node.values.size() < 3) continue;
        Connection connection;
        connection.type = nodeString(&node, 0);
        std::int64_t src = 0, dst = 0;
        if (!valueInteger(node.values[1], &src) || !valueInteger(node.values[2], &dst)) continue;
        connection.src = static_cast<std::uint64_t>(src);
        connection.dst = static_cast<std::uint64_t>(dst);
        connection.prop = nodeString(&node, 3);
        connections.push_back(std::move(connection));
    }
    return true;
}

bool Extractor::parseScene() {
    const Node* objects = rootChild(document, "Objects");
    if (!objects) {
        setError(error, "FBX file has no Objects section");
        return false;
    }
    elements.reserve(objects->children.size());
    for (const Node& node : objects->children) {
        if (node.values.empty()) continue;
        std::int64_t id = 0;
        if (!valueInteger(node.values[0], &id)) continue;
        Element item;
        item.node = &node;
        item.class_name = node.name;
        item.name = stripObjectPrefix(nodeString(&node, 1));
        item.type = nodeString(&node, 2);
        item.id = static_cast<std::uint64_t>(id);
        collectProperties(&node, &item.props);
        if (element_lookup.find(item.id) != element_lookup.end()) continue;
        element_lookup[item.id] = elements.size();
        elements.push_back(std::move(item));
    }
    if (!parseConnections()) return false;
    return parseModels();
}

bool Extractor::parseModels() {
    for (const Element& item : elements) {
        if (item.class_name != "Model") continue;
        ModelInfo model;
        model.element = &item;
        model.props = item.props;
        model_by_element[item.id] = static_cast<int>(models.size());
        models.push_back(std::move(model));
    }
    for (const Connection& connection : connections) {
        if (connection.type != "OO" || !connection.prop.empty()) continue;
        const int child = modelIndex(connection.src);
        const int parent = modelIndex(connection.dst);
        if (child >= 0 && parent >= 0 && child != parent) models[child].parent = parent;
    }
    for (ModelInfo& model : models) {
        model.rest_local = localMatrixFromProperties(model.props, model.element->node, nullptr);
    }
    return computeModelOrder();
}

bool Extractor::computeModelOrder() {
    const size_t count = models.size();
    std::vector<int> state(count, 0);
    model_order.clear();
    model_order.reserve(count);
    std::function<bool(int)> visit = [&](int index) {
        if (index < 0 || index >= static_cast<int>(count)) return false;
        if (state[index] == 2) return true;
        if (state[index] == 1) return false;
        state[index] = 1;
        const int parent = models[index].parent;
        if (parent >= 0 && parent < static_cast<int>(count) && !visit(parent)) return false;
        state[index] = 2;
        model_order.push_back(index);
        return true;
    };
    for (int i = 0; i < static_cast<int>(count); ++i) {
        if (!visit(i)) {
            setError(error, "FBX model hierarchy contains a cycle");
            return false;
        }
    }
    for (int index : model_order) {
        const int parent = models[index].parent;
        models[index].rest_world =
            parent >= 0 ? models[parent].rest_world * models[index].rest_local : models[index].rest_local;
    }
    return true;
}

bool Extractor::worldRestForModel(int model_index, Mat4* out) const {
    if (!out || model_index < 0 || model_index >= static_cast<int>(models.size())) return false;
    *out = models[model_index].rest_world;
    return true;
}

std::uint64_t Extractor::geometryModelId(std::uint64_t geometry_id) const {
    for (const Connection& connection : connections) {
        if (connection.type != "OO" || !connection.prop.empty()) continue;
        std::uint64_t other = 0;
        if (connection.src == geometry_id) other = connection.dst;
        else if (connection.dst == geometry_id) other = connection.src;
        else continue;
        if (isClass(other, "Model")) return other;
    }
    return 0;
}

bool Extractor::buildGeometry(std::uint64_t geometry_id, std::uint64_t model_id, bool unique_vertices,
                              BuiltGeometry* out) {
    const Element* geometry = element(geometry_id);
    if (!geometry || !geometry->node || geometry->class_name != "Geometry") {
        setError(error, "invalid FBX geometry element");
        return false;
    }
    const Node* geom = geometry->node;
    const std::vector<double> positions = numericArray(childNode(geom, "Vertices"));
    const std::vector<std::int64_t> polygon_vertices = integerArray(childNode(geom, "PolygonVertexIndex"));
    if (positions.empty() || positions.size() % 3 != 0 || polygon_vertices.empty()) {
        setError(error, "FBX geometry has no vertices or polygons");
        return false;
    }
    if (positions.size() / 3 > kMaxVertices) {
        setError(error, "FBX geometry exceeds vertex budget");
        return false;
    }
    MaterialBuildContext material_context;
    material_context.materials = &out->asset.materials;
    material_context.slot_ids = &out->asset.slot_ids;
    material_context.images = &out->asset.images;
    if (!geometryMaterials(geometry_id, model_id, &material_context)) return false;
    const size_t material_count = std::max<size_t>(1, out->asset.materials.size());

    auto readLayer = [&](const char* element_name, const char* values_name, const char* indices_name,
                         LayerData* layer) {
        const Node* node = childNode(geom, element_name);
        if (!node) return;
        layer->mapping = nodeString(childNode(node, "MappingInformationType"), 0, "ByPolygonVertex");
        layer->reference = nodeString(childNode(node, "ReferenceInformationType"), 0, "Direct");
        layer->values = numericArray(childNode(node, values_name));
        layer->indices = integerArray(childNode(node, indices_name));
        layer->present = !layer->values.empty();
    };
    LayerData normals, uvs, colors, tangents;
    readLayer("LayerElementNormal", "Normals", "NormalsIndex", &normals);
    readLayer("LayerElementUV", "UV", "UVIndex", &uvs);
    readLayer("LayerElementColor", "Colors", "ColorIndex", &colors);
    readLayer("LayerElementTangent", "Tangents", "TangentsIndex", &tangents);
    LayerData material_layer;
    if (const Node* node = childNode(geom, "LayerElementMaterial")) {
        material_layer.mapping = nodeString(childNode(node, "MappingInformationType"), 0, "ByPolygon");
        material_layer.reference = nodeString(childNode(node, "ReferenceInformationType"), 0, "IndexToDirect");
        material_layer.indices = integerArray(childNode(node, "Materials"));
        material_layer.present = !material_layer.indices.empty();
    }

    auto mappedIndex = [](const LayerData& layer, int mapping_index, int corner_index, int control_point,
                          int polygon_index) -> std::int64_t {
        if (!layer.present) return -1;
        int index = mapping_index;
        if (layer.mapping == "ByPolygonVertex" || layer.mapping == "ByPolygonvertex") index = corner_index;
        else if (layer.mapping == "ByVertice" || layer.mapping == "ByVertex" ||
                 layer.mapping == "ByControlPoint") index = control_point;
        else if (layer.mapping == "ByPolygon") index = polygon_index;
        else if (layer.mapping == "AllSame") index = 0;
        if (index < 0) return -1;
        if (layer.reference.find("Index") != std::string::npos) {
            if (static_cast<size_t>(index) >= layer.indices.size()) return -1;
            return layer.indices[static_cast<size_t>(index)];
        }
        if (index == 0 && layer.mapping == "AllSame" && layer.reference.empty()) return 0;
        return index;
    };

    struct Bucket {
        std::vector<Vertex> vertices;
        std::vector<unsigned int> indices;
        std::map<std::array<int, 5>, unsigned int> lookup;
    };
    std::vector<Bucket> buckets(material_count);
    std::vector<unsigned int> final_control_points;
    out->control_points.clear();
    out->asset.mesh.vertices.clear();
    out->asset.mesh.indices.clear();
    out->asset.parts.clear();
    out->asset.has_uv = uvs.present;
    const bool has_normals = normals.present;
    const bool has_colors = colors.present;
    const bool has_tangents = tangents.present && uvs.present;
    std::size_t global_corner = 0;
    std::size_t polygon_index = 0;
    std::size_t cursor = 0;
    while (cursor < polygon_vertices.size()) {
        std::vector<int> corners;
        const std::size_t corner_start = global_corner;
        while (cursor < polygon_vertices.size()) {
            const std::int64_t raw = polygon_vertices[cursor++];
            const bool last = raw < 0;
            const std::int64_t control = last ? (~raw) : raw;
            if (control < 0 || static_cast<size_t>(control) * 3 + 2 >= positions.size()) {
                setError(error, "FBX polygon references an invalid control point");
                return false;
            }
            corners.push_back(static_cast<int>(control));
            ++global_corner;
            if (last) break;
        }
        if (corners.size() >= 3) {
            int material_slot = 0;
            if (material_layer.present) {
                int mat_index = 0;
                const int corner = static_cast<int>(corner_start);
                const int polygon = static_cast<int>(polygon_index);
                if (material_layer.mapping == "ByPolygon") mat_index = polygon;
                else if (material_layer.mapping == "ByPolygonVertex" || material_layer.mapping == "ByPolygonvertex")
                    mat_index = corner;
                else if (material_layer.mapping == "AllSame") mat_index = 0;
                else mat_index = polygon;
                if (mat_index >= 0 && static_cast<size_t>(mat_index) < material_layer.indices.size()) {
                    const std::int64_t value = material_layer.indices[static_cast<size_t>(mat_index)];
                    if (value >= 0 && static_cast<size_t>(value) < material_count) material_slot = static_cast<int>(value);
                }
            }
            Bucket& bucket = buckets[static_cast<size_t>(material_slot)];
            for (size_t k = 1; k + 1 < corners.size(); ++k) {
                const int corner_indices[3] = {0, static_cast<int>(k), static_cast<int>(k + 1)};
                unsigned int triangle_indices[3] = {};
                for (int t = 0; t < 3; ++t) {
                    const size_t local_corner = static_cast<size_t>(corner_indices[t]);
                    const int control = corners[local_corner];
                    const int global = static_cast<int>(corner_start + local_corner);
                    const std::int64_t normal_index =
                        mappedIndex(normals, global, global, control, static_cast<int>(polygon_index));
                    const std::int64_t uv_index =
                        mappedIndex(uvs, global, global, control, static_cast<int>(polygon_index));
                    const std::int64_t color_index =
                        mappedIndex(colors, global, global, control, static_cast<int>(polygon_index));
                    const std::int64_t tangent_index =
                        mappedIndex(tangents, global, global, control, static_cast<int>(polygon_index));
                    const std::array<int, 5> key = {control, static_cast<int>(normal_index),
                                                    static_cast<int>(uv_index), static_cast<int>(color_index),
                                                    static_cast<int>(tangent_index)};
                    unsigned int vertex_index = 0;
                    bool fresh = true;
                    if (!unique_vertices) {
                        auto found = bucket.lookup.find(key);
                        if (found != bucket.lookup.end()) {
                            vertex_index = found->second;
                            fresh = false;
                        }
                    }
                    if (fresh) {
                        if (bucket.vertices.size() + out->control_points.size() >= kMaxVertices) {
                            setError(error, "FBX geometry exceeds vertex budget");
                            return false;
                        }
                        Vertex vertex;
                        const size_t pos = static_cast<size_t>(control) * 3;
                        vertex.position = Vec3(static_cast<float>(positions[pos]), static_cast<float>(positions[pos + 1]),
                                               static_cast<float>(positions[pos + 2]));
                        if (has_normals && normal_index >= 0 && static_cast<size_t>(normal_index) * 3 + 2 < normals.values.size()) {
                            const size_t index = static_cast<size_t>(normal_index) * 3;
                            vertex.normal = Vec3(static_cast<float>(normals.values[index]),
                                                 static_cast<float>(normals.values[index + 1]),
                                                 static_cast<float>(normals.values[index + 2]));
                        }
                        if (uvs.present && uv_index >= 0 && static_cast<size_t>(uv_index) * 2 + 1 < uvs.values.size()) {
                            const size_t index = static_cast<size_t>(uv_index) * 2;
                            vertex.uv = Vec2(static_cast<float>(uvs.values[index]),
                                             static_cast<float>(uvs.values[index + 1]));
                        }
                        if (has_colors && color_index >= 0 && static_cast<size_t>(color_index) * 4 + 2 < colors.values.size()) {
                            const size_t index = static_cast<size_t>(color_index) * 4;
                            vertex.color = Vec3(static_cast<float>(colors.values[index]),
                                                static_cast<float>(colors.values[index + 1]),
                                                static_cast<float>(colors.values[index + 2]));
                        }
                        if (has_tangents && tangent_index >= 0 &&
                            static_cast<size_t>(tangent_index) * 4 + 3 < tangents.values.size()) {
                            const size_t index = static_cast<size_t>(tangent_index) * 4;
                            vertex.tangent = Vec4(static_cast<float>(tangents.values[index]),
                                                  static_cast<float>(tangents.values[index + 1]),
                                                  static_cast<float>(tangents.values[index + 2]),
                                                  static_cast<float>(tangents.values[index + 3]));
                        }
                        vertex_index = static_cast<unsigned int>(bucket.vertices.size());
                        bucket.vertices.push_back(vertex);
                        out->control_points.push_back(static_cast<unsigned int>(control));
                        if (!unique_vertices) bucket.lookup[key] = vertex_index;
                    }
                    triangle_indices[t] = vertex_index;
                }
                if (bucket.indices.size() + 3 > kMaxIndices) {
                    setError(error, "FBX geometry exceeds index budget");
                    return false;
                }
                bucket.indices.push_back(triangle_indices[0]);
                bucket.indices.push_back(triangle_indices[1]);
                bucket.indices.push_back(triangle_indices[2]);
            }
        }
        ++polygon_index;
    }
    for (Bucket& bucket : buckets) {
        if (bucket.indices.empty()) continue;
        const unsigned int base = static_cast<unsigned int>(out->asset.mesh.vertices.size());
        const unsigned int first = static_cast<unsigned int>(out->asset.mesh.indices.size());
        for (const Vertex& vertex : bucket.vertices) out->asset.mesh.vertices.push_back(vertex);
        for (unsigned int index : bucket.indices) out->asset.mesh.indices.push_back(base + index);
        SubMesh part;
        part.first_index = first;
        part.index_count = static_cast<unsigned int>(bucket.indices.size());
        part.material_slot = static_cast<unsigned int>(&bucket - buckets.data());
        out->asset.parts.push_back(part);
    }
    if (out->asset.mesh.indices.empty()) {
        setError(error, "FBX geometry produced no triangles");
        return false;
    }
    return true;
}

bool Extractor::materialSlot(const Element& material, MaterialBuildContext* context, MaterialSlot* out) {
    if (!context || !out) return false;
    const PropMap& props = material.props;
    const Node* node = material.node;
    auto color = [&](const char* first, const char* second, const Vec3& fallback) {
        if (hasProperty(props, node, first)) return propertyVec3(props, node, first, fallback);
        return propertyVec3(props, node, second, fallback);
    };
    const Vec3 diffuse = color("DiffuseColor", "Diffuse", Vec3(0.8f));
    float opacity = 1.0f;
    if (hasProperty(props, node, "Opacity"))
        opacity = clampf(static_cast<float>(propertyScalar(props, node, "Opacity", 1.0)), 0.0f, 1.0f);
    else if (hasProperty(props, node, "TransparencyFactor"))
        opacity = 1.0f - clampf(static_cast<float>(propertyScalar(props, node, "TransparencyFactor", 0.0)), 0.0f, 1.0f);
    const float metalness =
        clampf(static_cast<float>(propertyScalar(props, node, "Metalness", propertyScalar(props, node, "Metallic", 0.0))),
               0.0f, 1.0f);
    float roughness = 0.72f;
    if (hasProperty(props, node, "Roughness")) {
        roughness = clampf(static_cast<float>(propertyScalar(props, node, "Roughness", 0.72)), 0.04f, 1.0f);
    } else {
        const char* exponent_name = hasProperty(props, node, "ShininessExponent") ? "ShininessExponent" : "Shininess";
        if (hasProperty(props, node, exponent_name)) {
            const float exponent = static_cast<float>(propertyScalar(props, node, exponent_name, 16.0));
            roughness = clampf(1.0f - std::sqrt(clampf(std::max(0.0f, exponent) / 100.0f, 0.0f, 1.0f)), 0.05f, 1.0f);
        }
    }
    const Vec3 emission = color("EmissiveColor", "Emissive", Vec3(0.0f));
    out->material_id = "builtin:mesh_pbr";
    out->setParam("base_color", Vec4(diffuse, opacity));
    out->setParam("metallic", Vec4(metalness, 0.0f, 0.0f, 0.0f));
    out->setParam("roughness", Vec4(roughness, 0.0f, 0.0f, 0.0f));
    out->setParam("emission_color", Vec4(emission, 1.0f));
    const bool two_sided = propertyScalar(props, node, "TwoSided", 1.0) > 0.5;
    out->setParam("two_sided", Vec4(two_sided ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f));
    for (const Connection& connection : connections) {
        if (connection.dst != material.id) continue;
        const Element* texture = element(connection.src);
        if (!texture || texture->class_name != "Texture") continue;
        std::string prop = connection.prop;
        for (char& c : prop) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        std::string slot_name;
        if (prop.find("normal") != std::string::npos || prop.find("bump") != std::string::npos) slot_name = "normal_map";
        else if (prop.find("emissive") != std::string::npos) slot_name = "emission_map";
        else if (prop.find("diffuse") != std::string::npos || prop.find("base") != std::string::npos) slot_name = "color_map";
        if (slot_name.empty()) continue;
        const std::string path = texturePath(*texture, context);
        if (!path.empty()) out->setTexture(slot_name, path);
    }
    return true;
}

std::string Extractor::texturePath(const Element& texture, MaterialBuildContext* context) {
    if (!context || !context->images) return {};
    auto cached = context->texture_paths.find(texture.id);
    if (cached != context->texture_paths.end()) return cached->second;
    const Element* video = nullptr;
    for (const Connection& connection : connections) {
        const Element* other = nullptr;
        if (connection.src == texture.id) other = element(connection.dst);
        else if (connection.dst == texture.id) other = element(connection.src);
        if (other && other->class_name == "Video") {
            video = other;
            break;
        }
    }
    std::vector<unsigned char> bytes;
    if (video) bytes = rawArray(video->node);
    if (bytes.empty()) bytes = rawArray(texture.node);
    std::string filename;
    for (const Element* source : {video, &texture}) {
        if (!source || !source->node) continue;
        filename = nodeString(childNode(source->node, "RelativeFilename"), 0);
        if (filename.empty()) filename = nodeString(childNode(source->node, "FileName"), 0);
        if (!filename.empty()) break;
    }
    if (bytes.empty() && !filename.empty()) {
        std::filesystem::path file = std::filesystem::u8path(filename);
        std::error_code ec;
        if (!file.is_absolute()) file = source_dir / file;
        if (std::filesystem::is_regular_file(file, ec)) {
            const auto size = std::filesystem::file_size(file, ec);
            if (!ec && size > 0 && size <= 128ull * 1024ull * 1024ull) {
                std::ifstream input(file, std::ios::binary);
                if (input) {
                    bytes.resize(static_cast<size_t>(size));
                    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                    if (!input) bytes.clear();
                }
            }
        }
    }
    if (bytes.empty() || bytes.size() > 128ull * 1024ull * 1024ull) {
        context->texture_paths[texture.id] = {};
        return {};
    }
    context->images->push_back(std::move(bytes));
    const std::string path = "glb:image/" + std::to_string(context->images->size() - 1);
    context->texture_paths[texture.id] = path;
    return path;
}

bool Extractor::geometryMaterials(std::uint64_t geometry_id, std::uint64_t model_id,
                                  MaterialBuildContext* context) {
    context->materials->clear();
    context->slot_ids->clear();
    context->images->clear();
    context->texture_paths.clear();
    std::vector<std::uint64_t> material_ids;
    for (const Connection& connection : connections) {
        if (connection.type != "OO") continue;
        const Element* source = element(connection.src);
        if (!source || source->class_name != "Material") continue;
        if (connection.dst != model_id && connection.dst != geometry_id) continue;
        if (std::find(material_ids.begin(), material_ids.end(), source->id) == material_ids.end())
            material_ids.push_back(source->id);
    }
    bool first = true;
    for (std::uint64_t id : material_ids) {
        const Element* material = element(id);
        MaterialSlot slot;
        if (material) {
            materialSlot(*material, context, &slot);
        } else {
            slot.material_id = "builtin:mesh_pbr";
        }
        if (first) {
            slot.material_id = "builtin:mesh_pbr";
            first = false;
        }
        std::string slot_id = material && !material->name.empty() ? material->name : "material_" + std::to_string(context->materials->size());
        std::string unique = slot_id;
        int suffix = 2;
        while (std::find(context->slot_ids->begin(), context->slot_ids->end(), unique) != context->slot_ids->end())
            unique = slot_id + "_" + std::to_string(suffix++);
        context->materials->push_back(std::move(slot));
        context->slot_ids->push_back(std::move(unique));
    }
    if (context->materials->empty()) {
        MaterialSlot slot;
        slot.material_id = "builtin:mesh_pbr";
        context->materials->push_back(std::move(slot));
        context->slot_ids->push_back("default");
    }
    return true;
}

std::vector<const Element*> Extractor::geometryClusters(std::uint64_t geometry_id) {
    std::uint64_t skin_id = 0;
    for (const Connection& connection : connections) {
        const Element* other = nullptr;
        if (connection.src == geometry_id) other = element(connection.dst);
        else if (connection.dst == geometry_id) other = element(connection.src);
        if (other && other->class_name == "Deformer" && other->type == "Skin") {
            skin_id = other->id;
            break;
        }
    }
    std::vector<const Element*> clusters;
    if (!skin_id) return clusters;
    for (const Connection& connection : connections) {
        const Element* other = nullptr;
        if (connection.src == skin_id) other = element(connection.dst);
        else if (connection.dst == skin_id) other = element(connection.src);
        if (other && other->class_name == "Deformer" && other->type == "Cluster") clusters.push_back(other);
    }
    return clusters;
}

bool Extractor::buildGeometryOnly(const Element& geometry, int model_index, BuiltGeometry* out) {
    const ModelInfo* model = model_index >= 0 && model_index < static_cast<int>(models.size())
                                 ? &models[model_index]
                                 : nullptr;
    return buildGeometry(geometry.id, model && model->element ? model->element->id : 0, false, out);
}

bool Extractor::buildSkinSkeleton(const Element& geometry, int mesh_model_index, const BuiltGeometry& built,
                                  SkeletalMeshData* out, std::vector<int>* joint_models_out) {
    struct ClusterTemp {
        const Element* element = nullptr;
        int bone_model = -1;
        std::vector<std::int64_t> indices;
        std::vector<double> weights;
        Mat4 inverse_bind;
        bool has_inverse_bind = false;
    };
    if (!out || mesh_model_index < 0 || mesh_model_index >= static_cast<int>(models.size())) return false;
    const std::vector<const Element*> cluster_elements = geometryClusters(geometry.id);
    std::vector<ClusterTemp> clusters;
    for (const Element* cluster : cluster_elements) {
        if (!cluster || !cluster->node) continue;
        ClusterTemp item;
        item.element = cluster;
        for (const Connection& connection : connections) {
            const Element* other = nullptr;
            if (connection.src == cluster->id) other = element(connection.dst);
            else if (connection.dst == cluster->id) other = element(connection.src);
            if (!other || other->class_name != "Model") continue;
            const int index = modelIndex(other->id);
            if (index >= 0) {
                item.bone_model = index;
                break;
            }
        }
        if (item.bone_model < 0) continue;
        item.indices = integerArray(childNode(cluster->node, "Indexes"));
        item.weights = numericArray(childNode(cluster->node, "Weights"));
        if (item.indices.empty() || item.indices.size() != item.weights.size()) continue;
        const std::vector<double> raw = numericArray(childNode(cluster->node, "Transform"));
        bool valid = false;
        const Mat4 matrix = rawFbxMatrixToMat4(raw, &valid);
        if (valid) {
            item.inverse_bind = matrix;
            item.has_inverse_bind = true;
        }
        clusters.push_back(std::move(item));
    }
    if (clusters.empty()) {
        setError(error, "FBX skin has no usable bone clusters");
        return false;
    }
    std::set<int> joint_set;
    for (const ClusterTemp& cluster : clusters) {
        int current = cluster.bone_model;
        while (current >= 0 && current != mesh_model_index) {
            joint_set.insert(current);
            current = models[current].parent;
        }
    }
    std::vector<int> joint_models;
    for (int index : model_order) {
        if (joint_set.find(index) != joint_set.end()) joint_models.push_back(index);
    }
    if (joint_models.empty() || joint_models.size() > kMaxJoints) {
        setError(error, "FBX skeleton has no joints or exceeds joint budget");
        return false;
    }
    if (joint_models_out) *joint_models_out = joint_models;
    std::map<int, int> joint_index;
    for (size_t i = 0; i < joint_models.size(); ++i) joint_index[joint_models[i]] = static_cast<int>(i);
    Mat4 inverse_mesh_world;
    if (!invertMatrix(models[mesh_model_index].rest_world, &inverse_mesh_world)) {
        setError(error, "FBX mesh model transform is singular");
        return false;
    }
    std::map<int, const ClusterTemp*> cluster_by_bone;
    for (const ClusterTemp& cluster : clusters) cluster_by_bone[cluster.bone_model] = &cluster;
    out->joints.resize(joint_models.size());
    std::set<std::string> used_names;
    for (size_t i = 0; i < joint_models.size(); ++i) {
        const int model_index = joint_models[i];
        const ModelInfo& model = models[model_index];
        SkeletonJoint& joint = out->joints[i];
        joint.name = model.element && !model.element->name.empty() ? model.element->name
                                                                   : ("Joint_" + std::to_string(i));
        if (!used_names.insert(joint.name).second) {
            const std::string base = joint.name;
            int suffix = 2;
            std::string candidate = base + "_" + std::to_string(suffix++);
            while (!used_names.insert(candidate).second) candidate = base + "_" + std::to_string(suffix++);
            joint.name = candidate;
        }
        const int parent_model = model.parent;
        auto parent_found = joint_index.find(parent_model);
        joint.parent = parent_found == joint_index.end() ? -1 : parent_found->second;
        const Mat4 joint_world = inverse_mesh_world * model.rest_world;
        Mat4 local = joint_world;
        if (joint.parent >= 0) {
            const Mat4 parent_world = inverse_mesh_world * models[joint_models[static_cast<size_t>(joint.parent)]].rest_world;
            Mat4 inverse_parent;
            if (!invertMatrix(parent_world, &inverse_parent)) {
                setError(error, "FBX joint transform is singular");
                return false;
            }
            local = inverse_parent * joint_world;
        }
        BoneTransform rest;
        if (!decomposeTRS(local, &rest)) {
            setError(error, "FBX joint local transform is singular");
            return false;
        }
        joint.rest_translation = rest.translation;
        joint.rest_rotation = rest.rotation;
        joint.rest_scale = rest.scale;
        auto cluster_found = cluster_by_bone.find(model_index);
        if (cluster_found != cluster_by_bone.end() && cluster_found->second->has_inverse_bind) {
            joint.inverse_bind = cluster_found->second->inverse_bind;
        } else if (!invertMatrix(joint_world, &joint.inverse_bind)) {
            joint.inverse_bind.identity();
        }
    }
    std::map<unsigned int, std::map<int, double>> influences;
    for (const ClusterTemp& cluster : clusters) {
        auto joint_found = joint_index.find(cluster.bone_model);
        if (joint_found == joint_index.end()) continue;
        for (size_t i = 0; i < cluster.indices.size(); ++i) {
            const std::int64_t cp = cluster.indices[i];
            const double weight = cluster.weights[i];
            if (cp < 0 || !std::isfinite(weight) || weight <= 0.0 || weight > 1000.0) continue;
            influences[static_cast<unsigned int>(cp)][joint_found->second] += weight;
        }
    }
    out->skin_weights.assign(built.control_points.size(), SkinWeight());
    for (size_t i = 0; i < built.control_points.size(); ++i) {
        auto found = influences.find(built.control_points[i]);
        if (found == influences.end()) continue;
        std::vector<std::pair<int, double>> list(found->second.begin(), found->second.end());
        std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        if (list.size() > 4) list.resize(4);
        double sum = 0.0;
        for (const auto& item : list) sum += item.second;
        if (sum <= 1e-12) continue;
        SkinWeight& target = out->skin_weights[i];
        for (size_t k = 0; k < list.size(); ++k) {
            target.joints[k] = static_cast<unsigned int>(list[k].first);
            target.weights[k] = static_cast<float>(list[k].second / sum);
        }
    }
    out->geometry = built.asset;
    return true;
}

bool Extractor::buildSkeletal(const Element& geometry, int model_index, FbxSkeletalMeshData* out) {
    if (!out) return false;
    BuiltGeometry built;
    const ModelInfo* model = model_index >= 0 ? &models[model_index] : nullptr;
    if (!buildGeometry(geometry.id, model && model->element ? model->element->id : 0, true, &built)) return false;
    if (!buildSkinSkeleton(geometry, model_index, built, &out->mesh)) return false;
    out->name = model && model->element && !model->element->name.empty()
                    ? model->element->name
                    : (geometry.name.empty() ? std::string("SkeletalMesh") : geometry.name);
    return true;
}

int channelAxisFromProperty(const std::string& property) {
    if (property.empty()) return -1;
    char last = property.back();
    if (property.size() >= 2 && property[property.size() - 2] == '|') {
        last = property.back();
    } else if (property.size() > 1 && property.find('|') == std::string::npos) {
        return -1;
    }
    if (last >= 'a' && last <= 'z') last = static_cast<char>(last - 'a' + 'A');
    if (last == 'X') return 0;
    if (last == 'Y') return 1;
    if (last == 'Z') return 2;
    if (last == 'W') return 3;
    if (last == 'D') return 0;
    return -1;
}

bool Extractor::buildAnimationForSkeleton(const std::vector<int>& joint_models, int mesh_model_index,
                                          const std::string& animation_name) {
    if (joint_models.empty() || mesh_model_index < 0 || mesh_model_index >= static_cast<int>(models.size()))
        return true;
    std::set<int> relevant_models;
    for (int joint_model : joint_models) {
        int current = joint_model;
        while (current >= 0 && current != mesh_model_index) {
            relevant_models.insert(current);
            current = models[current].parent;
        }
    }
    std::map<int, int> joint_lookup;
    for (size_t i = 0; i < joint_models.size(); ++i) joint_lookup[joint_models[i]] = static_cast<int>(i);
    std::vector<int> joint_parents(joint_models.size(), -1);
    for (size_t i = 0; i < joint_models.size(); ++i) {
        auto found = joint_lookup.find(models[joint_models[i]].parent);
        if (found != joint_lookup.end()) joint_parents[i] = found->second;
    }
    SkeletalAnimationAsset asset;
    std::set<std::string> used_joint_names;
    for (size_t i = 0; i < joint_models.size(); ++i) {
        const ModelInfo& model = models[joint_models[i]];
        std::string name = model.element && !model.element->name.empty() ? model.element->name
                                                                         : ("Joint_" + std::to_string(i));
        if (!used_joint_names.insert(name).second) {
            const std::string base = name;
            int suffix = 2;
            std::string candidate = base + "_" + std::to_string(suffix++);
            while (!used_joint_names.insert(candidate).second) candidate = base + "_" + std::to_string(suffix++);
            name = candidate;
        }
        asset.joint_names.push_back(std::move(name));
    }
    std::set<std::string> used_clip_names;
    for (const Element& stack_element : elements) {
        if (stack_element.class_name != "AnimationStack") continue;
        StackAnim stack;
        stack.stack_id = stack_element.id;
        stack.name = stack_element.name.empty() ? std::string("Anim") : stack_element.name;
        const bool has_start = hasProperty(stack_element.props, stack_element.node, "LocalStart");
        const bool has_stop = hasProperty(stack_element.props, stack_element.node, "LocalStop");
        double range_start = propertyScalar(stack_element.props, stack_element.node, "LocalStart", 0.0) / kFbxTime;
        double range_stop = propertyScalar(stack_element.props, stack_element.node, "LocalStop", 0.0) / kFbxTime;
        if (has_start && has_stop && std::isfinite(range_start) && std::isfinite(range_stop) &&
            range_stop > range_start) {
            stack.start = range_start;
            stack.stop = range_stop;
            stack.has_range = true;
        }
        std::set<std::uint64_t> layers;
        for (const Connection& connection : connections) {
            std::uint64_t other = 0;
            if (connection.src == stack_element.id) other = connection.dst;
            else if (connection.dst == stack_element.id) other = connection.src;
            else continue;
            const Element* layer = element(other);
            if (layer && layer->class_name == "AnimationLayer") layers.insert(layer->id);
        }
        for (std::uint64_t layer_id : layers) {
            std::set<std::uint64_t> curve_nodes;
            for (const Connection& connection : connections) {
                std::uint64_t other = 0;
                if (connection.src == layer_id) other = connection.dst;
                else if (connection.dst == layer_id) other = connection.src;
                else continue;
                const Element* node = element(other);
                if (node && node->class_name == "AnimationCurveNode") curve_nodes.insert(node->id);
            }
            for (std::uint64_t curve_node_id : curve_nodes) {
                const Element* curve_node = element(curve_node_id);
                if (!curve_node) continue;
                int target_model = -1;
                std::string target_property;
                for (const Connection& connection : connections) {
                    std::uint64_t other = 0;
                    if (connection.src == curve_node_id) other = connection.dst;
                    else if (connection.dst == curve_node_id) other = connection.src;
                    else continue;
                    const Element* other_element = element(other);
                    if (!other_element || other_element->class_name != "Model") continue;
                    const int index = modelIndex(other);
                    if (index >= 0) {
                        target_model = index;
                        target_property = connection.prop;
                        break;
                    }
                }
                if (target_model < 0 || target_property.empty()) continue;
                if (target_property != "Lcl Translation" && target_property != "Lcl Rotation" &&
                    target_property != "Lcl Scaling" && target_property != "Lcl Quaternion") continue;
                CurveNodeAnim& target = stack.targets[target_model][target_property];
                target.property = target_property;
                for (const Connection& connection : connections) {
                    std::uint64_t other = 0;
                    if (connection.src == curve_node_id) other = connection.dst;
                    else if (connection.dst == curve_node_id) other = connection.src;
                    else continue;
                    const Element* curve_element = element(other);
                    if (!curve_element || curve_element->class_name != "AnimationCurve" || !curve_element->node) continue;
                    const int axis = channelAxisFromProperty(connection.prop);
                    if (axis < 0 || axis > 3) continue;
                    const std::vector<std::int64_t> ticks = integerArray(childNode(curve_element->node, "KeyTime"));
                    const std::vector<double> values = numericArray(childNode(curve_element->node, "KeyValueFloat"));
                    const size_t count = std::min(ticks.size(), values.size());
                    if (count == 0) continue;
                    std::vector<std::pair<double, double>> keys;
                    keys.reserve(count);
                    for (size_t i = 0; i < count; ++i) {
                        const double time = static_cast<double>(ticks[i]) / kFbxTime;
                        if (std::isfinite(time) && std::isfinite(values[i])) keys.emplace_back(time, values[i]);
                    }
                    if (keys.empty()) continue;
                    std::sort(keys.begin(), keys.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                    CurveData data;
                    for (const auto& key : keys) {
                        if (!data.times.empty() && std::fabs(key.first - data.times.back()) < 1e-7) {
                            data.values.back() = key.second;
                        } else {
                            data.times.push_back(key.first);
                            data.values.push_back(key.second);
                        }
                    }
                    target.curves[axis] = std::move(data);
                    target.present[axis] = true;
                }
            }
        }
        bool any_relevant = false;
        double key_min = std::numeric_limits<double>::infinity();
        double key_max = -std::numeric_limits<double>::infinity();
        for (const auto& model_targets : stack.targets) {
            if (relevant_models.find(model_targets.first) == relevant_models.end()) continue;
            for (const auto& property_target : model_targets.second) {
                for (int axis = 0; axis < 4; ++axis) {
                    const CurveData& curve = property_target.second.curves[axis];
                    if (!property_target.second.present[axis] || curve.times.empty()) continue;
                    any_relevant = true;
                    key_min = std::min(key_min, curve.times.front());
                    key_max = std::max(key_max, curve.times.back());
                }
            }
        }
        if (!any_relevant) continue;
        if (!stack.has_range) {
            if (!(key_max > key_min)) continue;
            stack.start = key_min;
            stack.stop = key_max;
        }
        if (!(stack.stop > stack.start + 1e-6)) continue;
        std::vector<double> times;
        times.push_back(stack.start);
        times.push_back(stack.stop);
        for (const auto& model_targets : stack.targets) {
            if (relevant_models.find(model_targets.first) == relevant_models.end()) continue;
            for (const auto& property_target : model_targets.second) {
                for (int axis = 0; axis < 4; ++axis) {
                    const CurveData& curve = property_target.second.curves[axis];
                    if (!property_target.second.present[axis]) continue;
                    for (double time : curve.times) {
                        if (time > stack.start + 1e-7 && time < stack.stop - 1e-7) times.push_back(time);
                    }
                }
            }
        }
        std::sort(times.begin(), times.end());
        std::vector<double> unique_times;
        unique_times.reserve(times.size());
        for (double time : times) {
            if (unique_times.empty() || time - unique_times.back() > 1e-6) unique_times.push_back(time);
        }
        if (unique_times.size() > kMaxTimes) {
            const double duration = stack.stop - stack.start;
            const size_t count = std::min<size_t>(
                kMaxTimes, std::max<size_t>(2, static_cast<size_t>(std::ceil(duration * 60.0)) + 1));
            unique_times.clear();
            unique_times.reserve(count);
            for (size_t i = 0; i < count; ++i) {
                unique_times.push_back(stack.start + duration * static_cast<double>(i) /
                                                           static_cast<double>(count > 1 ? count - 1 : 1));
            }
        }
        if (unique_times.size() * joint_models.size() > 20000000ull) continue;
        SkeletalAnimationClip clip;
        clip.name = stack.name;
        if (!used_clip_names.insert(clip.name).second) {
            const std::string base = clip.name;
            int suffix = 2;
            std::string candidate = base + " (" + std::to_string(suffix++) + ")";
            while (!used_clip_names.insert(candidate).second) candidate = base + " (" + std::to_string(suffix++) + ")";
            clip.name = candidate;
        }
        clip.duration = static_cast<float>(stack.stop - stack.start);
        clip.times.reserve(unique_times.size());
        for (double time : unique_times) clip.times.push_back(static_cast<float>(time - stack.start));
        clip.poses.reserve(unique_times.size() * joint_models.size());
        const Mat4 identity;
        std::vector<Mat4> worlds(models.size());
        std::vector<OverrideValues> overrides(models.size());
        for (double time : unique_times) {
            std::fill(overrides.begin(), overrides.end(), OverrideValues());
            for (const auto& model_targets : stack.targets) {
                const int model_index = model_targets.first;
                OverrideValues& override_values = overrides[model_index];
                const ModelInfo& model_info = models[model_index];
                for (const auto& property_target : model_targets.second) {
                    const std::string& property = property_target.first;
                    const CurveNodeAnim& anim = property_target.second;
                    if (property == "Lcl Translation" || property == "Lcl Scaling") {
                        const Vec3 base = propertyVec3(
                            model_info.props, model_info.element->node,
                            property == "Lcl Translation" ? "Lcl Translation" : "Lcl Scaling",
                            property == "Lcl Translation" ? Vec3(0.0f) : Vec3(1.0f));
                        float components[3] = {base.x, base.y, base.z};
                        for (int axis = 0; axis < 3; ++axis) {
                            if (anim.present[axis]) components[axis] = static_cast<float>(anim.curves[axis].eval(time));
                        }
                        const Vec3 value(components[0], components[1], components[2]);
                        if (property == "Lcl Translation") {
                            override_values.has_translation = true;
                            override_values.translation = value;
                        } else {
                            override_values.has_scale = true;
                            override_values.scale = value;
                        }
                    } else if (property == "Lcl Rotation" || property == "Lcl Quaternion") {
                        const Vec3 base = propertyVec3(model_info.props, model_info.element->node, "Lcl Rotation",
                                                       Vec3(0.0f));
                        const int order =
                            static_cast<int>(propertyScalar(model_info.props, model_info.element->node,
                                                            "RotationOrder", 0.0));
                        const bool quaternion_mode = property == "Lcl Quaternion" || anim.present[3];
                        override_values.has_rotation = true;
                        override_values.rotation_quaternion = quaternion_mode;
                        if (quaternion_mode) {
                            const Quat base_quat = quatFromMatrix(rotationFromOrder(order, base));
                            double components[4] = {base_quat.x, base_quat.y, base_quat.z, base_quat.w};
                            for (int axis = 0; axis < 4; ++axis) {
                                if (anim.present[axis]) components[axis] = anim.curves[axis].eval(time);
                            }
                            override_values.rotation = normalizeQuat(Quat(
                                static_cast<float>(components[3]), static_cast<float>(components[0]),
                                static_cast<float>(components[1]), static_cast<float>(components[2])));
                            override_values.rotation_euler = base;
                        } else {
                            float components[3] = {base.x, base.y, base.z};
                            for (int axis = 0; axis < 3; ++axis) {
                                if (anim.present[axis]) components[axis] = static_cast<float>(anim.curves[axis].eval(time));
                            }
                            override_values.rotation_euler = Vec3(components[0], components[1], components[2]);
                        }
                    }
                }
            }
            for (int index : model_order) {
                const ModelInfo& model = models[index];
                const Mat4 local =
                    localMatrixFromProperties(model.props, model.element->node, &overrides[index]);
                worlds[index] = model.parent >= 0 ? worlds[model.parent] * local : local;
            }
            Mat4 inverse_mesh_world;
            if (!invertMatrix(worlds[mesh_model_index], &inverse_mesh_world)) continue;
            for (size_t j = 0; j < joint_models.size(); ++j) {
                const Mat4 joint_world = inverse_mesh_world * worlds[joint_models[j]];
                Mat4 local = joint_world;
                if (joint_parents[j] >= 0) {
                    const Mat4 parent_world =
                        inverse_mesh_world * worlds[joint_models[static_cast<size_t>(joint_parents[j])]];
                    Mat4 inverse_parent;
                    if (!invertMatrix(parent_world, &inverse_parent)) continue;
                    local = inverse_parent * joint_world;
                }
                BoneTransform trs;
                if (!decomposeTRS(local, &trs)) trs = BoneTransform();
                clip.poses.push_back(trs);
            }
        }
        if (clip.poses.size() == unique_times.size() * joint_models.size()) asset.clips.push_back(std::move(clip));
    }
    if (asset.clips.empty()) return true;
    FbxAnimationData animation;
    animation.name = animation_name;
    animation.animation = std::move(asset);
    result->animations.push_back(std::move(animation));
    return true;
}

bool Extractor::extract() {
    if (!parseScene()) return false;
    struct SkeletonGroup {
        std::vector<int> joints;
        int mesh_model = -1;
        std::string name;
    };
    std::vector<SkeletonGroup> groups;
    for (const Element& geometry : elements) {
        if (geometry.class_name != "Geometry" || geometry.type != "Mesh") continue;
        const std::uint64_t model_id = geometryModelId(geometry.id);
        const int model_index = modelIndex(model_id);
        const ModelInfo* model = model_index >= 0 ? &models[model_index] : nullptr;
        const std::vector<const Element*> clusters = geometryClusters(geometry.id);
        bool built_skeletal = false;
        if (model && !clusters.empty()) {
            BuiltGeometry built;
            if (!buildGeometry(geometry.id, model_id, true, &built)) return false;
            SkeletalMeshData mesh;
            std::vector<int> joint_models;
            if (buildSkinSkeleton(geometry, model_index, built, &mesh, &joint_models)) {
                FbxSkeletalMeshData item;
                item.name = !model->element->name.empty() ? model->element->name : geometry.name;
                if (!geometry.name.empty() && geometry.name != item.name) item.name += "_" + geometry.name;
                if (item.name.empty()) item.name = "SkeletalMesh";
                item.mesh = std::move(mesh);
                result->skeletal_meshes.push_back(std::move(item));
                bool known = false;
                for (const SkeletonGroup& group : groups) {
                    if (group.joints == joint_models) {
                        known = true;
                        break;
                    }
                }
                if (!known) {
                    SkeletonGroup group;
                    group.joints = joint_models;
                    group.mesh_model = model_index;
                    group.name = !model->element->name.empty() ? model->element->name : geometry.name;
                    groups.push_back(std::move(group));
                }
                built_skeletal = true;
            } else {
                warn("skin ignored for geometry " + geometry.name + ": " + (error ? *error : std::string()));
                if (error) error->clear();
            }
        }
        if (built_skeletal) continue;
        BuiltGeometry built;
        if (!buildGeometry(geometry.id, model_id, false, &built)) return false;
        if (model) built.asset.mesh = built.asset.mesh.transformed(model->rest_world);
        FbxStaticMeshData item;
        item.name = model && model->element && !model->element->name.empty() ? model->element->name : geometry.name;
        if (!geometry.name.empty() && geometry.name != item.name) item.name += "_" + geometry.name;
        if (item.name.empty()) item.name = "Mesh";
        item.mesh = std::move(built.asset);
        result->static_meshes.push_back(std::move(item));
    }
    for (const SkeletonGroup& group : groups) {
        const std::string animation_name = group.name.empty() ? std::string("Animation") : group.name + "_Anim";
        if (!buildAnimationForSkeleton(group.joints, group.mesh_model, animation_name)) return false;
    }
    if (result->static_meshes.empty() && result->skeletal_meshes.empty()) {
        setError(error, "FBX file contains no supported mesh resources");
        return false;
    }
    return true;
}

}  // namespace detail_fbx

bool readFbx(const std::string& path, FbxImportResult* out, std::string* error) {
    if (error) error->clear();
    if (!out) {
        if (error) *error = "invalid FBX output";
        return false;
    }
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path file_path = fs::u8path(path);
    if (!fs::is_regular_file(file_path, ec)) {
        if (error) *error = "FBX file not found: " + path;
        return false;
    }
    const auto size = fs::file_size(file_path, ec);
    if (ec || size == 0 || size > detail_fbx::kMaxFileBytes) {
        if (error) *error = "FBX file is empty or exceeds size limit";
        return false;
    }
    std::ifstream input(file_path, std::ios::binary);
    if (!input) {
        if (error) *error = "cannot open FBX file: " + path;
        return false;
    }
    std::vector<unsigned char> bytes(static_cast<size_t>(size));
    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!input) {
        if (error) *error = "failed to read FBX file: " + path;
        return false;
    }
    detail_fbx::Node document;
    static const char kMagic[] = "Kaydara FBX Binary  \x00\x1a\x00";
    if (bytes.size() >= 23 && std::memcmp(bytes.data(), kMagic, 23) == 0) {
        std::uint32_t version = 0;
        if (!detail_fbx::parseBinary(bytes, &document, &version, error)) return false;
    } else {
        const size_t offset = bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF ? 3 : 0;
        std::string text(reinterpret_cast<const char*>(bytes.data() + offset), bytes.size() - offset);
        if (!detail_fbx::parseAscii(text, &document, error)) return false;
    }
    FbxImportResult result;
    detail_fbx::Extractor extractor;
    extractor.document = &document;
    extractor.source_dir = file_path.parent_path();
    extractor.result = &result;
    extractor.error = error;
    if (!extractor.extract()) return false;
    *out = std::move(result);
    return true;
}
}  // namespace core
}  // namespace cec
