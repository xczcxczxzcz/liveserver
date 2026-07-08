//
// liveserver
// Copyright (c) 2026 T. B. Licensed under the MIT License.
//

#ifndef LIVESERVER_LIVERELOADCLIENT_H
#define LIVESERVER_LIVERELOADCLIENT_H

#include <string>

namespace liveserver::LiveReloadClient {
    std::string script(const std::string& path);
    std::string inject(std::string content, const std::string& path);
}

#endif //LIVESERVER_LIVERELOADCLIENT_H
