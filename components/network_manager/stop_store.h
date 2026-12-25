#pragma once

#include <stddef.h>
#include <stdint.h>
#include "stop_list.h"

// The stop list in the `stoplist` partition (format in stop_list.h).
// Written by the network task during setup, searched by the web handlers.
namespace stopstore {

// Stops in the stored list, 0 if there is none (or it's broken).
uint32_t storedCount();

// A new list is first collected in memory (PSRAM). The stored list stays as
// it is, and can be searched, until the new one is whole and checked.
bool begin();
bool append(const stops::Stop& stop);       // false when it doesn't fit
uint32_t collectedCount();

// Then it is written. startWrite() makes the stored list invalid; writeNext()
// writes one flash sector (about 50 ms) and is called until it says DONE,
// which makes the new list valid. A write cut short leaves no list rather
// than half of one; the setup page then gets it again.
enum class WriteStep : uint8_t { MORE, DONE, FAILED };
bool startWrite();
WriteStep writeNext(uint32_t* count);

// Drops the collected list and frees its memory.
void abort();

// The best matches for query, best first. 0 while a list is being written.
size_t search(const char* query, stops::SearchResult* results, size_t max_results);

}  // namespace stopstore
