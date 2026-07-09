//
// liveserver
// Copyright (c) 2026 T. B. Licensed under the MIT License.
//

#include "Config.h"
#include "Logger.h"
#include "../external/minjson.hpp"
#include <fstream>

namespace liveserver
{
    UserConfig loadUserConfigFromFile(const fs::path& path)
    {
        UserConfig config{};

        std::stringstream configString;
        std::ifstream ifs(path.string());
        if (!ifs)
        {
            Logger::error("Failed to open " + path.string() + " to read config, wil use default config");
            return config;
        }

        configString << ifs.rdbuf();
        auto [result, status, parsedSize, issues] = minjson::parse(configString.view());
        if (status == minjson::ParsingResultStatus::Failure)
        {
            Logger::error("Failed to parse JSON in config at " + path.string() + " will use default config");
            return config;
        }

        std::unordered_map<std::string, std::function<void(const minjson::Value&)>> setters =
        {
            { "root", [&](const auto& value) { config.root = value.asString(); } },
            { "port", [&](const auto& value) { config.port = value.asInt(); } },
            { "host", [&](const auto& value) { config.host = value.asString(); } },
            { "autoPort", [&](const auto& value) { config.autoPort = value.asBool(); } },
            { "logging", [&](const auto& value) { config.logging = value.asBool(); } },
            { "verbose", [&](const auto& value) { config.verbose = value.asBool(); } },
            { "colors", [&](const auto& value) { config.colors = value.asBool(); } },
            { "liveReload", [&](const auto& value) { config.liveReload = value.asBool(); } },
            { "spaFallback", [&](const auto& value) { config.spaFallback = value.asBool(); } },
            { "openBrowser", [&](const auto& value) { config.openBrowser = value.asBool(); } },
            { "pollMs", [&](const auto& value) { config.pollMs = value.asInt(); } },
            {
                "ignore",
                [&](const auto& value)
                {
                    std::vector<std::string> values;

                    for (const auto& item : value.asArray())
                        values.push_back(item.asString());

                    config.ignoreGlobs = std::move(values);
                }
            },
        };

        auto object = result.asObject();
        for (const auto& [key, value] : object)
        {
            if (setters.contains(key))
            {
                setters[key](value);
            }
        }

        Logger::info("Loaded config from " + path.filename().string());
        return config;
    }
}