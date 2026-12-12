// Well-known directories of an app (path module) and the scope variables
// for the policy engine. No PAL dependency, so tools can use it.
#pragma once

#include <map>
#include <string>

namespace tureen {

// Empty strings when the platform gives no answer (for example no HOME).
struct AppDirs {
  std::string app_data, app_config, app_cache, app_log;
  // executable: the directory of the running executable (Contents/MacOS in
  // a macOS app bundle); resource: its resource directory (Contents/Resources
  // in a macOS app bundle, the executable directory elsewhere).
  std::string home, temp, resource, executable, document, download;
};

AppDirs resolve_app_dirs(const std::string &app_id);

// The resource directory for an executable directory: Contents/Resources
// when the executable sits in a macOS bundle's Contents/MacOS, otherwise the
// executable directory itself.
std::string resource_dir_from(const std::string &executable_dir);

// $APPDATA, $APPCONFIG, $APPCACHE, $APPLOG, $HOME, $TEMP, $RESOURCE,
// $EXEDIR, $DOCUMENT, $DOWNLOAD. Empty directories are left out, so
// patterns that use them match nothing.
std::map<std::string, std::string> scope_variables(const AppDirs &dirs);

// An environment variable as UTF-8 (wide API on Windows); empty if unset.
std::string env_utf8(const char *name);

}  // namespace tureen
