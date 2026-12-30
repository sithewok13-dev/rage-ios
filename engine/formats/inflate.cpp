#include "inflate.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace rage {
namespace {

constexpr int kMaxBits = 15;
constexpr int kFastBits = 10;

struct BitReader {
    const uint8_t* p;
    const uint8_t* end;
    uint64_t bits = 0;
    int count = 0;
    // For a stream: where more comes from, and the place for it.
    const std::function<size_t(uint8_t*, size_t)>* source = nullptr;
    std::vector<uint8_t> piece{};

    bool more() {
        if (!source) return false;
        const size_t n = (*source)(piece.data(), piece.size());
        p = piece.data(), end = p + std::min(n, piece.size());
        return p < end;
    }

    // Guarantees at least 48 valid bits unless the input is exhausted.
    void refill() {
        while (count <= 56 && (p < end || more())) {
            bits |= uint64_t(*p++) << count;
            count += 8;
        }
    }
    bool take(int n, uint32_t& value) {
        if (count < n) {
            refill();
            if (count < n) return false;
        }
        value = uint32_t(bits & ((uint64_t(1) << n) - 1));
        bits >>= n;
        count -= n;
        return true;
    }
};

struct Huffman {
    // Short codes: (symbol << 4) | length. 0 means the code is longer than kFastBits or unused.
    uint16_t fast[1 << kFastBits];
    uint16_t lengthCount[kMaxBits + 1];
    uint16_t symbols[288];

    bool build(const uint8_t* lengths, int n) {
        std::memset(fast, 0, sizeof fast);
        std::memset(lengthCount, 0, sizeof lengthCount);
        for (int i = 0; i < n; ++i) ++lengthCount[lengths[i]];
        lengthCount[0] = 0;

        int left = 1;
        for (int len = 1; len <= kMaxBits; ++len) {
            left = left * 2 - lengthCount[len];
            if (left < 0) return false;  // over-subscribed
        }

        uint16_t offset[kMaxBits + 2] = {};
        uint32_t nextCode[kMaxBits + 2] = {};
        for (int len = 1; len <= kMaxBits; ++len) {
            offset[len + 1] = uint16_t(offset[len] + lengthCount[len]);
            nextCode[len + 1] = (nextCode[len] + lengthCount[len]) << 1;
        }
        for (int symbol = 0; symbol < n; ++symbol) {
            const int len = lengths[symbol];
            if (!len) continue;
            symbols[offset[len]++] = uint16_t(symbol);
            const uint32_t code = nextCode[len]++;
            if (len > kFastBits) continue;
            uint32_t reversed = 0;
            for (int b = 0; b < len; ++b) reversed |= ((code >> b) & 1u) << (len - 1 - b);
            for (uint32_t i = reversed; i < (1u << kFastBits); i += 1u << len)
                fast[i] = uint16_t((symbol << 4) | len);
        }
        return true;
    }

    // Returns the symbol, -1 for truncated input, -2 for a code that is not in the table.
    int decode(BitReader& in) const {
        if (in.count < kMaxBits) in.refill();
        const uint16_t entry = fast[in.bits & ((1u << kFastBits) - 1)];
        if (entry) {
            const int len = entry & 15;
            if (len > in.count) return -1;
            in.bits >>= len;
            in.count -= len;
            return entry >> 4;
        }
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= kMaxBits; ++len) {
            if (len > in.count) return -1;
            code |= int((in.bits >> (len - 1)) & 1);
            const int count = lengthCount[len];
            if (code - first < count) {
                in.bits >>= len;
                in.count -= len;
                return symbols[index + code - first];
            }
            index += count;
            first = (first + count) << 1;
            code <<= 1;
        }
        return -2;
    }
};

