// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <cerrno>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <utility>
#include <fmt/format.h>
#include <json.hpp>
#include "common/file_util.h"
#include "common/logging/log.h"
#include "fusion/gfx/pack_files.h"

namespace Fusion::PackFiles {

namespace {

std::mutex damaged_mutex;
std::string damaged_path;

std::optional<u64> ReadHash(const std::string& key) {
    char* end = nullptr;
    errno = 0;
    const unsigned long long hash = std::strtoull(key.c_str(), &end, 16);
    if (end == key.c_str() || errno == ERANGE) {
        return std::nullopt;
    }
    return hash;
}

/// Returns what is wrong with the options, or nothing.
std::string ReadOptions(const nlohmann::json& json, Options& options) {
    const auto group = json.find("options");
    if (group == json.end() || !group->is_object()) {
        return "it has no \"options\"";
    }
    Options read;
    for (const auto& [name, value] : {std::pair{"skip_mipmap", &read.skip_mipmap},
                                      std::pair{"flip_png_files", &read.flip_png_files},
                                      std::pair{"use_new_hash", &read.use_new_hash}}) {
        const auto option = group->find(name);
        if (option == group->end() || !option->is_boolean()) {
            return fmt::format("the option \"{}\" is not true or false", name);
        }
        *value = option->get<bool>();
    }
    options = read;
    return {};
}

} // Anonymous namespace

Config ReadConfig(std::string_view text) {
    Config config;
    const nlohmann::json json = nlohmann::json::parse(text, nullptr, false, true);
    if (!json.is_object()) {
        config.problem =
            json.is_discarded() ? "it is cut off or not JSON" : "it has no \"options\"";
        return config;
    }
    config.problem = ReadOptions(json, config.options);
    if (!config.problem.empty()) {
        return config;
    }
    config.has_options = true;

    const auto textures = json.find("textures");
    if (textures == json.end() || textures->is_null() || textures->empty()) {
        return config;
    }
    if (!textures->is_object()) {
        LOG_ERROR(Render, "The textures in pack.json have no hashes");
        return config;
    }
    for (const auto& [key, value] : textures->items()) {
        const auto hash = ReadHash(key);
        if (!hash) {
            config.problem = fmt::format("\"{:.40}\" is not a hexadecimal hash", key);
            continue;
        }
        const auto add = [&config, &hash](const nlohmann::json& file) {
            const std::string name{FileUtil::GetFilename(file.get_ref<const std::string&>())};
            config.hashes[name].push_back(*hash);
        };
        if (value.is_string()) {
            add(value);
        } else if (value.is_array()) {
            for (const auto& file : value) {
                if (file.is_string()) {
                    add(file);
                } else {
                    config.problem = fmt::format("\"{:.40}\" has more than file names", key);
                }
            }
        } else {
            LOG_ERROR(Render, "Material with key {} is invalid", key);
        }
    }
    return config;
}

void ReportDamaged(const std::string& path) {
    std::scoped_lock lock{damaged_mutex};
    damaged_path = path;
}

std::string TakeDamaged() {
    std::scoped_lock lock{damaged_mutex};
    return std::exchange(damaged_path, {});
}

} // namespace Fusion::PackFiles
