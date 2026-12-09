// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include "version.hpp"

#include <fstream>

#include "debug.hpp"
#include "paths.hpp"

namespace version_info
{
// Upstream core version, without the port build increment
const std::string g_version_str = "v24.0.0";

// Must match versionName/versionCode in android/app/build.gradle.kts
const std::string g_build_version_str = g_version_str + ".1";
const std::string g_copyright_str = "(c) 2011-2026 Martin Tornqvist";
const std::string g_license_str = "Infra Arcana is free software, see LICENSE.txt.";

// NOTE: No build date string here. __DATE__ bakes the build day into
// libmain.so, which breaks F-Droid's reproducible build verification.

std::optional<std::string> read_git_sha1_str_from_file()
{
    const auto sha1_file_path = paths::data_dir() + "git-sha1.txt";

    std::ifstream file(sha1_file_path);

    if (!file.is_open()) {
        TRACE << "Failed to open git sha1 file at "
              << sha1_file_path
              << "\n";

        return {};
    }

    std::string sha1;

    getline(file, sha1);

    file.close();

    if (sha1.empty()) {
        return {};
    }

    return sha1;
}

}  // namespace version_info