const uint16_t kLengthBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                  31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const uint8_t kLengthExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                  2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const uint16_t kDistBase[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,
                                33,  49,  65,  97,  129, 193,  257,  385,  513,  769,
                                1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

InflateResult readTables(BitReader& in, Huffman& literals, Huffman& distances) {
    static const uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    uint32_t hlit, hdist, hclen;
    if (!in.take(5, hlit) || !in.take(5, hdist) || !in.take(4, hclen)) return InflateResult::TruncatedInput;
    hlit += 257;
    hdist += 1;
    hclen += 4;
    if (hlit > 286 || hdist > 30) return InflateResult::BadData;

    uint8_t codeLengths[19] = {};
    for (uint32_t i = 0; i < hclen; ++i) {
        uint32_t v;
        if (!in.take(3, v)) return InflateResult::TruncatedInput;
        codeLengths[kOrder[i]] = uint8_t(v);
    }
    // The literal table is rebuilt below, so it can hold the code-length code for now.
    if (!literals.build(codeLengths, 19)) return InflateResult::BadData;

    uint8_t lengths[286 + 30] = {};
    const uint32_t total = hlit + hdist;
    for (uint32_t i = 0; i < total;) {
        const int symbol = literals.decode(in);
        if (symbol < 0) return symbol == -1 ? InflateResult::TruncatedInput : InflateResult::BadData;
        if (symbol < 16) {
            lengths[i++] = uint8_t(symbol);
            continue;
        }
        uint32_t repeat = 0;
        uint8_t value = 0;
        bool ok;
        if (symbol == 16) {
            if (i == 0) return InflateResult::BadData;
            value = lengths[i - 1];
            ok = in.take(2, repeat);
            repeat += 3;
        } else if (symbol == 17) {
            ok = in.take(3, repeat);
            repeat += 3;
        } else {
            ok = in.take(7, repeat);
            repeat += 11;
        }
        if (!ok) return InflateResult::TruncatedInput;
        if (repeat > total - i) return InflateResult::BadData;
        while (repeat--) lengths[i++] = value;
    }
    if (!literals.build(lengths, int(hlit)) || !distances.build(lengths + hlit, int(hdist)))
        return InflateResult::BadData;
    return InflateResult::Ok;
}

void fixedTables(Huffman& literals, Huffman& distances) {
    uint8_t lengths[288];
    for (int i = 0; i < 288; ++i) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
    literals.build(lengths, 288);
    std::memset(lengths, 5, 30);
    distances.build(lengths, 30);
}

// The same as the careful loop in inflateRaw as long as input and output are far from their ends and nothing is unusual;
// at whatever is, it stops in front of it. Most of the time is spent here.
size_t quick(BitReader& in, const Huffman& literals, const Huffman& distances, uint8_t* const out, size_t pos, size_t outSize) {
    constexpr size_t kIn = 16, kOut = 3 + 258 + 16;  // read and written ahead: three letters, the longest reference, and what its copying writes too much
    constexpr uint32_t kFast = (1u << kFastBits) - 1;
    if (outSize < kOut || in.end - in.p < std::ptrdiff_t(kIn)) return pos;
    const uint8_t* p = in.p;
    const uint8_t* const lastIn = in.end - kIn;
    uint8_t *to = out + pos, *const lastOut = out + (outSize - kOut);
    uint64_t bits = in.bits;
    int count = in.count;
    if (count > 56) return pos;
    while (p <= lastIn && to <= lastOut) {
        // At least 56 bits from here on. Those above `count` are the same ones that come again with the next bytes.
        uint64_t next;
        std::memcpy(&next, p, 8);
        bits |= next << count;
        p += (63 - count) >> 3;
        count |= 56;
        uint16_t entry = literals.fast[bits & kFast];
        // Three short ones, and there is still enough for a whole reference: 30 + 10 + 5.
        for (int i = 0; i < 3 && entry && entry < 256 << 4; ++i) {
            *to++ = uint8_t(entry >> 4);
            bits >>= entry & 15, count -= entry & 15;
            entry = literals.fast[bits & kFast];
        }
        if (!entry) break;
        if (entry < 256 << 4) continue;
        const uint32_t symbol = uint32_t(entry >> 4) - 257;
        if (symbol > 28) break;  // the end of the block, or bad data
        // From here on nothing is used up before all of it is known to be good.
        uint64_t b = bits >> (entry & 15);
        int used = entry & 15;
        const size_t length = kLengthBase[symbol] + size_t(b & ((1u << kLengthExtra[symbol]) - 1));
        b >>= kLengthExtra[symbol], used += kLengthExtra[symbol];
        if (count - used < kFastBits + 13) {
            // Too few for a distance: once more from the top with what is there.
            if (count <= 48) continue;
            break;
        }
        const uint16_t far = distances.fast[b & kFast];
        if (!far || far >> 4 > 29) break;
        b >>= far & 15, used += (far & 15) + kDistExtra[far >> 4];
        const size_t distance = kDistBase[far >> 4] + size_t(b & ((1u << kDistExtra[far >> 4]) - 1));
        if (distance > size_t(to - out)) break;
        bits >>= used, count -= used;
        const uint8_t* from = to - distance;
        uint8_t* const end = to + length;
        if (distance >= 16) {
            do std::memcpy(to, from, 16), to += 16, from += 16;
            while (to < end);
        } else if (distance == 1) {
            std::memset(to, *from, length);
        } else {
            do *to++ = *from++;
            while (to < end);
        }
        to = end;
    }
    // Whole bytes that were not used go back, and nothing is left above `count`.
    in.p = p, in.count = count, in.bits = count < 64 ? bits & ((uint64_t(1) << count) - 1) : bits;
    return size_t(to - out);
}

}  // namespace

