// Reads and writes $APPDATA/window-state.json (P5a, window state restore).
// The file is page-writable through an `fs:write` scope on $APPDATA/**, so
// every field is validated and geometry is clamped at use time. Geometry is
// not a security boundary: a bad entry only changes where a window opens.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tureen::winstate {

constexpr size_t kMaxBytes = 1u << 20;   // larger files are ignored
constexpr size_t kMaxLabels = 1024;      // further labels are ignored
constexpr int kMinSize = 100;            // same range as the manifest width/height
constexpr int kMaxSize = 16384;
constexpr int kMaxCoordinate = 1000000;  // |x|, |y| beyond this marks the entry damaged

// One label entry. `geometry` is true only when x, y, width and height are
// present and in range; the restore path skips entries without geometry.
struct Entry {
  bool geometry = false;
  int x = 0, y = 0, width = 0, height = 0;
  bool maximized = false;
  std::optional<bool> visible, fullscreen, decorations;
};

// Parses a state file. A malformed top level, another version or a file over
// 1 MiB fails with `why`; a malformed entry is dropped and described in
// `ignored` instead. `out` is cleared first.
bool parse(std::string_view text, std::map<std::string, Entry> &out, std::vector<std::string> &ignored,
           std::string &why);

std::string serialize(const std::map<std::string, Entry> &entries);

// 0 on success, ENOENT when the file does not exist, another errno otherwise.
int load_file(const std::string &dir, std::map<std::string, Entry> &out, std::vector<std::string> &ignored,
              std::string &why);

// Writes atomically next to `window-state.json`. The directory is created.
int save_file(const std::string &dir, const std::map<std::string, Entry> &entries);

}  // namespace tureen::winstate
