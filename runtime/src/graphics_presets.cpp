/* Graphics presets file (graphics_presets.h). */
#include "graphics_presets.h"

#include <filesystem>
#include <set>

#include "toml.hpp"

std::vector<GraphicsPreset> graphics_presets_load(const std::string& path, std::string* error) {
    std::vector<GraphicsPreset> out;
    if (error) error->clear();
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return out;
    auto fail = [&](const std::string& why) {
        if (error) *error = path + ": " + why;
        out.clear();
        return out;
    };
    try {
        const toml::value doc = toml::parse(path);
        if (!doc.contains("order") || !doc.at("order").is_array()) return fail("no order array");
        std::set<std::string> seen;
        for (const auto& name_v : doc.at("order").as_array()) {
            if (!name_v.is_string()) return fail("order holds a non-string");
            const std::string name = name_v.as_string();
            if (!seen.insert(name).second) return fail("'" + name + "' listed twice");
            if (!doc.contains(name) || !doc.at(name).is_table()) return fail("no table [" + name + "]");
            const auto& table = doc.at(name).as_table();
            GraphicsPreset p;
            for (const auto& kv : table) {
                if (kv.first == "label") {
                    if (!kv.second.is_string()) return fail("[" + name + "] label is not a string");
                    p.label = kv.second.as_string();
                } else if (kv.second.is_string()) {
                    p.values.emplace_back("video." + kv.first, kv.second.as_string());
                } else if (kv.second.is_boolean()) {
                    p.values.emplace_back("video." + kv.first, kv.second.as_boolean() ? "true" : "false");
                } else {
                    return fail("[" + name + "] " + kv.first + " is neither a string nor a boolean");
                }
            }
            if (p.label.empty()) return fail("[" + name + "] has no label");
            if (p.values.empty()) return fail("[" + name + "] sets nothing");
            out.push_back(std::move(p));
        }
    } catch (const std::exception& e) {
        return fail(e.what());
    }
    return out;
}