const char* inflateResultName(InflateResult result) {
    switch (result) {
        case InflateResult::Ok: return "ok";
        case InflateResult::TruncatedInput: return "truncated deflate data";
        case InflateResult::BadData: return "corrupt deflate data";
        case InflateResult::TooMuchOutput: return "deflate data longer than declared";
        case InflateResult::TooLittleOutput: return "deflate data shorter than declared";
        case InflateResult::Stopped: return "stopped";
    }
    return "unknown";
}

InflateResult inflateRaw(const uint8_t* input, size_t inSize, uint8_t* out, size_t outSize) {
    BitReader in{input, input + inSize};
    size_t pos = 0;
    Huffman literals, distances;

    while (pos < outSize) {
        uint32_t last, type;
        if (!in.take(1, last) || !in.take(2, type)) return InflateResult::TruncatedInput;

        if (type == 0) {
            uint32_t skipped, len, inverted;
            in.take(in.count & 7, skipped);
            if (!in.take(16, len) || !in.take(16, inverted)) return InflateResult::TruncatedInput;
            if ((len ^ inverted) != 0xffffu) return InflateResult::BadData;
            if (len > outSize - pos) return InflateResult::TooMuchOutput;
            while (len && in.count >= 8) {
                out[pos++] = uint8_t(in.bits);
                in.bits >>= 8;
                in.count -= 8;
                --len;
            }
            if (len) {
                in.bits = 0;
                in.count = 0;
                if (size_t(in.end - in.p) < len) return InflateResult::TruncatedInput;
                std::memcpy(out + pos, in.p, len);
                in.p += len;
                pos += len;
            }
        } else if (type == 3) {
            return InflateResult::BadData;
        } else {
            if (type == 1) {
                fixedTables(literals, distances);
            } else {
                const InflateResult r = readTables(in, literals, distances);
                if (r != InflateResult::Ok) return r;
            }
            for (;;) {
                pos = quick(in, literals, distances, out, pos, outSize);
                const int symbol = literals.decode(in);
                if (symbol < 0) return symbol == -1 ? InflateResult::TruncatedInput : InflateResult::BadData;
                if (symbol < 256) {
                    if (pos == outSize) return InflateResult::TooMuchOutput;
                    out[pos++] = uint8_t(symbol);
                    continue;
                }
                if (symbol == 256) break;
                if (symbol > 285) return InflateResult::BadData;
                uint32_t extra;
                if (!in.take(kLengthExtra[symbol - 257], extra)) return InflateResult::TruncatedInput;
                const size_t len = kLengthBase[symbol - 257] + extra;
                const int distSymbol = distances.decode(in);
                if (distSymbol < 0) return distSymbol == -1 ? InflateResult::TruncatedInput : InflateResult::BadData;
                if (distSymbol > 29) return InflateResult::BadData;
                if (!in.take(kDistExtra[distSymbol], extra)) return InflateResult::TruncatedInput;
                const size_t dist = kDistBase[distSymbol] + extra;
                if (dist > pos) return InflateResult::BadData;
                if (len > outSize - pos) return InflateResult::TooMuchOutput;
                uint8_t* dst = out + pos;
                const uint8_t* src = dst - dist;
                if (dist >= len) {
                    std::memcpy(dst, src, len);
                } else {
                    for (size_t i = 0; i < len; ++i) dst[i] = src[i];
                }
                pos += len;
            }
        }
        if (last && pos < outSize) return InflateResult::TooLittleOutput;
    }
    return InflateResult::Ok;
}

