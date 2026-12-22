#pragma once

#include <stddef.h>
#include <stdint.h>
#include "stop_list.h"

// The stop list in the `stoplist` partition (format in stop_list.h).
// Written by the network task during setup, searched by the web handlers.
namespace stopstore {

// Stops in the stored list, 0 if there is none (or it's broken).
uint32_t storedCount();

// Writing: begin() invalidates the old list at once; finish() makes the new
// one valid. A download cut short leaves no list rather than half of one.
bool begin();
bool append(const stops::Stop& stop);
bool finish(uint32_t* count);
void abort();

// The best matches for query, best first. 0 while a list is being written.
size_t search(const char* query, stops::SearchResult* results, size_t max_results);

}  // namespace stopstore
