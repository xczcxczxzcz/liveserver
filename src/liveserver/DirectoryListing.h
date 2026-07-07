//
// liveserver
// Copyright (c) 2026 T. B. Licensed under the MIT License.
//

#ifndef LIVESERVER_DIRECTORY_LISTING_H
#define LIVESERVER_DIRECTORY_LISTING_H

#include <filesystem>
#include <string>

namespace fs = std::filesystem;

namespace liveserver::DirectoryListing {
    std::string render(const fs::path& directory, const std::string& requestPath);
}

#endif // LIVESERVER_DIRECTORY_LISTING_H
