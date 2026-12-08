// graphics_presets.h: the presets file parses in `order`, values become
// "video.<key>" strings, a broken file yields nothing, and matching finds
// the preset whose every value is current.
#include "graphics_presets.h"

#include <cstdio>
#include <fstream>
#include <map>

static int checks = 0, failures = 0;
static void check(bool ok, const char* what) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s\n", what); }
}
static std::string write(const char* name, const char* text) {
    std::ofstream(name, std::ios::binary) << text;
    return name;
}

int main() {
    std::string err;
    check(graphics_presets_load("does_not_exist.toml", &err).empty() && err.empty(),
          "a missing file is no presets, no error");

    const auto good = graphics_presets_load(write("gp_good.toml",
        "order = [\"b\", \"a\"]\n"
        "[a]\nlabel = \"Alpha\"\ninternal_resolution = \"1x\"\nscanlines = true\n"
        "[b]\nlabel = \"Beta\"\npost_shader = \"\"\n"), &err);
    check(err.empty() && good.size() == 2, "two presets");
    check(good.size() == 2 && good[0].label == "Beta" && good[1].label == "Alpha", "in order");
    std::map<std::string, std::string> a;
    if (good.size() == 2) for (const auto& kv : good[1].values) a[kv.first] = kv.second;
    check(a.size() == 2 && a["video.internal_resolution"] == "1x" && a["video.scanlines"] == "true",
          "values as video.<key> strings, booleans as true/false");

    std::map<std::string, std::string> now = {
        {"video.internal_resolution", "1x"}, {"video.scanlines", "true"}, {"video.post_shader", "x"}};
    auto lookup = [&](const std::string& k, std::string* v) {
        const auto it = now.find(k);
        if (it == now.end()) return false;
        *v = it->second;
        return true;
    };
    check(graphics_presets_match(good, lookup) == 1, "matches the preset whose values are current");
    now["video.scanlines"] = "false";
    check(graphics_presets_match(good, lookup) == -1, "one differing value: no match");
    now["video.post_shader"] = "";
    check(graphics_presets_match(good, lookup) == 0, "first matching preset wins");

    const char* broken[] = {
        "[a]\nlabel = \"A\"\nx = \"1\"\n",                         // no order
        "order = [\"a\"]\n",                                       // missing table
        "order = [\"a\"]\n[a]\nx = \"1\"\n",                       // no label
        "order = [\"a\"]\n[a]\nlabel = \"A\"\n",                   // sets nothing
        "order = [\"a\"]\n[a]\nlabel = \"A\"\nx = 2\n",            // a number
        "order = [\"a\", \"a\"]\n[a]\nlabel = \"A\"\nx = \"1\"\n", // listed twice
        "order = [\n",                                             // not TOML
    };
    for (const char* text : broken) {
        const auto p = graphics_presets_load(write("gp_bad.toml", text), &err);
        check(p.empty() && !err.empty(), "a broken file yields nothing and an error");
    }
    std::remove("gp_good.toml");
    std::remove("gp_bad.toml");
    std::printf("checks=%d failures=%d\n", checks, failures);
    return failures ? 1 : 0;
}
