/* Graphics presets: named sets of [video] player settings a title ships next
 * to its executable (graphics_presets.toml). The in-game menu offers them as
 * one "Preset" row (PSX_MENU_SESSION_PRESET); choosing one writes its values
 * as if each row had been changed. Optional: without the file there is no
 * row.
 *
 * File format:
 *   order = ["a", "b"]          # display order; each name is a table
 *   [a]
 *   label = "Shown name"
 *   internal_resolution = "2x"  # any other key: a [video] setting,
 *   post_shader = "builtin:fsr" # a string or true/false
 *
 * A preset only sets the keys it names. */
#pragma once

#include <string>
#include <utility>
#include <vector>

struct GraphicsPreset {
    std::string label;
    /* ("video.<key>", value); booleans as "true"/"false". */
    std::vector<std::pair<std::string, std::string>> values;
};

/* Parse a presets file. Returns the presets in `order`; an empty list for a
 * missing file. A malformed file or entry is reported through *error and
 * yields an empty list (all or nothing). */
std::vector<GraphicsPreset> graphics_presets_load(const std::string& path, std::string* error);

/* The index of the first preset all of whose values equal `current`
 * (looked up by "video.<key>"; a key missing from current never matches),
 * or -1. */
template <class Lookup>
int graphics_presets_match(const std::vector<GraphicsPreset>& presets, Lookup current) {
    for (size_t i = 0; i < presets.size(); ++i) {
        bool all = !presets[i].values.empty();
        for (const auto& kv : presets[i].values) {
            std::string now;
            if (!current(kv.first, &now) || now != kv.second) { all = false; break; }
        }
        if (all) return (int)i;
    }
    return -1;
}
