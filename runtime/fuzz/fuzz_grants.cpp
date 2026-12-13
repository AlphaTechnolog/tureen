// Fuzzes the persistent-grant file parser (ADR 0013). The file is untrusted:
// parse() must reject malformed, oversized, duplicate and unknown-shape input
// without crashing or trusting it.
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "grant_store.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  std::vector<tureen::grants::Entry> entries;
  std::string why;
  tureen::grants::parse(std::string_view(reinterpret_cast<const char *>(data), size), "dev.tureen.fuzz", entries,
                        why);
  if (!entries.empty()) {
    std::string text = tureen::grants::serialize(entries, "dev.tureen.fuzz");
    std::vector<tureen::grants::Entry> again;
    std::string why2;
    tureen::grants::parse(text, "dev.tureen.fuzz", again, why2);
  }
  return 0;
}
