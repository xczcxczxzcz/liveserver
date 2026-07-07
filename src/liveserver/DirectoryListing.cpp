//
// liveserver
// Copyright (c) 2026 T. B. Licensed under the MIT License.
//

#include "DirectoryListing.h"

#include <algorithm>
#include <vector>

#include "Helpers.h"

namespace {
    std::string htmlEscape(const std::string& value) {
        std::string escaped;
        escaped.reserve(value.size());

        for (const char c : value) {
            switch (c) {
                case '&': escaped += "&amp;"; break;
                case '<': escaped += "&lt;"; break;
                case '>': escaped += "&gt;"; break;
                case '"': escaped += "&quot;"; break;
                case '\'': escaped += "&#39;"; break;
                default: escaped.push_back(c); break;
            }
        }

        return escaped;
    }

    std::string urlEncodePathSegment(const std::string& value) {
        constexpr char hex[] = "0123456789ABCDEF";
        std::string encoded;

        for (const unsigned char c : value) {
            const bool safe = (c >= 'a' && c <= 'z')
                || (c >= 'A' && c <= 'Z')
                || (c >= '0' && c <= '9')
                || c == '-' || c == '_' || c == '.' || c == '~';

            if (safe) {
                encoded.push_back(static_cast<char>(c));
            } else {
                encoded.push_back('%');
                encoded.push_back(hex[c >> 4]);
                encoded.push_back(hex[c & 0x0f]);
            }
        }

        return encoded;
    }

    std::string parentRequestPath(const std::string& requestPath) {
        if (requestPath == "/")
            return "/";

        std::string trimmed = requestPath;
        while (trimmed.size() > 1 && trimmed.back() == '/')
            trimmed.pop_back();

        const size_t slash = trimmed.find_last_of('/');
        if (slash == 0 || slash == std::string::npos)
            return "/";

        return trimmed.substr(0, slash + 1);
    }
}

std::string liveserver::DirectoryListing::render(const fs::path& directory, const std::string& requestPath) {
    struct Entry {
        std::string name;
        bool isDirectory;
    };

    std::vector<Entry> entries;
    for (const auto& entry : fs::directory_iterator(directory, fs::directory_options::skip_permission_denied)) {
        entries.push_back({
            entry.path().filename().string(),
            entry.is_directory()
        });
    }

    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        if (a.isDirectory != b.isDirectory)
            return a.isDirectory > b.isDirectory;

        return liveserver::Helpers::toLower(a.name) < liveserver::Helpers::toLower(b.name);
    });

    std::string basePath = requestPath.empty() ? "/" : requestPath;
    if (basePath.front() != '/')
        basePath.insert(basePath.begin(), '/');
    if (basePath.back() != '/')
        basePath.push_back('/');

    const std::string title = "Content of " + basePath;
    std::string html =
        "<!doctype html>\n"
        "<html>\n"
        "<head>\n"
        "  <meta charset=\"utf-8\">\n"
        "  <meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
        "  <title>" + htmlEscape(title) + "</title>\n"
        "  <style>\n"
        "    body {\n"
        "      font-family: system-ui, -apple-system, BlinkMacSystemFont, \"Segoe UI\", sans-serif;\n"
        "      margin: 2rem;\n"
        "      color: #1f2933;\n"
        "      background: #fbfcfd;\n"
        "    }\n"
        "\n"
        "    main {\n"
        "      max-width: 900px;\n"
        "      margin: 0 auto;\n"
        "    }\n"
        "\n"
        "    h1 {\n"
        "      font-size: 1.7rem;\n"
        "      font-weight: 650;\n"
        "      margin: 0 0 1rem;\n"
        "    }\n"
        "\n"
        "    ul {\n"
        "      list-style: none;\n"
        "      margin: 0;\n"
        "      padding: 0;\n"
        "      border-top: 1px solid #d8dee4;\n"
        "    }\n"
        "\n"
        "    li {\n"
        "      border-bottom: 1px solid #d8dee4;\n"
        "    }\n"
        "\n"
        "    a {\n"
        "      display: flex;\n"
        "      gap: .7rem;\n"
        "      align-items: center;\n"
        "      padding: .65rem .2rem;\n"
        "      color: #0b63ce;\n"
        "      text-decoration: none;\n"
        "    }\n"
        "\n"
        "    a:hover {\n"
        "      text-decoration: underline;\n"
        "      background: #f2f6fb;\n"
        "    }\n"
        "\n"
        "  </style>\n"
        "</head>\n"
        "<body>\n"
        "  <main>\n"
        "    <h1>" + htmlEscape(title) + "</h1>\n"
        "    <ul>\n";

    if (basePath != "/") {
        html +=
            "      <li>\n"
            "        <a href=\"" + htmlEscape(parentRequestPath(basePath)) + "\">\n"
            "          <span class=\"icon\">..</span>\n"
            "          <span>Parent Directory</span>\n"
            "        </a>\n"
            "      </li>\n";
    }

    for (const auto& entry : entries) {
        const std::string displayName = entry.name + (entry.isDirectory ? "/" : "");
        const std::string href = basePath + urlEncodePathSegment(entry.name) + (entry.isDirectory ? "/" : "");
        html +=
            "      <li>\n"
            "        <a href=\"" + htmlEscape(href) + "\">\n"
            "          <span>" + htmlEscape(displayName) + "</span>\n"
            "        </a>\n"
            "      </li>\n";
    }

    html +=
        "    </ul>\n"
        "  </main>\n"
        "</body>\n"
        "</html>\n";
    return html;
}
