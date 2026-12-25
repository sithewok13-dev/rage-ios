// Raw DEFLATE (RFC 1951) decoder. Resource archives store payloads as raw deflate data that is
// usually sync-flushed instead of carrying a final block, so the caller must know the output size:
// decoding succeeds at the first end of a block where exactly outSize bytes have been produced.
#pragma once
#include <cstddef>
#include <cstdint>

namespace rage {

enum class InflateResult {
    Ok,
    TruncatedInput,  // ran out of input before outSize bytes
    BadData,         // invalid block type, code table, symbol or distance
    TooMuchOutput,   // the stream holds more than outSize bytes
    TooLittleOutput  // the final block ended before outSize bytes
};

const char* inflateResultName(InflateResult result);

// Never reads outside [in, in + inSize) or writes outside [out, out + outSize).
InflateResult inflateRaw(const uint8_t* in, size_t inSize, uint8_t* out, size_t outSize);

}  // namespace rage
