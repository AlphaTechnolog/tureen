// Staging of the "bundle" section of tureen.json into the build tree and the
// Info.plist metadata it populates (specs/core/API_DESIGN.md#configuration).
// Header-only so `tureen build` and the runtime unit tests share the same
// code without linking the CLI's distribution library.
#pragma once

#include <filesystem>
#include <string>

#include "manifest.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <system_error>
#else
#include <sys/stat.h>
#endif

namespace tureen::cli {

namespace bundle_detail {

inline std::string xml_escape(const std::string &s) {
  std::string o;
  for (char c : s) {
    switch (c) {
      case '&': o += "&amp;"; break;
      case '<': o += "&lt;"; break;
      case '>': o += "&gt;"; break;
      case '"': o += "&quot;"; break;
      default: o.push_back(c);
    }
  }
  return o;
}

// Whether `p`, after resolution, is `root` itself or below it. Both are
// canonical paths.
inline bool under(const std::filesystem::path &root, const std::filesystem::path &p) {
  const std::string r = root.generic_string(), q = p.generic_string();
  if (r.empty()) return false;
  if (q == r) return true;
  const std::string prefix = r.back() == '/' ? r : r + "/";
  return q.size() > prefix.size() && q.compare(0, prefix.size(), prefix) == 0;
}

// Copies one file and refuses an existing destination. Windows uses CopyFileW
// because the MSVC std::filesystem::copy_file calls CopyFile2, which Wine (the
// windows-cross runner) does not implement.
inline bool copy_file(const std::filesystem::path &source, const std::filesystem::path &dest, std::string &error) {
#if defined(_WIN32)
  if (!CopyFileW(source.wstring().c_str(), dest.wstring().c_str(), TRUE)) {
    error = std::system_category().message(static_cast<int>(GetLastError()));
    return false;
  }
  return true;
#else
  std::error_code ec;
  if (!std::filesystem::copy_file(source, dest, std::filesystem::copy_options::none, ec)) {
    error = ec.message();
    return false;
  }
  return true;
#endif
}

inline bool copy_one(const std::filesystem::path &source, const std::filesystem::path &dest, bool executable,
                     const std::string &label, std::string &error) {
  std::error_code ec;
  std::filesystem::create_directories(dest.parent_path(), ec);
  if (ec) {
    error = "bundle path \"" + label + "\": cannot create " + dest.parent_path().generic_string();
    return false;
  }
  std::string copy_error;
  if (!copy_file(source, dest, copy_error)) {
    error = "bundle path \"" + label + "\": " + copy_error;
    return false;
  }
#if !defined(_WIN32)
  if (executable && ::chmod(dest.c_str(), 0755) != 0) {
    error = "bundle path \"" + label + "\": cannot set the executable bit";
    return false;
  }
#else
  (void)executable;
#endif
  return true;
}

// `root` is the project, `source` is a directory below it (canonical),
// `dest` is the staging destination for that directory. Symbolic links inside
// the project are followed; a link that resolves outside, or to a directory,
// is an error so the staged tree is exactly the project's files.
inline bool copy_tree(const std::filesystem::path &root, const std::filesystem::path &source,
                      const std::filesystem::path &dest, const std::string &label,
                      const std::filesystem::path &stage, std::string &error) {
  std::error_code ec;
  for (std::filesystem::recursive_directory_iterator it(source, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code e2;
    const std::filesystem::path p = it->path();
    const std::string where = label + "/" + p.lexically_relative(source).generic_string();
    // Never copy the build directory into itself (a resource under .tureen).
    if (std::filesystem::equivalent(p, stage, e2)) {
      if (it->is_directory(e2)) it.disable_recursion_pending();
      continue;
    }
    if (it->is_symlink(e2)) {
      std::error_code e3;
      const std::filesystem::path target = std::filesystem::canonical(p, e3);
      if (e3 || !under(root, target)) {
        error = "bundle path \"" + where + "\" is a symbolic link outside the project";
        return false;
      }
      if (std::filesystem::is_directory(target, e3)) {
        error = "bundle path \"" + where + "\": symbolic links to directories are not supported";
        return false;
      }
      if (!copy_one(target, dest / p.lexically_relative(source), false, where, error)) return false;
    } else if (it->is_directory(e2)) {
      std::filesystem::create_directories(dest / p.lexically_relative(source), ec);
      if (ec) {
        error = "bundle path \"" + where + "\": cannot create a directory";
        return false;
      }
    } else if (it->is_regular_file(e2)) {
      if (!copy_one(p, dest / p.lexically_relative(source), false, where, error)) return false;
    } else {
      error = "bundle path \"" + where + "\": not a regular file";
      return false;
    }
  }
  if (ec) {
    error = "bundle path \"" + label + "\": " + ec.message();
    return false;
  }
  return true;
}

// Resolves a manifest path below the project and refuses anything that does
// not exist or leaves the project through a symbolic link.
inline bool resolve_source(const std::filesystem::path &root, const std::filesystem::path &rel,
                           std::filesystem::path &out, std::string &error) {
  std::error_code ec;
  const std::filesystem::path src = root / rel;
  const std::filesystem::file_status st = std::filesystem::symlink_status(src, ec);
  if (ec || st.type() == std::filesystem::file_type::not_found || st.type() == std::filesystem::file_type::none) {
    error = "bundle path \"" + rel.generic_string() + "\" does not exist";
    return false;
  }
  out = std::filesystem::canonical(src, ec);
  if (ec) {
    error = "bundle path \"" + rel.generic_string() + "\" cannot be resolved (a broken symbolic link?)";
    return false;
  }
  if (!under(root, out)) {
    error = "bundle path \"" + rel.generic_string() + "\" resolves outside the project";
    return false;
  }
  return true;
}

}  // namespace bundle_detail

// Copies m.bundle into a staged app. `executable_dir` and `resource_dir` are
// relative to `stage`: the staged executable's directory (Contents/MacOS on
// macOS) and the resource root (Contents/Resources on macOS, the app root
// elsewhere). External binaries keep their basename; resources keep their
// project-relative path. The icon is copied on macOS only. Every manifest
// path must name an existing file or directory inside the project, and a
// symbolic link must not leave it. Returns false with a message naming the
// entry.
inline bool stage_bundle(const Manifest &m, const std::string &project, const std::string &stage,
                         const std::string &executable_dir, const std::string &resource_dir, bool macos,
                         std::string &error) {
  namespace fs = std::filesystem;
  std::error_code ec;
  const fs::path root = fs::canonical(fs::u8path(project), ec);
  if (ec) {
    error = "cannot resolve the project directory";
    return false;
  }
  const fs::path stage_root = fs::canonical(fs::u8path(stage), ec);
  if (ec) {
    error = "cannot resolve the staging directory";
    return false;
  }
  const fs::path exe_root = stage_root / fs::u8path(executable_dir);
  const fs::path resource_root = stage_root / fs::u8path(resource_dir);
  for (const auto &rel : m.bundle.external_bin) {
    const fs::path entry = fs::u8path(rel);
    fs::path source;
    if (!bundle_detail::resolve_source(root, entry, source, error)) return false;
    if (!fs::is_regular_file(source, ec)) {
      error = "bundle path \"" + rel + "\": expected an executable file";
      return false;
    }
    if (!bundle_detail::copy_one(source, exe_root / entry.filename(), true, rel, error)) return false;
  }
  for (const auto &rel : m.bundle.resources) {
    const fs::path entry = fs::u8path(rel);
    fs::path source;
    if (!bundle_detail::resolve_source(root, entry, source, error)) return false;
    if (fs::is_directory(source, ec)) {
      if (!bundle_detail::copy_tree(root, source, resource_root / entry, rel, stage_root, error)) return false;
    } else if (fs::is_regular_file(source, ec)) {
      if (!bundle_detail::copy_one(source, resource_root / entry, false, rel, error)) return false;
    } else {
      error = "bundle path \"" + rel + "\": expected a file or directory";
      return false;
    }
  }
  if (!m.bundle.icon.empty()) {
    const fs::path entry = fs::u8path(m.bundle.icon);
    fs::path source;
    if (!bundle_detail::resolve_source(root, entry, source, error)) return false;
    if (!fs::is_regular_file(source, ec)) {
      error = "bundle.icon \"" + m.bundle.icon + "\": expected a file";
      return false;
    }
    if (macos && !bundle_detail::copy_one(source, resource_root / entry.filename(), false, m.bundle.icon, error))
      return false;
  }
  return true;
}

// Info.plist of a staged macOS app. bundle.icon is the basename of the copied
// .icns; bundle.copyright and the macOS keys are written when set.
inline std::string bundle_info_plist(const Manifest &m, const std::string &exe) {
  namespace fs = std::filesystem;
  std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                    "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                    "<plist version=\"1.0\">\n<dict>\n";
  out += "  <key>CFBundleExecutable</key><string>" + bundle_detail::xml_escape(exe) + "</string>\n";
  out += "  <key>CFBundleIdentifier</key><string>" + bundle_detail::xml_escape(m.app.id) + "</string>\n";
  out += "  <key>CFBundleName</key><string>" + bundle_detail::xml_escape(m.app.name) + "</string>\n";
  out += "  <key>CFBundleDisplayName</key><string>" + bundle_detail::xml_escape(m.app.name) + "</string>\n";
  out += "  <key>CFBundlePackageType</key><string>APPL</string>\n";
  out += "  <key>CFBundleShortVersionString</key><string>" + bundle_detail::xml_escape(m.app.version) + "</string>\n";
  out += "  <key>CFBundleVersion</key><string>" + bundle_detail::xml_escape(m.app.version) + "</string>\n";
  if (!m.bundle.icon.empty())
    out += "  <key>CFBundleIconFile</key><string>" +
           bundle_detail::xml_escape(fs::u8path(m.bundle.icon).filename().u8string()) + "</string>\n";
  out += "  <key>LSMinimumSystemVersion</key><string>" +
         bundle_detail::xml_escape(m.bundle.macos.minimum_system_version) + "</string>\n";
  if (!m.bundle.macos.category.empty())
    out += "  <key>LSApplicationCategoryType</key><string>" + bundle_detail::xml_escape(m.bundle.macos.category) +
           "</string>\n";
  if (!m.bundle.copyright.empty())
    out += "  <key>NSHumanReadableCopyright</key><string>" + bundle_detail::xml_escape(m.bundle.copyright) +
           "</string>\n";
  out += "  <key>NSHighResolutionCapable</key><true/>\n</dict>\n</plist>\n";
  return out;
}

}  // namespace tureen::cli
