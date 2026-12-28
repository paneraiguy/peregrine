#pragma once
// Unpacks a plain tar as it streams in. Only files under library/ with simple names are accepted; anything else stops it.
#include <stdint.h>

namespace tar {
struct Sink {
  virtual bool dir(const char* path) = 0;               // "library/water"
  virtual bool open(const char* path, uint32_t size) = 0;
  virtual bool write(const uint8_t* d, int n) = 0;
  virtual bool close() = 0;
};
enum State : uint8_t { HEADER, DATA, PAD, DONE, BAD };
struct Reader {
  Sink* sink;
  State state;
  uint8_t head[512];
  int have;
  uint32_t left;      // of the file, or of its padding
  int files;
  char error[40];
  void begin(Sink* s);
  bool feed(const uint8_t* d, int n);   // false: broken or refused, see error
};
bool safePath(const char* p);
constexpr uint32_t MAX_FILE = 65536;
constexpr int MAX_FILES = 500;
}  // namespace tar
