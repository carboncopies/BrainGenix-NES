#pragma once

#include <string>
#include <system_error>

namespace BG {
namespace NES {
namespace Util {
namespace Storage {

void SetOutputBasePath(const std::string& OutputBasePath);
std::string GetOutputBasePath();

std::string SanitizeUsername(const std::string& Username);
std::string UserRoot(const std::string& Username);

// Resolve a handle (e.g. "Renders/...", "NetmorphOutput/...") under
// <OutputBase>/<username>/. Returns "" if the result would lie outside that
// user's root (absolute paths elsewhere, "..", symlinks): it is used for writes.
std::string Resolve(const std::string& Username, const std::string& RelativePath);

// Prefer Username, then scan sibling user directories under the output base
// (data is readable by all users). Returns "" for anything outside the output
// base. Used for reads where only the handle is known.
std::string FindExisting(const std::string& RelativePath, const std::string& PreferredUsername = "");

// Create <OutputBase>/<sanitized-username>/ with world rwx (0777) so any OS
// user can access shared outputs even when NES runs as another account.
bool EnsureUserRoot(const std::string& Username);

// Force world rwx (0777) on an already-existing path. For writers that create
// their own directories (e.g. the Igneous mesh pipeline) and would otherwise
// leave them at the process umask, which is not world-writable.
void ApplyWorldRwx(const std::string& Path);

// EnsureUserRoot, then create RelativePath under that user root (also 0777).
// Returns the absolute path on success, or empty string on mkdir failure.
std::string CreateDirectories(const std::string& Username, const std::string& RelativePath);
std::string CreateDirectories(const std::string& Username, const std::string& RelativePath, std::error_code& Error);

}; // namespace Storage
}; // namespace Util
}; // namespace NES
}; // namespace BG
