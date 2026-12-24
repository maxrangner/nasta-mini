#pragma once

#include <stddef.h>
#include <stdint.h>

// CRC-32 as used by gzip and zlib. Start with crc = 0; feed data in pieces by
// passing the previous result back in.
uint32_t crc32(uint32_t crc, const uint8_t* data, size_t length);
