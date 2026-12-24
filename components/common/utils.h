#pragma once

#include "types.h"
#include <cstdint>

TransportMode toTransportMode(const char* transport_mode);
const char* toTransportModeApiString(TransportMode transport_mode);
#include <cstddef>

// True if no object/array in the JSON text nests deeper than max_depth.
// Brackets inside strings are ignored. Guards cJSON's recursive parser
// against running the network task out of stack.
bool jsonNestingWithin(const char* json, size_t max_depth);
