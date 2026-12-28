#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstddef>
#include <algorithm>
#include <map>
#include <string>
#include <vector>
using std::min;
struct PowerCut {};
static std::map<std::string, std::string> disk;
static int steps, fail_at = -1; static bool cut_power, keep_failing;
static bool step() { int n = steps++; if (fail_at < 0) return true; if (n == fail_at || (keep_failing && n > fail_at)) { if (cut_power) throw PowerCut(); return false; } return true; }
struct File {
  std::string path; bool ok = false, w = false; size_t at = 0;
  operator bool() const { return ok; }
  size_t size() { return disk[path].size(); }
  size_t read(uint8_t* d, size_t n) { if (!step()) return 0; auto& s = disk[path]; n = min(n, s.size() - at); memcpy(d, s.data() + at, n); at += n; return n; }
  // As the real one: held in memory until close(), which can fail and doesn't say so
  std::string held;
  size_t write(const uint8_t* d, size_t n) { held.append((const char*)d, n); return n; }
  void close() { if (!w || held.empty()) return; if (fail_at == steps) disk[path].append(held, 0, held.size() / 2); if (step()) disk[path].append(held); held.clear(); }
};
struct {
  File open(const char* p, const char* m, bool = false) { File f; if (!step()) return f; f.path = p; f.w = m[0] == 'w'; if (f.w) disk[p] = ""; f.ok = disk.count(p); return f; }
  bool exists(const char* p) { return step() && disk.count(p); }   // SPIFFS opens the file to find out: that can fail
  bool remove(const char* p) { return step() && disk.erase(p); }
  bool rename(const char* a, const char* b) { if (!step() || !disk.count(a) || disk.count(b)) return false; disk[b] = disk[a]; disk.erase(a); return true; }
} SPIFFS;
static uint32_t cyc;
struct { uint32_t getCycleCount() { return cyc += 7; } } ESP;
static int64_t boot_us;
static uint32_t now_ms; static uint32_t millis() { return now_ms; }
static int64_t esp_timer_get_time() { return boot_us += 3; }
static void esp_efuse_mac_get_default(uint8_t* m) { memset(m, 1, 6); }
static void esp_fill_random(void* p, size_t n) { memset(p, 0x11, n); }   // the worst case: it never changes
static uint32_t esp_rom_crc32_le(uint32_t c, const uint8_t* d, uint32_t n) { c = ~c; while (n--) { c ^= *d++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0); } return ~c; }
static void mbedtls_sha256_ret(const uint8_t* d, size_t n, uint8_t* o, int) { uint64_t h[4] = { 1469598103934665603ull, 2, 3, 4 }; for (int k = 0; k < 4; k++) { for (size_t i = 0; i < n; i++) h[k] = (h[k] ^ d[i] ^ k * 131) * 1099511628211ull; h[k] ^= h[k] >> 29; } memcpy(o, h, 32); }
static void mbedtls_platform_zeroize(void* p, size_t n) { memset(p, 0, n); }
struct mbedtls_gcm_context { uint8_t k[32]; };
enum { MBEDTLS_CIPHER_ID_AES, MBEDTLS_GCM_ENCRYPT };
static void mbedtls_gcm_init(mbedtls_gcm_context*) {} static void mbedtls_gcm_free(mbedtls_gcm_context*) {}
static int mbedtls_gcm_setkey(mbedtls_gcm_context* g, int, const uint8_t* k, int) { memcpy(g->k, k, 32); return 0; }
static std::map<std::string, int> nonces;
static void fake(const uint8_t* k, const uint8_t* iv, const uint8_t* in, uint8_t* out, size_t n) { uint8_t b[48], h[32]; memcpy(b, k, 32); memcpy(b + 32, iv, 12); for (size_t i = 0; i < n; i++) { if (i % 32 == 0) { uint32_t c = i; memcpy(b + 44, &c, 4); mbedtls_sha256_ret(b, 48, h, 0); } out[i] = in[i] ^ h[i % 32]; } }
static void fakeTag(const uint8_t* k, const uint8_t* c, size_t n, uint8_t* t) { std::vector<uint8_t> b(k, k + 32); b.insert(b.end(), c, c + n); uint8_t h[32]; mbedtls_sha256_ret(b.data(), b.size(), h, 0); memcpy(t, h, 16); }
static int mbedtls_gcm_crypt_and_tag(mbedtls_gcm_context* g, int, size_t n, const uint8_t* iv, size_t, const uint8_t*, size_t, const uint8_t* in, uint8_t* out, size_t, uint8_t* tag) { nonces[std::string((char*)g->k, 32) + std::string((char*)iv, 12)]++; fake(g->k, iv, in, out, n); fakeTag(g->k, out, n, tag); return 0; }
static int mbedtls_gcm_auth_decrypt(mbedtls_gcm_context* g, size_t n, const uint8_t* iv, size_t, const uint8_t*, size_t, const uint8_t* tag, size_t, const uint8_t* in, uint8_t* out) { uint8_t t[16]; fakeTag(g->k, in, n, t); if (memcmp(t, tag, 16)) return -1; fake(g->k, iv, in, out, n); return 0; }
struct SavedWifi { char ssid[33], pass[64]; };
enum LockTry { LOCK_WRONG, LOCK_OPEN, LOCK_WIPE };
static int pin_mark; static bool nvs_dead; static int pinMarked() { return nvs_dead ? -1 : pin_mark; } static bool pinMark(bool on) { if (nvs_dead) return false; pin_mark = on; return true; }   // -1: never noted