InflateResult inflateStream(const std::function<size_t(uint8_t*, size_t)>& read, uint64_t outSize, const std::function<bool(const uint8_t*, size_t)>& write) {
    constexpr size_t kWindow = 32768, kLongest = 258;
    BitReader in{nullptr, nullptr};
    in.source = &read;
    in.piece.resize(1 << 18);
    // What was written last stays in front of what comes next: it is referred to.
    std::vector<uint8_t> out(kWindow + (1 << 20));
    size_t pos = 0, sent = 0;
    uint64_t total = 0;
    Huffman literals, distances;
    const auto flush = [&] {
        if (pos > sent && !write(out.data() + sent, pos - sent)) return false;
        const size_t kept = std::min(pos, kWindow);
        std::memmove(out.data(), out.data() + pos - kept, kept);
        pos = sent = kept;
        return true;
    };
    for (uint32_t last = 0; !last;) {
        uint32_t type;
        if (!in.take(1, last) || !in.take(2, type)) return InflateResult::TruncatedInput;
        if (type == 0) {
            uint32_t skipped, len, inverted, byte;
            in.take(in.count & 7, skipped);
            if (!in.take(16, len) || !in.take(16, inverted)) return InflateResult::TruncatedInput;
            if ((len ^ inverted) != 0xffffu) return InflateResult::BadData;
            if (len > outSize - total) return InflateResult::TooMuchOutput;
            total += len;
            while (len) {
                if (pos == out.size() && !flush()) return InflateResult::Stopped;
                if (in.count >= 8 || in.p == in.end) {
                    if (!in.take(8, byte)) return InflateResult::TruncatedInput;
                    out[pos++] = uint8_t(byte), --len;
                    continue;
                }
                const size_t n = std::min({size_t(len), size_t(in.end - in.p), out.size() - pos});
                in.bits = 0;  // all of it was used
                std::memcpy(out.data() + pos, in.p, n);
                in.p += n, pos += n, len -= uint32_t(n);
            }
            continue;
        }
        if (type == 3) return InflateResult::BadData;
        if (type == 1) fixedTables(literals, distances);
        else if (const InflateResult r = readTables(in, literals, distances); r != InflateResult::Ok) return r;
        for (;;) {
            if (out.size() - pos < kLongest && !flush()) return InflateResult::Stopped;
            const int symbol = literals.decode(in);
            if (symbol < 0) return symbol == -1 ? InflateResult::TruncatedInput : InflateResult::BadData;
            if (symbol < 256) {
                if (total == outSize) return InflateResult::TooMuchOutput;
                out[pos++] = uint8_t(symbol), ++total;
                continue;
            }
            if (symbol == 256) break;
            if (symbol > 285) return InflateResult::BadData;
            uint32_t extra;
            if (!in.take(kLengthExtra[symbol - 257], extra)) return InflateResult::TruncatedInput;
            const size_t len = kLengthBase[symbol - 257] + extra;
            const int distSymbol = distances.decode(in);
            if (distSymbol < 0) return distSymbol == -1 ? InflateResult::TruncatedInput : InflateResult::BadData;
            if (distSymbol > 29) return InflateResult::BadData;
            if (!in.take(kDistExtra[distSymbol], extra)) return InflateResult::TruncatedInput;
            const size_t dist = kDistBase[distSymbol] + extra;
            if (dist > pos) return InflateResult::BadData;
            if (len > outSize - total) return InflateResult::TooMuchOutput;
            uint8_t* const to = out.data() + pos;
            for (size_t i = 0; i < len; ++i) to[i] = to[std::ptrdiff_t(i) - std::ptrdiff_t(dist)];
            pos += len, total += len;
        }
    }
    if (total < outSize) return InflateResult::TooLittleOutput;
    return flush() ? InflateResult::Ok : InflateResult::Stopped;
}

}  // namespace rage
