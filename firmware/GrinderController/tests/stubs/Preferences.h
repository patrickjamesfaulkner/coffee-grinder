#pragma once
// In-memory stand-in for the ESP32 Preferences (NVS) library: one namespace, keys by name
#include <stdint.h>
#include <string.h>
#include <stddef.h>
#include <map>
#include <string>
#include <vector>
class Preferences {
 public:
  bool begin(const char*, bool) { return true; }
  void end() {}
  uint16_t getUShort(const char* k, uint16_t d) {
    auto it = store().find(k);
    if (it == store().end() || it->second.size() != 2) return d;
    uint16_t v;
    memcpy(&v, it->second.data(), 2);
    return v;
  }
  size_t putUShort(const char* k, uint16_t v) { return putBytes(k, &v, 2); }
  size_t getBytesLength(const char* k) {
    auto it = store().find(k);
    return it == store().end() ? 0 : it->second.size();
  }
  size_t getBytes(const char* k, void* p, size_t n) {
    auto it = store().find(k);
    if (it == store().end()) return 0;
    const size_t len = it->second.size();
    memcpy(p, it->second.data(), n < len ? n : len);
    return len;
  }
  size_t putBytes(const char* k, const void* p, size_t n) {
    store()[k].assign((const uint8_t*)p, (const uint8_t*)p + n);
    return n;
  }
 private:
  static std::map<std::string, std::vector<uint8_t>>& store() {
    static std::map<std::string, std::vector<uint8_t>> s;
    return s;
  }
};
