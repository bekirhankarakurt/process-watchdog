/// @file atomic_file.hpp
/// @brief Replace a file so that readers never observe partial content.
#pragma once

#include <filesystem>
#include <string_view>

namespace pw {

/// Writes @p content to a temporary file next to @p path and renames it over @p path.
///
/// The file gets mode 0644, reduced by the umask. On failure the previous content is
/// kept and the temporary file is removed. Data is not synced to disk.
/// @throws std::system_error on I/O failure or if @p path is not a regular file.
void write_file_atomic(const std::filesystem::path& path, std::string_view content);

}  // namespace pw
