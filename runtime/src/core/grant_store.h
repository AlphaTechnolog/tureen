// App-global persistent file grants (ADR 0013).
//
// The file lives under the runtime-private app data directory and is keyed by
// app id and manifest window label. It is untrusted input: the loader refuses
// malformed, oversized, duplicate or unknown-shape data as a whole.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tureen::grants {

// Limits from ADR 0013: at most 1024 entries and 1 MiB of JSON.
constexpr size_t kMaxEntries = 1024;
constexpr size_t kMaxBytes = 1u << 20;
constexpr int64_t kMaxNumber = 9007199254740991;  // 2^53 - 1, exact in JS

struct Entry {
  uint64_t id = 0;
  std::string label;       // manifest window label
  std::string permission;  // fs:read or fs:write
  std::string scope;       // fs
  std::string value;       // normalized absolute path
  bool tree = false;       // the folder and everything below it
  int64_t added_at = 0;    // epoch milliseconds
};

// Parses grants.json. Accepts exactly {version, app, windows}; every entry
// must have exactly {id, path, access, recursive, addedAt}. A wrong app id,
// duplicate id or entry, unknown key or a value over a limit fails the whole
// file. `why` names the reason and never echoes a path.
bool parse(std::string_view text, std::string_view app_id, std::vector<Entry> &out, std::string &why);

// Serializes in the shape parse() accepts. Entries are grouped by label and
// ordered by id for a deterministic file.
std::string serialize(const std::vector<Entry> &entries, std::string_view app_id);

// Reads `dir/grants.json` with the size cap and symlink refusal. Returns 0 on
// success or an errno; ENOENT means no file, which is not an error.
int load_file(const std::string &dir, std::string_view app_id, std::vector<Entry> &out, std::string &why);

// Writes `dir/grants.json` atomically: a 0600 temporary file in the 0700
// directory, fsync, then rename. Returns 0 or an errno.
int save_file(const std::string &dir, std::string_view app_id, const std::vector<Entry> &entries);

}  // namespace tureen::grants
