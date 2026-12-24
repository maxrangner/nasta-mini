#pragma once

#include <stddef.h>
#include <stdint.h>
#include <vector>

// A plain deflate unpacker (RFC 1951) for the host tests, so the gzip code
// can be run on SL's real compressed replies. The device doesn't use this:
// it unpacks with the code in its ROM.
enum class InflateResult { DONE, NEED_MORE, BAD };

// Unpacks a whole deflate stream. NEED_MORE: the data ends before the stream
// does. Bytes after the end of the stream are ignored.
InflateResult testInflate(const uint8_t* data, size_t length, std::vector<uint8_t>* out);
