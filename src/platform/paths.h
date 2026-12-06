#pragma once

#include <string>

namespace kitsu {

// Absolute path to the assets folder, with a trailing slash.
std::string assets_dir();

// Absolute path to the currently open project root (no trailing slash).
// Used to resolve project-relative asset paths independently of the CWD.
void set_project_root_dir(const std::string& path);
const std::string& project_root_dir();

// Resolve a possibly project-relative asset path to an existing filesystem
// path. Returns the input unchanged when no existing candidate is found.
std::string resolve_asset_path(const std::string& path);

} // namespace kitsu
