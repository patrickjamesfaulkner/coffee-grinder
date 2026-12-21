#pragma once
#include <stdint.h>
#include <string.h>
#include <stddef.h>
class Preferences {
 public:
  bool begin(const char*, bool) { return true; }
  void end() {}
  uint16_t getUShort(const char*, uint16_t d) { return has ? ver : d; }
  size_t putUShort(const char*, uint16_t v) { ver = v; has = true; return 2; }
  size_t getBytesLength(const char*) { return len; }
  size_t getBytes(const char*, void* p, size_t n) { memcpy(p, buf, n < len ? n : len); return len; }
  size_t putBytes(const char*, const void* p, size_t n) { memcpy(buf, p, n); len = n; return n; }
 private:
  static inline bool has = false;
  static inline uint16_t ver = 0;
  static inline uint8_t buf[512];
  static inline size_t len = 0;
};
