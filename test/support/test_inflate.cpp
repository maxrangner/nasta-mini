#include "test_inflate.h"

#include <string.h>

namespace {

struct NeedMore {};
struct Bad {};

struct Bits {
    const uint8_t* data;
    size_t length;
    size_t position = 0;
    uint32_t buffer = 0;
    int count = 0;

    uint32_t take(int bits) {
        while (count < bits) {
            if (position >= length) {
                throw NeedMore {};
            }
            buffer |= static_cast<uint32_t>(data[position++]) << count;
            count += 8;
        }
        uint32_t value = buffer & ((1u << bits) - 1);
        buffer >>= bits;
        count -= bits;
        return value;
    }

    uint8_t wholeByte() {
        if (position >= length) {
            throw NeedMore {};
        }
        return data[position++];
    }
};

// A canonical Huffman code: how many codes of each length, and the symbols
// in code order.
struct Huffman {
    uint16_t count[16];
    uint16_t symbol[288];
};

void build(Huffman* huffman, const uint8_t* lengths, int symbols) {
    memset(huffman->count, 0, sizeof(huffman->count));
    for (int i = 0; i < symbols; i++) {
        huffman->count[lengths[i]]++;
    }
    huffman->count[0] = 0;

    int left = 1;
    for (int length = 1; length < 16; length++) {
        left = left * 2 - huffman->count[length];
        if (left < 0) {
            throw Bad {};
        }
    }

    uint16_t offset[16] = {};
    for (int length = 1; length < 15; length++) {
        offset[length + 1] = offset[length] + huffman->count[length];
    }
    for (int i = 0; i < symbols; i++) {
        if (lengths[i] != 0) {
            huffman->symbol[offset[lengths[i]]++] = static_cast<uint16_t>(i);
        }
    }
}

int decode(Bits& bits, const Huffman& huffman) {
    int code = 0;
    int first = 0;
    int index = 0;
    for (int length = 1; length < 16; length++) {
        code |= static_cast<int>(bits.take(1));
        int count = huffman.count[length];
        if (code - count < first) {
            return huffman.symbol[index + (code - first)];
        }
        index += count;
        first = (first + count) * 2;
        code *= 2;
    }
    throw Bad {};
}

void packedBlock(Bits& bits, const Huffman& literals, const Huffman& distances, std::vector<uint8_t>* out) {
    static const uint16_t kLengthBase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                              35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const uint8_t kLengthExtra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
                                              3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    static const uint16_t kDistanceBase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
                                                257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
                                                8193, 12289, 16385, 24577 };
    static const uint8_t kDistanceExtra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
                                                7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

    while (true) {
        int symbol = decode(bits, literals);
        if (symbol < 256) {
            out->push_back(static_cast<uint8_t>(symbol));
            continue;
        }
        if (symbol == 256) {
            return;
        }
        symbol -= 257;
        if (symbol >= 29) {
            throw Bad {};
        }
        size_t length = kLengthBase[symbol] + bits.take(kLengthExtra[symbol]);

        int distance_symbol = decode(bits, distances);
        if (distance_symbol >= 30) {
            throw Bad {};
        }
        size_t distance = kDistanceBase[distance_symbol] + bits.take(kDistanceExtra[distance_symbol]);
        if (distance > out->size()) {
            throw Bad {};
        }
        for (size_t i = 0; i < length; i++) {
            out->push_back((*out)[out->size() - distance]);
        }
    }
}

void storedBlock(Bits& bits, std::vector<uint8_t>* out) {
    // The rest of the current byte is padding.
    bits.buffer = 0;
    bits.count = 0;
    uint32_t length = bits.wholeByte();
    length |= static_cast<uint32_t>(bits.wholeByte()) << 8;
    uint32_t inverse = bits.wholeByte();
    inverse |= static_cast<uint32_t>(bits.wholeByte()) << 8;
    if (length != (~inverse & 0xFFFF)) {
        throw Bad {};
    }
    for (uint32_t i = 0; i < length; i++) {
        out->push_back(bits.wholeByte());
    }
}

void fixedBlock(Bits& bits, std::vector<uint8_t>* out) {
    uint8_t lengths[288];
    for (int i = 0; i < 288; i++) {
        lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
    }
    Huffman literals;
    build(&literals, lengths, 288);
    memset(lengths, 5, 30);
    Huffman distances;
    build(&distances, lengths, 30);
    packedBlock(bits, literals, distances, out);
}

void dynamicBlock(Bits& bits, std::vector<uint8_t>* out) {
    static const uint8_t kOrder[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };

    int literal_count = static_cast<int>(bits.take(5)) + 257;
    int distance_count = static_cast<int>(bits.take(5)) + 1;
    int code_count = static_cast<int>(bits.take(4)) + 4;
    if (literal_count > 286 || distance_count > 30) {
        throw Bad {};
    }

    uint8_t lengths[320] = {};
    for (int i = 0; i < code_count; i++) {
        lengths[kOrder[i]] = static_cast<uint8_t>(bits.take(3));
    }
    Huffman code_lengths;
    build(&code_lengths, lengths, 19);

    memset(lengths, 0, sizeof(lengths));
    int index = 0;
    while (index < literal_count + distance_count) {
        int symbol = decode(bits, code_lengths);
        if (symbol < 16) {
            lengths[index++] = static_cast<uint8_t>(symbol);
            continue;
        }
        uint8_t value = 0;
        int repeat = 0;
        if (symbol == 16) {
            if (index == 0) {
                throw Bad {};
            }
            value = lengths[index - 1];
            repeat = 3 + static_cast<int>(bits.take(2));
        } else if (symbol == 17) {
            repeat = 3 + static_cast<int>(bits.take(3));
        } else {
            repeat = 11 + static_cast<int>(bits.take(7));
        }
        if (index + repeat > literal_count + distance_count) {
            throw Bad {};
        }
        while (repeat-- > 0) {
            lengths[index++] = value;
        }
    }
    if (lengths[256] == 0) {
        throw Bad {};
    }

    Huffman literals;
    build(&literals, lengths, literal_count);
    Huffman distances;
    build(&distances, lengths + literal_count, distance_count);
    packedBlock(bits, literals, distances, out);
}

}  // namespace

InflateResult testInflate(const uint8_t* data, size_t length, std::vector<uint8_t>* out) {
    Bits bits { data, length };
    std::vector<uint8_t> unpacked;
    try {
        bool last = false;
        while (!last) {
            last = bits.take(1) == 1;
            switch (bits.take(2)) {
                case 0:
                    storedBlock(bits, &unpacked);
                    break;
                case 1:
                    fixedBlock(bits, &unpacked);
                    break;
                case 2:
                    dynamicBlock(bits, &unpacked);
                    break;
                default:
                    throw Bad {};
            }
        }
    } catch (const NeedMore&) {
        return InflateResult::NEED_MORE;
    } catch (const Bad&) {
        return InflateResult::BAD;
    }
    *out = unpacked;
    return InflateResult::DONE;
}
