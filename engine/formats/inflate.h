// Raw DEFLATE (RFC 1951) decoder. Resource archives store payloads as raw deflate data that is
// usually sync-flushed instead of carrying a final block, so the caller must know the output size:
// decoding succeeds at the first end of a block where exactly outSize bytes have been produced.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>

namespace rage {

enum class InflateResult {
    Ok,
    TruncatedInput,  // ran out of input before outSize bytes
    BadData,         // invalid block type, code table, symbol or distance
    TooMuchOutput,   // the stream holds more than outSize bytes
    TooLittleOutput, // the final block ended before outSize bytes
    Stopped          // by whoever takes the output
};

const char* inflateResultName(InflateResult result);

// Never reads outside [in, in + inSize) or writes outside [out, out + outSize).
InflateResult inflateRaw(const uint8_t* in, size_t inSize, uint8_t* out, size_t outSize);

// The same for what does not fit into memory. `read` fills up to that many bytes and returns how many, 0 at the end;
// `write` takes the next ones, and stops it by false. The stream has to have its final block, and exactly outSize bytes.
InflateResult inflateStream(const std::function<size_t(uint8_t*, size_t)>& read, uint64_t outSize, const std::function<bool(const uint8_t*, size_t)>& write);

}  // namespace rage
