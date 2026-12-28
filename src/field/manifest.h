#pragma once
// The small signed text files that say what is published: library.txt, firmware.txt and maps.txt (tools/library/publish.py).
#include <stdint.h>

namespace manifest {
struct Info {
  uint32_t version;     // library and maps: YYYYMMDD. Firmware: a build number that only goes up
  uint32_t size;
  char     name[24];    // firmware only, e.g. 0.1.0-alpha.2: letters, digits, dots and dashes
  char     sha[65];     // hex
  uint8_t  want[32], sig[64];
};
enum Kind { LIBRARY, FIRMWARE, MAPS };
// Reads `text` and writes the exact message the signature covers. The kind is part of it, so that one file can't pass for
// another. False = incomplete or malformed. The caller still has to verify the signature.
bool parse(Kind k, const char* text, Info& out, char* msg, int size);
// catalog.txt: "sig=<hex>", then the signed part: "peregrine-catalog 1", "day=YYYYMMDD", and one line per thing on offer,
// fields separated by tabs: "map  id  name  bytes  YYYYMMDD  sha256" or "topic  id  name  guides".
struct Item { bool map; char id[28], name[44]; uint32_t size, made; uint8_t want[32]; };
const char* catalog(const char* text, uint8_t sig[64]);              // the signed part, NULL = not a catalogue. Verify it before use
bool item(const char*& p, Item& out);                                // the next one; skips lines it doesn't know
bool topicIn(const char* list, const char* id);                      // list: one id a line, "" = every topic
uint32_t day(const char* iso);   // "2026-12-28..." -> 20261228, 0 = not a date
}
